#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [ValidateSet('List', 'Read', 'Save', 'Context', 'RecordProgress', 'SyncStatus', 'PreviewPublication', 'Publish', 'Export', 'ValidateHistory', 'PreviewLifecycle', 'Delete', 'Archive', 'Restore', 'PermanentDelete')] [string]$Action,
    [Parameter(Mandatory)] [string]$Repository,
    [string]$RequestFile,
    [switch]$ConfirmOwner,
    [switch]$Isolated
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'management/DevelopmentPlan.psm1')

$actionName = @('List', 'Read', 'Save', 'Context', 'RecordProgress', 'SyncStatus', 'PreviewPublication', 'Publish', 'Export', 'ValidateHistory', 'PreviewLifecycle', 'Delete', 'Archive', 'Restore', 'PermanentDelete') -eq $Action
$reply = [ordered]@{ schemaVersion = 1; action = [string]$actionName; repository = $null; status = 'PASS'; result = $null }
try {
    $request = $null
    $source = $null
    $optional = $Action -in @('List', 'SyncStatus')
    if ($RequestFile) {
        $source = [IO.File]::OpenRead($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($RequestFile))
    }
    elseif ([Console]::IsInputRedirected) { $source = [Console]::OpenStandardInput() }
    if ($null -ne $source) {
        try { $inputText = Read-PlanText $source 256KB }
        finally { $source.Dispose() }
        if ($inputText.Trim()) { $request = ConvertFrom-PlanJson $inputText }
    }
    if ($null -eq $request -and -not $optional) {
        Stop-PlanOperation 'Supply request JSON on standard input or with -RequestFile.'
    }

    try { $target = Get-ContinuityRepository $Repository }
    catch { Stop-PlanOperation 'Select an accessible, absolute Git worktree root.' 'BLOCKED' }
    $reply.repository = $target.root
    $reply.result = Invoke-PlanAction $target ([string]$actionName) $request ([bool]$ConfirmOwner) ([bool]$Isolated)
}
catch {
    if ($_.Exception.Data.Contains('PlanStatus')) {
        $reply.status = $_.Exception.Data['PlanStatus']
        $reply['reason'] = $_.Exception.Message
    }
    else {
        $reply.status = 'FAIL'
        $reply['reason'] = 'The planning operation could not read or update local state.'
        Write-Verbose $_.ScriptStackTrace
    }
}
[Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
[Console]::WriteLine((ConvertTo-Json -InputObject $reply -Depth 18 -Compress))
switch ($reply.status) {
    'PASS' { exit 0 }
    'BLOCKED' { exit 2 }
    default { exit 1 }
}
