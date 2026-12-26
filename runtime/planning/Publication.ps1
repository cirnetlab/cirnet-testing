function Get-PlanPublicationTarget($Repository, [bool]$Isolated) {
    $origins = @(Get-ContinuityLocalOrigin $Repository)
    if ($Isolated) {
        if ($origins.Count -ne 1 -or -not [IO.Path]::IsPathFullyQualified($origins[0])) {
            Stop-PlanOperation 'An isolated push requires one explicit local bare Git origin.' 'BLOCKED'
        }
        $origin = [IO.Path]::GetFullPath($origins[0])
        if ([IO.Path]::GetDirectoryName($origin) -ine [IO.Path]::GetDirectoryName($Repository.root) -or
            -not [IO.Directory]::Exists($origin) -or
            ((Get-Item -LiteralPath $origin).Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            (Invoke-ContinuityGit $origin @('rev-parse', '--is-bare-repository')).Text.Trim() -cne 'true') {
            Stop-PlanOperation 'The isolated push destination must be a regular sibling bare repository.' 'BLOCKED'
        }
        $protocol = 'file'
    }
    else {
        Assert-PlanWriteScope $Repository $false
        $origin = $origins[0]
        if ($origin -cnotmatch '^(?:https://github\.com/|git@github\.com:|ssh://git@github\.com/)cirnetlab/cirnet-(?:devkit|testing|rules)(?:\.git)?/?\z') {
            Stop-PlanOperation 'Publication requires the canonical CIRNET DevKit origin.' 'BLOCKED'
        }
        $protocol = if ($origin.StartsWith('https://')) { 'https' } else { 'ssh' }
    }
    $fetch = (Invoke-ContinuityGit $Repository.root @('remote', 'get-url', '--all', 'origin')).Text.TrimEnd([char[]]@(10, 13))
    $push = (Invoke-ContinuityGit $Repository.root @('remote', 'get-url', '--push', '--all', 'origin')).Text.TrimEnd([char[]]@(10, 13))
    if ($fetch -cne $origins[0] -or $push -cne $origins[0]) {
        Stop-PlanOperation 'The configured Git destination differs from the verified origin.' 'BLOCKED'
    }
    @{ address = $origin; protocol = $protocol }
}

function Invoke-PlanRemoteGit($Repository, [string[]]$Arguments, [string]$Protocol, $Guard) {
    $process = [Diagnostics.ProcessStartInfo]::new((Get-Command git -CommandType Application | Select-Object -First 1).Path)
    $process.WorkingDirectory = $Repository.root
    $process.UseShellExecute = $false
    $process.RedirectStandardOutput = $true
    $process.RedirectStandardError = $true
    $process.RedirectStandardInput = $true
    foreach ($name in @('GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE', 'GIT_COMMON_DIR', 'GIT_NAMESPACE',
            'GIT_OBJECT_DIRECTORY', 'GIT_ALTERNATE_OBJECT_DIRECTORIES', 'GIT_CONFIG_PARAMETERS',
            'GIT_CONFIG_COUNT', 'GIT_CONFIG', 'GIT_PROTOCOL_FROM_USER')) {
        [void]$process.Environment.Remove($name)
    }
    $process.Environment['GIT_NO_LAZY_FETCH'] = '1'
    $process.Environment['GIT_ALLOW_PROTOCOL'] = $Protocol
    $process.Environment['GIT_TERMINAL_PROMPT'] = '0'
    $hooks = Join-Path $Repository.gitDirectory 'HEAD'
    if ($null -ne $Guard) {
        $hooks = $Guard.directory
        $process.Environment['CIRNET_PLAN_REMOTE'] = $Guard.address
        $process.Environment['CIRNET_PLAN_OLD_OID'] = $Guard.old
        $process.Environment['CIRNET_PLAN_NEW_OID'] = $Guard.new
    }
    $options = @('--no-optional-locks', '--no-replace-objects', '--no-pager',
        '-c', "core.hooksPath=$hooks", '-c', 'core.fsmonitor=false',
        '-c', 'remote.origin.mirror=false', '-c', 'push.pushOption=', '-c', 'http.followRedirects=false')
    foreach ($argument in ($options + $Arguments)) { $process.ArgumentList.Add($argument) }
    $result = Invoke-CirnetControlledProcess -Info $process -TimeoutSeconds 45 -StdoutLimit 64KB -StderrLimit 64KB -InputBytes ([byte[]]@())
    if ($result.State -ne 'Finished' -or $result.ExitCode -ne 0 -or $result.StdoutOverflow) {
        Stop-PlanOperation 'Git publication did not complete. Review remote access and refresh origin/master before retrying.' 'BLOCKED'
    }
    $utf8.GetString($result.Stdout).TrimEnd([char[]]@(10, 13))
}

function Get-PlanSyncStatus($Repository, $State) {
    $refs = $State.sync
    $status = [ordered]@{
        state = 'local'; sourcePath = $ledgerPath; destination = $masterRef; upstream = $upstreamRef
        publicationObservation = 'local-remote-tracking-ref'
        committedRevision = $refs.head; publishedRevision = $refs.published
        pendingRecordIds = @(); canCommit = $false; canPush = $false; reason = $refs.reason
        commitBlocker = ''; pushBlocker = ''
    }
    if (-not $status.reason -and $null -eq $State.delta) {
        $status.reason = 'The local ledger rewrites or omits revisions or progress committed on HEAD. Review both histories.'
    }
    if (-not $status.reason -and $refs.position -ceq 'conflicting') {
        $status.reason = 'Local master and origin/master diverged. Reconcile both exact histories with Git.'
    }
    if ($status.reason) {
        $status.state = 'conflicting'
        return $status
    }
    if ($refs.position -cin @('other-branch', 'behind')) {
        $status.state = $refs.position
        $status.reason = if ($refs.position -ceq 'behind') {
            'Local master is behind the observed origin/master. Review and fast-forward with Git before publishing.'
        } else { 'Select the canonical master worktree to publish management records.' }
        return $status
    }

    $status.pendingRecordIds = Get-SortedPlanValues @($State.delta.changes.psbase.Keys)
    if ($status.pendingRecordIds.Count) {
        $index = (Invoke-ContinuityGit $Repository.root @('ls-files', '-v', '-z', '--', $ledgerPath)).Text
        $staged = (Invoke-ContinuityGit $Repository.root @('diff', '--cached', '--quiet', $refs.head, '--', $ledgerPath) @(0, 1)).Code
        $status.canCommit = $index -ceq "H $ledgerPath$([char]0)" -and $staged -eq 0
        if (-not $status.canCommit) {
            $status.commitBlocker = 'The canonical ledger must be normally tracked, with no staged ledger change. Review and unstage the ledger with Git before committing from this dialog.'
        }
    }
    if ($refs.position -ceq 'ahead') {
        try {
            $null = Get-PlanPushCommits $Repository $refs
            $status.canPush = $true
        }
        catch {
            if (-not $_.Exception.Data.Contains('PlanStatus')) { throw }
            $status.pushBlocker = $_.Exception.Message
        }
    }
    $status.state = if ($status.pendingRecordIds.Count) { 'modified' }
    elseif ($refs.position -ceq 'ahead') { 'committed' }
    elseif ($refs.position -ceq 'published') { 'published' }
    else { 'local' }
    $status
}

function Select-PlanPublication($State, [string[]]$Ids) {
    $selection = [Collections.Generic.HashSet[string]]::new($Ids, [StringComparer]::Ordinal)
    $baseIndex = Get-RecordIndex $State.baseLedger
    $currentIndex = Get-RecordIndex $State.ledger
    $records = @(foreach ($id in $baseIndex.psbase.Keys) {
        if ($selection.Contains($id) -and !$currentIndex.Contains($id)) { continue }
        if ($selection.Contains($id)) { $currentIndex[$id] } else { $baseIndex[$id] }
    })
    $records += @(foreach ($id in $currentIndex.psbase.Keys) {
        if ($selection.Contains($id) -and -not $baseIndex.Contains($id)) { $currentIndex[$id] }
    })
    $progress = $State.baseLedger.progress + @(foreach ($event in $State.ledger.progress) {
        if ($selection.Contains($event.planId) -and $State.delta.newProgress.ContainsKey((Get-PlanProgressKey $event))) {
            $event
        }
    })
    $ledger = [ordered]@{ schemaVersion = 1; records = $records; progress = $progress }
    $retired = @(if ($State.baseLedger.Contains('retiredIds')) { $State.baseLedger.retiredIds })
    if ($State.ledger.Contains('retiredIds')) {
        $retired += @($State.ledger.retiredIds | Where-Object { $_ -cnotin $retired -and $selection.Contains($_) })
    }
    if ($retired.Count) { $ledger['retiredIds'] = Get-SortedPlanValues $retired }
    try { Assert-PlanLedger $ledger }
    catch { Stop-PlanOperation 'The selected records do not form a valid ledger. Include their required parent or dependency changes and preview again.' 'BLOCKED' }
    if ($null -eq (Get-PlanLedgerDelta $State.baseLedger $ledger)) {
        Stop-PlanOperation 'The selected changes would remove referenced records or protected history.' 'BLOCKED'
    }
    $ledger
}

function Get-PlanPushCommits($Repository, $Refs) {
    $range = "$($Refs.published)..$($Refs.head)"
    $commits = (Invoke-ContinuityGit $Repository.root @('rev-list', '--reverse', '--max-count=257', $range)).Text.Trim() -split '\r?\n'
    if ($commits.Count -gt 256) { Stop-PlanOperation 'The unpublished master history exceeds the management review limit.' 'BLOCKED' }
    $parent = $Refs.published
    foreach ($commit in $commits) {
        $line = (Invoke-ContinuityGit $Repository.root @('rev-list', '--parents', '--max-count=1', $commit)).Text.Trim()
        if ($line -cne "$commit $parent") {
            Stop-PlanOperation 'The unpublished master range includes a merge. Review and publish that range using the normal Git workflow.' 'BLOCKED'
        }
        $changed = (Invoke-ContinuityGit $Repository.root @('diff-tree', '--no-commit-id', '--name-only',
            '--no-renames', '-r', '-z', $commit)).Text
        if ($changed -cne "$ledgerPath$([char]0)") {
            Stop-PlanOperation 'The unpublished master range includes a commit outside planning. Review and publish that range using the normal Git workflow.' 'BLOCKED'
        }
        $parent = $commit
    }
    $commits
}

function Get-PlanPushLedger($Repository, $State, [string[]]$Commits) {
    $before = Get-CommitPlanLedger $Repository $State.sync.published
    $prior = $before
    foreach ($commit in $Commits) {
        $ledger = Get-CommitPlanLedger $Repository $commit
        if ($null -eq (Get-PlanLedgerDelta $prior $ledger)) {
            Stop-PlanOperation 'The unpublished master range rewrites prior planning records or progress.' 'BLOCKED'
        }
        $prior = $ledger
    }
    @{ ledger = $prior; delta = Get-PlanLedgerDelta $before $prior }
}

function Get-PlanPublicationPreview($Repository, $State, $Request, [bool]$Isolated) {
    $operation = Get-PlanChoice $Request['operation'] 'operation' @('commit', 'push')
    $status = Get-PlanSyncStatus $Repository $State
    if ($status.reason) { Stop-PlanOperation $status.reason 'BLOCKED' }
    $unmerged = (Invoke-ContinuityGit $Repository.root @('ls-files', '--unmerged', '-z')).Text
    $interrupted = @('MERGE_HEAD', 'CHERRY_PICK_HEAD', 'REVERT_HEAD', 'rebase-merge', 'rebase-apply', 'sequencer') |
        Where-Object { Test-Path -LiteralPath (Join-Path $Repository.gitDirectory $_) }
    if ($unmerged -or $interrupted) { Stop-PlanOperation 'Finish the active Git operation before publishing.' 'BLOCKED' }
    $target = $null
    $commits = @()
    if ($operation -ceq 'commit') {
        Assert-PlanWriteScopeForPublication $Repository $Isolated
        if ($status.commitBlocker) { Stop-PlanOperation $status.commitBlocker 'BLOCKED' }
        if (-not $status.canCommit) { Stop-PlanOperation 'There are no pending planning record changes to commit.' 'BLOCKED' }
        $ids = @(foreach ($value in (Get-PlanArray $Request['recordIds'] 'recordIds' 1024)) {
            Get-PlanId $value 'record ID'
        })
        Assert-UniqueValues $ids 'recordIds'
        if (-not $ids.Count) { $ids = $status.pendingRecordIds }
        foreach ($id in $ids) {
            if (-not $State.delta.changes.Contains($id)) { Stop-PlanOperation 'A selected record has no pending changes.' 'BLOCKED' }
        }
        $ids = Get-SortedPlanValues $ids
        $ledger = Select-PlanPublication $State $ids
        $delta = $State.delta
    }
    else {
        if ($Request.Contains('recordIds')) { Stop-PlanOperation 'Push publishes the exact approved Git commits and takes no recordIds.' }
        if ($status.pushBlocker) { Stop-PlanOperation $status.pushBlocker 'BLOCKED' }
        if (-not $status.canPush) { Stop-PlanOperation 'There are no reviewed master commits ahead of the observed origin/master.' 'BLOCKED' }
        $target = Get-PlanPublicationTarget $Repository $Isolated
        $commits = @(Get-PlanPushCommits $Repository $State.sync)
        $prepared = Get-PlanPushLedger $Repository $State $commits
        $ledger = $prepared.ledger
        $delta = $prepared.delta
        $ids = Get-SortedPlanValues @($delta.changes.psbase.Keys)
    }
    $text = (ConvertTo-Json -InputObject $ledger -Depth 16).Replace("`r`n", "`n") + [char]10
    if ($utf8.GetByteCount($text) -gt 16MB) { Stop-PlanOperation 'The publication ledger exceeds the supported size limit.' 'BLOCKED' }
    $preview = [ordered]@{
        operation = $operation; sourcePath = $ledgerPath; destination = $masterRef
        remote = if ($target) { $target.address }; recordIds = $ids; commits = $commits
        committedRevision = $State.sync.head; publishedRevision = $State.sync.published
        ledgerSha256 = Get-ContinuityTextHash $text
        changes = @(foreach ($id in $ids) { $delta.changes[$id] })
    }
    $preview['fingerprint'] = Get-ContinuityValueHash @{ preview = $preview; worktree = $State.basis }
    @{ preview = $preview; text = $text; target = $target }
}

function Assert-PlanWriteScopeForPublication($Repository, [bool]$Isolated) {
    if ($Isolated -and @(Get-ContinuityLocalOrigin $Repository).Count) {
        $null = Get-PlanPublicationTarget $Repository $true
        return
    }
    Assert-PlanWriteScope $Repository $Isolated
}

function Write-PlanGitHook([string]$Path, [string]$Script) {
    [IO.File]::WriteAllText($Path, $Script.Replace([string][char]13, '').TrimStart([char]10) + [char]10, $utf8)
    if (!$IsWindows) {
        [IO.File]::SetUnixFileMode($Path, [IO.UnixFileMode]::UserRead -bor
            [IO.UnixFileMode]::UserWrite -bor [IO.UnixFileMode]::UserExecute)
    }
}

function Save-PlanPublication($Repository, $State, $Publication) {
    $root = $Repository.root
    $scratch = [IO.Directory]::CreateTempSubdirectory('cirnet-master-commit-')
    $management = Join-Path $scratch.FullName 'management'
    $file = Join-Path $scratch.FullName $ledgerPath
    $hook = Join-Path $scratch.FullName 'reference-transaction'
    try {
        [void][IO.Directory]::CreateDirectory($management)
        [IO.File]::WriteAllText($file, $Publication.text, $utf8)
        $blob = (Invoke-ContinuityGit $root @('hash-object', '--no-filters', '--', $file)).Text.Trim()
        $expected = $State.sync.head
        # Git owns the branch and index transaction. The guard validates its actual old ref and approved bytes.
        Write-PlanGitHook $hook @"
#!/bin/sh
[ "`$1" = prepared ] || exit 0
master=
head=
zero=0000000000000000000000000000000000000000
while IFS=' ' read -r old new ref; do
    case "`$ref" in
        $masterRef)
            [ "`$old" = "$expected" ] || exit 1
            # Git holds the real index lock. Ignore the temporary commit index passed to hooks.
            env -u GIT_INDEX_FILE git diff --cached --quiet "$expected" -- "$ledgerPath" || exit 1
            [ "`$(env -u GIT_INDEX_FILE git ls-files -v -- "$ledgerPath" | tr -d '\r')" = "H $ledgerPath" ] || exit 1
            [ "`$(git rev-parse "`$new:$ledgerPath" | tr -d '\r')" = "$blob" ] || exit 1
            [ "`$(git diff-tree --no-commit-id --name-only --no-renames -r "`$new" | tr -d '\r')" = "$ledgerPath" ] || exit 1
            master=1 ;;
        HEAD) [ "`$old" = "$expected" ] || exit 1; head=1 ;;
        AUTO_MERGE) [ "`$old`$new" = "`$zero`$zero" ] || exit 1 ;;
        *) exit 1 ;;
    esac
