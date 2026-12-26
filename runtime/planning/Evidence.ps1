function Get-SortedPlanValues([string[]]$Values) {
    $orderedValues = [string[]]@($Values)
    [Array]::Sort($orderedValues, [StringComparer]::Ordinal)
    return ,$orderedValues
}

function Get-PlanReferenceProvenance($Record, $Local) {
    $provenance = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
    foreach ($path in (Get-PlanReferencePaths $Record)) {
        $provenance[$path] = if ($Local.Contains($path)) { $Local[$path] }
        elseif ($Record.repository -and $Record.revision) {
            @{ source = 'declared-repository-revision'; repository = $Record.repository; revision = $Record.revision }
        }
        else { @{ source = 'unavailable' } }
    }
    $provenance
}

function Get-PlanDependencyMaterials($Record, $Index, $Local, $MaterialCache) {
    $materials = [ordered]@{}
    $pending = [Collections.Generic.Queue[string]]::new()
    foreach ($dependency in $Record.dependencies) { $pending.Enqueue($dependency) }
    while ($pending.Count) {
        $id = $pending.Dequeue()
        if ($materials.Contains($id)) { continue }
        $dependency = $Index[$id].versions[-1].record
        if ($MaterialCache.ContainsKey($id)) {
            $materials[$id] = $MaterialCache[$id]
            foreach ($nested in $dependency.dependencies) { $pending.Enqueue($nested) }
            continue
        }
        $requirements = [ordered]@{}
        $criteria = [ordered]@{}
        foreach ($item in $dependency.requirements) { $requirements[$item.id] = $item.text }
        foreach ($item in $dependency.acceptanceCriteria) {
            $criteria[$item.id] = @{ text = $item.text; requirementIds = Get-SortedPlanValues $item.requirementIds }
            if ($item.Contains('referencePaths')) {
                $criteria[$item.id]['referencePaths'] = Get-SortedPlanValues $item.referencePaths
            }
        }
        $materials[$id] = @{
            status = $dependency.status
            scope = $dependency.scope
            repository = $dependency.repository
            revision = $dependency.revision
            paths = Get-SortedPlanValues $dependency.paths
            description = $dependency.description
            specification = $dependency.specification
            references = Get-PlanReferenceProvenance $dependency $Local
            dependencies = Get-SortedPlanValues $dependency.dependencies
            requirements = $requirements
            criteria = $criteria
        }
        $MaterialCache[$id] = $materials[$id]
        foreach ($nested in $dependency.dependencies) { $pending.Enqueue($nested) }
    }
    $materials
}

function Get-PlanEvidenceBasis($Record, $Index, $Local, $Unavailable = @{}, $MaterialCache = @{}, [switch]$ReferencesOnly) {
    $basis = [ordered]@{}
    if ($Record.status -cne 'approved' -or $Record.kind -cne 'plan') { return $basis }
    $scope = @{
        scope = $Record.scope
        repository = $Record.repository
        revision = $Record.revision
        paths = Get-SortedPlanValues $Record.paths
        dependencies = Get-SortedPlanValues $Record.dependencies
        description = $Record.description
        specification = $Record.specification
        references = Get-SortedPlanValues @(Get-PlanReferencePaths $Record)
    }
    $dependencyUnavailable = @()
    if ($null -ne $Local) {
        $planReferences = Get-PlanReferenceProvenance $Record $Local
        $dependencyMaterials = Get-PlanDependencyMaterials $Record $Index $Local $MaterialCache
        $dependencyUnavailable = @(foreach ($entry in $dependencyMaterials.GetEnumerator()) {
            foreach ($path in $entry.Value.references.psbase.Keys) {
                if ($entry.Value.references[$path].source -ceq 'unavailable') { "$($entry.Key): $path" }
            }
        })
        $scope['referenceProvenance'] = $planReferences
        $scope['dependencyMaterials'] = $dependencyMaterials
    }
    foreach ($criterion in $Record.acceptanceCriteria) {
        $criterionScope = $scope
        $scoped = $criterion.Contains('referencePaths')
        if ($scoped) {
            $criterionScope = $scope.Clone()
            $criterionScope['referencePaths'] = Get-SortedPlanValues $criterion.referencePaths
            $criterionScope.Remove('references')
            if ($Record.specification -ceq $Record.specificationPath) { $criterionScope.Remove('specification') }
        }
        if ($null -ne $Local) {
            $unread = @($dependencyUnavailable)
            if ($scoped) {
                $relevant = [ordered]@{}
                foreach ($path in $criterion.referencePaths) {
                    if (!$Local.Contains($path) -or $Local[$path].source -cne 'management-worktree') { $unread += $path }
                    else { $relevant[$path] = $Local[$path] }
                }
                $criterionScope['referenceProvenance'] = $relevant
            } else {
                $unread += @($planReferences.psbase.Keys | Where-Object { $planReferences[$_].source -ceq 'unavailable' })
            }
            if ($unread.Count) {
                $Unavailable[$criterion.id] = Get-SortedPlanValues $unread
                continue
            }
        }
        if ($ReferencesOnly) { continue }
        $requirements = [ordered]@{}
        foreach ($requirement in $Record.requirements) {
            if (-not $criterion.requirementIds.Count -or $requirement.id -cin $criterion.requirementIds) {
                $requirements[$requirement.id] = $requirement.text
            }
        }
        $basis[$criterion.id] = Get-ContinuityValueHash @{ scope = $criterionScope; criterion = $criterion.text; requirements = $requirements }
    }
    $basis
}

