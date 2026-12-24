#requires -Version 7.2
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Settings)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$config = Get-Content -LiteralPath $Settings -Raw | ConvertFrom-Json
$env:CIRNET_TOOLCHAINS_ROOT = $config.state
$env:CIRNET_STORAGE = $config.storage
$env:CIRNET_TESTING_MANAGED_TOOLS = '1'
$env:QTDIR = $config.qt
$env:GIT_CONFIG_GLOBAL = Join-Path $config.storage 'gitconfig'
$env:CARGO_HOME = Join-Path $config.state 'project-cargo'
$env:RUSTUP_HOME = Join-Path $config.state 'bootstrap/rustup'
$env:TEMP = $env:TMP = Join-Path $config.storage 'tmp'
$null = New-Item -ItemType Directory -Force -Path $env:TEMP
$shell = (Get-Process -Id $PID).Path
$env:PATH = (@($config.git, $config.cmake, $shell) | ForEach-Object { Split-Path -Parent $_ }) -join ';'
$env:PATH += ";$env:SystemRoot\System32;$env:SystemRoot"

Push-Location -LiteralPath $config.testing
Start-Transcript -Path (Join-Path $config.logs 'windows-job.log')
$setup = $null
try {
    Write-Output "Windows user: $([Security.Principal.WindowsIdentity]::GetCurrent().Name). Session: $((Get-Process -Id $PID).SessionId)."
    foreach ($checkout in @($config.testing, $config.toolchains)) {
        & $config.git config --global --add safe.directory $checkout.Replace('\', '/')
        if ($LASTEXITCODE) { throw "Git could not trust the runner checkout $checkout." }
    }

    Write-Output 'Setting up Toolchains for Testing.'
    $managed = Join-Path $config.state 'managed'
    $development = Join-Path $config.state 'development'
    $testingTools = Join-Path $config.state 'testing'
    $null = New-Item -ItemType Directory -Force -Path $managed, $development, $testingTools
    $setup = & (Join-Path $config.toolchains 'Setup.ps1') -BuildFromSource -Root $config.state `
        -ExistingRoot $config.qt -ManagedRoot $managed -DevelopmentRoot $development -TestingRoot $testingTools `
        -Repository $config.testing -AdditionalTool git,pwsh,cmake,cargo,qt
    $setup | ConvertTo-Json -Depth 32 | Set-Content (Join-Path $config.logs 'toolchains.json')
    if (@($setup.repositories).Count -ne 1 -or !$setup.repositories[0].ready) {
        throw 'Toolchains did not prepare Testing. See toolchains.json.'
    }

    Write-Output 'Fetching Cargo dependencies and building Dashboard.'
    $workspace = ./scripts/continuity/storage.ps1 -Action AllocateArtifacts -Purpose dashboard | ConvertFrom-Json -AsHashtable
    if ($workspace.status -ne 'PASS') { throw $workspace.reason }
    Import-Module ./scripts/quality/Toolchains.psm1 -Force
    $tools = Get-CirnetToolchainsEnvironment -Repository $config.testing -AdditionalTool git,cmake,cargo,qt -Build
    $cargo = Get-ToolchainsExecutable $tools 'cargo'
    # The launcher builds offline, so fetch the locked dependencies first.
    & $cargo fetch --locked --manifest-path management/task-engine-poc/Cargo.toml
    if ($LASTEXITCODE) { throw "Cargo fetch failed ($LASTEXITCODE)." }
    ./Start-Dashboard.ps1 -Build -ManagedTools -QtRoot $config.qt
    $receipt = ./Start-Dashboard.ps1 -Check

    Write-Output 'Opening Dashboard and invoking Find checks.'
    $tools = Get-CirnetToolchainsEnvironment -Repository $config.testing -Revision $receipt.Revision -AdditionalTool rustc
    $rustc = Get-ToolchainsExecutable $tools 'rustc'
    # Windows PowerShell includes the .NET Framework UI Automation assemblies.
    & (Join-Path $env:SystemRoot 'System32/WindowsPowerShell/v1.0/powershell.exe') `
        -NoProfile -NonInteractive -File .github/scripts/windows-dashboard-smoke.ps1 `
        -Dashboard $receipt.Dashboard -Core $receipt.Core -Repository $config.testing `
        -Revision $receipt.Revision -Rustc $rustc -Shell $shell -Output $config.logs
    if ($LASTEXITCODE) { throw "Dashboard smoke failed ($LASTEXITCODE)." }
} finally {
    if (Test-Path -LiteralPath (Join-Path $config.state 'service.log')) {
        Get-Content -LiteralPath (Join-Path $config.state 'service.log') -Tail 25 | Out-Host
    }
    if ($setup -and $setup.executable) {
        '{"version":1,"request":{"action":"stop"}}' | & $setup.executable request | Out-Host
    }
    Stop-Transcript
    Pop-Location
}
