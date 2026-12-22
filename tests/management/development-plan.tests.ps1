#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
# Expected native failures are checked against the exact CLI exit contract below.
$PSNativeCommandUseErrorActionPreference = $false

$manager = Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'scripts/development-plan.ps1'
$pwsh = (Get-Process -Id $PID).Path
$temp = [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath([IO.Path]::GetTempPath()))
if ($IsWindows) {
    # Packaged Windows hosts can return a temporary path with different component casing.
    $resolved = [IO.Path]::GetPathRoot($temp)
    $components = $temp.Substring($resolved.Length).Split([IO.Path]::DirectorySeparatorChar)
    foreach ($component in $components) {
        $resolved = [IO.Directory]::EnumerateDirectories($resolved, $component) |
            Where-Object { [IO.Path]::GetFileName($_) -ieq $component } | Select-Object -First 1
    }
    $temp = $resolved
}
$fixture = Join-Path $temp ('development-plan-test-' + [guid]::NewGuid().ToString('N'))
$ledger = Join-Path $fixture 'management/development-plans.json'

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Invoke-FixtureGit([string[]]$GitArgs) {
    $output = & git -C $fixture -c "core.hooksPath=$fixture/absent-hooks" -c core.autocrlf=false -c commit.gpgsign=false @GitArgs
    if ($LASTEXITCODE -ne 0) { throw "Fixture Git failed ($($GitArgs[0]))." }
    $output
}

function Invoke-Plan([string]$Action, $Request, [string]$Status = 'PASS', [switch]$Normal) {
    $invokeArgs = @('-NoProfile', '-NonInteractive', '-File', $manager, '-Action', $Action, '-Repository', $fixture)
    if (-not $Normal) { $invokeArgs += '-Isolated' }
    $output = if ($null -eq $Request) { & $pwsh @invokeArgs }
    else { (ConvertTo-Json -InputObject $Request -Depth 12 -Compress) | & $pwsh @invokeArgs }
    $exitCode = $LASTEXITCODE
    $reply = $output | ConvertFrom-Json -AsHashtable
    Assert-True ($reply.schemaVersion -eq 1 -and $reply.status -ceq $Status) "Expected $Action $Status, got $output."
    $expectedExit = @{PASS=0;FAIL=1;BLOCKED=2}[$Status]
    Assert-True ($exitCode -eq $expectedExit) "$Action exit $exitCode disagreed with status $Status."
    $reply
}

function Save-Plan([string]$Basis, $Record, [string]$Status = 'PASS') {
    Invoke-Plan Save @{ basis = $Basis; confirmOwner = $true; record = $Record } $Status
}

function Invoke-CompetingSaves([string]$Basis) {
    $competitors = [Collections.Generic.List[object]]::new()
    try {
        foreach ($id in @('first-writer', 'second-writer')) {
            $request = @{ basis = $Basis; confirmOwner = $true; record = @{ id = $id; kind = 'plan'; title = $id } }
            $requestPath = Join-Path $fixture "$id.json"
            [IO.File]::WriteAllText($requestPath, (ConvertTo-Json -InputObject $request -Depth 8 -Compress))
            $config = [Diagnostics.ProcessStartInfo]::new($pwsh)
            $config.UseShellExecute = $false
            $config.RedirectStandardOutput = $true
            foreach ($arg in @('-NoProfile', '-NonInteractive', '-File', $manager, '-Action', 'Save',
                '-Repository', $fixture, '-Isolated', '-RequestFile', $requestPath)) {
                $config.ArgumentList.Add($arg)
            }
            $process = [Diagnostics.Process]::Start($config)
            $competitors.Add(@{ process = $process; output = $process.StandardOutput.ReadToEndAsync() })
        }
        foreach ($competitor in $competitors) {
            Assert-True ($competitor.process.WaitForExit(30000)) 'The competing save did not finish.'
            ($competitor.output.GetAwaiter().GetResult() | ConvertFrom-Json -AsHashtable).status
        }
    }
    finally {
        foreach ($competitor in $competitors) {
            if (-not $competitor.process.HasExited) { $competitor.process.Kill($true) }
            $competitor.process.Dispose()
        }
    }
}

