function Test-PlanCommittedHistory($Repository, $Request) {
    Assert-PlanFields $Request @('baseRevision', 'revision') 'ValidateHistory request'
    foreach ($field in @('baseRevision', 'revision')) {
        $value = $Request[$field]
        if ($value -isnot [string] -or $value -cnotmatch '^[a-f0-9]{40}\z') {
            Stop-PlanOperation 'ValidateHistory requires two exact lowercase commit IDs.'
        }
        $commit = (Invoke-ContinuityGit $Repository.root @('rev-parse', '--verify', '--quiet', "$value^{commit}") @(0, 1)).Text.Trim()
        if ($commit -cne $value) { Stop-PlanOperation 'An exact validation commit is not available.' 'BLOCKED' }
    }
    $base = $Request['baseRevision']
    $head = $Request['revision']
    if (-not (Test-PlanAncestor $Repository $base $head)) {
        Stop-PlanOperation 'The ledger validation base is outside the selected commit history.' 'BLOCKED'
    }
    $edges = (Invoke-ContinuityGit $Repository.root @('log', '--format=%H %P', '--full-history', '--reverse',
        '--diff-merges=first-parent', "$base..$head", '--', $ledgerPath)).Text -split '\r?\n'
    $baseLedger = Get-CommitPlanLedger $Repository $base
    $lastCommit = $base
    $lastLedger = $baseLedger
    foreach ($edge in $edges) {
        if (-not $edge) { continue }
        $commit, $parent = $edge.Split(' ', [StringSplitOptions]::RemoveEmptyEntries) | Select-Object -First 2
        # Validate introduced ledger changes against their actual first parent, including intermediate changes.
        $previous = if ($parent -ceq $lastCommit) { $lastLedger }
        elseif ($parent) { Get-CommitPlanLedger $Repository $parent }
        else { @{ schemaVersion = 1; records = @(); progress = @() } }
        $lastLedger = Get-CommitPlanLedger $Repository $commit -Required
        $lastCommit = $commit
        if ($null -eq (Get-PlanLedgerDelta $previous $lastLedger)) {
            Stop-PlanOperation "Commit $commit rewrites or omits existing planning revisions or progress."
        }
    }
    $finalLedger = if ($lastCommit -ceq $head -and $lastCommit -cne $base) { $lastLedger }
    else { Get-CommitPlanLedger $Repository $head -Required }
    $delta = Get-PlanLedgerDelta $baseLedger $finalLedger
    if ($null -eq $delta) { Stop-PlanOperation 'The final ledger rewrites or omits existing revisions or progress.' }
    @{ baseRevision = $base; revision = $head; sourcePath = $ledgerPath }
}

