function Get-WorkingPlanMetrics($Snapshot) {
    $latest = @{}
    $evidenceByPlan = @{}
    $staleByPlan = @{}
    $reasonsByPlan = @{}
    foreach ($event in $Snapshot.progress) {
        $id = $event.planId
        if (!$latest.ContainsKey($id)) { $latest[$id] = $event }
        if (!$evidenceByPlan.ContainsKey($id)) { $evidenceByPlan[$id] = @{} }
        if (!$staleByPlan.ContainsKey($id)) { $staleByPlan[$id] = @{} }
        if (!$reasonsByPlan.ContainsKey($id)) { $reasonsByPlan[$id] = @{} }
        $evidence = $evidenceByPlan[$id]
        foreach ($observation in $event.evidence) {
            if ($observation.result -cnotin @('PASS','FAIL')) { continue }
            $basis = $observation['basisStatus']
            $criterionId = $observation.criterionId
            if ($observation.applicable -eq $true -and $basis -ceq 'current') {
                if (!$evidence.ContainsKey($criterionId)) { $evidence[$criterionId] = $observation.result }
            } else {
                if ($basis -ceq 'stale') { $staleByPlan[$id][$criterionId] = $basis }
                if (!$reasonsByPlan[$id].ContainsKey($criterionId) -or
                    ($basis -ceq 'stale' -and $reasonsByPlan[$id][$criterionId].basisStatus -cne 'stale')) {
                    $reasonsByPlan[$id][$criterionId] = $observation
                }
            }
        }
    }

    $plans = [Collections.Generic.List[object]]::new()
    $groups = [ordered]@{}
    foreach ($record in $Snapshot.records) {
        if ($record.kind -cin @('roadmap', 'milestone') -and $record['lifecycle'] -cnotin @('archived', 'deleted')) {
            $groups[$record.id] = [ordered]@{
                id = $record.id; title = $record.title; kind = $record.kind; parentId = $record.parentId
                approvedPlans = 0; criteriaPassed = 0; criteriaTotal = 0
            }
        }
    }

    $criteriaPassed = $criteriaTotal = 0
    $active = $blocked = $verified = 0
    foreach ($record in $Snapshot.records) {
        if ($record.kind -cne 'plan' -or $record.status -cne 'approved' -or $record['lifecycle'] -cin @('archived', 'deleted')) { continue }
        $total = $record.acceptanceCriteria.Count
        $results = $evidenceByPlan[$record.id]
        $passed = $failed = $stale = 0
        $historical = $staleByPlan[$record.id]
        $reasons = $reasonsByPlan[$record.id]
        $criteriaIssues = @(foreach ($criterion in $record.acceptanceCriteria) {
            if ($results -and $results.ContainsKey($criterion.id)) { continue }
            if (!$reasons -or !$reasons.ContainsKey($criterion.id)) { continue }
            $reason = $reasons[$criterion.id]
            @{ criterionId = $criterion.id; basisStatus = $reason.basisStatus
               basisReason = $reason['basisReason']; unavailableReferences = @($reason['unavailableReferences'] | Where-Object { $_ }) }
        })
        foreach ($criterion in $record.acceptanceCriteria) {
            $result = if ($results) { $results[$criterion.id] }
            if ($result -ceq 'PASS') { $passed++ }
            elseif ($result -ceq 'FAIL') { $failed++ }
            elseif ($historical -and $historical[$criterion.id] -ceq "stale") { $stale++ }
        }
        $event = $latest[$record.id]
        $revisionNumber = if ($record['meta']) { $record['meta']['revisionNumber'] }
        $currentEvent = $event -and (!$revisionNumber -or $revisionNumber -eq $event['revisionNumber'])
        $reportedState = if ($currentEvent) { $event.entry.status }
        $technicallyVerified = $total -gt 0 -and $passed -eq $total -and $reportedState -cnotin @('blocked', 'in-progress')
        $state = if ($reportedState -cin @('blocked', 'in-progress')) { $reportedState }
        elseif ($technicallyVerified) { 'verified' }
        elseif ($stale -gt 0) { 'reverification-needed' }
        elseif ($reportedState -ceq 'implemented') { 'implemented' }
        elseif ($event) { 'unverified' }
        else { 'not-started' }
        if ($state -ceq 'in-progress') { $active++ }
        if ($state -ceq 'blocked') { $blocked++ }
        if ($technicallyVerified) { $verified++ }
        $criteriaPassed += $passed
        $criteriaTotal += $total
        $plans.Add([ordered]@{
            id = $record.id; title = $record.title; parentId = $record.parentId; repository = $record.repository
            revisionNumber = $revisionNumber
            state = $state; criteriaPassed = $passed; criteriaFailed = $failed; criteriaTotal = $total
            criteriaStale = $stale; criteriaUnverified = $total - $passed - $failed - $stale
            criteriaIssues = $criteriaIssues
            technicallyVerified = [bool]$technicallyVerified
            recent = if ($event) { @{
                recordedAt = $event['recordedAt']; summary = $event.entry['summary']
                status = $event.entry.status; currentPlanRevision = [bool]$currentEvent
                currentlyVerified = $technicallyVerified -and @(
                    $event.evidence | Where-Object { $_.applicable -eq $true -and $_['basisStatus'] -ceq 'current' -and $_.result -ceq 'PASS' }
                ).Count -gt 0
                blockers = @($event.entry['blockers'] | Where-Object { $_ } | Select-Object -First 1)
            } }
        })
        for ($parent = $record.parentId; $parent; $parent = $group.parentId) {
            $group = $groups[$parent]
            if (!$group) { break }
            $group.approvedPlans++
            $group.criteriaPassed += $passed
            $group.criteriaTotal += $total
        }
    }
    [ordered]@{
        activePlans = $active; blockedPlans = $blocked; technicallyVerifiedPlans = $verified
        criteriaPassed = $criteriaPassed; criteriaTotal = $criteriaTotal; ownerAcceptance = $null
        planMetrics = @($plans); roadmapProgress = @($groups.psbase.Values | ForEach-Object { $_ })
    }
}

