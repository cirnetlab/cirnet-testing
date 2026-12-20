#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')

$script:strictUtf8 = [Text.UTF8Encoding]::new($false, $true)
$script:toolDefinitions = [ordered]@{
    'cargo-test' = @{
        capabilities = @('test'); format = 'libtest-summary'; program = 'cargo'
        arguments = @('test', '--locked', '--offline'); probe = 'cargo'
        prerequisites = @('Installed Cargo and Rust toolchain', 'Owner tests and locally available locked dependencies')
    }
    'cargo-llvm-cov' = @{
        capabilities = @('test', 'coverage'); format = 'llvm-coverage-json'; program = 'cargo'
        arguments = @('llvm-cov', '--locked', '--offline', '--json'); probe = 'cargo-llvm-cov'
        prerequisites = @('Installed cargo-llvm-cov and Rust llvm-tools', 'Owner tests and locally available locked dependencies')
    }
    'clippy' = @{
        capabilities = @('static-analysis'); format = 'cargo-diagnostic-jsonl'; program = 'cargo'
        arguments = @('clippy', '--locked', '--offline', '--message-format=json'); probe = 'cargo-clippy'
        prerequisites = @('Installed Cargo and Clippy for the selected Rust toolchain', 'Locally available locked dependencies')
    }
    'rustsec' = @{
        capabilities = @('dependency-security'); format = 'cargo-audit-json'; program = 'cargo'
        arguments = @('audit', '--no-fetch', '--no-yanked', '--json'); probe = 'cargo-audit'
        prerequisites = @('Installed cargo-audit', 'Cargo.lock and an owner-provided local advisory database', 'Independent freshness evidence for current clearance')
    }
    'vitest' = @{
        capabilities = @('test', 'coverage', 'software-benchmark'); format = 'vitest-json'; program = 'node'
        arguments = @('<vitest.mjs>', 'run', '--reporter=json'); entry = 'vitest.mjs'
        prerequisites = @('Node and locally installed Vitest', 'Owner configuration and installed provider for optional json-summary coverage')
    }
    'playwright' = @{
        capabilities = @('test', 'e2e'); format = 'playwright-json'; program = 'node'
        arguments = @('<cli.js>', 'test', '--reporter=json'); entry = 'cli.js'
        prerequisites = @('Node and locally installed Playwright Test', 'Installed browsers and owner test configuration')
    }
    'eslint' = @{
        capabilities = @('static-analysis'); format = 'eslint-json'; program = 'node'
        arguments = @('<bin/eslint.js>', '--format=json', '<owner-target>'); entry = 'bin/eslint.js'
        prerequisites = @('Node and locally installed ESLint', 'Owner configuration and any locally installed plugins')
    }
    'llvm-cov' = @{
        capabilities = @('coverage'); format = 'llvm-coverage-json'; program = 'llvm-cov'
        arguments = @('export', '-summary-only', '-instr-profile=<profile>', '<instrumented-binary>'); probe = 'llvm-cov'
        prerequisites = @('Installed llvm-cov compatible with the binary', 'Owner instrumented binary and merged profile')
    }
    'clang-tidy' = @{
        capabilities = @('static-analysis'); format = 'clang-tidy-sarif'; program = 'clang-tidy'
        arguments = @('--experimental-sarif-export=<output>', '-p=<compilation-database-dir>', '<owner-source>'); probe = 'clang-tidy'
        prerequisites = @('Installed clang-tidy with experimental SARIF export', 'Owner compilation database and translation units')
    }
    'graphify' = @{
        capabilities = @('supplementary-impact'); format = 'graphify-node-link-json'; program = $null; arguments = @()
        prerequisites = @('Existing owner-generated graph.json and recorded extraction scope')
    }
    'solidcraft' = @{
        capabilities = @('verification-workflow-reference'); format = $null; program = $null; arguments = @()
        prerequisites = @('Reviewed SolidCraft testing and acceptance documentation')
    }
    'node-test' = @{
        capabilities = @('test'); format = 'node-test-tap'; program = 'node'
        arguments = @('--test', '--test-reporter=tap', '<owner-test-path>'); probe = 'node'
        prerequisites = @('Installed Node with node:test', 'Owner-selected test paths')
    }
}

function Find-QualityExecutable([string]$Name) {
    return (Get-Command $Name -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1)
}

function Get-QualityVersion([string]$Executable) {
    $info = [Diagnostics.ProcessStartInfo]::new($Executable)
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    # Use the toolkit location so discovery never loads configuration from the candidate.
    $info.WorkingDirectory = $PSScriptRoot
    $info.Environment.Remove('NODE_OPTIONS') | Out-Null
    $info.Environment['RUSTUP_AUTO_INSTALL'] = '0'
    $info.Environment['CARGO_NET_OFFLINE'] = 'true'
    $info.ArgumentList.Add('--version')
    $run = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 5 -StdoutLimit 4096 -StderrLimit 4096
    if ($run.State -eq 'Finished' -and $run.ExitCode -eq 0 -and -not $run.StdoutOverflow) {
        try {
            $version = ($script:strictUtf8.GetString($run.Stdout).Trim() -split '\r?\n', 2)[0]
            if ($version -cmatch '[0-9]+\.[0-9]+') { return $version }
        }
        catch [Text.DecoderFallbackException] { }
    }
    return $null
}

