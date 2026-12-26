#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Tools','Plan','Normalize','Prepare','Execute','Report','Applicability')][string]$Action,
    [string]$Engine,
    [string]$Repository,
    [string]$Baseline,
    [string]$Candidate,
    [switch]$IncludeWorktree,
    [string]$CheckId,
    [string]$Tool,
    [string]$ArtifactPath,
    [string]$ArtifactSha256,
    [string]$RequirementsPath,
    [string]$RequirementsSha256,
    [string]$SoftwareReportPath,
    [string]$SoftwareReportSha256,
    [string]$AgentSessionPath,
    [string]$AgentManifestSha256,
    [string]$AgentSummarySha256,
    [string]$AgentEvidenceIndexSha256,
    [string]$AgentQualityReportSha256,
    [ValidateSet('codex','claude-code')][string]$AgentFamily='codex',
    [string]$ManagementRevision,
    [string]$ManagementRepository,
    [ValidatePattern('^[a-f0-9]{64}\z')][string]$ExpectedExecutionSha256,
    [string]$TaskId,
    [string]$ClaimResultPath,
    [string]$ClaimResultSha256,
    [string]$ClaimCheckpointId,
    [string]$ClaimCheckpointRoot,
    [string]$ClaimEvidenceId,
    [string]$ClaimCheckId,
    [switch]$Human
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot 'continuity/Checkpoint.psm1')
Import-Module (Join-Path $PSScriptRoot 'continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'quality/Evidence.psm1')
Import-Module (Join-Path $PSScriptRoot 'quality/Adapters.psm1')
Import-Module (Join-Path $PSScriptRoot 'quality/Impact.psm1')
Import-Module (Join-Path $PSScriptRoot 'quality/Benchmarks.psm1')
Import-Module (Join-Path $PSScriptRoot 'quality/Fixture.psm1')
Import-Module (Join-Path $PSScriptRoot 'execution/Binding.psm1')

$rules = Split-Path -Parent $PSScriptRoot
$shell = Join-Path $PSHOME ($IsWindows ? 'pwsh.exe' : 'pwsh')

function Read-QualityNative([string[]]$Arguments) {
    if (!$enginePath -or [IO.Path]::GetFileName($enginePath) -cnotin @('cirnet-task','cirnet-task.exe') -or
        ![IO.File]::Exists($enginePath)) { throw 'Specify the trusted local cirnet-task executable.' }
    $value = Get-CirnetQualityJson $enginePath $rules (@('--json') + $Arguments)
    if ($value.schemaVersion -ne 1 -or !$value.Contains('result')) { throw 'Invalid native quality response.' }
    $value
}

function Get-QualityPlan {
    if (!$Repository -or !$Baseline -or !$Candidate) { throw 'Select the repository and exact baseline and candidate revisions.' }
    $plan = Get-CirnetQualityImpact -Repository $workspace -Baseline $Baseline -Candidate $Candidate -IncludeWorktree:$IncludeWorktree
    if ($RequirementsPath -or $RequirementsSha256) {
        $data = ConvertFrom-ContinuityJson (Read-CirnetQualityArtifact $RequirementsPath $RequirementsSha256) -UniqueProperties
        if ($data.Count -ne 2 -or $data.schemaVersion -ne 1 -or $data.requiredChecks -isnot [array] -or
            $data.requiredChecks.Count -gt 64) { throw 'Invalid pinned verification requirements.' }
        $ids = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
        foreach ($entry in $data.requiredChecks) {
            if ($entry -isnot [Collections.IDictionary] -or $entry.Count -ne 2 -or
                $entry.id -cnotmatch '^[a-z0-9][a-z0-9-]{0,63}$' -or !$ids.Add($entry.id) -or
                $entry.criterionIds -isnot [array] -or !$entry.criterionIds.Count -or
                @($entry.criterionIds | Where-Object { $_ -cnotmatch '^AC-[0-9]{2,4}$' }).Count) {
                throw 'Invalid required check identity or acceptance criterion.'
            }
            $previous = @((@($plan.requiredChecks) + @($plan.unaffectedChecks)) | Where-Object id -CEQ $entry.id)
            if ($previous.Count -gt 1) { throw 'Ambiguous verification obligation.' }
            if ($previous.Count -and
                (Get-ContinuityValueHash @($previous[0].criterionIds | Sort-Object -CaseSensitive -Unique)) -cne
                (Get-ContinuityValueHash @($entry.criterionIds | Sort-Object -CaseSensitive -Unique))) {
                # The owner may add a requirement, but assigning a new label cannot
                # change what an existing assertion measures.
                $coverageId = "owner-coverage-$($entry.id)"
                if ($coverageId.Length -gt 64 -or @((@($plan.requiredChecks) + @($plan.unaffectedChecks)) |
                    Where-Object id -CEQ $coverageId).Count -or $ids.Contains($coverageId)) {
                    throw 'Ambiguous extra owner coverage obligation.'
                }
                $plan.requiredChecks += @{
                    id=$coverageId; criterionIds=@($entry.criterionIds | Sort-Object -CaseSensitive -Unique)
                    reason="Pinned criteria for $($entry.id) require additional evidence beyond its existing mapping."
                    inputPaths=@()
                }
                continue
            }
            $plan.requiredChecks = @($plan.requiredChecks | Where-Object id -CNE $entry.id)
            $plan.unaffectedChecks = @($plan.unaffectedChecks | Where-Object id -CNE $entry.id)
            $plan.requiredChecks += @{
                id=$entry.id; criterionIds=@($entry.criterionIds | Sort-Object -CaseSensitive -Unique)
                reason='Pinned owner acceptance criteria require this check.'
                inputPaths=if ($previous.Count) { @($previous[0].inputPaths) } else { @() }
            }
        }
        $plan.requiredChecks = @($plan.requiredChecks | Sort-Object id -CaseSensitive)
    }
    $plan
}

function Read-QualityDomains {
    $software = if ($SoftwareReportPath -or $SoftwareReportSha256) {
        Get-CirnetSoftwareBenchmark -ReportPath $SoftwareReportPath -ReportSha256 $SoftwareReportSha256
    }
    $agent = if ($AgentSessionPath -or $AgentManifestSha256) {
        $pins=@{SessionPath=$AgentSessionPath;ManifestSha256=$AgentManifestSha256}
        if($AgentSummarySha256){$pins.SummarySha256=$AgentSummarySha256}
        if($AgentEvidenceIndexSha256){$pins.EvidenceIndexSha256=$AgentEvidenceIndexSha256}
        if($AgentQualityReportSha256){$pins.QualityReportSha256=$AgentQualityReportSha256}
        Get-CirnetAgentBenchmark @pins
    }
    @{software=$software;agent=$agent}
}

function Read-QualityContexts {
    $task = if ($ManagementRevision -or ($TaskId -and !$ClaimResultPath)) {
        if (!$TaskId -or $ManagementRevision -cnotmatch '^[a-f0-9]{40}$') { throw 'Supply an exact staged management revision and Task ID.' }
        $management = if ($ManagementRepository) { Resolve-CirnetRoot -Path $ManagementRepository } else { $rules }
        $context = Read-QualityNative @('--repo',$management,'--rev',$ManagementRevision,'context',$TaskId.ToUpperInvariant())
        if ($context.authority -cne 'staged-read-only' -or $context.revision -cne $ManagementRevision -or
            $context.result.task.id -cne $TaskId.ToUpperInvariant() -or
            ($ExpectedExecutionSha256 -and $context.result.task.executionSha256 -cne $ExpectedExecutionSha256)) {
            throw 'The selected staged task identity changed. Refresh the task before verification preview.'
        }
        $context
    }
    @{task=$task}
}

function Read-QualityClaim {
    if (!$ClaimResultPath -and !$ClaimResultSha256 -and !$ClaimCheckpointId -and !$ClaimEvidenceId) { return }
    if (!$TaskId -or !$ClaimResultPath -or !$ClaimResultSha256 -or !$ClaimCheckpointId -or !$ClaimEvidenceId) {
        throw 'Supply the complete existing claim and checkpoint pin for claim reporting.'
    }
    $argsForClaim=@('-NoProfile','-NonInteractive','-File',(Join-Path $PSScriptRoot 'report-claim.ps1'),
        '-Repository',$workspace,'-TaskId',$TaskId.ToLowerInvariant(),'-EvidenceId',$ClaimEvidenceId,
        '-ExpectedCheckpointId',$ClaimCheckpointId,'-ResultPath',$ClaimResultPath,'-ResultSha256',$ClaimResultSha256)
    if ($ClaimCheckpointRoot) { $argsForClaim+=@('-CheckpointRoot',$ClaimCheckpointRoot) }
    Get-CirnetQualityJson $shell $rules $argsForClaim @(0,1,2,3)
}

function Read-QualityClaimCheckpoint {
    if (!$ClaimCheckId) { return }
    if (!$TaskId -or !$ClaimResultPath -or !$ClaimResultSha256 -or !$ClaimCheckpointId -or !$ClaimEvidenceId) {
        throw 'A claim mapping requires the original verified result and its Task Continuity identity.'
    }
    $arguments = @{Repository=$workspace;TaskId=$TaskId.ToLowerInvariant();AgentFamily=$AgentFamily}
    if ($ClaimCheckpointRoot) { $arguments.CheckpointRoot=$ClaimCheckpointRoot }
    & (Join-Path $PSScriptRoot 'task-continuity.ps1') status @arguments
}

function Get-NormalizedArtifact {
    if (!$Tool -or !$ArtifactPath -or !$ArtifactSha256) { throw 'Select an adapter and supply the original artifact and exact SHA-256.' }
    $bytes = Read-CirnetQualityArtifact $ArtifactPath $ArtifactSha256
    $normalized = ConvertFrom-CirnetQualityResult -Tool $Tool -Bytes $bytes
    [ordered]@{provenance='record-consistent';originalArtifact=@{path=$ArtifactPath;sha256=$ArtifactSha256};normalized=$normalized}
}

function Get-FixtureOperation($Plan) {
    if (!$CheckId -or $CheckId -cnotin @($Plan.requiredChecks.id)) {
        throw 'Execution must select a currently required fixture check.'
    }
    $repo = Get-QualityFixtureRepository $workspace
    $check = @($Plan.requiredChecks | Where-Object id -CEQ $CheckId)
    $digest = Get-CirnetHash $enginePath
    if ($Action -ceq 'Prepare') {
        $prepared = Get-QualityFixtureCheck $repo $Plan $check[0]
        $receipt = Get-QualityFixtureReceipt $prepared $Plan $digest
        return [ordered]@{
            checkId=$CheckId; state='PREVIEW'; authorization='NOT_GRANTED_BY_PREVIEW'; receiptPath=$receipt.path
            receipt=$receipt.text; basisSha256=$receipt.basisSha256; command=@($prepared.node) + $prepared.arguments
        }
    }
    $locks = Lock-ExecutionWorktrees @($repo.root)
    try {
        $currentPlan = Get-QualityPlan
        if ((Get-ContinuityValueHash $currentPlan.changes) -cne (Get-ContinuityValueHash $Plan.changes)) {
            throw 'Change inventory changed before fixture dispatch.'
        }
        $prepared = Get-QualityFixtureCheck $repo $currentPlan $check[0]
        Invoke-QualityFixtureCheck $prepared $currentPlan $digest
    }
    finally { Unlock-ExecutionWorktrees $locks }
}

function Get-EvidenceRows($Plan, $Claim, $ClaimCheckpoint) {
    $rows = @()
    $fixture = $null
    $continuity = $null
    if (@((@($Plan.requiredChecks) + @($Plan.unaffectedChecks)) |
        Where-Object { $_.id -cin @('fixture-docs','fixture-unit') }).Count) {
        try {
            $fixture = Get-QualityFixtureRepository $workspace
            $continuity = Read-QualityFixtureCheckpoint (Get-QualityFixtureArgs $fixture)
        }
        catch { $fixture = $null; $continuity = $null }
    }
    foreach ($entry in (@($Plan.requiredChecks) + @($Plan.unaffectedChecks)) | Sort-Object id -CaseSensitive) {
        $row = $null
        if ($fixture -and $entry.id -cin @('fixture-docs','fixture-unit')) {
            try {
                $check = Get-QualityFixtureCheck $fixture $Plan $entry
                $row = Get-QualityFixtureObservation $check $continuity
            }
            catch {
                $row = [ordered]@{id=$entry.id;criterionIds=@($entry.criterionIds);originalVerdict='NOT_RUN';
                    applicability='incomplete';provenance='none';reviewStatus='NOT_RUN';reason=$_.Exception.Message}
            }
        }
        if (!$row -and $entry.id -ceq $ClaimCheckId) {
            $row = Get-CirnetQualityClaimObservation $Plan $entry $Claim $ClaimCheckpoint $ClaimEvidenceId $ClaimCheckpointId $ClaimResultPath $ClaimResultSha256
        }
        if (!$row) {
            $row = [ordered]@{id=$entry.id;criterionIds=@($entry.criterionIds);originalVerdict='NOT_RUN';
                applicability='unavailable';provenance='none';reviewStatus='NOT_RUN';reason='No bound current evidence was supplied.'}
        }
        $row.required = $entry.id -cin @($Plan.requiredChecks.id)
        $row.selectionReason = $entry.reason
        $rows += $row
    }
    ,$rows
}

function Read-QualityCatalog([object[]]$Expected) {
    $native = Read-QualityNative @('quality','tools')
    $mismatch = 'The native quality catalog does not match this checkout. Rebuild or update cirnet-task.'
    if ($native['authority'] -cne 'quality-read-model' -or $native.result -isnot [array] -or
        $native.result.Count -ne $Expected.Count) {
        throw $mismatch
    }

    $remaining = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    foreach ($tool in $Expected) { $remaining.Add($tool.id, $tool.format) }
    foreach ($descriptor in $native.result) {
        if ($descriptor -isnot [Collections.IDictionary] -or $descriptor['id'] -isnot [string] -or
            $descriptor['format'] -isnot [string] -or !$remaining.ContainsKey($descriptor['id']) -or
            $remaining[$descriptor['id']] -cne $descriptor['format']) {
            throw $mismatch
        }
        [void]$remaining.Remove($descriptor['id'])
    }
    $native.result
}

function Invoke-QualityAction {
    switch -CaseSensitive ($Action) {
        'Tools' {
            $known = @(Read-QualityCatalog @(Get-CirnetQualityTools -Repository $workspace -CatalogOnly))
            $available = @(Get-CirnetQualityTools -Repository $workspace)
            return [ordered]@{catalog=$known;tools=$available}
        }
        'Normalize' { return Get-NormalizedArtifact }
        'Applicability' {
            $request = ConvertFrom-ContinuityJson (Read-CirnetQualityArtifact $ArtifactPath $ArtifactSha256) -UniqueProperties
            if ($request.schemaVersion -ne 1 -or !$request.Contains('expected') -or !$request.Contains('recorded')) {
                throw 'Invalid comparison request.'
            }
            return @{provenance='record-consistent';evaluation=(Compare-CirnetQualityBasis $request.expected $request.recorded)}
        }
    }
    $plan = Get-QualityPlan
    if ($Action -ceq 'Plan') { return $plan }
    $null = Read-QualityCatalog @(Get-CirnetQualityTools -Repository $workspace -CatalogOnly)
    if ($Action -cin @('Prepare','Execute')) {
        return Get-FixtureOperation $plan
    }
    $claim = Read-QualityClaim
    $claimCheckpoint = Read-QualityClaimCheckpoint
    $knownChecks = @((@($plan.requiredChecks) + @($plan.unaffectedChecks)) | ForEach-Object id)
    if ($ClaimCheckId -and $ClaimCheckId -cnotin $knownChecks) {
        throw 'The selected claim mapping is outside the verification plan.'
    }
    $rows = Get-EvidenceRows $plan $claim $claimCheckpoint
    $required = @($rows | Where-Object required)
    $tokens = @($required | ForEach-Object { "$($_.id):$($_.originalVerdict):$($_.applicability):$($_.provenance)" })
    $aggregate = (Read-QualityNative (@('quality','aggregate') + $tokens)).result
    $contexts = Read-QualityContexts
    $domains = Read-QualityDomains
    [ordered]@{
        repository=$workspace; baseline=$plan.baseline; candidate=$plan.candidate; task=$contexts.task
        plan=$plan; checks=$rows; technical=$aggregate
        acceptance=@{
            state=if ($aggregate.technicalChecksSatisfied) {'independent-review-required'} else {'technical-checks-outstanding'}
            readyForIndependentReview=[bool]$aggregate.technicalChecksSatisfied
            readyForOwnerAcceptance=$false
            ownerAccepted=$false
        }
        executionProgress=$null
        domains=@{
            testingAndCodeQuality=@{checks=$rows;normalized=if ($Tool -or $ArtifactPath) { Get-NormalizedArtifact };verifiedClaim=$claim}
            softwarePerformance=$domains.software
            agentBenchmark=$domains.agent
        }
    }
}

try {
    if (($ManagementRepository -or $ExpectedExecutionSha256) -and ($Action -cne 'Report' -or !$ManagementRevision -or !$TaskId)) {
        throw 'The management repository and execution digest require a pinned Report task.'
    }
    $workspace = if ($Repository) { (Get-Item -LiteralPath (Resolve-CirnetRoot -Path $Repository)).FullName } else { $rules }
    $enginePath = if ($Engine) { Resolve-CirnetRoot -Path $Engine } else { $null }
    $result = Invoke-QualityAction
    $envelope = [ordered]@{schemaVersion=1;authority='quality-read-model';result=$result}
    if ($Human) { $envelope | Out-String -Width 160 }
    else { ConvertTo-Json -InputObject $envelope -Depth 42 -Compress }
    exit 0
}
catch {
    [ordered]@{schemaVersion=1;authority='quality-read-model';status='BLOCKED';reason=$_.Exception.Message} |
        ConvertTo-Json -Compress
    exit 2
}
