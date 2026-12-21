#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$manager = Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'scripts/development-plan.ps1'
$pwsh = (Get-Process -Id $PID).Path
$fixture = Join-Path (Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName ('planning-sync-' + [guid]::NewGuid().ToString('N'))
$author = Join-Path $fixture 'author'
$reader = Join-Path $fixture 'reader'
$remote = Join-Path $fixture 'remote.git'
$publicationRef = 'refs/heads/master'
$trackingRef = 'refs/remotes/origin/master'
$ledgerPath = 'management/development-plans.json'

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Invoke-FixtureGit([string]$Root, [string[]]$GitArgs) {
    $output = & git -C $Root -c user.name=Fixture -c user.email=fixture@example.invalid -c core.autocrlf=false @GitArgs
    if ($LASTEXITCODE -ne 0) { throw "Fixture Git failed ($($GitArgs[0]))." }
    $output
}

function Invoke-Plan([string]$Root, [string]$Action, $Request = $null, [string]$Status = 'PASS', [switch]$UseMasterWorkflow) {
    $arguments = @('-NoProfile', '-NonInteractive', '-File', $manager, '-Action', $Action, '-Repository', $Root)
    if (!$UseMasterWorkflow) { $arguments += '-Isolated' }
    $output = if ($null -eq $Request) { & $pwsh @arguments }
    else { $Request | ConvertTo-Json -Depth 15 -Compress | & $pwsh @arguments }
    $exitCode = $LASTEXITCODE
    $reply = $output | ConvertFrom-Json -AsHashtable
    Assert-True ($reply.status -ceq $Status) "Expected $Action $Status, got $output."
    $expectedCode = @{ PASS = 0; BLOCKED = 2; FAIL = 1 }[$Status]
    Assert-True ($exitCode -eq $expectedCode) "$Action exit code disagreed with its status."
    $reply
}

try {
    foreach ($directory in @($author, $remote)) {
        [void][IO.Directory]::CreateDirectory($directory)
    }
    Invoke-FixtureGit $author @('init', '--quiet', '--template=', '-b', 'master')
    Invoke-FixtureGit $author @('config', '--local', 'user.name', 'Fixture')
    Invoke-FixtureGit $author @('config', '--local', 'user.email', 'fixture@example.invalid')
    [void][IO.Directory]::CreateDirectory((Join-Path $author 'management'))
    [IO.File]::WriteAllText((Join-Path $author $ledgerPath), '{"schemaVersion":1,"records":[],"progress":[]}')
    $source = Join-Path $author 'source.txt'
    [IO.File]::WriteAllText($source, 'Committed source')
    Invoke-FixtureGit $author @('add', '--', 'source.txt')
    Invoke-FixtureGit $author @('commit', '--quiet', '-m', 'source before the canonical ledger')
    $preLedger = Invoke-FixtureGit $author @('rev-parse', 'HEAD')
    Invoke-FixtureGit $author @('add', '--', $ledgerPath)
    Invoke-FixtureGit $author @('commit', '--quiet', '-m', 'fixture base')
    Invoke-FixtureGit $remote @('init', '--quiet', '--bare', '--template=', '-b', 'master')
    $head = Invoke-FixtureGit $author @('rev-parse', 'HEAD')
    $local = (Invoke-Plan $author SyncStatus).result
    Assert-True ($local.state -ceq 'local' -and $local.destination -ceq $publicationRef) 'An originless master was not the local canonical branch.'
    $record = @{
        id = 'reviewed'; kind = 'plan'; title = 'Initial plan'; status = 'approved'
        repository = 'fixture'; revision = $head; paths = @('src')
        acceptanceCriteria = @(@{ id = 'check'; text = 'Inspect fixture output' })
    }
    $current = (Invoke-Plan $author List).result
    $current = (Invoke-Plan $author Save @{ basis = $current.basis; confirmOwner = $true; record = $record }).result
    $record.title = 'Revised plan'
    $current = (Invoke-Plan $author Save @{ basis = $current.basis; confirmOwner = $true; record = $record }).result
    $entry = @{
        id = 'actual-run'; summary = 'The agent inspected the fixture.'; status = 'verified'
        changes = @('Reviewed result'); repositoryRevision = $head
        evidence = @(@{
            criterionId = 'check'; observation = 'Observed successful result'; result = 'PASS'
            artifact = 'local-only.log'; sha256 = 'a' * 64
        })
    }
    $current = (Invoke-Plan $author RecordProgress @{ id = 'reviewed'; basis = $current.basis; entry = $entry }).result
    $draft = @{ id = 'local-draft'; kind = 'plan'; title = 'Unpublished draft' }
    $current = (Invoke-Plan $author Save @{ basis = $current.basis; confirmOwner = $true; record = $draft }).result
    [IO.File]::WriteAllText((Join-Path $author 'unrelated.txt'), 'Keep this in the original index only.')
    [IO.File]::WriteAllText((Join-Path $author 'local-only.log'), 'Keep this evidence local.')
    Invoke-FixtureGit $author @('add', '--', 'unrelated.txt')
    [IO.File]::WriteAllText($source, 'Uncommitted source edit')
    $staged = Invoke-FixtureGit $author @('diff', '--cached', '--raw')
    $stagedLedgerBytes = [IO.File]::ReadAllText((Join-Path $author $ledgerPath))

    $status = (Invoke-Plan $author SyncStatus).result
    Assert-True ($status.state -ceq 'modified' -and $status.canCommit -and $status.pendingRecordIds.Count -eq 2) 'Pending record changes were not visible.'
    $review = (Invoke-Plan $author PreviewPublication @{ operation = 'commit'; recordIds = @('reviewed') }).result
    Assert-True ($review.recordIds.Count -eq 1 -and $review.recordIds[0] -ceq 'reviewed' -and
        $review.changes[0].revisionCount -eq 2 -and $review.changes[0].progressCount -eq 1) 'The commit preview did not show exact pending scope.'
    $authorization = @{ operation = 'commit'; recordIds = @('reviewed'); fingerprint = $review.fingerprint }
    Invoke-Plan $author Publish $authorization BLOCKED | Out-Null
    $authorization.confirmOwner = $true
    $authorization.recordIds = @('local-draft')
    Invoke-Plan $author Publish $authorization BLOCKED | Out-Null
    $authorization.recordIds = @('reviewed')
    $prepared = (Invoke-Plan $author Publish $authorization).result.committedRevision
    Assert-True ($prepared -match '^[a-f0-9]{40}$') 'The publication did not report a prepared commit.'
    Assert-True ((Invoke-FixtureGit $author @('rev-parse', $publicationRef)) -ceq $prepared -and
        (Invoke-FixtureGit $author @('rev-parse', 'HEAD^')) -ceq $head) 'The selected commit did not advance master from its original parent.'
    Assert-True ((Invoke-FixtureGit $author @('diff', '--cached', '--raw')) -ceq $staged) 'The selected commit changed unrelated staged content.'
    Assert-True ([IO.File]::ReadAllText($source) -ceq 'Uncommitted source edit' -and
        (Invoke-FixtureGit $author @('show', 'HEAD:source.txt')) -ceq 'Committed source') 'The selected commit changed unrelated source.'
    Assert-True ([IO.File]::ReadAllText((Join-Path $author $ledgerPath)) -ceq $stagedLedgerBytes) 'The local ledger lost unselected work.'
    Assert-True ((Invoke-FixtureGit $author @('diff-tree', '--no-commit-id', '--name-only', '-r', $prepared)) -ceq $ledgerPath) 'The commit changed a path outside the ledger.'
    Assert-True (@(Invoke-FixtureGit $author @('ls-tree', '-r', '--name-only', $prepared)).Count -eq 2) 'The commit discarded part of the original Git tree.'
    $classify = Join-Path (Split-Path -Parent $manager) 'get-ci-change-scope.ps1'
    Invoke-Plan $author ValidateHistory @{ baseRevision = $head; revision = $prepared } | Out-Null
    Assert-True ((& $classify -Repository $author -Base $head -Head $prepared) -ceq 'management') 'Ledger-only range did not use management CI.'
    Assert-True ((& $classify -Repository $author -Base ('0' * 40) -Head $prepared) -ceq 'technical') 'An unavailable CI base skipped technical checks.'
    Assert-True ((& $classify -Repository $author -Base $prepared -Head $head) -ceq 'technical') 'A rewritten range skipped technical checks.'
    $status = (Invoke-Plan $author SyncStatus).result
    Assert-True ($status.pendingRecordIds.Count -eq 1 -and $status.pendingRecordIds[0] -ceq 'local-draft') 'Pending scope did not retain the unselected draft.'
    Invoke-Plan $author Export @{ publishedRevision = $prepared } BLOCKED | Out-Null

    Invoke-FixtureGit $author @('remote', 'add', 'origin', $remote)
    Invoke-FixtureGit $author @('push', '--quiet', 'origin', "${head}:$publicationRef")
    $pushReview = (Invoke-Plan $author PreviewPublication @{ operation = 'push' }).result
    Assert-True ($pushReview.destination -ceq $publicationRef -and $pushReview.committedRevision -ceq $prepared) 'Push preview did not bind the prepared snapshot and destination.'
    $push = @{ operation = 'push'; fingerprint = $pushReview.fingerprint }
    Invoke-Plan $author Publish $push BLOCKED | Out-Null
    $push.confirmOwner = $true
    $published = (Invoke-Plan $author Publish $push).result.publishedRevision
    Assert-True ($published -ceq $prepared -and (Invoke-FixtureGit $remote @('rev-parse', $publicationRef)) -ceq $published) 'The isolated remote did not receive the exact snapshot.'
    Assert-True ((Invoke-FixtureGit $remote @('for-each-ref', '--format=%(refname)')) -ceq $publicationRef) 'The push changed a ref outside publication scope.'

    Invoke-FixtureGit $fixture @('clone', '--quiet', '--no-local', $remote, $reader)
    Assert-True ((Invoke-Plan $reader SyncStatus).result.state -ceq 'published') 'A fresh master checkout did not report its published state.'
    Assert-True ((Invoke-FixtureGit $reader @('show', 'HEAD:source.txt')) -ceq 'Committed source') 'A fresh checkout lost the source tree.'
    Invoke-Plan $reader Export @{ publishedRevision = $preLedger } BLOCKED | Out-Null
    $listed = (Invoke-Plan $reader List @{ publishedRevision = $published } -UseMasterWorkflow).result
    $context = (Invoke-Plan $reader Context @{ id = 'reviewed'; publishedRevision = $published }).result
    $export = (Invoke-Plan $reader Export @{ publishedRevision = $published }).result
    Assert-True ($listed.records.Count -eq 1 -and $context.record.title -ceq 'Revised plan' -and
        $context.history.Count -eq 1 -and $context.history[0].record.title -ceq 'Initial plan' -and
        $context.progress.Count -eq 1 -and $context.progress[0].entry.id -ceq 'actual-run') 'The published reader lost history or progress, or received the unselected draft.'
    Assert-True ($export.authority -ceq 'published-master' -and $export.publishedRevision -ceq $published -and
        $export.ledger.progress[0].entry.evidence[0].artifact -ceq 'local-only.log' -and
        $context.progress[0].evidence[0].provenance.artifactStatus -ceq 'declared-sha256') 'Evidence reference provenance was lost or treated as remote availability.'
    Assert-True ((Invoke-Plan $reader List).result.records[0].id -ceq 'reviewed') 'Headless authoring read did not see the current shared plan.'

    Invoke-FixtureGit $author @('add', '--', $ledgerPath)
    Invoke-Plan $author PreviewPublication @{ operation = 'commit'; recordIds = @('local-draft') } BLOCKED | Out-Null
    Invoke-FixtureGit $author @('restore', '--staged', '--', $ledgerPath)

    Invoke-FixtureGit $author @('switch', '--quiet', '-c', 'unrelated-feature')
    Invoke-Plan $author List -Status BLOCKED -UseMasterWorkflow | Out-Null
    Invoke-Plan $author Read @{ id = 'reviewed'; publishedRevision = $published } -UseMasterWorkflow | Out-Null
    Invoke-Plan $author PreviewPublication @{ operation = 'commit'; recordIds = @('local-draft') } BLOCKED | Out-Null
    Invoke-FixtureGit $author @('switch', '--quiet', 'master')
    $draftReview = (Invoke-Plan $author PreviewPublication @{ operation = 'commit'; recordIds = @('local-draft') }).result
    $draftCommit = (Invoke-Plan $author Publish @{
        operation = 'commit'; recordIds = @('local-draft'); fingerprint = $draftReview.fingerprint; confirmOwner = $true
    }).result.committedRevision
    Assert-True ($draftCommit -cne $prepared -and (Invoke-Plan $author SyncStatus).result.state -ceq 'committed') 'A prepared update was not shown as committed.'
    $mixed = Invoke-FixtureGit $author @('commit-tree', "$draftCommit^{tree}", '-p', $draftCommit, '-p', $head, '-m', 'Unreviewed merge')
    Invoke-FixtureGit $author @('update-ref', $publicationRef, $mixed, $draftCommit)
    Invoke-Plan $author PreviewPublication @{ operation = 'push' } BLOCKED | Out-Null
    Invoke-FixtureGit $author @('update-ref', $publicationRef, $draftCommit, $mixed)
    $mixedTree = Invoke-FixtureGit $author @('write-tree')
    $technical = Invoke-FixtureGit $author @('commit-tree', $mixedTree, '-p', $draftCommit, '-m', 'Unreviewed source scope')
    Assert-True ((& $classify -Repository $author -Base $published -Head $technical) -ceq 'technical') 'Mixed ledger and source range skipped technical CI.'
    $technicalUndo = Invoke-FixtureGit $author @('commit-tree', "$draftCommit^{tree}", '-p', $technical, '-m', 'Revert technical fixture change')
    Assert-True ((& $classify -Repository $author -Base $published -Head $technicalUndo) -ceq 'technical') 'A reverted technical commit skipped technical CI.'
    Invoke-FixtureGit $author @('update-ref', $publicationRef, $technical, $draftCommit)
    $unpublished = (Invoke-Plan $author SyncStatus).result
    Assert-True (!$unpublished.canPush -and $unpublished.pushBlocker -like '*outside planning*') 'The management push offered unrelated committed source.'
    Invoke-Plan $author PreviewPublication @{ operation = 'push' } BLOCKED | Out-Null
    Invoke-FixtureGit $author @('update-ref', $publicationRef, $draftCommit, $technical)
    $stale = (Invoke-Plan $author PreviewPublication @{ operation = 'push' }).result
    $competitor = Invoke-FixtureGit $remote @('commit-tree', "$published^{tree}", '-p', $published, '-m', 'Concurrent remote change')
    Invoke-FixtureGit $remote @('update-ref', $publicationRef, $competitor, $published)
    Invoke-Plan $author Publish @{ operation = 'push'; fingerprint = $stale.fingerprint; confirmOwner = $true } BLOCKED | Out-Null
    Assert-True ((Invoke-FixtureGit $remote @('rev-parse', $publicationRef)) -ceq $competitor) 'A stale push overwrote another publisher.'
    Assert-True ((Invoke-Plan $author SyncStatus).result.committedRevision -ceq $draftCommit) 'The rejected push discarded the local candidate.'

    $rewritten = Invoke-FixtureGit $author @('commit-tree', "$head^{tree}", '-p', $prepared, '-m', 'Fixture rewrites ledger')
    Invoke-Plan $author ValidateHistory @{ baseRevision = $prepared; revision = $rewritten } FAIL | Out-Null
    $missing = Invoke-FixtureGit $author @('commit-tree', "$preLedger^{tree}", '-p', $prepared, '-m', 'Fixture removes ledger')
    Invoke-Plan $author ValidateHistory @{ baseRevision = $prepared; revision = $missing } BLOCKED | Out-Null
    $restored = Invoke-FixtureGit $author @('commit-tree', "$prepared^{tree}", '-p', $missing, '-m', 'Fixture restores ledger')
    Invoke-Plan $author ValidateHistory @{ baseRevision = $prepared; revision = $restored } BLOCKED | Out-Null

    $competingBundle = Join-Path $fixture 'competing.bundle'
    Invoke-FixtureGit $remote @('bundle', 'create', $competingBundle, $publicationRef)
    Invoke-FixtureGit $author @('bundle', 'unbundle', $competingBundle) | Out-Null
    Invoke-FixtureGit $author @('update-ref', $trackingRef, $competitor, $published)
    Assert-True ((Invoke-Plan $author SyncStatus).result.state -ceq 'conflicting') 'Divergent locally known publication refs did not report a conflict.'
    Invoke-Plan $author PreviewPublication @{ operation = 'push' } BLOCKED | Out-Null

    Invoke-FixtureGit $author @('remote', 'remove', 'origin')
    $basis = (Invoke-Plan $author List).result.basis
    Invoke-Plan $author Delete @{ id = 'local-draft'; basis = $basis; confirmOwner = $true } | Out-Null
    $preview = (Invoke-Plan $author PreviewLifecycle @{ operation = 'PermanentDelete'; recordIds = @('local-draft') }).result
    Assert-True (!$preview.canApply -and 'commit-trash-first' -cin $preview.blockers.relationship) 'Committed active history was removable before the Trash revision was committed.'
    $commit = (Invoke-Plan $author PreviewPublication @{ operation = 'commit'; recordIds = @('local-draft') }).result
    $trashCommit = (Invoke-Plan $author Publish @{
        operation = 'commit'; recordIds = @('local-draft'); fingerprint = $commit.fingerprint; confirmOwner = $true
    }).result.committedRevision
    $preview = (Invoke-Plan $author PreviewLifecycle @{ operation = 'PermanentDelete'; recordIds = @('local-draft') }).result
    Assert-True $preview.canApply 'The committed draft in Trash could not be permanently deleted.'
    Invoke-Plan $author PermanentDelete @{
        recordIds = $preview.recordIds; basis = $preview.basis; fingerprint = $preview.fingerprint; confirmOwner = $true
    } | Out-Null
    $commit = (Invoke-Plan $author PreviewPublication @{ operation = 'commit'; recordIds = @('local-draft') }).result
    Assert-True ($commit.changes[0].permanentlyDeleted -eq $true) 'Publication failed to identify the retired record.'
    $retirement = (Invoke-Plan $author Publish @{
        operation = 'commit'; recordIds = @('local-draft'); fingerprint = $commit.fingerprint; confirmOwner = $true
    }).result.committedRevision
    Invoke-Plan $author ValidateHistory @{ baseRevision = $draftCommit; revision = $retirement } | Out-Null
    $beforePurge = (Invoke-FixtureGit $author @('show', "$($trashCommit):$ledgerPath")) -join "`n" | ConvertFrom-Json -AsHashtable
    $afterPurge = (Invoke-FixtureGit $author @('show', "$($retirement):$ledgerPath")) -join "`n" | ConvertFrom-Json -AsHashtable
    Assert-True ($beforePurge.records.Count -eq 2 -and $afterPurge.records.Count -eq 1 -and
        'local-draft' -cin $afterPurge.retiredIds -and $afterPurge.progress.Count -eq 1) 'Permanent deletion rewrote history or dropped retained evidence.'
}
finally {
    $fixtureRoot = [IO.Path]::GetFullPath($fixture)
    $temporaryRoot = [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath([IO.Path]::GetTempPath()))
    if ([IO.Path]::GetDirectoryName($fixtureRoot) -ieq $temporaryRoot -and
        [IO.Path]::GetFileName($fixtureRoot) -match '^planning-sync-[a-f0-9]{32}$' -and [IO.Directory]::Exists($fixtureRoot)) {
        Remove-Item -LiteralPath $fixtureRoot -Recurse -Force
    }
}
Write-Host 'Planning synchronization tests passed.'
exit 0