function Get-CirnetQualityTools {
    <#
    .SYNOPSIS
    Reports discoverable tool versions and owner execution previews without running checks.
    .DESCRIPTION
    Availability covers executable discovery; workspace, browser, advisory and build inputs
    are verified by their owning check. JS package discovery reads local files without running
    project code or invoking a package manager.
    #>
    param([Parameter(Mandatory)][string]$Repository, [switch]$CatalogOnly)

    $root = [IO.Path]::GetFullPath($Repository)
    if (-not [IO.Directory]::Exists($root)) { throw 'Quality tool discovery requires an existing repository directory.' }
    $versionByPath = @{}
    foreach ($id in $script:toolDefinitions.Keys) {
        $definition = $script:toolDefinitions[$id]
        $integration = 'fixture-only'
        $availability = 'BLOCKED'
        $reason = 'Installed tool or its local entrypoint was not found.'
        $version = $executable = $null
        $arguments = @($definition['arguments'])
        if ($CatalogOnly) {
            $availability = 'NOT_RUN'
            $reason = 'Existing adapter supports fixture integration or normalization of separately produced results.'
            if ($id -ceq 'solidcraft') {
                $integration = 'reference-only'
                $reason = 'Verification selection and acceptance workflow reference.'
            }
        }
        elseif ($definition['program']) {
            $program = Find-QualityExecutable $definition['program']
            if ($program -and $definition['entry']) {
                $package = if ($id -ceq 'playwright') { '@playwright/test' } else { $id }
                $packageRoot = Join-Path $root "node_modules/$package"
                $manifestPath = Join-Path $packageRoot 'package.json'
                $entryPoint = Join-Path $packageRoot $definition['entry']
                if ([IO.File]::Exists($entryPoint) -and [IO.File]::Exists($manifestPath)) {
                    try {
                        $stream = [IO.File]::OpenRead($manifestPath)
                        try {
                            if ($stream.Length -gt 1MB) { throw 'Installed package manifest exceeds its size limit.' }
                            $bytes = [byte[]]::new([int]$stream.Length)
                            $stream.ReadExactly($bytes)
                            if ($stream.ReadByte() -ne -1) { throw 'Installed package manifest changed during inspection.' }
                        }
                        finally { $stream.Dispose() }
                        $manifest = ConvertFrom-QualityJson ($script:strictUtf8.GetString($bytes))
                        if ($manifest['name'] -ceq $package -and $manifest['version'] -is [string] -and
                            $manifest['version'] -cmatch '^\d+\.\d+\.\d+(?:[-+][\w.-]+)?$') {
                            $version = $manifest['version']
                            $executable = $program.Source
                            $arguments[0] = $entryPoint
                        }
                    }
                    catch { $reason = 'The installed package manifest is unreadable or invalid.' }
                }
            }
            elseif ($program -and $definition['probe']) {
                $probe = Find-QualityExecutable $definition['probe']
                if ($probe) {
                    if (-not $versionByPath.ContainsKey($probe.Source)) {
                        $versionByPath[$probe.Source] = Get-QualityVersion $probe.Source
                    }
                    $version = $versionByPath[$probe.Source]
                    $executable = $program.Source
                    $reason = 'The installed executable did not report a version.'
                }
            }
            if ($version) {
                $integration = 'native'
                $availability = 'AVAILABLE'
                $reason = 'Tool identity resolved; check-specific prerequisites are pending.'
            }
        }
        elseif ($id -ceq 'graphify') {
            $availability = 'NOT_RUN'
            $reason = 'Only existing graphs are consumed as supplementary evidence.'
        }
        else {
            $integration = 'reference-only'
            $availability = 'NOT_RUN'
            $reason = 'Verification selection and acceptance workflow reference.'
        }
        [pscustomobject][ordered]@{
            id = $id
            version = $version
            capabilities = $definition['capabilities']
            prerequisites = $definition['prerequisites']
            preview = [ordered]@{ program = $definition['program']; arguments = $arguments }
            format = $definition['format']
            integration = $integration
            availability = $availability
            executable = $executable
            reason = $reason
        }
    }
}

function Read-QualityMap($Value, [string]$Field) {
    if ($Value -isnot [Collections.IDictionary]) { throw "Expected an object for '$Field'." }
    return ,$Value
}

function Read-QualityArray($Value, [string]$Field) {
    if ($Value -isnot [array]) { throw "Expected an array for '$Field'." }
    return ,$Value
}

function Read-QualityText($Value, [string]$Field) {
    if ($Value -isnot [string] -or [string]::IsNullOrWhiteSpace($Value)) { throw "Expected text for '$Field'." }
    return $Value
}

function Read-QualityCount($Value, [string]$Field) {
    if (($Value -isnot [int] -and $Value -isnot [long]) -or $Value -lt 0) {
        throw "Expected a nonnegative integer for '$Field'."
    }
    return [long]$Value
}

function Read-QualityNumber($Value, [string]$Field) {
    if (($Value -isnot [int] -and $Value -isnot [long] -and $Value -isnot [double]) -or
        -not [double]::IsFinite($Value) -or $Value -lt 0) {
        throw "Expected a finite nonnegative number for '$Field'."
    }
    return [double]$Value
}

function Assert-UniqueQualityFields([Text.Json.JsonElement]$Element) {
    if ($Element.ValueKind -eq 'Object') {
        $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
        foreach ($property in $Element.EnumerateObject()) {
            if (-not $seen.Add($property.Name)) { throw 'Duplicate result property.' }
            Assert-UniqueQualityFields $property.Value
        }
    }
    elseif ($Element.ValueKind -eq 'Array') {
        foreach ($item in $Element.EnumerateArray()) { Assert-UniqueQualityFields $item }
    }
}

