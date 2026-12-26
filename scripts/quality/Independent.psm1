#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Checkpoint.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Artifacts.psm1')
Import-Module (Join-Path $PSScriptRoot 'Adapters.psm1')
Import-Module (Join-Path $PSScriptRoot 'Product.psm1')
Import-Module (Join-Path $PSScriptRoot 'Toolchains.psm1')

$script:encoding = [Text.UTF8Encoding]::new($false, $true)
$script:sourcePaths = @(
    'core/knowledge/architecture.rs', 'core/knowledge/changelog.rs', 'core/knowledge/check_docs.rs',
    'core/knowledge/checker.rs', 'core/knowledge/context.rs', 'core/knowledge/document_hygiene.rs',
    'core/knowledge/markdown.rs', 'core/knowledge/mod.rs', 'core/knowledge/profile.rs', 'core/shared/mod.rs', 'core/shared/sha256.rs', 'tests/check_docs.rs'
)
$script:checks = [ordered]@{
    'rust-test' = @{ label = 'Rust documentation checker regression suite'; kind = 'test' }
    'rust-benchmark' = @{ label = 'Rust documentation checker read-only scan'; kind = 'software-benchmark' }
}
$script:prerequisites = @(
    'Exact local Git commit with the documentation checker Rust sources and regression suite'
    'Owner-reviewed local Rust compiler and host linker (MSVC toolchain on Windows)'
    'Writable verification storage outside Git worktrees'
)
$script:environmentNames = @('SystemRoot', 'SystemDrive', 'ComSpec', 'WINDIR', 'PATH', 'LIB', 'LIBPATH', 'INCLUDE',
    'WindowsSdkDir', 'WindowsSDKVersion', 'VCINSTALLDIR', 'VCToolsInstallDir')
$script:requestKeys = @{
    Discover = @(); ConfigurationChoices = @('profilePaths'); ProfileChoices = @('profilePaths'); GenerateProfile = @(); Preview = @('checkId'); Run = @('checkId', 'fingerprint', 'authorized', 'runId')
    Status = @('runId'); Cancel = @('runId'); History = @(); Export = @('runId')
    Compare = @('runId', 'baselineRunId')
    Activity = @('limit', 'offset', 'kind', 'status', 'state', 'lifecycle', 'from', 'to', 'search', 'repositories', 'workingRevisions', 'sort', 'descending', 'baselineFor', 'workload')
}
$script:logLimit = 256KB
$script:reportLimit = 256KB
$script:sampleCount = 20
$script:workload = 'valid_tree_is_read_only'
$script:windowsSuffix = if ($IsWindows) { '.exe' } else { '' }

function New-VerificationResponse([string]$Status, $Result, [string]$Reason) {
    $response = [ordered]@{ schemaVersion = 1; status = $Status; result = $Result }
    if ($Reason) { $response.reason = $Reason }
    $response
}

function Read-VerificationRequest([string]$Action, [string]$Path) {
    if ($Action -cnotin $script:requestKeys.Keys) { throw 'Unknown verification action.' }
    $limit = if ($Action -ceq 'Activity') { 64KB } else { 16KB }
    if ($Path) {
        $bytes = Read-ContinuityBytes (Resolve-CirnetRoot -Path $Path) $limit
    }
    elseif ([Console]::IsInputRedirected) {
        $stream = [Console]::OpenStandardInput()
        $buffer = [byte[]]::new(4096)
        $data = [IO.MemoryStream]::new()
        try {
            while (($read = $stream.Read($buffer, 0, $buffer.Length)) -gt 0) {
                if ($data.Length + $read -gt $limit) { throw "Verification request exceeds its $($limit / 1KB) KiB limit." }
                $data.Write($buffer, 0, $read)
            }
            $bytes = $data.ToArray()
        }
        finally { $data.Dispose() }
    }
    else { $bytes = [byte[]]::new(0) }

    $request = if ($bytes.Length) { ConvertFrom-ContinuityJson $bytes -UniqueProperties } else { @{} }
    if ($request -isnot [Collections.IDictionary] -or
        ($Action -cne 'Activity' -and $request.Count -ne $script:requestKeys[$Action].Count) -or
        @($request.Keys | Where-Object { $_ -cnotin $script:requestKeys[$Action] }).Count) {
        throw 'The verification request has missing or unsupported fields.'
    }
    foreach ($key in @('runId', 'baselineRunId')) {
        if ($request.Contains($key) -and ($request[$key] -isnot [string] -or $request[$key] -cnotmatch '^[a-f0-9]{32}\z')) {
            throw 'A verification run ID must be 32 lowercase hexadecimal digits.'
        }
    }
    if ($request.Contains('checkId') -and ($request.checkId -isnot [string] -or $request.checkId -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}\z')) {
        throw 'Select a supported native software check.'
    }
    $request
}

function Get-VerificationCompiler([string]$Engine) {
    if (!$Engine) { throw 'Select an owner-reviewed Rust compiler. Run rustup which rustc to locate an installed toolchain.' }
    $path = Resolve-CirnetRoot -Path $Engine
    if (![IO.File]::Exists($path) -or [IO.Path]::GetFileName($path) -cne "rustc$script:windowsSuffix") {
        throw 'Select an existing local rustc executable.'
    }
    if ($IsWindows -and $path -match '^[\\/]{2}') { throw 'The Rust compiler must be on local storage.' }
    $compiler = [ordered]@{ path = $path; sha256 = Get-CirnetHash -Path $path; linker = $null; host = $null }
    if ($IsWindows) {
        $arch = switch ([Runtime.InteropServices.RuntimeInformation]::OSArchitecture) {
            'X64' { 'x86_64' }
            'Arm64' { 'aarch64' }
            'X86' { 'i686' }
            default { throw 'The local Windows architecture has no supported Rust toolchain.' }
        }
        $compiler.host = "$arch-pc-windows-msvc"
        $toolchain = [IO.Path]::GetDirectoryName([IO.Path]::GetDirectoryName($path))
        $linker = Resolve-CirnetPath -Root $toolchain -Relative "lib/rustlib/$($compiler.host)/bin/rust-lld.exe"
        if (![IO.File]::Exists($linker)) {
            throw 'Select the Rust MSVC compiler executable from an installed toolchain with bundled rust-lld. Run rustup which rustc to locate it.'
        }
        $compiler.linker = [ordered]@{ path = $linker; sha256 = Get-CirnetHash -Path $linker }
    }
    elseif ($IsMacOS) { $compiler.host = 'aarch64-apple-darwin' }
    elseif ($IsLinux) { $compiler.host = 'x86_64-unknown-linux-gnu' }
    $compiler
}

