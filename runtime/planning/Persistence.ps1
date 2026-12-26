function Get-PlanReferencePaths($Record) {
    foreach ($path in $Record.references) { $path }
    if ($Record.specificationPath) { $Record.specificationPath }
}

function Get-PlanReferenceInputs($Ledger) {
    $paths = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $localOnly = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($row in $Ledger.records) {
        $record = $row.versions[-1].record
        $paths.UnionWith([string[]]$record.references)
        if ($record.specificationPath) { [void]$paths.Add($record.specificationPath) }
        foreach ($criterion in $record.acceptanceCriteria) {
            if ($criterion.Contains('referencePaths')) { $localOnly.UnionWith([string[]]$criterion.referencePaths) }
        }
    }
    @{ paths = $paths; localOnly = $localOnly }
}

function Get-LocalPlanReferences($Inputs, [string]$Root) {
    $references = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
    $missing = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($relative in $Inputs.paths) {
        try {
            $path = Resolve-ContinuityFile $Root $relative
            if ([IO.File]::Exists($path) -and [IO.FileInfo]::new($path).Length -le 16MB) {
                $references[$relative] = @{ source = 'management-worktree'; sha256 = Get-ContinuityFileDigest $path }
            }
            elseif ([IO.Directory]::Exists($path) -or [IO.File]::Exists($path)) {
                $references[$relative] = @{ source = 'unavailable' }
            }
            else { [void]$missing.Add($relative) }
        }
        catch { $references[$relative] = @{ source = 'unavailable' } }
    }
    foreach ($relative in $Inputs.localOnly) {
        if ($missing.Remove($relative)) { $references[$relative] = @{ source = 'unavailable' } }
    }
    if ($missing.Count) {
        # Read the index and HEAD once. An absent path known to the worktree is not an external reference.
        foreach ($argsForGit in @(@('ls-files', '-z'), @('ls-tree', '-r', '--name-only', '-z', 'HEAD'))) {
            foreach ($relative in (Get-GitRecords (Invoke-ContinuityGit $Root $argsForGit))) {
                if ($missing.Remove($relative)) { $references[$relative] = @{ source = 'unavailable' } }
            }
            if (!$missing.Count) { break }
        }
    }
    $references
}


function Get-PlanUpstreamRevision($Repository, [string]$Ref) {
    $symbolic = Invoke-ContinuityGit $Repository.root @('symbolic-ref', '--quiet', '--no-recurse', $Ref) @(0, 1, 128)
    if ($symbolic.Code -eq 0) { Stop-PlanOperation 'The Git upstream ref is symbolic and requires review.' 'BLOCKED' }
    $revision = (Invoke-ContinuityGit $Repository.root @('rev-parse', '--quiet', '--verify', $Ref) @(0, 1)).Text.Trim()
    if ($revision -and $revision -cnotmatch '^[0-9a-f]{40}\z') {
        Stop-PlanOperation 'The Git upstream ref has an unsupported object identity.' 'BLOCKED'
    }
    $revision
}

function Test-PlanAncestor($Repository, [string]$Ancestor, [string]$Descendant) {
    $Ancestor -ceq $Descendant -or
        (Invoke-ContinuityGit $Repository.root @('merge-base', '--is-ancestor', $Ancestor, $Descendant) @(0, 1)).Code -eq 0
}

function Get-PlanSyncRefs($Repository, [string]$Head, [string]$Branch, [switch]$SkipPosition) {
    $published = Get-PlanUpstreamRevision $Repository $upstreamRef
    $position = 'local'
    if ($Branch -cne $masterRef) {
        $position = 'other-branch'
    }
    elseif ($published -ceq $Head) {
        $position = 'published'
    }
    elseif ($published -and !$SkipPosition) {
        $position = if (Test-PlanAncestor $Repository $published $Head) { 'ahead' }
        elseif (Test-PlanAncestor $Repository $Head $published) { 'behind' }
        else { 'conflicting' }
    }
    @{ head = $Head; branch = $Branch; published = $published; position = $position; reason = '' }
}