function Get-PlanEvidenceObservation($Record, $Index, $Local, $Projection, [switch]$ReferencesOnly) {
    $existing = $Projection.observations[$Record.id]
    if (!$existing -or (!$ReferencesOnly -and $existing.referencesOnly)) {
        $unavailable = @{}
        $basis = Get-PlanEvidenceBasis $Record $Index $Local $unavailable $Projection.dependencies -ReferencesOnly:$ReferencesOnly
        $Projection.observations[$Record.id] = @{ basis = $basis; unavailable = $unavailable; referencesOnly = [bool]$ReferencesOnly }
    }
    $Projection.observations[$Record.id]
}

function Get-PlanVersionMeta($Version, $Index, $Local, $Projection = @{ observations = @{}; dependencies = @{} }) {
    [ordered]@{
        revisionNumber = $Version.revisionNumber
        savedAt = $Version.savedAt
        evidenceBasis = (Get-PlanEvidenceObservation $Version.record $Index $Local $Projection).basis
        referenceProvenance = Get-PlanReferenceProvenance $Version.record $Local
    }
}

function Get-PlanAmendment($Row) {
    if ($Row.versions.Count -lt 2) { return $null }
    $previous = $Row.versions[-2]
    $current = $Row.versions[-1]
    $before = Get-PlanEvidenceBasis $previous.record
    $after = Get-PlanEvidenceBasis $current.record
    [ordered]@{
        fromRevision = $previous.revisionNumber
        toRevision = $current.revisionNumber
        changedCriteria = @($before.psbase.Keys | Where-Object { $after.Contains($_) -and $before[$_] -cne $after[$_] })
        addedCriteria = @($after.psbase.Keys | Where-Object { -not $before.Contains($_) })
        removedCriteria = @($before.psbase.Keys | Where-Object { -not $after.Contains($_) })
    }
}

function Get-PlanProgressView($State, $Index, $PlanIds, $Projection = @{ observations = @{}; dependencies = @{} }) {
    $structural = @{}
    $scope = if ($null -ne $PlanIds) {
        ,([Collections.Generic.HashSet[string]]::new([string[]]$PlanIds, [StringComparer]::Ordinal))
    }
    for ($i = $State.ledger.progress.Count - 1; $i -ge 0; $i--) {
        $event = $State.ledger.progress[$i]
        $planId = $event.planId
        if ($null -ne $scope -and !$scope.Contains($planId)) { continue }
        $row = $Index[$planId]
        $latest = $row.versions[-1]
        # Older progress events can lack a digest to compare, but still report missing references.
        $hasRecordedBasis = $event.Contains('evidenceBasis') -and $event.evidenceBasis.psbase.Count -gt 0
        $current = Get-PlanEvidenceObservation $latest.record $Index $State.references $Projection -ReferencesOnly:(!$hasRecordedBasis)
        $recordedPlan = $row.versions[$event.revisionNumber - 1].record
        $approvedRevision = $recordedPlan.revision
        $evidence = @(foreach ($observation in $event.entry.evidence) {
            $id = $observation.criterionId
            $recorded = if ($event.Contains('evidenceBasis')) { $event.evidenceBasis[$id] }
            $applicable = $null -ne $recorded -and $current.basis[$id] -ceq $recorded
            $missingReferences = $current.unavailable[$id]
            $basisStatus = if ($applicable) { 'current' }
            elseif ($missingReferences -or ($recorded -and $State.publishedRevision)) { 'unverified' }
            elseif ($recorded) { 'stale' }
            else { 'not-recorded' }
            $basisReason = if ($applicable) { $null }
            elseif ($State.publishedRevision) { 'historical-snapshot' }
            elseif ($missingReferences) { 'reference-unavailable' }
            elseif (!$recorded) { 'fingerprint-not-recorded' }
            elseif ($latest.revisionNumber -eq $event.revisionNumber) { 'reference-or-dependency-changed' }
            else {
                if (!$structural.ContainsKey($planId)) {
                    $structural[$planId] = @{ current = Get-PlanEvidenceBasis $latest.record; recorded = @{} }
                }
                $materials = $structural[$planId]
                if (!$materials.recorded.ContainsKey($event.revisionNumber)) {
                    $materials.recorded[$event.revisionNumber] = Get-PlanEvidenceBasis $recordedPlan
                }
                if (!$materials.current.Contains($id)) { 'criterion-no-longer-approved' }
                elseif ($materials.current[$id] -cne $materials.recorded[$event.revisionNumber][$id]) { 'criterion-scope-changed' }
                else { 'reference-or-dependency-changed' }
            }
            [ordered]@{
                criterionId = $id
                observation = $observation.observation
                result = $observation.result
                artifact = $observation.artifact
                sha256 = $observation.sha256
                evidenceBasis = $recorded
                applicable = $applicable
                basisStatus = $basisStatus
                basisReason = $basisReason
                unavailableReferences = @($missingReferences | Where-Object { $_ })
                provenance = [ordered]@{
                    source = 'self-reported'
                    approvedRevision = $approvedRevision
                    reportedRevision = $event.entry.repositoryRevision
                    artifactStatus = if ($observation.artifact) { 'declared-sha256' } else { 'unattached' }
                    artifactAvailability = if ($observation.artifact) { 'unverified' } else { 'unattached' }
                }
            }
        })
        [ordered]@{
            planId = $planId
            planTitle = $recordedPlan.title
            planLifecycle = Get-PlanLifecycle $latest
            revisionNumber = $event.revisionNumber
            repository = $recordedPlan.repository
            recordedAt = $event.recordedAt
            entry = $event.entry
            evidence = $evidence
        }
    }
}
