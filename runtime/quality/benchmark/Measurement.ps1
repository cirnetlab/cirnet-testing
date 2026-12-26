function Get-VerificationResourceSummary($Steps) {
    $cpu = @($Steps | Where-Object { $_ -and $_['resources'] -and $null -ne $_.resources['cpuMs'] })
    $memory = @($Steps | Where-Object { $_ -and $_['resources'] -and $null -ne $_.resources['peakMemoryBytes'] })
    $summary = [ordered]@{ cpuSampleCount = $cpu.Count; memorySampleCount = $memory.Count }
    if ($cpu.Count) {
        $cpuStats = @($cpu | ForEach-Object { $_.resources.cpuMs }) | Measure-Object -Sum -Average -Maximum
        $wall = ($cpu | ForEach-Object { $_.durationMs } | Measure-Object -Sum).Sum
        $summary.totalCpuMs = [Math]::Round($cpuStats.Sum, 6)
        $summary.meanCpuMs = [Math]::Round($cpuStats.Average, 6)
        $summary.maxCpuMs = [Math]::Round($cpuStats.Maximum, 6)
        if ($wall -gt 0) { $summary.cpuOneCorePercent = [Math]::Round(100.0 * $cpuStats.Sum / $wall, 6) }
    }
    $kinds = @($memory | ForEach-Object { $_.resources.memoryKind } | Select-Object -Unique)
    if ($memory.Count -and $kinds.Count -eq 1) {
        $memoryStats = @($memory | ForEach-Object { $_.resources.peakMemoryBytes }) | Measure-Object -Maximum -Average
        $summary.peakMemoryBytes = [long]$memoryStats.Maximum
        $summary.meanPeakMemoryBytes = [Math]::Round($memoryStats.Average)
        $summary.memoryKind = $kinds[0]
    }
    $counters = [ordered]@{}
    foreach ($key in @('userCpuMs', 'kernelCpuMs', 'minorPageFaults', 'majorPageFaults', 'inputBlocks', 'outputBlocks', 'voluntaryContextSwitches', 'involuntaryContextSwitches', 'pageFaults', 'processCount', 'ioReadOperations', 'ioWriteOperations', 'ioOtherOperations', 'ioReadBytes', 'ioWriteBytes', 'ioOtherBytes')) {
        $values = @($Steps | Where-Object { $_ -and $_['resources'] -and $null -ne $_.resources[$key] } |
            ForEach-Object { $_.resources[$key] })
        if ($values.Count) {
            $stats = $values | Measure-Object -Sum -Average -Maximum -Minimum
            $counters[$key] = [ordered]@{ sampleCount = $values.Count; total = $stats.Sum; mean = $stats.Average; max = $stats.Maximum; min = $stats.Minimum }
        }
    }
    if ($counters.Count) { $summary.counters = $counters }
    $summary
}

function Get-VerificationMeasurement($Plan, [string]$Version, [double[]]$Samples, $MeasuredSteps = @()) {
    $method = $Plan.benchmark
    $sort = @($Samples | Sort-Object)
    if (!$Samples.Length -or @($Samples | Where-Object { ![double]::IsFinite($_) -or $_ -lt 0 }).Count) {
        throw 'Benchmark samples must be finite nonnegative durations.'
    }
    $stats = $Samples | Measure-Object -Average -Sum
    $variance = ($Samples | ForEach-Object { [Math]::Pow($_ - $stats.Average, 2) } | Measure-Object -Average).Average
    $deviation = [Math]::Sqrt($variance)
    $middle = [int][Math]::Floor($Samples.Length / 2)
    $median = if ($Samples.Length % 2 -eq 0) { ($sort[$middle - 1] + $sort[$middle]) / 2.0 } else { $sort[$middle] }
    $provenance = [ordered]@{ methodology = $method; commands = $Plan.commands }
    if ($Plan.sourceMode -ceq 'product-committed-source') {
        $provenance.toolchain = $Plan.toolchain
        $provenance.dependencies = $Plan.dependencies
    } else {
        $provenance.compiler = $Plan.compiler
        $provenance.compilerVersion = $Version
        $provenance.fixture = $Plan.sources['tests/check_docs.rs'].sha256
    }
    $provenance.environment = $Plan.environmentSha256
    if ($Plan['resolvedToolchains']) { $provenance.resolvedToolchains = $Plan.resolvedToolchains }
    $provenance.runner = $Plan.runner
    $provenance.os = [Runtime.InteropServices.RuntimeInformation]::OSDescription
    $provenance.architecture = [string][Runtime.InteropServices.RuntimeInformation]::OSArchitecture
    $provenance.machine = [Environment]::MachineName
    $compatible = Get-ContinuityValueHash $provenance
    $measurement = [ordered]@{
        workload = $method.workload; methodology = $method.methodology; unit = $method.unit
        warmupCount = $method.warmupCount; sampleCount = $Samples.Length; samplesMs = $Samples
        minMs = $sort[0]; medianMs = $median; maxMs = $sort[-1]
        p90Ms = $sort[[int][Math]::Ceiling($Samples.Length * 0.90) - 1]
        p95Ms = $sort[[int][Math]::Ceiling($Samples.Length * 0.95) - 1]
        p99Ms = $sort[[int][Math]::Ceiling($Samples.Length * 0.99) - 1]
        meanMs = [Math]::Round($stats.Average, 6)
        totalMs = [Math]::Round($stats.Sum, 6)
        rangeMs = [Math]::Round($sort[-1] - $sort[0], 6)
        standardDeviationMs = [Math]::Round($deviation, 6)
        varianceMs2 = [Math]::Round($variance, 6)
        coefficientVariationPercent = if ($stats.Average -gt 0) { [Math]::Round(100.0 * $deviation / $stats.Average, 6) }
        throughput = if ($stats.Sum -gt 0) { [Math]::Round(1000.0 * $Samples.Length / $stats.Sum, 6) }
        throughputUnit = 'workload runs/s'
        measurementStatus = 'MEASURED'; compatibilityKey = $compatible
    }
    if ($MeasuredSteps.Count) {
        $measurement.resources = Get-VerificationResourceSummary $MeasuredSteps
        $measurement.sampleResources = @(foreach ($step in $MeasuredSteps) {
            [ordered]@{ id = $step.id; durationMs = $step.durationMs; resources = $step.resources
                stdout = if ($step['stdout']) { @{ bytes = $step.stdout.bytes } }
                stderr = if ($step['stderr']) { @{ bytes = $step.stderr.bytes } } }
        })
    }
    $measurement
}

