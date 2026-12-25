#requires -Version 7.2
[CmdletBinding(DefaultParameterSetName = 'Launch')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Build')][switch]$Build,
    [Parameter(ParameterSetName = 'Build')][string]$QtRoot = $env:CIRNET_DASHBOARD_QT_ROOT,
    [Parameter(ParameterSetName = 'Build')][switch]$ManagedTools,
    [Parameter(Mandatory, ParameterSetName = 'Check')][switch]$Check
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if (!$IsWindows) { throw 'The repository Dashboard launcher requires Windows.' }

Import-Module (Join-Path $PSScriptRoot 'scripts/shared/Bundle.psm1')
# A PowerShell session can retain the exports from before a checkout update.
Import-Module (Join-Path $PSScriptRoot 'scripts/continuity/Repository.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'scripts/continuity/Artifacts.psm1') -Force

function Get-DashboardSourceFingerprint($Repository) {
    $paths = Get-GitRecords (Invoke-ContinuityGit $Repository.root @('ls-files', '--cached', '--others',
        '--exclude-standard', '-z', '--', 'desktop', 'management/task-engine-poc'))
    $inputs = [ordered]@{}
    foreach ($path in ($paths | Sort-Object -CaseSensitive -Unique)) {
        if ($path -cmatch '^(desktop/tests|management/task-engine-poc/tests)/') { continue }
        $file = Resolve-CirnetPath $Repository.root $path
        # Staging a deletion must not change the identity of an already absent source file.
        if ([IO.File]::Exists($file)) { $inputs[$path] = Get-CirnetHash $file }
    }
    Get-ContinuityValueHash $inputs
}

function Get-DashboardRuntimeFiles([string]$Directory) {
    $required = @('cirnet-dashboard.exe', 'cirnet-task.exe', 'Qt6Core.dll', 'Qt6Gui.dll',
        'Qt6Widgets.dll', 'platforms/qwindows.dll')
    foreach ($name in $required) {
        if (![IO.File]::Exists((Resolve-CirnetPath $Directory $name))) {
            throw "Dashboard dependency missing: $name. Run ./Start-Dashboard.ps1 -Build."
        }
    }
    $files = [ordered]@{}
    foreach ($entry in (Get-ChildItem -LiteralPath $Directory -Recurse -Force | Sort-Object FullName -CaseSensitive)) {
        if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) {
            throw "Dashboard runtime must contain only local files and directories: $($entry.Name)."
        }
        if (!$entry.PSIsContainer) {
            $relative = [IO.Path]::GetRelativePath($Directory, $entry.FullName).Replace('\', '/')
            $files[$relative] = Get-CirnetHash $entry.FullName
        }
    }
    $files
}

function Set-DashboardCompilerPath([string]$Cache, [string]$OriginalPath) {
    if (![IO.File]::Exists($Cache)) { return }
    $entry = Select-String -LiteralPath $Cache -Pattern '^CMAKE_CXX_COMPILER:[^=]+=(.+)$' | Select-Object -First 1
    if (!$entry) { return }
    $compiler = $entry.Matches[0].Groups[1].Value
    if (![IO.Path]::IsPathFullyQualified($compiler)) { return }
    if (![IO.File]::Exists($compiler)) {
        throw "The cached Dashboard compiler is missing at '$compiler'. Restore the toolchain or select a separate compatible artifact session."
    }

    # The compiler's child tools may load DLLs from its bin directory through PATH.
    $directory = [IO.Path]::GetDirectoryName($compiler)
    $env:Path = if ($OriginalPath) { "$directory$([IO.Path]::PathSeparator)$OriginalPath" } else { $directory }
}

function Invoke-DashboardBuild($Repository, $Workspace, [string]$Receipt, [string]$Revision, [string]$Source, $Tools) {
    $Output = $Workspace.directory
    $lockPath = Resolve-CirnetPath $Output 'build.lock'
    try { $lock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None') }
    catch [IO.IOException] { throw 'A Dashboard build is already using this output directory.' }
    try {
        $cmake = if ($Tools) { Get-ToolchainsExecutable $Tools 'cmake' } else { (Get-Command cmake -CommandType Application -ErrorAction Stop | Select-Object -First 1).Path }
        $cargo = if ($Tools) { Get-ToolchainsExecutable $Tools 'cargo' } else { (Get-Command cargo -CommandType Application -ErrorAction Stop | Select-Object -First 1).Path }
        $qtBuild = Resolve-CirnetPath $Output ($Tools ? 'qt-managed' : 'qt')
        $coreBuild = Resolve-CirnetPath $Output 'core'
        $cache = Resolve-CirnetPath $qtBuild 'CMakeCache.txt'
        foreach ($path in @($qtBuild, $coreBuild)) { Assert-CirnetStoragePath $Repository $path }
        $log = Resolve-CirnetPath $Workspace.paths.logs "dashboard-$([guid]::NewGuid().ToString('N')).log"
        $environment = $Workspace.environment
        $environment.CARGO_TARGET_DIR = $environment.CARGO_BUILD_BUILD_DIR = $coreBuild
        if ($Tools) {
            foreach ($name in $Tools.variables.Keys) {
                $value = $Tools.variables[$name]
                # MSVC cannot find standard headers through verbatim drive paths in INCLUDE.
                # Normalize only the process environment, keeping the resolved receipt intact.
                if ($name -in 'INCLUDE','LIB','LIBPATH') {
                    $entries = foreach ($entry in $value.Split([IO.Path]::PathSeparator)) {
                        ConvertFrom-ToolchainsLocalPath $entry
                    }
                    $value = $entries -join [IO.Path]::PathSeparator
                } elseif ($name -in 'VCINSTALLDIR','VCToolsInstallDir','WindowsSdkDir','QTDIR','Qt6_DIR','RUSTC') {
                    $value = ConvertFrom-ToolchainsLocalPath $value
                }
                $environment[$name] = $value
            }
            foreach ($name in 'RUSTC_WRAPPER','RUSTC_WORKSPACE_WRAPPER','CARGO_BUILD_RUSTC','CARGO_BUILD_RUSTC_WRAPPER','CARGO_BUILD_RUSTC_WORKSPACE_WRAPPER') { $environment[$name] = $null }
            $environment.CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_LINKER = Get-ToolchainsExecutable $Tools 'msvc-link'
        }
        $previousEnvironment = @{ Path = [Environment]::GetEnvironmentVariable('Path') }
        foreach ($name in $environment.Keys) {
            $previousEnvironment[$name] = [Environment]::GetEnvironmentVariable($name)
            [Environment]::SetEnvironmentVariable($name, $environment[$name] ?? [NullString]::Value)
        }
        $cmakeArgs = @('-S', (Join-Path $Repository.root 'desktop'), '-B', $qtBuild, '-DBUILD_TESTING=OFF',
            '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY=$qtBuild/bin",
            "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE=$qtBuild/bin")
        if ($Tools) {
            $managedQt = ConvertFrom-ToolchainsLocalPath $Tools.variables['QTDIR']
            if ($QtRoot -and (Resolve-CirnetRoot $QtRoot) -ine $managedQt) { throw 'QtRoot conflicts with the resolved Qt kit.' }
            $QtRoot = $managedQt
            $compiler = Get-ToolchainsExecutable $Tools 'msvc'
            $make = Get-ToolchainsExecutable $Tools 'msvc-nmake'
            $rc = Get-ToolchainsExecutable $Tools 'windows-sdk'
            $cmakeArgs += @('-G', 'NMake Makefiles',
                "-DCMAKE_CXX_COMPILER:FILEPATH=$($compiler.Replace('\','/'))",
                "-DCMAKE_MAKE_PROGRAM:FILEPATH=$($make.Replace('\','/'))",
                "-DCMAKE_RC_COMPILER:FILEPATH=$($rc.Replace('\','/'))")
        }
        if ($QtRoot) {
            $requestedQt = Resolve-CirnetRoot $QtRoot
            if ([IO.File]::Exists($cache)) {
                $savedQt = Select-String -LiteralPath $cache -Pattern '^Qt6_DIR:PATH=(.+)$' | Select-Object -First 1
                # A failed find_package leaves a cache sentinel, not a selected kit.
                if ($savedQt -and $savedQt.Matches[0].Groups[1].Value -cne 'Qt6_DIR-NOTFOUND' -and
                    [IO.DirectoryInfo]::new($savedQt.Matches[0].Groups[1].Value).Parent.Parent.Parent.FullName -ine $requestedQt) {
                    throw 'The Dashboard session uses a different Qt kit. Select a separate compatible artifact session.'
                }
            }
            $cmakeArgs += "-DQt6_ROOT=$requestedQt"
        }
        Set-DashboardCompilerPath $cache $previousEnvironment.Path
        & $cmake @cmakeArgs 2>&1 | Tee-Object -FilePath $log
        if ($LASTEXITCODE) { throw "Qt configure failed (exit $LASTEXITCODE). See '$log'. For an unmanaged build, pass -QtRoot pointing to a matching Qt 6.5+ Widgets kit (the folder containing lib/cmake/Qt6/Qt6Config.cmake)." }
        Set-DashboardCompilerPath $cache $previousEnvironment.Path
        $qtConfig = @(Select-String -LiteralPath $cache -Pattern '^Qt6_DIR:PATH=(.+)$')
        if ($qtConfig.Count -ne 1) { throw 'CMake did not report the Qt kit used for this build.' }
        $qtPrefix = [IO.DirectoryInfo]::new($qtConfig[0].Matches[0].Groups[1].Value).Parent.Parent.Parent.FullName
        $deploy = Resolve-CirnetPath $qtPrefix 'bin/windeployqt.exe'
        if (![IO.File]::Exists($deploy)) { throw "The selected Qt kit is missing windeployqt.exe: $qtPrefix" }
        if ($Tools) {
            $selectedQt = $Tools.tools | Where-Object { $_.tool -ceq 'qt' }
            $entry = @($selectedQt.entrypoints.Keys | Where-Object { (ConvertFrom-ToolchainsLocalPath $_) -ieq $deploy })
            if ($entry.Count -ne 1 -or (Get-CirnetHash $deploy) -cne $selectedQt.entrypoints[$entry[0]]) { throw 'The selected Qt deployment tool changed.' }
        }
        & $cmake --build $qtBuild --config Release --target cirnet-dashboard 2>&1 | Tee-Object -FilePath $log -Append
        if ($LASTEXITCODE) { throw "Dashboard build failed (exit $LASTEXITCODE). See '$log'." }
        & $cargo build --release --offline --locked --manifest-path (Join-Path $Repository.root 'management/task-engine-poc/Cargo.toml') 2>&1 |
            Tee-Object -FilePath $log -Append
        if ($LASTEXITCODE) { throw "Management Core build failed (exit $LASTEXITCODE). See '$log'." }

        # A failed build cannot replace the receipt or alter a runtime that is already open.
        $generation = [guid]::NewGuid().ToString('N')
        $runtime = Resolve-CirnetPath $Output "runtime-$generation"
        $null = [IO.Directory]::CreateDirectory($runtime)
        [IO.File]::Copy((Join-Path $qtBuild 'bin/cirnet-dashboard.exe'), (Join-Path $runtime 'cirnet-dashboard.exe'))
        [IO.File]::Copy((Join-Path $coreBuild 'release/cirnet-task.exe'), (Join-Path $runtime 'cirnet-task.exe'))
        & $deploy --release --no-translations --compiler-runtime --dir $runtime (Join-Path $runtime 'cirnet-dashboard.exe') 2>&1 |
            Tee-Object -FilePath $log -Append
        if ($LASTEXITCODE) { throw "Qt runtime deployment failed (exit $LASTEXITCODE). See '$log'." }
        $files = Get-DashboardRuntimeFiles $runtime
        if ((Get-DashboardSourceFingerprint $Repository) -cne $Source) {
            throw 'Dashboard or Management Core sources changed during the build. Build again.'
        }

        $metadata = [ordered]@{
            schemaVersion = 1; worktree = $Repository.root; sourceSha256 = $Source; builtAtRevision = $Revision
            generation = $generation; files = $files
        }
        if ($Tools) { $metadata['toolchains'] = $Tools }
        $pending = Resolve-CirnetPath $Output "build-$generation.json"
        [IO.File]::WriteAllText($pending, (ConvertTo-Json $metadata -Depth 6))
        [IO.File]::Move($pending, $Receipt, $true)
    }
    finally {
        if (Get-Variable previousEnvironment -Scope Local -ErrorAction Ignore) {
            foreach ($name in $previousEnvironment.Keys) {
                [Environment]::SetEnvironmentVariable($name, $previousEnvironment[$name] ?? [NullString]::Value)
            }
        }
        $lock.Dispose()
    }
}

$tools = $null
$originalPath = $env:Path
try {
    if ($ManagedTools) {
        Import-Module (Join-Path $PSScriptRoot 'scripts/quality/Toolchains.psm1') -Force
        $tools = Get-CirnetToolchainsEnvironment -Repository $PSScriptRoot -AdditionalTool git,cmake,cargo,qt -Build
        $paths = @($tools.path_prepend | ForEach-Object { ConvertFrom-ToolchainsLocalPath $_ })
        $env:Path = ($paths + @((Join-Path $env:SystemRoot 'System32'), $env:SystemRoot)) -join [IO.Path]::PathSeparator
    }
    $repository = Get-ContinuityRepository $PSScriptRoot
    $revision = Get-ContinuityHead $repository
    if ($revision -cnotmatch '^[a-f0-9]{40}$') { throw 'Dashboard requires a valid local Git HEAD.' }

    $workspace = Get-CirnetArtifactWorkspace -Repository $repository -Purpose dashboard -Create:$Build
    $output = $workspace.directory

    $receipt = Resolve-CirnetPath $output 'build.json'
    if (!$Build -and ![IO.File]::Exists($receipt)) {
        throw 'No verified repository Dashboard build found. Run ./Start-Dashboard.ps1 -Build.'
    }
    $source = Get-DashboardSourceFingerprint $repository
    if ($Build) { Invoke-DashboardBuild $repository $workspace $receipt $revision $source $tools }
}
finally { $env:Path = $originalPath }
if ([IO.FileInfo]::new($receipt).Length -gt 1MB) { throw 'Dashboard build manifest is invalid. Run ./Start-Dashboard.ps1 -Build.' }
try { $metadata = Get-Content -LiteralPath $receipt -Raw | ConvertFrom-Json -AsHashtable -Depth 6 -ErrorAction Stop }
catch { throw 'Dashboard build manifest is invalid. Run ./Start-Dashboard.ps1 -Build.' }
if ($metadata -isnot [Collections.IDictionary] -or $metadata['schemaVersion'] -ne 1 -or
    $metadata['worktree'] -cne $repository.root -or $metadata['generation'] -cnotmatch '^[a-f0-9]{32}$' -or
    $metadata['files'] -isnot [Collections.IDictionary]) {
    throw 'Dashboard build manifest does not match this checkout. Run ./Start-Dashboard.ps1 -Build.'
}
if ($metadata['sourceSha256'] -cne $source) {
    throw 'Dashboard build is out of date for the local Qt or Core sources. Run ./Start-Dashboard.ps1 -Build.'
}
$runtime = Resolve-CirnetPath $output "runtime-$($metadata['generation'])"
$files = Get-DashboardRuntimeFiles $runtime
foreach ($name in $metadata['files'].Keys) {
    if (!$files.Contains($name)) { throw "Dashboard runtime file missing: $name. Run ./Start-Dashboard.ps1 -Build." }
    if ($files[$name] -cne $metadata['files'][$name]) { throw "Dashboard runtime file changed: $name. Run ./Start-Dashboard.ps1 -Build." }
}
if ($files.Count -ne $metadata['files'].Count) { throw 'Dashboard runtime contains unverified extra files. Run ./Start-Dashboard.ps1 -Build.' }

$dashboard = Join-Path $runtime 'cirnet-dashboard.exe'
$core = Join-Path $runtime 'cirnet-task.exe'
if ($Build -or $Check) {
    [pscustomobject]@{ Status = 'PASS'; Dashboard = $dashboard; Core = $core; Revision = $revision; BuildManifest = $receipt
        Workspace = $workspace.directory; MarkerSha256 = $workspace.markerSha256 }
    return
}

$shell = (Get-Process -Id $PID).Path
$start = [Diagnostics.ProcessStartInfo]::new($dashboard)
$start.WorkingDirectory = $runtime
$start.UseShellExecute = $false
foreach ($argument in @('--repository', $repository.root, '--revision', $revision, '--engine', $core, '--pwsh', $shell)) {
    $start.ArgumentList.Add($argument)
}
foreach ($name in @('QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QT_QPA_PLATFORM')) {
    [void]$start.Environment.Remove($name)
}
$process = [Diagnostics.Process]::Start($start)
try {
    # Wait for the first visible window or an early failure, bounded as before.
    $startup = [Diagnostics.Stopwatch]::StartNew()
    while (!$process.HasExited -and $startup.ElapsedMilliseconds -lt 1200) {
        $process.Refresh()
        if ($process.MainWindowHandle -ne [IntPtr]::Zero) { break }
        if ($process.WaitForExit(25)) { break }
    }
    if ($process.HasExited) {
        throw "Dashboard exited during startup (code $($process.ExitCode)). Check the Windows runtime or run ./Start-Dashboard.ps1 -Build."
    }
    [pscustomobject]@{ Id = $process.Id; Dashboard = $dashboard; Revision = $revision }
}
finally { $process.Dispose() }

