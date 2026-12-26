function Read-Quality([string]$Action,$Task = $null) {
    $binding = if ($options['qualityRepository']) { Read-LocalPath $options['qualityRepository'] } else { $Repository }
    $arguments = @{Action=$Action;Engine=(Read-LocalPath $Engine);Repository=$binding}
    if ($Action -ne 'Tools') {
        if (!$options['qualityBaseline']) { throw 'Select an exact quality baseline in the local profile.' }
        if ($options['RequirementsPath']) { $arguments.RequirementsPath = Read-LocalPath $options['RequirementsPath'] }
        if ($options['RequirementsSha256']) { $arguments.RequirementsSha256 = $options['RequirementsSha256'] }
        $arguments.Baseline = $options['qualityBaseline']
        $arguments.Candidate = if ($options['qualityCandidate']) { $options['qualityCandidate'] } else { $Revision }
        if ($arguments.Baseline -cnotmatch '^[a-f0-9]{40}\z' -or $arguments.Candidate -cnotmatch '^[a-f0-9]{40}\z') {
            throw 'Quality baseline and candidate must be exact commits.'
        }
    }
    if ($Action -eq 'Report') {
        foreach ($key in 'SoftwareReportPath','AgentSessionPath','ArtifactPath','ClaimCheckpointRoot') {
            if ($options[$key]) { $arguments[$key] = Read-LocalPath $options[$key] }
        }
        if ($options['ClaimResultPath']) {
            $null = Resolve-ContinuityFile $binding $options['ClaimResultPath']
            $arguments.ClaimResultPath = $options['ClaimResultPath']
        }
        foreach ($key in 'SoftwareReportSha256','AgentManifestSha256','AgentSummarySha256',
            'AgentEvidenceIndexSha256','AgentQualityReportSha256','ArtifactSha256','Tool',
            'ClaimResultSha256','ClaimCheckpointId','ClaimEvidenceId','ClaimCheckId','TaskId','ManagementRevision') {
            if ($options[$key]) { $arguments[$key] = $options[$key] }
        }
    }
    if ($Task) {
        if ($arguments['ClaimResultPath'] -and $arguments['TaskId'] -cne $Task.id) {
            throw 'The selected evidence profile binds a claim to another task.'
        }
        $arguments.TaskId = $Task.id
        $arguments.ManagementRevision = $Revision
        $arguments.ManagementRepository = $Repository
        $arguments.ExpectedExecutionSha256 = $Task.executionSha256
    }
    $response = & (Join-Path $scripts 'task-quality.ps1') @arguments | ConvertFrom-Json -AsHashtable -Depth 48
    if ($response.schemaVersion -ne 1 -or $response.authority -cne 'quality-read-model') {
        throw 'Unsupported quality read-model schema or authority.'
    }
    if ($response['status'] -eq 'BLOCKED') { throw $response.reason }
    if ($Action -ne 'Tools' -and
        ($response.result.baseline -cne $arguments.Baseline -or $response.result.candidate -cne $arguments.Candidate -or ($Action -eq 'Report' -and $response.result.repository -cne $binding))) {
        throw 'Quality result disagrees with the requested revisions.'
    }
    $response
}
