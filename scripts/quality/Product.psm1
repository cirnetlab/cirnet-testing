#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Checkpoint.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'Adapters.psm1')

$script:adapters = [ordered]@{
    'cargo-test' = @{ label = 'Cargo tests'; kind = 'test'; executable = 'cargo'; manifest = 'Cargo.toml' }
    'clippy' = @{ label = 'Clippy'; kind = 'analysis'; executable = 'cargo-clippy'; manifest = 'Cargo.toml' }
    'npm-node' = @{ label = 'Node package script'; kind = 'test'; executable = 'node'; manifest = 'package.json' }
    'vitest' = @{ label = 'Vitest'; kind = 'test'; executable = 'node'; manifest = 'package.json'; entry = 'node_modules/vitest/vitest.mjs' }
    'playwright' = @{ label = 'Playwright'; kind = 'test'; executable = 'node'; manifest = 'package.json'; entry = 'node_modules/@playwright/test/cli.js' }
    'eslint' = @{ label = 'ESLint'; kind = 'analysis'; executable = 'node'; manifest = 'package.json'; entry = 'node_modules/eslint/bin/eslint.js' }
    'interface-unit' = @{ label = 'Interface unit tests'; kind = 'test'; executable = 'node'; manifest = 'package.json' }
    'interface-palette' = @{ label = 'Interface component-palette benchmark'; kind = 'software-benchmark'; executable = 'node'; manifest = 'package.json' }
}
$script:identifier = '^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}\z'
$script:relativePath = '^[A-Za-z0-9_@][A-Za-z0-9_@.-]*(?:/[A-Za-z0-9_@][A-Za-z0-9_@.-]*)*\z'
$script:prerequisites = @(
    'An owner-reviewed profile, exact committed product source, and the indicated local tool and existing dependencies'
    'Review the selected source, scripts, test binaries, tool configuration and transitive dependency code before authorizing the command'
    'Use local writable verification storage outside Git worktrees. Run as a trusted software-only check with no dependency acquisition'
)

