#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Providers','Handoff')][string]$Action,
    [string]$Engine,
    [ValidateSet('codex','claude-code')][string]$AgentFamily = 'codex',
    [string]$Repository,
    [string]$Revision,
    [string]$TaskId,
    [ValidatePattern('^[a-f0-9]{64}\z')][string]$ExpectedExecutionSha256,
    [string]$HandoffFile,
    [string]$ExpectedSha256,
    [switch]$Human
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'execution/Binding.psm1')
Import-Module (Join-Path $PSScriptRoot 'execution/Providers.psm1')
Import-Module (Join-Path $PSScriptRoot 'continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot 'continuity/Checkpoint.psm1')

$rulesRoot = Split-Path -Parent $PSScriptRoot
$continuity = Join-Path $PSScriptRoot 'task-continuity.ps1'
$sourceRevision = $null

function New-ExecutionResult([string]$State, [string]$Next, [string]$Reason) {
    [ordered]@{
        taskId=$null
        checkpointId=$null
        taskKey=$null
        state=$State; nextAction=$Next; reason=$Reason
    }
}

function Invoke-ExecutionAction {
    if ($ExpectedExecutionSha256 -and ($Action -cne 'Handoff' -or !$TaskId)) {
        throw 'An expected task execution digest requires a selected Handoff task.'
    }
    if ($Action -ceq 'Providers') {
        return Get-CirnetAgentProvider -AgentFamily $AgentFamily -WorkingDirectory $rulesRoot
    }
    if (!$Engine) { throw 'Specify a trusted local cirnet-task executable.' }
    $enginePath = Resolve-CirnetRoot -Path $Engine
    if ([IO.Path]::GetFileName($enginePath) -cnotin @('cirnet-task','cirnet-task.exe') -or ![IO.File]::Exists($enginePath)) {
        throw 'Specify a trusted local cirnet-task executable.'
    }
    if ($Action -ceq 'Handoff') {
        if (!$Repository -or $Revision -cnotmatch '^[a-f0-9]{40}\z') { throw 'Select an exact local Git snapshot for read-only handoff.' }
        $arguments = @('--repo',(Resolve-CirnetRoot -Path $Repository),'--rev',$Revision)
        $arguments += if ($TaskId) { @('context',$TaskId) } else { @('execution') }
        $read = Invoke-ExecutionEngine $enginePath $rulesRoot $arguments
        if ($read.revision -cne $Revision -or $read.authority -cne 'staged-read-only') {
            throw 'The handoff result does not identify the requested staged snapshot.'
        }
        $script:sourceRevision = $read.revision
        $context = if ($TaskId) { $read.result } else { $read.result.selected }
        if ($ExpectedExecutionSha256 -and (!$context -or $context.task.id -cne $TaskId -or
            $context.task.executionSha256 -cne $ExpectedExecutionSha256)) {
            throw 'The selected task execution digest changed. Refresh the task before handoff.'
        }
        $provider = Get-CirnetAgentProvider -AgentFamily $AgentFamily -WorkingDirectory $rulesRoot
        $result = New-ExecutionResult 'handoff-only' 'review-current-authorization' $provider.reason
        if ($context) { $result.taskId = $context.task.id }
        $result.provider = $provider
        $result.managementAuthority = $read.authority
        $result.context = $context
        if ($HandoffFile -or $ExpectedSha256) {
            if (!$HandoffFile -or !$ExpectedSha256) { throw 'Supply the handoff file and its trusted expected SHA-256 together.' }
            $verified = & $continuity verify -HandoffFile $HandoffFile -ExpectedSha256 $ExpectedSha256 -AgentFamily $AgentFamily
            if ($verified.IntegrityStatus -cne 'PASS' -or !$verified.AgentFamilyMatched -or
                !$context -or $verified.Handoff.schemaVersion -ne 2 -or
                $verified.Handoff.taskId -cne $context.task.id.ToLowerInvariant()) {
                throw 'The verified same-family handoff does not identify the selected Task Engine record.'
            }
            $result.checkpointId = $verified.Handoff.checkpointId
            $result.taskKey = $verified.Handoff.taskKey
            $result.handoffSha256 = $verified.Sha256
        }
        return $result
    }
}

function Write-ExecutionResult($Result) {
    if ($Human) {
        Write-Output ($Result | Out-String -Width 160).TrimEnd()
    }
    else {
        ConvertTo-Json -InputObject ([ordered]@{
            schemaVersion=1; managementRevision=$sourceRevision; agentFamily=$AgentFamily; result=$Result
        }) -Depth 32 -Compress
    }
}

try {
    $outcome = Invoke-ExecutionAction
    Write-ExecutionResult $outcome
    if ($outcome -is [Collections.IDictionary] -and $outcome.Contains('state') -and
        $outcome.state -in @('blocked','verification-failed','interrupted')) { exit 2 }
}
catch {
    Write-ExecutionResult (New-ExecutionResult 'blocked' 'stop' $_.Exception.Message)
    exit 2
}
