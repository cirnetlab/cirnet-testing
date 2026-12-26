function Enter-VerificationPublicationLock([string]$Directory) {
    $path = Resolve-CirnetPath -Root $Directory -Relative 'run.lock'
    $timeout = [Diagnostics.Stopwatch]::StartNew()
    while ($true) {
        try { return [IO.File]::Open($path, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None) }
        catch [IO.IOException] {
            if ($timeout.Elapsed.TotalMilliseconds -ge 2000) { throw 'The run publication lock is unavailable.' }
            Start-Sleep -Milliseconds 30
        }
    }
}

function Get-VerificationOwnerIdentity([Diagnostics.Process]$Process) {
    if (!$IsLinux) { return "start-time:$($Process.StartTime.ToUniversalTime().Ticks)" }

    # Linux reconstructs Process.StartTime from a wall-clock estimate that can differ between readers.
    $bootId = [IO.File]::ReadAllText('/proc/sys/kernel/random/boot_id').Trim()
    $stat = [IO.File]::ReadAllText("/proc/$($Process.Id)/stat")
    $nameEnd = $stat.LastIndexOf(')')
    if ($nameEnd -lt 0 -or $bootId -cnotmatch '^[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}$') {
        throw 'The Linux verification host identity could not be read.'
    }
    # The command name can contain spaces and parentheses. Count from field 3 to field 22.
    $fields = $stat.Substring($nameEnd + 1).Trim() -split '\s+'
    if ($fields.Count -lt 20 -or $fields[19] -cnotmatch '^[0-9]+$') {
        throw 'The Linux verification host start ticks could not be read.'
    }
    "linux:${bootId}:$($fields[19])"
}

function Test-VerificationOwnerRunning($Active) {
    try {
        $owner = [Diagnostics.Process]::GetProcessById([int]$active.ownerPid)
        try {
            $running = $false
            if (!$owner.HasExited) {
                $identityMatches = if ($active.Contains('ownerIdentity')) {
                    (Get-VerificationOwnerIdentity $owner) -ceq $active['ownerIdentity']
                } else {
                    $owner.StartTime.ToUniversalTime().Ticks -eq $active['ownerStartTicks']
                }
                $running = $identityMatches -and !$owner.HasExited
            }
        }
        finally { $owner.Dispose() }
    }
    catch { $running = $false }
    $running
}

function Get-VerificationRunState([string]$Storage, [string]$RunId, [string]$Repository, [switch]$Cancel) {
    $report = Read-VerificationRecord $Storage $RunId 'report.json' $Repository
    if ($report) { return New-VerificationResponse $report.status $report $report.reason }
    $active = Read-VerificationRecord $Storage $RunId 'status.json' $Repository
    if (!$active) { throw 'No operation with this run ID was found.' }
    $running = Test-VerificationOwnerRunning $active
    if (!$running) {
        $report = Read-VerificationRecord $Storage $RunId 'report.json' $Repository
        if ($report) { return New-VerificationResponse $report.status $report $report.reason }
        $active.state = 'Interrupted'
        return New-VerificationResponse 'BLOCKED' $active 'The verification host could not be confirmed before recording results.'
    }
    $marker = Resolve-CirnetPath -Root $Storage -Relative "$RunId/cancel.requested"
    if ($Cancel) {
        $lock = Enter-VerificationPublicationLock ([IO.Path]::GetDirectoryName($marker))
        try {
            $report = Read-VerificationRecord $Storage $RunId 'report.json' $Repository
            if ($report) { return New-VerificationResponse $report.status $report $report.reason }
            if (![IO.File]::Exists($marker)) { Write-ContinuityNewFile $marker ([byte[]]::new(0)) }
            $active.state = 'Cancelling'
            return New-VerificationResponse 'NOT_RUN' $active
        }
        finally { $lock.Dispose() }
    }
    if ([IO.File]::Exists($marker)) { $active.state = 'Cancelling' }
    $report = Read-VerificationRecord $Storage $RunId 'report.json' $Repository
    if ($report) { return New-VerificationResponse $report.status $report $report.reason }
    New-VerificationResponse 'NOT_RUN' $active
}