function Get-PlanReadResult($State, $Index, [string]$Id, [bool]$Context) {
    $row = $Index[$Id]
    if ($null -eq $row) { Stop-PlanOperation 'The requested planning record was not found.' 'BLOCKED' }
    $latest = $row.versions[-1]
    $record = $latest.record
    $lifecycle = Get-PlanLifecycle $latest
    if ($Context -and $lifecycle -cne 'active') {
        Stop-PlanOperation 'Context requires an active planning record. Restore this record first.' 'BLOCKED'
    }
    if ($Context -and $record.status -cne 'approved') {
        Stop-PlanOperation 'Context requires an approved planning record.' 'BLOCKED'
    }
    # Share evidence observations only within one validated snapshot.
    $projection = @{ observations = @{}; dependencies = @{} }
    $result = [ordered]@{
        authority = $State.authority
        sourcePath = $ledgerPath
        publishedRevision = $State.publishedRevision
        basis = $State.basis
        record = $record
        lifecycle = $lifecycle
        recordMeta = Get-PlanVersionMeta $latest $Index $State.references $projection
        amendment = Get-PlanAmendment $row
        history = @(for ($i = 0; $i -lt $row.versions.Count - 1; $i++) { $row.versions[$i] })
    }
    $planIds = @($Id)
    if ($Context) {
        $plans = @(foreach ($candidate in $Index.psbase.Values) {
            $version = $candidate.versions[-1]
            $possible = $version.record
            if ($possible.kind -cne 'plan' -or $possible.status -cne 'approved' -or
                (Get-PlanLifecycle $version) -cne 'active') { continue }
            $ancestor = $possible
            while ($null -ne $ancestor) {
                if ($ancestor.id -ceq $Id) { $possible; break }
                $ancestor = if ($ancestor.parentId) { $Index[$ancestor.parentId].versions[-1].record }
            }
        })
        $plans = @($plans | Sort-Object -Property { $_.order }, { $_.id })
        $planIds = @($plans | ForEach-Object { $_.id })
        $result['approvedPlans'] = $plans
        $result['approvedScope'] = if ($record.kind -ceq 'plan') {
            [ordered]@{ repository = $record.repository; revision = $record.revision; paths = $record.paths }
        }
        $result['references'] = $record.references
        $result['dependencies'] = @(foreach ($key in $record.dependencies) { $Index[$key].versions[-1].record })
    }
    $result['progress'] = @(Get-PlanProgressView $State $Index $planIds $projection)
    $result['planMetric'] = if ($record.kind -ceq 'plan' -and $record.status -ceq 'approved' -and $lifecycle -ceq 'active') {
        $metricRecord = @{ meta = $result.recordMeta; lifecycle = $lifecycle }
        foreach ($field in $recordFields) { $metricRecord[$field] = $record[$field] }
        (Get-WorkingPlanMetrics @{ records = @($metricRecord); progress = $result.progress }).planMetrics[0]
    }
    $result['affectedEvidence'] = @(foreach ($event in $result.progress) {
        foreach ($item in $event.evidence) {
            if (-not $item.applicable) {
                [ordered]@{
                    planId = $event.planId; progressId = $event.entry.id; criterionId = $item.criterionId
                    evidenceBasis = $item.evidenceBasis; basisStatus = $item.basisStatus
                    basisReason = $item.basisReason; unavailableReferences = $item.unavailableReferences
                }
            }
        }
    })
    if ($Context) {
        $result['checkpointKey'] = $record.checkpointKey
        foreach ($event in $result.progress) {
            if ($event.planId -ceq $Id -and $event.entry.checkpointKey) {
                $result['checkpointKey'] = $event.entry.checkpointKey
                break
            }
        }
    }
    $result
}
