#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Simulate a shell that already ran the previous toolkit checkout.
Add-Type -TypeDefinition 'namespace Cirnet { public sealed class ControlledProcess {} }'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Import-Module (Join-Path $repo 'scripts/shared/Bundle.psm1')
$verification = Import-Module (Join-Path $repo 'scripts/continuity/Verification.psm1') -PassThru -Force
$node = (Get-Command node -CommandType Application | Select-Object -First 1).Path
$fixture = Resolve-CirnetPath -Root $repo -Relative ('target/controlled-process-test-' + [guid]::NewGuid().ToString('N'))
$null = [IO.Directory]::CreateDirectory($fixture)
$script = Join-Path $fixture 'process.cjs'
[IO.File]::WriteAllText($script, @'
const fs = require('node:fs');
const { spawn } = require('node:child_process');
const [mode, marker, stdio, detached] = process.argv.slice(2);
if (mode === 'leaf') {
  fs.writeFileSync(marker, String(process.pid));
  setTimeout(() => {}, 15000);
} else if (mode === 'parent' || mode === 'child' || mode === 'hold') {
  fs.writeFileSync(marker + '.' + mode, String(process.pid));
  const child = spawn(process.execPath, [__filename, mode === 'child' ? 'leaf' : 'child', marker, stdio, detached],
    { cwd: require('node:path').dirname(process.cwd()), stdio, detached: detached === 'true' });
  child.unref();
  const ready = setInterval(() => {
    if (mode !== 'hold' && fs.existsSync(marker)) {
      clearInterval(ready);
      process.exit(0);
    }
  }, 10);
} else if (mode === 'timeout') {
  fs.writeFileSync(marker, String(process.pid));
  setTimeout(() => {}, 15000);
} else if (mode === 'output') {
  process.stdout.write(Buffer.from([0, 255, 13, 10, 34, 127]));
  process.stderr.write(Buffer.from([110, 0, 122, 10]));
} else if (mode === 'oversized') {
  process.stdout.write(Buffer.alloc(1048576, 97));
  process.stderr.write(Buffer.alloc(1048576, 98));
} else if (mode === 'input') {
  process.stdin.pipe(process.stdout);
} else if (mode === 'temp') {
  process.stdout.write(process.env.TMPDIR ?? '<unset>');
} else {
  process.exit(Number(mode));
}
'@)

function Assert-Stopped([string]$Marker) {
    if (-not [IO.File]::Exists($Marker)) { throw 'The fixture child did not start.' }
    $child = Get-Process -Id ([int][IO.File]::ReadAllText($Marker)) -ErrorAction SilentlyContinue
    if ($null -ne $child) {
        try { if (-not $child.WaitForExit(500)) { throw 'The owned fixture child was still running.' } }
        finally { $child.Dispose() }
    }
}

function Assert-Measurement([string]$Name, [string]$Mode, [string]$Phase, [string]$Status,
        [int]$Timeout, [string]$Stdio = 'ignore', [switch]$Capture, [switch]$Detached) {
    $marker = Join-Path $fixture "$Name.pid"
    $claim = if ($Capture) { 'fixture-claim.json' } else { '' }
    $measurement = [ordered]@{
        toolPath = $node
        # libuv normally owns non-detached children in its own kill-on-close
        # job on Windows, which would hide a missing job in the measurement.
        arguments = @($script, $Mode, $marker, $Stdio, ($IsWindows -or $Detached).ToString().ToLowerInvariant())
        phase = 'running'
        result = 'NOT_RUN'
        exitCode = $null
        cause = ''
        finishedAtUnixMs = $null
    }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    & $verification { Invoke-ContinuityMeasurement $args[0] $args[1] $args[2] $args[3] } @{ root = $fixture } $measurement $Timeout $claim
    if ($measurement.phase -cne $Phase -or $measurement.result -cne $Status -or -not $measurement.finishedAtUnixMs) {
        throw "$Name expected $Phase/$Status, got $($measurement.phase)/$($measurement.result) ($($measurement.cause))."
    }
    if ($Phase -eq 'interrupted' -and ($null -ne $measurement.exitCode -or $measurement.Contains('stdoutSha256'))) {
        throw "$Name supplied completed exit or stdout evidence despite interruption."
    }
    if (($Mode -eq 'parent' -and $measurement.cause -cne 'process-descendants-outlived-parent') -or
        ($Mode -eq 'timeout' -and $measurement.cause -cne 'timeout')) {
        throw "$Name recorded an unexpected cause of $($measurement.cause)."
    }
    if ($Mode -in @('parent', 'timeout')) { Assert-Stopped $marker }
    if ($Mode -eq 'parent') {
        Assert-Stopped "$marker.parent"
        Assert-Stopped "$marker.child"
    }
    if ($clock.ElapsedMilliseconds -gt ($Timeout * 1000 + 12000)) { throw "$Name exceeded its bounded return." }
    Write-Host "PASS $Name ($($clock.ElapsedMilliseconds) ms)"
}

function Assert-Output {
    $runner = Join-Path $repo 'scripts/shared/ControlledProcess.psm1'
    Import-Module $runner
    foreach ($mode in @('output', 'oversized')) {
        $info = [Diagnostics.ProcessStartInfo]::new($node)
        $info.WorkingDirectory = $fixture
        $info.UseShellExecute = $false
        $info.RedirectStandardOutput = $true
        $info.RedirectStandardError = $true
        $info.ArgumentList.Add($script)
        $info.ArgumentList.Add($mode)
        $result = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 5 -StdoutLimit 128 -StderrLimit 128
        if ($result.State -cne 'Finished' -or $result.ExitCode -ne 0) { throw "$mode did not exit normally." }
        if ($mode -eq 'output') {
            if (($result.Stdout -join ',') -cne '0,255,13,10,34,127' -or ($result.Stderr -join ',') -cne '110,0,122,10') {
                throw 'Controlled collection changed binary stdout or stderr.'
            }
        }
        elseif (-not $result.StdoutOverflow -or -not $result.StderrOverflow -or $result.Stdout -or $result.Stderr) {
            throw 'The capture limit did not reject oversized stdout and stderr without aborting the process.'
        }
        Write-Host "PASS $mode"
    }
}

function Assert-PipelineCancellation {
    $runner = Join-Path $repo 'scripts/shared/ControlledProcess.psm1'
    $marker = Join-Path $fixture 'cancellation.pid'
    $pipeline = [PowerShell]::Create()
    try {
        $null = $pipeline.AddScript({
            param($WorkerModule, $Executable, $FixtureScript, $Marker)
            $ErrorActionPreference = 'Stop'
            Import-Module $WorkerModule
            $info = [Diagnostics.ProcessStartInfo]::new($Executable)
            $info.WorkingDirectory = [IO.Path]::GetDirectoryName($FixtureScript)
            $info.UseShellExecute = $false
            $info.RedirectStandardOutput = $true
            foreach ($arg in @($FixtureScript, 'hold', $Marker, 'inherit', 'true')) { $info.ArgumentList.Add($arg) }
            Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 25 -StdoutLimit 128
        }.ToString()).AddArgument($runner).AddArgument($node).AddArgument($script).AddArgument($marker)
        $pending = $pipeline.BeginInvoke()
        $launch = [Diagnostics.Stopwatch]::StartNew()
        while (-not [IO.File]::Exists($marker) -and -not $pending.IsCompleted -and $launch.ElapsedMilliseconds -lt 14000) {
            Start-Sleep -Milliseconds 20
        }
        if (-not [IO.File]::Exists($marker) -or $pending.IsCompleted) { throw 'The cancellation fixture did not establish a running tree.' }
        $stop = [Diagnostics.Stopwatch]::StartNew()
        $pipeline.Stop()
        try { $null = $pipeline.EndInvoke($pending); throw 'The controlled pipeline completed despite cancellation.' }
        catch [System.Management.Automation.PipelineStoppedException] { }
        Assert-Stopped $marker
        Assert-Stopped "$marker.child"
        Assert-Stopped "$marker.hold"
        if ($stop.ElapsedMilliseconds -gt 8000) { throw 'Cancellation cleanup exceeded the return bound.' }
        Write-Host "PASS pipeline-cancellation ($($stop.ElapsedMilliseconds) ms)"
    }
    finally { $pipeline.Dispose() }
}

function Assert-Input {
    Import-Module (Join-Path $repo 'scripts/shared/ControlledProcess.psm1')
    $payload = [byte[]]@(0, 255, 13, 10, 127, 0)
    $info = [Diagnostics.ProcessStartInfo]::new($node)
    $info.WorkingDirectory = $fixture
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardInput = $true
    $info.ArgumentList.Add($script)
    $info.ArgumentList.Add('input')
    $result = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 5 -StdoutLimit 128 -InputBytes $payload
    if ($result.State -cne 'Finished' -or $result.ExitCode -ne 0 -or
        ($result.Stdout -join ',') -cne ($payload -join ',')) {
        throw 'Controlled stdin did not deliver exact bytes followed by EOF.'
    }

    $marker = Join-Path $fixture 'blocked-input.pid'
    $info.ArgumentList[1] = 'timeout'
    $info.ArgumentList.Add($marker)
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $result = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 1 -InputBytes ([byte[]]::new(4MB))
    if ($result.State -cne 'TimedOut' -or $null -ne $result.ExitCode -or $clock.ElapsedMilliseconds -gt 12000) {
        throw "The blocked stdin writer did not stop within the bound ($($result.State))."
    }
    Assert-Stopped $marker
    Write-Host 'PASS exact stdin, EOF and blocked stdin cleanup'
}


function Assert-LinuxStartupCancellation {
    if (!$IsLinux -and !$IsMacOS) { return }
    $module = Import-Module (Join-Path $repo 'scripts/shared/ControlledProcess.psm1') -PassThru
    $runner = & $module { Get-ProcessRunner }
    $worker = Join-Path $fixture 'slow-worker.ps1'
    $marker = Join-Path $fixture 'startup-cancellation.pid'
    $targetMarker = Join-Path $fixture 'startup-target.pid'
    [IO.File]::WriteAllText($worker, {
        param([string]$PipeName)
        [IO.File]::WriteAllText((Join-Path $PSScriptRoot 'startup-cancellation.pid'), [string]$PID)
        # Remain in bootstrap until after the controller must return.
        Start-Sleep -Seconds 12
    }.ToString())
    $info = [Diagnostics.ProcessStartInfo]::new($node)
    $info.WorkingDirectory = $fixture
    $info.UseShellExecute = $false
    foreach ($arg in @($script, 'timeout', $targetMarker)) { $info.ArgumentList.Add($arg) }
    $operation = $runner.Type::new($info, 15, 128, 128, (Join-Path $PSHOME 'pwsh'),
        $worker, $runner.Name, $runner.WorkerAssembly, $null)
    try {
        $startup = [Diagnostics.Stopwatch]::StartNew()
        while (![IO.File]::Exists($marker) -and !$operation.IsCompleted -and $startup.Elapsed.TotalSeconds -lt 6) {
            Start-Sleep -Milliseconds 20
        }
        if (![IO.File]::Exists($marker) -or $operation.IsCompleted) { throw 'The startup cancellation fixture did not establish a worker.' }
        $operation.Cancel()
        $result = $operation.GetResult()
        if ($result.State -cne 'Cancelled' -or [IO.File]::Exists($targetMarker)) {
            throw "Expected cancellation before target launch, got $($result.State)."
        }
        Assert-Stopped $marker
        Write-Host 'PASS Unix startup cancellation'
    }
    finally { $operation.Dispose() }
}

function Assert-LongLinuxTemp {
    if ($IsWindows) { Write-Host 'NOT_RUN long-unix-temp (Unix socket path fixture)'; return }
    $longTemp = Join-Path $fixture ('temp-' + ('a' * 90))
    $null = [IO.Directory]::CreateDirectory($longTemp)
    $probe = Join-Path $fixture 'long-linux-temp.ps1'
    [IO.File]::WriteAllText($probe, {
        param($Module, $Executable, $FixtureScript)
        $ErrorActionPreference = 'Stop'
        Import-Module $Module
        $info = [Diagnostics.ProcessStartInfo]::new($Executable)
        $info.WorkingDirectory = [IO.Path]::GetDirectoryName($FixtureScript)
        $info.UseShellExecute = $false
        $info.RedirectStandardOutput = $true
        $info.ArgumentList.Add($FixtureScript)
        $info.ArgumentList.Add('temp')
        $result = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 5 -StdoutLimit 4096
        if ($result.State -cne 'Finished' -or $result.ExitCode -ne 0) {
            throw "Controlled process with long TMPDIR returned $($result.State)."
        }
        if ([Text.Encoding]::UTF8.GetString($result.Stdout) -cne $env:TMPDIR) {
            throw 'The controlled process did not inherit the original long TMPDIR.'
        }
    }.ToString())
    $hostInfo = [Diagnostics.ProcessStartInfo]::new((Join-Path $PSHOME 'pwsh'))
    $hostInfo.WorkingDirectory = $fixture
    $hostInfo.UseShellExecute = $false
    $hostInfo.Environment['TMPDIR'] = $longTemp
    $module = Join-Path $repo 'scripts/shared/ControlledProcess.psm1'
    foreach ($arg in @('-NoLogo', '-NoProfile', '-File', $probe, $module, $node, $script)) {
        $hostInfo.ArgumentList.Add($arg)
    }
    $hostProcess = [Diagnostics.Process]::Start($hostInfo)
    try {
        if (-not $hostProcess.WaitForExit(35000)) { throw 'The long TMPDIR fixture exceeded bounded return.' }
        if ($hostProcess.ExitCode -ne 0) { throw "The long TMPDIR fixture failed (exit $($hostProcess.ExitCode))." }
        Write-Host 'PASS long-linux-temp'
    }
    finally {
        if (-not $hostProcess.HasExited) { $hostProcess.Kill($true); $null = $hostProcess.WaitForExit(5000) }
        $hostProcess.Dispose()
        [IO.Directory]::Delete($longTemp)
    }
}

$unrelated = [Diagnostics.Process]::Start($node, '-e "setTimeout(() => {}, 60000)"')
try {
    Assert-Measurement 'parent-exits-before-grandchild' parent interrupted NOT_RUN 5
    Assert-Measurement 'grandchild-inherits-stdout' parent interrupted NOT_RUN 5 -Stdio inherit -Capture
    if ($IsMacOS) { Write-Host 'NOT_RUN detached-grandchild (Darwin supervision requires group membership)' }
    else { Assert-Measurement 'detached-grandchild' parent interrupted NOT_RUN 5 -Detached }
    Assert-Measurement 'timeout' timeout interrupted NOT_RUN 1
    Assert-Measurement 'normal-exit' 0 finished PASS 5
    Assert-Measurement 'failure-exit' 7 finished FAIL 5
    Assert-Output
    Assert-Input
    Assert-PipelineCancellation
    Assert-LinuxStartupCancellation
    Assert-LongLinuxTemp
    if ($unrelated.HasExited) { throw 'Controlled execution stopped an unrelated process.' }
    Write-Host 'PASS unrelated-process'
}
finally {
    if (-not $unrelated.HasExited) { $unrelated.Kill(); $null = $unrelated.WaitForExit(5000) }
    $unrelated.Dispose()
    foreach ($entry in [IO.Directory]::EnumerateFiles($fixture)) { [IO.File]::Delete($entry) }
    [IO.Directory]::Delete($fixture)
}