function Read-CirnetProductProfile($Repository, [string]$Revision, [string]$Path) {
    $profilePath = Resolve-CirnetRoot -Path $Path
    if ($IsWindows -and $profilePath -match '^[\\/]{2}') { throw 'The product review profile must be local.' }
    $bytes = Read-ContinuityBytes $profilePath 64KB
    $profile = ConvertFrom-ContinuityJson $bytes -UniqueProperties
    if ($profile -isnot [Collections.IDictionary] -or $profile.Count -ne 4 -or
        @($profile.Keys | Where-Object { $_ -cnotin @('schemaVersion', 'repository', 'revision', 'checks') }).Count -or
        $profile['schemaVersion'] -ne 1 -or $profile['repository'] -isnot [string] -or $profile['revision'] -isnot [string] -or
        $profile['checks'] -isnot [array] -or $profile.checks.Count -lt 1 -or $profile.checks.Count -gt 24) {
        throw 'Expected a version 1 product review profile with a repository, revision and up to 24 checks.'
    }
    if ((Resolve-CirnetRoot -Path $profile.repository) -cne $Repository.root -or $profile.revision -cne $Revision -or
        $Revision -cnotmatch '^[a-f0-9]{40}\z') { throw 'The product review profile does not match the selected repository and exact revision.' }
    $checks = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($check in $profile.checks) {
        if ($check -isnot [Collections.IDictionary] -or
            @($check.Keys | Where-Object { $_ -cnotin @('id', 'adapter', 'selector', 'executable', 'ownerGuide', 'dependencyRoot', 'browserRoot') }).Count -or
            $check['id'] -isnot [string] -or $check.id -cnotmatch $script:identifier -or $check.id -in @('rust-test', 'rust-benchmark', 'agent-benchmark') -or
            $check['adapter'] -isnot [string] -or $check.adapter -cnotin $script:adapters.Keys -or
            $check['selector'] -isnot [string] -or $check['executable'] -isnot [string] -or
            $check['ownerGuide'] -isnot [string] -or $check.ownerGuide -cnotmatch $script:relativePath -or
            $check.ownerGuide -cnotmatch '\.md\z' -or
            ($check.Contains('dependencyRoot') -and $check.dependencyRoot -isnot [string]) -or
            ($check.Contains('browserRoot') -and ($check.adapter -cne 'playwright' -or $check.browserRoot -isnot [string])) -or
            $checks.Contains($check.id)) { throw 'The product review profile contains a duplicate or unsupported check.' }
        $checks.Add($check.id, $check)
    }
    $confirmed = (Invoke-ContinuityGit $Repository.root @('rev-parse', '--verify', "$Revision^{commit}")).Text.Trim()
    if ($confirmed -cne $Revision) { throw 'The selected product revision is not a local commit.' }
    $tree = (Invoke-ContinuityGit $Repository.root @('rev-parse', '--verify', "$Revision^{tree}")).Text.Trim()
    $inventory = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $paths = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $records = Get-GitRecords (Invoke-ContinuityGit $Repository.root @('ls-tree', '-r', '-l', '-z', $Revision))
    $total = 0L
    foreach ($record in $records) {
        $entry = [regex]::Match($record, '^100(?:644|755) blob (?<hash>[a-f0-9]{40}) +(?<size>[0-9]+)\t(?<path>[^\x00-\x1f<>:"\\|?*]+)\z')
        if (!$entry.Success) { throw 'The selected source contains a Git link, symbolic link or unsupported path.' }
        $relative = $entry.Groups['path'].Value
        if (!$paths.Add($relative) -or $relative -match '(^|/)\.git(/|$)|(^|/)\.\.?(/|$)') {
            throw 'The selected source contains a colliding or protected path.'
        }
        $size = [long]$entry.Groups['size'].Value
        $total += $size
        if ($size -gt 32MB -or $total -gt 192MB -or $inventory.Count -ge 12000) { throw 'The selected source exceeds the isolated snapshot budget.' }
        $inventory.Add($relative, [ordered]@{ gitObject = $entry.Groups['hash'].Value; size = [int]$size })
    }
    [ordered]@{ path = $profilePath; sha256 = Get-CirnetPayloadHash -Bytes $bytes; checks = $checks
        revision = $Revision; tree = $tree; inventory = $inventory; repository = $Repository.root
        size = $total; origin = @(Get-ContinuityLocalOrigin $Repository); inputCache = @{}
    }
}

function Read-ProductSource($Profile, [string]$Name) {
    if (!$Profile.inventory.ContainsKey($Name)) { throw "The selected revision is missing '$Name'." }
    $data = Invoke-ContinuityGit $Profile.repository @('cat-file', 'blob', $Profile.inventory[$Name].gitObject) -RawOutput
    if ($data.Bytes.Length -gt 2MB) { throw "The reviewed input '$Name' exceeds 2 MiB." }
    return ,$data.Bytes
}

function Get-ProductExecutable([string]$Path, [string]$Name) {
    $path = Resolve-CirnetRoot -Path $Path
    $filename = $Name + ($IsWindows ? '.exe' : '')
    if (($IsWindows -and $path -match '^[\\/]{2}') -or [IO.Path]::GetFileName($path) -cne $filename -or
        ![IO.File]::Exists($path)) { throw "Select the existing local $filename executable in the review profile." }
    [ordered]@{ path = $path; sha256 = Get-CirnetHash -Path $path }
}

