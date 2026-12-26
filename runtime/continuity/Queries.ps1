function Read-CurrentTaskPreview([scriptblock]$Preview) {
    if ($Record -cnotmatch '^(NV-[0-9]{3})@([a-f0-9]{64})\z') {
        throw 'Select a task from an exact committed observation.'
    }
    $identity = @{id=$Matches[1];executionSha256=$Matches[2]}
    if ((Get-ContinuityHead $worktree) -cne $Revision) {
        throw 'The Rules worktree HEAD differs from the selected management revision.'
    }
    if ((Resolve-ContextRevision) -cne $Revision) {
        throw 'Archived Context tasks are read-only at the current revision.'
    }
    $result = & $Preview $identity
    if ((Get-ContinuityHead $worktree) -cne $Revision) {
        throw 'The Rules worktree changed while the preview was loading.'
    }
    $result
}

function Find-DashboardCheckpointRoot {
    if ($options['checkpointRoot']) {
        return Get-ContinuityStorageRoot $worktree (Read-LocalPath $options['checkpointRoot'])
    }
    $root = Get-ContinuityStorageRoot $worktree ''
    if ([IO.Directory]::Exists($root) -or (Get-CirnetStorageConfiguration $worktree)) {
        return $root
    }
    $origin = @(Get-ContinuityLocalOrigin $worktree)
    if ($origin.Count -eq 1 -and
        $origin[0] -match '^(?:https://github\.com/|git@github\.com:|ssh://git@github\.com/)cirnetlab/cirnet-(?:devkit|testing|rules)(?:\.git)?\z') {
        # Match the repository launcher convention. Discovery still verifies each checkpoint against this worktree.
        $parent = [IO.Path]::GetDirectoryName($worktree.root)
        if ($parent) {
            foreach ($name in @('cirnet-devkit', 'cirnet-testing', 'cirnet-rules')) {
                $central = Get-ContinuityStorageRoot $worktree (Join-Path $parent "Branch/.cirnet/tasks/$name")
                if ([IO.Directory]::Exists($central)) { return $central }
            }
        }
    }
    $root
}

function Read-Continuity {
    $root = Find-DashboardCheckpointRoot
    $entrypoint = Join-Path $scripts 'task-continuity.ps1'
    Import-Module (Join-Path $scripts 'continuity/Discovery.psm1')
    $family = 'codex'
    $task = ''
    $checkpointId = ''
    if ($Record) {
        if ($Record -cmatch '^(?:(codex|claude-code)@)?([a-z0-9][a-z0-9-]{0,79})@([a-f0-9]{32})\z') {
            if ($Matches[1]) { $family = $Matches[1] }
            $task = $Matches[2]
            $checkpointId = $Matches[3]
        } else { throw 'Invalid checkpoint family, task ID or checkpoint ID.' }
    }
    if ($task -and $task -cnotmatch '^[a-z0-9][a-z0-9-]{0,79}\z') { throw 'Invalid checkpoint task identity.' }
    $roots = @($root)
    if (!$options['checkpointRoot']) {
        $shared = Get-ContinuityLocalStorage $worktree shared
        if ($shared -and $shared -cne $root) { $roots += $shared }
    }
    $selections = @(
        foreach ($storage in $roots) {
            if ($IsWindows -and $storage -match '^[\\/]{2}') { throw 'Discovery requires local checkpoint paths.' }
            $storage = Get-ContinuityStorageRoot $worktree $storage
            if ([IO.File]::Exists($storage)) { throw 'CheckpointRoot must be a directory.' }
            $selection = Get-ContinuitySelection $worktree $storage -ReadCatalog
            @{ Result=$selection.Result; Root=$storage }
        }
    )
    $located = @(foreach ($selection in $selections) {
        foreach ($entry in $selection.Result.Candidates) {
            @{ TaskId=$entry.TaskId; CheckpointId=$entry.CheckpointId; AgentFamily=$entry.AgentFamily
                SavedAtUnixMs=$entry.SavedAtUnixMs; Root=$selection.Root }
        }
    })
    $identities = [ordered]@{}
    foreach ($entry in $located) {
        $id = "$($entry.AgentFamily)@$($entry.TaskId)@$($entry.CheckpointId)"
        if ($identities.Contains($id)) { $identities[$id].Ambiguous = $true; continue }
        $identities[$id] = @{TaskId=$entry.TaskId; CheckpointId=$entry.CheckpointId; AgentFamily=$entry.AgentFamily
            SavedAtUnixMs=$entry.SavedAtUnixMs; Ambiguous=$false}
    }
    $candidates = @($identities.psbase.Values)
    $blockers = @(foreach ($selection in $selections) {
        if ($selection.Result.Status -ceq 'BLOCKED') {
            $selection.Result.Blockers
        }
    })
    $status = if ($blockers.Count) { 'BLOCKED' }
        elseif ($located.Count -gt 1) { 'AMBIGUOUS' }
        elseif ($candidates.Count -eq 1) { 'SELECTED' } else { 'NONE' }
    $verification = if ($task) {
        $matching = @($located | Where-Object {
            $_.TaskId -ceq $task -and $_.AgentFamily -ceq $family -and (!$checkpointId -or $_.CheckpointId -ceq $checkpointId)
        })
        if ($matching.Count -ne 1 -or $blockers.Count) {
            throw 'The selected checkpoint is unavailable, ambiguous or the catalog is incomplete. Refresh and select its exact identity.'
        }
        $candidate = $matching[0]
        $binding = @{ Repository=$Repository; CheckpointRoot=$candidate.Root; AgentFamily=$family
            TaskId=$task; ConfirmScope=$true; Compact=$true; ExpectedCheckpointId=$candidate.CheckpointId }
        $verified = & $entrypoint bootstrap @binding
        if ($verified.TaskId -cne $task -or $verified.AgentFamily -cne $family -or $verified.CheckpointId -cne $candidate.CheckpointId) {
            throw 'The checkpoint changed during inspection. Refresh discovery and select it again.'
        }
        $verified | Select-Object TaskId,CheckpointId,AgentFamily,Lifecycle,SavedAtUnixMs,IntegrityStatus,Status,EvidenceStatus,
            CompletionStatus,Ready,AcceptanceReady,CorrectiveReady,CanContinue,RecoveryOnly,Blockers,Checks,Acceptance,
            CompletedWork,Progress,ProgressReconciliation,References,ReferenceProblems,Git,
            @{Name='CheckpointRoot'; Expression={$candidate.Root}}
    }
    @{
        discovery=@{Status=$status; Candidates=$candidates; Blockers=$blockers}
        verification=$verification; checkpointRoot=$root; repository=$worktree.root
    }
}

# These aliases preserve existing navigation IDs. Discovery supplies membership and metadata.
$referenceAliases = @{
    'policies/architecture.md' = 'architecture'
    'rules/coding.md' = 'coding'
    'docs/task-continuity.md' = 'continuity'
    'docs/development-management.md' = 'management'
    'docs/distribution.md' = 'distribution'
    'skills/cirnet-task-continuity/SKILL.md' = 'continuity-skill'
    'skills/cirnet-verification/SKILL.md' = 'verification-skill'
    'skills/cirnet-repository-structure/SKILL.md' = 'structure-skill'
    'skills/cirnet-documentation-sync/SKILL.md' = 'documentation-skill'
}
$knowledgeProfile = $null
