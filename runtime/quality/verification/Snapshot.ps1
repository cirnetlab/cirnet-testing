function Get-VerificationSnapshot($Repository, [string]$Revision) {
    if ($Revision -cnotmatch '^[a-f0-9]{40}\z') { throw 'Select an exact 40-digit lowercase Git commit.' }
    $object = Invoke-ContinuityGit $Repository.root @('rev-parse', '--verify', "$Revision^{commit}")
    if ($object.Text.TrimEnd([char[]]@(13, 10)) -cne $Revision) { throw 'The selected revision is not a local commit.' }
    $previousIntegrity = @('core/shared/mod.rs', 'core/shared/sha256.rs')
    $tree = Invoke-ContinuityGit $Repository.root (@('ls-tree', '-l', '-z', $Revision, '--') + $script:sourcePaths + $previousIntegrity)
    $entries = [ordered]@{}
    foreach ($record in (Get-GitRecords $tree)) {
        $match = [regex]::Match($record, '^100(?:644|755) blob (?<object>[a-f0-9]{40}) +(?<size>[0-9]{1,10})\t(?<path>[^\r\n]+)\z')
        if (!$match.Success -or $match.Groups['path'].Value -cnotin ($script:sourcePaths + $previousIntegrity)) {
            throw 'The selected revision contains an unsupported source entry for this check.'
        }
        $size = [long]$match.Groups['size'].Value
        if ($size -lt 1 -or $size -gt 1MB) { throw 'A verification source blob exceeds its allocated size.' }
        $entries.Add($match.Groups['path'].Value, [ordered]@{ gitObject = $match.Groups['object'].Value; size = [int]$size })
    }
    # In the split layout shared/mod.rs is the library root, not a checker input.
    if ($entries.Contains('core/shared/integrity/mod.rs')) { $entries.Remove('core/shared/mod.rs') }
    # Reject mixed layouts, including a partial migration at a pinned revision.
    $integrity = if ($entries.Contains('core/shared/integrity/mod.rs')) { @('core/shared/integrity/mod.rs', 'core/shared/integrity/sha256.rs') } else { $previousIntegrity }
    foreach ($path in $integrity) {
        if (!$entries.Contains($path)) { throw 'The selected revision is missing a required documentation-checker source.' }
    }
    foreach ($path in @('core/shared/integrity/mod.rs', 'core/shared/integrity/sha256.rs') + $previousIntegrity) {
        if ($entries.Contains($path) -and $path -cnotin $integrity) { throw 'Mixed verification source layouts.' }
    }
    # Only the previously reviewed standalone entry point embeds the pre-profile module graph.
    if (!$entries.Contains('core/knowledge/profile.rs') -and $entries.Contains('core/knowledge/check_docs.rs') -and
        $entries['core/knowledge/check_docs.rs'].gitObject -ceq 'd0a82c6cbba8d1400bf5c3b57180b338fea97b1e') {
        if ($entries.Count -ne $script:sourcePaths.Count - 1) { throw 'The selected revision is missing a required documentation-checker source.' }
    } elseif ($entries.Count -ne $script:sourcePaths.Count) {
        throw 'The selected revision is missing a required documentation-checker source.'
    }
    $batch = (@($entries.Values | ForEach-Object { $_.gitObject }) -join [char]10) + [char]10
    $payload = (Invoke-ContinuityGit $Repository.root @('cat-file', '--batch') -StandardInput $batch -RawOutput).Bytes
    $offset = 0
    foreach ($entry in $entries.Values) {
        $header = [Text.Encoding]::ASCII.GetBytes("$($entry.gitObject) blob $($entry.size)" + [char]10)
        $start = $offset + $header.Length
        $end = $start + $entry.size
        if ($end -ge $payload.Length -or $payload[$end] -ne 10 -or
            [Text.Encoding]::ASCII.GetString($payload, $offset, $header.Length) -cne [Text.Encoding]::ASCII.GetString($header)) {
            throw 'Invalid Git blob stream for the selected revision.'
        }
        $bytes = [byte[]]::new($entry.size)
        [Array]::Copy($payload, $start, $bytes, 0, $entry.size)
        $entry.bytes = $bytes
        $entry.sha256 = Get-CirnetPayloadHash -Bytes $bytes
        $offset = $end + 1
    }
    if ($offset -ne $payload.Length) { throw 'Unexpected data in the Git blob stream.' }
    $entries
}

