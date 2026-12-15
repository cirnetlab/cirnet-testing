#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Action,
    [string]$Repository,
    [string]$Revision,
    [string]$Engine,
    [string]$RequestFile,
    [string]$StorageRoot,
    [string]$ProductProfile,
    [string[]]$RelatedRepository
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)

try {
    Import-Module (Join-Path $PSScriptRoot 'quality/Independent.psm1') -Force
    $parameters = @{
        Action = $Action; Repository = $Repository; Revision = $Revision
        Engine = $Engine; RequestFile = $RequestFile; StorageRoot = $StorageRoot; ProductProfile = $ProductProfile
        RelatedRepository = $RelatedRepository
    }
    $response = Invoke-CirnetIndependentVerification @parameters
}
catch {
    $response = [ordered]@{ schemaVersion = 1; status = 'BLOCKED'; result = $null; reason = $_.Exception.Message }
}

[Console]::WriteLine((ConvertTo-Json -InputObject $response -Depth 20 -Compress))
switch ($response.status) {
    'PASS' { exit 0 }
    'FAIL' { exit 1 }
    'NOT_RUN' { exit 3 }
    'CANCELLED' { exit 4 }
    default { exit 2 }
}