function ConvertFrom-QualityJson([string]$Text) {
    $inputStream = [IO.MemoryStream]::new([Text.Encoding]::UTF8.GetBytes($Text))
    try {
        $document = [Text.Json.JsonDocument]::Parse($inputStream)
        try { Assert-UniqueQualityFields $document.RootElement }
        finally { $document.Dispose() }
    }
    finally { $inputStream.Dispose() }
    return ,(ConvertFrom-Json -InputObject $Text -AsHashtable -NoEnumerate)
}

function Read-CargoTestResult([string]$Text, $Result) {
    $counts = [ordered]@{ total = 0; passed = 0; failed = 0; skipped = 0; measured = 0; filtered = 0 }
    $names = @('passed', 'failed', 'skipped', 'measured', 'filtered')
    $summaries = @($Text -split '\r?\n' | Where-Object { $_.StartsWith('test result:') })
    if (-not $summaries.Count) { throw 'No finished libtest summary was recorded.' }
    $suites = [Collections.Generic.List[object]]::new()
    foreach ($line in $summaries) {
        $summary = [regex]::Match($line, '^test result: (ok|FAILED)\. (\d+) passed; (\d+) failed; (\d+) ignored; (\d+) measured; (\d+) filtered out; finished in ([0-9.]+)s\s*$')
        if (-not $summary.Success -or ($summary.Groups[1].Value -ceq 'ok') -ne ($summary.Groups[3].Value -eq '0')) {
            throw 'Invalid libtest summary.'
        }
        $suite = [ordered]@{ durationMs = 1000.0 * [double]::Parse($summary.Groups[7].Value, [Globalization.CultureInfo]::InvariantCulture) }
        for ($i = 0; $i -lt $names.Count; $i++) {
            $suite[$names[$i]] = [long]$summary.Groups[$i + 2].Value
            $counts[$names[$i]] += $suite[$names[$i]]
        }
        $suites.Add($suite)
    }
    $counts['total'] = $counts['passed'] + $counts['failed'] + $counts['skipped'] + $counts['measured']
    $Result.counts = $counts
    $Result.details = [ordered]@{ completedSuites = $summaries.Count; suiteMetrics = $suites.ToArray() }
    if ($counts['failed']) { $Result.technicalVerdict = 'FAIL' }
    elseif ($counts['passed']) { $Result.technicalVerdict = 'PASS' }
}

function Read-NodeTestResult([string]$Text, $Result) {
    $parts = [regex]::Match($Text, '(?m)\ATAP version (13|14)\r?$')
    $summary = [regex]::Match($Text, '(?m)^1\.\.\d+\r?\n# tests (\d+)\r?\n# suites (\d+)\r?\n# pass (\d+)\r?\n# fail (\d+)\r?\n# cancelled (\d+)\r?\n# skipped (\d+)\r?\n# todo (\d+)\r?\n# duration_ms (\d+(?:\.\d+)?)\s*\z')
    if (-not ($parts.Success -and $summary.Success)) { throw 'Incomplete Node TAP header or summary.' }
    $names = @('total', 'suites', 'passed', 'failed', 'cancelled', 'skipped', 'todo')
    $counts = [ordered]@{}
    for ($i = 0; $i -lt $names.Count; $i++) { $counts[$names[$i]] = [long]$summary.Groups[$i + 1].Value }
    if ($counts['total'] -ne ($counts['passed'] + $counts['failed'] + $counts['cancelled'] + $counts['skipped'] + $counts['todo'])) {
        throw 'Inconsistent Node TAP counts.'
    }
    $Result.formatVersion = $parts.Groups[1].Value
    $Result.counts = $counts
    $duration = [double]::Parse($summary.Groups[8].Value, [Globalization.CultureInfo]::InvariantCulture)
    $Result.details = [ordered]@{ durationMs = $duration; suiteMetrics = @([ordered]@{
        durationMs = $duration; passed = $counts.passed; failed = $counts.failed; skipped = $counts.skipped; cancelled = $counts.cancelled; todo = $counts.todo
    }) }
    if ($counts['failed'] -or $counts['cancelled']) { $Result.technicalVerdict = 'FAIL' }
    elseif ($counts['passed']) { $Result.technicalVerdict = 'PASS' }
}

function Read-InterfaceOwnerTestResult([string]$Text, $Result) {
    $names = @('total','suites','passed','failed','cancelled','skipped','todo')
    $counts = [ordered]@{}
    foreach ($name in $names) { $counts[$name] = 0L }
    $duration = 0.0
    $suites = [Collections.Generic.List[object]]::new()
    $summaries = [regex]::Matches($Text,
        '(?m)^# tests (\d+)\r?\n# suites (\d+)\r?\n# pass (\d+)\r?\n# fail (\d+)\r?\n# cancelled (\d+)\r?\n# skipped (\d+)\r?\n# todo (\d+)\r?\n# duration_ms (\d+(?:\.\d+)?)\r?$')
    if (!$summaries.Count) {
        $summaries = [regex]::Matches($Text,
            '(?m)^ℹ tests (\d+)\r?\nℹ suites (\d+)\r?\nℹ pass (\d+)\r?\nℹ fail (\d+)\r?\nℹ cancelled (\d+)\r?\nℹ skipped (\d+)\r?\nℹ todo (\d+)\r?\nℹ duration_ms (\d+(?:\.\d+)?)\r?$')
    }
    if (!$summaries.Count) { throw 'The owner harness did not report complete Node test summaries.' }
    foreach ($summary in $summaries) {
        $batch = @(1..7 | ForEach-Object { [long]$summary.Groups[$_].Value })
        if ($batch[0] -ne ($batch[2] + $batch[3] + $batch[4] + $batch[5] + $batch[6])) {
            throw 'Inconsistent Interface test summary.'
        }
        for ($i = 0; $i -lt $names.Count; $i++) { $counts[$names[$i]] += $batch[$i] }
        $elapsed = [double]::Parse($summary.Groups[8].Value,[Globalization.CultureInfo]::InvariantCulture)
        $duration += $elapsed
        $suites.Add([ordered]@{ durationMs = $elapsed; passed = $batch[2]; failed = $batch[3]; cancelled = $batch[4]; skipped = $batch[5]; todo = $batch[6] })
    }
    $Result.counts = $counts
    $Result.details = [ordered]@{ durationMs = $duration; completedSuites = $summaries.Count; suiteMetrics = $suites.ToArray() }
    if ($counts.failed -or $counts.cancelled) { $Result.technicalVerdict = 'FAIL' }
    elseif ($counts.passed) { $Result.technicalVerdict = 'PASS' }
}