function Test-ReproducibleBenchmarkSlowdown($Baseline, $BaselineRepeat, $Candidate, $CandidateRepeat) {
    # Require repeated measurements on both revisions and separation across their observed sample ranges.
    if (!$BaselineRepeat -or !$CandidateRepeat) { return $false }
    foreach ($run in @($Baseline, $BaselineRepeat, $Candidate, $CandidateRepeat)) {
        $stats = $run.benchmark
        if ($stats['sampleCount'] -lt 2 -or $stats['minMs'] -le 0 -or
            $stats['minMs'] -gt $stats['medianMs'] -or $stats['maxMs'] -lt $stats['medianMs']) {
            return $false
        }
    }
    $baselineMaximum = [Math]::Max([double]$Baseline.benchmark['maxMs'], [double]$BaselineRepeat.benchmark['maxMs'])
    $candidateMinimum = [Math]::Min([double]$Candidate.benchmark['minMs'], [double]$CandidateRepeat.benchmark['minMs'])
    $candidateMinimum -gt $baselineMaximum
}

function Test-VerificationMeasurement($Measurement) {
    $Measurement -is [Collections.IDictionary] -and $Measurement['measurementStatus'] -ceq 'MEASURED' -and
        ![string]::IsNullOrEmpty($Measurement['compatibilityKey']) -and $Measurement['medianMs'] -is [ValueType] -and
        [double]::IsFinite([double]$Measurement['medianMs']) -and $Measurement['medianMs'] -gt 0
}

function Get-VerificationComparison($Baseline, $Candidate) {
    if (!$Baseline -or !$Candidate -or $Baseline.runId -ceq $Candidate.runId -or
        $Baseline.status -ne 'PASS' -or $Candidate.status -ne 'PASS' -or
        !(Test-VerificationMeasurement $Baseline['benchmark']) -or !(Test-VerificationMeasurement $Candidate['benchmark']) -or
        $Baseline.benchmark['compatibilityKey'] -cne $Candidate.benchmark['compatibilityKey']) {
        throw 'Comparison requires two successful measurements of the same workload, compiler, machine and methodology.'
    }
    $baselineMs = [double]$Baseline.benchmark.medianMs
    $candidateMs = [double]$Candidate.benchmark.medianMs
    if ($baselineMs -le 0 -or $candidateMs -le 0) { throw 'The benchmark reports have invalid median durations.' }
    $durationMetrics = @('minMs','meanMs','medianMs','p90Ms','p95Ms','p99Ms','maxMs')
    $metrics = $durationMetrics + @('totalMs','rangeMs','standardDeviationMs','varianceMs2','coefficientVariationPercent','throughput')
    [ordered]@{
        compatible = $true; unit = 'ms'; baselineRunId = $Baseline.runId; runId = $Candidate.runId
        baselineRevision = $Baseline.revision; revision = $Candidate.revision
        baselineMedianMs = $baselineMs; medianMs = $candidateMs
        metrics = @(foreach ($field in $metrics) {
            $before = $Baseline.benchmark[$field]; $after = $Candidate.benchmark[$field]
            if (($before -isnot [int] -and $before -isnot [long] -and $before -isnot [double] -and $before -isnot [decimal]) -or
                ($after -isnot [int] -and $after -isnot [long] -and $after -isnot [double] -and $after -isnot [decimal]) -or
                ![double]::IsFinite([double]$before) -or ![double]::IsFinite([double]$after)) { continue }
            $unit = switch -CaseSensitive ($field) {
                'varianceMs2' { 'ms²' }
                'coefficientVariationPercent' { '%' }
                'throughput' {
                    $baselineUnit = $Baseline.benchmark['throughputUnit']
                    if ($baselineUnit -is [string] -and $baselineUnit.Trim() -and
                        $baselineUnit -ceq $Candidate.benchmark['throughputUnit']) { $baselineUnit }
                }
                default { 'ms' }
            }
            $delta = [double]$after - [double]$before
            if (!$unit -or ![double]::IsFinite($delta)) { continue }
            if ($field -cin $durationMetrics) { $delta = [Math]::Round($delta, 3) }
            @{ metric = $field; baseline = $before; candidate = $after; delta = $delta; unit = $unit }
        })
        baselineSamplesMs = $Baseline.benchmark['samplesMs']; samplesMs = $Candidate.benchmark['samplesMs']
        deltaMs = [Math]::Round($candidateMs - $baselineMs, 3)
        changePercent = [Math]::Round((($candidateMs / $baselineMs) - 1) * 100, 2)
    }
}
