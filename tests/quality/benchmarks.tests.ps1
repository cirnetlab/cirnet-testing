#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
Import-Module (Join-Path $repo 'scripts/quality/Benchmarks.psm1') -Force

function Assert-Equal($Actual, $Expected, [string]$Label) {
    if ($Actual -cne $Expected) { throw "Unexpected ${Label}: '$Actual' (expected '$Expected')." }
}

function Assert-Rejected([scriptblock]$Action, [string]$Message) {
    try { $null = & $Action }
    catch {
        if ($_.Exception.Message -notlike "*$Message*") { throw }
        return
    }
    throw "Expected rejection matching '$Message'."
}

function Write-Json([string]$Path, $Data) {
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Path))
    [IO.File]::WriteAllText($Path, (ConvertTo-Json -InputObject $Data -Depth 20))
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function New-IndexedFile([string]$Root, [string]$Relative, $Data) {
    $path = Join-Path $Root $Relative
    $digest = Write-Json $path $Data
    @{ sha256 = $digest; bytes = (Get-Item -LiteralPath $path).Length }
}

$temp = (Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName
$root = Join-Path $temp ('cirnet-quality-benchmarks-' + [Guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($root)
$storage = $env:CIRNET_LOCAL_STORAGE_ROOT
try {
    $env:CIRNET_LOCAL_STORAGE_ROOT = $null
    $shell = (Get-Process -Id $PID).Path
    & $shell -NoLogo -NoProfile -File (Join-Path $repo 'scripts/benchmark/run.ps1') -IsolatedFixture -Session 'phase5-preview' -CaseId E02 -OutputRoot $root
    Assert-Equal $LASTEXITCODE 0 'owner Agent preview exit'
    $previewPath = Join-Path $root 'phase5-preview'
    $manifestDigest = (Get-FileHash -LiteralPath (Join-Path $previewPath 'manifest.json')).Hash
    $preview = Get-CirnetAgentBenchmark -SessionPath $previewPath -ManifestSha256 $manifestDigest
    Assert-Equal $preview.mode 'PREVIEW' 'Agent mode'
    Assert-Equal $preview.status 'NOT_RUN' 'preview verdict'
    Assert-Equal $preview.plannedRoleCalls 1 'preview planned calls'
    Assert-Equal $preview.observedRoleCalls 0 'preview observed calls'
    Assert-Equal $preview.observedNativeCalls 0 'preview native calls'
    Assert-Equal $preview.cases[0].id 'E02' 'preview scenario'
    Assert-Equal $preview.cases[0].metrics.inputTokens $null 'preview input tokens'
    Assert-Equal $preview.cases[0].metrics.durationMilliseconds $null 'preview duration'
    Assert-Equal $preview.cases[0].metrics.toolCalls $null 'preview tool calls'
    Assert-Equal @($preview.cases[0].quality.verificationCoverage.checks).Count 1 'frozen verification rubrics'
    Assert-Equal @(Get-ChildItem -LiteralPath (Join-Path $previewPath 'trials')).Count 0 'owner preview trial count'
    Assert-Rejected { Get-CirnetAgentBenchmark -SessionPath $previewPath -ManifestSha256 ('f' * 64) } 'digest mismatch'

    # Synthetic existing-format artifacts exercise interchange without any client invocation.
    $agentRoot = Join-Path $root 'phase5-test-shim'
    $caseId = 'E02'
    $rolePath = "trials/$caseId/Direct/run.json"
    $sessionFile = "trials/$caseId/Direct/session.json"
    $revision = '1' * 40
    $pin = '2' * 64
    $catalog = @(@{ id = $caseId; language = 'JavaScript'; rubric = @('task'); architecture = @('scope');
                    verification = @('unit'); optionalVerification = @() })
    $catalogFile = New-IndexedFile $agentRoot 'evaluator/cases.json' $catalog
    $files = @{
        'manifest.json' = New-IndexedFile $agentRoot 'manifest.json' @{
            schema = 3; mode = 'TEST_SHIM'; cohort = 'Candidate'; sourceRevision = $revision; sourceKind = 'WORKTREE'
            session = 'phase5-test-shim'; modelRequested = 'fixture'; effortRequested = 'high'; maximumRoleCalls = 1
            timeoutSecondsPerRole = 10; inputMeasurement = 'DISABLED'; cases = @($caseId)
            evaluator = @{ 'cases.json' = $catalogFile.sha256; 'checks.mjs' = $pin }
            runner = @{ 'scripts/benchmark/role.ps1' = $pin; 'scripts/benchmark/report.mjs' = $pin }
        }
        'compatibility-summary.json' = New-IndexedFile $agentRoot 'compatibility-summary.json' @{
            schema = 3; mode = 'TEST_SHIM'; cohort = 'Candidate'; independentReview = 'NOT_RUN'
            modelRequested = 'fixture'; effortRequested = 'high'; maximumRoleCalls = 1
            cases = @(@{ id = $caseId; status = 'TEST_SHIM_OBJECTIVE_PASS'; direct = @{
                record = $rolePath; execution = 'COMPLETED'; verdict = 'NOT_RUN'; invoked = $true
                source = 'TEST_SHIM'; usage = 'NOT_AVAILABLE'; toolCalls = 0; privacyHits = 0
                durationMilliseconds = 12; serverModel = 'NOT_AVAILABLE'; effectiveEffort = 'NOT_VERIFIED'
            } })
        }
        $rolePath = New-IndexedFile $agentRoot $rolePath @{
            id = $caseId; role = 'Direct'; cohort = 'Candidate'; sourceRevision = $revision
            execution = 'COMPLETED'; verdict = 'NOT_RUN'; startUtc = '2026-12-08T00:00:00Z'
            client = @{ kind = 'test-shim'; version = 'fixture' }; process = @{ exitCode = 0; durationMilliseconds = 12 }
            trace = @{ uniqueTools = @(); privacyHits = 0; normalizedUsage = $null }
            objective = @{ status = 'PASS'; checks = @(@{ name = 'unit'; status = 'PASS' }) }
            objectiveProcess = @{ exitCode = 0; durationMilliseconds = 10 }
        }
        $sessionFile = New-IndexedFile $agentRoot $sessionFile @{
            sourceRevision = $revision; role = 'Direct'; cohort = 'Candidate'; mode = 'execute'
            requestedModel = 'fixture'; requestedEffort = 'high'; runnerSha256 = $pin
            casesSha256 = $catalogFile.sha256; evaluatorSha256 = $pin
            toolchain = @{ node = 'v26.12.1' }
        }
    }
    $agentArgs = @{
        SessionPath = $agentRoot; ManifestSha256 = $files['manifest.json'].sha256
        SummarySha256 = $files['compatibility-summary.json'].sha256
        EvidenceIndexSha256 = Write-Json (Join-Path $agentRoot 'evidence-index.json') @{ schema = 1; files = $files }
    }
    $dimensions = [ordered]@{ taskSuccess = 'task'; architectureCompliance = 'scope'; verificationCoverage = 'unit'; privacy = 'data and access boundaries' }
    $quality = @{}
    foreach ($dimension in $dimensions.Keys) {
        $quality[$dimension] = @{ status = 'NOT_RUN'; checks = @(@{ criterion = $dimensions[$dimension]; status = 'NOT_RUN';
            reason = 'Synthetic review shape'; required = $true; evidence = @() }) }
    }
    $qualityPath = Join-Path $agentRoot 'quality-report.json'
    $report = @{
        schema = 2; source = 'TEST_SHIM'; sourceRevision = $revision; status = 'NOT_RUN'
        manifestSha256 = $agentArgs.ManifestSha256; evidenceIndexSha256 = $agentArgs.EvidenceIndexSha256
        reviewSha256 = $pin; reviewer = 'synthetic-reviewer'
        cases = @(@{ id = $caseId; language = 'JavaScript'; status = 'NOT_RUN'; execution = 'TEST_SHIM_OBJECTIVE_PASS'; quality = $quality })
    }
    $agentArgs.QualityReportSha256 = Write-Json $qualityPath $report
    $agent = Get-CirnetAgentBenchmark @agentArgs
    Assert-Equal $agent.status 'NOT_RUN' 'test shim verdict'
    Assert-Equal $agent.observedRoleCalls 1 'test shim role calls'
    Assert-Equal $agent.observedNativeCalls 0 'test shim native calls'
    Assert-Equal $agent.review.status 'RECORDED' 'reported review provenance'
    Assert-Equal $agent.cases[0].metrics.toolCalls 0 'measured empty call trace'
    Assert-Equal $agent.cases[0].metrics.inputTokens $null 'unavailable token usage'
    Assert-Equal $agent.cases[0].metrics.durationMilliseconds 12 'role duration'
    Assert-Equal $agent.cases[0].objective.processExitCode 0 'owner objective exit'
    Assert-Equal $agent.cases[0].objective.checks[0].status 'PASS' 'owner assertion'
    Assert-Equal $agent.cases[0].quality.architectureCompliance.checks[0].criterion 'scope' 'reported architecture criterion'
    Assert-Equal $agent.cases[0].quality.privacy.status 'NOT_RUN' 'reported privacy criterion'

    $unreviewedArgs = $agentArgs.Clone()
    $unreviewedArgs.Remove('QualityReportSha256')
    $unreviewed = Get-CirnetAgentBenchmark @unreviewedArgs
    Assert-Equal $unreviewed.review.status 'NOT_RUN' 'unpinned review'
    Assert-Equal $unreviewed.cases[0].execution 'TEST_SHIM_OBJECTIVE_PASS' 'original compatibility verdict'
    Assert-Equal $unreviewed.cases[0].status 'NOT_RUN' 'unreviewed case verdict'

    $report['evidenceIndexSha256'] = 'f' * 64
    $badAgentArgs = $agentArgs.Clone()
    $badAgentArgs.QualityReportSha256 = Write-Json $qualityPath $report
    Assert-Rejected { Get-CirnetAgentBenchmark @badAgentArgs } 'quality report identity'
    [IO.File]::AppendAllText((Join-Path $agentRoot $rolePath), ' ')
    Assert-Rejected { Get-CirnetAgentBenchmark @unreviewedArgs } 'digest mismatch'

    # These generated records cover the owner's native artifact shape in isolation.
    $nativeShape = @{
        'manifest.json' = @{ mode = 'NATIVE_COMPATIBILITY'; inputMeasurement = 'INITIAL' }
        'compatibility-summary.json' = @{ mode = 'NATIVE_COMPATIBILITY' }
    }
    foreach ($name in $nativeShape.Keys) {
        $record = Get-Content -LiteralPath (Join-Path $agentRoot $name) -Raw | ConvertFrom-Json -AsHashtable
        foreach ($field in $nativeShape[$name].Keys) { $record[$field] = $nativeShape[$name][$field] }
        if ($name -ceq 'compatibility-summary.json') {
            $record.cases[0].status = 'OBJECTIVE_PASS_REVIEW_REQUIRED'
            $record.cases[0].direct.source = 'NATIVE_CLI'
            $record.cases[0].direct.usage = @{ source = 'ACTUAL'; input = 27 }
        }
        $files[$name] = New-IndexedFile $agentRoot $name $record
    }
    $run = Get-Content -LiteralPath (Join-Path $agentRoot $rolePath) -Raw | ConvertFrom-Json -AsHashtable
    $run.client.kind = 'native-cli'
    $run.trace.normalizedUsage = @{ source = 'ACTUAL'; input = 27 }
    $files[$rolePath] = New-IndexedFile $agentRoot $rolePath $run
    $unreviewedArgs.ManifestSha256 = $files['manifest.json'].sha256
    $unreviewedArgs.SummarySha256 = $files['compatibility-summary.json'].sha256
    $unreviewedArgs.EvidenceIndexSha256 = Write-Json (Join-Path $agentRoot 'evidence-index.json') @{ schema = 1; files = $files }
    $native = Get-CirnetAgentBenchmark @unreviewedArgs
    Assert-Equal $native.cases[0].metrics.inputTokens 27 'recorded input token usage'
    Assert-Equal $native.cases[0].metrics.outputTokens $null 'unavailable output token usage'
    Assert-Equal $native.status 'NOT_RUN' 'unreviewed native artifact verdict'

    $softwarePath = Join-Path $root 'owner-palette-report.json'
    $batch = @{ samples = 2; p50Ms = 4; p95Ms = 6; maxMs = 6; totalMs = 10 }
    $current = @{ samples = 2; p50Ms = 2; p95Ms = 4; maxMs = 4; totalMs = 6 }
    $software = @{
        schemaVersion = 1; capturedAtUtc = '2026-12-08T00:00:00Z'; finishedAtUtc = '2026-12-08T00:00:01Z'
        config = @{ baselineOnly = $false; searchSamples = 2; thumbnailSamples = 1; warmups = 1 }
        environment = @{ node = 'v26.12.1'; v8 = '14'; esbuild = '0.25.12'; threeRevision = '171'; os = 'Windows_NT'; cpu = 'fixture' }
        sourceHashes = @{ baseline = @{ 'apps/web/src/data/componentSearch.ts' = $pin };
            current = @{ 'apps/web/src/data/componentSearch.ts' = ('3' * 64) }; sharedComponentModel = $pin }
        sharedDependencyHashes = @{ 'apps/web/package-lock.json' = $pin }
        baselineRef = '4' * 40; currentHead = $revision; historicalSourceOrigin = 'verified fixture'; workingTreeAtStart = ''
        baselineSearchOrigin = @{ mode = 'fresh same process' }; querySet = @('component')
        methodology = @{ clock = 'performance.now milliseconds'; quantiles = 'nearest rank ceil(N*p)-1'; queryBatch = 'one invocation of every query' }
        search = @(@{ fixture = 'current Logic menu'; count = 40;
            baseline = @{ batch = $batch; allQueries = $batch }; current = @{ batch = $current; allQueries = $current };
            indexConstruction = $current; batchMedianSpeedup = 2 })
    }
    $softwareDigest = Write-Json $softwarePath $software
    $result = Get-CirnetSoftwareBenchmark -ReportPath $softwarePath -ReportSha256 $softwareDigest
    Assert-Equal $result.status 'NOT_RUN' 'software threshold verdict'
    Assert-Equal $result.measurementStatus 'MEASURED' 'software measurement status'
    Assert-Equal $result.unit 'ms' 'owner measurement unit'
    Assert-Equal $result.warmups 1 'software warm-ups'
    Assert-Equal $result.repetitions.search 2 'software sample count'
    Assert-Equal $result.search[0].baseline.batch.p95Ms 6 'baseline percentile'
    Assert-Equal $result.search[0].candidate.batch.p50Ms 2 'candidate percentile'
    Assert-Equal $result.search[0].comparison.batchMedianSpeedup 2 'owner compatible comparison'
    Assert-Equal $result.provenance.baseline.revision ('4' * 40) 'historical baseline revision'
    Assert-Equal $result.provenance.candidate.revision $revision 'candidate source revision'
    Assert-Rejected { Get-CirnetSoftwareBenchmark -ReportPath $softwarePath -ReportSha256 ('f' * 64) } 'digest mismatch'

    $software.config.reuseBaselineSearch = 'historical-report.json'
    $software.baselineSearchOrigin = @{
        mode = 'reused unchanged earlier process'; report = 'historical-report.json'; environment = @{ node = 'v24.0.0' }
    }
    $softwareDigest = Write-Json $softwarePath $software
    $result = Get-CirnetSoftwareBenchmark -ReportPath $softwarePath -ReportSha256 $softwareDigest
    Assert-Equal $result.search[0].comparison.status 'UNAVAILABLE' 'cross-process comparison'
    Assert-Equal $result.search[0].comparison.batchMedianSpeedup $null 'unverified comparative metric'
    Assert-Equal $result.search[0].baseline.batch.p50Ms 4 'retained incomparable measurement'

    $software.baselineSearchOrigin = @{ mode = 'fresh same process' }
    $software.config.reuseBaselineSearch = 'historical-report.json'
    $softwareDigest = Write-Json $softwarePath $software
    Assert-Rejected { Get-CirnetSoftwareBenchmark -ReportPath $softwarePath -ReportSha256 $softwareDigest } 'provenance'
    $software.config.Remove('reuseBaselineSearch')

    $software.search[0].baseline.batch.samples = 0
    $softwareDigest = Write-Json $softwarePath $software
    Assert-Rejected { Get-CirnetSoftwareBenchmark -ReportPath $softwarePath -ReportSha256 $softwareDigest } 'measurement'
} finally {
    $env:CIRNET_LOCAL_STORAGE_ROOT = $storage
    if ([IO.Path]::GetRelativePath($temp, $root) -cmatch '^cirnet-quality-benchmarks-[a-f0-9]{32}$') {
        [IO.Directory]::Delete($root, $true)
    }
}
Write-Host 'PASS benchmark evidence projection, provenance, comparison and missing metrics.'