function Get-ProductInputTree([string]$Path, [string]$Target, [switch]$SkipNodeBins) {
    $root = Resolve-CirnetRoot -Path $Path
    if (($IsWindows -and $root -match '^[\\/]{2}') -or ![IO.Directory]::Exists($root)) { throw "The local dependency directory '$root' is unavailable." }
    $files = [Collections.Generic.List[string]]::new()
    $pending = [Collections.Generic.Stack[string]]::new()
    $pending.Push($root)
    $total = 0L
    while ($pending.Count) {
        $directory = $pending.Pop()
        foreach ($entry in [IO.DirectoryInfo]::new($directory).EnumerateFileSystemInfos()) {
            if ($SkipNodeBins -and $entry.Name -ceq '.bin') { continue }
            if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint -or $entry.Name -ieq '.git') {
                throw "The reviewed dependency directory includes a symbolic, reparse, or Git path at '$($entry.FullName)'."
            }
            if ($entry -is [IO.DirectoryInfo]) { $pending.Push($entry.FullName); continue }
            $files.Add([IO.Path]::GetRelativePath($root, $entry.FullName).Replace('\', '/'))
            $total += $entry.Length
            if ($total -gt 1GB -or $files.Count -gt 20000) { throw 'The reviewed dependency directory exceeds the isolated copy budget.' }
        }
    }
    $files.Sort([StringComparer]::Ordinal)
    $ledger = [Collections.Generic.List[object]]::new()
    foreach ($file in $files) {
        $stream = [IO.File]::OpenRead((Join-Path $root $file))
        try { $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stream)).ToLowerInvariant() }
        finally { $stream.Dispose() }
        $ledger.Add(@($file, $digest))
    }
    [ordered]@{ path = $root; target = $Target; count = $files.Count; bytes = $total
        sha256 = Get-ContinuityValueHash $ledger.ToArray(); files = $ledger.ToArray()
    }
}

function Get-ProductRustCommand($Profile, $Check, $Executable, $Environment) {
    $manifest = [Text.Encoding]::UTF8.GetString((Read-ProductSource $Profile 'Cargo.toml'))
    $null = Read-ProductSource $Profile 'Cargo.lock'
    if ($Profile.inventory.ContainsKey('.cargo/config.toml') -or $Profile.inventory.ContainsKey('.cargo/config') -or
        $manifest -match '(?m)^\s*[^#\r\n=]+=\s*\{[^}\r\n]*\bpath\s*=\s*["'']\.\./') {
        throw 'This Rust check needs a separately reviewed Cargo configuration or a companion source checkout.'
    }
    $selector = $Check.selector
    if ($selector -ceq 'lib' -and $Profile.inventory.ContainsKey('src/lib.rs')) { $selection = @('--lib') }
    elseif ($selector -cmatch $script:identifier) {
        $declared = [regex]::Matches($manifest, '(?ms)^\[\[test\]\]\s*\r?\n([^\[]+)') |
            ForEach-Object { [regex]::Match($_.Groups[1].Value, '(?m)^name\s*=\s*"([A-Za-z0-9_.-]+)"\s*$').Groups[1].Value }
        if ($selector -cnotin $declared -and !$Profile.inventory.ContainsKey("tests/$selector.rs")) {
            throw 'The reviewed Cargo test selector is absent in this revision.'
        }
        $selection = @('--test', $selector)
    }
    else { throw 'Select a library or a named Cargo integration-test target.' }

    $toolDirectory = [IO.Path]::GetDirectoryName($Executable.path)
    $suffix = $IsWindows ? '.exe' : ''
    $rustc = Get-ProductExecutable (Join-Path $toolDirectory "rustc$suffix") 'rustc'
    $Environment.RUSTC = $rustc.path
    $Environment.CARGO_HOME = '<run-directory>/cargo-home'
    $Environment.CARGO_TARGET_DIR = '<run-directory>/cargo-target'
    $Environment.CARGO_TERM_COLOR = 'never'
    $Environment.CARGO_BUILD_JOBS = '2'
    $tools = @($rustc)
    if ($IsWindows) {
        $toolchain = [IO.Path]::GetDirectoryName($toolDirectory)
        $hostId = [IO.Path]::GetFileName($toolchain) -replace '^.*?(?=(?:x86_64|i686|aarch64)-pc-windows-msvc$)', ''
        if ($hostId -cnotmatch '^(x86_64|i686|aarch64)-pc-windows-msvc$') {
            throw 'Select a reviewed direct Windows MSVC Rust toolchain with bundled rust-lld.'
        }
        $linker = Get-ProductExecutable (Join-Path $toolchain "lib/rustlib/$hostId/bin/rust-lld.exe") 'rust-lld'
        $tools += $linker
        $Environment.CARGO_ENCODED_RUSTFLAGS = @('-C',"linker=$($linker.path)",'-C','linker-flavor=lld-link',
            '-C','link-arg=/DEBUG:NONE', '-C','link-arg=/INCREMENTAL:NO') -join [char]31
    }
    if ($Check.adapter -ceq 'clippy') {
        $tools += (Get-ProductExecutable (Join-Path $toolDirectory "cargo$suffix") 'cargo')
        $tools += (Get-ProductExecutable (Join-Path $toolDirectory "clippy-driver$suffix") 'clippy-driver')
        $arguments = @('clippy', '--locked', '--offline', '--message-format=json') + $selection
    }
    else { $arguments = @('test', '--locked', '--offline', '--color', 'never') + $selection + @('--', '--test-threads', '1') }
    $dependencies = $Check['dependencyRoot']
    if (!$dependencies) { throw 'Select the Cargo home containing the existing offline registry cache and index.' }
    $cargoHome = Resolve-CirnetRoot -Path $dependencies
    $cache = @(foreach ($name in @('cache', 'index')) {
        Get-ProductInputTree (Resolve-CirnetPath -Root $cargoHome -Relative "registry/$name") "cargo-home/registry/$name"
    })
    [ordered]@{ arguments = $arguments; parser = $Check.adapter; tools = $tools; inputs = $cache
        effects = 'Cargo builds reviewed committed and cached dependency sources, which may run build scripts, native tools and test binaries.'
    }
}

