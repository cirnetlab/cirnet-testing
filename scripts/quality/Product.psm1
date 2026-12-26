#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Checkpoint.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'Adapters.psm1')
Import-Module (Join-Path $PSScriptRoot 'Toolchains.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Artifacts.psm1')

$script:adapters = [ordered]@{
    'cargo-test' = @{ label = 'Cargo tests'; kind = 'test'; manifest = 'Cargo.toml' }
    'cargo-check' = @{ label = 'Cargo compile check'; kind = 'analysis'; executable = 'cargo'; manifest = 'Cargo.toml' }
    'cargo-check-benchmark' = @{ label = 'Cargo warm compile check timing'; kind = 'software-benchmark'; executable = 'cargo'; manifest = 'Cargo.toml' }
    'cargo-suite-benchmark' = @{ label = 'Cargo test workload'; kind = 'software-benchmark'; executable = 'cargo'; manifest = 'Cargo.toml' }
    'cli-startup' = @{ label = 'CLI help startup'; kind = 'software-benchmark'; executable = 'cargo'; manifest = 'Cargo.toml' }
    'clippy' = @{ label = 'Clippy'; kind = 'analysis'; manifest = 'Cargo.toml' }
    'npm-node' = @{ label = 'Node package script'; kind = 'test'; executable = 'node'; manifest = 'package.json' }
    'vitest' = @{ label = 'Vitest'; kind = 'test'; manifest = 'package.json' }
    'playwright' = @{ label = 'Playwright'; kind = 'test'; manifest = 'package.json' }
    'eslint' = @{ label = 'ESLint'; kind = 'analysis'; manifest = 'package.json' }
    'interface-unit' = @{ label = 'Interface unit tests'; kind = 'test'; executable = 'node'; manifest = 'package.json' }
    'interface-unit-benchmark' = @{ label = 'Interface unit test timing'; kind = 'software-benchmark'; executable = 'node'; manifest = 'package.json' }
    'interface-typecheck' = @{ label = 'Interface TypeScript check'; kind = 'analysis'; executable = 'node'; manifest = 'package.json' }
    'interface-typecheck-benchmark' = @{ label = 'Interface TypeScript check timing'; kind = 'software-benchmark'; executable = 'node'; manifest = 'package.json' }
    'interface-build' = @{ label = 'Interface production build'; kind = 'analysis'; executable = 'node'; manifest = 'package.json' }
    'interface-build-benchmark' = @{ label = 'Interface production build timing'; kind = 'software-benchmark'; executable = 'node'; manifest = 'package.json' }
    'interface-palette' = @{ label = 'Interface component-palette benchmark'; kind = 'software-benchmark'; executable = 'node'; manifest = 'package.json' }
}
foreach ($id in @('cargo-test', 'clippy', 'vitest', 'playwright', 'eslint')) {
    $runtime = Get-CirnetQualityAdapterRuntime $id -UseProbe:($id -ceq 'clippy')
    $script:adapters[$id].executable = $runtime.executable
    if ($runtime.entry) { $script:adapters[$id].entry = $runtime.entry }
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
    if ($profile -isnot [Collections.IDictionary] -or $profile['schemaVersion'] -notin @(1,2) -or
        $profile.Count -ne ($profile['schemaVersion'] -eq 2 ? 5 : 4) -or
        @($profile.Keys | Where-Object { $_ -cnotin @('schemaVersion', 'repository', 'revision', 'checks', 'relatedRepositories') }).Count -or
        ($profile['schemaVersion'] -eq 1 -and $profile.Contains('relatedRepositories')) -or
        ($profile['schemaVersion'] -eq 2 -and ($profile['relatedRepositories'] -isnot [array] -or $profile.relatedRepositories.Count -gt 4)) -or
        $profile['repository'] -isnot [string] -or $profile['revision'] -isnot [string] -or
        $profile['checks'] -isnot [array] -or $profile.checks.Count -lt 1 -or $profile.checks.Count -gt 128) {
        throw 'Expected a version 1 or 2 product review profile with an exact repository, revision and up to 128 checks.'
    }
    if ((Resolve-CirnetRoot -Path $profile.repository) -cne $Repository.root -or $profile.revision -cne $Revision -or
        $Revision -cnotmatch '^[a-f0-9]{40}\z') { throw 'The product review profile does not match the selected repository and exact revision.' }
    $checks = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($check in $profile.checks) {
        if ($check -isnot [Collections.IDictionary] -or
            @($check.Keys | Where-Object { $_ -cnotin @('id', 'adapter', 'selector', 'executable', 'ownerGuide', 'dependencyRoot', 'browserRoot', 'artifactRoot') }).Count -or
            $check['id'] -isnot [string] -or $check.id -cnotmatch $script:identifier -or $check.id -in @('rust-test', 'rust-benchmark', 'agent-benchmark') -or
            $check['adapter'] -isnot [string] -or $check.adapter -cnotin $script:adapters.Keys -or
            $check['selector'] -isnot [string] -or $check['executable'] -isnot [string] -or
            $check['ownerGuide'] -isnot [string] -or $check.ownerGuide -cnotmatch $script:relativePath -or
            $check.ownerGuide -cnotmatch '\.md\z' -or
            ($check.Contains('dependencyRoot') -and $check.dependencyRoot -isnot [string]) -or
            ($check.Contains('artifactRoot') -and ($check.artifactRoot -isnot [string] -or
                $check.adapter -cnotin @('interface-unit','interface-unit-benchmark'))) -or
            ($check.Contains('browserRoot') -and ($check.adapter -cne 'playwright' -or $check.browserRoot -isnot [string])) -or
            $checks.Contains($check.id)) { throw 'The product review profile contains a duplicate or unsupported check.' }
        $checks.Add($check.id, $check)
    }
    $snapshot = Get-ProductSnapshot $Repository $Revision
    $snapshot.path = $profilePath
    $snapshot.sha256 = Get-CirnetPayloadHash -Bytes $bytes
    # The reviewed checkout is pinned separately. Compare benchmark configurations across its revisions.
    $snapshot.benchmarkConfigurationSha256 = Get-ContinuityValueHash ([ordered]@{
        schemaVersion = $profile.schemaVersion; repository = $Repository.root; checks = $checks
        relatedRepositories = $profile['relatedRepositories']
    })
    $snapshot.checks = $checks
    $companions = [Collections.Generic.List[object]]::new()
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    if ($profile.schemaVersion -eq 2) {
        $rootParent = Split-Path -Parent $Repository.root
        foreach ($entry in $profile.relatedRepositories) {
            if ($entry -isnot [Collections.IDictionary] -or $entry.Count -ne 3 -or
                $entry.id -isnot [string] -or $entry.id -cnotmatch '^cirnet-[a-z0-9-]+\z' -or
                $entry.repository -isnot [string] -or $entry.revision -isnot [string] -or
                $entry.revision -cnotmatch '^[a-f0-9]{40}\z' -or !$seen.Add($entry.id)) {
                throw 'Invalid related source binding in the reviewed profile.'
            }
            $related = Get-ContinuityRepository $entry.repository
            if ((Get-CirnetRepositoryId $related) -cne $entry.id -or
                $related.root -cne (Resolve-CirnetRoot (Join-Path $rootParent $entry.id)) -or
                $related.root -ceq $Repository.root) { throw 'The related repository must match its reviewed sibling identity.' }
            $item = Get-ProductSnapshot $related $entry.revision
            $item.id = $entry.id
            $companions.Add($item)
        }
    }
    $snapshot.companions = $companions.ToArray()
    $snapshot
}