function Get-CommitPlanLedger($Repository, [string]$Revision, [switch]$Required, $ValidatedLedger, [string]$ValidatedText) {
    $tree = (Invoke-ContinuityGit $Repository.root @('ls-tree', '-r', '-z', $Revision, '--', $ledgerPath)).Text
    if (-not $tree) {
        if ($Required) { Stop-PlanOperation 'The committed planning ledger is absent at the selected revision.' 'BLOCKED' }
        return @{ schemaVersion = 1; records = @(); progress = @() }
    }
    if ($tree -cnotmatch '^100644 blob [0-9a-f]{40}\tmanagement/development-plans\.json\x00\z') {
        Stop-PlanOperation 'The committed planning ledger must be a regular file.' 'BLOCKED'
    }
    $content = (Invoke-ContinuityGit $Repository.root @('cat-file', 'blob', "${Revision}:$ledgerPath") -RawOutput).Bytes
    $stream = [IO.MemoryStream]::new($content)
    try { $text = Read-PlanText $stream 16MB }
    finally { $stream.Dispose() }
    if ($null -ne $ValidatedLedger -and [string]::Equals($text, $ValidatedText, [StringComparison]::Ordinal)) {
        return $ValidatedLedger
    }
    $ledger = ConvertFrom-PlanJson $text
    Assert-PlanLedger $ledger
    $ledger
}

function Get-PlanProgressKey($Progress) {
    "$($Progress.planId)/$($Progress.entry.id)"
}

function Get-PlanRetirementBlockers($Before, $After, [string[]]$Ids) {
    $selected = [Collections.Generic.HashSet[string]]::new($Ids, [StringComparer]::Ordinal)
    $beforeIndex = Get-RecordIndex $Before
    foreach ($id in $Ids) {
        $row = $beforeIndex[$id]
        if (!$row) { continue }
        $checkpoint = $approval = $false
        foreach ($version in $row.versions) {
            $checkpoint = $checkpoint -or [bool]$version.record.checkpointKey
            $approval = $approval -or $version.record.status -ceq 'approved'
        }
        if ($checkpoint) { @{ id = $id; relationship = 'checkpoint' } }
        if ($approval) { @{ id = $id; relationship = 'approved-revision' } }
    }
    foreach ($event in $Before.progress) {
        if ($selected.Contains($event.planId)) {
            @{ id = $event.planId; relationship = 'progress-evidence'; sourceId = $event.entry.id }
        }
    }
    foreach ($row in $After.records) {
        foreach ($version in $row.versions) {
            $record = $version.record
            if ($selected.Contains([string]$record.parentId)) {
                @{ id = $record.parentId; relationship = 'child'; sourceId = $record.id; revisionNumber = $version.revisionNumber }
            }
            foreach ($id in $record.dependencies) {
                if ($selected.Contains($id)) {
                    @{ id = $id; relationship = 'dependent'; sourceId = $record.id; revisionNumber = $version.revisionNumber }
                }
            }
        }
    }
}

