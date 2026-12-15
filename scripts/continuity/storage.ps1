#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Inspect', 'List', 'Configure', 'Migrate', 'Archive', 'Restore', 'Cleanup',
        'Dashboard', 'DashboardSession', 'TransferDashboard', 'AllocateArtifacts', 'ResolveArtifacts')][string]$Action,
    [string]$Repository = (Get-Location).ProviderPath,
    [string]$Root,
    [string]$DiscoveryRoot,
    [ValidateSet('Migrate','Archive','Restore','Cleanup')][string]$Operation,
    [ValidateRange(0, 4096)][int]$Offset,
    [ValidateSet('checkpoints', 'shared', 'artifacts')][string]$Area = 'checkpoints',
    [string]$Item,
    [string]$TargetRoot,
    [string]$ExpectedPreview,
    [switch]$ConfirmChange,
    [string]$LegacySettings,
    [switch]$KeepDashboardSettings,
    [string[]]$RelatedRepository,
    [string]$Purpose = 'build',
    [string]$TaskKey,
    [string]$Session
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'Repository.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'Storage.psm1') -Force

try {
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    $parameters = @{} + $PSBoundParameters
    $parameters.Repository = Get-ContinuityRepository $Repository
    if ($Action -in @('AllocateArtifacts','ResolveArtifacts')) {
        if (@($PSBoundParameters.Keys | Where-Object {
            $_ -in @('Root','DiscoveryRoot','Operation','Offset','Area','Item','TargetRoot',
                'ExpectedPreview','ConfirmChange','LegacySettings','KeepDashboardSettings')
        }).Count) { throw 'Use the artifact parameters and configured CIRNET Storage root for allocation.' }
        Import-Module (Join-Path $PSScriptRoot 'Artifacts.psm1') -Force
        $result = Get-CirnetArtifactWorkspace -Repository $parameters.Repository -RelatedRepository $RelatedRepository `
            -Purpose $Purpose -TaskKey $TaskKey -Session $Session -Create:($Action -eq 'AllocateArtifacts')
        @{ status = 'PASS'; result = $result } | ConvertTo-Json -Depth 8 -Compress
        return
    }
    if ($Action -eq 'DashboardSession') {
        Invoke-DashboardSettingsSession $parameters.Repository $LegacySettings
        return
    }
    # PowerShell validates these options without regard to case.
    $parameters.Action = if ($Action -eq 'TransferDashboard') { 'TransferDashboard' }
        else { $Action.Substring(0, 1).ToUpperInvariant() + $Action.Substring(1).ToLowerInvariant() }
    $parameters.Area = $Area.ToLowerInvariant()
    if ($Operation) {
        $parameters.Operation = $Operation.Substring(0, 1).ToUpperInvariant() + $Operation.Substring(1).ToLowerInvariant()
    }
    $result = Invoke-CirnetStorageOperation @parameters
    @{ status = 'PASS'; result = $result } | ConvertTo-Json -Depth 13 -Compress
}
catch {
    @{ status = 'BLOCKED'; reason = $_.Exception.Message } | ConvertTo-Json -Depth 5 -Compress
    exit 1
}