function Get-VerificationEnvironment([string]$Repository, $Toolchains = $null) {
    $environment = [ordered]@{ LANG = 'C'; LC_ALL = 'C'; TERM = 'dumb'; RUSTUP_AUTO_INSTALL = '0'; CARGO_NET_OFFLINE = 'true' }
    foreach ($name in $script:environmentNames) {
        $value = [Environment]::GetEnvironmentVariable($name)
        if (!$value) { continue }
        if ($name -in @('PATH', 'LIB', 'LIBPATH', 'INCLUDE')) {
            $value = (@($value.Split([IO.Path]::PathSeparator) | Where-Object {
                [IO.Path]::IsPathFullyQualified($_) -and !(Test-ContinuityInside $Repository ([IO.Path]::GetFullPath($_)))
            }) -join [IO.Path]::PathSeparator)
        }
        if ($value) { $environment[$name] = $value }
    }
    if ($Toolchains) {
        $paths = @(foreach ($item in $Toolchains.path_prepend) {
            $path = ConvertFrom-ToolchainsLocalPath $item
            if (Test-ContinuityInside $Repository $path) { throw 'Managed PATH is inside the source checkout.' }
            $path
        })
        if ($IsWindows -and $env:SystemRoot) { $paths += (Join-Path $env:SystemRoot 'System32'), $env:SystemRoot }
        foreach ($name in @('INCLUDE','LIB','LIBPATH','VCINSTALLDIR','VCToolsInstallDir','WindowsSdkDir','WindowsSDKVersion','QTDIR','Qt6_DIR','RUSTC','GOTOOLCHAIN')) {
            $environment.Remove($name)
        }
        $environment['PATH'] = ($paths | Select-Object -Unique) -join [IO.Path]::PathSeparator
        foreach ($name in @('INCLUDE','LIB','LIBPATH','VCINSTALLDIR','VCToolsInstallDir','WindowsSdkDir','QTDIR','Qt6_DIR')) {
            if (!$Toolchains.variables[$name]) { continue }
            $entries = @(foreach ($item in $Toolchains.variables[$name].Split([IO.Path]::PathSeparator)) {
                $path = ConvertFrom-ToolchainsLocalPath $item
                if (Test-ContinuityInside $Repository $path) { throw "Managed $name is inside the source checkout." }
                $path
            })
            $environment[$name] = $entries -join [IO.Path]::PathSeparator
        }
        if ($Toolchains.variables['WindowsSDKVersion'] -match '^\d+\.\d+\.\d+\.\d+\\$') {
            $environment.WindowsSDKVersion = $Toolchains.variables['WindowsSDKVersion']
        }
        if ($Toolchains.variables['RUSTC']) {
            $path = ConvertFrom-ToolchainsLocalPath $Toolchains.variables['RUSTC']
            if (Test-ContinuityInside $Repository $path) { throw 'Managed RUSTC is inside the source checkout.' }
            $environment.RUSTC = $path
        }
        if ($Toolchains.variables['GOTOOLCHAIN'] -ceq 'local') { $environment.GOTOOLCHAIN = 'local' }
        foreach ($name in 'PLAYWRIGHT_BROWSERS_PATH','npm_config_cache') {
            if (!$Toolchains.variables[$name]) { continue }
            $path = ConvertFrom-ToolchainsLocalPath $Toolchains.variables[$name]
            if (Test-ContinuityInside $Repository $path) { throw "Managed $name is inside the source checkout." }
            $environment[$name] = $path
        }
        if ($Toolchains.variables['PLAYWRIGHT_SKIP_BROWSER_GC'] -ceq '1') { $environment.PLAYWRIGHT_SKIP_BROWSER_GC = '1' }
        if ($IsWindows -and $Toolchains.variables['GIT_CONFIG_COUNT'] -ceq '1' -and
            $Toolchains.variables['GIT_CONFIG_KEY_0'] -ceq 'core.longpaths' -and $Toolchains.variables['GIT_CONFIG_VALUE_0'] -ceq 'true') {
            $environment.GIT_CONFIG_COUNT = '1'
            $environment.GIT_CONFIG_KEY_0 = 'core.longpaths'
            $environment.GIT_CONFIG_VALUE_0 = 'true'
        }
    }
    $environment
}

