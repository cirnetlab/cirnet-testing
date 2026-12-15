#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Repository,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{40}\z')][string]$Revision,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}\z')][string]$ManifestSha256,
    [string]$Profile,
    [string]$Settings,
    [switch]$IsolatedAuthoring
)

$ErrorActionPreference = 'Stop'
$manifest = Join-Path $PSScriptRoot 'operational.json'
if (![IO.File]::Exists($manifest) -or [IO.FileInfo]::new($manifest).Length -gt 1MB) { throw 'Operational manifest is unavailable.' }
$bytes = [IO.File]::ReadAllBytes($manifest)
$hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
if ($hash -ne $ManifestSha256) { throw 'Operational manifest SHA-256 does not match the reviewed identity.' }
$metadata = [Text.UTF8Encoding]::new($false, $true).GetString($bytes) | ConvertFrom-Json -AsHashtable -Depth 8

# Check the verifier and its dependency before importing scripts from the installed payload.
$verifier = 'scripts/distribution/OperationalPackage.psm1'
foreach ($relative in @($verifier, 'scripts/shared/Bundle.psm1')) {
    $file = Join-Path $PSScriptRoot $relative
    $record = @($metadata['files'] | Where-Object { $_['path'] -ceq $relative })
    if ($record.Count -ne 1 -or (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -ne $record[0]['sha256']) {
        throw "Installed verifier identity differs: '$relative'."
    }
}
Import-Module (Join-Path $PSScriptRoot $verifier)
Import-Module (Join-Path $PSScriptRoot 'scripts/shared/Bundle.psm1')
$appRoot = (Read-CirnetOperationalPackage -Source $PSScriptRoot -ManifestSha256 $ManifestSha256).Root
$dashboard = Resolve-CirnetPath -Root $appRoot -Relative 'bin/cirnet-dashboard.exe'
$core = Resolve-CirnetPath -Root $appRoot -Relative 'bin/cirnet-task.exe'
$repositoryRoot = Resolve-CirnetRoot -Path $Repository
$shell = (Get-Process -Id $PID).Path
$arguments = @('--repository', $repositoryRoot, '--revision', $Revision, '--engine', $core,
    '--pwsh', $shell, '--installed')
$settingsPath = $null
if ($Settings) {
    $settingsPath = Resolve-CirnetRoot -Path $Settings
    $relativeSettings = [IO.Path]::GetRelativePath($appRoot, $settingsPath).Replace('\', '/')
    if (![IO.Path]::IsPathRooted($relativeSettings) -and !$relativeSettings.StartsWith('../')) {
        throw 'Dashboard settings must be outside the managed application directory.'
    }
    $arguments += @('--settings', $settingsPath)
} else {
    Import-Module (Join-Path $appRoot 'scripts/continuity/Repository.psm1') -Force
    try {
        $checkout = Get-ContinuityRepository $repositoryRoot
        $configuration = Get-CirnetStorageConfiguration $checkout
        $settingsPath = (Get-CirnetDashboardPaths $checkout $configuration).settings
    } catch {
        # The Dashboard reports resolution failures and offers a temporary session.
        Write-Verbose $_.Exception.Message
    }
}
if ($Profile) { $arguments += @('--profile', (Resolve-CirnetRoot -Path $Profile)) }
if ($IsolatedAuthoring) { $arguments += '--isolated-authoring' }

$start = [Diagnostics.ProcessStartInfo]::new($dashboard)
$start.WorkingDirectory = Split-Path -Parent $dashboard
$start.UseShellExecute = $false
foreach ($argument in $arguments) { $start.ArgumentList.Add($argument) }
foreach ($name in @('QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH')) { [void]$start.Environment.Remove($name) }
$process = [Diagnostics.Process]::Start($start)
try { [pscustomobject]@{ Id = $process.Id; Dashboard = $dashboard; Core = $core; Settings = $settingsPath } }
finally { $process.Dispose() }
