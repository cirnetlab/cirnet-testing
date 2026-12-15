#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Prepare','Step','Progress','Providers','Handoff','Reconcile')][string]$Action,
    [string]$Engine,
    [string]$Fixture,
    [string]$BindingsFile,
    [ValidateSet('codex','claude-code')][string]$AgentFamily = 'codex',
    [string]$Repository,
    [string]$Revision,
    [string]$TaskId,
    [ValidatePattern('^[a-f0-9]{64}\z')][string]$ExpectedExecutionSha256,
    [string]$HandoffFile,
    [string]$ExpectedSha256,
    [switch]$ConfirmStopped,
    [switch]$Cancel,
    [switch]$Human
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'execution/Binding.psm1')
Import-Module (Join-Path $PSScriptRoot 'execution/Providers.psm1')
Import-Module (Join-Path $PSScriptRoot 'execution/Progress.psm1')
Import-Module (Join-Path $PSScriptRoot 'continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot 'continuity/Checkpoint.psm1')

$rulesRoot = Split-Path -Parent $PSScriptRoot
$continuity = Join-Path $PSScriptRoot 'task-continuity.ps1'
$fixtureStep = Join-Path $PSScriptRoot 'execution/FixtureStep.ps1'
$fixtureTasks = [ordered]@{'FIX-PREREQUISITE' = 'FIX-RULES'; 'FIX-DEPENDENT' = 'FIX-CONSUMER'}
$sourceRevision = $null
$selectedId = $null
$checkpoint = $null

function New-ExecutionResult([string]$State, [string]$Next, [string]$Reason) {
    [ordered]@{
        taskId=$selectedId
        checkpointId=if ($checkpoint) { $checkpoint.CheckpointId } else { $null }
        taskKey=if ($checkpoint) { $checkpoint.TaskKey } else { $null }
        state=$State; nextAction=$Next; reason=$Reason
    }
}

function Get-FixtureDelivery($Context, $Repo, [string]$EnginePath) {
    $expected = $fixtureTasks[$selectedId]
    $targets = @($Context.repositories)
    if (!$expected -or $Context.task.state -cne 'ready' -or $Context.canBeginFixtureWork -ne $true -or
        $Context.scopeSha256 -cnotmatch '^[a-f0-9]{64}\z' -or $Context.task.source.sha256 -cnotmatch '^[a-f0-9]{64}\z' -or $Context.task.executionSha256 -cnotmatch '^[a-f0-9]{64}\z' -or
        $targets.Count -ne 1 -or $targets[0].id -cne $expected -or $Context.writableScope.Count -ne 1 -or
        $Context.writableScope[0] -cne "${expected}:src" -or !$Context.plan -or !$Context.specification) {
        throw 'Task Engine context does not authorize the synthetic execution scope.'
    }
    $head = $targets[0].revision
    $side = if ($expected -ceq 'FIX-RULES') { 'rules' } else { 'consumer' }
    if ($targets[0].origin -cne "https://fixture.invalid/$side" -or
        $head -cnotmatch '^[a-f0-9]{40}\z' -or (Get-ContinuityHead $Repo) -cne $head) {
        throw 'Fixture worktree differs from the exact binding selected by the plan.'
    }
    $content = ConvertTo-Json -InputObject ([ordered]@{
        schemaVersion=1; authority='synthetic-fixture-only'; revision=$sourceRevision
        context=$Context; worktree=$Repo.root; repositoryRevision=$head; agentFamily=$AgentFamily
    }) -Depth 30 -Compress
    Assert-NoCredential $content
    $bytes = Get-ExecutionBytes $content
    if ($bytes.Length -gt 10000) { throw 'Execution context exceeds the process input budget.' }
    $digest = Get-CirnetPayloadHash $bytes
    $receipt = ConvertTo-Json -InputObject ([ordered]@{
        schemaVersion=1; authority='synthetic-fixture-execution'; taskId=$selectedId; agentFamily=$AgentFamily
        fixture=$fixtureRoot; managementRevision=$sourceRevision; scopeSha256=$Context.scopeSha256
        contextSha256=$digest; origin=$targets[0].origin; worktree=$Repo.root; head=$head
        relativePath='src/implementation.txt'; engineSha256=Get-CirnetHash $EnginePath
        handlerSha256=Get-CirnetHash $fixtureStep; attemptsPerStep=1; timeoutSeconds=20
    }) -Depth 6 -Compress
    @{
        digest=$digest; revision=$head; input=$bytes
        engineDigest=Get-CirnetHash $EnginePath; handlerDigest=Get-CirnetHash $fixtureStep
        receipt=$receipt + "`n"; receiptPath=Resolve-CirnetPath $fixtureRoot "owner-approvals/execution-$AgentFamily-$($selectedId.ToLowerInvariant()).json"
    }
}

function Assert-ExecutionReceipt($Delivery) {
    if (![IO.File]::Exists($Delivery.receiptPath)) { throw 'The required fixture owner receipt is missing.' }
    if ((Read-ExecutionText $Delivery.receiptPath) -cne $Delivery.receipt) { throw 'The fixture owner receipt does not match this exact execution.' }
}

function Get-SelectedContext([string]$EnginePath) {
    $response = Invoke-ExecutionEngine $EnginePath $rulesRoot @('--fixture',$fixtureRoot,'context',$selectedId)
    if ($response.revision -cne $sourceRevision -or $response.authority -cne 'synthetic-fixture-only') {
        throw 'Management snapshot changed during the execution cycle. Reconcile and prepare again.'
    }
    $response.result
}

function Invoke-FixtureStep([string]$EnginePath, $Row, $Repo, $CheckpointArgs) {
    $context = Get-SelectedContext $EnginePath
    $delivery = Get-FixtureDelivery $context $Repo $EnginePath
    $implemented = $Row.state -ceq 'verification-pending'
    $null = Get-ExecutionWorktreeState $Repo $delivery.revision $selectedId -Implemented:$implemented
    if ($Action -ceq 'Prepare') {
        $preview = New-ExecutionResult 'prepared' $(if ($implemented) { 'verify' } else { 'implement' }) 'Install the exact fixture owner receipt out of band.'
        $preview.receiptPath = $delivery.receiptPath
        $preview.receipt = $delivery.receipt
        $preview.contextSha256 = $delivery.digest
        return $preview
    }
    Assert-ExecutionReceipt $delivery
    if (!$checkpoint) {
        $script:checkpoint = New-ExecutionCheckpoint $CheckpointArgs $context $delivery $sourceRevision
    }
    $reconciled = $implemented -and @($Row.evidence | Where-Object {
        $_.id -ceq 'fixture-implementation' -and $_.phase -ceq 'interrupted' -and $_.reason -ceq 'operator-confirmed-stopped'
    }).Count -eq 1
    $recovered = Read-ExecutionCheckpoint $CheckpointArgs -Continue -VerifyReconciledEdit:$reconciled
    if (!$recovered.Task.Contains("Execution context SHA-256: $($delivery.digest)")) {
        throw 'Task Continuity scope conflicts with the current authorized context.'
    }
    # Check mutable selection and authorization once more before dispatch.
    $latest = Get-SelectedContext $EnginePath
    $latestDelivery = Get-FixtureDelivery $latest $Repo $EnginePath
    Assert-ExecutionReceipt $latestDelivery
    if ($latestDelivery.digest -cne $delivery.digest -or $latestDelivery.receipt -cne $delivery.receipt) {
        throw 'The execution context changed before dispatch.'
    }
    $before = Get-ExecutionWorktreeState $Repo $delivery.revision $selectedId -Implemented:$implemented
    $operation = if ($implemented) { 'Verify' } else { 'Implement' }
    $kind = if ($implemented) { 'test' } else { 'edit' }
    $evidence = if ($implemented) { 'fixture-verification' } else { 'fixture-implementation' }
    $dispatch = Get-CirnetFixtureDispatch -AgentFamily $AgentFamily -WorkingDirectory $Repo.root `
        -Action $operation -ContextBytes $delivery.input -ContextSha256 $delivery.digest
    $measurement = & $continuity run @CheckpointArgs -ConfirmScope -IsolatedFixture -Kind $kind -EvidenceId $evidence `
        -Executable $dispatch.executable -TimeoutSeconds $dispatch.timeoutSeconds `
        -InputPath 'src/implementation.txt' -Arguments $dispatch.arguments
    $script:checkpoint = Read-ExecutionCheckpoint $CheckpointArgs
    if ($measurement.Status -cne 'PASS') {
        $failed = New-ExecutionResult $(if ($implemented) { 'verification-failed' } else { 'interrupted' }) 'stop' `
            "Controlled $kind stopped ($($measurement.Status), $($measurement.Reason)). No automatic retry is authorized."
        $failed.evidence = (Get-ExecutionProgressRow $context.task $checkpoint $delivery.engineDigest).evidence
        return $failed
    }
    $after = Get-ExecutionWorktreeState $Repo $delivery.revision $selectedId -Implemented
    $drift = Compare-ContinuityGit $before $after
    $expectedFiles = if ($implemented) { 0 } else { 1 }
    if ($drift.Changes.Fields.Count -or $drift.Changes.Files.Count -ne $expectedFiles -or
        (!$implemented -and $drift.Changes.Files['src/implementation.txt'] -cne 'modified')) {
        throw 'Controlled process changed worktree bytes beyond its fixture scope.'
    }
    $null = Get-SelectedContext $EnginePath
    Assert-ExecutionReceipt $delivery
    if ($implemented) {
        # The aggregate review gate can remain NOT_RUN with a current passing check.
        $confirmed = & $continuity verify @CheckpointArgs
        $match = @($confirmed.Checks | Where-Object Id -CEQ 'fixture-verification')
        if ($match.Count -ne 1 -or $match[0].Status -cne 'PASS' -or !$confirmed.Git.Matches) {
            throw 'Verification evidence is unavailable or stale.'
        }
        $result = New-ExecutionResult 'awaiting-review' 'await-owner-review' 'Technical verification passed. Separate fixture owner acceptance is required.'
    }
    else {
        $result = New-ExecutionResult 'verification-pending' 'verify' 'Implementation was observed. Resume the same Task Continuity checkpoint to verify.'
    }
    $result.contextSha256 = $delivery.digest
    $result.evidence = (Get-ExecutionProgressRow $context.task $checkpoint $delivery.engineDigest).evidence
    $result
}

