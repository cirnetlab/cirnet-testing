#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Inspect', 'Configure', 'Migrate', 'Archive', 'Restore', 'Cleanup')][string]$Action,
    [string]$Repository = (Get-Location).ProviderPath,
    [string]$Root,
    [string]$DiscoveryRoot,
    [ValidateSet('checkpoints', 'shared', 'artifacts')][string]$Area = 'checkpoints',
    [string]$Item,
    [string]$TargetRoot,
    [string]$ExpectedPreview,
    [switch]$ConfirmChange
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'Storage.psm1')

try {
    $parameters = @{} + $PSBoundParameters
    $parameters.Repository = Get-ContinuityRepository $Repository
    # PowerShell validates these options without regard to case.
    $parameters.Action = $Action.Substring(0, 1).ToUpperInvariant() + $Action.Substring(1).ToLowerInvariant()
    $parameters.Area = $Area.ToLowerInvariant()
    if ($Action -eq 'Inspect' -and ($ConfirmChange -or $ExpectedPreview)) { throw 'Inspection is read-only.' }
    $result = Invoke-CirnetStorageOperation @parameters
    @{ status = 'PASS'; result = $result } | ConvertTo-Json -Depth 13 -Compress
}
catch {
    @{ status = 'BLOCKED'; reason = $_.Exception.Message } | ConvertTo-Json -Depth 5 -Compress
    exit 1
}
