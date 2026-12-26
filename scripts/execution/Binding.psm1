#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')

Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')

$utf8 = [Text.UTF8Encoding]::new($false, $true)

function Lock-ExecutionWorktrees([string[]]$Paths) {
    $keys = @($Paths | ForEach-Object {
        if ($IsWindows) { $_.ToUpperInvariant() } else { $_ }
    } | Sort-Object -CaseSensitive -Unique)
    $held = [Collections.Generic.List[Threading.Mutex]]::new()
    try {
        foreach ($key in $keys) {
            $hash = Get-ContinuityTextHash $key
            $mutex = [Threading.Mutex]::new($false, "cirnet-execution-$hash")
            try {
                try { $acquired = $mutex.WaitOne(750) }
                catch [Threading.AbandonedMutexException] { $acquired = $true }
                if (!$acquired) { throw 'A conflicting execution owns the fixture or worktree.' }
                $held.Add($mutex)
            }
            catch { $mutex.Dispose(); throw }
        }
        ,$held
    }
    catch { Unlock-ExecutionWorktrees $held; throw }
}

function Unlock-ExecutionWorktrees($Locks) {
    foreach ($mutex in $Locks) {
        try { $mutex.ReleaseMutex() }
        finally { $mutex.Dispose() }
    }
}

function Invoke-ExecutionEngine([string]$Engine, [string]$WorkingDirectory, [string[]]$Arguments) {
    $info = [Diagnostics.ProcessStartInfo]::new($Engine)
    $info.WorkingDirectory = $WorkingDirectory
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    foreach ($name in @($info.Environment.Keys)) {
        if ($name -match '^(GIT_|CODEX_|CLAUDE_|ANTHROPIC_|OPENAI_|GH_|GITHUB_)') {
            [void]$info.Environment.Remove($name)
        }
    }
    foreach ($argument in @('--json') + $Arguments) { $info.ArgumentList.Add($argument) }
    $result = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 15 -StdoutLimit 1MB -StderrLimit 4096
    if ($result.State -ne 'Finished') { throw "Task Engine subprocess stopped ($($result.State))." }
    if ($result.StdoutOverflow -or $result.StderrOverflow) { throw 'Task Engine subprocess exceeded its output limit.' }
    if ($result.ExitCode -ne 0) { throw "Task Engine rejected the request (exit $($result.ExitCode))." }
    $response = $utf8.GetString($result.Stdout) | ConvertFrom-Json -AsHashtable -ErrorAction Stop
    if ($response.schemaVersion -ne 1 -or $response.revision -cnotmatch '^[a-f0-9]{40}([a-f0-9]{24})?\z') {
        throw 'Invalid Task Engine response.'
    }
    $response
}

Export-ModuleMember -Function Invoke-ExecutionEngine, Lock-ExecutionWorktrees, Unlock-ExecutionWorktrees