function Confirm-FixtureInterruption([string]$EnginePath, $Repo, $CheckpointArgs) {
    if (!$ConfirmStopped -or !$checkpoint) {
        throw 'Reconciliation requires the owner to confirm the interrupted process has stopped.'
    }
    $context = Get-SelectedContext $EnginePath
    $delivery = Get-FixtureDelivery $context $Repo $EnginePath
    Assert-ExecutionReceipt $delivery
    $status = & $continuity status @CheckpointArgs
    $edit = @($status.Checks | Where-Object { $_.Id -ceq 'fixture-implementation' -and $_.Kind -ceq 'edit' })
    if ($status.CheckpointId -cne $checkpoint.CheckpointId -or $status.IntegrityStatus -cne 'PASS' -or
        $status.ReferenceProblems.Count -or $edit.Count -ne 1 -or $edit[0].Phase -cne 'running' -or
        !$checkpoint.Task.Contains("Execution context SHA-256: $($delivery.digest)") -or
        @($status.Checks | Where-Object Id -CEQ 'fixture-verification').Count) {
        throw 'The current checkpoint has no reconcilable interrupted implementation.'
    }
    $observed = Get-ExecutionWorktreeState $Repo $delivery.revision $selectedId -Implemented
    $change = Compare-ContinuityGit $status.Git.Recorded $observed
    if ($change.Changes.Fields.Count -or $change.Changes.Files.Count -ne 1 -or
        $change.Changes.Files['src/implementation.txt'] -cne 'modified') {
        throw 'Only the exact recorded worktree plus the expected single-file result can be reconciled.'
    }
    $null = Get-SelectedContext $EnginePath
    Assert-ExecutionReceipt $delivery
    # Changing the checkpoint note makes save verify the expected checkpoint ID
    # while holding the continuity store's own publication lock.
    $note = Resolve-CirnetPath $Repo.root ('.cirnet/reconcile-' + [guid]::NewGuid().ToString('N') + '.md')
    $progress = $checkpoint.Progress.TrimEnd() + "`n`nThe operator confirmed the interrupted edit stopped and the exact fixture result was present.`n"
    try {
        [IO.File]::WriteAllText($note,$progress)
        $script:checkpoint = & $continuity save @CheckpointArgs -ExpectedCheckpointId $status.CheckpointId `
            -ConfirmScope -ConfirmStopped -AcceptGitDrift -ProgressFile $note
    }
    finally { [IO.File]::Delete($note) }
    New-ExecutionResult 'verification-pending' 'verify' 'Reconciled the exact fixture result with the original checkpoint. The interrupted process has no passing observation.'
}

function Invoke-FixtureCycle([string]$EnginePath) {
    $response = Invoke-ExecutionEngine $EnginePath $rulesRoot @('--fixture',$fixtureRoot,'execution')
    $script:sourceRevision = $response.revision
    if ($response.authority -cne 'synthetic-fixture-only' -or
        $response.result.tasks.Count -ne $fixtureTasks.Count) { throw 'Expected the isolated two-task execution fixture.' }
    $rows = @()
    $open = @()
    $live = @{}
    foreach ($id in $fixtureTasks.Keys) {
        $task = @($response.result.tasks | Where-Object id -CEQ $id)
        if ($task.Count -ne 1 -or $task[0].repositories.Count -ne 1 -or
            $task[0].repositories[0] -cne $fixtureTasks[$id]) { throw 'The fixture repository or task mapping changed.' }
        $entry = $task[0]
        $repo = $bindings[$fixtureTasks[$id]]
        $other = $bindings.Values | Where-Object root -CNE $repo.root
        if ([IO.Directory]::Exists((Resolve-CirnetPath $other.root ('.cirnet/tasks/' + $id.ToLowerInvariant())))) {
            throw 'The fixture task has a checkpoint in another worktree.'
        }
        $prior = Read-ExecutionCheckpoint (Get-ExecutionCheckpointArgs $repo $id $AgentFamily)
        if ($prior -and !$entry.accepted -and $entry.state -cne 'cancelled') {
            $open += $id
            $live[$id] = $prior
        }
        $rows += Get-ExecutionProgressRow $entry $prior (Get-CirnetHash $EnginePath)
    }
    if ($open.Count -gt 1) { throw 'Multiple unfinished executions require reconciliation before continuing.' }
    $suggested = if ($response.result.selected) { $response.result.selected.task.id } else { $null }
    $script:selectedId = if ($open.Count) { $open[0] } else { $suggested }
    if ($Action -ceq 'Progress') {
        return [ordered]@{
            nextTask=$selectedId; tasks=$rows
            plans=@(Get-ExecutionProgressSummaries $rows 'plan')
            milestones=@(Get-ExecutionProgressSummaries $rows 'milestone')
        }
    }
    if (!$selectedId) { return New-ExecutionResult 'no-work' 'stop' 'No eligible authorized task remains.' }
    $row = $rows | Where-Object taskId -CEQ $selectedId
    $repo = $bindings[$fixtureTasks[$selectedId]]
    $script:checkpoint = $live[$selectedId]
    if ($Cancel) { return New-ExecutionResult 'cancelled' 'stop' 'Cancellation requested before dispatch.' }
    if ($Action -ceq 'Reconcile') {
        return Confirm-FixtureInterruption $EnginePath $repo (Get-ExecutionCheckpointArgs $repo $selectedId $AgentFamily)
    }
    if ($row.state -in @('blocked','interrupted','verification-failed')) { throw $row.reason }
    if ($row.state -ceq 'awaiting-review') { return New-ExecutionResult 'awaiting-review' 'await-owner-review' $row.reason }
    Invoke-FixtureStep $EnginePath $row $repo (Get-ExecutionCheckpointArgs $repo $selectedId $AgentFamily)
}

function Invoke-ExecutionAction {
    if ($ExpectedExecutionSha256 -and ($Action -cne 'Handoff' -or !$TaskId)) {
        throw 'An expected task execution digest requires a selected Handoff task.'
    }
    if ($Action -ceq 'Providers') {
        return Get-CirnetAgentProvider -AgentFamily $AgentFamily -WorkingDirectory $rulesRoot
    }
    if (!$Engine) { throw 'Specify a trusted local cirnet-task executable.' }
    $enginePath = Resolve-CirnetRoot -Path $Engine
    if ([IO.Path]::GetFileName($enginePath) -cnotin @('cirnet-task','cirnet-task.exe') -or ![IO.File]::Exists($enginePath)) {
        throw 'Specify a trusted local cirnet-task executable.'
    }
    if ($Action -ceq 'Handoff') {
        if (!$Repository -or $Revision -cnotmatch '^[a-f0-9]{40}\z') { throw 'Select an exact local Git snapshot for read-only handoff.' }
        $arguments = @('--repo',(Resolve-CirnetRoot -Path $Repository),'--rev',$Revision)
        $arguments += if ($TaskId) { @('context',$TaskId) } else { @('execution') }
        $read = Invoke-ExecutionEngine $enginePath $rulesRoot $arguments
        if ($read.revision -cne $Revision -or $read.authority -cne 'staged-read-only') {
            throw 'The handoff result does not identify the requested staged snapshot.'
        }
        $script:sourceRevision = $read.revision
        $context = if ($TaskId) { $read.result } else { $read.result.selected }
        if ($ExpectedExecutionSha256 -and (!$context -or $context.task.id -cne $TaskId -or
            $context.task.executionSha256 -cne $ExpectedExecutionSha256)) {
            throw 'The selected task execution digest changed. Refresh the task before handoff.'
        }
        $provider = Get-CirnetAgentProvider -AgentFamily $AgentFamily -WorkingDirectory $rulesRoot
        $result = New-ExecutionResult 'handoff-only' 'review-current-authorization' $provider.reason
        if ($context) { $result.taskId = $context.task.id }
        $result.provider = $provider
        $result.managementAuthority = $read.authority
        $result.context = $context
        if ($HandoffFile -or $ExpectedSha256) {
            if (!$HandoffFile -or !$ExpectedSha256) { throw 'Supply the handoff file and its trusted expected SHA-256 together.' }
            $verified = & $continuity verify -HandoffFile $HandoffFile -ExpectedSha256 $ExpectedSha256 -AgentFamily $AgentFamily
            if ($verified.IntegrityStatus -cne 'PASS' -or !$verified.AgentFamilyMatched -or
                !$context -or $verified.Handoff.schemaVersion -ne 2 -or
                $verified.Handoff.taskId -cne $context.task.id.ToLowerInvariant()) {
                throw 'The verified same-family handoff does not identify the selected Task Engine record.'
            }
            $result.checkpointId = $verified.Handoff.checkpointId
            $result.taskKey = $verified.Handoff.taskKey
            $result.handoffSha256 = $verified.Sha256
        }
        return $result
    }
    if (!$Fixture -or !$BindingsFile) { throw 'Select the isolated fixture and its binding manifest.' }
    $fixtureRoot = Get-ExecutionFixtureRoot $Fixture
    $bindings = Get-ExecutionBindings $BindingsFile $fixtureRoot
    $locks = Lock-ExecutionWorktrees (@($fixtureRoot) + @($bindings.Values | ForEach-Object root))
    try { Invoke-FixtureCycle $enginePath }
    finally { Unlock-ExecutionWorktrees $locks }
}

function Write-ExecutionResult($Result) {
    if ($Human) {
        if ($Action -ceq 'Progress' -and $Result.Contains('tasks')) {
            foreach ($row in $Result.tasks) { Write-Output "$($row.taskId)  $($row.state)  $($row.reason)" }
        }
        else { Write-Output ($Result | Out-String -Width 160).TrimEnd() }
    }
    else {
        ConvertTo-Json -InputObject ([ordered]@{
            schemaVersion=1; managementRevision=$sourceRevision; agentFamily=$AgentFamily; result=$Result
        }) -Depth 32 -Compress
    }
}

try {
    $outcome = Invoke-ExecutionAction
    Write-ExecutionResult $outcome
    if ($outcome -is [Collections.IDictionary] -and $outcome.Contains('state') -and
        $outcome.state -in @('blocked','verification-failed','interrupted')) { exit 2 }
}
catch {
    Write-ExecutionResult (New-ExecutionResult 'blocked' 'stop' $_.Exception.Message)
    exit 2
}