function Get-PlanLedgerDelta($Before, $After) {
    $previous = Get-RecordIndex $Before
    $current = Get-RecordIndex $After
    $changes = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
    $oldRetired = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    if ($Before.Contains('retiredIds')) { $oldRetired.UnionWith([string[]]$Before.retiredIds) }
    $newRetired = if ($After.Contains('retiredIds')) { $After.retiredIds }
    $allRetired = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    if ($newRetired) { $allRetired.UnionWith([string[]]$newRetired) }
    if (!$oldRetired.IsSubsetOf($allRetired)) { return }
    $retired = @(foreach ($id in $newRetired) { if (!$oldRetired.Contains($id)) { $id } })
    $retiredSet = [Collections.Generic.HashSet[string]]::new([string[]]$retired, [StringComparer]::Ordinal)
    if ($retired.Count -and (Get-PlanRetirementBlockers $Before $After $retired | Select-Object -First 1)) { return }
    foreach ($id in $retired) {
        $title = if ($previous.Contains($id)) { $previous[$id].versions[-1].record.title } else { $id }
        $changes[$id] = [ordered]@{
            id = $id; title = $title; revisionCount = 0; revisionNumbers = @(); progressCount = 0; progressIds = @()
            permanentlyDeleted = $true
        }
    }
    foreach ($id in $previous.psbase.Keys) {
        $old = $previous[$id].versions
        if ($retiredSet.Contains($id)) { continue }
        if (-not $current.Contains($id) -or $current[$id].versions.Count -lt $old.Count) { return }
        $versions = $current[$id].versions
        if ([object]::ReferenceEquals($old, $versions)) { continue }
        for ($i = 0; $i -lt $old.Count; $i++) {
            if (![object]::ReferenceEquals($old[$i], $versions[$i]) -and
                (Get-ContinuityValueHash $old[$i]) -cne (Get-ContinuityValueHash $versions[$i])) { return }
        }
    }
    foreach ($id in $current.psbase.Keys) {
        $count = if ($previous.Contains($id)) { $previous[$id].versions.Count } else { 0 }
        $latest = $current[$id].versions
        $newCount = $latest.Count - $count
        if ($newCount) {
            $changes[$id] = [ordered]@{
                id = $id; title = $latest[-1].record.title; revisionCount = $newCount
                revisionNumbers = @(($count + 1)..$latest.Count); progressCount = 0; progressIds = @()
            }
        }
    }
    $observed = [Collections.Generic.Dictionary[string, object]]::new([StringComparer]::Ordinal)
    foreach ($event in $After.progress) { $observed.Add((Get-PlanProgressKey $event), $event) }
    foreach ($event in $Before.progress) {
        $key = Get-PlanProgressKey $event
        if (-not $observed.ContainsKey($key) -or (![object]::ReferenceEquals($event, $observed[$key]) -and
            (Get-ContinuityValueHash $event) -cne (Get-ContinuityValueHash $observed[$key]))) { return }
        [void]$observed.Remove($key)
    }
    foreach ($event in $After.progress) {
        if (-not $observed.ContainsKey((Get-PlanProgressKey $event))) { continue }
        $id = $event.planId
        if (-not $changes.Contains($id)) {
            $changes[$id] = [ordered]@{
                id = $id; title = $current[$id].versions[-1].record.title; revisionCount = 0
                revisionNumbers = @(); progressCount = 0; progressIds = @()
            }
        }
        $changes[$id].progressCount++
        $changes[$id].progressIds += $event.entry.id
    }
    @{ changes = $changes; newProgress = $observed }
}

