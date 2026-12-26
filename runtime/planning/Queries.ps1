function Resolve-ContextRevision {
    if ($script:contextRevision) { return $script:contextRevision }
    $archive = Get-ContinuityContextArchive
    # A pin before the removal remains exact. Only descendants of the removal
    # can use the archived import, and a failed Git query never triggers fallback.
    $ancestry = Invoke-ContinuityGit $Repository @('merge-base','--is-ancestor',$archive.removal,$Revision) @(0,1,128)
    $script:contextRevision = if ($ancestry.Code -eq 0) { $archive.revision } else { $Revision }
    $script:contextRevision
}

function Read-Import {
    $archive = Get-ContinuityContextArchive
    $source = Read-Blob $archive.manifest $archive.sha256 (Resolve-ContextRevision)
    ConvertFrom-ContinuityJson ($encoding.GetBytes($source.text)) -UniqueProperties
}

function Read-WorkingPlans($Checkout) {
    $planner = Join-Path $scripts 'management/DevelopmentPlan.psm1'
    if (![IO.File]::Exists($planner)) { return }
    Import-Module $planner
    $snapshot = Invoke-PlanAction $Checkout 'List' $null $false $false
    $plans = @($snapshot.records | Where-Object kind -CEQ 'plan')
    $metrics = $snapshot.planningState
    $metrics['authority'] = $snapshot.authority
    $metrics['basis'] = $snapshot.basis
    $metrics['recordCount'] = @($snapshot.records).Count
    $metrics['approvedPlans'] = @($plans | Where-Object status -CEQ 'approved').Count
    $recentProgress = @($snapshot.progress | Select-Object -First 6)
    $metrics['progressTruncated'] = @($snapshot.progress).Count -gt 6 -or
        @($recentProgress | Where-Object { @($_.evidence).Count -gt 8 }).Count -gt 0
    $metrics['progress'] = @($recentProgress | ForEach-Object {
        @{
            planId = $_.planId
            progressId = $_.entry.id
            planRevision = $_.revisionNumber
            recordedAt = $_.recordedAt
            summary = $_.entry.summary
            status = $_.entry.status
            blockers = @($_.entry.blockers | Select-Object -First 4)
            evidence = @($_.evidence | Select-Object -First 8)
        }
    })
    $metrics
}