function Get-ProductWebCommand($Profile, $Check, $Environment) {
    $manifest = ConvertFrom-ContinuityJson (Read-ProductSource $Profile 'package.json') -UniqueProperties
    $null = Read-ProductSource $Profile 'package-lock.json'
    $parser = $Check.adapter
    $inputs = @()
    $benchmark = $null
    $entry = $null
    $effects = 'Node runs the reviewed committed source and may load reviewed local JavaScript or native dependencies.'
    if ($Check.adapter -ceq 'npm-node') {
        $scripts = $manifest['scripts']
        $selector = $Check.selector
        if ($selector -cnotmatch $script:identifier -or $scripts -isnot [Collections.IDictionary] -or
            $scripts[$selector] -isnot [string] -or $scripts[$selector] -cnotmatch '^node (?:--test )?[A-Za-z0-9_@./-]+(?: [A-Za-z0-9_@./-]+){0,15}\z' -or
            $scripts.Contains("pre$selector") -or $scripts.Contains("post$selector")) {
            throw 'Select a declared package script with direct Node arguments and no lifecycle hooks or shell syntax.'
        }
        $arguments = @($scripts[$selector].Split(' ') | Select-Object -Skip 1)
        $parser = if ($arguments[0] -ceq '--test') { 'node-test' } else { 'native-exit' }
        foreach ($file in @($arguments | Where-Object { $_ -cne '--test' })) {
            if ($file -cnotmatch $script:relativePath -or $file -cnotmatch '\.(mjs|cjs|js)\z' -or !$Profile.inventory.ContainsKey($file)) {
                throw 'The package script must name only committed JavaScript source files.'
            }
        }
        if ($parser -ceq 'node-test') { $arguments = @('--test', '--test-reporter=tap') + $arguments[1..($arguments.Count - 1)] }
    }
    elseif ($Check.adapter -cin @('interface-unit', 'interface-palette')) {
        if ($manifest['name'] -cne '@cirnet/web') { throw 'Select the CIRNET Interface product.' }
        $Environment.CIRNET_ARTIFACTS_DIR = '<run-directory>/artifacts'
        # Owner harnesses keep outputs outside the isolated source and the original checkout.
        $Environment.CIRNET_ARTIFACTS_CONTEXT = ConvertTo-Json -Compress -InputObject ([ordered]@{
            version = 1; owner = "git:$($Profile.repository)"; roots = @($Profile.repository)
        })
        if ($Check.adapter -ceq 'interface-unit') {
            $entry = 'scripts/test.mjs'
            $selector = $Check.selector
            if (!$Profile.inventory.ContainsKey($entry) -or $selector -cnotmatch $script:relativePath -or
                $selector -cnotmatch '^tests/.+\.test\.ts\z' -or !$Profile.inventory.ContainsKey($selector)) {
                throw 'Select an existing committed Interface unit test under tests/.'
            }
            $arguments = @($entry, $selector)
            $parser = 'native-exit'
        }
        else {
            $entry = 'scripts/benchmarks/benchmark-component-palette.mjs'
            if ($manifest['name'] -cne '@cirnet/web' -or $Check.selector -cne 'component-palette' -or
                !$Profile.inventory.ContainsKey($entry)) { throw 'The existing Interface component-palette owner harness is unavailable.' }
            $arguments = @($entry)
            $benchmark = [ordered]@{ workload = 'Interface component palette / current Logic menu search query batch'
                methodology = 'Owner harness CPU performance.now query batch, excluding index construction and warmup.'
                unit = 'ms'
            }
        }
    }
    else {
        $entry = $script:adapters[$Check.adapter].entry
        $selector = $Check.selector
        if ($selector -cnotmatch $script:relativePath -or
            (!$Profile.inventory.ContainsKey($selector) -and !@($Profile.inventory.Keys | Where-Object { $_.StartsWith("$selector/", [StringComparison]::Ordinal) } | Select-Object -First 1).Count)) {
            throw 'Select a committed test or analysis target in the product source.'
        }
        switch -CaseSensitive ($Check.adapter) {
            'vitest' { $arguments = @($entry, 'run', '--reporter=json', '--', $selector) }
            'playwright' {
                $browser = $Check['browserRoot']
                if (!$browser) { throw 'Select the existing Playwright browser cache. Browser installation is outside execution.' }
                $inputs += Get-ProductInputTree $browser 'playwright-browsers'
                if (!$inputs[-1].count) { throw 'The selected Playwright browser cache contains no installed browser.' }
                $Environment.PLAYWRIGHT_BROWSERS_PATH = '<run-directory>/playwright-browsers'
                $Environment.PLAYWRIGHT_SKIP_BROWSER_DOWNLOAD = '1'
                $arguments = @($entry, 'test', '--reporter=json', '--output', '<run-directory>/playwright-results', '--', $selector)
            }
            'eslint' { $arguments = @($entry, '--format=json', '--', $selector) }
        }
    }
    $dependencies = $Check['dependencyRoot']
    if (!$dependencies -and $Check.adapter -cne 'npm-node') { throw 'Select the existing reviewed node_modules directory.' }
    if ($dependencies) {
        $dependencyPath = Resolve-CirnetRoot -Path $dependencies
        if (!$Profile.inputCache.Contains($dependencyPath)) {
            $Profile.inputCache[$dependencyPath] = Get-ProductInputTree $dependencyPath 'work/node_modules' -SkipNodeBins
        }
        $nodeModules = $Profile.inputCache[$dependencyPath]
        if ([IO.Path]::GetFileName($nodeModules.path) -cne 'node_modules') { throw 'The selected dependencies must be an existing node_modules directory.' }
        if ($entry -and $entry.StartsWith('node_modules/') -and
            ![IO.File]::Exists((Join-Path $nodeModules.path $entry.Substring('node_modules/'.Length)))) {
            throw 'The selected tool is missing from the existing node_modules directory.'
        }
        $inputs += $nodeModules
    }
    [ordered]@{ arguments = $arguments; parser = $parser; tools = @(); inputs = $inputs; effects = $effects; benchmark = $benchmark }
}

