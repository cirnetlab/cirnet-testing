function Invoke-VerificationPlan($Plan, $Sources, $Environment, [string]$Storage, [string]$RunId, $Product) {
    [void][IO.Directory]::CreateDirectory($Storage)
    $directory = Resolve-CirnetPath -Root $Storage -Relative $RunId
    if ([IO.Directory]::Exists($directory)) { throw 'This verification run ID already belongs to another operation.' }
    [void][IO.Directory]::CreateDirectory($directory)
    try { Write-ContinuityNewFile (Join-Path $directory 'run.lock') ([byte[]]::new(0)) }
    catch [IO.IOException] { throw 'This verification run ID already belongs to another operation.' }

    $started = [datetime]::UtcNow
    $self = [Diagnostics.Process]::GetCurrentProcess()
    try {
        $active = [ordered]@{
            schemaVersion = 1; status = 'NOT_RUN'; state = 'Running'; runId = $RunId; checkId = $Plan.checkId; kind = $Plan.kind
            repository = $Plan.repository; revision = $Plan.revision; startedAt = $started.ToString('o')
            ownerPid = $self.Id; ownerIdentity = Get-VerificationOwnerIdentity $self
            step = 'prepare'; completedSteps = 0; totalSteps = ($Plan.commands.repetitions | Measure-Object -Sum).Sum
            logPath = Join-Path $directory 'run-events.jsonl'
        }
    }
    finally { $self.Dispose() }

    if ($Plan['profile']) { $active.profileSha256 = $Plan['profile'].sha256 }
    if ($Plan.benchmark -and $Plan.benchmark['sampleCount']) {
        $active.benchmarkProgress = [ordered]@{ plannedSamples = $Plan.benchmark.sampleCount; completedSamples = 0 }
    }
    $report = [ordered]@{
        schemaVersion = 1; runId = $RunId; checkId = $Plan.checkId; kind = $Plan.kind; repository = $Plan.repository; revision = $Plan.revision
        status = 'BLOCKED'; state = 'Interrupted'; reason = 'The operation did not complete.'
        startedAt = $active.startedAt; completedAt = $null; durationMs = $null
        provenance = $Plan; compilerVersion = $null; counts = $null; benchmark = $null
        steps = [Collections.Generic.List[object]]::new(); reportPath = Join-Path $directory 'report.json'
        logPath = $active.logPath; benchmarkProgress = $active['benchmarkProgress']
    }
    $statusPath = Join-Path $directory 'status.json'
    $marker = Join-Path $directory 'cancel.requested'
    $executionDirectory = $null
    $work = $null
    $cancellation = $null
    Write-VerificationJson $statusPath $active
    Write-VerificationEvent $report.logPath 'run-start' @{ checkId = $Plan.checkId; revision = $Plan.revision; totalSteps = $active.totalSteps; benchmark = $Plan.benchmark }
    try {
        $cancellation = New-VerificationCancellation $marker
        $executionRoot = Get-CirnetVerificationExecutionRoot $Plan.repository
        if ($executionRoot -cne $Plan.executionRoot) { throw 'Local execution storage changed after preview.' }
        [void][IO.Directory]::CreateDirectory($executionRoot)
        $executionDirectory = Resolve-CirnetPath $executionRoot "cirnet-$RunId-$([guid]::NewGuid().ToString('N'))"
        if ([IO.Directory]::Exists($executionDirectory)) { throw 'The local execution directory already exists.' }
        [void][IO.Directory]::CreateDirectory($executionDirectory)
        if (!$IsWindows -and $null -ne [IO.File].GetMethod('SetUnixFileMode', [type[]]@([string], [IO.UnixFileMode]))) {
            [IO.File]::SetUnixFileMode($executionDirectory, [IO.UnixFileMode]448)
        }
        $report.executionDirectory = $executionDirectory
        $work = Resolve-CirnetPath $executionDirectory 'work'
        [void][IO.Directory]::CreateDirectory($work)
        Write-VerificationEvent $report.logPath 'staging-start' @{ executionDirectory = $executionDirectory; source = $Plan['source']; dependencies = $Plan['dependencies'] }
        if ($Product) { Initialize-CirnetProductRun $Product $executionDirectory $cancellation.Token }
        else {
            foreach ($name in $Sources.Keys) {
                $target = Resolve-CirnetPath -Root $work -Relative $name
                [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
                Write-ContinuityNewFile $target $Sources[$name].bytes
            }
        }
        Write-VerificationEvent $report.logPath 'staging-completed' @{ executionDirectory = $executionDirectory }
        $samples = [Collections.Generic.List[double]]::new()
        $measuredSteps = [Collections.Generic.List[object]]::new()
        $measuredBinaryHash = $null
        $completed = $true
        :commands foreach ($command in $Plan.commands) {
            for ($index = 0; $index -lt $command.repetitions; $index++) {
                if ([IO.File]::Exists($marker) -or $cancellation.Token.IsCancellationRequested) {
                    Set-VerificationResult $report 'CANCELLED' 'Cancelled' 'Cancellation was requested.'
                    $completed = $false
                    break commands
                }
                $name = $command.id
                if ($command.repetitions -gt 1) { $name += "-$index" }
                $active.step = $name
                Write-VerificationJson $statusPath $active -Replace
                if (!$Product -and $command.executable -ceq $Plan.compiler.path -and
                    (Get-CirnetHash -Path $Plan.compiler.path) -cne $Plan.compiler.sha256) {
                    throw 'The selected compiler changed after authorization.'
                }
                if ($command.id -cin @('build-checker', 'build-tests') -and $Plan.compiler.linker -and
                    (Get-CirnetHash -Path $Plan.compiler.linker.path) -cne $Plan.compiler.linker.sha256) {
                    throw 'The selected linker changed after authorization.'
                }
                if ($command.id -ceq 'measure-cli-help') {
                    $built = Resolve-CirnetPath -Root $executionDirectory -Relative $command.executable.Substring('<run-directory>/'.Length)
                    $digest = Get-CirnetHash -Path $built
                    if ($measuredBinaryHash -and $digest -cne $measuredBinaryHash) { throw 'The measured CLI binary changed during execution.' }
                    $measuredBinaryHash = $digest
                }
                Write-VerificationEvent $report.logPath 'command-start' @{
                    id = $name; index = $index; repetitions = $command.repetitions; executable = $command.executable; arguments = $command.arguments
                    stdout = "$name.stdout.log"; stderr = "$name.stderr.log"
                }
                $outcome = Invoke-VerificationCommand $command $work $executionDirectory $directory $Environment $cancellation.Token $name -Product:([bool]$Product)
                $step = $outcome.logs
                $report.steps.Add($step)
                $active.completedSteps++
                Write-VerificationEvent $report.logPath 'command-end' @{
                    id = $name; state = $step.state; exitCode = $step.exitCode; durationMs = $step.durationMs
                    resources = $step.resources; stdout = $step.stdout.path; stderr = $step.stderr.path
                }
                Write-VerificationJson $statusPath $active -Replace
                if ($step.state -ne 'Finished') {
                    $status = if ($step.state -eq 'Cancelled') { 'CANCELLED' } else { 'BLOCKED' }
                    Set-VerificationResult $report $status $step.state "The $name step ended with process state $($step.state)."
                    $completed = $false
                    break commands
                }
                if ($step.stdout.overflow -or $step.stderr.overflow) {
                    Set-VerificationResult $report 'BLOCKED' 'OutputIncomplete' "The $name step exceeded its log capture limit."
                    $completed = $false
                    break commands
                }
                if ($Product) {
                    $result = Get-ProductStepResult $Plan $outcome $report
                    if ($result.status -cne 'PASS') {
                        Set-VerificationResult $report $result.status $result.state $result.reason
                        $completed = $false
                        break commands
                    }
                    if ($Plan.benchmark -and $Plan.benchmark['measurementMode'] -ceq 'timed-command' -and $index -ge $Plan.benchmark.warmupCount) {
                        $samples.Add($step.durationMs)
                        $measuredSteps.Add($step)
                        $report.benchmarkProgress.completedSamples = $samples.Count
                        Write-VerificationEvent $report.logPath 'sample-recorded' @{ index = $samples.Count; durationMs = $step.durationMs }
                        Write-VerificationJson $statusPath $active -Replace
                    }
                    if ($command.id -ceq 'measure-cli-help') {
                        if ($script:encoding.GetString($outcome.stdout) -cnotmatch '(?m)^Usage:\s+cnl\b') {
                            Set-VerificationResult $report 'FAIL' 'Finished' 'The CLI did not print its expected help.'
                            $completed = $false
                            break commands
                        }
                        if ($index -ge $Plan.benchmark.warmupCount) {
                            $samples.Add($step.durationMs)
                            $measuredSteps.Add($step)
                            $report.benchmarkProgress.completedSamples = $samples.Count
                            Write-VerificationEvent $report.logPath 'sample-recorded' @{ index = $samples.Count; durationMs = $step.durationMs }
                            Write-VerificationJson $statusPath $active -Replace
                        }
                    }
                }
                elseif ($command.id -ceq 'compiler-version') {
                    $version = $script:encoding.GetString($outcome.stdout).Trim()
                    if ($step.exitCode -ne 0 -or $version -cnotmatch '\Arustc 1\.\d+\.\d+\b' -or $version.Length -gt 4096) {
                        Set-VerificationResult $report 'BLOCKED' 'Unavailable' 'The selected compiler did not report its Rust toolchain identity.'
                        $completed = $false
                        break commands
                    }
                    if ($Plan.compiler.host -and $version -cnotmatch ('(?m)^host: ' + [regex]::Escape($Plan.compiler.host) + '\s*$')) {
                        Set-VerificationResult $report 'BLOCKED' 'Unavailable' 'Select the native Rust toolchain for this platform.'
                        $completed = $false
                        break commands
                    }
                    $report.compilerVersion = $version.Replace([string][char]13, '')
                }
                elseif ($command.id -ceq 'run-tests') {
                    try { $test = ConvertFrom-CirnetQualityResult -Tool 'cargo-test' -Bytes $outcome.stdout }
                    catch { $test = $null }
                    if ($test) {
                        $report.counts = $test.counts
                        if ($test.details['suiteMetrics']) { $report.suiteMetrics = @($test.details.suiteMetrics | Select-Object -First 100) }
                    }
                    if ($step.exitCode -ne 0 -or ($test -and $test.technicalVerdict -eq 'FAIL')) {
                        Set-VerificationResult $report 'FAIL' 'Finished' 'The native Rust test process reported a failure. See its captured diagnostics.'
                        $completed = $false
                        break commands
                    }
                    if (!$test -or $test.technicalVerdict -ne 'PASS' -or ($Plan.benchmark -and $test.counts.passed -ne 1)) {
                        Set-VerificationResult $report 'NOT_RUN' 'Finished' 'The requested test workload did not produce a completed passing test.'
                        $completed = $false
                        break commands
                    }
                    if ($Plan.benchmark -and $index -gt 0) {
                        $samples.Add($step.durationMs)
                        $measuredSteps.Add($step)
                        $report.benchmarkProgress.completedSamples = $samples.Count
                        Write-VerificationEvent $report.logPath 'sample-recorded' @{ index = $samples.Count; durationMs = $step.durationMs }
                        Write-VerificationJson $statusPath $active -Replace
                    }
                }
                elseif ($step.exitCode -ne 0) {
                    $missingLinker = $step.stderr.excerpt -match 'linker .+ not found|linker .+ was not found'
                    $status = if ($missingLinker) { 'BLOCKED' } else { 'FAIL' }
                    $state = if ($missingLinker) { 'Unavailable' } else { 'Finished' }
                    Set-VerificationResult $report $status $state "The $name step exited with code $($step.exitCode). See its captured diagnostics."
                    $completed = $false
                    break commands
                }
            }
        }
        if ($Product -and !$cancellation.Token.IsCancellationRequested -and $report.state -ne 'CleanupUnconfirmed') {
            Write-VerificationEvent $report.logPath 'artifact-publication-start' @{}
            try {
                $report.artifactSummary = Publish-VerificationOwnerArtifacts $executionDirectory $directory $cancellation.Token
                Write-VerificationEvent $report.logPath 'artifact-publication-end' $report.artifactSummary
            }
            catch {
                $report.artifactPublicationReason = $_.Exception.Message
                Write-VerificationEvent $report.logPath 'artifact-publication-error' @{ reason = $report.artifactPublicationReason }
                if ($completed) { throw }
            }
        }
        if ($completed) {
            if ([IO.File]::Exists($marker) -or $cancellation.Token.IsCancellationRequested) {
                Set-VerificationResult $report 'CANCELLED' 'Cancelled' 'Cancellation was requested before result publication.'
            }
            else {
                if ($Plan.benchmark) {
                    $report.benchmark = if ($Product -and ($Plan.commands[0].id -ceq 'cli-startup' -or $Plan.benchmark['measurementMode'] -ceq 'timed-command')) {
                        if ($samples.Count -ne $Plan.benchmark.sampleCount) { throw 'The benchmark sample count is incomplete.' }
                        Get-VerificationMeasurement $Plan '' ($samples.ToArray()) ($measuredSteps.ToArray())
                    }
                    elseif ($Product) { Get-CirnetProductMeasurement $Plan $directory }
                        else { Get-VerificationMeasurement $Plan $report.compilerVersion ($samples.ToArray()) ($measuredSteps.ToArray()) }
                }
                Set-VerificationResult $report 'PASS' 'Finished' ''
            }
        }
    }
    catch {
        Set-VerificationResult $report 'BLOCKED' 'Interrupted' $_.Exception.Message
        Write-VerificationEvent $report.logPath 'runner-error' @{ reason = $_.Exception.Message }
    }
    finally {
        if ($cancellation) { $cancellation.Dispose() }
        if ($executionDirectory -and [IO.Directory]::Exists($executionDirectory)) {
            if ($report.state -eq 'CleanupUnconfirmed') {
                $report.cleanupReason = 'Process cleanup is unconfirmed; local execution scratch was retained.'
            } else {
                try {
                    $ownedScratch = Resolve-CirnetRoot $executionDirectory
                    if ([IO.Path]::GetDirectoryName($ownedScratch) -cne $Plan.executionRoot -or
                        [IO.Path]::GetFileName($ownedScratch) -cnotmatch "^cirnet-$RunId-[a-f0-9]{32}\z") {
                        throw 'Unexpected local execution scratch path.'
                    }
                    Remove-Item -LiteralPath $ownedScratch -Recurse -Force
                }
                catch { $report.cleanupReason = 'The isolated local execution directory could not be removed.' }
            }
        }
    }
    $report.resourceSummary = Get-VerificationResourceSummary $report.steps
    $report.completedAt = [datetime]::UtcNow.ToString('o')
    $report.durationMs = [Math]::Round(([datetime]::UtcNow - $started).TotalMilliseconds, 3)
    # Cancellation and report publication share one cutoff, even during cleanup.
    $lock = Enter-VerificationPublicationLock $directory
    try {
        if ([IO.File]::Exists($marker) -and $report.state -ne 'CleanupUnconfirmed') {
            $report.benchmark = $null
            Set-VerificationResult $report 'CANCELLED' 'Cancelled' 'Cancellation was requested before result publication.'
        }
        Write-VerificationEvent $report.logPath 'run-end' @{ status = $report.status; reason = $report.reason; state = $report.state; counts = $report.counts; durationMs = $report.durationMs; samples = if ($report.benchmark) { $report.benchmark.sampleCount } elseif ($report.benchmarkProgress) { $report.benchmarkProgress.completedSamples } else { 0 }; reportPath = $report.reportPath }
        Write-VerificationJson $report.reportPath $report
    }
    finally { $lock.Dispose() }
    New-VerificationResponse $report.status $report $report.reason
}