function Read-LlvmCoverageResult($Report, $Result) {
    $Report = Read-QualityMap $Report 'coverage report'
    $version = Read-QualityText $Report['version'] 'coverage version'
    if ($Report['type'] -cne 'llvm.coverage.json.export' -or $version -cnotmatch '^[23]\.\d+\.\d+$') {
        throw 'Unsupported LLVM coverage format or version.'
    }
    $datasets = Read-QualityArray $Report['data'] 'coverage data'
    if (-not $datasets.Length) { throw 'Empty LLVM coverage data.' }
    $metrics = [Collections.Generic.List[object]]::new()
    for ($i = 0; $i -lt $datasets.Length; $i++) {
        $dataset = Read-QualityMap $datasets[$i] 'coverage dataset'
        $totals = Read-QualityMap $dataset['totals'] 'coverage totals'
        foreach ($kind in 'lines', 'functions', 'instantiations', 'regions', 'branches', 'mcdc') {
            if ($kind -cne 'lines' -and -not $totals.Contains($kind)) { continue }
            $raw = Read-QualityMap $totals[$kind] $kind
            $count = Read-QualityCount $raw['count'] "$kind count"
            $covered = Read-QualityCount $raw['covered'] "$kind covered"
            $percent = Read-QualityNumber $raw['percent'] "$kind percent"
            if ($covered -gt $count -or $percent -gt 100 -or
                ($raw.Contains('notcovered') -and (Read-QualityCount $raw['notcovered'] "$kind notcovered") -ne ($count - $covered))) {
                throw "Inconsistent LLVM coverage totals for '$kind'."
            }
            $metrics.Add([ordered]@{
                kind = $kind; dataset = $i; covered = $covered; total = $count; value = $percent; unit = 'percent'
            })
        }
    }
    $Result.formatVersion = $version
    $Result.coverage = $metrics.ToArray()
}

function Read-ClippyResult([string]$Text, $Result) {
    $diagnostics = [Collections.Generic.List[object]]::new()
    $success = $null
    $errors = $warnings = 0
    foreach ($line in $Text -split '\r?\n') {
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        if ($null -ne $success) { throw 'Unexpected Cargo messages after build completion.' }
        $event = Read-QualityMap (ConvertFrom-QualityJson $line) 'Cargo event'
        switch -CaseSensitive ($event['reason']) {
            'compiler-message' {
                $message = Read-QualityMap $event['message'] 'compiler diagnostic'
                $level = Read-QualityText $message['level'] 'compiler severity'
                if ($level -cin @('error', 'error: internal compiler error', 'fatal')) { $errors++ }
                if ($level -ceq 'warning') { $warnings++ }
                $span = $null
                if ($message.Contains('spans')) {
                    foreach ($item in (Read-QualityArray $message['spans'] 'compiler spans')) {
                        $item = Read-QualityMap $item 'compiler span'
                        if ($true -ceq $item['is_primary']) { $span = $item; break }
                    }
                }
                $code = $message['code']
                $diagnostics.Add([ordered]@{
                    severity = $level
                    ruleId = if ($code -is [Collections.IDictionary]) { $code['code'] }
                    message = Read-QualityText $message['message'] 'compiler message'
                    path = if ($span) { $span['file_name'] }
                    line = if ($span) { $span['line_start'] }
                    column = if ($span) { $span['column_start'] }
                })
            }
            'build-finished' {
                $success = $event['success']
                if ($success -isnot [bool]) { throw 'Invalid Cargo build result.' }
            }
            { $_ -cin @('build-script-executed', 'compiler-artifact') } {}
            default { throw 'Unsupported Cargo event.' }
        }
    }
    if ($null -eq $success -or ($success -and $errors)) { throw 'Incomplete or inconsistent Cargo build completion.' }
    $Result.counts = [ordered]@{ errors = $errors; warnings = $warnings }
    $Result.diagnostics = $diagnostics.ToArray()
    $Result.technicalVerdict = if ($success) { 'PASS' } else { 'FAIL' }
}