function New-CirnetProductPlan($Profile, $Check, $Environment, [string]$Storage) {
    $adapter = $script:adapters[$Check.adapter]
    $executable = Get-ProductExecutable $Check.executable $adapter.executable
    $null = Read-ProductSource $Profile $Check.ownerGuide
    $manifest = Read-ProductSource $Profile $adapter.manifest
    $Environment.TMPDIR = '<run-directory>/temp'
    $Environment.TEMP = '<run-directory>/temp'
    $Environment.TMP = '<run-directory>/temp'
    $Environment.HOME = '<run-directory>/home'
    $Environment.USERPROFILE = '<run-directory>/home'
    $Environment.APPDATA = '<run-directory>/home'
    $Environment.LOCALAPPDATA = '<run-directory>/home'
    $Environment.XDG_CACHE_HOME = '<run-directory>/home'
    $Environment.CI = '1'
    $Environment.PATH = (@([IO.Path]::GetDirectoryName($executable.path), $Environment['PATH']) | Where-Object { $_ }) -join [IO.Path]::PathSeparator
    $operation = if ($Check.adapter -cin @('cargo-test', 'clippy')) {
        for ($parent = $Storage; $parent; $parent = [IO.Path]::GetDirectoryName($parent)) {
            foreach ($configuration in @('.cargo/config', '.cargo/config.toml')) {
                if (Test-Path -LiteralPath (Join-Path $parent $configuration)) {
                    throw 'Cargo would inherit a configuration from outside the reviewed snapshot.'
                }
            }
        }
        Get-ProductRustCommand $Profile $Check $executable $Environment
    }
    else {
        for ($parent = $Storage; $parent; $parent = [IO.Path]::GetDirectoryName($parent)) {
            if (Test-Path -LiteralPath (Join-Path $parent 'node_modules')) {
                throw 'Node would resolve dependencies from an ancestor of verification storage. Select isolated storage.'
            }
        }
        Get-ProductWebCommand $Profile $Check $Environment
    }
    $inputs = @(foreach ($inputTree in $operation.inputs) {
        [ordered]@{ path = $inputTree.path; sha256 = $inputTree.sha256; target = $inputTree.target; count = $inputTree.count }
    })
    $git = (Get-Command git -CommandType Application | Select-Object -First 1).Path
    $plan = [ordered]@{
        checkId = $Check.id; kind = $adapter.kind; repository = $Profile.repository; revision = $Profile.revision
        sourceMode = 'product-committed-source'; workingDirectory = '<run-directory>/work'; storageRoot = $Storage
        profile = [ordered]@{ path = $Profile.path; sha256 = $Profile.sha256 }
        source = [ordered]@{ origin = $Profile.origin; tree = $Profile.tree; files = $Profile.inventory.Count; size = $Profile.size
            ownerGuide = $Check.ownerGuide; ownerGuideObject = $Profile.inventory[$Check.ownerGuide].gitObject
            manifest = $adapter.manifest; manifestSha256 = Get-CirnetPayloadHash -Bytes $manifest
        }
        toolchain = @($operation.tools); dependencies = $inputs
        commands = @([ordered]@{ id = $Check.adapter; executable = $executable.path; sha256 = $executable.sha256
            arguments = $operation.arguments; repetitions = 1; timeoutSeconds = ($Check.adapter -cin @('cargo-test', 'clippy') ? 900 : 180)
        })
        prerequisites = $script:prerequisites
        scope = $operation.effects + ' The runner stages tracked source and local dependency bytes in the run directory. Process containment is not a file-system or network sandbox.'
        environmentSha256 = Get-ContinuityValueHash $Environment
        outputEnvironment = [ordered]@{ temporaryFiles = '<run-directory>/temp'; applicationHome = '<run-directory>/home'
            cargoTarget = $Environment['CARGO_TARGET_DIR']; ownerArtifacts = $Environment['CIRNET_ARTIFACTS_DIR']
        }
        runner = [ordered]@{ productEngine = Get-CirnetHash -Path $PSCommandPath
            verification = Get-CirnetHash -Path (Join-Path $PSScriptRoot 'Independent.psm1')
            adapter = Get-CirnetHash -Path (Join-Path $PSScriptRoot 'Adapters.psm1')
            containment = Get-CirnetHash -Path (Join-Path $PSScriptRoot '../shared/ControlledProcess.cs')
            containmentModule = Get-CirnetHash -Path (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')
            linuxWorker = Get-CirnetHash -Path (Join-Path $PSScriptRoot '../shared/controlled-process-linux.ps1')
            git = [ordered]@{ path = $git; sha256 = Get-CirnetHash -Path $git }
        }
        parser = $operation.parser; benchmark = $operation['benchmark']; compiler = $null
    }
    $plan.fingerprint = Get-ContinuityValueHash $plan
    [ordered]@{ plan = $plan; inputs = $operation.inputs; inventory = $Profile.inventory; environment = $Environment }
}

function Get-CirnetProductCapabilities($Profile, [string]$Storage, [scriptblock]$EnvironmentFactory) {
    foreach ($check in $Profile.checks.Values) {
        $adapter = $script:adapters[$check.adapter]
        try {
            $null = New-CirnetProductPlan $Profile $check (& $EnvironmentFactory $Profile.repository) $Storage
            $availability = 'AVAILABLE'
            $reason = 'The reviewed manifest selector and local prerequisites are available. Preview before authorizing execution.'
        }
        catch { $availability = 'BLOCKED'; $reason = $_.Exception.Message }
        [ordered]@{ id = $check.id; label = "$($adapter.label) ($($check.selector))"; kind = $adapter.kind
            availability = $availability; integration = 'native'; reason = $reason; prerequisites = $script:prerequisites
        }
    }
    foreach ($item in @(
        @{ id = 'product-cmake'; label = 'CMake / CTest'; reason = 'A reviewed CMake build or CTest artifact workflow is required.' }
        @{ id = 'product-rtl'; label = 'RTL simulation'; reason = 'A reviewed owner software-only simulator workflow is required.' }
        @{ id = 'cargo-llvm-cov'; label = 'Rust coverage'; reason = 'An installed coverage tool and a reviewed instrumented workload are required.' }
        @{ id = 'rustsec'; label = 'Rust dependency audit'; reason = 'An installed audit tool and a reviewed local advisory database are required.' }
    )) {
        if (!$Profile.checks.Contains($item.id)) {
            [ordered]@{ id = $item.id; label = $item.label; kind = 'analysis'; integration = 'separate'
                availability = 'NOT_RUN'; reason = $item.reason; prerequisites = @($item.reason)
            }
        }
    }
}

function Write-ProductSourceBatch($Selected, [string]$Work, [string[]]$Names, [Threading.CancellationToken]$CancellationToken) {
    # Worktree and archive filters can alter bytes. Read only the reviewed Git blobs.
    $batch = (@($Names | ForEach-Object { $Selected.inventory[$_].gitObject }) -join [char]10) + [char]10
    $payload = (Invoke-ContinuityGit $Selected.plan.repository @('cat-file', '--batch') -StandardInput $batch -RawOutput).Bytes
    $offset = 0
    foreach ($name in $Names) {
        $CancellationToken.ThrowIfCancellationRequested()
        $entry = $Selected.inventory[$name]
        $header = "$($entry.gitObject) blob $($entry.size)" + [char]10
        $start = $offset + $header.Length
        $end = $start + $entry.size
        if ($end -ge $payload.Length -or $payload[$end] -ne 10 -or
            [Text.Encoding]::ASCII.GetString($payload, $offset, $header.Length) -cne $header) {
            throw 'Invalid Git blob stream for the reviewed product revision.'
        }
        $target = Resolve-CirnetPath -Root $Work -Relative $name
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
        $stream = [IO.File]::Open($target, [IO.FileMode]::CreateNew)
        try { $stream.Write($payload, $start, $entry.size) }
        finally { $stream.Dispose() }
        $offset = $end + 1
    }
    if ($offset -ne $payload.Length) { throw 'Unexpected bytes in the reviewed product Git blob stream.' }
}

function Initialize-CirnetProductRun($Selected, [string]$Directory, [Threading.CancellationToken]$CancellationToken) {
    $plan = $Selected.plan
    $work = Resolve-CirnetPath -Root $Directory -Relative 'work'
    $CancellationToken.ThrowIfCancellationRequested()
    if ((Get-CirnetHash -Path $plan.runner.git.path) -cne $plan.runner.git.sha256) { throw 'Git changed after authorization.' }
    $names = [Collections.Generic.List[string]]::new()
    $size = 0L
    foreach ($entry in $Selected.inventory.GetEnumerator()) {
        if ($names.Count -and $size + $entry.Value.size -gt 32MB) {
            Write-ProductSourceBatch $Selected $work $names.ToArray() $CancellationToken
            $names.Clear()
            $size = 0L
        }
        $names.Add($entry.Key)
        $size += $entry.Value.size
    }
    if ($names.Count) { Write-ProductSourceBatch $Selected $work $names.ToArray() $CancellationToken }

    foreach ($name in @('temp', 'home', 'artifacts')) {
        [void][IO.Directory]::CreateDirectory((Resolve-CirnetPath -Root $Directory -Relative $name))
    }
    foreach ($tree in $Selected.inputs) {
        $targetRoot = Resolve-CirnetPath -Root $Directory -Relative $tree.target
        if ([IO.Directory]::Exists($targetRoot)) { throw 'Dependency staging overlaps committed source.' }
        [void][IO.Directory]::CreateDirectory($targetRoot)
        $checkedParents = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
        foreach ($file in $tree.files) {
            $CancellationToken.ThrowIfCancellationRequested()
            $source = [IO.Path]::GetFullPath((Join-Path $tree.path $file[0]))
            if ([IO.File]::GetAttributes($source) -band [IO.FileAttributes]::ReparsePoint) {
                throw 'A dependency file became a symbolic or reparse point during staging.'
            }
            for ($part = [IO.Path]::GetDirectoryName($source); $part -ne $tree.path -and $checkedParents.Add($part); $part = [IO.Path]::GetDirectoryName($part)) {
                if ([IO.File]::GetAttributes($part) -band [IO.FileAttributes]::ReparsePoint) {
                    throw 'A dependency path became a symbolic or reparse point during staging.'
                }
            }
            $target = Join-Path $targetRoot $file[0]
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
            [IO.File]::Copy($source, $target, $false)
            $stream = [IO.File]::OpenRead($target)
            try { $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stream)).ToLowerInvariant() }
            finally { $stream.Dispose() }
            if ($digest -cne $file[1]) { throw 'A reviewed dependency changed after product preview.' }
        }
    }
    foreach ($tool in $plan.toolchain + $plan.commands) {
        $path = $tool['path'] ?? $tool['executable']
        if ((Get-CirnetHash -Path $path) -cne $tool.sha256) { throw 'A selected executable changed after authorization.' }
    }
}

