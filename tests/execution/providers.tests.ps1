#requires -Version 7.0
param([switch]$ProbeNative)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$providerModule = Import-Module (Join-Path $repo 'scripts/execution/Providers.psm1') -Force -PassThru
$root = [IO.DirectoryInfo]::new($repo).FullName

function Assert-Equal($Expected, $Actual, [string]$Subject) {
    if ($Actual -cne $Expected) { throw "$Subject expected '$Expected', got '$Actual'." }
}

$unsupported = Get-CirnetAgentProvider -AgentFamily 'unregistered-agent' -WorkingDirectory $root
Assert-Equal 'unsupported' $unsupported.mode 'Unknown adapter mode'
Assert-Equal 'unsupported' $unsupported.availability 'Unknown adapter availability'
Assert-Equal $false $unsupported.capabilities.controlledExecution 'Unknown adapter execution'

& $providerModule {
    function script:Find-CirnetProviderApplication { return $null }
}
foreach ($family in @('codex', 'claude-code')) {
    $missing = Get-CirnetAgentProvider -AgentFamily $family -WorkingDirectory $root
    Assert-Equal 'handoff-only' $missing.mode "$family native adapter mode"
    Assert-Equal 'unavailable' $missing.availability "$family missing binary"
    Assert-Equal $true $missing.capabilities.sameFamilyHandoff "$family same-family handoff"
    Assert-Equal $false $missing.capabilities.nativeModelExecution "$family model execution"
    Assert-Equal 0 $missing.probeEvidence.Count "$family missing binary process evidence"
}
Write-Host 'PASS registered family contracts, missing executables, unsupported family'

& $providerModule {
    function script:Find-CirnetProviderApplication { return (Join-Path $PSHOME 'stub-claude') }
    function script:Invoke-CirnetControlledProcess($Info, $InputBytes, $TimeoutSeconds, $StdoutLimit, $StderrLimit, $CancellationToken) {
        if ($Info.ArgumentList.Count -ne 1 -or $InputBytes.Count -ne 0 -or $TimeoutSeconds -le 0 -or
            $StdoutLimit -le 0 -or $StderrLimit -le 0) { throw 'The native probe attempted an unexpected dispatch.' }
        $text = switch -CaseSensitive ($Info.ArgumentList[0]) {
            '--version' { '2.3.4 (Claude Code)' }
            '--help' { '--permission-mode --resume --add-dir --print --not-a-flag' }
            default { throw 'The native probe attempted an unexpected argument.' }
        }
        return [pscustomobject]@{
            State = 'Finished'; ExitCode = 0; Stdout = [Text.Encoding]::UTF8.GetBytes($text); Stderr = [byte[]]@()
            StdoutOverflow = $false; StderrOverflow = $false
        }
    }
}
$native = Get-CirnetAgentProvider -AgentFamily 'claude-code' -WorkingDirectory $root
Assert-Equal 'available' $native.availability 'Stub native capability discovery'
Assert-Equal '2.3.4' $native.version 'Stub native version'
Assert-Equal $true $native.capabilities.resumeCliAdvertised 'Stub native resume advertisement'
Assert-Equal '--add-dir,--permission-mode,--resume,--print' ($native.capabilities.advertisedFlags -join ',') 'Stub native filtered capabilities'
Assert-Equal 2 $native.probeEvidence.Count 'Stub native probe evidence'
Write-Host 'PASS bounded native discovery and handoff-only capability'

if ($ProbeNative) {
    Import-Module (Join-Path $repo 'scripts/execution/Providers.psm1') -Force
    foreach ($family in @('codex', 'claude-code')) {
        $native = Get-CirnetAgentProvider -AgentFamily $family -WorkingDirectory $root
        Assert-Equal 'handoff-only' $native.mode "$family native execution boundary"
        Assert-Equal $false $native.capabilities.nativeModelExecution "$family native model execution"
        $native | ConvertTo-Json -Depth 15
    }
}
