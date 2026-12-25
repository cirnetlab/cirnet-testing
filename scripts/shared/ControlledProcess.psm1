#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$script:runner = $null

function Get-ProcessRunner {
    $source = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'ControlledProcess.cs'))
    $sha = [Security.Cryptography.SHA256]::Create()
    try { $id = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($source))).Replace('-', '') }
    finally { $sha.Dispose() }
    # Add-Type shares names across the host. Give each source its own type so
    # a shell with another checkout already loaded cannot bind an older runner.
    $namespace = "Cirnet.Processes.Source$id"
    $typeName = "$namespace.ControlledProcess"
    $definition = $source.Replace('namespace Cirnet', "namespace $namespace")
    $domain = [AppDomain]::CurrentDomain
    $gate = [string]::Intern($typeName)
    [Threading.Monitor]::Enter($gate)
    try {
        $compiled = $domain.GetData($typeName)
        if ($null -ne $compiled) { return $compiled }
        $workerAssembly = $null
        if ($IsLinux -or $IsMacOS) {
            # Reuse the compiler output across the isolated Unix workers.
            $assemblyPath = Join-Path '/tmp' ('.cirnet-worker-' + [guid]::NewGuid().ToString('N') + '.dll')
            try {
                Add-Type -TypeDefinition $definition -OutputAssembly $assemblyPath
                $bytes = [IO.File]::ReadAllBytes($assemblyPath)
                $type = [Reflection.Assembly]::Load($bytes).GetType($typeName, $true)
                $workerAssembly = [Convert]::ToBase64String($bytes)
            }
            finally { [IO.File]::Delete($assemblyPath) }
        }
        else {
            $type = Add-Type -TypeDefinition $definition -PassThru | Where-Object FullName -CEQ $typeName
        }
        $compiled = @{ Type = $type; Name = $typeName; WorkerAssembly = $workerAssembly }
        $domain.SetData($typeName, $compiled)
        return $compiled
    }
    finally { [Threading.Monitor]::Exit($gate) }
}

function Invoke-CirnetControlledProcess {
    param(
        [Parameter(Mandatory)][Diagnostics.ProcessStartInfo]$Info,
        [Parameter(Mandatory)][int]$TimeoutSeconds,
        [int]$StdoutLimit = 0,
        [int]$StderrLimit = 0,
        [string]$StdoutPath,
        [string]$StderrPath,
        [ValidateNotNull()][AllowEmptyCollection()][byte[]]$InputBytes,
        [Threading.CancellationToken]$CancellationToken = [Threading.CancellationToken]::None
    )
    if ($Info.RedirectStandardInput -ne $PSBoundParameters.ContainsKey('InputBytes')) {
        throw 'Supply -InputBytes if and only if the process redirects stdin.'
    }
    if ($CancellationToken.IsCancellationRequested) { return [pscustomobject]@{ State = 'Cancelled' } }
    try {
        if ($null -eq $script:runner) { $script:runner = Get-ProcessRunner }
    }
    catch {
        return [pscustomobject]@{ State = 'StartFailed' }
    }
    if ($CancellationToken.IsCancellationRequested) { return [pscustomobject]@{ State = 'Cancelled' } }

    $worker = Join-Path $PSScriptRoot 'controlled-process-linux.ps1'
    $shell = Join-Path $PSHOME 'pwsh'
    $runnerType = $script:runner.Type
    $operation = $runnerType::new($Info, $TimeoutSeconds, $StdoutLimit, $StderrLimit,
        $shell, $worker, $script:runner.Name, $script:runner.WorkerAssembly, $InputBytes, $StdoutPath, $StderrPath)
    try {
        $clock = [Diagnostics.Stopwatch]::StartNew()
        while (-not $operation.IsCompleted -and -not $CancellationToken.IsCancellationRequested -and
            $clock.Elapsed.TotalSeconds -lt ($TimeoutSeconds + 20)) {
            Start-Sleep -Milliseconds 15
        }
        if (-not $operation.IsCompleted) { $operation.Cancel() }
        $operation.GetResult()
    }
    finally {
        # PowerShell interruption stops the polling pipeline. Cleanup is independent of it.
        $operation.Cancel()
        $operation.Dispose()
    }
}

Export-ModuleMember -Function Invoke-CirnetControlledProcess