function Get-CirnetProductMeasurement($Plan, [string]$Directory) {
    $root = Resolve-CirnetPath -Root $Directory -Relative 'artifacts'
    $sessions = @([IO.DirectoryInfo]::new($root).EnumerateDirectories('cirnet-*'))
    if ($sessions.Count -ne 1) { throw 'The owner benchmark did not publish one unique artifact session.' }
    $path = Resolve-CirnetPath -Root $root -Relative "$($sessions[0].Name)/component-palette-benchmark/2026-10-16-component-palette-benchmark.json"
    $bytes = Read-ContinuityBytes $path 1MB
    $raw = ConvertFrom-ContinuityJson $bytes -UniqueProperties
    $measurement = @($raw.search | Where-Object { $_.fixture -ceq 'current Logic menu' })
    if ($raw.schemaVersion -ne 1 -or $measurement.Count -ne 1) { throw 'The owner harness did not publish the expected benchmark workload.' }
    $stats = $measurement[0].current.batch
    $median = [double]$stats.p50Ms
    if ($stats.samples -ne $raw.config.searchSamples -or ![double]::IsFinite($median) -or $median -le 0) {
        throw 'The owner benchmark did not measure valid search query batch durations.'
    }
    $key = Get-ContinuityValueHash ([ordered]@{
        workload = $Plan.benchmark; method = $raw.methodology; queries = $raw.querySet; reference = $raw.baselineRef
        fixtureCount = $measurement[0].count; baseline = $raw.sourceHashes.baseline; sharedInputs = $raw.sharedDependencyHashes
        config = $raw.config; environment = $raw.environment; inherited = $Plan.environmentSha256
        executable = $Plan.commands[0].sha256; dependencyInputs = $Plan.dependencies; runner = $Plan.runner
        machine = [Environment]::MachineName
    })
    [ordered]@{ workload = $Plan.benchmark.workload; methodology = $Plan.benchmark.methodology; unit = 'ms'
        warmupCount = $raw.config.warmups; sampleCount = $stats.samples; samplesMs = @()
        medianMs = $median; p95Ms = $stats.p95Ms; maxMs = $stats.maxMs
        meanMs = [Math]::Round([double]$stats.totalMs / [double]$stats.samples, 6)
        measurementStatus = 'MEASURED'; compatibilityKey = $key
        raw = [ordered]@{ path = $path; sha256 = Get-CirnetPayloadHash -Bytes $bytes; bytes = $bytes.Length }
    }
}

Export-ModuleMember -Function Read-CirnetProductProfile, New-CirnetProductPlan, Get-CirnetProductCapabilities,
    Initialize-CirnetProductRun, Get-CirnetProductMeasurement