done
[ -z "`$head" ] || [ "`$master" = 1 ]
"@
        if ((Get-PlanState $Repository -BasisOnlyFrom $State).basis -cne $State.basis) {
            Stop-PlanOperation 'The planning ledger or Git basis changed. Review a fresh preview.' 'BLOCKED'
        }
        # git commit --only builds the complete tree from HEAD and keeps unrelated entries in the real index.
        $result = Invoke-ContinuityGit $root @("--work-tree=$($scratch.FullName)", '-c',
            "core.hooksPath=$($scratch.FullName)", 'commit', '--only', '--no-gpg-sign',
            '-m', 'Update reviewed development records', '--', $ledgerPath) @(0, 1, 128)
        if ($result.Code -ne 0) {
            Stop-PlanOperation 'Git could not commit the exact selected records on master. Review the repository state before retrying.' 'BLOCKED'
        }
    }
    finally {
        [IO.File]::Delete($hook)
        [IO.File]::Delete($file)
        if ([IO.Directory]::Exists($management)) { [IO.Directory]::Delete($management) }
        $scratch.Delete()
    }
}

function Send-PlanPublication($Repository, $State, $Publication) {
    $target = $Publication.target
    if ((Get-PlanState $Repository -BasisOnlyFrom $State).basis -cne $State.basis -or
        (Get-PlanPublicationTarget $Repository ($target.protocol -ceq 'file')).address -cne $target.address) {
        Stop-PlanOperation 'The Git basis or verified origin changed. Review a fresh preview before pushing.' 'BLOCKED'
    }
    # Match the advertisement from this ordinary push. Git also checks the advertised old object on the server.
    $directory = [IO.Directory]::CreateTempSubdirectory('cirnet-master-push-')
    $hookPath = Join-Path $directory.FullName 'pre-push'
    try {
        Write-PlanGitHook $hookPath @"
#!/bin/sh
set -f
[ "`$1" = origin ] && [ "`$2" = "`$CIRNET_PLAN_REMOTE" ] || exit 1
IFS=' ' read -r local_ref local_oid remote_ref remote_oid extra || exit 1
[ -z "`$extra" ] && [ "`$local_oid" = "`$CIRNET_PLAN_NEW_OID" ] &&
  [ "`$remote_ref" = "$masterRef" ] && [ "`$remote_oid" = "`$CIRNET_PLAN_OLD_OID" ] || exit 1
if IFS= read -r extra; then exit 1; fi
exit 0
"@
        $guard = @{ directory = $directory.FullName; address = $target.address; old = $State.sync.published; new = $State.sync.head }
        $null = Invoke-PlanRemoteGit $Repository @('push', '--porcelain', '--no-follow-tags', '--no-signed',
            '--recurse-submodules=no', '--receive-pack=git-receive-pack', 'origin',
            "$($State.sync.head):$masterRef") $target.protocol $guard
    }
    finally {
        [IO.File]::Delete($hookPath)
        $directory.Delete()
    }
}