function Invoke-PlanAction($Repository, [string]$Action, $Request, [bool]$Owner, [bool]$Isolated) {
    if ($Action -ceq 'ValidateHistory') { return Test-PlanCommittedHistory $Repository $Request }
    if ($Action -in @('PreviewPublication', 'Publish')) {
        return Invoke-PlanPublication $Repository $Action $Request $Owner $Isolated
    }
    if ($Action -ceq 'SyncStatus') {
        if ($null -ne $Request) { Assert-PlanFields $Request @() 'SyncStatus request' }
        try { return Get-PlanSyncStatus $Repository (Get-PlanState $Repository) }
        catch {
            if (-not $_.Exception.Data.Contains('PlanStatus')) { throw }
            $unavailable = @{ sync = @{ head = ''; published = ''; position = 'conflicting'; reason = $_.Exception.Message }; delta = $null }
            return Get-PlanSyncStatus $Repository $unavailable
        }
    }
    switch ($Action) {
        'Save' {
            Assert-PlanFields $Request @('basis', 'confirmOwner', 'record') 'Save request'
            if ($Request.Contains('confirmOwner') -and $Request['confirmOwner'] -isnot [bool]) {
                Stop-PlanOperation 'confirmOwner must be a boolean.'
            }
            if (-not ($Owner -or $Request['confirmOwner'])) {
                Stop-PlanOperation 'Saving an owner revision requires explicit owner confirmation.' 'BLOCKED'
            }
        }
        'PreviewLifecycle' {
            $fields = if ($Request -is [Collections.IDictionary] -and $Request['operation'] -ceq 'PermanentDelete') {
                @('recordIds', 'operation')
            } else { @('id', 'operation') }
            Assert-PlanFields $Request $fields 'PreviewLifecycle request'
        }
        'PermanentDelete' {
            Assert-PlanFields $Request @('recordIds', 'basis', 'fingerprint', 'confirmOwner') 'PermanentDelete request'
            if ($Request['confirmOwner'] -isnot [bool] -or !$Request['confirmOwner']) {
                Stop-PlanOperation 'Permanent deletion requires explicit confirmation of the reviewed selection.' 'BLOCKED'
            }
        }
        { $_ -cin @('Archive', 'Delete', 'Restore') } {
            Assert-PlanFields $Request @('id', 'basis', 'confirmOwner') "$Action request"
            if ($Request.Contains('confirmOwner') -and $Request['confirmOwner'] -isnot [bool]) {
                Stop-PlanOperation 'confirmOwner must be a boolean.'
            }
            if (-not ($Owner -or $Request['confirmOwner'])) {
                Stop-PlanOperation 'A lifecycle change requires explicit owner confirmation.' 'BLOCKED'
            }
        }
        'RecordProgress' {
            Assert-PlanFields $Request @('id', 'basis', 'entry') 'RecordProgress request'
            Assert-PlanFields $Request['entry'] $progressFields 'entry'
        }
        { $_ -in @('Read', 'Context') } { Assert-PlanFields $Request @('id', 'publishedRevision') "$Action request" }
        'List' {
            if ($null -ne $Request) {
                Assert-PlanFields $Request @('publishedRevision', 'includeInactive', 'summaryOnly') 'List request'
                foreach ($name in @('includeInactive', 'summaryOnly')) {
                    if ($Request.Contains($name) -and $Request[$name] -isnot [bool]) {
                        Stop-PlanOperation "$name must be a boolean."
                    }
                }
            }
        }
        'Export' { Assert-PlanFields $Request @('publishedRevision') 'Export request' }
    }
    $writes = $Action -in @('Save', 'RecordProgress', 'Archive', 'Delete', 'Restore', 'PermanentDelete')
    $mutex = if ($writes) { Lock-PlanWorktree $Repository.root }
    try {
        if ($writes) { Assert-PlanWriteScope $Repository $Isolated }
        $fromPublication = $null -ne $Request -and $Request.Contains('publishedRevision')
        if ($Action -ceq 'Export' -and -not $fromPublication) {
            Stop-PlanOperation 'Export requires an exact publishedRevision.'
        }
        $retirement = $Action -ceq 'PermanentDelete' -or
            ($Action -ceq 'PreviewLifecycle' -and $Request['operation'] -ceq 'PermanentDelete')
        $state = if ($fromPublication) { Get-PublishedPlanState $Repository $Request['publishedRevision'] }
        else {
            $local = Get-PlanState $Repository -SkipDelta:(!$retirement)
            if (-not $Isolated -and $local.sync.branch -cne $masterRef) {
                Stop-PlanOperation 'Open the master worktree or supply the exact publishedRevision on origin/master.' 'BLOCKED'
            }
            $local
        }
        $index = if ($fromPublication) { Get-RecordIndex $state.ledger } else { $state.index }

        switch ($Action) {
            'Export' {
                return [ordered]@{
                    authority = $state.authority; sourcePath = $ledgerPath
                    publishedRevision = $state.publishedRevision; ledger = $state.ledger
                }
            }
            'List' {
                $includeInactive = $null -ne $Request -and $Request['includeInactive']
                $summaryOnly = $null -ne $Request -and $Request['summaryOnly']
                $projection = @{ observations = @{}; dependencies = @{} }
                $fields = if ($summaryOnly) {
                    @('id', 'kind', 'title', 'parentId', 'scope', 'repository', 'status', 'order', 'acceptanceCriteria')
                } else { $recordFields }
                $records = @(
                    $versions = @(foreach ($row in $index.psbase.Values) {
                        $latest = $row.versions[-1]
                        if ($includeInactive -or (Get-PlanLifecycle $latest) -ceq 'active') { $latest }
                    })
                    foreach ($version in ($versions | Sort-Object -Property { $_.record.order }, { $_.record.id })) {
                        $lifecycle = Get-PlanLifecycle $version
                        $summary = [ordered]@{}
                        foreach ($field in $fields) { $summary[$field] = $version.record[$field] }
                        $summary['lifecycle'] = $lifecycle
                        $summary['meta'] = if ($summaryOnly) {
                            @{ revisionNumber = $version.revisionNumber; savedAt = $version.savedAt }
                        } else { Get-PlanVersionMeta $version $index $state.references $projection }
                        $summary
                    }
                )
                $progressScope = if ($summaryOnly) {
                    ,@(foreach ($record in $records) {
                        if ($record.kind -ceq 'plan' -and $record.status -ceq 'approved' -and $record.lifecycle -ceq 'active') {
                            $record.id
                        }
                    })
                }
                $progress = @(Get-PlanProgressView $state $index $progressScope $projection)
                $planningState = Get-WorkingPlanMetrics @{ records = $records; progress = $progress }
                if ($summaryOnly) {
                    foreach ($record in $records) { $record.Remove('acceptanceCriteria') }
                }
                return [ordered]@{
                    authority = $state.authority
                    sourcePath = $ledgerPath
                    publishedRevision = $state.publishedRevision
                    basis = $state.basis
                    records = $records
                    progress = @(if (!$summaryOnly) { $progress })
                    planningState = $planningState
                }
            }
            'PreviewLifecycle' {
                if ($Request['operation'] -ceq 'PermanentDelete') {
                    return (Get-PlanPermanentDelete $state $index $Request).preview
                }
                $id = Get-PlanId $Request['id'] 'id'
                $operation = Get-PlanChoice $Request['operation'] 'operation' @('Archive', 'Delete', 'Restore')
                return Get-PlanLifecyclePreview $state $index $id $operation
            }
            'PermanentDelete' {
                Assert-PlanBasis $Request $state
                $operation = Get-PlanPermanentDelete $state $index $Request
                if ($Request['fingerprint'] -cne $operation.preview.fingerprint) {
                    Stop-PlanOperation 'The exact deletion preview no longer matches the selection. Review a fresh preview.' 'BLOCKED'
                }
                if (!$operation.preview.canApply) {
                    Stop-PlanOperation 'The selection contains protected records or retained references. Review a fresh deletion preview.' 'BLOCKED'
                }
                $state.ledger = $operation.ledger
                $saved = Write-PlanState $Repository $state
                return @{ basis = $saved.basis; removedRecordIds = $operation.preview.recordIds }
            }
            { $_ -cin @('Archive', 'Delete', 'Restore') } {
                Assert-PlanBasis $Request $state
                $id = Get-PlanId $Request['id'] 'id'
                $preview = Get-PlanLifecyclePreview $state $index $id $Action
                if (-not $preview.canApply) {
                    $ids = @($preview.blockers | ForEach-Object { $_.id } | Sort-Object -Unique)
                    if ($ids.Count) {
                        $listed = ($ids | Select-Object -First 10) -join ', '
                        Stop-PlanOperation "$Action is blocked by $($ids.Count) related record(s): $listed." 'BLOCKED'
                    }
                    Stop-PlanOperation "$Action is not available for the current lifecycle state." 'BLOCKED'
                }
                $row = $index[$id]
                $row.versions += [ordered]@{
                    revisionNumber = $row.versions.Count + 1; savedAt = Get-PlanTimestamp
                    record = $row.versions[-1].record; lifecycle = $preview.targetLifecycle
                }
                Assert-PlanGraph $index
            }
            'Save' {
                Assert-PlanBasis $Request $state
                $record = ConvertTo-PlanRecord $Request['record']
                $id = $record.id
                $row = $index[$id]
                if ($null -eq $row) {
                    if ($state.ledger.Contains('retiredIds') -and $id -cin $state.ledger.retiredIds) {
                        Stop-PlanOperation 'This ID belongs to a permanently deleted record. Choose a new ID.' 'BLOCKED'
                    }
                    $row = [ordered]@{ versions = @() }
                    $state.ledger.records += $row
                    $index[$id] = $row
                }
                else {
                    if ((Get-PlanLifecycle $row.versions[-1]) -cne 'active') {
                        Stop-PlanOperation 'Restore the inactive planning record before editing it.' 'BLOCKED'
                    }
                    $latest = $row.versions[-1].record
                    if ($latest.kind -cne $record.kind) { Stop-PlanOperation 'An existing record cannot change kind.' }
                    if ((Get-ContinuityValueHash $latest) -ceq (Get-ContinuityValueHash $record)) {
                        return Get-PlanReadResult $state $index $id $false
                    }
                }
                $row.versions += [ordered]@{ revisionNumber = $row.versions.Count + 1; savedAt = Get-PlanTimestamp; record = $record }
                Assert-PlanGraph $index
            }
            'RecordProgress' {
                $id = Get-PlanId $Request['id'] 'id'
                $row = $index[$id]
                if ($null -eq $row) { Stop-PlanOperation 'The requested plan was not found.' 'BLOCKED' }
                if ((Get-PlanLifecycle $row.versions[-1]) -cne 'active') {
                    Stop-PlanOperation 'Restore the inactive plan before recording progress.' 'BLOCKED'
                }
                $entryId = Get-PlanId $Request['entry']['id'] 'entry.id'
                foreach ($event in $state.ledger.progress) {
                    if ($event.planId -cne $id -or $event.entry.id -cne $entryId) { continue }
                    $retry = ConvertTo-ProgressEntry $Request['entry'] $row.versions[$event.revisionNumber - 1].record
                    if ((Get-ContinuityValueHash $retry) -ceq (Get-ContinuityValueHash $event.entry)) {
                        return Get-PlanReadResult $state $index $id $false
                    }
                    Stop-PlanOperation 'This progress ID has already been recorded with different contents.' 'BLOCKED'
                }
                Assert-PlanBasis $Request $state
                $latest = $row.versions[-1]
                if ($latest.record.kind -cne 'plan' -or $latest.record.status -cne 'approved') {
                    Stop-PlanOperation 'Progress requires a current approved plan.' 'BLOCKED'
                }
                $entry = ConvertTo-ProgressEntry $Request['entry'] $latest.record
                $currentBasis = Get-PlanEvidenceBasis $latest.record $index $state.references
                $evidenceBasis = [ordered]@{}
                foreach ($observation in $entry.evidence) {
                    if ($currentBasis.Contains($observation.criterionId)) {
                        $evidenceBasis[$observation.criterionId] = $currentBasis[$observation.criterionId]
                    }
                }
                $state.ledger.progress += [ordered]@{
                    planId = $id
                    revisionNumber = $latest.revisionNumber
                    recordedAt = Get-PlanTimestamp
                    evidenceBasis = $evidenceBasis
                    entry = $entry
                }
            }
            default { return Get-PlanReadResult $state $index (Get-PlanId $Request['id'] 'id') ($Action -ceq 'Context') }
        }
        $saved = Write-PlanState $Repository $state
        Get-PlanReadResult $saved $saved.index $id $false
    }
    finally {
        if ($null -ne $mutex) {
            try { $mutex.ReleaseMutex() }
            finally { $mutex.Dispose() }
        }
    }
}