function New-VerificationCancellation([string]$Marker) {
    # The polling callback runs without a PowerShell runspace while the process is contained.
    if (!$('Cirnet.Verification.CancellationFile' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Threading;

namespace Cirnet.Verification
{
    public sealed class CancellationFile : IDisposable
    {
        private readonly CancellationTokenSource source = new CancellationTokenSource();
        private readonly Timer timer;
        public CancellationToken Token => source.Token;

        public CancellationFile(string marker)
        {
            timer = new Timer(_ => {
                if (File.Exists(marker)) source.Cancel();
            }, null, 0, 40);
        }

        public void Dispose()
        {
            using (var stopped = new ManualResetEvent(false))
                if (timer.Dispose(stopped)) stopped.WaitOne();
            source.Dispose();
        }
    }
}
'@
    }
    [Cirnet.Verification.CancellationFile]::new($Marker)
}

function Save-VerificationStream([string]$RunDirectory, [string]$Name, [byte[]]$Bytes, [bool]$Overflow, [bool]$Complete) {
    $path = Join-Path $RunDirectory $Name
    if ([IO.File]::Exists($path)) {
        $recorded = [IO.File]::ReadAllBytes($path)
        if ($null -ne $Bytes -and (Get-CirnetPayloadHash -Bytes $recorded) -cne (Get-CirnetPayloadHash -Bytes $Bytes)) {
            throw "Live output does not match the captured $Name bytes."
        }
        $Bytes = $recorded
    }
    elseif ($null -ne $Bytes) { Write-ContinuityNewFile $path $Bytes }
    else { return @{ path = $null; sha256 = $null; bytes = 0; overflow = $Overflow; complete = $false; excerpt = '' } }
    [ordered]@{
        path = $path; sha256 = Get-CirnetPayloadHash -Bytes $Bytes; bytes = $Bytes.Length
        overflow = $Overflow; complete = ($Complete -and !$Overflow); excerpt = [Text.Encoding]::UTF8.GetString($Bytes, 0, [Math]::Min(2048, $Bytes.Length))
    }
}

function Write-VerificationEvent([string]$Path, [string]$Event, $Details) {
    $entry = [ordered]@{ utc = [datetime]::UtcNow.ToString('o'); event = $Event; details = $Details }
    [IO.File]::AppendAllText($Path, ((ConvertTo-Json -InputObject $entry -Depth 10 -Compress) + [char]10), $script:encoding)
}

function Invoke-VerificationCommand($Command, [string]$Work, [string]$RunDirectory, [string]$EvidenceDirectory, $Environment,
    [Threading.CancellationToken]$CancellationToken, [string]$LogName, [switch]$Product) {
    $executable = $Command.executable
    if ($executable.StartsWith('<run-directory>/')) {
        $executable = Join-Path ($Product ? $RunDirectory : $Work) $executable.Substring('<run-directory>/'.Length)
    }
    $info = [Diagnostics.ProcessStartInfo]::new($executable)
    $info.WorkingDirectory = $Work
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.Environment.Clear()
    foreach ($entry in $Environment.GetEnumerator()) {
        $value = $entry.Value
        if ($Product -and $value.StartsWith('<run-directory>/')) {
            $value = Join-Path $RunDirectory $value.Substring('<run-directory>/'.Length)
        }
        $info.Environment[$entry.Key] = $value
    }
    if (!$Product) {
        $info.Environment['CARGO_MANIFEST_DIR'] = $Work
        $info.Environment['CARGO_BIN_EXE_check-docs'] = Join-Path $Work "check-docs$script:windowsSuffix"
        $info.Environment['TMPDIR'] = $Work
        $info.Environment['TEMP'] = $Work
        $info.Environment['TMP'] = $Work
    }
    foreach ($argument in $Command.arguments) {
        if ($Product -and $argument.StartsWith('<run-directory>/')) {
            $argument = Join-Path $RunDirectory $argument.Substring('<run-directory>/'.Length)
        }
        $info.ArgumentList.Add($argument)
    }
    $limit = if ($Product) { 2MB } else { $script:logLimit }
    $limits = @{
        TimeoutSeconds = $Command.timeoutSeconds; StdoutLimit = $limit
        StderrLimit = $limit; CancellationToken = $CancellationToken
        StdoutPath = Join-Path $EvidenceDirectory "$LogName.stdout.log"
        StderrPath = Join-Path $EvidenceDirectory "$LogName.stderr.log"
    }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $process = Invoke-CirnetControlledProcess -Info $info @limits
    $clock.Stop()
    $code = if ($process.State -eq 'Finished') { $process.ExitCode }
    $stdout = $stderr = $null
    $logs = [ordered]@{
        id = $LogName; state = [string]$process.State; exitCode = $code
        durationMs = [Math]::Round($clock.Elapsed.TotalMilliseconds, 3)
        resources = $null; stdout = $null; stderr = $null
    }
    if ($process.State -eq 'Finished') {
        $resources = [ordered]@{}
        if ($null -ne $process.UserCpuMs -and $null -ne $process.KernelCpuMs) {
            $resources.userCpuMs = [Math]::Round($process.UserCpuMs, 6)
            $resources.kernelCpuMs = [Math]::Round($process.KernelCpuMs, 6)
            $resources.cpuMs = [Math]::Round($process.UserCpuMs + $process.KernelCpuMs, 6)
        }
        if ($null -ne $process.PeakMemoryBytes -and $process.MemoryKind) {
            $resources.peakMemoryBytes = $process.PeakMemoryBytes
            $resources.memoryKind = $process.MemoryKind
        }
        $counters = [ordered]@{
            'minorPageFaults' = 'MinorPageFaults'
            'majorPageFaults' = 'MajorPageFaults'
            'inputBlocks' = 'InputBlocks'
            'outputBlocks' = 'OutputBlocks'
            'voluntaryContextSwitches' = 'VoluntaryContextSwitches'
            'involuntaryContextSwitches' = 'InvoluntaryContextSwitches'
            'pageFaults' = 'PageFaults'
            'processCount' = 'ProcessCount'
            'ioReadOperations' = 'IoReadOperations'
            'ioWriteOperations' = 'IoWriteOperations'
            'ioOtherOperations' = 'IoOtherOperations'
            'ioReadBytes' = 'IoReadBytes'
            'ioWriteBytes' = 'IoWriteBytes'
            'ioOtherBytes' = 'IoOtherBytes'
        }
        foreach ($key in $counters.Keys) {
            $value = $process.($counters[$key])
            if ($null -ne $value) { $resources[$key] = $value }
        }
        if ($resources.Count) { $logs.resources = $resources }
        $stdout = $process.Stdout
        $stderr = $process.Stderr
    }
    $complete = $process.State -eq 'Finished'
    $stdoutOverflow = $process.PSObject.Properties['StdoutOverflow'] -and [bool]$process.StdoutOverflow
    $stderrOverflow = $process.PSObject.Properties['StderrOverflow'] -and [bool]$process.StderrOverflow
    $logs.stdout = Save-VerificationStream $EvidenceDirectory "$LogName.stdout.log" $stdout $stdoutOverflow $complete
    $logs.stderr = Save-VerificationStream $EvidenceDirectory "$LogName.stderr.log" $stderr $stderrOverflow $complete
    [ordered]@{ logs = $logs; stdout = $stdout; stderr = $stderr }
}