function Get-PublishedPlanState($Repository, $Revision) {
    if ($Revision -isnot [string] -or $Revision -cnotmatch '^[0-9a-f]{40}\z') {
        Stop-PlanOperation 'publishedRevision must be an exact lowercase 40-character Git commit ID.'
    }
    $known = Get-PlanUpstreamRevision $Repository $upstreamRef
    $present = (Invoke-ContinuityGit $Repository.root @('rev-parse', '--quiet', '--verify', "$Revision^{commit}") @(0, 1)).Text.Trim()
    if (-not $known -or $present -cne $Revision -or -not (Test-PlanAncestor $Repository $Revision $known)) {
        Stop-PlanOperation 'The exact commit is not available in the locally observed origin/master history.' 'BLOCKED'
    }
    @{
        basis = $null; ledger = Get-CommitPlanLedger $Repository $Revision -Required
        references = @{}; publishedRevision = $Revision; authority = 'published-master'
    }
}
function Get-PlanState($Repository, [switch]$SkipDelta, $BasisOnlyFrom, [string]$ValidatedHead) {
    $path = Resolve-ContinuityFile $Repository.root $ledgerPath
    $head = Get-ContinuityHead $Repository
    if (-not $head) { Stop-PlanOperation 'The selected Git worktree requires a committed HEAD.' 'BLOCKED' }
    $ref = (Invoke-ContinuityGit $Repository.root @('symbolic-ref', '--quiet', 'HEAD') @(0, 1)).Text.Trim()
    $stage = (Invoke-ContinuityGit $Repository.root @('ls-files', '--stage', '-z', '--', $ledgerPath)).Text
    if ($stage -and $stage -cnotmatch '^100(?:644|755) [a-f0-9]+ 0\tmanagement/development-plans\.json\x00\z') {
        Stop-PlanOperation 'The planning ledger has a Git conflict or unsupported index entry.' 'BLOCKED'
    }

    if ([IO.Directory]::Exists($path)) { Stop-PlanOperation 'The planning ledger path must be a regular file.' 'BLOCKED' }
    $exists = [IO.File]::Exists($path)
    if ($exists) {
        $stream = [IO.File]::Open($path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
            [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
        try {
            try { $raw = Read-PlanText $stream 16MB }
            finally { $stream.Dispose() }
            if ($null -eq $BasisOnlyFrom) {
                $ledger = ConvertFrom-PlanJson $raw
                $index = Assert-PlanLedger $ledger -PassThru
            }
        }
        catch {
            $detail = if ($_.Exception.Data.Contains('PlanStatus')) { $_.Exception.Message }
            else { 'Its structure could not be read.' }
            Stop-PlanOperation "The local planning ledger needs review. $detail" 'BLOCKED'
        }
    }
    else {
        $trackedAtHead = (Invoke-ContinuityGit $Repository.root @('ls-tree', '-z', 'HEAD', '--', $ledgerPath)).Text
        if ($stage -or $trackedAtHead) { Stop-PlanOperation 'The tracked planning ledger is missing from the worktree.' 'BLOCKED' }
        $raw = ''
        $ledger = [ordered]@{ schemaVersion = 1; records = @(); progress = @() }
        $index = Get-RecordIndex $ledger
    }
    # A basis recheck rereads the bytes, Git refs/index and reference contents.
    # An identical ledger provides the same validated reference inputs even if the candidate was edited in memory.
    if ($null -ne $BasisOnlyFrom) {
        if (![string]::Equals($raw, $BasisOnlyFrom.raw, [StringComparison]::Ordinal)) {
            return @{ basis = $null }
        }
        $referenceInputs = $BasisOnlyFrom.referenceInputs
    } else { $referenceInputs = Get-PlanReferenceInputs $ledger }
    $refs = Get-PlanSyncRefs $Repository $head $ref -SkipPosition:($SkipDelta -or $null -ne $BasisOnlyFrom)
    $references = Get-LocalPlanReferences $referenceInputs $Repository.root
    $basis = Get-ContinuityValueHash @{
        root = $Repository.root
        references = $references
        head = $head
        ref = $ref
        index = $stage
        bytes = Get-ContinuityTextHash $raw
        exists = $exists
        published = $refs.published
    }
    if ($null -ne $BasisOnlyFrom) { return @{ basis = $basis } }
    # A post-write read needs the new worktree validated. Its immutable HEAD ledger was
    # already checked by the same operation, unless HEAD has changed in the meantime.
    $baseLedger = if (!$SkipDelta -or $head -cne $ValidatedHead) {
        Get-CommitPlanLedger $Repository $head -ValidatedLedger $ledger -ValidatedText $raw
    }
    $delta = if (!$SkipDelta) {
        if ([object]::ReferenceEquals($baseLedger, $ledger)) {
            @{ changes = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
               newProgress = [Collections.Generic.Dictionary[string, object]]::new([StringComparer]::Ordinal) }
        } else { Get-PlanLedgerDelta $baseLedger $ledger }
    }
    @{
        path = $path; basis = $basis; exists = $exists; ledger = $ledger; index = $index; references = $references
        raw = $raw; referenceInputs = $referenceInputs
        authority = 'working-ledger'; publishedRevision = $null; sync = $refs; baseLedger = $baseLedger; delta = $delta
    }
}

function Assert-PlanWriteScope($Repository, [bool]$Isolated) {
    $origins = @(Get-ContinuityLocalOrigin $Repository)
    if ($Isolated) {
        if ($origins.Count) { Stop-PlanOperation 'Isolated writes require an originless Git worktree.' 'BLOCKED' }
    }
    else {
        $branch = (Invoke-ContinuityGit $Repository.root @('symbolic-ref', '--quiet', 'HEAD') @(0, 1)).Text.Trim()
        if ($branch -cne $masterRef) {
            Stop-PlanOperation 'Open the canonical master worktree to edit planning records.' 'BLOCKED'
        }
        if ($origins.Count -ne 1 -or $origins[0] -notmatch '^(?:https://github\.com/|git@github\.com:|ssh://git@github\.com/)cirnetlab/cirnet-(?:devkit|testing|rules)(?:\.git)?/?\z') {
            Stop-PlanOperation 'Writes require the verified CIRNET DevKit Git origin or an explicit isolated worktree.' 'BLOCKED'
        }
        $ledgerEntry = Invoke-ContinuityGit $Repository.root @('ls-tree', '-z', 'HEAD', '--', $ledgerPath)
        if ($ledgerEntry.Text -cnotmatch '^100644 blob [a-f0-9]+\tmanagement/development-plans\.json\x00\z') {
            Stop-PlanOperation 'The selected checkout lacks the committed Development Management ledger.' 'BLOCKED'
        }
    }
    $ignored = Invoke-ContinuityGit $Repository.root @('check-ignore', '--no-index', '--quiet', '--', "./$ledgerPath") @(0, 1)
    if ($ignored.Code -eq 0) { Stop-PlanOperation 'The planning ledger must remain Git-trackable.' 'BLOCKED' }
}

function Lock-PlanWorktree([string]$Root) {
    $key = if ($IsWindows) { $Root.ToUpperInvariant() } else { $Root }
    $hash = Get-ContinuityTextHash $key
    $mutex = [Threading.Mutex]::new($false, "cirnet-development-plans-$hash")
    try {
        try { $acquired = $mutex.WaitOne(5000) }
        catch [Threading.AbandonedMutexException] { $acquired = $true }
        if (-not $acquired) { Stop-PlanOperation 'Another planning operation owns this worktree. Refresh and retry.' 'BLOCKED' }
        $mutex
    }
    catch { $mutex.Dispose(); throw }
}

function Write-PlanState($Repository, $State) {
    $contents = $utf8.GetBytes((ConvertTo-Json -InputObject $State.ledger -Depth 16) + [char]10)
    if ($contents.Length -gt 16MB) { Stop-PlanOperation 'The planning ledger has reached its size limit.' 'BLOCKED' }
    $directory = [IO.Path]::GetDirectoryName($State.path)
    [void][IO.Directory]::CreateDirectory($directory)
    $target = Resolve-ContinuityFile $Repository.root $ledgerPath
    $staged = [IO.Path]::Combine($directory, ".development-plans-$([guid]::NewGuid().ToString('N')).tmp")
    $opened = $false
    try {
        $stream = [IO.File]::Open($staged, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
        $opened = $true
        try {
            $stream.Write($contents, 0, $contents.Length)
            $stream.Flush($true)
        }
        finally { $stream.Dispose() }
        if ((Get-PlanState $Repository -BasisOnlyFrom $State).basis -cne $State.basis) {
            Stop-PlanOperation 'The ledger or Git basis changed during the write. Refresh and retry.' 'BLOCKED'
        }
        [IO.File]::Move($staged, $target, $State.exists)
        $opened = $false
    }
    finally {
        if ($opened) { [IO.File]::Delete($staged) }
    }
    Get-PlanState $Repository -SkipDelta -ValidatedHead $State.sync.head
}
