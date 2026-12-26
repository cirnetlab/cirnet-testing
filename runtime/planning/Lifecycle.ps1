function Get-PlanLifecyclePreview($State, $Index, [string]$Id, [string]$Operation) {
    $row = $Index[$Id]
    if ($null -eq $row) { Stop-PlanOperation 'The requested planning record was not found.' 'BLOCKED' }
    $version = $row.versions[-1]
    $record = $version.record
    $current = Get-PlanLifecycle $version
    $target = $lifecycleTargets[$Operation]
    $valid = if ($Operation -ceq 'Restore') { $current -cne 'active' }
    elseif ($Operation -ceq 'Delete') { $current -cne 'deleted' }
    else { $current -ceq 'active' }
    $blockers = @(
        if ($valid -and $Operation -ceq 'Restore') {
            foreach ($requiredId in @($record.parentId) + $record.dependencies) {
                if (-not $requiredId) { continue }
                $required = $Index[$requiredId].versions[-1]
                if ((Get-PlanLifecycle $required) -cne 'active') {
                    $relationship = if ($requiredId -ceq $record.parentId) { 'parent' } else { 'dependency' }
                    @{ id = $requiredId; title = $required.record.title; relationship = $relationship }
                }
            }
        }
        elseif ($valid) {
            foreach ($candidate in $Index.psbase.Values) {
                $dependent = $candidate.versions[-1]
                if ((Get-PlanLifecycle $dependent) -cne 'active') { continue }
                $other = $dependent.record
                $relationship = if ($other.parentId -ceq $Id) { 'child' }
                    elseif ($Id -cin $other.dependencies) { 'dependent' }
                if ($relationship) { @{ id = $other.id; title = $other.title; relationship = $relationship } }
            }
        }
    )
    [ordered]@{
        id = $Id; title = $record.title; kind = $record.kind; revisionNumber = $version.revisionNumber
        lifecycle = $current; targetLifecycle = $target; basis = $State.basis
        canApply = $valid -and $blockers.Count -eq 0
        blockers = $blockers
    }
}

function Assert-PlanBasis($Request, $State) {
    if ($Request['basis'] -isnot [string] -or $Request['basis'] -cne $State.basis) {
        Stop-PlanOperation 'The ledger or Git basis changed. Refresh and retry against the exact current basis.' 'BLOCKED'
    }
}

function Get-PlanPermanentDelete($State, $Index, $Request) {
    $ids = @(foreach ($value in (Get-PlanArray $Request['recordIds'] 'recordIds' 1024)) {
        Get-PlanId $value 'record ID'
    })
    Assert-UniqueValues $ids 'recordIds'
    if (!$ids.Count) { Stop-PlanOperation 'Select at least one planning record.' }
    foreach ($id in $ids) {
        if (!$Index.Contains($id)) { Stop-PlanOperation 'A selected record no longer exists. Refresh the planning records.' 'BLOCKED' }
    }
    $ids = Get-SortedPlanValues $ids
    $retired = @(if ($State.ledger.Contains('retiredIds')) { $State.ledger.retiredIds })
    $selected = [Collections.Generic.HashSet[string]]::new([string[]]$ids, [StringComparer]::Ordinal)
    $ledger = [ordered]@{
        schemaVersion = 1
        records = @(foreach ($row in $State.ledger.records) {
            if (!$selected.Contains($row.versions[-1].record.id)) { $row }
        })
        progress = $State.ledger.progress
        retiredIds = Get-SortedPlanValues ($retired + $ids)
    }
    $blockers = @(
        Get-PlanRetirementBlockers $State.ledger $ledger $ids
        if ($null -eq $State.delta) { @{ id = ''; relationship = 'ledger-conflict' } }
    )
    if (!$blockers.Count -and ![object]::ReferenceEquals($State.baseLedger, $State.ledger)) {
        # A dirty ledger must also prove the result against the committed history.
        # For an identical validated snapshot, the blockers already verify closure over
        # retained revisions and progress. The candidate only removes rows and reserves IDs.
        Assert-PlanLedger $ledger
        if ($null -eq (Get-PlanLedgerDelta $State.baseLedger $ledger)) {
            $blockers = @(@{ id = ''; relationship = 'committed-reference' })
        }
    }
    @{
        ledger = $ledger
        preview = [ordered]@{
            recordIds = $ids; basis = $State.basis; canApply = !$blockers.Count; blockers = $blockers
            fingerprint = Get-ContinuityValueHash @{ basis = $State.basis; recordIds = $ids; operation = 'PermanentDelete' }
            records = @(foreach ($id in $ids) {
                $row = $Index[$id]
                @{ id = $id; title = $row.versions[-1].record.title; revisionCount = $row.versions.Count
                   lifecycle = Get-PlanLifecycle $row.versions[-1] }
            })
        }
    }
}