try {
    [void][IO.Directory]::CreateDirectory($fixture)
    Invoke-FixtureGit @('init', '--quiet', '--template=', '-b', 'main')
    Invoke-FixtureGit @('-c', 'user.name=Fixture', '-c', 'user.email=fixture@example.invalid', 'commit', '--quiet', '--allow-empty', '-m', 'development plan fixture')
    $head = Invoke-FixtureGit @('rev-parse', 'HEAD')
    Assert-True ([IO.File]::Exists($manager)) 'Development plan backend is missing.'
    $empty = (Invoke-Plan List $null).result
    Assert-True ($empty.records.Count -eq 0 -and $empty.progress.Count -eq 0) 'The new store is empty.'
    Assert-True (-not [IO.Directory]::Exists((Split-Path -Parent $ledger))) 'List created the store.'
    Assert-True ($empty.authority -ceq 'working-ledger') 'The planning authority must resolve to the working ledger.'

    $roadmap = [ordered]@{ id = 'fixture-roadmap'; kind = 'roadmap'; title = 'Organization roadmap'; status = 'approved'; order = 10 }
    Invoke-Plan Save @{ basis = $empty.basis; record = $roadmap } BLOCKED | Out-Null
    Invoke-Plan Save @{ basis = $empty.basis; confirmOwner = $true; record = $roadmap } BLOCKED -Normal | Out-Null
    $savedRoadmap = (Save-Plan $empty.basis $roadmap).result
    Assert-True ($savedRoadmap.recordMeta.revisionNumber -eq 1) 'First revision has the wrong number.'
    $milestone = [ordered]@{ id = 'fixture-milestone'; kind = 'milestone'; title = 'Milestone'; parentId = 'fixture-roadmap'; status = 'approved' }
    Save-Plan $empty.basis $milestone BLOCKED | Out-Null
    $savedMilestone = (Save-Plan $savedRoadmap.basis $milestone).result

    $reference = Join-Path $fixture 'fixture-spec.md'
    [IO.File]::WriteAllText($reference, '# reviewed specification')
    $plan = [ordered]@{
        id = 'fixture-plan'; kind = 'plan'; title = 'Check fixture behavior'; parentId = 'fixture-milestone'
        repository = 'cirnet-testing-fixture'; revision = $head; paths = @('src'); status = 'approved'
        references = @('en/rules/coding.md'); specification = 'fixture-spec.md'; checkpointKey = 'fixture-task'
        dependencies = @('fixture-milestone')
        requirements = @(@{ id = 'r-a'; text = 'Requirement A' }, @{ id = 'r-b'; text = 'Requirement B' })
        acceptanceCriteria = @(
            @{ id = 'a'; text = 'Check A'; requirementIds = @('r-a') }
            @{ id = 'b'; text = 'Check B'; requirementIds = @('r-b') }
        )
    }
    $savedPlan = (Save-Plan $savedMilestone.basis $plan).result
    Assert-True ($savedPlan.record.scope -ceq 'repository') 'A referenced specification changed the plan scope.'
    $planningView = (Invoke-Plan List @{}).result.planningState.planMetrics | Where-Object id -CEQ 'fixture-plan'
    Assert-True ($planningView.state -ceq 'not-started' -and $planningView.criteriaUnverified -eq 2) 'A plan without progress was not classified as not started.'
    $context = (Invoke-Plan Context @{ id = 'fixture-plan' }).result
    Assert-True ($context.approvedScope.revision -ceq $head -and $context.record.checkpointKey -ceq 'fixture-task') 'Headless context omitted scope or checkpoint.'
    Assert-True ($context.references[0] -ceq 'en/rules/coding.md') 'Applicable references were omitted.'
    $roadmapContext = (Invoke-Plan Context @{ id = 'fixture-roadmap' }).result
    Assert-True ($roadmapContext.approvedPlans.Count -eq 1 -and $roadmapContext.approvedPlans[0].id -ceq 'fixture-plan') 'Approved roadmap did not resolve descendant plans.'

    $entry = @{
        id = 'fixture-work'; summary = 'Observed both checks'; status = 'verified'; changes = @('Ran fixture checks')
        decisions = @('Kept approved scope'); blockers = @('Owner review pending')
        evidence = @(
            @{ criterionId = 'a'; observation = 'Observed A'; result = 'PASS' }
            @{ criterionId = 'b'; observation = 'Observed B'; result = 'PASS' }
        )
    }
    $entry.acceptance = 'accepted'
    Invoke-Plan RecordProgress @{ id = 'fixture-plan'; basis = $savedPlan.basis; entry = $entry } FAIL | Out-Null
    $entry.Remove('acceptance')
    $progress = (Invoke-Plan RecordProgress @{ id = 'fixture-plan'; basis = $savedPlan.basis; entry = $entry }).result
    Assert-True ($progress.progress.Count -eq 1 -and $progress.progress[0].evidence[0].applicable -and $progress.progress[0].evidence[1].applicable) 'Progress evidence did not bind to applicable criteria.'
    Assert-True ($progress.progress[0].evidence[0].provenance.source -ceq 'self-reported' -and
        $progress.progress[0].evidence[0].provenance.artifactStatus -ceq 'unattached') 'Evidence provenance was conflated with applicability.'
    $retry = (Invoke-Plan RecordProgress @{ id = 'fixture-plan'; basis = $savedPlan.basis; entry = $entry }).result
    Assert-True ($retry.basis -ceq $progress.basis -and $retry.progress.Count -eq 1) 'An exact progress retry created a duplicate.'
    $entry.summary = 'Modified duplicate'
    Invoke-Plan RecordProgress @{ id = 'fixture-plan'; basis = $progress.basis; entry = $entry } BLOCKED | Out-Null

    $plan.title = 'Reordered fixture plan'
    $plan.order = 20
    $reordered = (Save-Plan $progress.basis $plan).result
    Assert-True ($reordered.affectedEvidence.Count -eq 0) 'Title or order invalidated existing evidence.'
    $planningView = (Invoke-Plan List @{}).result.planningState.planMetrics | Where-Object id -CEQ 'fixture-plan'
    Assert-True ($planningView.state -ceq 'verified' -and $planningView.criteriaPassed -eq 2) 'Current plan evidence was lost after an editorial change.'
    $plan.requirements[0].text = 'Amended requirement A'
    $revised = (Save-Plan $reordered.basis $plan).result
    Assert-True ($revised.affectedEvidence.Count -eq 1 -and $revised.affectedEvidence[0].criterionId -ceq 'a') 'A linked amendment did not identify only affected evidence.'
    Assert-True ($revised.amendment.fromRevision -eq 2 -and $revised.amendment.changedCriteria.Count -eq 1 -and
        $revised.amendment.changedCriteria[0] -ceq 'a') 'A material amendment did not report its affected acceptance criterion.'

    Assert-True (-not $revised.progress[0].evidence[0].applicable -and $revised.progress[0].evidence[1].applicable) 'A retained observation was dropped or invalidated too broadly.'
    $planningView = (Invoke-Plan List @{}).result.planningState.planMetrics | Where-Object id -CEQ 'fixture-plan'
    Assert-True ($planningView.state -ceq 'reverification-needed' -and $planningView.criteriaStale -eq 1 -and $planningView.criteriaPassed -eq 1) 'The shared planning state invalidated the wrong criteria.'
    Assert-True ($revised.history.Count -eq 2 -and $revised.history[0].record.title -ceq 'Check fixture behavior') 'Previous plan revisions were lost.'
    Assert-True ($revised.history[0].record.requirements[0].text -ceq 'Requirement A') 'Previous requirements were overwritten.'

    $milestone.description = 'Material amendment to the approved dependency'
    Save-Plan $revised.basis $milestone | Out-Null
    $dependent = (Invoke-Plan Read @{ id = 'fixture-plan' }).result
    Assert-True ($dependent.affectedEvidence.Count -eq 2) 'A material dependency amendment kept earlier evidence applicable.'
    $milestone.Remove('description') | Out-Null
    Save-Plan $dependent.basis $milestone | Out-Null
    [IO.File]::WriteAllText($reference, '# changed specification at the same path')
    $referenced = (Invoke-Plan Read @{ id = 'fixture-plan' }).result
    Assert-True ($referenced.affectedEvidence.Count -eq 2) 'Changed specification bytes kept earlier evidence applicable.'
    Assert-True ($referenced.progress[0].evidence[1].provenance.source -ceq 'self-reported') 'The stale observation lost its original provenance.'
    [IO.File]::WriteAllText($reference, '# reviewed specification')
    $revised = (Invoke-Plan Read @{ id = 'fixture-plan' }).result
    Assert-True ($revised.affectedEvidence.Count -eq 1) 'Restoring the exact material inputs did not recover unaffected evidence.'

    $standalone = @{ id = 'standalone'; kind = 'plan'; title = 'Standalone plan'; order = 1 }
    $standaloneResult = (Save-Plan $revised.basis $standalone).result
    Assert-True ($null -eq $standaloneResult.record.parentId -and $standaloneResult.record.specification -ceq '') 'The store required a task, specification or hierarchy for a standalone plan.'
    Invoke-Plan Context @{ id = 'standalone' } BLOCKED | Out-Null
    $standalone.dependencies = @('fixture-plan')
    $standaloneResult = (Save-Plan $standaloneResult.basis $standalone).result
    $plan.dependencies = @('standalone')
    Save-Plan $standaloneResult.basis $plan FAIL | Out-Null
    $standalone.paths = @('../outside')
    Save-Plan $standaloneResult.basis $standalone FAIL | Out-Null
    $catalog = (Invoke-Plan List $null).result
    Assert-True ($catalog.progress.Count -eq 1 -and $catalog.progress[0].entry.decisions[0] -ceq 'Kept approved scope') 'The common progress/changelog omitted actual agent updates.'
    Assert-True ($catalog.basis -ceq $standaloneResult.basis) 'A rejected mutation changed the store.'
    Assert-True ((Invoke-FixtureGit @('rev-parse', 'HEAD')) -ceq $head -and -not (Invoke-FixtureGit @('diff', '--cached', '--name-only'))) 'The backend committed or staged records.'

    $outcomes = @(Invoke-CompetingSaves $catalog.basis)
    Assert-True ($outcomes.Count -eq 2 -and 'PASS' -cin $outcomes -and 'BLOCKED' -cin $outcomes) 'Two writers with the same exact basis did not produce one winner.'
    $catalog = (Invoke-Plan List $null).result
    Assert-True (@($catalog.records | Where-Object { $_.id -in @('first-writer', 'second-writer') }).Count -eq 1) 'The losing write reached disk.'

    $impact = (Invoke-Plan PreviewLifecycle @{ id = 'fixture-roadmap'; operation = 'Delete' }).result
    Assert-True (-not $impact.canApply -and $impact.blockers[0].id -ceq 'fixture-milestone' -and
        $impact.blockers[0].relationship -ceq 'child') 'A roadmap preview missed an active child.'
    $impact = (Invoke-Plan PreviewLifecycle @{ id = 'fixture-plan'; operation = 'Delete' }).result
    Assert-True (-not $impact.canApply -and $impact.blockers[0].relationship -ceq 'dependent' -and
        $impact.blockers[0].id -ceq 'standalone') 'A plan preview missed an active dependent.'
    Invoke-Plan Delete @{ id = 'fixture-plan'; basis = $impact.basis; confirmOwner = $true } BLOCKED | Out-Null
    Invoke-Plan Archive @{ id = 'standalone'; basis = $impact.basis } BLOCKED | Out-Null
    Invoke-Plan Archive @{ id = 'standalone'; basis = $revised.basis; confirmOwner = $true } BLOCKED | Out-Null
    $archived = (Invoke-Plan Archive @{ id = 'standalone'; basis = $impact.basis; confirmOwner = $true }).result
    Assert-True ($archived.lifecycle -ceq 'archived') 'Archive did not append an inactive revision.'
    $deleted = (Invoke-Plan Delete @{ id = 'fixture-plan'; basis = $archived.basis; confirmOwner = $true }).result
    Assert-True ($deleted.lifecycle -ceq 'deleted' -and $deleted.history.Count -eq $revised.history.Count + 1 -and
        $deleted.progress[0].entry.id -ceq $entry.id) 'Soft delete lost a revision or progress.'
    Invoke-Plan Context @{ id = 'fixture-plan' } BLOCKED | Out-Null
    Invoke-Plan RecordProgress @{ id = 'fixture-plan'; basis = $deleted.basis; entry = $entry } BLOCKED | Out-Null
    $plan.dependencies = @()
    Save-Plan $deleted.basis $plan BLOCKED | Out-Null
    $active = (Invoke-Plan List $null).result
    Assert-True ('fixture-plan' -cnotin $active.records.id -and 'standalone' -cnotin $active.records.id -and
        $active.progress.Count -eq 1) 'Working catalog either included inactive records or lost the changelog.'
    $all = (Invoke-Plan List @{ includeInactive = $true }).result
    Assert-True (@($all.records | Where-Object lifecycle -CNE 'active').Count -eq 2) 'The recovery catalog did not list both inactive records.'
    $archivedMilestone = (Invoke-Plan Archive @{ id = 'fixture-milestone'; basis = $deleted.basis; confirmOwner = $true }).result
    $deletedRoadmap = (Invoke-Plan Delete @{ id = 'fixture-roadmap'; basis = $archivedMilestone.basis; confirmOwner = $true }).result
    $restoreImpact = (Invoke-Plan PreviewLifecycle @{ id = 'fixture-plan'; operation = 'Restore' }).result
    Assert-True (-not $restoreImpact.canApply -and $restoreImpact.blockers[0].relationship -ceq 'parent') 'Restore allowed an inactive parent.'
    $restoreImpact = (Invoke-Plan PreviewLifecycle @{ id = 'standalone'; operation = 'Restore' }).result
    Assert-True (-not $restoreImpact.canApply -and $restoreImpact.blockers[0].relationship -ceq 'dependency') 'Restore allowed an inactive dependency.'
    $basis = $deletedRoadmap.basis
    foreach ($id in @('fixture-roadmap', 'fixture-milestone', 'fixture-plan', 'standalone')) {
        $restored = (Invoke-Plan Restore @{ id = $id; basis = $basis; confirmOwner = $true }).result
        Assert-True ($restored.lifecycle -ceq 'active' -and $restored.history[-1].lifecycle -cin @('archived', 'deleted')) 'Restore did not preserve lifecycle history.'
        $basis = $restored.basis
    }
    $context = (Invoke-Plan Context @{ id = 'fixture-plan' }).result
    Assert-True ($context.record.status -ceq 'approved' -and $context.progress.Count -eq 1 -and
        $context.affectedEvidence.Count -eq $revised.affectedEvidence.Count) 'Restore lost approval or changed existing evidence applicability.'
    $lifecycleBasis = $context.basis
    $candidates = @(
        @{ id = 'purge-parent'; kind = 'roadmap'; title = 'Disposable parent' }
        @{ id = 'purge-child'; kind = 'milestone'; title = 'Disposable child'; parentId = 'purge-parent' }
        @{ id = 'purge-checkpoint'; kind = 'plan'; title = 'Checkpoint reference'; checkpointKey = 'fixture-task' }
    )
    foreach ($candidate in $candidates) { $lifecycleBasis = (Save-Plan $lifecycleBasis $candidate).result.basis }
    $oldReference = @{ id = 'purge-reference'; kind = 'plan'; title = 'Historical dependency'; dependencies = @('purge-child') }
    $lifecycleBasis = (Save-Plan $lifecycleBasis $oldReference).result.basis
    $oldReference.dependencies = @()
    $lifecycleBasis = (Save-Plan $lifecycleBasis $oldReference).result.basis
    $lifecycleBasis = (Invoke-Plan Archive @{ id = 'purge-checkpoint'; basis = $lifecycleBasis; confirmOwner = $true }).result.basis
    foreach ($id in @('purge-child', 'purge-parent', 'purge-checkpoint', 'standalone', 'fixture-plan')) {
        $lifecycleBasis = (Invoke-Plan Delete @{ id = $id; basis = $lifecycleBasis; confirmOwner = $true }).result.basis
    }
    function Preview-PermanentDelete([string[]]$Ids) {
        (Invoke-Plan PreviewLifecycle @{ operation = 'PermanentDelete'; recordIds = $Ids }).result
    }
    $preview = Preview-PermanentDelete @('purge-parent')
    Assert-True (!$preview.canApply -and 'child' -cin $preview.blockers.relationship) 'A retained child in Trash did not protect its parent.'
    $preview = Preview-PermanentDelete @('purge-parent', 'purge-child')
    Assert-True (!$preview.canApply -and 'dependent' -cin $preview.blockers.relationship) 'A historical dependency did not protect its target.'
    $preview = Preview-PermanentDelete @('purge-checkpoint', 'fixture-plan')
    Assert-True (!$preview.canApply -and 'checkpoint' -cin $preview.blockers.relationship -and
        'approved-revision' -cin $preview.blockers.relationship -and 'progress-evidence' -cin $preview.blockers.relationship) 'A protected batch omitted checkpoint, revision or evidence blockers.'
    $beforeDelete = [IO.File]::ReadAllText($ledger)
    Invoke-Plan PermanentDelete @{ recordIds = $preview.recordIds; basis = $preview.basis; fingerprint = $preview.fingerprint; confirmOwner = $true } BLOCKED | Out-Null
    Assert-True ([IO.File]::ReadAllText($ledger) -ceq $beforeDelete) 'A blocked batch changed the ledger.'
    $lifecycleBasis = (Invoke-Plan Restore @{ id = 'fixture-plan'; basis = $lifecycleBasis; confirmOwner = $true }).result.basis
    $lifecycleBasis = (Invoke-Plan Restore @{ id = 'standalone'; basis = $lifecycleBasis; confirmOwner = $true }).result.basis
    $lifecycleBasis = (Invoke-Plan Archive @{ id = 'purge-reference'; basis = $lifecycleBasis; confirmOwner = $true }).result.basis
    $preview = Preview-PermanentDelete @('purge-parent', 'purge-child', 'purge-reference')
    Assert-True ($preview.canApply -and $preview.records.Count -eq 3 -and
        'archived' -cin $preview.records.lifecycle -and 'deleted' -cin $preview.records.lifecycle) 'A mixed-state batch with its complete reference chain was blocked.'
    $request = @{ recordIds = $preview.recordIds; basis = $preview.basis; fingerprint = $preview.fingerprint }
    Invoke-Plan PermanentDelete $request BLOCKED | Out-Null
    $request.confirmOwner = $true
    $request.recordIds = @('purge-reference')
    Invoke-Plan PermanentDelete $request BLOCKED | Out-Null
    $request.recordIds = $preview.recordIds
    $lifecycleBasis = (Save-Plan $lifecycleBasis @{ id = 'purge-single'; kind = 'plan'; title = 'Disposable standalone plan' }).result.basis
    Invoke-Plan PermanentDelete $request BLOCKED | Out-Null
    $preview = Preview-PermanentDelete $request.recordIds
    $request.basis = $preview.basis
    $request.fingerprint = $preview.fingerprint
    $removed = (Invoke-Plan PermanentDelete $request).result
    Assert-True ($removed.removedRecordIds.Count -eq 3) 'The confirmed batch was not fully removed.'
    $protected = Preview-PermanentDelete @('fixture-roadmap')
    Assert-True (!$protected.canApply -and 'approved-revision' -cin $protected.blockers.relationship) 'An approved roadmap lost retirement protection.'
    $preview = Preview-PermanentDelete @('purge-single')
    Assert-True ($preview.canApply -and $preview.records[0].lifecycle -ceq 'active' -and
        $preview.records[0].revisionCount -eq 1) 'An eligible active draft required a recoverable transition.'
    $removed = (Invoke-Plan PermanentDelete @{ recordIds = $preview.recordIds; basis = $preview.basis; fingerprint = $preview.fingerprint; confirmOwner = $true }).result
    Assert-True ($removed.removedRecordIds.Count -eq 1) 'The confirmed single record was not removed.'
    $remaining = (Invoke-Plan List @{ includeInactive = $true }).result
    Assert-True (@($remaining.records.id | Where-Object { $_ -cin @('purge-parent', 'purge-child', 'purge-reference', 'purge-single') }).Count -eq 0) 'Removed records returned on reload.'
    Invoke-Plan Read @{ id = 'purge-child' } BLOCKED | Out-Null
    Save-Plan $remaining.basis $candidates[0] BLOCKED | Out-Null
    $catalog = (Invoke-Plan List $null).result

    [IO.File]::AppendAllText($ledger, [Environment]::NewLine)
    $plan.dependencies = @()
    Save-Plan $catalog.basis $plan BLOCKED | Out-Null
    Assert-True ((Invoke-Plan List $null).result.basis -cne $catalog.basis) 'A direct working-tree edit did not advance the exact basis.'

    $sharedReference = Join-Path $fixture 'shared-reference.md'
    $technicalReference = Join-Path $fixture 'criterion-a.md'
    [IO.File]::WriteAllText($sharedReference, 'Shared supporting material')
    [IO.File]::WriteAllText($technicalReference, 'Criterion A technical input')
    $scopedPlan = @{
        id = 'scoped-plan'; kind = 'plan'; title = 'Scoped evidence'
        repository = 'cirnet-testing-fixture'; revision = $head; paths = @('src'); status = 'approved'
        references = @('shared-reference.md', 'criterion-a.md')
        acceptanceCriteria = @(
            @{ id = 'a'; text = 'Technical criterion'; referencePaths = @('criterion-a.md') }
            @{ id = 'b'; text = 'Independent criterion'; referencePaths = @() }
        )
    }
    $basis = (Invoke-Plan List $null).result.basis
    $scopedPlan.acceptanceCriteria[0].referencePaths = @('undeclared.md')
    Save-Plan $basis $scopedPlan FAIL | Out-Null
    $scopedPlan.acceptanceCriteria[0].referencePaths = @('criterion-a.md')
    $saved = (Save-Plan $basis $scopedPlan).result
    $recorded = (Invoke-Plan RecordProgress @{ id = 'scoped-plan'; basis = $saved.basis; entry = @{
        id = 'scope-check'; summary = 'Both criteria passed'; status = 'verified'
        evidence = @(
            @{ criterionId = 'a'; observation = 'Observed A'; result = 'PASS' }
            @{ criterionId = 'b'; observation = 'Observed B'; result = 'PASS' }
        )
    } }).result
    Assert-True ($recorded.planMetric.state -ceq 'verified') 'Read did not return the current verification metric.'
    [IO.File]::WriteAllText($sharedReference, 'Changed supporting material')
    $detail = (Invoke-Plan Read @{ id = 'scoped-plan' }).result
    Assert-True ($detail.planMetric.criteriaPassed -eq 2) 'An unrelated shared reference invalidated explicitly scoped evidence.'
    [IO.File]::WriteAllText($technicalReference, 'Changed criterion A technical input')
    $detail = (Invoke-Plan Read @{ id = 'scoped-plan' }).result
    $summary = (Invoke-Plan List @{ summaryOnly = $true }).result
    $metric = $summary.planningState.planMetrics | Where-Object id -CEQ 'scoped-plan'
    Assert-True ($summary.basis -ceq $detail.basis -and $detail.planMetric.criteriaStale -eq 1 -and
        $metric.state -ceq $detail.planMetric.state -and $metric.criteriaPassed -eq 1 -and
        $detail.planMetric.criteriaIssues[0].basisReason -ceq 'reference-or-dependency-changed') 'Read and List did not agree on the affected criterion.'
    [IO.File]::Delete($technicalReference)
    $detail = (Invoke-Plan Read @{ id = 'scoped-plan' }).result
    Assert-True ($detail.planMetric.criteriaUnverified -eq 1 -and $detail.planMetric.criteriaStale -eq 0 -and
        $detail.progress[0].evidence[0].basisReason -ceq 'reference-unavailable' -and
        $detail.progress[0].evidence[0].unavailableReferences[0] -ceq 'criterion-a.md') 'A missing source was treated as confirmed stale evidence.'
    [IO.File]::WriteAllText($technicalReference, 'Criterion A technical input')
    $detail = (Invoke-Plan Read @{ id = 'scoped-plan' }).result
    Assert-True ($detail.planMetric.state -ceq 'verified') 'Restoring exact input did not recover the original evidence.'

    Invoke-FixtureGit @('add', 'management/development-plans.json')
    [IO.File]::Delete($ledger)
    Invoke-Plan List $null BLOCKED | Out-Null

    Invoke-FixtureGit @('restore', '--worktree', '--', 'management/development-plans.json')
    Invoke-FixtureGit @('branch', '-m', 'master')
    Invoke-FixtureGit @('remote', 'add', 'origin', 'https://github.com/cirnetlab/cirnet-testing.git')
    $normal = (Invoke-Plan List $null -Normal).result
    $newRoadmap = @{ id = 'canonical-roadmap'; kind = 'roadmap'; title = 'Canonical working ledger' }
    Invoke-Plan Save @{ basis = $normal.basis; confirmOwner = $true; record = $newRoadmap } BLOCKED -Normal | Out-Null
    Invoke-FixtureGit @('-c', 'user.name=Fixture', '-c', 'user.email=fixture@example.invalid', 'commit', '--quiet', '-m', 'Commit canonical ledger')
    $normal = (Invoke-Plan List $null -Normal).result
    Invoke-Plan Save @{ basis = $normal.basis; record = $newRoadmap } BLOCKED -Normal | Out-Null
    Invoke-Plan Save @{ basis = $normal.basis; confirmOwner = $true; record = $newRoadmap } -Normal | Out-Null
    Assert-True ('canonical-roadmap' -cin (Invoke-Plan List $null -Normal).result.records.id) 'The committed canonical ledger must allow owner-confirmed writes without the archive manifest.'

}
finally {
    $expectedPrefix = [IO.Path]::TrimEndingDirectorySeparator($temp) + [IO.Path]::DirectorySeparatorChar
    if ($fixture.StartsWith($expectedPrefix, [StringComparison]::OrdinalIgnoreCase) -and [IO.Directory]::Exists($fixture)) {
        Remove-Item -LiteralPath $fixture -Recurse -Force
    }
}

'Development planning tests passed.'
exit 0