function New-VerificationPlan($Repository, [string]$Revision, $Compiler, $Sources, [string]$Check, $Environment, [string]$Storage, $Toolchains = $null) {
    $benchmark = $Check -ceq 'rust-benchmark'
    $checker = "check-docs$script:windowsSuffix"
    $tests = "verification-tests$script:windowsSuffix"
    $compile = @('--edition=2021', '--color=never', '-C', 'opt-level=2')
    # The bundled MSVC-compatible linker completes within the compiler lifetime.
    if ($Compiler.linker) {
        $compile += @('-C', "linker=$($Compiler.linker.path)", '-C', 'linker-flavor=lld-link', '-C', 'link-arg=/DEBUG:NONE')
    }
    $program = "<run-directory>/$tests"
    $testArguments = @('--color', 'never', '--test-threads', '1')
    if ($benchmark) { $testArguments += @('--exact', $script:workload) }
    $commands = @(
        [ordered]@{ id = 'compiler-version'; executable = $Compiler.path; arguments = @('--version', '--verbose'); repetitions = 1; timeoutSeconds = 10 }
        [ordered]@{ id = 'build-checker'; executable = $Compiler.path; arguments = $compile + @('core/knowledge/check_docs.rs', '-o', $checker); repetitions = 1; timeoutSeconds = 120 }
        [ordered]@{ id = 'build-tests'; executable = $Compiler.path; arguments = $compile + @('--test', 'tests/check_docs.rs', '-o', $tests); repetitions = 1; timeoutSeconds = 120 }
        [ordered]@{ id = 'run-tests'; executable = $program; arguments = $testArguments; repetitions = ($benchmark ? ($script:sampleCount + 1) : 1); timeoutSeconds = ($benchmark ? 30 : 120) }
    )
    $sourceDigests = [ordered]@{}
    foreach ($name in $Sources.Keys) {
        $sourceDigests[$name] = [ordered]@{ gitObject = $Sources[$name].gitObject; sha256 = $Sources[$name].sha256 }
    }
    $runner = [ordered]@{
        backend = Get-CirnetHash -Path $script:verificationEntry
        runtime = @($script:verificationModules | ForEach-Object { Get-CirnetHash -Path (Join-Path $script:verificationRoot $_) })
        containment = Get-CirnetHash -Path (Join-Path $script:verificationRoot 'scripts/shared/ControlledProcess.cs')
        containmentModule = Get-CirnetHash -Path (Join-Path $script:verificationRoot 'scripts/shared/ControlledProcess.psm1')
        linuxWorker = Get-CirnetHash -Path (Join-Path $script:verificationRoot 'scripts/shared/controlled-process-linux.ps1')
    }
    $plan = [ordered]@{
        checkId = $Check; kind = $script:checks[$Check].kind; repository = $Repository.root; revision = $Revision
        sourceMode = 'committed-source'; workingDirectory = '<run-directory>'; storageRoot = $Storage
        executionRoot = Get-CirnetVerificationExecutionRoot $Repository.root
        compiler = $Compiler; sources = $sourceDigests; commands = $commands; prerequisites = $script:prerequisites
        scope = 'Run the documentation checker and tests from the selected Git revision in isolated local scratch using the listed commands.'
        environmentSha256 = Get-ContinuityValueHash $Environment
        runner = $runner
        benchmark = if ($benchmark) {
            [ordered]@{
                workload = $script:workload; warmupCount = 1; sampleCount = $script:sampleCount
                unit = 'ms'; methodology = 'Wall-clock process launch, read-only scan test and containment completion. Compilation and warmup are excluded.'
            }
        }
    }
    if ($Toolchains) { $plan.resolvedToolchains = $Toolchains }
    $plan.fingerprint = Get-ContinuityValueHash $plan
    $plan
}