function Get-VerificationSnapshot($Repository, [string]$Revision) {
    if ($Revision -cnotmatch '^[a-f0-9]{40}\z') { throw 'Select an exact 40-digit lowercase Git commit.' }
    $object = Invoke-ContinuityGit $Repository.root @('rev-parse', '--verify', "$Revision^{commit}")
    if ($object.Text.TrimEnd([char[]]@(13, 10)) -cne $Revision) { throw 'The selected revision is not a local commit.' }
    $tree = Invoke-ContinuityGit $Repository.root (@('ls-tree', '-l', '-z', $Revision, '--') + $script:sourcePaths)
    $entries = [ordered]@{}
    foreach ($record in (Get-GitRecords $tree)) {
        $match = [regex]::Match($record, '^100(?:644|755) blob (?<object>[a-f0-9]{40}) +(?<size>[0-9]{1,10})\t(?<path>[^\r\n]+)\z')
        if (!$match.Success -or $match.Groups['path'].Value -cnotin $script:sourcePaths) {
            throw 'The selected revision contains an unsupported source entry for this check.'
        }
        $size = [long]$match.Groups['size'].Value
        if ($size -lt 1 -or $size -gt 1MB) { throw 'A verification source blob exceeds its allocated size.' }
        $entries.Add($match.Groups['path'].Value, [ordered]@{ gitObject = $match.Groups['object'].Value; size = [int]$size })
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
        backend = Get-CirnetHash -Path $PSCommandPath
        containment = Get-CirnetHash -Path (Join-Path $PSScriptRoot '../shared/ControlledProcess.cs')
        containmentModule = Get-CirnetHash -Path (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')
        linuxWorker = Get-CirnetHash -Path (Join-Path $PSScriptRoot '../shared/controlled-process-linux.ps1')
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

function Get-VerificationStorage([string]$Root, $Repository, [string[]]$RelatedRepository,
    [switch]$Build, [switch]$Create) {
    if ($Build) {
        $requested = if ($Root) { Resolve-CirnetRoot $Root }
        $session = if ($requested) {
            if ((Split-Path -Leaf $requested) -cne 'v1' -or
                (Split-Path -Leaf (Split-Path -Parent $requested)) -cne 'verification') {
                throw 'Verification output must use verification/v1 within the resolved artifact session.'
            }
            Split-Path -Parent (Split-Path -Parent $requested)
        }
        $workspace = Get-CirnetArtifactWorkspace -Repository $Repository -RelatedRepository $RelatedRepository `
            -Purpose verification -Session $session -Create:$Create
        $managed = Resolve-CirnetPath $workspace.directory 'verification/v1'
        Assert-CirnetStoragePath $Repository $managed
        return $managed
    }
    if (!$Root) {
        $base = [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData)
        if (!$base) { $base = Join-Path ([Environment]::GetFolderPath([Environment+SpecialFolder]::UserProfile)) '.local/share' }
        if ([IO.Directory]::Exists($base)) { $base = (Get-Item -LiteralPath $base).FullName }
        $Root = Join-Path $base 'CIRNET/verification/v1'
    }
    $storage = Resolve-CirnetRoot -Path $Root
    if ($IsWindows -and $storage -match '^[\\/]{2}') { throw 'Verification storage must be local.' }
    for ($parent = $storage; $parent; $parent = [IO.Path]::GetDirectoryName($parent)) {
        if (Test-Path -LiteralPath (Join-Path $parent '.git')) { throw 'Verification storage must be outside Git worktrees.' }
    }
    $storage
}

function Get-VerificationReadStores($Repository) {
    $config = Get-CirnetStorageConfiguration $Repository
    $id = Get-CirnetRepositoryId $Repository -Optional
    if ($config -and $id) {
        Get-CirnetArtifactVerificationStores $Repository $config
        $legacyIds = if ($id -ceq 'cirnet-devkit') { @('cirnet-devkit','cirnet-testing','cirnet-rules') } else { @($id) }
        $worktree = (Get-CirnetDashboardWorktreeKey $Repository).Substring(0, 16)
        foreach ($legacyId in $legacyIds) {
            $parent = Resolve-CirnetPath $config.root ".cirnet-build-output/$legacyId"
            foreach ($suffix in @('verification/v1', "runs/$worktree", "dashboard/$worktree/verification")) {
                $path = Resolve-CirnetPath $parent $suffix
                if ([IO.Directory]::Exists($path)) { $path }
            }
        }
    }
    Get-VerificationStorage ''
}

function Select-VerificationRunStore([string[]]$Stores, [string]$RunId) {
    foreach ($store in $Stores) {
        if ([IO.Directory]::Exists((Resolve-CirnetPath $store $RunId))) { return $store }
    }
    $Stores[0]
}

function Write-VerificationJson([string]$Path, $Value, [switch]$Replace) {
    $temporary = "$Path.$([guid]::NewGuid().ToString('N')).tmp"
    try {
        Write-ContinuityNewFile $temporary (ConvertTo-ContinuityBytes $Value)
        [IO.File]::Move($temporary, $Path, $Replace.IsPresent)
    }
    finally { [IO.File]::Delete($temporary) }
}

function Read-VerificationRecord([string]$Storage, [string]$RunId, [string]$Name, [string]$Repository) {
    $path = Resolve-CirnetPath -Root $Storage -Relative "$RunId/$Name"
    if (![IO.File]::Exists($path)) { return }
    $record = ConvertFrom-ContinuityJson (Read-ContinuityBytes $path $script:reportLimit) -UniqueProperties
    if ($record['schemaVersion'] -ne 1 -or $record['repository'] -cne $Repository -or $record['runId'] -cne $RunId) {
        throw 'The verification record does not belong to the selected repository and run.'
    }
    $record
}

function Get-VerificationConfigurationChoices($Repository, [string]$StorageRoot, $ProfilePaths, [bool]$ProfilesOnly) {
    if ($ProfilePaths -isnot [array] -or $ProfilePaths.Count -gt 24 -or
        @($ProfilePaths | Where-Object { $_ -isnot [string] -or $_.Length -gt 1024 }).Count) {
        throw 'Expected up to 24 previously selected profile paths.'
    }
    $head = Get-ContinuityHead $Repository
    $commits = @(if (!$ProfilesOnly) { foreach ($record in (Get-GitRecords (Invoke-ContinuityGit $Repository.root @(
        'log', '-z', '--all', '--reflog', '--max-count=60', '--format=%H%x09%cs%x09%s') @(0, 128)))) {
        $parts = $record.Split([char]9, 3)
        if ($parts.Count -eq 3 -and $parts[0] -cmatch '^[a-f0-9]{40}\z') {
            [ordered]@{ hash = $parts[0]; date = $parts[1]; subject = $parts[2].Substring(0, [Math]::Min(160, $parts[2].Length)) }
        }
    } })
    $directories = [Collections.Generic.List[string]]::new()
    if ($StorageRoot) {
        try {
            $local = Get-VerificationStorage $StorageRoot
            $directories.Add((Resolve-CirnetPath $local 'profiles'))
        } catch { }
    }
    try {
        $config = Get-CirnetStorageConfiguration $Repository
        if ($config -and (Get-CirnetRepositoryId $Repository -Optional)) {
            $parent = Get-CirnetArtifactParent $Repository $config
            $directories.Add((Resolve-CirnetPath $parent 'profiles'))
            if ([IO.Directory]::Exists($parent)) {
                foreach ($session in ([IO.DirectoryInfo]::new($parent).EnumerateDirectories() | Select-Object -First 256 |
                    Sort-Object LastWriteTimeUtc -Descending)) {
                    if ($session.Name -cnotmatch '^(?:cirnet|netcircuit)-[a-zA-Z0-9]+\z' -or
                        $session.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
                    try { $directories.Add((Resolve-CirnetPath $session.FullName 'profiles')) } catch { }
                }
            }
        }
    } catch { }
    $candidates = @($ProfilePaths) + @(& {
        foreach ($directory in $directories) {
            if ([IO.Directory]::Exists($directory)) {
                [IO.DirectoryInfo]::new($directory).EnumerateFiles('*.json') | Select-Object -First 256 |
                    Sort-Object LastWriteTimeUtc -Descending | ForEach-Object FullName
            }
        }
    } | Select-Object -First (320 - $ProfilePaths.Count))
    $comparison = if ($IsWindows) { [StringComparison]::OrdinalIgnoreCase } else { [StringComparison]::Ordinal }
    $comparer = if ($IsWindows) { [StringComparer]::OrdinalIgnoreCase } else { [StringComparer]::Ordinal }
    $seen = [Collections.Generic.HashSet[string]]::new($comparer)
    $profiles = [Collections.Generic.List[object]]::new()
    $bytesLeft = 4MB
    foreach ($candidate in $candidates) {
        if ($profiles.Count -ge 100 -or $bytesLeft -lt 64KB) { break }
        try {
            if ($IsWindows -and $candidate -match '^[\\/]{2}') { continue }
            $path = Resolve-CirnetRoot $candidate
            if (!$seen.Add($path) -or ![IO.File]::Exists($path) -or [IO.Path]::GetExtension($path) -ine '.json') { continue }
            $file = Get-Item -LiteralPath $path
            if ($file.Attributes -band [IO.FileAttributes]::Device) { continue }
            if (!$IsWindows -and $file.PSObject.Properties['UnixMode'] -and $file.UnixMode -notmatch '^-') { continue }
            $profile = ConvertFrom-ContinuityJson (Read-ContinuityBytes $path 64KB ([ref]$bytesLeft)) -UniqueProperties
            if ($profile -isnot [Collections.IDictionary] -or $profile['schemaVersion'] -notin @(1, 2) -or
                $profile['repository'] -isnot [string] -or $profile['revision'] -isnot [string] -or
                $profile.revision -cnotmatch '^[a-f0-9]{40}\z' -or $profile['checks'] -isnot [array] -or
                !$profile.checks.Count -or $profile.checks.Count -gt 128 -or
                !(Resolve-CirnetRoot $profile.repository).Equals($Repository.root, $comparison)) { continue }
            $profiles.Add([ordered]@{ path = $path; revision = $profile.revision; checkCount = $profile.checks.Count })
        } catch { continue }
    }
    [ordered]@{ repository = $Repository.root; head = $head; commits = $commits; profiles = $profiles.ToArray() }
}

function Get-VerificationHistory([string]$Storage, [string]$Repository) {
    if (![IO.Directory]::Exists($Storage)) { return }
    $directories = [IO.DirectoryInfo]::new($Storage).EnumerateDirectories() | Where-Object {
        $_.Name -cmatch '^[a-f0-9]{32}\z' -and -not ($_.Attributes -band [IO.FileAttributes]::ReparsePoint)
    } | Sort-Object LastWriteTimeUtc -Descending
    $count = 0
    foreach ($item in $directories) {
        $path = Resolve-CirnetPath -Root $Storage -Relative "$($item.Name)/report.json"
        if (![IO.File]::Exists($path)) { continue }
        try { $report = Read-VerificationRecord $Storage $item.Name 'report.json' $Repository }
        catch { continue }
        [ordered]@{
            runId = $report.runId; checkId = $report.checkId; repository = $report.repository; revision = $report.revision
            kind = $report['kind']; status = $report.status; state = $report.state; completedAt = $report.completedAt; reportPath = $report.reportPath
            benchmark = $report.benchmark; counts = $report.counts
            durationMs = $report['durationMs']; resourceSummary = $report['resourceSummary']; artifactSummary = $report['artifactSummary']
        }
        if (++$count -ge 30) { break }
    }
}

function ConvertTo-VerificationActivityTime($Value) {
    if ($Value -is [datetime]) { return [datetimeoffset]::new($Value.ToUniversalTime()) }
    if ($Value -isnot [string] -or $Value -cnotmatch '^\d{4}-\d{2}-\d{2}(?:T\d{2}:\d{2}:\d{2}(?:\.\d{1,7})?(?:Z|[+-]\d{2}:\d{2}))?$') {
        throw 'Activity dates require an ISO date or a timestamp with a time zone.'
    }
    [datetimeoffset]::Parse($Value, [Globalization.CultureInfo]::InvariantCulture,
        [Globalization.DateTimeStyles]::AssumeUniversal).ToUniversalTime()
}

function Read-VerificationActivityFile([IO.DirectoryInfo]$Directory, [string]$Name, [string[]]$Repositories, [ref]$ByteBudget) {
    $path = Join-Path $Directory.FullName $Name
    $file = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
    if (!$file) { return }
    if ($file.Name -cne $Name -or $file.PSIsContainer -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Unsupported verification activity record path.'
    }
    $record = ConvertFrom-ContinuityJson (Read-ContinuityBytes $path $script:reportLimit $ByteBudget) -UniqueProperties
    if ($record['repository'] -cnotin $Repositories) { return }
    if ($record['schemaVersion'] -ne 1 -or $record['runId'] -cne $Directory.Name -or
        $record['revision'] -cnotmatch '^[a-f0-9]{40}$' -or
        $record['checkId'] -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}$') {
        throw 'Invalid verification activity record.'
    }
    $record
}

function Get-VerificationActivityRow([IO.DirectoryInfo]$Directory, [string[]]$Repositories, [ref]$ByteBudget) {
    # The storage root and enumerated run directory were checked once. Avoid a
    # fresh scan of sibling run names for each file.
    $record = Read-VerificationActivityFile $Directory 'report.json' $Repositories $ByteBudget
    $completed = $null -ne $record
    if (!$completed) {
        $record = Read-VerificationActivityFile $Directory 'status.json' $Repositories $ByteBudget
        if (!$record) { return }
        if (Test-VerificationOwnerRunning $record) {
            $record['state'] = if ([IO.File]::Exists((Join-Path $Directory.FullName 'cancel.requested'))) { 'Cancelling' } else { 'Running' }
            $record['status'] = 'NOT_RUN'
        }
        else {
            $record['state'] = 'Interrupted'
            $record['status'] = 'BLOCKED'
            $record['reason'] = 'The verification host could not be confirmed before recording results.'
        }
        # A report may have been published while inspecting the owner process.
        $terminal = Read-VerificationActivityFile $Directory 'report.json' $Repositories $ByteBudget
        if ($terminal) { $record = $terminal; $completed = $true }
    }
    if ($record['status'] -cnotin @('PASS', 'FAIL', 'BLOCKED', 'NOT_RUN', 'CANCELLED')) {
        throw 'Unsupported verification activity status.'
    }
    $started = ConvertTo-VerificationActivityTime $record['startedAt']
    $finished = if ($record['completedAt']) { (ConvertTo-VerificationActivityTime $record['completedAt']).ToString('o') }
    $kind = $record['kind']
    if (!$kind) { $kind = if ($record['benchmark'] -or $record['checkId'] -ceq 'rust-benchmark') { 'software-benchmark' } else { 'test' } }
    $benchmark = if ($record['benchmark'] -is [Collections.IDictionary]) {
        $stats = [ordered]@{}
        foreach ($key in @('workload','methodology','unit','warmupCount','sampleCount','minMs','meanMs','medianMs',
            'p90Ms','p95Ms','p99Ms','maxMs','totalMs','rangeMs','standardDeviationMs','varianceMs2','coefficientVariationPercent','throughput','throughputUnit','measurementStatus','compatibilityKey')) {
            if ($record['benchmark'].Contains($key)) { $stats[$key] = $record['benchmark'][$key] }
        }
        $stats
    }
    $profile = if ($record['provenance'] -is [Collections.IDictionary] -and
        $record['provenance']['profile'] -is [Collections.IDictionary] -and $record['provenance']['profile']['sha256'] -cmatch '^[a-f0-9]{64}$') {
        $record['provenance']['profile']['sha256']
    } elseif ($record['profileSha256'] -cmatch '^[a-f0-9]{64}$') { $record['profileSha256'] }
    $benchmarkConfiguration = if ($profile -and $completed -and $kind -ceq 'software-benchmark' -and
        $record['provenance'] -is [Collections.IDictionary] -and
        $record['provenance']['profile'] -is [Collections.IDictionary] -and
        $record['provenance']['profile']['benchmarkConfigurationSha256'] -cmatch '^[a-f0-9]{64}$') {
        $record['provenance']['profile']['benchmarkConfigurationSha256']
    }
    $benchmarkProfile = if ($benchmarkConfiguration) { "configuration:$benchmarkConfiguration" } else { "profile:$profile" }
    [ordered]@{
        runId = $Directory.Name; checkId = $record['checkId']; repository = $record['repository']; revision = $record['revision']
        kind = $kind; status = $record['status']; state = $record['state']; completed = $completed
        startedAt = $started.ToString('o'); completedAt = $finished; durationMs = $record['durationMs']
        reportPath = if ($completed) { Join-Path $Directory.FullName 'report.json' }
        step = $record['step']; completedSteps = $record['completedSteps']; totalSteps = $record['totalSteps']
        reason = $record['reason']; benchmark = $benchmark; counts = $record['counts']; profile = $profile
        benchmarkProfile = $benchmarkProfile
    }
}

function Get-VerificationActivity([string]$Storage, [string]$Repository, $Request, [switch]$DiscoverStorage, [string]$Revision) {
    $limit = $Request['limit'] ?? 30
    $offset = $Request['offset'] ?? 0
    if ($limit -isnot [long] -and $limit -isnot [int]) { throw 'Activity limit requires an integer.' }
    if ($offset -isnot [long] -and $offset -isnot [int]) { throw 'Activity offset requires an integer.' }
    $scanLimit = 4096
    if ($limit -lt 1 -or $limit -gt 100 -or $offset -lt 0 -or $offset -gt $scanLimit) {
        throw 'Activity limit must be between 1 and 100 and offset between 0 and 4096.'
    }
    $allowed = @{
        kind = @('test', 'analysis', 'software-benchmark')
        status = @('PASS', 'FAIL', 'BLOCKED', 'NOT_RUN', 'CANCELLED')
        state = @('active', 'completed', 'interrupted', 'monitoring')
        lifecycle = @('Running', 'Cancelling', 'Interrupted')
        sort = @('checkId', 'status', 'state', 'startedAt', 'durationMs', 'repository', 'runId')
    }
    foreach ($key in $allowed.Keys) {
        if ($Request.Contains($key) -and $Request[$key] -cnotin $allowed[$key]) { throw "Invalid Activity $key filter." }
    }
    if ($Request.Contains('lifecycle') -and $Request['state'] -cne 'monitoring') {
        throw 'Activity lifecycle requires the monitoring scope.'
    }
    if ($Request.Contains('descending') -and $Request['descending'] -isnot [bool]) { throw 'Activity descending requires a boolean.' }
    $baselineFor = $Request['baselineFor']
    if ($Request.Contains('baselineFor') -and ($baselineFor -isnot [string] -or $baselineFor -cnotmatch '^[a-f0-9]{32}\z' -or
        $Request.Contains('repositories') -or $Request.Contains('lifecycle'))) { throw 'Activity baseline discovery requires one candidate in the selected repository.' }
    $workloadFilter = $Request['workload']
    if ($Request.Contains('workload') -and ($workloadFilter -isnot [string] -or $workloadFilter -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}\z')) {
        throw 'Invalid Activity workload filter.'
    }
    $search = $Request['search']
    if ($Request.Contains('search') -and ($search -isnot [string] -or $search.Length -gt 256)) {
        throw 'Activity search accepts up to 256 text characters.'
    }
    $from = if ($Request.Contains('from')) { ConvertTo-VerificationActivityTime $Request['from'] }
    $through = if ($Request.Contains('to')) { ConvertTo-VerificationActivityTime $Request['to'] }
    if ($Request['to'] -is [string] -and $Request['to'] -cmatch '^\d{4}-\d{2}-\d{2}$') {
        $through = $through.AddDays(1).AddTicks(-1)
    }
    if ($from -and $through -and $from -gt $through) { throw 'Invalid Activity date range.' }

    $repositories = @($Repository)
    if ($Request.Contains('repositories')) {
        $roots = $Request['repositories']
        if ($roots -isnot [array] -or !$roots.Count -or $roots.Count -gt 129) {
            throw 'Activity repositories requires an array of 1 to 129 approved worktree roots.'
        }
        $repositories = @(foreach ($root in $roots) {
            if ($root -isnot [string] -or ![IO.Path]::IsPathFullyQualified($root) -or ($IsWindows -and $root -match '^[\\/]{2}')) {
                throw 'Activity repositories must be absolute local Git worktree roots.'
            }
            # As for Status, a selected repository must resolve to its Git worktree root.
            if ($root -ceq $Repository) { $Repository }
            else { (Get-ContinuityRepository $root).root }
        })
    }

    $pathComparison = if ($IsWindows) { [StringComparer]::OrdinalIgnoreCase } else { [StringComparer]::Ordinal }
    $approvedRoots = [Collections.Generic.HashSet[string]]::new([string[]]$repositories, $pathComparison)
    $revisions = [Collections.Generic.Dictionary[string,string]]::new($pathComparison)
    if ($Revision -and $approvedRoots.Contains($Repository)) { $revisions[$Repository] = $Revision }
    if ($Request.Contains('workingRevisions')) {
        $bindings = $Request['workingRevisions']
        if ($bindings -isnot [Collections.IDictionary] -or $bindings.Count -lt 1 -or $bindings.Count -gt $repositories.Count) {
            throw 'Activity working revisions must bind approved repository roots.'
        }
        $revisions.Clear()
        foreach ($root in $bindings.Keys) {
            $path = [IO.Path]::GetFullPath($root)
            $bound = $bindings[$root]
            if (!$approvedRoots.Contains($path) -or $revisions.ContainsKey($path) -or $bound -isnot [string] -or
                $bound -cnotmatch '^[a-f0-9]{40}$') { throw 'Invalid Activity working revision binding.' }
            $revisions[$path] = $bound
        }
    }

    $scanned = $unreadable = 0
    $bytesLeft = 32MB
    $truncated = $false
    $rows = [Collections.Generic.List[object]]::new()
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $stores = @(if ($DiscoverStorage) {
        foreach ($root in $repositories) { Get-VerificationReadStores (Get-ContinuityRepository $root) }
    } else { $Storage })
    foreach ($store in ($stores | Select-Object -Unique)) {
        if ($truncated) { break }
        if ($Request['state'] -ceq 'monitoring') {
            try { $attributes = [IO.File]::GetAttributes($store) }
            catch [IO.FileNotFoundException], [IO.DirectoryNotFoundException] { continue }
            if (!($attributes -band [IO.FileAttributes]::Directory)) {
                throw 'Verification monitor storage is unavailable.'
            }
        } elseif (![IO.Directory]::Exists($store)) { continue }
        foreach ($directory in [IO.DirectoryInfo]::new($store).EnumerateDirectories()) {
            if ($scanned -eq $scanLimit -or $bytesLeft -lt (3 * $script:reportLimit)) { $truncated = $true; break }
            $scanned++
            if ($directory.Name -cnotmatch '^[a-f0-9]{32}$' -or ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint)) { continue }
            try { $row = Get-VerificationActivityRow $directory $repositories ([ref]$bytesLeft) }
            catch { $unreadable++; continue }
            if (!$row -or !$seen.Add($row.repository + [char]0 + $row.runId)) { continue }
            if (($Request['kind'] -and $row.kind -cne $Request['kind']) -or
                ($Request['status'] -and $row.status -cne $Request['status'])) { continue }
            $state = if ($row.completed) { 'completed' } elseif ($row.state -ceq 'Interrupted') { 'interrupted' } else { 'active' }
            if ($Request['state'] -and $Request['state'] -cne 'monitoring' -and $state -cne $Request['state']) { continue }
            if ($workloadFilter -and $row.checkId -cne $workloadFilter) { continue }
            $started = ConvertTo-VerificationActivityTime $row.startedAt
            if (($from -and $started -lt $from) -or ($through -and $started -gt $through)) { continue }
            if ($search -and (($row.checkId, $row.runId, $row.repository, $row.revision -join ' ').IndexOf(
                $search, [StringComparison]::OrdinalIgnoreCase) -lt 0)) { continue }
            $rows.Add($row)
        }
    }
    $ordered = @($rows | Sort-Object @{ Expression = { $_.startedAt }; Descending = $true }, @{ Expression = { $_.runId } }, @{ Expression = { $_.repository } })
    if ($baselineFor) {
        $candidate = $ordered | Where-Object runId -CEQ $baselineFor | Select-Object -First 1
        $compatible = @(if ($candidate -and $candidate.completed -and $candidate.status -ceq 'PASS' -and
            $candidate.kind -ceq 'software-benchmark' -and (Test-VerificationMeasurement $candidate.benchmark)) {
            foreach ($row in $ordered) {
                if ($row.runId -ceq $baselineFor -or !$row.completed -or $row.status -cne 'PASS' -or
                    $row.kind -cne 'software-benchmark' -or !(Test-VerificationMeasurement $row.benchmark) -or
                    $row.benchmark['compatibilityKey'] -cne $candidate.benchmark['compatibilityKey']) { continue }
                $row
            }
        })
        return @{
            runs = @($compatible | Select-Object -Skip $offset -First $limit); total = $compatible.Count
            nextOffset = if ($offset + $limit -lt $compatible.Count) { $offset + $limit }
            truncated = $truncated; unreadable = $unreadable
        }
    }
    $visibleRows = $ordered
    $lifecycleCounts = $null
    if ($Request['state'] -ceq 'monitoring') {
        $lifecycleCounts = [ordered]@{ Running = 0; Cancelling = 0; Interrupted = 0 }
        $lifecycle = $Request['lifecycle']
        $visibleRows = @(foreach ($row in $ordered) {
            if ($row.state -ceq 'Interrupted' -or (!$row.completed -and $row.state -cin @('Running', 'Cancelling'))) {
                $lifecycleCounts[$row.state]++
                if (!$lifecycle -or $row.state -ceq $lifecycle) { $row }
            }
        })
    }
    $visibleRows = @($visibleRows)
    $pageOrder = $visibleRows
    $sortField = $Request['sort'] ?? 'startedAt'
    $descending = $Request['descending'] ?? $true
    if ($sortField -cne 'startedAt' -or !$descending) {
        $pageOrder = @($visibleRows | Sort-Object @{ Expression = { $null -eq $_[$sortField] } },
            @{ Expression = { if ($sortField -ceq 'repository') { Split-Path -Leaf $_.repository } else { $_[$sortField] } }; Descending = $descending },
            @{ Expression = { $_.startedAt }; Descending = $true }, @{ Expression = { $_.runId } }, @{ Expression = { $_.repository } })
    }
    # Resolve each workload before pagination. An interrupted or blocked retry does not clear a failed check.
    $attempts = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $decisions = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $currentIssues = [Collections.Generic.List[object]]::new()
    $currentTestsPassed = $currentTestFailures = $currentFailures = $currentBlocked = $currentBenchmarkFailures = 0
    $successfulBenchmarks = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $currentTestRun = $null
    $currentBenchmarkRun = $null
    $byResult = @($ordered | Sort-Object @{ Expression = { ConvertTo-VerificationActivityTime ($_.completedAt ?? $_.startedAt) }; Descending = $true }, runId)
    foreach ($row in $byResult) {
        if (!$revisions.ContainsKey($row.repository) -or $row.revision -cne $revisions[$row.repository] -or
            $row.status -cnotin @('PASS', 'FAIL', 'BLOCKED')) { continue }
        $key = $row.repository + [char]0 + $row.kind + [char]0 + $row.checkId + [char]0 + $row.profile
        $latestAttempt = $attempts.Add($key)
        $latestDecision = $row.status -cne 'BLOCKED' -and $row.completed -and $decisions.Add($key)
        if ($latestDecision) {
            if ($row.kind -ceq 'test') {
                if (!$currentTestRun) { $currentTestRun = $row }
                if ($row.status -ceq 'PASS') { $currentTestsPassed++ }
            }
            if ($row.kind -ceq 'software-benchmark') {
                if (!$currentBenchmarkRun) { $currentBenchmarkRun = $row }
                if ($row.status -ceq 'PASS' -and $row.benchmark -and
                    $row.benchmark['measurementStatus'] -ceq 'MEASURED' -and $row.benchmark['medianMs'] -gt 0) {
                    $benchmarkKey = $row.repository + [char]0 + $row.checkId + [char]0 + $row.benchmarkProfile
                    $null = $successfulBenchmarks.TryAdd($benchmarkKey, $row)
                }
            }
        }
        $blocked = $latestAttempt -and $row.status -ceq 'BLOCKED'
        $failed = $latestDecision -and $row.status -ceq 'FAIL'
        if ($blocked) { $currentBlocked++ }
        if ($failed) {
            $currentFailures++
            if ($row.kind -ceq 'test') { $currentTestFailures++ }
            if ($row.kind -ceq 'software-benchmark') { $currentBenchmarkFailures++ }
        }
        if ($blocked -or $failed) {
            $reason = [string]$row.reason
            $currentIssues.Add(@{ runId = $row.runId; checkId = $row.checkId; kind = $row.kind; profile = $row.profile
                status = $row.status; repository = $row.repository; reason = $reason.Substring(0, [Math]::Min(240, $reason.Length)) })
        }
    }
    $active = $passed = $decided = 0
    $oldestActive = ''
    $daily = [Collections.Generic.SortedDictionary[string,object]]::new([StringComparer]::Ordinal)
    $pairs = @{}
    foreach ($row in $rows) {
        if (!$row.completed -and $row.state -cin @('Running', 'Cancelling')) {
            $active++
            if (!$oldestActive -or $row.startedAt -clt $oldestActive) { $oldestActive = $row.startedAt }
        }
        if ($row.kind -cne 'software-benchmark' -and $row.state -cnotin @('Running','Cancelling') -and
            $row.status -cin @('PASS', 'FAIL', 'BLOCKED', 'CANCELLED')) {
            # Activity filters and day buckets share the run start date in UTC.
            $day = $row.startedAt.Substring(0, 10)
            if (!$daily.ContainsKey($day)) { $daily.Add($day, [ordered]@{ PASS=0; FAIL=0; BLOCKED=0; CANCELLED=0 }) }
            $daily[$day][$row.status]++
        }
        if ($row.completed -and $row.kind -ceq 'test' -and $row.status -cin @('PASS', 'FAIL')) {
            $decided++
            if ($row.status -ceq 'PASS') { $passed++ }
        }
        $measurement = $row.benchmark
        if ($row.status -cne 'PASS' -or !$row.completedAt -or !(Test-VerificationMeasurement $measurement)) { continue }
        $key = $row.repository + [char]10 + $measurement.compatibilityKey
        $point = @{ completed = $row.completedAt; workload = $row.checkId; runId = $row.runId }
        foreach ($metric in @('minMs', 'maxMs', 'meanMs', 'medianMs', 'p90Ms', 'p95Ms', 'p99Ms', 'totalMs', 'standardDeviationMs', 'sampleCount', 'unit')) {
            if ($measurement.Contains($metric)) { $point[$metric] = $measurement[$metric] }
        }
        $series = $pairs[$key]
        $rank = $point.completed + $point.runId
        if (!$series) { $pairs[$key] = @($point); continue }
        if ($rank -cgt ($series[0].completed + $series[0].runId)) {
            $pairs[$key] = @($point, $series[0])
        } elseif ($series.Count -eq 1 -or $rank -cgt ($series[1].completed + $series[1].runId)) {
            $pairs[$key] = @($series[0], $point)
        }
    }
    $latest = $null
    foreach ($series in $pairs.Values) {
        if ($series.Count -eq 2 -and (!$latest -or
            ($series[0].completed + $series[0].runId) -cgt ($latest[0].completed + $latest[0].runId))) { $latest = $series }
    }
    $issuesByWorkload = @{}
    $baselinesByWorkload = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $candidateRepeats = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    # Compare against earlier compatible observations, retaining separate runs for a reproducibility check.
    foreach ($row in $byResult) {
        $measurement = $row.benchmark
        if ($row.kind -cne 'software-benchmark' -or $row.status -cne 'PASS' -or !$row.completed -or !$row.completedAt -or
            !$measurement -or $measurement['measurementStatus'] -cne 'MEASURED' -or
            !$measurement['compatibilityKey'] -or $measurement['medianMs'] -le 0) { continue }
        $key = $row.repository + [char]0 + $row.checkId + [char]0 + $row.benchmarkProfile
        $candidate = $successfulBenchmarks[$key]
        if (!$candidate -or $row.runId -ceq $candidate.runId -or
            $measurement['compatibilityKey'] -cne $candidate.benchmark['compatibilityKey'] -or
            (ConvertTo-VerificationActivityTime $row.completedAt) -ge (ConvertTo-VerificationActivityTime $candidate.completedAt)) { continue }
        if ($row.revision -ceq $candidate.revision) {
            $null = $candidateRepeats.TryAdd($key, $row)
            continue
        }
        if (!$baselinesByWorkload.TryAdd($key, @{ revision = $row.revision; first = $row; repeat = $null })) {
            $baseline = $baselinesByWorkload[$key]
            if (!$baseline.repeat -and $row.revision -ceq $baseline.revision) { $baseline.repeat = $row }
        }
    }
    $workingIssues = @(foreach ($issue in $currentIssues | Sort-Object -Stable @{ Expression = { $_.status -cne 'FAIL' } }) {
        $key = $issue.repository + [char]0 + $issue.kind + [char]0 + $issue.checkId + [char]0 + $issue.profile
        if (!$issuesByWorkload.ContainsKey($key)) {
            $issuesByWorkload[$key] = $true
            $issue
        }
    })
    $missingBaselines = $regressions = $slower = 0
    $benchmarkIssues = @(foreach ($key in ($successfulBenchmarks.Keys | Sort-Object)) {
        $candidate = $successfulBenchmarks[$key]
        $baselines = $baselinesByWorkload[$key]
        $baseline = if ($baselines) { $baselines.first }
        $change = $null
        $status = if (!$baseline) {
                if (!$truncated -and $unreadable -eq 0) { $missingBaselines++; 'BASELINE' }
            }
            else {
                $change = (Get-VerificationComparison $baseline $candidate).changePercent
                if ($change -gt 0) {
                    if (!$truncated -and $unreadable -eq 0 -and
                        (Test-ReproducibleBenchmarkSlowdown $baseline $baselines.repeat $candidate $candidateRepeats[$key])) {
                        $regressions++
                        'REGRESSION'
                    } else {
                        $slower++
                    }
                }
            }
        $workloadKey = $candidate.repository + [char]0 + $candidate.kind + [char]0 + $candidate.checkId + [char]0 + $candidate.profile
        if ($status -and !$issuesByWorkload.ContainsKey($workloadKey)) {
            @{ runId = $candidate.runId; checkId = $candidate.checkId; kind = $candidate.kind
               status = $status; repository = $candidate.repository; profile = $candidate.profile; changePercent = $change
               baselineRunId = if ($baseline) { $baseline.runId } }
        }
    })
    $overviewIssues = @($workingIssues + $benchmarkIssues | Sort-Object -Stable @{
        Expression = { switch -CaseSensitive ($_.status) { 'FAIL' { 0 } 'REGRESSION' { 1 } 'BLOCKED' { 2 } default { 3 } } }
    })
    $testBlocked = 0
    $benchmarkBlocked = 0
    foreach ($issue in $workingIssues) {
        if ($issue.status -cne 'BLOCKED') { continue }
        if ($issue.kind -ceq 'test') { $testBlocked++ }
        if ($issue.kind -ceq 'software-benchmark') { $benchmarkBlocked++ }
    }
    $testIssue = $overviewIssues | Where-Object kind -CEQ 'test' | Select-Object -First 1
    $benchmarkIssue = $overviewIssues | Where-Object kind -CEQ 'software-benchmark' | Select-Object -First 1
    $excerpt = { param($row) if ($row) { @{ runId = $row.runId; repository = $row.repository } } }
    [ordered]@{
        summary = @{
            active = $active; oldestActiveAt = $oldestActive; testsPassed = $passed; testsDecided = $decided
            daily = $daily; benchmarkPair = @($latest | Where-Object { $_ })
            currentBenchmarkNeedsBaseline = $missingBaselines -gt 0
            currentBenchmarksMeasured = $successfulBenchmarks.Count
            currentMissingBaselines = @($benchmarkIssues | Where-Object status -CEQ 'BASELINE' | ForEach-Object {
                @{ repository = $_.repository; workload = $_.checkId; runId = $_.runId }
            })
            currentBenchmarkFailures = $currentBenchmarkFailures
            currentBenchmarkBlocked = $benchmarkBlocked
            currentBenchmarkRegressions = $regressions
            currentBenchmarkSlower = $slower
            currentBenchmarkMissingBaselines = $missingBaselines
            currentTestBlocked = $testBlocked
            currentTestRun = & $excerpt ($testIssue ?? $currentTestRun)
            currentBenchmarkRun = & $excerpt ($benchmarkIssue ?? $currentBenchmarkRun)
            overviewIssues = @($overviewIssues | Select-Object -First 24)
            overviewIssueCount = $overviewIssues.Count
            currentTestFailures = $currentTestFailures
            currentRevision = $Revision; currentTestsPassed = $currentTestsPassed
            currentFailures = $currentFailures; currentBlocked = $currentBlocked
            currentIssues = @(foreach ($status in 'FAIL','BLOCKED') {
                $currentIssues | Where-Object status -CEQ $status | Select-Object -First 3
            })
            workingIssues = @($workingIssues | Select-Object -First 24)
            workingIssueCount = $workingIssues.Count
        }
        runs = @(foreach ($row in ($pageOrder | Select-Object -Skip $offset -First $limit)) {
            $row.Remove('benchmarkProfile')
            $row
        })
        offset = $offset; limit = $limit; total = $visibleRows.Count
        nextOffset = if ($offset + $limit -lt $visibleRows.Count) { $offset + $limit }
        observedAt = [datetimeoffset]::UtcNow.ToString('o')
        lifecycleCounts = $lifecycleCounts
        recentCompletions = if ($Request['state'] -ceq 'monitoring') {
            @(foreach ($row in ($byResult | Where-Object { $_.completed -and $_.state -cne 'Interrupted' } | Select-Object -First $limit)) {
                @{ runId = $row.runId; checkId = $row.checkId; status = $row.status; state = $row.state }
            })
        }
        truncated = $truncated; unreadable = $unreadable
    }
}

function Enter-VerificationPublicationLock([string]$Directory) {
    $path = Resolve-CirnetPath -Root $Directory -Relative 'run.lock'
    $timeout = [Diagnostics.Stopwatch]::StartNew()
    while ($true) {
        try { return [IO.File]::Open($path, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None) }
        catch [IO.IOException] {
            if ($timeout.Elapsed.TotalMilliseconds -ge 2000) { throw 'The run publication lock is unavailable.' }
            Start-Sleep -Milliseconds 30
        }
    }
}

function Get-VerificationOwnerIdentity([Diagnostics.Process]$Process) {
    if (!$IsLinux) { return "start-time:$($Process.StartTime.ToUniversalTime().Ticks)" }

    # Linux reconstructs Process.StartTime from a wall-clock estimate that can differ between readers.
    $bootId = [IO.File]::ReadAllText('/proc/sys/kernel/random/boot_id').Trim()
    $stat = [IO.File]::ReadAllText("/proc/$($Process.Id)/stat")
    $nameEnd = $stat.LastIndexOf(')')
    if ($nameEnd -lt 0 -or $bootId -cnotmatch '^[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}$') {
        throw 'The Linux verification host identity could not be read.'
    }
    # The command name can contain spaces and parentheses. Count from field 3 to field 22.
    $fields = $stat.Substring($nameEnd + 1).Trim() -split '\s+'
    if ($fields.Count -lt 20 -or $fields[19] -cnotmatch '^[0-9]+$') {
        throw 'The Linux verification host start ticks could not be read.'
    }
    "linux:${bootId}:$($fields[19])"
}

function Test-VerificationOwnerRunning($Active) {
    try {
        $owner = [Diagnostics.Process]::GetProcessById([int]$active.ownerPid)
        try {
            $running = $false
            if (!$owner.HasExited) {
                $identityMatches = if ($active.Contains('ownerIdentity')) {
                    (Get-VerificationOwnerIdentity $owner) -ceq $active['ownerIdentity']
                } else {
                    $owner.StartTime.ToUniversalTime().Ticks -eq $active['ownerStartTicks']
                }
                $running = $identityMatches -and !$owner.HasExited
            }
        }
        finally { $owner.Dispose() }
    }
    catch { $running = $false }
    $running
}

function Get-VerificationRunState([string]$Storage, [string]$RunId, [string]$Repository, [switch]$Cancel) {
    $report = Read-VerificationRecord $Storage $RunId 'report.json' $Repository
    if ($report) { return New-VerificationResponse $report.status $report $report.reason }
    $active = Read-VerificationRecord $Storage $RunId 'status.json' $Repository
    if (!$active) { throw 'No operation with this run ID was found.' }
    $running = Test-VerificationOwnerRunning $active
    if (!$running) {
        $report = Read-VerificationRecord $Storage $RunId 'report.json' $Repository
        if ($report) { return New-VerificationResponse $report.status $report $report.reason }
        $active.state = 'Interrupted'
        return New-VerificationResponse 'BLOCKED' $active 'The verification host could not be confirmed before recording results.'
    }
    $marker = Resolve-CirnetPath -Root $Storage -Relative "$RunId/cancel.requested"
    if ($Cancel) {
        $lock = Enter-VerificationPublicationLock ([IO.Path]::GetDirectoryName($marker))
        try {
            $report = Read-VerificationRecord $Storage $RunId 'report.json' $Repository
            if ($report) { return New-VerificationResponse $report.status $report $report.reason }
            if (![IO.File]::Exists($marker)) { Write-ContinuityNewFile $marker ([byte[]]::new(0)) }
            $active.state = 'Cancelling'
            return New-VerificationResponse 'NOT_RUN' $active
        }
        finally { $lock.Dispose() }
    }
    if ([IO.File]::Exists($marker)) { $active.state = 'Cancelling' }
    $report = Read-VerificationRecord $Storage $RunId 'report.json' $Repository
    if ($report) { return New-VerificationResponse $report.status $report $report.reason }
    New-VerificationResponse 'NOT_RUN' $active
}

function New-VerificationCancellation([string]$Marker) {
    # The polling callback runs without a PowerShell runspace while the process is contained.
    if (!$('Cirnet.Verification.CancellationFile' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Threading;

namespace Cirnet.Verification
{
    public sealed class CancellationFile : IDisposable
    {
        private readonly CancellationTokenSource source = new CancellationTokenSource();
        private readonly Timer timer;
        public CancellationToken Token => source.Token;

        public CancellationFile(string marker)
        {
            timer = new Timer(_ => {
                if (File.Exists(marker)) source.Cancel();
            }, null, 0, 40);
        }

        public void Dispose()
        {
            using (var stopped = new ManualResetEvent(false))
                if (timer.Dispose(stopped)) stopped.WaitOne();
            source.Dispose();
        }
    }
}
'@
    }
    [Cirnet.Verification.CancellationFile]::new($Marker)
}

function Save-VerificationStream([string]$RunDirectory, [string]$Name, [byte[]]$Bytes, [bool]$Overflow, [bool]$Complete) {
    $path = Join-Path $RunDirectory $Name
    if ([IO.File]::Exists($path)) {
        $recorded = [IO.File]::ReadAllBytes($path)
        if ($null -ne $Bytes -and (Get-CirnetPayloadHash -Bytes $recorded) -cne (Get-CirnetPayloadHash -Bytes $Bytes)) {
            throw "Live output does not match the captured $Name bytes."
        }
        $Bytes = $recorded
    }
    elseif ($null -ne $Bytes) { Write-ContinuityNewFile $path $Bytes }
    else { return @{ path = $null; sha256 = $null; bytes = 0; overflow = $Overflow; complete = $false; excerpt = '' } }
    [ordered]@{
        path = $path; sha256 = Get-CirnetPayloadHash -Bytes $Bytes; bytes = $Bytes.Length
        overflow = $Overflow; complete = ($Complete -and !$Overflow); excerpt = [Text.Encoding]::UTF8.GetString($Bytes, 0, [Math]::Min(2048, $Bytes.Length))
    }
}

function Write-VerificationEvent([string]$Path, [string]$Event, $Details) {
    $entry = [ordered]@{ utc = [datetime]::UtcNow.ToString('o'); event = $Event; details = $Details }
    [IO.File]::AppendAllText($Path, ((ConvertTo-Json -InputObject $entry -Depth 10 -Compress) + [char]10), $script:encoding)
}

function Invoke-VerificationCommand($Command, [string]$Work, [string]$RunDirectory, [string]$EvidenceDirectory, $Environment,
    [Threading.CancellationToken]$CancellationToken, [string]$LogName, [switch]$Product) {
    $executable = $Command.executable
    if ($executable.StartsWith('<run-directory>/')) {
        $executable = Join-Path ($Product ? $RunDirectory : $Work) $executable.Substring('<run-directory>/'.Length)
    }
    $info = [Diagnostics.ProcessStartInfo]::new($executable)
    $info.WorkingDirectory = $Work
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.Environment.Clear()
    foreach ($entry in $Environment.GetEnumerator()) {
        $value = $entry.Value
        if ($Product -and $value.StartsWith('<run-directory>/')) {
            $value = Join-Path $RunDirectory $value.Substring('<run-directory>/'.Length)
        }
        $info.Environment[$entry.Key] = $value
    }
    if (!$Product) {
        $info.Environment['CARGO_MANIFEST_DIR'] = $Work
        $info.Environment['CARGO_BIN_EXE_check-docs'] = Join-Path $Work "check-docs$script:windowsSuffix"
        $info.Environment['TMPDIR'] = $Work
        $info.Environment['TEMP'] = $Work
        $info.Environment['TMP'] = $Work
    }
    foreach ($argument in $Command.arguments) {
        if ($Product -and $argument.StartsWith('<run-directory>/')) {
            $argument = Join-Path $RunDirectory $argument.Substring('<run-directory>/'.Length)
        }
        $info.ArgumentList.Add($argument)
    }
    $limit = if ($Product) { 2MB } else { $script:logLimit }
    $limits = @{
        TimeoutSeconds = $Command.timeoutSeconds; StdoutLimit = $limit
        StderrLimit = $limit; CancellationToken = $CancellationToken
        StdoutPath = Join-Path $EvidenceDirectory "$LogName.stdout.log"
        StderrPath = Join-Path $EvidenceDirectory "$LogName.stderr.log"
    }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $process = Invoke-CirnetControlledProcess -Info $info @limits
    $clock.Stop()
    $code = if ($process.State -eq 'Finished') { $process.ExitCode }
    $stdout = $stderr = $null
    $logs = [ordered]@{
        id = $LogName; state = [string]$process.State; exitCode = $code
        durationMs = [Math]::Round($clock.Elapsed.TotalMilliseconds, 3)
        resources = $null; stdout = $null; stderr = $null
    }
    if ($process.State -eq 'Finished') {
        $resources = [ordered]@{}
        if ($null -ne $process.UserCpuMs -and $null -ne $process.KernelCpuMs) {
            $resources.userCpuMs = [Math]::Round($process.UserCpuMs, 6)
            $resources.kernelCpuMs = [Math]::Round($process.KernelCpuMs, 6)
            $resources.cpuMs = [Math]::Round($process.UserCpuMs + $process.KernelCpuMs, 6)
        }
        if ($null -ne $process.PeakMemoryBytes -and $process.MemoryKind) {
            $resources.peakMemoryBytes = $process.PeakMemoryBytes
            $resources.memoryKind = $process.MemoryKind
        }
        $counters = [ordered]@{
            'minorPageFaults' = 'MinorPageFaults'
            'majorPageFaults' = 'MajorPageFaults'
            'inputBlocks' = 'InputBlocks'
            'outputBlocks' = 'OutputBlocks'
            'voluntaryContextSwitches' = 'VoluntaryContextSwitches'
            'involuntaryContextSwitches' = 'InvoluntaryContextSwitches'
            'pageFaults' = 'PageFaults'
            'processCount' = 'ProcessCount'
            'ioReadOperations' = 'IoReadOperations'
            'ioWriteOperations' = 'IoWriteOperations'
            'ioOtherOperations' = 'IoOtherOperations'
            'ioReadBytes' = 'IoReadBytes'
            'ioWriteBytes' = 'IoWriteBytes'
            'ioOtherBytes' = 'IoOtherBytes'
        }
        foreach ($key in $counters.Keys) {
            $value = $process.($counters[$key])
            if ($null -ne $value) { $resources[$key] = $value }
        }
        if ($resources.Count) { $logs.resources = $resources }
        $stdout = $process.Stdout
        $stderr = $process.Stderr
    }
    $complete = $process.State -eq 'Finished'
    $stdoutOverflow = $process.PSObject.Properties['StdoutOverflow'] -and [bool]$process.StdoutOverflow
    $stderrOverflow = $process.PSObject.Properties['StderrOverflow'] -and [bool]$process.StderrOverflow
    $logs.stdout = Save-VerificationStream $EvidenceDirectory "$LogName.stdout.log" $stdout $stdoutOverflow $complete
    $logs.stderr = Save-VerificationStream $EvidenceDirectory "$LogName.stderr.log" $stderr $stderrOverflow $complete
    [ordered]@{ logs = $logs; stdout = $stdout; stderr = $stderr }
}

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

function Set-VerificationResult($Report, [string]$Status, [string]$State, [string]$Reason) {
    $Report.status = $Status
    $Report.state = $State
    $Report.reason = $Reason
}

function Publish-VerificationOwnerArtifacts([string]$ExecutionDirectory, [string]$EvidenceDirectory,
    [Threading.CancellationToken]$CancellationToken) {
    # Owner deliverables stay in the verification record; dependency caches,
    # native build intermediates and other execution scratch are not copied.
    $summary = [ordered]@{ fileCount = 0L; bytes = 0L; groups = [ordered]@{} }
    foreach ($name in @('artifacts', 'playwright-results')) {
        $sourceRoot = Resolve-CirnetPath $ExecutionDirectory $name
        if (![IO.Directory]::Exists($sourceRoot)) { continue }
        $targetRoot = Resolve-CirnetPath $EvidenceDirectory $name
        if ([IO.Directory]::Exists($targetRoot)) { throw 'Owner artifact publication would overwrite existing evidence.' }
        [void][IO.Directory]::CreateDirectory($targetRoot)
        $group = [ordered]@{ fileCount = 0L; bytes = 0L }
        $pending = [Collections.Generic.Stack[string]]::new()
        $pending.Push($sourceRoot)
        while ($pending.Count) {
            $CancellationToken.ThrowIfCancellationRequested()
            foreach ($entry in [IO.DirectoryInfo]::new($pending.Pop()).EnumerateFileSystemInfos()) {
                $CancellationToken.ThrowIfCancellationRequested()
                if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint -or $entry.Attributes -band [IO.FileAttributes]::Device) {
                    throw 'Owner artifact publication encountered a symbolic, reparse or device path.'
                }
                $relative = [IO.Path]::GetRelativePath($sourceRoot, $entry.FullName).Replace('\', '/')
                $target = Resolve-CirnetPath $targetRoot $relative
                if ($entry -is [IO.DirectoryInfo]) {
                    [void][IO.Directory]::CreateDirectory($target)
                    $pending.Push($entry.FullName)
                } else {
                    if (!$IsWindows) {
                        $observed = Get-Item -LiteralPath $entry.FullName -Force
                        $unixMode = $observed.PSObject.Properties['UnixMode']
                        if ($unixMode -and $unixMode.Value -and [string]$unixMode.Value -notmatch '^-') {
                            throw 'Owner artifact publication encountered a non-regular Unix file.'
                        }
                    }
                    Copy-CirnetVerificationFile $entry.FullName $target $CancellationToken
                    if ((Get-CirnetHash $target) -cne (Get-CirnetHash $entry.FullName)) {
                        throw 'Owner artifact publication failed its SHA-256 verification.'
                    }
                    $group.fileCount++
                    $group.bytes += $entry.Length
                }
            }
        }
        $summary.groups[$name] = $group
        $summary.fileCount += $group.fileCount
        $summary.bytes += $group.bytes
    }
    $summary
}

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

function Get-ProductStepResult($Plan, $Outcome, $Report) {
    $step = $Outcome.logs
    $parsed = $null
    if ($Plan.parser -cnotin @('native-exit', 'interface-palette') -and $Outcome.stdout.Length) {
        try { $parsed = ConvertFrom-CirnetQualityResult -Tool $Plan.parser -Bytes $Outcome.stdout }
        catch { $Report['normalizationReason'] = 'The native command did not provide recognized structured output.' }
        if ($parsed) {
            $Report.counts = $parsed.counts
            if ($parsed.details['suiteMetrics']) { $Report.suiteMetrics = @($parsed.details.suiteMetrics | Select-Object -First 100) }
            if ($Plan.parser -ceq 'playwright' -and $parsed.details['tests']) {
                $Report.caseMetrics = @(foreach ($case in ($parsed.details.tests | Select-Object -First 100)) {
                    $name = [string]$case.name
                    [ordered]@{ name = $name.Substring(0, [Math]::Min(200, $name.Length)); outcome = $case.outcome
                        durationMs = if ($case.attempts.Count) { ($case.attempts | ForEach-Object { $_['durationMs'] } | Measure-Object -Sum).Sum }
                        attempts = $case.attempts.Count; retries = [Math]::Max(0, $case.attempts.Count - 1) }
                })
            }
            $diagnostics = @(foreach ($item in ($parsed.diagnostics | Select-Object -First 20)) {
                $text = ConvertTo-Json $item -Depth 8 -Compress
                if ($text.Length -le 4096) { $item }
            })
            $Report['diagnostics'] = $diagnostics
            $failures = $parsed.details['failures']
            if ($failures) {
                $Report['failures'] = @(foreach ($failure in ($failures | Select-Object -First 20)) {
                    $text = ConvertTo-Json $failure -Depth 8 -Compress
                    if ($text.Length -le 4096) { $failure }
                })
            }
        }
    }
    if (($Plan.parser -cin @('cargo-test', 'clippy') -or $Plan.commands[0].id -ceq 'cli-startup') -and
        $step.stderr.excerpt -match 'no matching package named|failed to download|offline mode|linker .+ not found|could not execute process|rustc .+ is not supported|requires rustc') {
        return @{ status = 'BLOCKED'; state = 'Unavailable'; reason = 'A locked local Cargo, compiler, or linker prerequisite is unavailable. See captured diagnostics.' }
    }
    if ($Plan.parser -cnotin @('cargo-test', 'clippy') -and
        ($step.stderr.excerpt -match 'ERR_MODULE_NOT_FOUND|MODULE_NOT_FOUND|Executable doesn.t exist' -or
            $step.stdout.excerpt -match 'ERR_MODULE_NOT_FOUND|MODULE_NOT_FOUND|Executable doesn.t exist')) {
        return @{ status = 'BLOCKED'; state = 'Unavailable'; reason = 'A reviewed local Node dependency or browser prerequisite is unavailable. See captured diagnostics.' }
    }
    if ($step.exitCode -ne 0 -or ($parsed -and $parsed.technicalVerdict -eq 'FAIL')) {
        return @{ status = 'FAIL'; state = 'Finished'; reason = 'The product command reported a failure. See captured diagnostics.' }
    }
    if ($Plan.parser -cnotin @('native-exit', 'interface-palette') -and (!$parsed -or $parsed.technicalVerdict -ne 'PASS')) {
        return @{ status = 'NOT_RUN'; state = 'Finished'; reason = 'The product command did not report a completed passing verification.' }
    }
    @{ status = 'PASS'; state = 'Finished'; reason = '' }
}

function Invoke-CirnetIndependentVerification {
    param([string]$Action, [string]$Repository, [string]$Revision, [string]$Engine, [string]$RequestFile,
        [string]$StorageRoot, [string]$ProductProfile, [string[]]$RelatedRepository)

    $request = Read-VerificationRequest $Action $RequestFile
    $selected = Get-ContinuityRepository $Repository
    if ($Action -cin @('ConfigurationChoices', 'ProfileChoices')) {
        return New-VerificationResponse 'PASS' (Get-VerificationConfigurationChoices $selected $StorageRoot $request.profilePaths ($Action -ceq 'ProfileChoices'))
    }
    if ($Action -ceq 'GenerateProfile') {
        return New-VerificationResponse 'PASS' (New-CirnetSoftwareProfile $selected $Revision)
    }
    if ($ProductProfile -and $Action -cin @('Discover', 'Preview', 'Run')) {
        $profile = Read-CirnetProductProfile $selected $Revision $ProductProfile
        $reviewedRelated = @($profile.companions | ForEach-Object { $_.repository })
        if ($reviewedRelated.Count) {
            if ($RelatedRepository -and (@($RelatedRepository | Sort-Object) -join '|') -cne (@($reviewedRelated | Sort-Object) -join '|')) {
                throw 'The related repository selection does not match the reviewed profile.'
            }
            $RelatedRepository = $reviewedRelated
        }
        $storage = Get-VerificationStorage $StorageRoot $selected $RelatedRepository -Build
        if ($Action -ceq 'Discover') {
            $toolchains = Get-CirnetToolchainsEnvironment $selected.root $Revision
            $capabilities = @(Get-CirnetProductCapabilities $profile $storage {
                param($root) Get-VerificationEnvironment $root $toolchains
            } $toolchains)
            return New-VerificationResponse 'PASS' @{ repository = $selected.root; revision = $Revision; capabilities = $capabilities }
        }
        if (!$profile.checks.Contains($request.checkId) -or $request.checkId -cnotin $profile.checks.Keys) {
            throw 'Select a product check from the reviewed profile.'
        }
        if ($Action -ceq 'Run' -and ($request.authorized -isnot [bool] -or !$request.authorized -or
            $request.fingerprint -isnot [string] -or $request.fingerprint -cnotmatch '^[a-f0-9]{64}\z')) {
            throw 'Execution requires explicit owner authorization and the preview fingerprint.'
        }
        $toolchains = Get-CirnetToolchainsEnvironment $selected.root $Revision (Get-CirnetProductTool $profile.checks[$request.checkId])
        $environment = Get-VerificationEnvironment $selected.root $toolchains
        $product = New-CirnetProductPlan $profile $profile.checks[$request.checkId] $environment $storage $toolchains
        $plan = $product.plan
        if ($Action -ceq 'Preview') { return New-VerificationResponse 'PASS' $plan }
        if ($request.fingerprint -cne $plan.fingerprint) { throw 'The authorized product fingerprint changed. Preview the check again.' }
        $allocated = Get-VerificationStorage $StorageRoot $selected $RelatedRepository -Build -Create
        if ($allocated -cne $storage) { throw 'The authorized artifact workspace changed. Preview the check again.' }
        return Invoke-VerificationPlan $plan $null $product.environment $allocated $request.runId $product
    }
    if ($Action -ceq 'Discover') {
        $reason = 'The sources and reviewed compiler are available. The host linker is checked during execution.'
        $availability = 'AVAILABLE'
        try {
            $null = Get-VerificationSnapshot $selected $Revision
            $compiler = Get-VerificationCompiler $Engine
            $toolchains = Get-CirnetToolchainsEnvironment $selected.root $Revision
            if ($toolchains) { Assert-ToolchainsTool $toolchains 'rustc' $compiler.sha256 }
        }
        catch { $availability = 'BLOCKED'; $reason = $_.Exception.Message }
        $capabilities = @(
            foreach ($id in $script:checks.Keys) {
                [ordered]@{
                    id = $id; label = $script:checks[$id].label; kind = $script:checks[$id].kind
                    integration = 'native'; availability = $availability; reason = $reason; prerequisites = $script:prerequisites
                }
            }
            foreach ($entry in (Get-CirnetQualityTools -Repository $selected.root -CatalogOnly)) {
                [ordered]@{
                    id = $entry.id; label = $entry.id; kind = 'analysis'; integration = $entry.integration
                    availability = $entry.availability; reason = $entry.reason
                    capabilities = $entry.capabilities; prerequisites = $entry.prerequisites
                }
            }
            [ordered]@{
                id = 'agent-benchmark'; label = 'AI Agent benchmark'; kind = 'agent-benchmark'
                integration = 'separate'; availability = 'NOT_RUN'
                reason = 'Existing Agent evaluation entrypoint requires separate authorization.'
                prerequisites = @('Separately authorized and configured Agent evaluation')
            }
        )
        return New-VerificationResponse 'PASS' @{ repository = $selected.root; revision = $Revision; capabilities = $capabilities }
    }
    if ($Action -cin @('Preview', 'Run')) {
        if ($Action -ceq 'Run' -and ($request.authorized -isnot [bool] -or !$request.authorized -or
            $request.fingerprint -isnot [string] -or $request.fingerprint -cnotmatch '^[a-f0-9]{64}\z')) {
            throw 'Execution requires explicit owner authorization and the preview fingerprint.'
        }
        if ($request.checkId -cnotin $script:checks.Keys) { throw 'Select a supported native software check or choose a reviewed product profile.' }
        $compiler = Get-VerificationCompiler $Engine
        $sources = Get-VerificationSnapshot $selected $Revision
        $toolchains = Get-CirnetToolchainsEnvironment $selected.root $Revision
        $environment = Get-VerificationEnvironment $selected.root $toolchains
        $storage = Get-VerificationStorage $StorageRoot $selected $RelatedRepository -Build
        if ($toolchains) {
            Assert-ToolchainsTool $toolchains 'rustc' $compiler.sha256
            $managedCompiler = Get-VerificationCompiler (Get-ToolchainsExecutable $toolchains 'rustc')
            if ($IsWindows -and $managedCompiler.linker.sha256 -cne $compiler.linker.sha256) {
                throw 'The reviewed Rust linker differs from the managed compiler kit.'
            }
            $compiler = $managedCompiler
            $environment.RUSTC = $compiler.path
        }
        $plan = New-VerificationPlan $selected $Revision $compiler $sources $request.checkId $environment $storage $toolchains
        if ($Action -ceq 'Preview') { return New-VerificationResponse 'PASS' $plan }
        if ($request.fingerprint -cne $plan.fingerprint) { throw 'The authorized command and source fingerprint changed. Preview the check again.' }
        $allocated = Get-VerificationStorage $StorageRoot $selected $RelatedRepository -Build -Create
        if ($allocated -cne $storage) { throw 'The authorized artifact workspace changed. Preview the check again.' }
        return Invoke-VerificationPlan $plan $sources $environment $allocated $request.runId
    }

    $storage = Get-VerificationStorage $StorageRoot $selected
    $config = try { Get-CirnetStorageConfiguration $selected }
        catch { if (!$StorageRoot) { throw } }
    $central = $config -and (!$StorageRoot -or (Test-ContinuityInside $config.root $storage))
    $stores = @($storage; if ($central -and $Action -cne 'Activity') { Get-VerificationReadStores $selected }) | Select-Object -Unique
    $stores = @($stores)
    switch -CaseSensitive ($Action) {
        'Activity' { New-VerificationResponse 'PASS' (Get-VerificationActivity $storage $selected.root $request -DiscoverStorage:$central -Revision $Revision) }
        'History' {
            $runs = @(foreach ($store in $stores) { Get-VerificationHistory $store $selected.root })
            $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
            $history = @($runs | Where-Object { $seen.Add($_.runId) } | Sort-Object completedAt -Descending | Select-Object -First 30)
            New-VerificationResponse 'PASS' @{ runs = $history }
        }
        { $_ -cin @('Status', 'Cancel') } {
            $runStore = Select-VerificationRunStore $stores $request.runId
            Get-VerificationRunState $runStore $request.runId $selected.root -Cancel:($Action -ceq 'Cancel')
        }
        'Export' {
            $report = Read-VerificationRecord (Select-VerificationRunStore $stores $request.runId) $request.runId 'report.json' $selected.root
            if (!$report) { throw 'The selected verification run has no completed report.' }
            New-VerificationResponse 'PASS' @{ report = $report }
        }
        'Compare' {
            $baseline = Read-VerificationRecord (Select-VerificationRunStore $stores $request.baselineRunId) $request.baselineRunId 'report.json' $selected.root
            $candidate = Read-VerificationRecord (Select-VerificationRunStore $stores $request.runId) $request.runId 'report.json' $selected.root
            New-VerificationResponse 'PASS' (Get-VerificationComparison $baseline $candidate)
        }
    }
}

Export-ModuleMember -Function Invoke-CirnetIndependentVerification
