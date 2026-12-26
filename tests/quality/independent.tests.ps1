#requires -Version 7.2
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Engine)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$repo = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
$entry = Join-Path $repo 'scripts/run-verification.ps1'
if (![IO.File]::Exists($entry)) { throw 'Independent verification entrypoint is missing.' }
$revision = (& git -C $repo rev-parse HEAD).Trim()
$temp = [IO.Path]::TrimEndingDirectorySeparator((Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName)
$testRoot = Join-Path $temp ('civ-' + [guid]::NewGuid().ToString('N').Substring(0, 12))
. (Join-Path $PSScriptRoot '../fixtures/StorageEnvironment.ps1')
$shell = Join-Path $PSHOME ($IsWindows ? 'pwsh.exe' : 'pwsh')

function Assert-Test([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}

function New-TestArguments([string]$Action, $Request, [string]$Compiler, [string]$Repository, [string]$Commit) {
    $requestPath = Join-Path $testRoot ([guid]::NewGuid().ToString('N') + '.json')
    [IO.File]::WriteAllText($requestPath, (ConvertTo-Json -InputObject $Request -Compress))
    $arguments = @('-NoProfile', '-NonInteractive', '-File', $entry, '-Action', $Action, '-Repository', $Repository,
        '-Revision', $Commit, '-RequestFile', $requestPath)
    if ($Compiler) { $arguments += @('-Engine', $Compiler) }
    return ,$arguments
}

function Verification([string]$Action, $Request = @{}, [string]$Compiler = $Engine,
    [string]$Repository = $repo, [string]$Commit = $revision) {
    $arguments = New-TestArguments $Action $Request $Compiler $Repository $Commit
    $output = & $shell @arguments 2>&1
    $exitCode = $LASTEXITCODE
    try { $response = ($output -join [char]10) | ConvertFrom-Json -AsHashtable -ErrorAction Stop }
    catch { throw "Invalid $Action response (exit $exitCode): $($output -join ' ')" }
    Assert-Test ($response.schemaVersion -eq 1) 'Unexpected independent verification schema.'
    $expected = switch ($response.status) {
        'PASS' { 0 }; 'FAIL' { 1 }; 'BLOCKED' { 2 }; 'NOT_RUN' { 3 }; 'CANCELLED' { 4 }
        default { throw "Unexpected $Action verdict '$($response.status)'." }
    }
    Assert-Test ($exitCode -eq $expected) "Unexpected $Action exit code $exitCode."
    $response
}

function New-AuthorizedRequest($Preview) {
    @{
        checkId = $Preview.checkId; fingerprint = $Preview.fingerprint
        authorized = $true; runId = [guid]::NewGuid().ToString('N')
    }
}

function New-NativeFixture([switch]$Slow) {
    Import-Module (Join-Path $repo 'scripts/continuity/Repository.psm1')
    $fixtureName = if ($Slow) { 'slow-check' } else { 'failed-check' }
    $root = Join-Path $testRoot $fixtureName
    [void][IO.Directory]::CreateDirectory((Join-Path $root 'core/knowledge'))
    [void][IO.Directory]::CreateDirectory((Join-Path $root 'core/shared/integrity'))
    [void][IO.Directory]::CreateDirectory((Join-Path $root 'tests'))
    $currentLayout = git -C $repo ls-tree --name-only $revision -- core/shared/integrity
    if ($LASTEXITCODE) { throw 'Unable to inspect the checker layout.' }
    foreach ($path in @('core/knowledge/architecture.rs', 'core/knowledge/changelog.rs', 'core/knowledge/check_docs.rs',
        'core/knowledge/checker.rs', 'core/knowledge/context.rs', 'core/knowledge/document_hygiene.rs',
        'core/knowledge/markdown.rs', 'core/knowledge/mod.rs', 'core/knowledge/profile.rs', 'core/shared/integrity/mod.rs', 'core/shared/integrity/sha256.rs', 'tests/check_docs.rs')) {
        if ($path.StartsWith('core/shared/integrity/') -and !$currentLayout) {
            $path = $path.Replace('/integrity/', '/')
        }
        $source = Invoke-ContinuityGit $repo @('show', ('{0}:{1}' -f $revision, $path)) -RawOutput
        [IO.File]::WriteAllBytes((Join-Path $root $path), $source.Bytes)
    }
    $tests = Join-Path $root 'tests/check_docs.rs'
    $failure = @'
#[test]
fn intentional_owner_failure() { panic!("expected failing check"); }
'@
    if ($Slow) {
        # Give status and cancellation clients a bounded window independent of benchmark speed.
        $slowTest = "#[test]`nfn waits_for_cancellation() { std::thread::sleep(std::time::Duration::from_secs(60)); }`n"
        [IO.File]::WriteAllText($tests, $slowTest)
    }
    else { [IO.File]::AppendAllText($tests, [Environment]::NewLine + $failure + [Environment]::NewLine) }
    $null = & git -C $root init --quiet --template=
    if ($LASTEXITCODE -ne 0) { throw 'Cannot initialize the isolated failure fixture.' }
    $null = & git -C $root remote add origin "https://github.com/cirnetlab/cirnet-$fixtureName.git"
    if ($LASTEXITCODE -ne 0) { throw 'Cannot set the isolated fixture identity.' }
    $null = & git -C $root -c core.autocrlf=false -c core.safecrlf=false add -- .
    if ($LASTEXITCODE -ne 0) { throw 'Cannot stage the isolated failure fixture.' }
    $gitArguments = @('-C', $root, '-c', 'commit.gpgsign=false', '-c', 'user.name=CIRNET Test Fixture',
        '-c', 'user.email=fixture@example.invalid', 'commit', '--quiet', '--no-verify', '-m', 'Independent verification fixture')
    $null = & git @gitArguments
    if ($LASTEXITCODE -ne 0) { throw 'Cannot commit the isolated failure fixture.' }
    return @{ repository = $root; revision = (& git -C $root rev-parse HEAD).Trim() }
}

[void][IO.Directory]::CreateDirectory($testRoot)
$previousStorage = Enter-TestStorageEnvironment $testRoot
try {
    $discovery = Verification 'Discover' @{} ''
    Assert-Test ($discovery.status -eq 'PASS' -and
        ($discovery.result.capabilities | Where-Object id -eq 'rust-test').availability -eq 'BLOCKED' -and
        ($discovery.result.capabilities | Where-Object id -eq 'vitest').integration -eq 'fixture-only') 'Discovery confused native availability and fixture integration.'
    $discovery = Verification 'Discover'
    Assert-Test (($discovery.result.capabilities | Where-Object id -eq 'rust-benchmark').availability -eq 'AVAILABLE') 'The reviewed compiler was not discovered.'
    Assert-Test ((Verification 'Preview' @{checkId = 'rust-test'} '').status -eq 'BLOCKED') 'Missing compiler was treated as executable.'
    Assert-Test ((Verification 'Preview' @{checkId = 'rust-test'; arguments = @('--anything')}).status -eq 'BLOCKED') 'Generic arguments were accepted.'
    Assert-Test ((Verification -Action 'Preview' -Request @{checkId = 'rust-test'} -Commit 'HEAD').status -eq 'BLOCKED') 'A symbolic revision was accepted.'
    $preview = (Verification 'Preview' @{checkId = 'rust-test'}).result
    $storage = $preview.storageRoot
    Assert-Test ($preview.fingerprint -cmatch '^[a-f0-9]{64}$' -and $preview.commands.Count -eq 4 -and
        $preview.revision -ceq $revision -and -not [IO.Directory]::Exists($storage)) 'Preview did not produce a stable read-only command plan.'
    $allocated = & (Join-Path $repo 'scripts/continuity/storage.ps1') -Action AllocateArtifacts -Repository $repo -Purpose verification |
        ConvertFrom-Json -AsHashtable
    Assert-Test ($allocated.status -ceq 'PASS') 'Could not allocate the fixture verification session.'
    $identityProbe = [guid]::NewGuid().ToString('N')
    $identityFolder = Join-Path $storage $identityProbe
    [void][IO.Directory]::CreateDirectory($identityFolder)
    $currentProcess = [Diagnostics.Process]::GetCurrentProcess()
    try { $legacyTicks = $currentProcess.StartTime.ToUniversalTime().Ticks }
    finally { $currentProcess.Dispose() }
    $identity = if ($IsLinux) {
        $stat = [IO.File]::ReadAllText("/proc/$PID/stat")
        $fields = $stat.Substring($stat.LastIndexOf(')') + 2).Trim() -split '\s+'
        $bootId = [IO.File]::ReadAllText('/proc/sys/kernel/random/boot_id').Trim()
        "linux:${bootId}:$($fields[19])"
    } else { "start-time:$legacyTicks" }
    $recordPath = Join-Path $identityFolder 'status.json'
    $record = @{
        schemaVersion = 1; repository = $repo; runId = $identityProbe; state = 'Running'
        ownerPid = $PID; ownerIdentity = $identity; ownerStartTicks = 0
    }
    [IO.File]::WriteAllText($recordPath, (ConvertTo-Json $record -Compress))
    $live = Verification 'Status' @{runId = $identityProbe}
    Assert-Test ($live.status -ceq 'NOT_RUN' -and $live.result.state -ceq 'Running') 'A matching stable process identity was rejected.'
    $record.ownerIdentity += '0'
    $record.ownerStartTicks = $legacyTicks
    [IO.File]::WriteAllText($recordPath, (ConvertTo-Json $record -Compress))
    $stale = Verification 'Cancel' @{runId = $identityProbe}
    Assert-Test ($stale.status -ceq 'BLOCKED' -and $stale.result.state -ceq 'Interrupted' -and
        ![IO.File]::Exists((Join-Path $identityFolder 'cancel.requested'))) 'A mismatched process identity was allowed to cancel.'

    $request = New-AuthorizedRequest $preview
    $request.authorized = $false
    Assert-Test ((Verification 'Run' $request).status -eq 'BLOCKED') 'Execution accepted the missing authorization.'
    $request.authorized = $true
    $request.fingerprint = '0' * 64
    Assert-Test ((Verification 'Run' $request).status -eq 'BLOCKED') 'Execution accepted a stale fingerprint.'
    $request.fingerprint = $preview.fingerprint
    $check = Verification 'Run' $request
    Assert-Test ($check.status -eq 'PASS' -and $check.result.counts.passed -gt 0 -and
        $check.result.state -eq 'Finished' -and [IO.File]::Exists($check.result.reportPath)) "Real software test did not pass: $($check | ConvertTo-Json -Compress -Depth 12)"
    $lateCancel = Verification 'Cancel' @{runId = $check.result.runId}
    Assert-Test ($lateCancel.status -eq 'PASS' -and $lateCancel.result.state -eq 'Finished') 'Late cancellation changed a published result.'
    $testStep = $check.result.steps[-1]
    Assert-Test ($testStep.stdout.sha256 -cmatch '^[a-f0-9]{64}$' -and [IO.File]::Exists($testStep.stdout.path)) 'An executed check did not retain its bounded logs and digest.'
    Assert-Test ((Verification 'Run' $request).status -eq 'BLOCKED') 'A run ID was reused.'

    $preview = (Verification 'Preview' @{checkId = 'rust-benchmark'}).result
    $measurement = Verification 'Run' (New-AuthorizedRequest $preview)
    Assert-Test ($measurement.status -eq 'PASS' -and $measurement.result.benchmark.sampleCount -eq 20 -and
        @($measurement.result.benchmark.samplesMs | Where-Object { $_ -gt 0 }).Count -eq 20) "Real software benchmark did not measure twenty bounded samples: $($measurement['reason'])"
    $orderedSamples = @($measurement.result.benchmark.samplesMs | Sort-Object)
    $metrics = $measurement.result.benchmark
    Assert-Test ($metrics.sampleResources.Count -eq 20 -and $metrics.sampleResources[0].durationMs -eq $metrics.samplesMs[0] -and
        $metrics.sampleResources[19].durationMs -eq $metrics.samplesMs[19]) 'Measured resource samples are not aligned with latency.'
    Assert-Test ($metrics.p90Ms -eq $orderedSamples[17] -and $metrics.p95Ms -eq $orderedSamples[18] -and
        $metrics.p99Ms -eq $orderedSamples[19] -and $metrics.totalMs -gt 0 -and $metrics.throughput -gt 0 -and
        $metrics.standardDeviationMs -ge 0) 'Benchmark distribution statistics are incomplete or inconsistent.'
    Assert-Test ([Math]::Abs($measurement.result.benchmark.medianMs - (($orderedSamples[9] + $orderedSamples[10]) / 2.0)) -lt 0.000001) 'Even-sample median did not average the two middle measurements.'
    $second = Verification 'Run' (New-AuthorizedRequest $preview)
    $comparison = Verification 'Compare' @{runId = $second.result.runId; baselineRunId = $measurement.result.runId}
    Assert-Test ($comparison.status -eq 'PASS' -and $comparison.result.compatible -and $null -ne $comparison.result.deltaMs) 'Compatible software measurements did not compare.'
    Assert-Test ((Verification 'Compare' @{runId = $check.result.runId; baselineRunId = $second.result.runId}).status -eq 'BLOCKED') 'Comparison accepted a non-benchmark run.'
    $export = Verification 'Export' @{runId = $measurement.result.runId}
    Assert-Test ($export.result.report.runId -ceq $measurement.result.runId) 'Export did not return the persisted report.'

    $fixture = New-NativeFixture
    $failedPreview = (Verification 'Preview' @{checkId = 'rust-test'} $Engine $fixture.repository $fixture.revision).result
    $failed = Verification 'Run' (New-AuthorizedRequest $failedPreview) $Engine $fixture.repository $fixture.revision
    Assert-Test ($failed.status -eq 'FAIL' -and $failed.result.counts.failed -eq 1) "Real failing test did not report a failed case: $($failed['reason'])"

    $slow = New-NativeFixture -Slow
    $slowPreview = (Verification 'Preview' @{checkId = 'rust-test'} $Engine $slow.repository $slow.revision).result
    $request = New-AuthorizedRequest $slowPreview
    $arguments = New-TestArguments 'Run' $request $Engine $slow.repository $slow.revision
    $processInfo = [Diagnostics.ProcessStartInfo]::new($shell)
    $processInfo.UseShellExecute = $false
    $processInfo.RedirectStandardOutput = $true
    foreach ($argument in $arguments) { $processInfo.ArgumentList.Add($argument) }
    $process = [Diagnostics.Process]::Start($processInfo)
    try {
        $output = $process.StandardOutput.ReadToEndAsync()
        $runDirectory = Join-Path $slowPreview.storageRoot $request.runId
        $stopwatch = [Diagnostics.Stopwatch]::StartNew()
        while (![IO.File]::Exists((Join-Path $runDirectory 'status.json')) -and !$process.HasExited -and $stopwatch.Elapsed.TotalSeconds -lt 25) {
            Start-Sleep -Milliseconds 25
        }
        $running = Verification 'Status' @{runId = $request.runId} $Engine $slow.repository $slow.revision
        Assert-Test ($running.status -eq 'NOT_RUN' -and $running.result.state -ceq 'Running') "Active verification progress was not available: $($running.status) $($running['reason'])"
        $cancel = Verification 'Cancel' @{runId = $request.runId} $Engine $slow.repository $slow.revision
        Assert-Test ($cancel.status -eq 'NOT_RUN' -and $cancel.result.state -eq 'Cancelling') 'Cancellation acknowledgment was inaccurate.'
        Assert-Test ($process.WaitForExit(30000)) 'Cancellation did not stop the operation in time.'
        $cancelled = $output.GetAwaiter().GetResult() | ConvertFrom-Json -AsHashtable
        $result = $cancelled['result']
        if ($process.ExitCode -ne 4 -or $cancelled.status -cne 'CANCELLED' -or $null -eq $result -or $null -ne $result['benchmark']) {
            $state = if ($result) { $result['state'] }
            $step = if ($result) { $result['steps'] | Select-Object -Last 1 }
            throw "Cancellation exited $($process.ExitCode): $($cancelled.status)/$state. $($cancelled['reason']) Last step: $($step | ConvertTo-Json -Depth 4 -Compress)"
        }
    }
    finally {
        try {
            if (!$process.HasExited) {
                $process.Kill($true)
                Assert-Test ($process.WaitForExit(5000)) 'The isolated verification fixture could not be stopped.'
            }
        }
        finally { $process.Dispose() }
    }

    $history = Verification 'History'
    $slowHistory = Verification 'History' @{} $Engine $slow.repository $slow.revision
    Assert-Test ($history.result.runs.Count -eq 3 -and $slowHistory.result.runs.Count -eq 1 -and
        $slowHistory.result.runs[0].status -ceq 'CANCELLED') 'History did not retain exactly the selected repository runs.'
    "Native test passed $($check.result.counts.passed) cases."
    "Native benchmark measured $($measurement.result.benchmark.sampleCount) samples with median $($measurement.result.benchmark.medianMs) ms."
    'Independent verification contract tests passed.'
}
finally {
    Exit-TestStorageEnvironment $previousStorage
    $resolved = Get-Item -LiteralPath $testRoot
    if ($resolved.Parent.FullName -ne $temp -or $resolved.Name -notmatch '^civ-[a-f0-9]{12}$' -or
        $resolved.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unsafe isolated test cleanup path.' }
    Remove-Item -Recurse -Force -LiteralPath $resolved.FullName
}

exit 0