function Read-RustsecResult($Report, $Result) {
    $report = Read-QualityMap $Report 'cargo-audit report'
    $vulnerabilities = Read-QualityMap $report['vulnerabilities'] 'vulnerabilities'
    $count = Read-QualityCount $vulnerabilities['count'] 'vulnerability count'
    $list = Read-QualityArray $vulnerabilities['list'] 'vulnerability list'
    if ($vulnerabilities['found'] -isnot [bool] -or $vulnerabilities['found'] -ne ($count -gt 0) -or $list.Length -ne $count) {
        throw 'Inconsistent RustSec vulnerability counts.'
    }
    $findings = [Collections.Generic.List[object]]::new()
    $warnings = Read-QualityMap $report['warnings'] 'warnings'
    $groups = [ordered]@{ vulnerability = $list }
    foreach ($key in ($warnings.Keys | Sort-Object -CaseSensitive)) {
        if ($groups.Contains($key)) { throw 'Unexpected RustSec warning category.' }
        $groups[$key] = Read-QualityArray $warnings[$key] 'warning list'
    }
    foreach ($kind in $groups.Keys) {
        foreach ($item in $groups[$kind]) {
            $item = Read-QualityMap $item 'security finding'
            $package = Read-QualityMap $item['package'] 'affected package'
            $advisory = $item['advisory']
            if ($null -ne $advisory -or $kind -ceq 'vulnerability') { $advisory = Read-QualityMap $advisory 'advisory' }
            $findings.Add([ordered]@{
                kind = $kind
                advisoryId = if ($advisory) { Read-QualityText $advisory['id'] 'advisory ID' }
                title = if ($advisory) { $advisory['title'] }
                package = Read-QualityText $package['name'] 'affected package name'
                version = Read-QualityText $package['version'] 'affected package version'
                patched = if ($item['versions'] -is [Collections.IDictionary]) { @($item['versions']['patched']) }
                unaffected = if ($item['versions'] -is [Collections.IDictionary]) { @($item['versions']['unaffected']) }
            })
        }
    }
    $database = $report['database']
    if ($null -ne $database) { $database = Read-QualityMap $database 'advisory database' }
    $lockfile = Read-QualityMap $report['lockfile'] 'lockfile'
    $settings = Read-QualityMap $report['settings'] 'audit settings'
    $Result.counts = [ordered]@{
        dependencies = Read-QualityCount $lockfile['dependency-count'] 'dependency count'
        vulnerabilities = $count
        warnings = $findings.Count - $count
    }
    $Result.advisoryFreshness = [ordered]@{
        status = 'UNVERIFIED'
        revision = if ($database) { $database['last-commit'] }
        lastUpdated = if ($database) { $database['last-updated'] }
    }
    $Result.details = [ordered]@{ settings = $settings }
    $Result.findings = $findings.ToArray()
    $Result.technicalVerdict = if ($count) { 'FAIL' } else { 'BLOCKED' }
}

function Read-VitestCoverageResult($Report, $Result) {
    $totals = Read-QualityMap $Report['total'] 'Istanbul coverage totals'
    $metrics = foreach ($kind in 'lines', 'statements', 'functions', 'branches', 'branchesTrue') {
        if ($kind -cne 'lines' -and -not $totals.Contains($kind)) { continue }
        $metric = Read-QualityMap $totals[$kind] "$kind totals"
        $total = Read-QualityCount $metric['total'] "$kind total"
        $covered = Read-QualityCount $metric['covered'] "$kind covered"
        $skipped = Read-QualityCount $metric['skipped'] "$kind skipped"
        $value = if ($metric['pct'] -cne 'Unknown') { Read-QualityNumber $metric['pct'] "$kind percentage" }
        if ($covered -gt $total -or $skipped -gt $total -or $value -gt 100) { throw 'Inconsistent Istanbul coverage counts.' }
        [ordered]@{ kind = $kind; covered = $covered; total = $total; skipped = $skipped; value = $value; unit = 'percent' }
    }
    $Result.format = 'istanbul-coverage-summary'
    $Result.coverage = @($metrics)
}

function Read-VitestBenchmarkStatistics($Statistic, [string]$Unit) {
    $stats = Read-QualityMap $Statistic 'Vitest benchmark statistics'
    $summary = [ordered]@{ unit = $Unit; mean = Read-QualityNumber $stats['mean'] 'benchmark mean' }
    foreach ($key in 'min', 'max', 'p50', 'p75', 'p95', 'p99', 'p995', 'p999', 'sd') {
        $summary[$key] = if ($null -ne $stats[$key]) { Read-QualityNumber $stats[$key] $key }
    }
    $summary['relativeMarginOfErrorPercent'] = if ($null -ne $stats['rme']) { Read-QualityNumber $stats['rme'] 'relative margin of error' }
    $summary['samplesCount'] = if ($null -ne $stats['samplesCount']) { Read-QualityCount $stats['samplesCount'] 'benchmark sample count' }
    return $summary
}

function Read-VitestBenchmarks($Assertion, [string]$Path) {
    if (-not $Assertion.Contains('benchmarks')) { return }
    foreach ($group in (Read-QualityArray $Assertion['benchmarks'] 'Vitest benchmarks')) {
        $group = Read-QualityMap $group 'Vitest benchmark group'
        foreach ($task in (Read-QualityArray $group['tasks'] 'Vitest benchmark tasks')) {
            $task = Read-QualityMap $task 'Vitest benchmark task'
            [ordered]@{
                path = $Path; testName = Read-QualityText $Assertion['fullName'] 'benchmark test name'
                group = Read-QualityText $group['name'] 'benchmark group name'
                workload = Read-QualityText $task['name'] 'benchmark workload'
                fromStore = $task['fromStore'] -is [bool] -and $task['fromStore']
                latency = Read-VitestBenchmarkStatistics $task['latency'] 'milliseconds'
                throughput = Read-VitestBenchmarkStatistics $task['throughput'] 'operations/second'
                totalTimeMs = Read-QualityNumber $task['totalTime'] 'benchmark total time'
                warmup = $null
            }
        }
    }
}