function Invoke-PlanPublication($Repository, [string]$Action, $Request, [bool]$Owner, [bool]$Isolated) {
    $fields = @('operation', 'recordIds')
    if ($Action -ceq 'Publish') { $fields += @('fingerprint', 'confirmOwner') }
    Assert-PlanFields $Request $fields "$Action request"
    if ($Action -ceq 'PreviewPublication') {
        return (Get-PlanPublicationPreview $Repository (Get-PlanState $Repository) $Request $Isolated).preview
    }
    if ($Request.Contains('confirmOwner') -and $Request['confirmOwner'] -isnot [bool]) {
        Stop-PlanOperation 'confirmOwner must be a boolean.'
    }
    if (-not ($Owner -or $Request['confirmOwner'])) {
        Stop-PlanOperation 'Publication requires explicit owner confirmation for the reviewed operation.' 'BLOCKED'
    }
    $worktreeLock = Lock-PlanWorktree $Repository.root
    try {
        $state = Get-PlanState $Repository
        $publication = Get-PlanPublicationPreview $Repository $state $Request $Isolated
        if ($Request['fingerprint'] -isnot [string] -or $Request['fingerprint'] -cne $publication.preview.fingerprint) {
            Stop-PlanOperation 'Publication scope or Git state changed. Review a fresh preview before confirming.' 'BLOCKED'
        }
        if ($publication.preview.operation -ceq 'commit') { Save-PlanPublication $Repository $state $publication }
        else { Send-PlanPublication $Repository $state $publication }
        Get-PlanSyncStatus $Repository (Get-PlanState $Repository)
    }
    finally {
        try { $worktreeLock.ReleaseMutex() }
        finally { $worktreeLock.Dispose() }
    }
}