function Get-ProductSnapshot($Repository, [string]$Revision) {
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
    [ordered]@{ revision = $Revision; tree = $tree; inventory = $inventory; repository = $Repository.root
        size = $total; origin = @(Get-ContinuityLocalOrigin $Repository); inputCache = @{} }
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

function Get-CirnetVerificationExecutionRoot([string]$Repository) {
    $localBase = if ($IsWindows) { [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData) }
        elseif ($IsMacOS) { Join-Path $HOME 'Library/Application Support' }
        elseif ($IsLinux -and $env:XDG_DATA_HOME -and [IO.Path]::IsPathFullyQualified($env:XDG_DATA_HOME)) { $env:XDG_DATA_HOME }
        else { Join-Path $HOME '.local/share' }
    if (!$localBase -or ($IsWindows -and $localBase -match '^[\\/]{2}')) {
        throw 'A local application data directory is required for verification execution.'
    }
    # Windows can return noncanonical casing for its own known folder.
    if ($IsWindows -and [IO.Directory]::Exists($localBase)) {
        $localBase = (Get-Item -LiteralPath $localBase -Force).FullName
    }
    $root = Resolve-CirnetPath $localBase 'CIRNET/runtime/verification-scratch'
    if ((Test-ContinuityInside $Repository $root) -or $root -ceq $Repository) {
        throw 'Verification execution scratch must be outside Git worktrees.'
    }
    for ($parent = $root; $parent; $parent = [IO.Path]::GetDirectoryName($parent)) {
        if (Test-Path -LiteralPath (Join-Path $parent '.git')) {
            throw 'Verification execution scratch must be outside Git worktrees.'
        }
    }
    $root
}

function Copy-CirnetVerificationFile([string]$Source, [string]$Destination,
    [Threading.CancellationToken]$CancellationToken, [switch]$PreserveMode) {
    $CancellationToken.ThrowIfCancellationRequested()
    # Copy bytes without requesting destination filesystem metadata operations.
    # On older .NET Unix hosts retain the existing local File.Copy fallback
    # only for executable dependency staging, never for publishing evidence.
    $canSetUnixMode = $null -ne [IO.File].GetMethod('GetUnixFileMode', [type[]]@([string]))
    if ($PreserveMode -and !$IsWindows -and !$canSetUnixMode) {
        [IO.File]::Copy($Source, $Destination, $false)
        return
    }
    $inputFile = [IO.File]::OpenRead($Source)
    try {
        $outputFile = [IO.File]::Open($Destination, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
        try { [void]$inputFile.CopyToAsync($outputFile, 81920, $CancellationToken).GetAwaiter().GetResult() }
        finally { $outputFile.Dispose() }
    }
    finally { $inputFile.Dispose() }
    if ($PreserveMode -and !$IsWindows) {
        $mode = [IO.File]::GetUnixFileMode($Source)
        [IO.File]::SetUnixFileMode($Destination, [IO.UnixFileMode](([int]$mode) -band 511))
    }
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

# Interface's owner tests read the offline release cache as well as node_modules.
# Pin the exact archives and selection in preview, then rebase only its paths in scratch.
function Get-ProductInterfaceArtifactTree($Profile, [string]$Root) {
    $target = 'work/.artifacts'
    $root = Resolve-CirnetRoot ($Root ? $Root : (Join-Path $Profile.repository '.artifacts'))
    $lock = ConvertFrom-ContinuityJson (Read-ProductSource $Profile 'integration/contracts-artifacts.json') -UniqueProperties
    if (![IO.Directory]::Exists($root)) { throw "Interface offline artifact cache is missing at '$root'." }
    $tree = Get-ProductInputTree $root $target
    $ledger = @{}
    foreach ($file in $tree.files) { $ledger[$file[0]] = $file }
    if (!$ledger.ContainsKey('selection.json')) { throw 'Interface offline artifact cache is missing selection.json.' }
    $selectionBytes = Read-ContinuityBytes (Join-Path $root 'selection.json') 64KB
    if ((Get-CirnetPayloadHash -Bytes $selectionBytes) -cne $ledger['selection.json'][1]) { throw 'Interface artifact selection changed during preview.' }
    $selection = ConvertFrom-ContinuityJson $selectionBytes -UniqueProperties
    $keys = @('dev_npm','npm','native_crate','remote_openapi')
    if ($selection -isnot [Collections.IDictionary] -or $selection.Count -ne $keys.Count) { throw 'Invalid Interface offline artifact selection.' }
    $names = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $null = $names.Add('selection.json')
    $bindings = [ordered]@{}
    foreach ($key in $keys) {
        $entry = $lock[$key]
        $picked = $selection[$key]
        $filename = $entry['filename']
        if ($filename -isnot [string] -or $filename -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.-]{0,119}$' -or
            !$names.Add($filename) -or $picked -isnot [Collections.IDictionary] -or
            $picked['path'] -isnot [string] -or $picked['sha256'] -cnotmatch '^[a-f0-9]{64}\z' -or
            ($entry['sha256'] -and $entry['sha256'] -cne $picked.sha256)) {
            throw "Interface artifact selection does not match the reviewed $key lock."
        }
        if (!$ledger.ContainsKey($filename)) { throw "Interface offline artifact cache is missing '$filename'." }
        if ($ledger[$filename][1] -cne $picked.sha256) { throw "Interface offline artifact SHA256 mismatch for '$filename'." }
        $bindings[$key] = [ordered]@{ filename = $filename; sha256 = $picked.sha256 }
    }
    $tree.files = @($tree.files | Where-Object { $names.Contains($_[0]) })
    $tree.count = $tree.files.Count
    $tree.bytes = ($tree.files | ForEach-Object { [IO.FileInfo]::new((Join-Path $root $_[0])).Length } | Measure-Object -Sum).Sum
    $tree.sha256 = Get-ContinuityValueHash $tree.files
    $tree.interfaceSelection = $bindings
    $tree
}

# Assignment authoring uses operation IDs generated from the selected Remote OpenAPI.
# A cache can have valid hashes and still belong to a different product generation.
function Assert-ProductInterfaceOpenApi($Profile, $ArtifactTree) {
    $binding = 'src/services/api/assignmentDocuments.ts'
    if (!$Profile.inventory.ContainsKey($binding)) { return }
    $source = [Text.Encoding]::UTF8.GetString((Read-ProductSource $Profile $binding))
    $required = @([regex]::Matches($source, "callOperation\(apiClient,\s*'([A-Za-z][A-Za-z0-9]*)'") |
        ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
    if (!$required.Count) { return }

    $artifact = $ArtifactTree.interfaceSelection['remote_openapi']
    $path = Resolve-CirnetPath $ArtifactTree.path $artifact.filename
    $bytes = Read-ContinuityBytes $path 16MB
    if ((Get-CirnetPayloadHash -Bytes $bytes) -cne $artifact.sha256) {
        throw 'Interface Remote OpenAPI changed during preview.'
    }
    $openApi = ConvertFrom-ContinuityJson $bytes -UniqueProperties
    if ($openApi -isnot [Collections.IDictionary] -or $openApi['paths'] -isnot [Collections.IDictionary]) {
        throw 'The Interface cache does not contain a valid Remote OpenAPI paths object.'
    }
    $operationIds = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($methods in $openApi.paths.Values) {
        if ($methods -isnot [Collections.IDictionary]) { continue }
        foreach ($operation in $methods.Values) {
            if ($operation -is [Collections.IDictionary] -and $operation['operationId'] -is [string]) {
                $null = $operationIds.Add($operation.operationId)
            }
        }
    }
    $missing = @($required | Where-Object { !$operationIds.Contains($_) })
    if ($missing.Count) {
        throw "Incompatible Interface inputs for the selected commit: cached Remote OpenAPI '$path' is missing $($missing -join ', '). Prepare the matching Contracts SDK, native crate and Remote OpenAPI from the Interface build inputs before previewing again."
    }
}

function Get-ProductRustCommand($Profile, $Check, $Executable, $Environment) {
    $manifest = [Text.Encoding]::UTF8.GetString((Read-ProductSource $Profile 'Cargo.toml'))
    $null = Read-ProductSource $Profile 'Cargo.lock'
    $companionIds = @($Profile.companions | ForEach-Object { $_.id })
    foreach ($source in @($Profile) + @($Profile.companions)) {
        $sourceManifest = [Text.Encoding]::UTF8.GetString((Read-ProductSource $source 'Cargo.toml'))
        if ($source.inventory.ContainsKey('.cargo/config.toml') -or $source.inventory.ContainsKey('.cargo/config')) {
            throw 'This Rust check needs a separately reviewed Cargo configuration.'
        }
        foreach ($match in [regex]::Matches($sourceManifest, '(?m)\bpath\s*=\s*["'']\.\./([^"'']+)["'']')) {
            if ($match.Groups[1].Value -cnotin $companionIds) { throw "Review and pin the companion source '$($match.Groups[1].Value)'." }
        }
    }
    $selector = $Check.selector
    if ($Check.adapter -ceq 'cli-startup') {
        if ($selector -cne 'help' -or $manifest -cnotmatch '(?m)^name\s*=\s*"cirnet-cli"\s*$' -or
            !$Profile.inventory.ContainsKey('src/main.rs')) { throw 'Select the CIRNET CLI help workload.' }
        $selection = @('--bin', 'cnl')
    }
    elseif ($selector -ceq 'all') { $selection = @() }
    elseif ($selector -ceq 'lib' -and $Profile.inventory.ContainsKey('src/lib.rs')) { $selection = @('--lib') }
    elseif ($selector -cmatch $script:identifier) {
        $declared = [regex]::Matches($manifest, '(?ms)^\[\[test\]\]\s*\r?\n([^\[]+)') |
            ForEach-Object { [regex]::Match($_.Groups[1].Value, '(?m)^name\s*=\s*"([A-Za-z0-9_.-]+)"\s*$').Groups[1].Value }
        if ($selector -cnotin $declared -and !$Profile.inventory.ContainsKey("tests/$selector.rs")) {
            throw 'The reviewed Cargo test selector is absent in this revision.'
        }
        $selection = @('--test', $selector)
    }
    else { throw 'Select all targets, a library or a named Cargo integration-test target.' }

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
        $arguments = @('clippy', '--locked', '--offline', '--message-format=json') + $(if ($selector -ceq 'all') { @('--all-targets') } else { $selection })
    }
    elseif ($Check.adapter -ceq 'cli-startup') {
        $arguments = @('build', '--locked', '--offline', '--release', '--color', 'never') + $selection
    }
    elseif ($Check.adapter -cin @('cargo-check','cargo-check-benchmark')) {
        $arguments = @('check', '--locked', '--offline', '--color', 'never') + $(if ($selector -ceq 'all') { @('--all-targets') } else { $selection })
    }
    elseif ($Check.adapter -ceq 'cargo-suite-benchmark') {
        $arguments = @('test', '--locked', '--offline', '--release', '--color', 'never') + $selection + @('--', '--test-threads', '1')
    }
    else { $arguments = @('test', '--locked', '--offline', '--color', 'never') + $selection + @('--', '--test-threads', '1') }
    $dependencies = $Check['dependencyRoot']
    if (!$dependencies) { throw 'Select the Cargo home containing the existing offline registry cache and index.' }
    $cargoHome = Resolve-CirnetRoot -Path $dependencies
    $cacheKey = "cargo:$cargoHome"
    if (!$Profile.inputCache.Contains($cacheKey)) {
        $Profile.inputCache[$cacheKey] = @(foreach ($name in @('cache', 'index')) {
            Get-ProductInputTree (Resolve-CirnetPath -Root $cargoHome -Relative "registry/$name") "cargo-home/registry/$name"
        })
    }
    $cache = $Profile.inputCache[$cacheKey]
    $benchmark = if ($Check.adapter -ceq 'cli-startup') {
        [ordered]@{ workload = 'cnl --help'; methodology = 'Wall-clock process startup and help output; excludes Cargo build and warmup.'
            unit = 'ms'; warmupCount = 1; sampleCount = 20 }
    }
    if ($Check.adapter -ceq 'cargo-suite-benchmark') {
        $benchmark = [ordered]@{ workload = "Cargo release test workload ($selector)"
            methodology = 'Wall-clock complete Cargo test command with a warmed release build cache, including test runner overhead.'
            unit = 'ms'; warmupCount = 1; sampleCount = 20; measurementMode = 'timed-command' }
    }
    if ($Check.adapter -ceq 'cargo-check-benchmark') {
        $benchmark = [ordered]@{ workload = "Cargo warm compile check ($selector)"
            methodology = 'Wall-clock Cargo check with its warmed local target cache, including dependency and freshness checks.'
            unit = 'ms'; warmupCount = 1; sampleCount = 20; measurementMode = 'timed-command' }
    }
    $parser = if ($Check.adapter -cin @('cargo-check','cargo-check-benchmark','cli-startup')) { 'native-exit' }
        elseif ($Check.adapter -ceq 'cargo-suite-benchmark') { 'cargo-test' } else { $Check.adapter }
    [ordered]@{ arguments = $arguments; parser = $parser; tools = $tools; inputs = $cache
        benchmark = $benchmark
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
    if ($manifest['name'] -ceq '@cirnet/web') {
        # Interface unit harness allocations contain disposable test trees and caches.
        $Environment.CIRNET_ARTIFACTS_DIR = if ($Check.adapter -cin @('interface-unit','interface-unit-benchmark')) {
            '<run-directory>/temp/interface-test-artifacts'
        } else { '<run-directory>/artifacts' }
        $Environment.CIRNET_ARTIFACTS_CONTEXT = ConvertTo-Json -Compress -InputObject ([ordered]@{
            version = 1; owner = "git:$($Profile.repository)"; roots = @($Profile.repository)
        })
        # Artifact discovery strips command-scope Git configuration overrides.
        # Use a per-run global config for the reviewed checkout instead.
        $Environment.GIT_CONFIG_GLOBAL = '<run-directory>/home/.gitconfig'
    }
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
    elseif ($Check.adapter -cin @('interface-unit', 'interface-unit-benchmark', 'interface-palette', 'interface-typecheck', 'interface-typecheck-benchmark', 'interface-build', 'interface-build-benchmark')) {
        if ($manifest['name'] -cne '@cirnet/web') { throw 'Select the CIRNET Interface product.' }
        if ($Check.adapter -cin @('interface-unit','interface-unit-benchmark')) {
            $entry = 'scripts/test.mjs'
            $selector = $Check.selector
            if (!$Profile.inventory.ContainsKey($entry)) { throw 'The committed Interface test harness is unavailable.' }
            $selected = @($Profile.inventory.Keys | Where-Object {
                $_ -cmatch '^(tests/.+\.test\.ts|scripts/.+\.test\.mjs)\z' -and
                ($selector -ceq 'all' -or $_ -ceq $selector -or $_.StartsWith("$selector/", [StringComparison]::Ordinal))
            } | Sort-Object)
            if (!$selected.Count -or ($selector -cne 'all' -and $selector -cnotmatch $script:relativePath)) {
                throw 'Select existing committed Interface tests.'
            }
            $arguments = @($entry)
            if ($selector -ceq 'all') { $arguments += '--all-script-tests' }
            else { $arguments += $selected }
            $parser = 'interface-owner-test'
            if ($Check.adapter -ceq 'interface-unit-benchmark') {
                $benchmark = [ordered]@{ workload = "Interface unit test harness ($selector)"
                    methodology = 'Wall-clock owner test harness including transpilation and test execution; excludes one warmup.'
                    unit = 'ms'; warmupCount = 1; sampleCount = 20; measurementMode = 'timed-command' }
            }
        }
        elseif ($Check.adapter -cin @('interface-typecheck','interface-typecheck-benchmark')) {
            $entry = 'node_modules/vue-tsc/bin/vue-tsc.js'
            if ($Check.selector -cnotin @('tsconfig.json','tsconfig.tests.json','tsconfig.e2e.json') -or
                !$Profile.inventory.ContainsKey($Check.selector)) { throw 'Select a committed Interface TypeScript configuration.' }
            $arguments = @($entry,'--noEmit','-p',$Check.selector)
            $parser = 'native-exit'
            if ($Check.adapter -ceq 'interface-typecheck-benchmark') {
                $benchmark = [ordered]@{ workload = "Interface TypeScript checking ($($Check.selector))"
                    methodology = 'Wall-clock vue-tsc type checking without emitting build files; excludes one warmup.'
                    unit = 'ms'; warmupCount = 1; sampleCount = 20; measurementMode = 'timed-command' }
            }
        }
        elseif ($Check.adapter -cin @('interface-build','interface-build-benchmark')) {
            if ($Check.selector -cne 'production' -or !$Profile.inventory.ContainsKey('vite.config.ts')) {
                throw 'Select the reviewed Interface production build.'
            }
            $entry = 'node_modules/vite/bin/vite.js'
            $arguments = @($entry,'build','--outDir','<run-directory>/artifacts/dist')
            $parser = 'native-exit'
            if ($Check.adapter -ceq 'interface-build-benchmark') {
                $benchmark = [ordered]@{ workload = 'Interface production Vite build'
                    methodology = 'Wall-clock Vite production build, including bundling, transforms and output writing; excludes one warmup.'
                    unit = 'ms'; warmupCount = 1; sampleCount = 20; measurementMode = 'timed-command' }
            }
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
    if ($Check.adapter -cin @('interface-unit','interface-unit-benchmark') -and
        $Profile.inventory.ContainsKey('integration/contracts-artifacts.json')) {
        $artifactRoot = $Check['artifactRoot']
        $cacheKey = "interface-offline-artifacts:$artifactRoot"
        if (!$Profile.inputCache.Contains($cacheKey)) {
            $Profile.inputCache[$cacheKey] = Get-ProductInterfaceArtifactTree $Profile $artifactRoot
        }
        $artifactTree = $Profile.inputCache[$cacheKey]
        if ($Check.selector -ceq 'all' -or $Check.selector -ceq 'tests' -or $Check.selector.StartsWith('tests/', [StringComparison]::Ordinal)) {
            $validationKey = "$cacheKey/validated"
            if (!$Profile.inputCache.Contains($validationKey)) {
                Assert-ProductInterfaceOpenApi $Profile $artifactTree
                $Profile.inputCache[$validationKey] = $true
            }
        }
        $inputs += $artifactTree
    }
    [ordered]@{ arguments = $arguments; parser = $parser; tools = @(); inputs = $inputs; effects = $effects; benchmark = $benchmark }
}

function Get-CirnetProductTool($Check) {
    $script:adapters[$Check.adapter].executable
}

function New-CirnetProductPlan($Profile, $Check, $Environment, [string]$Storage, $Toolchains = $null) {
    $adapter = $script:adapters[$Check.adapter]
    $executable = Get-ProductExecutable $Check.executable $adapter.executable
    if ($Toolchains) {
        Assert-ToolchainsTool $Toolchains $adapter.executable $executable.sha256
        $executable = Get-ProductExecutable (Get-ToolchainsExecutable $Toolchains $adapter.executable) $adapter.executable
    }
    $null = Read-ProductSource $Profile $Check.ownerGuide
    $manifest = Read-ProductSource $Profile $adapter.manifest
    $executionRoot = Get-CirnetVerificationExecutionRoot $Profile.repository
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
    $operation = if ($Check.adapter -cin @('cargo-test', 'clippy', 'cli-startup', 'cargo-check', 'cargo-check-benchmark', 'cargo-suite-benchmark')) {
        foreach ($root in @($Storage, $executionRoot)) {
            for ($parent = $root; $parent; $parent = [IO.Path]::GetDirectoryName($parent)) {
                foreach ($configuration in @('.cargo/config', '.cargo/config.toml')) {
                    if (Test-Path -LiteralPath (Join-Path $parent $configuration)) {
                        throw 'Cargo would inherit a configuration from outside the reviewed snapshot.'
                    }
                }
            }
        }
        Get-ProductRustCommand $Profile $Check $executable $Environment
    }
    else {
        foreach ($root in @($Storage, $executionRoot)) {
            for ($parent = $root; $parent; $parent = [IO.Path]::GetDirectoryName($parent)) {
                if (Test-Path -LiteralPath (Join-Path $parent 'node_modules')) {
                    throw 'Node would resolve dependencies from an ancestor of verification storage or execution scratch.'
                }
            }
        }
        Get-ProductWebCommand $Profile $Check $Environment
    }
    if ($Toolchains -and $Environment['RUSTC']) {
        $usedRust = @($operation.tools | Where-Object { [IO.Path]::GetFileNameWithoutExtension($_.path) -ceq 'rustc' })
        if ($usedRust.Count -eq 1) { Assert-ToolchainsTool $Toolchains 'rustc' $usedRust[0].sha256 }
    }
    $inputs = @(foreach ($inputTree in $operation.inputs) {
        [ordered]@{ path = $inputTree.path; sha256 = $inputTree.sha256; target = $inputTree.target; count = $inputTree.count }
    })
    $git = (Get-Command git -CommandType Application | Select-Object -First 1).Path
    $plan = [ordered]@{
        checkId = $Check.id; kind = $adapter.kind; repository = $Profile.repository; revision = $Profile.revision
        sourceMode = 'product-committed-source'; workingDirectory = '<run-directory>/work'; storageRoot = $Storage
        executionRoot = $executionRoot
        profile = [ordered]@{ path = $Profile.path; sha256 = $Profile.sha256 }
        source = [ordered]@{ origin = $Profile.origin; tree = $Profile.tree; files = $Profile.inventory.Count; size = $Profile.size
            ownerGuide = $Check.ownerGuide; ownerGuideObject = $Profile.inventory[$Check.ownerGuide].gitObject
            manifest = $adapter.manifest; manifestSha256 = Get-CirnetPayloadHash -Bytes $manifest
            related = @(foreach ($related in $Profile.companions) {
                [ordered]@{ id = $related.id; repository = $related.repository; revision = $related.revision
                    tree = $related.tree; origin = $related.origin; files = $related.inventory.Count }
            })
        }
        toolchain = @($operation.tools); dependencies = $inputs
        commands = @([ordered]@{ id = $Check.adapter; executable = $executable.path; sha256 = $executable.sha256
            arguments = $operation.arguments; repetitions = 1; timeoutSeconds = ($Check.adapter -cin @('cargo-test', 'clippy', 'cli-startup', 'cargo-check', 'cargo-check-benchmark', 'cargo-suite-benchmark') ? 900 : 180)
        })
        prerequisites = $script:prerequisites
        scope = $operation.effects + ' The runner stages tracked source and dependency bytes in local execution scratch. Logs and evidence are published to Storage. Process containment is not a file-system or network sandbox.'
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
    if ($Check.adapter -ceq 'cli-startup') {
        $binary = $IsWindows ? 'cnl.exe' : 'cnl'
        $plan.commands += [ordered]@{ id = 'measure-cli-help'; executable = "<run-directory>/cargo-target/release/$binary"
            sha256 = $null; arguments = @('--help'); repetitions = $plan.benchmark.warmupCount + $plan.benchmark.sampleCount
            timeoutSeconds = 10 }
    }
    if ($plan.benchmark -and $plan.benchmark['measurementMode'] -ceq 'timed-command') {
        $plan.commands[0].repetitions = $plan.benchmark.warmupCount + $plan.benchmark.sampleCount
    }
    if ($plan.benchmark) { $plan.profile.benchmarkConfigurationSha256 = $Profile.benchmarkConfigurationSha256 }
    if ($Toolchains) { $plan.resolvedToolchains = $Toolchains }
    $plan.fingerprint = Get-ContinuityValueHash $plan
    [ordered]@{ plan = $plan; inputs = $operation.inputs; inventory = $Profile.inventory
        companions = $Profile.companions; environment = $Environment }
}

function Get-CirnetProductCapabilities($Profile, [string]$Storage, [scriptblock]$EnvironmentFactory, $Toolchains = $null) {
    foreach ($check in $Profile.checks.Values) {
        $adapter = $script:adapters[$check.adapter]
        try {
            $null = New-CirnetProductPlan $Profile $check (& $EnvironmentFactory $Profile.repository) $Storage $Toolchains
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
    $sources = @(@{ plan = $plan; inventory = $Selected.inventory; target = $work })
    foreach ($companion in $Selected.companions) {
        $target = Resolve-CirnetPath -Root $Directory -Relative $companion.id
        if ([IO.Directory]::Exists($target)) { throw 'Related repository staging overlaps another directory.' }
        $sources += @{ plan = @{ repository = $companion.repository }; inventory = $companion.inventory; target = $target }
    }
    foreach ($source in $sources) {
        $names = [Collections.Generic.List[string]]::new()
        $size = 0L
        foreach ($entry in $source.inventory.GetEnumerator()) {
            if ($names.Count -and $size + $entry.Value.size -gt 32MB) {
                Write-ProductSourceBatch $source $source.target $names.ToArray() $CancellationToken
                $names.Clear()
                $size = 0L
            }
            $names.Add($entry.Key)
            $size += $entry.Value.size
        }
        if ($names.Count) { Write-ProductSourceBatch $source $source.target $names.ToArray() $CancellationToken }
    }

    foreach ($name in @('temp', 'home', 'artifacts')) {
        [void][IO.Directory]::CreateDirectory((Resolve-CirnetPath -Root $Directory -Relative $name))
    }
    if ($Selected.environment['CIRNET_ARTIFACTS_DIR'] -ceq '<run-directory>/temp/interface-test-artifacts') {
        [void][IO.Directory]::CreateDirectory((Resolve-CirnetPath $Directory 'temp/interface-test-artifacts'))
    }
    if ($Selected.environment['GIT_CONFIG_GLOBAL']) {
        $config = Resolve-CirnetPath -Root $Directory -Relative 'home/.gitconfig'
        $gitRoot = if ($IsWindows) { $plan.repository.Replace('\', '/') } else { $plan.repository }
        $null = Invoke-ContinuityGit $work @('config', '--file', $config, '--add', 'safe.directory', $gitRoot)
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
            Copy-CirnetVerificationFile $source $target $CancellationToken -PreserveMode
            $stream = [IO.File]::OpenRead($target)
            try { $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($stream)).ToLowerInvariant() }
            finally { $stream.Dispose() }
            if ($digest -cne $file[1]) { throw 'A reviewed dependency changed after product preview.' }
            # Network storage can discard executable bits on npm's esbuild launcher and native binary.
            # Restore only the known executable paths in the verified local dependency copy.
            if (!$IsWindows -and $tree.target -ceq 'work/node_modules' -and
                $file[0] -cmatch '(?:^|/node_modules/)(?:@esbuild/[^/]+|esbuild)/bin/esbuild\z') {
                if ($null -ne [IO.File].GetMethod('GetUnixFileMode', [type[]]@([string]))) {
                    $mode = [IO.File]::GetUnixFileMode($target)
                    [IO.File]::SetUnixFileMode($target, ($mode -bor [IO.UnixFileMode]::UserExecute))
                }
                else {
                    & chmod u+x $target
                    if ($LASTEXITCODE -ne 0) { throw 'Could not restore execute permission for the staged esbuild tool.' }
                }
            }
        }
        if ($tree.Contains('interfaceSelection')) {
            $localSelection = [ordered]@{}
            foreach ($binding in $tree.interfaceSelection.GetEnumerator()) {
                $localSelection[$binding.Key] = [ordered]@{
                    path = Resolve-CirnetPath $targetRoot $binding.Value.filename
                    sha256 = $binding.Value.sha256
                }
            }
            [IO.File]::WriteAllText((Join-Path $targetRoot 'selection.json'),
                ((ConvertTo-Json -InputObject $localSelection -Depth 6 -Compress) + [char]10),
                [Text.UTF8Encoding]::new($false))
        }
    }
    foreach ($tool in $plan.toolchain + $plan.commands) {
        if ($tool['id'] -ceq 'measure-cli-help' -and !$tool['sha256']) { continue }
        $path = $tool['path'] ?? $tool['executable']
        if ((Get-CirnetHash -Path $path) -cne $tool.sha256) { throw 'A selected executable changed after authorization.' }
    }
}

function Get-InterfacePaletteSeries($Raw) {
    $series = [Collections.Generic.List[object]]::new()
    function Add-Series([string]$Title, [string]$TitleVi, [string]$Unit, $Rows, [scriptblock]$Label, [scriptblock]$Value) {
        $labels = [Collections.Generic.List[string]]::new()
        $values = [Collections.Generic.List[double]]::new()
        foreach ($row in @($Rows | Select-Object -First 100)) {
            try { $number = & $Value $row; $name = [string](& $Label $row) } catch { continue }
            if ($null -eq $number -or $number -is [string] -or $number -is [bool] -or !$name) { continue }
            try { $number = [double]$number } catch { continue }
            if (![double]::IsFinite($number) -or $number -lt 0) { continue }
            $labels.Add($name.Substring(0, [Math]::Min(120, $name.Length)))
            $values.Add($number)
        }
        if ($values.Count) { $series.Add([ordered]@{ title = $Title; titleVi = $TitleVi; unit = $Unit; labels = $labels.ToArray(); values = $values.ToArray() }) }
    }
    $search = $Raw['search']
    Add-Series 'Indexed batch p50 by catalog size' 'p50 tìm kiếm theo kích thước danh mục' 'ms' $search { param($r) $r['count'] } { param($r) $r['current']['batch']['p50Ms'] }
    Add-Series 'Indexed batch p95 by catalog size' 'p95 tìm kiếm theo kích thước danh mục' 'ms' $search { param($r) $r['count'] } { param($r) $r['current']['batch']['p95Ms'] }
    Add-Series 'Baseline batch p50 by catalog size' 'p50 tìm kiếm bản chuẩn theo danh mục' 'ms' $search { param($r) $r['count'] } { param($r) $r['baseline']['batch']['p50Ms'] }
    Add-Series 'Index construction p50' 'p50 tạo chỉ mục' 'ms' $search { param($r) $r['count'] } { param($r) $r['indexConstruction']['p50Ms'] }
    Add-Series 'Search median speedup' 'Tốc độ tìm kiếm tăng' '×' $search { param($r) $r['count'] } { param($r) $r['batchMedianSpeedup'] }
    $logic = @($search | Where-Object { $_['fixture'] -ceq 'current Logic menu' } | Select-Object -First 1)
    if ($logic.Count -and $logic[0]['current']) {
        $queries = $logic[0]['current']['queries']
        Add-Series 'Individual query p50' 'p50 từng truy vấn' 'ms' $queries { param($r) if ($r['query']) { $r['query'] } else { '(empty)' } } { param($r) $r['p50Ms'] }
        Add-Series 'Individual query p95' 'p95 từng truy vấn' 'ms' $queries { param($r) if ($r['query']) { $r['query'] } else { '(empty)' } } { param($r) $r['p95Ms'] }
        Add-Series 'Individual query matches' 'Số kết quả từng truy vấn' '' $queries { param($r) if ($r['query']) { $r['query'] } else { '(empty)' } } { param($r) $r['matches'] }
    }
    $thumbnails = $Raw['thumbnails']
    if ($thumbnails) {
        $cold = $thumbnails['cold']
        Add-Series 'Thumbnail acquisition p50 (CPU)' 'p50 nhận thumbnail (CPU)' 'ms' $cold { param($r) $r['label'] } { param($r) $r['acquisition']['p50Ms'] }
        Add-Series 'First thumbnail boundary p95 (CPU)' 'p95 thumbnail đầu tiên (CPU)' 'ms' $cold { param($r) $r['label'] } { param($r) $r['firstCaptureBoundary']['p95Ms'] }
        Add-Series 'All thumbnails ready p50 (CPU)' 'p50 mọi thumbnail sẵn sàng (CPU)' 'ms' $cold { param($r) $r['label'] } { param($r) $r['allReady']['p50Ms'] }
        Add-Series 'All thumbnails ready p95 (CPU)' 'p95 mọi thumbnail sẵn sàng (CPU)' 'ms' $cold { param($r) $r['label'] } { param($r) $r['allReady']['p95Ms'] }
        Add-Series 'Cached thumbnail revisit p50' 'p50 mở lại thumbnail đã cache' 'ms' $cold { param($r) $r['label'] } { param($r) $r['revisit']['p50Ms'] }
        $models = $thumbnails['models']
        if ($models) {
            $phases = @('construction', 'cameraFraming', 'disposal') | ForEach-Object { @{ label = $_; stats = $models[$_] } }
            Add-Series 'Model phases p50 (CPU)' 'p50 các pha mô hình (CPU)' 'ms' $phases { param($r) $r.label } { param($r) $r.stats['p50Ms'] }
            Add-Series 'Model phases p95 (CPU)' 'p95 các pha mô hình (CPU)' 'ms' $phases { param($r) $r.label } { param($r) $r.stats['p95Ms'] }
            if ($models['resources']) {
                $resources = $models['resources'].GetEnumerator() | ForEach-Object { @{ name = $_.Key; count = $_.Value } }
                Add-Series 'Model resources created/disposed' 'Tài nguyên mô hình tạo/giải phóng' '' $resources { param($r) $r.name } { param($r) $r.count }
            }
        }
        $lifecycle = $thumbnails['lifecycle']
        Add-Series 'Thumbnail lifecycle captures' 'Số thumbnail theo vòng đời' '' $lifecycle { param($r) $r['implementation'] + ' / ' + $r['mode'] } { param($r) $r['captures'] }
        Add-Series 'Thumbnail lifecycle renderer attempts' 'Số lần gọi renderer theo vòng đời' '' $lifecycle { param($r) $r['implementation'] + ' / ' + $r['mode'] } { param($r) $r['rendererAttempts'] }
    }
    $series.ToArray()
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
        totalMs = [double]$stats.totalMs
        throughput = if ([double]$stats.totalMs -gt 0) { [Math]::Round(1000.0 * [double]$stats.samples / [double]$stats.totalMs, 6) }
        throughputUnit = 'query batches/s'
        measurementStatus = 'MEASURED'; compatibilityKey = $key
        ownerSeries = @(Get-InterfacePaletteSeries $raw)
        raw = [ordered]@{ path = $path; sha256 = Get-CirnetPayloadHash -Bytes $bytes; bytes = $bytes.Length }
    }
}

function New-CirnetSoftwareProfile($Repository, [string]$Revision) {
    $id = Get-CirnetRepositoryId $Repository
    if ($id -cnotin @('cirnet-cli','cirnet-interface','cirnet-contracts','cirnet-remote','cirnet-database')) {
        throw 'This software profile generator supports CLI, Interface, Contracts, Remote and Database.'
    }
    $source = Get-ProductSnapshot $Repository $Revision
    $names = @($source.inventory.Keys | Sort-Object)
    $guide = if ($source.inventory.ContainsKey('docs/en/contributing/verification.md')) {
        'docs/en/contributing/verification.md'
    } else { 'README.md' }
    $checks = [Collections.Generic.List[object]]::new()
    $related = [Collections.Generic.List[object]]::new()
    $suffix = $IsWindows ? '.exe' : ''
    if ($source.inventory.ContainsKey('Cargo.toml')) {
        # Resolve an already installed direct toolchain, without invoking rustup or acquiring dependencies.
        $channel = 'stable'
        if ($source.inventory.ContainsKey('rust-toolchain.toml')) {
            $toolchainText = [Text.Encoding]::UTF8.GetString((Read-ProductSource $source 'rust-toolchain.toml'))
            $match = [regex]::Match($toolchainText,'(?m)^channel\s*=\s*"([^"]+)"')
            if ($match.Success) { $channel = $match.Groups[1].Value }
        }
        $rustupHome = $env:RUSTUP_HOME
        if (!$rustupHome) { $rustupHome = Join-Path $HOME '.rustup' }
        $toolchains = Join-Path $rustupHome 'toolchains'
        $toolchain = @(Get-ChildItem -LiteralPath $toolchains -Directory -ErrorAction SilentlyContinue |
            Where-Object { $_.Name.StartsWith("$channel-", [StringComparison]::Ordinal) } |
            Sort-Object Name | Select-Object -First 1)
        $cargo = if ($toolchain.Count) { Join-Path $toolchain[0].FullName "bin/cargo$suffix" } else { '' }
        $clippy = if ($toolchain.Count) { Join-Path $toolchain[0].FullName "bin/cargo-clippy$suffix" } else { '' }
        $dependency = $env:CARGO_HOME
        if (!$dependency) { $dependency = Join-Path $HOME '.cargo' }
        $targets = @('all')
        if ($source.inventory.ContainsKey('src/lib.rs')) { $targets += 'lib' }
        $targets += @($names | Where-Object { $_ -cmatch '^tests/[A-Za-z0-9_.-]+\.rs\z' } |
            ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_) })
        foreach ($target in $targets | Select-Object -Unique) {
            $checks.Add([ordered]@{ id = "cargo-test:$target"; adapter = 'cargo-test'; selector = $target
                executable = $cargo; ownerGuide = $guide; dependencyRoot = $dependency })
            $checks.Add([ordered]@{ id = "cargo-benchmark:$target"; adapter = 'cargo-suite-benchmark'; selector = $target
                executable = $cargo; ownerGuide = $guide; dependencyRoot = $dependency })
        }
        $checks.Add([ordered]@{ id = 'cargo-check:all'; adapter = 'cargo-check'; selector = 'all'
            executable = $cargo; ownerGuide = $guide; dependencyRoot = $dependency })
        $checks.Add([ordered]@{ id = 'cargo-check-benchmark:all'; adapter = 'cargo-check-benchmark'; selector = 'all'
            executable = $cargo; ownerGuide = $guide; dependencyRoot = $dependency })
        $checks.Add([ordered]@{ id = 'clippy:all'; adapter = 'clippy'; selector = 'all'
            executable = $clippy; ownerGuide = $guide; dependencyRoot = $dependency })
        if ($id -ceq 'cirnet-cli') {
            $checks.Add([ordered]@{ id = 'cli-help-startup'; adapter = 'cli-startup'; selector = 'help'
                executable = $cargo; ownerGuide = $guide; dependencyRoot = $dependency })
        }
        if ($id -ceq 'cirnet-remote') {
            foreach ($name in @('cirnet-contracts','cirnet-database')) {
                $checkout = Get-ContinuityRepository (Join-Path (Split-Path -Parent $Repository.root) $name)
                if ((Get-CirnetRepositoryId $checkout) -cne $name) { throw "Review the sibling checkout '$name'." }
                $commit = (Invoke-ContinuityGit $checkout.root @('rev-parse','--verify','HEAD^{commit}')).Text.Trim()
                $related.Add([ordered]@{ id = $name; repository = $checkout.root; revision = $commit })
            }
        }
    }
    else {
        $nodeCommand = Get-Command "node$suffix" -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        $node = if ($nodeCommand) { $nodeCommand.Source } else { '' }
        $dependency = Join-Path $Repository.root 'node_modules'
        $browser = if ($env:PLAYWRIGHT_BROWSERS_PATH -and $env:PLAYWRIGHT_BROWSERS_PATH -ne '0') {
            $env:PLAYWRIGHT_BROWSERS_PATH
        } elseif ($IsWindows) { Join-Path $env:LOCALAPPDATA 'ms-playwright' }
        else { Join-Path $HOME '.cache/ms-playwright' }
        $groups = @('all','scripts') + @($names | Where-Object { $_ -cmatch '^tests/[^/]+/.+\.test\.ts\z' } |
            ForEach-Object { ($_ -split '/')[0..1] -join '/' } | Select-Object -Unique)
        foreach ($group in $groups) {
            $checks.Add([ordered]@{ id = "interface-unit:$($group.Replace('/','-'))"; adapter = 'interface-unit'; selector = $group
                executable = $node; ownerGuide = $guide; dependencyRoot = $dependency })
            $checks.Add([ordered]@{ id = "interface-unit-benchmark:$($group.Replace('/','-'))"; adapter = 'interface-unit-benchmark'; selector = $group
                executable = $node; ownerGuide = $guide; dependencyRoot = $dependency })
        }
        foreach ($config in @('tsconfig.json','tsconfig.tests.json','tsconfig.e2e.json')) {
            if ($source.inventory.ContainsKey($config)) {
                $checks.Add([ordered]@{ id = "typecheck:$config"; adapter = 'interface-typecheck'; selector = $config
                    executable = $node; ownerGuide = $guide; dependencyRoot = $dependency })
                $checks.Add([ordered]@{ id = "typecheck-benchmark:$config"; adapter = 'interface-typecheck-benchmark'; selector = $config
                    executable = $node; ownerGuide = $guide; dependencyRoot = $dependency })
            }
        }
        foreach ($name in @('check:boundaries','check:contracts')) {
            $checks.Add([ordered]@{ id = "node:$name"; adapter = 'npm-node'; selector = $name
                executable = $node; ownerGuide = $guide; dependencyRoot = $dependency })
        }
        foreach ($group in @($names | Where-Object { $_ -cmatch '^e2e/[^/]+/.+\.spec\.ts\z' } |
            ForEach-Object { ($_ -split '/')[0..1] -join '/' } | Select-Object -Unique)) {
            $checks.Add([ordered]@{ id = "e2e:$($group.Replace('/','-'))"; adapter = 'playwright'; selector = $group
                executable = $node; ownerGuide = $guide; dependencyRoot = $dependency; browserRoot = $browser })
        }
        foreach ($adapter in @('interface-build','interface-build-benchmark','interface-palette')) {
            $selector = if ($adapter -ceq 'interface-palette') { 'component-palette' } else { 'production' }
            $checks.Add([ordered]@{ id = $adapter; adapter = $adapter; selector = $selector
                executable = $node; ownerGuide = $guide; dependencyRoot = $dependency })
        }
    }
    $workspace = Get-CirnetArtifactWorkspace -Repository $Repository -Purpose 'software-profiles' -Create
    $directory = Resolve-CirnetPath $workspace.directory 'profiles'
    [void][IO.Directory]::CreateDirectory($directory)
    $path = Resolve-CirnetPath $directory "$id-$($Revision.Substring(0,12))-$([guid]::NewGuid().ToString('N')).json"
    $draft = [ordered]@{ schemaVersion = 2; repository = $Repository.root; revision = $Revision
        checks = $checks.ToArray(); relatedRepositories = $related.ToArray() }
    Write-ContinuityNewFile $path ([Text.Encoding]::UTF8.GetBytes((ConvertTo-Json $draft -Depth 8)))
    @{ path = $path; checks = $checks.Count; relatedRepositories = $related.ToArray() }
}

Export-ModuleMember -Function Get-CirnetProductTool, Get-CirnetVerificationExecutionRoot, Copy-CirnetVerificationFile,
    New-CirnetSoftwareProfile, Read-CirnetProductProfile, New-CirnetProductPlan, Get-CirnetProductCapabilities,
    Initialize-CirnetProductRun, Get-CirnetProductMeasurement