function Read-VitestResult($Report, $Result) {
    $report = Read-QualityMap $Report 'Vitest report'
    if ($report.Contains('total') -and -not $report.Contains('testResults')) {
        Read-VitestCoverageResult $report $Result
        return
    }
    if ($report['success'] -isnot [bool]) { throw 'Expected a Vitest success flag.' }
    $counts = [ordered]@{
        total = Read-QualityCount $report['numTotalTests'] 'total tests'
        passed = Read-QualityCount $report['numPassedTests'] 'passed tests'
        failed = Read-QualityCount $report['numFailedTests'] 'failed tests'
        failedSuites = Read-QualityCount $report['numFailedTestSuites'] 'failed suites'
        skipped = 0
        pending = 0
        todo = Read-QualityCount $report['numTodoTests'] 'todo tests'
        disabled = 0
    }
    $statuses = @{ passed = 0; failed = 0; skipped = 0; pending = 0; todo = 0; disabled = 0 }
    $failures = [Collections.Generic.List[object]]::new()
    $suiteFailures = [Collections.Generic.List[object]]::new()
    $benchmarks = [Collections.Generic.List[object]]::new()
    foreach ($suite in (Read-QualityArray $report['testResults'] 'test results')) {
        $suite = Read-QualityMap $suite 'test suite'
        $path = Read-QualityText $suite['name'] 'suite name'
        if ($suite['status'] -ceq 'failed') { $suiteFailures.Add([ordered]@{ path = $path; message = $suite['message'] }) }
        elseif ($suite['status'] -cne 'passed') { throw 'Unexpected Vitest suite status.' }
        foreach ($assertion in (Read-QualityArray $suite['assertionResults'] 'assertion results')) {
            $assertion = Read-QualityMap $assertion 'test assertion'
            $status = $assertion['status']
            if ($status -cnotin $statuses.Keys) { throw 'Unexpected Vitest assertion status.' }
            $statuses[$status]++
            if ($status -ceq 'failed') {
                $failures.Add([ordered]@{ path = $path; name = $assertion['fullName']; messages = $assertion['failureMessages'] })
            }
            foreach ($benchmark in (Read-VitestBenchmarks $assertion $path)) { $benchmarks.Add($benchmark) }
        }
    }
    foreach ($status in 'skipped', 'pending', 'disabled') { $counts[$status] = $statuses[$status] }
    $reportedPending = Read-QualityCount $report['numPendingTests'] 'reported pending tests'
    if ($counts['total'] -ne ($statuses.Values | Measure-Object -Sum).Sum -or
        $counts['passed'] -ne $statuses.passed -or $counts['failed'] -ne $statuses.failed -or
        $counts['todo'] -ne $statuses.todo -or
        $reportedPending -lt ($statuses.pending + $statuses.skipped) -or
        $reportedPending -gt ($statuses.pending + $statuses.skipped + $statuses.disabled) -or
        ($report['success'] -and ($counts['failed'] -or $counts['failedSuites'] -or $suiteFailures.Count))) {
        throw 'Inconsistent Vitest test report.'
    }
    $Result.counts = $counts
    $Result.details = [ordered]@{
        reportedPending = $reportedPending; failures = $failures.ToArray()
        suiteFailures = $suiteFailures.ToArray(); benchmarks = $benchmarks.ToArray()
    }
    if (-not $report['success']) { $Result.technicalVerdict = 'FAIL' }
    elseif ($counts['pending']) { $Result.technicalVerdict = 'BLOCKED' }
    elseif ($counts['passed']) { $Result.technicalVerdict = 'PASS' }
}

function Read-PlaywrightSuite($InputSuite, $Output, [int]$Depth) {
    if ($Depth -gt 32) { throw 'Playwright suite nesting exceeds the limit.' }
    $suite = Read-QualityMap $InputSuite 'Playwright suite'
    foreach ($spec in (Read-QualityArray $suite['specs'] 'Playwright specs')) {
        $spec = Read-QualityMap $spec 'Playwright spec'
        $title = Read-QualityText $spec['title'] 'Playwright spec title'
        $file = Read-QualityText $spec['file'] 'Playwright spec file'
        foreach ($test in (Read-QualityArray $spec['tests'] 'Playwright tests')) {
            $test = Read-QualityMap $test 'Playwright test'
            if ($test['status'] -cnotin @('expected','unexpected','flaky','skipped') -or
                $test['expectedStatus'] -cnotin @('passed','failed','timedOut','skipped','interrupted') -or
                $Output.Count -ge 100000) { throw 'Invalid or excessive Playwright test outcomes.' }
            $attempts = @(foreach ($attempt in (Read-QualityArray $test['results'] 'Playwright attempts')) {
                $attempt = Read-QualityMap $attempt 'Playwright attempt'
                if ($attempt['status'] -cnotin @('passed','failed','timedOut','skipped','interrupted')) {
                    throw 'Unknown Playwright attempt outcome.'
                }
                [ordered]@{
                    status=$attempt['status']; retry=Read-QualityCount $attempt['retry'] 'attempt retry'
                    durationMs=Read-QualityNumber $attempt['duration'] 'attempt duration'
                }
            })
            $Output.Add([ordered]@{
                name=$title; path=$file; project=$test['projectName']
                outcome=$test['status']; expectedStatus=$test['expectedStatus']; attempts=$attempts
            })
        }
    }
    if ($suite.Contains('suites')) {
        foreach ($child in (Read-QualityArray $suite['suites'] 'Playwright nested suites')) {
            Read-PlaywrightSuite $child $Output ($Depth+1)
        }
    }
}

function Read-PlaywrightResult($Report, $Result) {
    $report = Read-QualityMap $Report 'Playwright report'
    $stats = Read-QualityMap $report['stats'] 'Playwright stats'
    $errors = Read-QualityArray $report['errors'] 'Playwright errors'
    $suites = Read-QualityArray $report['suites'] 'Playwright suites'
    $counts = [ordered]@{}
    foreach ($key in 'expected', 'skipped', 'unexpected', 'flaky') { $counts[$key] = Read-QualityCount $stats[$key] $key }
    $counts['total'] = $counts['expected'] + $counts['skipped'] + $counts['unexpected'] + $counts['flaky']
    $counts['failed'] = $counts['unexpected']
    $counts['runnerErrors'] = $errors.Length
    $summary=[Collections.Generic.List[object]]::new()
    foreach ($suite in $suites) { Read-PlaywrightSuite $suite $summary 0 }
    foreach ($outcome in 'expected','unexpected','skipped','flaky') {
        if ($counts[$outcome] -ne @($summary | Where-Object outcome -CEQ $outcome).Count) {
            throw 'Playwright outcome statistics conflict with the suite results.'
        }
    }
    $Result.counts = $counts
    $Result.details = [ordered]@{
        durationMs = Read-QualityNumber $stats['duration'] 'test duration'
        runnerErrors = @($errors | ForEach-Object {
            $errorRecord = Read-QualityMap $_ 'Playwright error'
            if ($errorRecord['message'] -is [string]) { $errorRecord['message'] }
            elseif ($errorRecord['value'] -is [string]) { $errorRecord['value'] }
            else { Read-QualityText $errorRecord['stack'] 'Playwright error' }
        })
        topLevelSuites = $suites.Length
        tests = $summary.ToArray()
    }
    # Expected includes tests that were expected to fail, and flaky remains distinct.
    if ($counts['unexpected'] -or $errors.Length) { $Result.technicalVerdict = 'FAIL' }
    elseif ($counts['expected'] -or $counts['flaky']) { $Result.technicalVerdict = 'PASS' }
}

function Read-EslintResult($Report, $Result) {
    $files = Read-QualityArray $Report 'ESLint file results'
    $counts = [ordered]@{ files = $files.Length; errors = 0; warnings = 0; fatal = 0; suppressed = 0 }
    $diagnostics = [Collections.Generic.List[object]]::new()
    foreach ($file in $files) {
        $file = Read-QualityMap $file 'ESLint file'
        $path = Read-QualityText $file['filePath'] 'linted file'
        $messages = Read-QualityArray $file['messages'] 'lint diagnostics'
        $suppressed = if ($file.Contains('suppressedMessages')) { (Read-QualityArray $file['suppressedMessages'] 'suppressed diagnostics').Length } else { 0 }
        $actual = @{ errors = 0; warnings = 0; fatal = 0 }
        foreach ($message in $messages) {
            $message = Read-QualityMap $message 'ESLint message'
            $severity = switch (Read-QualityCount $message['severity'] 'lint severity') {
                1 { $actual['warnings']++; 'warning' }
                2 { $actual['errors']++; 'error' }
                default { throw 'Unexpected ESLint severity.' }
            }
            if ($message['fatal'] -is [bool] -and $message['fatal']) { $actual['fatal']++ }
            $diagnostics.Add([ordered]@{
                severity = $severity; ruleId = $message['ruleId']; fatal = $message['fatal']
                message = Read-QualityText $message['message'] 'lint message'
                path = $path; line = $message['line']; column = $message['column']
            })
        }
        if ((Read-QualityCount $file['errorCount'] 'lint errors') -ne $actual.errors -or
            (Read-QualityCount $file['warningCount'] 'lint warnings') -ne $actual.warnings -or
            (Read-QualityCount $file['fatalErrorCount'] 'fatal errors') -ne $actual.fatal) {
            throw 'Inconsistent ESLint diagnostic counts.'
        }
        foreach ($kind in 'errors', 'warnings', 'fatal') { $counts[$kind] += $actual[$kind] }
        $counts['suppressed'] += $suppressed
    }
    $Result.counts = $counts
    $Result.diagnostics = $diagnostics.ToArray()
    if ($counts['errors']) { $Result.technicalVerdict = 'FAIL' }
    elseif ($files.Length) { $Result.technicalVerdict = 'PASS' }
}

function Read-ClangTidyResult($Report, $Result) {
    $report = Read-QualityMap $Report 'SARIF report'
    $runs = Read-QualityArray $report['runs'] 'SARIF runs'
    if ($report['version'] -cne '2.1.0' -or -not $runs.Length) { throw 'Unsupported or empty SARIF report.' }
    $counts = [ordered]@{ errors = 0; warnings = 0; runs = $runs.Length }
    $diagnostics = [Collections.Generic.List[object]]::new()
    foreach ($run in $runs) {
        $run = Read-QualityMap $run 'SARIF run'
        $tool = Read-QualityMap $run['tool'] 'SARIF tool'
        $driver = Read-QualityMap $tool['driver'] 'SARIF driver'
        if ($driver['name'] -cne 'clang-tidy') { throw 'SARIF driver is not clang-tidy.' }
        foreach ($item in (Read-QualityArray $run['results'] 'SARIF results')) {
            $item = Read-QualityMap $item 'SARIF result'
            $level = Read-QualityText $item['level'] 'SARIF diagnostic severity'
            if ($level -cnotin @('error', 'warning', 'note', 'none')) { throw 'Unexpected SARIF result level.' }
            if ($level -ceq 'error') { $counts['errors']++ }
            if ($level -ceq 'warning') { $counts['warnings']++ }
            $rule = $item['ruleId']
            if ($null -eq $rule -and $item.Contains('ruleIndex')) {
                $rules = Read-QualityArray $driver['rules'] 'SARIF rules'
                $index = Read-QualityCount $item['ruleIndex'] 'SARIF rule index'
                if ($index -ge $rules.Length) { throw 'SARIF rule index is outside its table.' }
                $rule = (Read-QualityMap $rules[$index] 'SARIF rule')['id']
            }
            $message = Read-QualityMap $item['message'] 'SARIF message'
            $location = $null
            if ($item.Contains('locations')) {
                $locations = Read-QualityArray $item['locations'] 'SARIF locations'
                if ($locations.Length) { $location = (Read-QualityMap $locations[0] 'SARIF location')['physicalLocation'] }
            }
            $diagnostics.Add([ordered]@{
                severity = $level; ruleId = Read-QualityText $rule 'SARIF rule ID'
                message = Read-QualityText $message['text'] 'SARIF diagnostic text'
                path = if ($location -and $location['artifactLocation']) { $location['artifactLocation']['uri'] }
                line = if ($location -and $location['region']) { $location['region']['startLine'] }
                column = if ($location -and $location['region']) { $location['region']['startColumn'] }
            })
        }
    }
    $Result.formatVersion = '2.1.0'
    $Result.counts = $counts
    $Result.diagnostics = $diagnostics.ToArray()
    $Result.technicalVerdict = if ($counts['errors']) { 'FAIL' } else { 'PASS' }
}

function Read-GraphifyResult($Report, $Result) {
    $graph = Read-QualityMap $Report 'Graphify report'
    $nodes = Read-QualityArray $graph['nodes'] 'Graphify nodes'
    $edges = Read-QualityArray $graph['links'] 'Graphify links'
    $ids = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($node in $nodes) {
        $id = Read-QualityText (Read-QualityMap $node 'Graphify node')['id'] 'Graphify node ID'
        if (-not $ids.Add($id)) { throw 'Duplicate Graphify node ID.' }
    }
    foreach ($edge in $edges) {
        $edge = Read-QualityMap $edge 'Graphify edge'
        if (-not ($ids.Contains($edge['source']) -and $ids.Contains($edge['target']))) {
            throw 'Graphify edge references an unknown node.'
        }
    }
    $Result.counts = [ordered]@{ nodes = $nodes.Length; edges = $edges.Length }
    $Result.details = [ordered]@{ supplementaryOnly = $true; builtAtCommit = $graph['built_at_commit'] }
}

function ConvertFrom-CirnetQualityResult {
    <#
    .SYNOPSIS
    Produces a bounded summary from an owner tool's UTF-8 result bytes.
    .DESCRIPTION
    Throws for malformed or unsupported results. Callers associate the SHA-256 with
    the original evidence, verify the actual process outcome and resolve
    applicability and review. The result contains no owner acceptance decision.
    #>
    param(
        [Parameter(Mandatory)][string]$Tool,
        [Parameter(Mandatory)][AllowEmptyCollection()][byte[]]$Bytes
    )

    $definition = if ($Tool -ceq 'interface-owner-test') { $script:toolDefinitions['node-test'] } else { $script:toolDefinitions[$Tool] }
    if (!$definition -or -not $definition['format']) {
        throw "Tool '$Tool' has no supported result format."
    }
    if (-not $Bytes.Length -or $Bytes.Length -gt 16MB) { throw 'Quality result must contain between 1 byte and 16 MiB.' }
    $text = $script:strictUtf8.GetString($Bytes)
    $result = [pscustomobject][ordered]@{
        toolId = $Tool
        format = $definition['format']
        formatVersion = $null
        technicalVerdict = 'NOT_RUN'
        artifactSha256 = Get-CirnetPayloadHash -Bytes $Bytes
        counts = [ordered]@{}
        coverage = @()
        diagnostics = @()
        findings = @()
        advisoryFreshness = $null
        details = [ordered]@{}
    }
    switch -CaseSensitive ($Tool) {
        'cargo-test' { Read-CargoTestResult $text $result }
        'node-test' { Read-NodeTestResult $text $result }
        'interface-owner-test' { Read-InterfaceOwnerTestResult $text $result }
        'clippy' { Read-ClippyResult $text $result }
        { $_ -cin @('cargo-llvm-cov', 'llvm-cov') } { Read-LlvmCoverageResult (ConvertFrom-QualityJson $text) $result }
        'rustsec' { Read-RustsecResult (ConvertFrom-QualityJson $text) $result }
        'vitest' { Read-VitestResult (ConvertFrom-QualityJson $text) $result }
        'playwright' { Read-PlaywrightResult (ConvertFrom-QualityJson $text) $result }
        'eslint' { Read-EslintResult (ConvertFrom-QualityJson $text) $result }
        'clang-tidy' { Read-ClangTidyResult (ConvertFrom-QualityJson $text) $result }
        'graphify' { Read-GraphifyResult (ConvertFrom-QualityJson $text) $result }
    }
    return $result
}

Export-ModuleMember -Function Get-CirnetQualityTools, ConvertFrom-CirnetQualityResult
