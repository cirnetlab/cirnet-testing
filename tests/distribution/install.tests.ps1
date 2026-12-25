#requires -Version 7.0
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$install = Join-Path $repo 'scripts/install.ps1'
$restore = Join-Path $repo 'scripts/restore.ps1'
$verify = Join-Path $repo 'scripts/verify-install.ps1'
Import-Module (Join-Path $repo 'scripts/shared/Bundle.psm1')
$testRoot = Resolve-CirnetPath -Root ([IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath([IO.Path]::GetTempPath()))) -Relative 'toolkit-tests'
$session = Resolve-CirnetPath -Root $testRoot -Relative ('installer-' + [guid]::NewGuid().ToString('N'))
$defaults = 'cirnet-implementation', 'cirnet-debugging', 'cirnet-verification'
$transactionArtifactPattern = '^\.cirnet-(?:pending-.+\.json|.+\.(?:stage|undo))(?:\.(?:displaced|rollback)-[0-9a-f]{32}(?:\.publish)?)?(?:\.retired-[0-9a-f]{32})?$'
$script:assertionCount = 0
$script:platformSkips = 0

function Write-Fixture([string]$Path, [string]$Text) {
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Path))
    [IO.File]::WriteAllText($Path, $Text)
}

function New-Bundle([string]$Version, [string]$Baseline = "# CIRNET $Version`n") {
    $root = Join-Path $session "bundle $Version"
    Write-Fixture (Join-Path $root 'AGENTS.md') $Baseline
    Write-Fixture (Join-Path $root 'LICENSE') "Fixture license`n"
    Write-Fixture (Join-Path $root 'THIRD_PARTY_NOTICES.md') "# Fixture notices`n"
    foreach ($name in ($defaults + 'cirnet-extra')) {
        Write-Fixture (Join-Path $root "skills/$name/SKILL.md") "---`nname: $name`ndescription: Use for this fixture skill.`n---`n# $name $Version`n`n[Note](references/note.md)`n"
        Write-Fixture (Join-Path $root "skills/$name/references/note.md") "# Fixture reference $Version`n"
    }
    $files = foreach ($file in Get-ChildItem -LiteralPath $root -Recurse -File) {
        [ordered]@{
            path = [IO.Path]::GetRelativePath($root, $file.FullName).Replace('\', '/')
            sha256 = (Get-FileHash -LiteralPath $file.FullName).Hash.ToLowerInvariant()
        }
    }
    Write-Fixture (Join-Path $root 'bundle.json') (([ordered]@{
        format = 1; version = $Version; revision = ('a' * 40); dirty = $false; files = @($files)
    } | ConvertTo-Json -Depth 5) + "`n")
    $root
}

function Assert-Equal($Actual, $Expected, [string]$Message) {
    if ($Actual -cne $Expected) { throw "$Message`nExpected: $Expected`nActual: $Actual" }
    $script:assertionCount++
}

function Assert-Fails([scriptblock]$Action, [string]$Pattern) {
    try { & $Action | Out-Null }
    catch {
        if ($_ -match $Pattern) { $script:assertionCount++; return }
        throw "Expected failure matching '$Pattern', got '$_'."
    }
    throw "Expected failure matching '$Pattern'."
}

function Get-Snapshot([string]$Root) {
    if (Test-Path -LiteralPath $Root) {
        (Get-ChildItem -LiteralPath $Root -Force -Recurse | Sort-Object FullName | ForEach-Object {
            $part = [IO.Path]::GetRelativePath($Root, $_.FullName)
            if ($_.PSIsContainer) { "directory $part" }
            else { "$part $($_.LastWriteTimeUtc.Ticks) $((Get-FileHash -LiteralPath $_.FullName).Hash)" }
        }) -join "`n"
    }
}

function Get-Backups([string]$Root, [string]$Agent) {
    Get-ChildItem -LiteralPath (Join-Path $Root ".cirnet-toolkit/$($Agent.ToLowerInvariant())/backups") -Recurse -File -Filter receipt.json
}

function Set-FixtureReceipt([string]$Path, [string]$Contents) {
    [IO.File]::WriteAllText($Path, $Contents)
    $digest = Join-Path (Split-Path $Path) 'receipt.sha256'
    [IO.File]::WriteAllText($digest, (Get-CirnetHash -Path $Path))
}

function Start-TransactionWorker($Arguments, [int]$PauseAfter = -1, [switch]$Fail, [string]$Boundary = 'Set-Change', [string]$BoundaryPath, [byte[]]$FirstEdit) {
    $config = Join-Path $session ('worker-' + [guid]::NewGuid().ToString('N') + '.json')
    $ready = "$config.ready"
    $release = "$config.release"
    Write-Fixture $config (@{
        Arguments = $Arguments; PauseAfter = $PauseAfter; Ready = $ready; Release = $release; Fail = [bool]$Fail
        Boundary = $Boundary; BoundaryPath = $BoundaryPath; FirstEdit = $FirstEdit
        Module = Join-Path $repo 'scripts/distribution/InstallSupport.psm1'
    } | ConvertTo-Json -Depth 6)
    $workerScript = Join-Path $session 'worker.ps1'
    if (-not [IO.File]::Exists($workerScript)) {
        Write-Fixture $workerScript @'
param([string]$Config)
$ErrorActionPreference = 'Stop'
$data = Get-Content -LiteralPath $Config -Raw | ConvertFrom-Json -AsHashtable
if ($data.PauseAfter -ge 0) {
    $module = Import-Module $data.Module -PassThru
    & $module {
        param($Options)
        $script:fixtureOptions = $Options
        $script:fixtureApplied = 0
        $script:fixturePaused = $false
        $script:fixtureSetChange = (Get-Item Function:Set-Change).ScriptBlock
        $script:fixtureReadBytes = (Get-Item Function:Read-FileBytes).ScriptBlock
        $script:fixtureClearMarkers = (Get-Item Function:Clear-TransactionMarkers -ErrorAction SilentlyContinue).ScriptBlock
        function script:Wait-FixtureBoundary {
            if (-not $script:fixturePaused) {
                $script:fixturePaused = $true
                [IO.File]::WriteAllText($script:fixtureOptions.Ready, [string]$PID)
                $limit = [Diagnostics.Stopwatch]::StartNew()
                while (-not [IO.File]::Exists($script:fixtureOptions.Release)) {
                    if ($limit.Elapsed.TotalSeconds -ge 30) { throw 'Timed out at fixture boundary.' }
                    Start-Sleep -Milliseconds 25
                }
                if ($script:fixtureOptions.Fail) { throw 'Injected write failure.' }
            }
        }
        function script:Set-Change($Entry) {
            if ($script:fixtureApplied -eq $script:fixtureOptions.PauseAfter) {
                if ($script:fixtureOptions.Boundary -eq 'Set-Change') { Wait-FixtureBoundary }
                elseif ($script:fixtureOptions.Boundary -in @('Undo-Change', 'Assert-RollbackCapture')) {
                    throw 'Injected write failure before rollback.'
                }
                elseif ($script:fixtureOptions.Boundary -eq 'Assert-ReplacedBytes') {
                    [IO.File]::WriteAllBytes($Entry.Path, [byte[]]$script:fixtureOptions.FirstEdit)
                }
            }
            & $script:fixtureSetChange $Entry
            $script:fixtureApplied++
        }
        function script:Read-FileBytes([string]$Path) {
            $bytes = & $script:fixtureReadBytes $Path
            if ($Path -clike $script:fixtureOptions.BoundaryPath -and
                $script:fixtureOptions.Boundary -ne 'Set-Change' -and
                (Get-PSCallStack)[1].FunctionName -eq $script:fixtureOptions.Boundary) {
                Wait-FixtureBoundary
            }
            if ($null -ne $bytes) { return ,$bytes }
        }
        if ($script:fixtureOptions.Boundary -in @('LinuxBeforeExchange', 'LinuxAfterExchange')) {
            $script:fixtureLinuxRename = (Get-Item Function:Invoke-UnixRename).ScriptBlock
            function script:Invoke-UnixRename([string]$Source, [string]$Destination, [switch]$Exchange) {
                $selected = $Exchange -and $Destination -ceq $script:fixtureOptions.BoundaryPath
                if ($selected -and $script:fixtureOptions.Boundary -eq 'LinuxBeforeExchange') { Wait-FixtureBoundary }
                & $script:fixtureLinuxRename $Source $Destination -Exchange:$Exchange
                if ($selected -and $script:fixtureOptions.Boundary -eq 'LinuxAfterExchange') { Wait-FixtureBoundary }
            }
        }
        if ($script:fixtureOptions.Boundary -in @('WindowsAfterCapture', 'WindowsBeforePublish')) {
            $script:fixtureMoveTransactionFile = (Get-Item Function:Move-TransactionFile).ScriptBlock
            function script:Move-TransactionFile([string]$Source, [string]$Destination) {
                if ($script:fixtureOptions.Boundary -eq 'WindowsBeforePublish' -and $Source.EndsWith('.publish') -and
                    $Destination -ceq $script:fixtureOptions.BoundaryPath) { Wait-FixtureBoundary }
                & $script:fixtureMoveTransactionFile $Source $Destination
                if ($script:fixtureOptions.Boundary -eq 'WindowsAfterCapture' -and $Destination.EndsWith('.publish') -and
                    $Source -ceq $script:fixtureOptions.BoundaryPath) { Wait-FixtureBoundary }
            }
        }
        if ($script:fixtureClearMarkers) {
            function script:Clear-TransactionMarkers($Entries, $Marker) {
                if ($script:fixtureOptions.Boundary -eq 'Set-Change' -and $script:fixtureApplied -eq $script:fixtureOptions.PauseAfter) {
                    Wait-FixtureBoundary
                }
                & $script:fixtureClearMarkers $Entries $Marker
            }
        }
    } $data
}
$arguments = $data.Arguments
$scriptPath = $arguments.Script
$arguments.Remove('Script')
try { & $scriptPath @arguments }
catch {
    # Assertions need the original message before the host wraps and colors it.
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 1
}
'@
    }
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = (Get-Process -Id $PID).Path
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    foreach ($argument in @('-NoProfile', '-NonInteractive', '-File', $workerScript, $config)) { $start.ArgumentList.Add($argument) }
    $process = [Diagnostics.Process]::Start($start)
    [pscustomobject]@{
        Process = $process; Ready = $ready; Release = $release
        Stdout = $process.StandardOutput.ReadToEndAsync(); Stderr = $process.StandardError.ReadToEndAsync()
    }
}

function Complete-TransactionWorker($Worker, [switch]$Terminate) {
    if ($Terminate -and -not $Worker.Process.HasExited) { $Worker.Process.Kill() }
    if (-not $Worker.Process.WaitForExit(15000)) {
        $Worker.Process.Kill()
        throw 'Installer fixture process exceeded 15 seconds.'
    }
    [pscustomobject]@{
        ExitCode = $Worker.Process.ExitCode
        Output = $Worker.Stdout.GetAwaiter().GetResult() + $Worker.Stderr.GetAwaiter().GetResult()
    }
}

function Wait-TransactionBoundary($Worker) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while (-not [IO.File]::Exists($Worker.Ready)) {
        if ($Worker.Process.HasExited) { throw "Worker exited before its transaction boundary: $((Complete-TransactionWorker $Worker).Output)" }
        if ($timer.Elapsed.TotalSeconds -ge 10) { throw 'Installer fixture never reached its transaction boundary.' }
        Start-Sleep -Milliseconds 25
    }
}

function Get-DestinationHashes([string]$Root) {
    if (-not [IO.Directory]::Exists($Root)) { return '' }
    (Get-ChildItem -LiteralPath $Root -Recurse -Force -File | Sort-Object FullName | ForEach-Object {
        $relative = [IO.Path]::GetRelativePath($Root, $_.FullName).Replace('\', '/')
        if ($relative -notmatch '^\.cirnet-toolkit/[^/]+/backups/' -and $_.Name -notmatch $transactionArtifactPattern) {
            "$relative $((Get-FileHash -LiteralPath $_.FullName).Hash)"
        }
    }) -join "`n"
}

function Test-InterruptedInstall([int]$PauseAfter, [switch]$WithConflicts, [switch]$WithoutBaseline) {
    $root = Join-Path $session "recovery-$PauseAfter"
    $client = Join-Path $root '.codex'
    $userFile = Join-Path $client 'AGENTS.md'
    if (-not $WithoutBaseline) {
        Write-Fixture $userFile "# Personal baseline`r`nPreserve my bytes."
        if ($PauseAfter -gt 1) { & $install -Source $bundle -Agent Codex -HomeRoot $root -Apply | Out-Null }
    }
    $before = Get-DestinationHashes $root
    $worker = Start-TransactionWorker @{ Script = $install; Source = $next; Agent = 'Codex'; HomeRoot = $root; Apply = $true } $PauseAfter
    try {
        Wait-TransactionBoundary $worker
        $receipt = (Get-Backups $root 'Codex' | Where-Object {
            (Get-Content -LiteralPath $_.FullName -Raw | ConvertFrom-Json).version -eq '0.5.0'
        }).FullName
        Assert-Equal ([IO.File]::Exists($receipt)) $true 'Recovery requires a published receipt before the first write.'
        $mixed = Get-DestinationHashes $root
        Assert-Equal ($mixed -cne $before) ($PauseAfter -gt 0) 'Worker did not reach the requested destination state.'
        $null = Complete-TransactionWorker $worker -Terminate
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }

    if ($WithConflicts) {
        $receiptText = [IO.File]::ReadAllText($receipt)
        [IO.File]::WriteAllText($receipt, $receiptText + ' ')
        $snapshot = Get-Snapshot $root
        Assert-Fails { & $restore -Backup $receipt -Agent Codex -HomeRoot $root -Apply -RecoverInterrupted } 'integrity|receipt hash'
        Assert-Equal (Get-Snapshot $root) $snapshot 'Corrupt receipt changed destinations or recovery files.'
        [IO.File]::WriteAllText($receipt, $receiptText)

        $backup = Get-ChildItem -LiteralPath (Split-Path $receipt) -Filter 'file-*.bin' | Select-Object -First 1
        $bytes = [IO.File]::ReadAllBytes($backup.FullName)
        [IO.File]::AppendAllText($backup.FullName, 'corrupt')
        $snapshot = Get-Snapshot $root
        Assert-Fails { & $restore -Backup $receipt -Agent Codex -HomeRoot $root -Apply -RecoverInterrupted } 'backup|hash'
        Assert-Equal (Get-Snapshot $root) $snapshot 'Corrupt backup changed destinations or recovery files.'
        [IO.File]::WriteAllBytes($backup.FullName, $bytes)

        $otherClient = Join-Path $session 'foreign codex root'
        $snapshot = Get-Snapshot $root
        Assert-Fails { & $restore -Backup $receipt -Agent Codex -HomeRoot $root -CodexHome $otherClient -Apply -RecoverInterrupted } 'root mismatch'
        Assert-Equal (Get-Snapshot $root) $snapshot 'Foreign receipt changed destinations or recovery files.'
        Assert-Equal (Test-Path -LiteralPath $otherClient) $false 'Foreign receipt created a client directory.'

        $afterBaseline = [IO.File]::ReadAllBytes($userFile)
        [IO.File]::AppendAllText($userFile, "`nUnrelated external edit.")
        $snapshot = Get-Snapshot $root
        Assert-Fails { & $restore -Backup $receipt -Agent Codex -HomeRoot $root -Apply -RecoverInterrupted } 'conflict|external'
        Assert-Equal (Get-Snapshot $root) $snapshot 'Recovery overwrote a later external edit.'
        [IO.File]::Delete($userFile)
        $snapshot = Get-Snapshot $root
        Assert-Fails { & $restore -Backup $receipt -Agent Codex -HomeRoot $root -Apply -RecoverInterrupted } 'conflict|external'
        Assert-Equal (Get-Snapshot $root) $snapshot 'Recovery accepted a missing previously existing baseline.'
        [IO.File]::WriteAllBytes($userFile, $afterBaseline)

        $worker = Start-TransactionWorker @{
            Script = $restore; Backup = $receipt; Agent = 'Codex'; HomeRoot = $root
            Apply = $true; RecoverInterrupted = $true
        } 1
        try {
            Wait-TransactionBoundary $worker
            Assert-Equal ((Get-DestinationHashes $root) -cne $before) $true 'The second interruption fixture should still have mixed destinations.'
            $null = Complete-TransactionWorker $worker -Terminate
        } finally {
            if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
            $worker.Process.Dispose()
        }
    }

    $snapshot = Get-Snapshot $root
    & $restore -Backup $receipt -Agent Codex -HomeRoot $root -RecoverInterrupted | Out-Null
    & $restore -Backup $receipt -Agent Codex -HomeRoot $root -Apply -WhatIf -RecoverInterrupted | Out-Null
    Assert-Equal (Get-Snapshot $root) $snapshot 'Recovery preview or WhatIf changed files.'
    & $restore -Backup $receipt -Agent Codex -HomeRoot $root -Apply -RecoverInterrupted | Out-Null
    Assert-Equal (Get-DestinationHashes $root) $before 'Recovery did not reproduce the pre-install bytes and ownership.'
    $artifacts = @(Get-ChildItem -LiteralPath $root -Force -Recurse -File | Where-Object Name -match $transactionArtifactPattern)
    Assert-Equal $artifacts.Count 0 'Recovery left transaction artifacts whose bytes matched the recorded transaction.'
    $snapshot = Get-Snapshot $root
    & $restore -Backup $receipt -Agent Codex -HomeRoot $root -Apply -RecoverInterrupted | Out-Null
    Assert-Equal (Get-Snapshot $root) $snapshot 'Repeated recovery was not a no-op.'
}

function Test-TransactionContention([switch]$WithRestore, [switch]$SharedClient) {
    $root = Join-Path $session "contention-$WithRestore-$SharedClient"
    $firstHome = Join-Path $root 'first'
    $secondHome = if ($SharedClient) { Join-Path $root 'second' } else { $firstHome }
    $client = Join-Path $root 'shared client'
    $baseline = Join-Path $client 'AGENTS.md'
    $firstArgs = @{ Agent = 'Codex'; HomeRoot = $firstHome; CodexHome = $client; Apply = $true }
    $secondArgs = @{ Agent = 'Codex'; HomeRoot = $secondHome; CodexHome = $client; Apply = $true }
    if ($WithRestore) {
        & $install -Source $bundle @secondArgs | Out-Null
        $existingReceipt = (Get-Backups $secondHome 'Codex').FullName
        $contenderArgs = @{ Script = $restore; Backup = $existingReceipt }
    } else {
        Write-Fixture $baseline "# Personal baseline`n"
        $contenderArgs = @{ Script = $install; Source = $bundle }
    }
    $first = Start-TransactionWorker ($firstArgs + @{ Script = $install; Source = $next }) 1
    $contender = $null
    try {
        Wait-TransactionBoundary $first
        $snapshot = Get-Snapshot $root
        $timer = [Diagnostics.Stopwatch]::StartNew()
        $contender = Start-TransactionWorker ($secondArgs + $contenderArgs + @{ LockTimeoutSeconds = 1 })
        $result = Complete-TransactionWorker $contender
        Assert-Equal ($result.ExitCode -ne 0 -and $result.Output -match 'timed out.+transaction|transaction.+timed out') $true "Contender did not report bounded transaction contention. $($result.Output)"
        Assert-Equal ($timer.Elapsed.TotalSeconds -lt 8) $true 'Lock timeout exceeded its test budget.'
        Assert-Equal (Get-Snapshot $root) $snapshot 'A contending transaction changed files or receipts while the writer held the lock.'
        if ($WithRestore) {
            Write-Fixture $first.Release 'continue'
            $completed = Complete-TransactionWorker $first
            Assert-Equal $completed.ExitCode 0 "Holding installer did not complete: $($completed.Output)"
            Assert-Fails { & $restore -Backup $existingReceipt @secondArgs } 'conflict|changed'
            $latest = (Get-Backups $firstHome 'Codex' | Where-Object FullName -CNE $existingReceipt).FullName
            & $restore -Backup $latest @firstArgs | Out-Null
            & $verify -Source $bundle -Agent Codex -HomeRoot $secondHome -CodexHome $client | Out-Null
        } else {
            $null = Complete-TransactionWorker $first -Terminate
            $receipt = (Get-Backups $firstHome 'Codex').FullName
            $snapshot = Get-Snapshot $root
            Assert-Fails { & $install -Source $bundle @secondArgs -LockTimeoutSeconds 1 } 'pending CIRNET transaction'
            Assert-Equal (Get-Snapshot $root) $snapshot 'A later install superseded an interrupted transaction.'
            & $restore -Backup $receipt @firstArgs -RecoverInterrupted -LockTimeoutSeconds 1 | Out-Null
            & $install -Source $bundle @secondArgs -LockTimeoutSeconds 1 | Out-Null
            & $verify -Source $bundle -Agent Codex -HomeRoot $secondHome -CodexHome $client | Out-Null
        }
    } finally {
        foreach ($worker in @($contender, $first)) {
            if (-not $worker) { continue }
            if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
            $worker.Process.Dispose()
        }
    }
}

function Test-WriteBoundary([switch]$ExternalEdit) {
    $root = Join-Path $session "write-boundary-$ExternalEdit"
    $baseline = Join-Path $root '.codex/AGENTS.md'
    $parameters = @{ Agent = 'Codex'; HomeRoot = $root; Apply = $true }
    & $install -Source $bundle @parameters | Out-Null
    $before = Get-DestinationHashes $root
    $pauseAfter = if ($ExternalEdit) { 0 } else { 3 }
    $worker = Start-TransactionWorker ($parameters + @{ Script = $install; Source = $next }) $pauseAfter -Fail:(-not $ExternalEdit)
    try {
        Wait-TransactionBoundary $worker
        if ($ExternalEdit) {
            [IO.File]::AppendAllText($baseline, "`n# External change after revalidation.`n")
            $before = Get-DestinationHashes $root
        }
        Write-Fixture $worker.Release 'continue'
        $result = Complete-TransactionWorker $worker
        $expected = if ($ExternalEdit) { 'conflict|external' } else { 'Target changes rolled back \(3 files\)' }
        Assert-Equal ($result.ExitCode -ne 0 -and $result.Output -match $expected) $true "The expected transaction write failure did not occur: $($result.Output)"
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }
    Assert-Equal (Get-DestinationHashes $root) $before 'The transaction changed bytes that were supposed to survive a failed write.'
    if (-not $ExternalEdit) { & $install -Source $bundle @parameters | Out-Null }
}

function Assert-RetainedBytes([string]$Root, [byte[]]$Bytes) {
    $expected = [Convert]::ToBase64String($Bytes)
    $matches = @(Get-ChildItem -LiteralPath $Root -Recurse -Force -File | Where-Object {
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($_.FullName)) -ceq $expected
    })
    Assert-Equal ($matches.Count -gt 0) $true "Exact external bytes were lost from $Root."
}

function Test-RollbackDestinationRace([switch]$Created) {
    $root = Join-Path $session "rollback-race-$Created"
    $baseline = Join-Path $root '.codex/AGENTS.md'
    $parameters = @{ Agent = 'Codex'; HomeRoot = $root; Apply = $true }
    if (-not $Created) { Write-Fixture $baseline "Personal bytes`r`n" }
    $external = [byte[]](0xef, 0xbb, 0xbf, 0x78, 0x0d, 0x0a, 0xff)
    $worker = Start-TransactionWorker ($parameters + @{ Script = $install; Source = $next }) 1 -Boundary Undo-Change -BoundaryPath $baseline
    try {
        Wait-TransactionBoundary $worker
        [IO.File]::WriteAllBytes($baseline, $external)
        Write-Fixture $worker.Release 'continue'
        $result = Complete-TransactionWorker $worker
        Assert-RetainedBytes $root $external
        Assert-Equal ($result.ExitCode -ne 0 -and $result.Output -match 'rollback incomplete') $true "Expected explicit rollback conflict. $($result.Output)"
        $receipt = (Get-Backups $root 'Codex').FullName
        Assert-Equal ([IO.File]::Exists($receipt)) $true 'The receipt was lost after a rollback conflict.'
        $markers = @(Get-ChildItem -LiteralPath $root -Recurse -Force -File -Filter '.cirnet-pending-*.json')
        Assert-Equal ($markers.Count -gt 0) $true 'The rollback conflict cleared all pending markers.'
        Assert-Fails { & $restore -Backup $receipt @parameters -RecoverInterrupted } 'conflict|unexpected'
        Assert-RetainedBytes $root $external
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }
}

function Test-RecoveryArtifactConflict([ValidateSet('stage', 'undo')][string]$Artifact) {
    $root = Join-Path $session "recovery-artifact-$Artifact"
    Write-Fixture (Join-Path $root '.codex/AGENTS.md') "Personal bytes`r`n"
    $parameters = @{ Agent = 'Codex'; HomeRoot = $root; Apply = $true }
    $worker = Start-TransactionWorker ($parameters + @{ Script = $install; Source = $next }) 1
    try {
        Wait-TransactionBoundary $worker
        $null = Complete-TransactionWorker $worker -Terminate
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }
    $receipt = (Get-Backups $root 'Codex').FullName
    $path = (Get-ChildItem -LiteralPath $root -Recurse -Force -File -Filter ".cirnet-*.$Artifact" | Select-Object -First 1).FullName
    $known = [IO.File]::ReadAllBytes($path)
    $external = [byte[]](0x00, 0xff, 0x65, 0x0d, 0x0a)
    [IO.File]::WriteAllBytes($path, $external)
    $snapshot = Get-Snapshot $root
    Assert-Fails { & $restore -Backup $receipt @parameters -RecoverInterrupted } 'conflict|unexpected'
    Assert-Equal (Get-Snapshot $root) $snapshot 'Recovery changed files or markers while a transaction artifact was unresolved.'
    [IO.File]::WriteAllBytes($path, $known)
    & $restore -Backup $receipt @parameters -RecoverInterrupted | Out-Null
    Assert-Equal ([IO.File]::ReadAllText((Join-Path $root '.codex/AGENTS.md'))) "Personal bytes`r`n" 'Recovery after conflict resolution did not restore the original baseline.'
    $snapshot = Get-Snapshot $root
    & $restore -Backup $receipt @parameters -RecoverInterrupted | Out-Null
    Assert-Equal (Get-Snapshot $root) $snapshot 'Repeated recovery after conflict resolution was not a no-op.'
}

function Test-CleanupArtifactRace([switch]$Recreated) {
    $root = Join-Path $session "cleanup-artifact-race-$Recreated"
    $baseline = Join-Path $root '.codex/AGENTS.md'
    Write-Fixture $baseline "Personal bytes`r`n"
    $parameters = @{ Agent = 'Codex'; HomeRoot = $root; Apply = $true }
    $external = [byte[]](0x00, 0xff, 0x43, 0x0d, 0x0a)
    $boundary = if ($Recreated) { 'Assert-ArtifactHash' } else { 'Clear-KnownArtifact' }
    $pattern = if ($Recreated) { '.cirnet-*.undo.retired-*' } else { '.cirnet-*.undo' }
    $cleanupPath = Join-Path (Split-Path $baseline) $pattern
    $worker = Start-TransactionWorker ($parameters + @{ Script = $install; Source = $next }) 0 -Boundary $boundary -BoundaryPath $cleanupPath
    try {
        Wait-TransactionBoundary $worker
        $captured = (Get-ChildItem -LiteralPath (Split-Path $baseline) -Force -File -Filter $pattern).FullName
        $path = $captured -creplace '\.retired-[0-9a-f]{32}\z', ''
        [IO.File]::WriteAllBytes($path, $external)
        Write-Fixture $worker.Release 'continue'
        $result = Complete-TransactionWorker $worker
        Assert-RetainedBytes $root $external
        Assert-Equal ($result.ExitCode -ne 0 -and $result.Output -match 'conflict|unexpected') $true "Cleanup did not propagate an artifact conflict. $($result.Output)"
        $receipt = (Get-Backups $root 'Codex').FullName
        $markers = @(Get-ChildItem -LiteralPath $root -Recurse -Force -File -Filter '.cirnet-pending-*.json')
        Assert-Equal ($markers.Count -gt 0) $true 'Cleanup conflict cleared all pending markers.'
        Assert-Fails { & $restore -Backup $receipt @parameters -RecoverInterrupted } 'conflict|unexpected'
        Assert-RetainedBytes $root $external
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }
}

function Test-RecoveryDestinationRace {
    $root = Join-Path $session 'recovery-destination-race'
    $baseline = Join-Path $root '.codex/AGENTS.md'
    Write-Fixture $baseline "Personal bytes`r`n"
    $parameters = @{ Agent = 'Codex'; HomeRoot = $root; Apply = $true }
    & $install -Source $bundle @parameters | Out-Null
    $receipt = (Get-Backups $root 'Codex').FullName
    $first = [byte[]](0x00, 0xff, 0x31, 0x0d, 0x0a)
    $second = [byte[]](0x00, 0xff, 0x32, 0x0d, 0x0a)
    $worker = Start-TransactionWorker ($parameters + @{ Script = $restore; Backup = $receipt; RecoverInterrupted = $true }) 0 `
        -Boundary Assert-ReplacedBytes -BoundaryPath $baseline -FirstEdit $first
    try {
        Wait-TransactionBoundary $worker
        [IO.File]::WriteAllBytes($baseline, $second)
        Write-Fixture $worker.Release 'continue'
        $result = Complete-TransactionWorker $worker
        Assert-RetainedBytes $root $first
        Assert-RetainedBytes $root $second
        Assert-Equal ($result.ExitCode -ne 0 -and $result.Output -match 'conflict') $true "Recovery did not report concurrent edits. $($result.Output)"
        $markers = @(Get-ChildItem -LiteralPath $root -Recurse -Force -File -Filter '.cirnet-pending-*.json')
        Assert-Equal ($markers.Count -gt 0) $true 'A conflict during recovery cleared all pending markers.'
        Assert-Fails { & $restore -Backup $receipt @parameters -RecoverInterrupted } 'conflict|unexpected'
        Assert-RetainedBytes $root $first
        Assert-RetainedBytes $root $second
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }
}

function Test-InterruptedCapture([switch]$DuringRollback) {
    $root = Join-Path $session "interrupted-capture-$DuringRollback"
    $baseline = Join-Path $root '.codex/AGENTS.md'
    Write-Fixture $baseline "Personal bytes`r`n"
    $before = Get-DestinationHashes $root
    $parameters = @{ Agent = 'Codex'; HomeRoot = $root; Apply = $true }
    $boundary = if ($DuringRollback) { 'Assert-RollbackCapture' } else { 'Assert-ArtifactHash' }
    $suffix = if ($DuringRollback) { 'rollback' } else { 'retired' }
    $pauseAfter = if ($DuringRollback) { 1 } else { 0 }
    $captureName = ".cirnet-*.undo.$suffix-*"
    $worker = Start-TransactionWorker ($parameters + @{ Script = $install; Source = $next }) $pauseAfter `
        -Boundary $boundary -BoundaryPath (Join-Path (Split-Path $baseline) $captureName)
    try {
        Wait-TransactionBoundary $worker
        $capture = (Get-ChildItem -LiteralPath (Split-Path $baseline) -Force -File -Filter $captureName).FullName
        Assert-Equal ([IO.File]::Exists($capture)) $true 'Worker did not retain a capture at the interruption boundary.'
        $null = Complete-TransactionWorker $worker -Terminate
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }
    $receipt = (Get-Backups $root 'Codex').FullName
    & $restore -Backup $receipt @parameters -RecoverInterrupted | Out-Null
    Assert-Equal (Get-DestinationHashes $root) $before 'Recovery from a captured file changed the pre-install destinations.'
    $artifacts = @(Get-ChildItem -LiteralPath $root -Force -Recurse -File | Where-Object Name -match $transactionArtifactPattern)
    Assert-Equal $artifacts.Count 0 'Recovery left captured bytes that matched the receipt.'
    $snapshot = Get-Snapshot $root
    & $restore -Backup $receipt @parameters -RecoverInterrupted | Out-Null
    Assert-Equal (Get-Snapshot $root) $snapshot 'Repeated recovery from a captured file changed the fixture.'
}

function Test-InterruptedLinuxExchange([switch]$After) {
    $root = Join-Path $session "interrupted-linux-exchange-$After"
    $baseline = Join-Path $root '.codex/AGENTS.md'
    $personal = "Personal bytes`r`n"
    Write-Fixture $baseline $personal
    $before = Get-DestinationHashes $root
    $parameters = @{ Agent = 'Codex'; HomeRoot = $root; Apply = $true }
    $boundary = if ($After) { 'LinuxAfterExchange' } else { 'LinuxBeforeExchange' }
    $worker = Start-TransactionWorker ($parameters + @{ Script = $install; Source = $next }) 0 -Boundary $boundary -BoundaryPath $baseline
    try {
        Wait-TransactionBoundary $worker
        $capture = (Get-ChildItem -LiteralPath (Split-Path $baseline) -Force -File -Filter '.cirnet-*.undo.displaced-*').FullName
        Assert-Equal ([IO.File]::Exists($capture)) $true 'Linux exchange did not retain its prepared or displaced bytes.'
        Assert-Equal ([IO.File]::ReadAllText($baseline) -ceq $personal) (-not $After) 'The destination did not match the requested exchange boundary.'
        Assert-Equal ([IO.File]::ReadAllText($capture) -ceq $personal) ([bool]$After) 'The capture did not hold the other side of the exchange.'
        $null = Complete-TransactionWorker $worker -Terminate
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }
    $receipt = (Get-Backups $root 'Codex').FullName
    if ($After) {
        $known = [IO.File]::ReadAllBytes($capture)
        $external = [byte[]](0xff, 0x00, 0xef, 0x0d, 0x0a)
        [IO.File]::WriteAllBytes($capture, $external)
        $snapshot = Get-Snapshot $root
        Assert-Fails { & $restore -Backup $receipt @parameters -RecoverInterrupted } 'conflict|unexpected'
        Assert-RetainedBytes $root $external
        Assert-Equal (Get-Snapshot $root) $snapshot 'Recovery changed transaction artifacts after an exchange conflict.'
        [IO.File]::WriteAllBytes($capture, $known)
    }
    & $restore -Backup $receipt @parameters -RecoverInterrupted | Out-Null
    Assert-Equal (Get-DestinationHashes $root) $before 'Recovery across the Linux exchange changed pre-install bytes.'
    $artifacts = @(Get-ChildItem -LiteralPath $root -Force -Recurse -File | Where-Object Name -match $transactionArtifactPattern)
    Assert-Equal $artifacts.Count 0 'Recovery left exchange captures that matched the receipt.'
    $snapshot = Get-Snapshot $root
    & $restore -Backup $receipt @parameters -RecoverInterrupted | Out-Null
    Assert-Equal (Get-Snapshot $root) $snapshot 'Repeated Linux exchange recovery changed the fixture.'
}

function Test-WindowsPublication([switch]$AfterPrivateReplace, [switch]$ExternalAppearance) {
    $root = Join-Path $session "windows-publication-$AfterPrivateReplace-$ExternalAppearance"
    $baseline = Join-Path $root '.codex/AGENTS.md'
    $personal = "Personal bytes`r`n"
    Write-Fixture $baseline $personal
    $before = Get-DestinationHashes $root
    $parameters = @{ Agent = 'Codex'; HomeRoot = $root; Apply = $true }
    $boundary = if ($AfterPrivateReplace) { 'WindowsBeforePublish' } else { 'WindowsAfterCapture' }
    $worker = Start-TransactionWorker ($parameters + @{ Script = $install; Source = $next }) 0 -Boundary $boundary -BoundaryPath $baseline
    try {
        Wait-TransactionBoundary $worker
        Assert-Equal ([IO.File]::Exists($baseline)) $false 'Worker did not reach the empty public path during replacement.'
        $publication = (Get-ChildItem -LiteralPath (Split-Path $baseline) -Force -File -Filter '.cirnet-*.undo.displaced-*.publish').FullName
        Assert-Equal ([IO.File]::ReadAllText($publication) -ceq $personal) (-not $AfterPrivateReplace) 'The private publication did not match the requested boundary.'
        if ($ExternalAppearance) {
            $external = [byte[]](0x00, 0xff, 0x77, 0x0d, 0x0a)
            [IO.File]::WriteAllBytes($baseline, $external)
            Write-Fixture $worker.Release 'continue'
            $result = Complete-TransactionWorker $worker
            Assert-Equal ($result.ExitCode -ne 0) $true 'Publication unexpectedly replaced an external file.'
            Assert-Equal ([Convert]::ToBase64String([IO.File]::ReadAllBytes($baseline))) ([Convert]::ToBase64String($external)) 'Publication changed external destination bytes.'
            $receipt = (Get-Backups $root 'Codex').FullName
            Assert-Fails { & $restore -Backup $receipt @parameters -RecoverInterrupted } 'conflict|unexpected'
            [IO.File]::Move($baseline, (Join-Path $session 'windows-publication-external.bin'))
        } else { $null = Complete-TransactionWorker $worker -Terminate }
    } finally {
        if (-not $worker.Process.HasExited) { $null = Complete-TransactionWorker $worker -Terminate }
        $worker.Process.Dispose()
    }
    $receipt = (Get-Backups $root 'Codex').FullName
    & $restore -Backup $receipt @parameters -RecoverInterrupted | Out-Null
    Assert-Equal (Get-DestinationHashes $root) $before 'Recovery across Windows publication changed pre-install bytes.'
    $artifacts = @(Get-ChildItem -LiteralPath $root -Force -Recurse -File | Where-Object Name -match $transactionArtifactPattern)
    Assert-Equal $artifacts.Count 0 'Recovery left publication artifacts that matched the receipt.'
    $snapshot = Get-Snapshot $root
    & $restore -Backup $receipt @parameters -RecoverInterrupted | Out-Null
    Assert-Equal (Get-Snapshot $root) $snapshot 'Repeated Windows publication recovery changed the fixture.'
}

try {
    $bundle = New-Bundle '0.4.0'
    $next = New-Bundle '0.5.0'
    $fakeHome = Join-Path $session "profile $([char]0x0110)"
    $codexHome = Join-Path $session 'custom codex home'
    $baseline = Join-Path $codexHome 'AGENTS.md'
    $personal = "# Personal`r`n$([char]0x00e9) preferences"
    $personalBytes = [byte[]](@(0xef, 0xbb, 0xbf) + [Text.Encoding]::UTF8.GetBytes($personal))
    [void][IO.Directory]::CreateDirectory($codexHome)
    [IO.File]::WriteAllBytes($baseline, $personalBytes)
    Write-Fixture (Join-Path $codexHome 'AGENTS.override.md') "# Personal override`n"
    $overridePath = Join-Path $codexHome 'AGENTS.override.md'
    $overrideBytes = [IO.File]::ReadAllText($overridePath)
    $params = @{ Agent = 'Codex'; HomeRoot = $fakeHome; CodexHome = $codexHome }
    $before = Get-Snapshot $session
    & $install -Source $bundle @params -WarningAction SilentlyContinue | Out-Null
    & $install -Source $bundle @params -Apply -WhatIf -WarningAction SilentlyContinue | Out-Null
    Assert-Equal (Get-Snapshot $session) $before 'Preview or WhatIf changed a file.'

    $isolatedHome = Join-Path $session 'isolated home'
    $inheritedCodex = Join-Path $session 'inherited codex'
    $savedCodexHome = $env:CODEX_HOME
    try {
        $env:CODEX_HOME = $inheritedCodex
        & $install -Source $bundle -Agent Codex -HomeRoot $isolatedHome -Skills @() -Apply | Out-Null
        Assert-Equal (Test-Path -LiteralPath (Join-Path $isolatedHome '.codex/AGENTS.md')) $true 'Explicit HomeRoot did not isolate Codex.'
        Assert-Equal (Test-Path -LiteralPath $inheritedCodex) $false 'An inherited Codex home escaped the explicit HomeRoot.'
        Assert-Equal (Test-Path -LiteralPath (Join-Path $isolatedHome '.agents')) $false 'Baseline-only install created skill paths.'
    } finally { $env:CODEX_HOME = $savedCodexHome }
    & $install -Source $bundle @params -Apply -WarningAction SilentlyContinue | Out-Null
    $installed = [IO.File]::ReadAllBytes($baseline)
    Assert-Equal ([Convert]::ToHexString($installed[0..($personalBytes.Length - 1)])) ([Convert]::ToHexString($personalBytes)) 'Install changed personal bytes.'
    Assert-Equal ([IO.File]::ReadAllText($overridePath)) $overrideBytes 'Install changed Codex override.'
    Assert-Equal (@(Get-Backups $fakeHome 'Codex').Count) 1 'Expected one backup after fresh install.'
    $initialReceipt = (Get-Backups $fakeHome 'Codex').FullName
    foreach ($name in $defaults) {
        Assert-Equal (Test-Path -LiteralPath (Join-Path $fakeHome ".agents/skills/$name/references/note.md")) $true 'Default skill resource missing.'
    }
    Assert-Equal (Test-Path -LiteralPath (Join-Path $fakeHome '.agents/skills/cirnet-extra')) $false 'Opt-in skill installed by default.'
    $after = Get-Snapshot $session
    & $verify -Source $bundle @params -WarningAction SilentlyContinue | Out-Null
    & $install -Source $bundle @params -Apply -WarningAction SilentlyContinue | Out-Null
    Assert-Equal (Get-Snapshot $session) $after 'Verify or repeated install changed files.'

    & $install -Source $next @params -Skills ($defaults + 'cirnet-extra') -Apply -WarningAction SilentlyContinue | Out-Null
    $update = (Get-Backups $fakeHome 'Codex' | Where-Object FullName -ne $initialReceipt).FullName
    Assert-Fails { & $restore -Backup $initialReceipt @params -Apply } 'conflict|changed'
    $savedReceipt = [IO.File]::ReadAllText($update)
    $receipt = $savedReceipt | ConvertFrom-Json -AsHashtable
    # Change a destination outside the selected root in the receipt.
    $receipt.files[$receipt.files.Count - 1].relative = '../sibling.txt'
    Set-FixtureReceipt $update ($receipt | ConvertTo-Json -Depth 8)
    $after = Get-Snapshot $session
    Assert-Fails { & $restore -Backup $update @params -Apply } 'Invalid backup destination'
    Assert-Equal (Get-Snapshot $session) $after 'A path in an untrusted receipt caused a write.'
    $receipt = $savedReceipt | ConvertFrom-Json -AsHashtable
    $receipt.files = @($receipt.files | Where-Object relative -CNE '.agents/skills/cirnet-extra/references/note.md')
    foreach ($record in $receipt.files) {
        if ($record.after_backup -and $record.relative -ceq '.cirnet-toolkit/codex/state.json') {
            $record.after_backup = "after-$([array]::IndexOf($receipt.files, $record)).bin"
        }
    }
    $stateCopy = Join-Path (Split-Path $update) $receipt.files[-1].after_backup
    $originalStateCopy = Join-Path (Split-Path $update) ("after-$($receipt.files.Count).bin")
    [IO.File]::Copy($originalStateCopy, $stateCopy)
    Set-FixtureReceipt $update ($receipt | ConvertTo-Json -Depth 8)
    $after = Get-Snapshot $session
    Assert-Fails { & $restore -Backup $update @params -Apply } 'omits a file whose ownership would change'
    Assert-Equal (Get-Snapshot $session) $after 'An incomplete receipt caused a write.'
    Set-FixtureReceipt $update $savedReceipt
    [IO.File]::Delete($stateCopy)
    $after = Get-Snapshot $session
    & $restore -Backup $update @params -Apply -WhatIf | Out-Null
    Assert-Equal (Get-Snapshot $session) $after 'Restore WhatIf changed files.'
    & $restore -Backup $update @params -Apply | Out-Null
    & $verify -Source $bundle @params -WarningAction SilentlyContinue | Out-Null
    Assert-Equal (Test-Path -LiteralPath (Join-Path $fakeHome '.agents/skills/cirnet-extra/SKILL.md')) $false 'Update restore left the opt-in skill installed.'

    $backupDir = Split-Path $initialReceipt
    $legacyReceipt = Get-Content -LiteralPath $initialReceipt -Raw | ConvertFrom-Json -AsHashtable
    $legacyReceipt.format = 1
    $legacyReceipt.Remove('id')
    foreach ($record in $legacyReceipt.files) { $record.Remove('after_backup') }
    [IO.File]::WriteAllText($initialReceipt, ($legacyReceipt | ConvertTo-Json -Depth 8))
    [IO.File]::Delete((Join-Path $backupDir 'receipt.sha256'))
    Assert-Fails { & $restore -Backup $initialReceipt @params -RecoverInterrupted -Apply } 'format 2'
    $oldFile = Get-ChildItem -LiteralPath $backupDir -File -Filter 'file-*.bin' | Select-Object -First 1
    $oldBytes = [IO.File]::ReadAllBytes($oldFile.FullName)
    [IO.File]::AppendAllText($oldFile.FullName, 'corrupt')
    $after = Get-Snapshot $session
    Assert-Fails { & $restore -Backup $initialReceipt @params -Apply } 'backup|hash'
    Assert-Equal (Get-Snapshot $session) $after 'Corrupt backup caused a change.'
    [IO.File]::WriteAllBytes($oldFile.FullName, $oldBytes)
    [IO.File]::AppendAllText($baseline, "`n# Later edit`n")
    $after = Get-Snapshot $session
    Assert-Fails { & $restore -Backup $initialReceipt @params -Apply } 'conflict|changed'
    Assert-Equal (Get-Snapshot $session) $after 'Restore overwrote a later personal edit.'
    [IO.File]::WriteAllBytes($baseline, $installed)
    & $restore -Backup $initialReceipt @params -Apply | Out-Null
    Assert-Equal ([Convert]::ToHexString([IO.File]::ReadAllBytes($baseline))) ([Convert]::ToHexString($personalBytes)) 'Restore changed personal bytes.'

    $claude = Join-Path $session 'claude'
    $claudeBaseline = Join-Path $claude '.claude/CLAUDE.md'
    Write-Fixture $claudeBaseline "# Personal Claude rules`n"
    & $install -Source $bundle -Agent Claude -HomeRoot $claude -Apply | Out-Null
    Assert-Equal ([IO.File]::ReadAllText((Join-Path $claude '.claude/cirnet/AGENTS.md'))) "# CIRNET 0.4.0`n" 'Claude adapter target is incorrect.'
    $adapter = [IO.File]::ReadAllText($claudeBaseline)
    Assert-Equal ([regex]::Matches($adapter, '(?m)^@cirnet/AGENTS\.md\r?$').Count) 1 'Claude import missing or duplicated.'
    [IO.File]::AppendAllText($claudeBaseline, "@./cirnet/AGENTS.md`n")
    Assert-Fails { & $install -Source $bundle -Agent Claude -HomeRoot $claude -Apply } 'duplicate|conflict'
    [IO.File]::WriteAllText($claudeBaseline, $adapter + $adapter)
    Assert-Fails { & $install -Source $bundle -Agent Claude -HomeRoot $claude -Apply } 'block|conflict'

    $antigravity = Join-Path $session 'antigravity'
    $occupiedSkill = Join-Path $antigravity '.gemini/config/skills/cirnet-implementation/SKILL.md'
    Write-Fixture $occupiedSkill "# Pre-existing skill`n"
    $after = Get-Snapshot $session
    Assert-Fails { & $install -Source $bundle -Agent Antigravity -HomeRoot $antigravity -Apply } 'ownership|conflict'
    Assert-Equal (Get-Snapshot $session) $after 'Skill collision caused a partial install.'
    $antigravity = Join-Path $session 'antigravity clean'
    & $install -Source $bundle -Agent Antigravity -HomeRoot $antigravity -Apply | Out-Null
    & $verify -Source $bundle -Agent Antigravity -HomeRoot $antigravity | Out-Null
    Assert-Equal (Test-Path -LiteralPath (Join-Path $antigravity '.gemini/AGENTS.md')) $true 'Antigravity baseline missing.'
    Assert-Equal (Test-Path -LiteralPath (Join-Path $antigravity '.gemini/config/skills/cirnet-verification/SKILL.md')) $true 'Antigravity skill missing.'

    $caseHome = Join-Path $session 'case-sensitive fixture'
    Write-Fixture (Join-Path $caseHome '.gemini/agents.md') "# Case variant`n"
    $after = Get-Snapshot $caseHome
    Assert-Fails { & $install -Source $bundle -Agent Antigravity -HomeRoot $caseHome -Apply } 'case collision'
    Assert-Equal (Get-Snapshot $caseHome) $after 'Case conflict caused a write.'

    $overlapHome = Join-Path $session 'backup overlap'
    $overlapBundle = Join-Path $overlapHome '.cirnet-toolkit/codex/backups'
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($overlapBundle))
    Copy-Item -LiteralPath $bundle -Destination $overlapBundle -Recurse
    $after = Get-Snapshot $overlapHome
    Assert-Fails { & $install -Source $overlapBundle -Agent Codex -HomeRoot $overlapHome -Apply } 'backup location overlaps bundle'
    Assert-Equal (Get-Snapshot $overlapHome) $after 'Backup destination mutated its input bundle.'

    $linkHome = Join-Path $session 'linked destination'
    $outside = Join-Path $session 'outside destination'
    Write-Fixture (Join-Path $outside 'sentinel.txt') "Outside destination`n"
    [void][IO.Directory]::CreateDirectory($linkHome)
    $link = Join-Path $linkHome '.gemini'
    $linkType = if ($IsWindows) { 'Junction' } else { 'SymbolicLink' }
    try { New-Item -ItemType $linkType -Path $link -Target $outside | Out-Null }
    catch { $script:platformSkips++; Write-Host "NOT_RUN $linkType destination fixture: $_" }
    if ([IO.Directory]::Exists($link)) {
        try {
            $after = Get-Snapshot $outside
            Assert-Fails { & $install -Source $bundle -Agent Antigravity -HomeRoot $linkHome -Apply } 'reparse|symbolic link'
            Assert-Equal (Get-Snapshot $outside) $after 'Linked destination allowed an out-of-scope write.'
        } finally { [IO.Directory]::Delete($link) }
    }

    $badBaseline = New-Bundle '0.6.0' "# Binary fixture`0`n"
    $badHome = Join-Path $session 'invalid baseline'
    Assert-Fails { & $install -Source $badBaseline -Agent Codex -HomeRoot $badHome -Apply } 'invalid baseline|UTF-8'
    Assert-Equal (Test-Path -LiteralPath $badHome) $false 'Invalid baseline created an install destination.'

    if ($IsWindows) {
        $path = Join-Path $antigravity '.gemini/config/skills/cirnet-verification/SKILL.md'
        $before = Get-Snapshot (Join-Path $antigravity '.gemini')
        $lock = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
        try { Assert-Fails { & $install -Source $next -Agent Antigravity -HomeRoot $antigravity -Apply } 'Target changes rolled back \([1-9][0-9]* files\)' }
        finally { $lock.Dispose() }
        Assert-Equal (Get-Snapshot (Join-Path $antigravity '.gemini')) $before 'Rollback did not restore client data and timestamps.'
        & $verify -Source $bundle -Agent Antigravity -HomeRoot $antigravity | Out-Null
    } else { $script:platformSkips++; Write-Host 'NOT_RUN Windows file-lock rollback fixture' }

    $transactionCases = [ordered]@{
        'recovery before first write' = { Test-InterruptedInstall 0 }
        'recovery after a new baseline replaces personal bytes' = { Test-InterruptedInstall 1 }
        'recovery after partial update with conflict and integrity checks' = { Test-InterruptedInstall 3 -WithConflicts }
        'recovery removes newly created destinations' = { Test-InterruptedInstall 4 -WithoutBaseline }
        'recovery after ownership was written but markers remain' = { Test-InterruptedInstall 8 }
        'install versus install in one home' = { Test-TransactionContention }
        'install versus install in distinct homes sharing Codex' = { Test-TransactionContention -SharedClient }
        'install versus restore in one home' = { Test-TransactionContention -WithRestore }
        'install versus restore in distinct homes sharing Codex' = { Test-TransactionContention -WithRestore -SharedClient }
        'application failure rolls back previous writes' = { Test-WriteBoundary }
        'external edit after final pre-write hash does not get overwritten' = { Test-WriteBoundary -ExternalEdit }
        'rollback preserves a newly created destination edited after validation' = { Test-RollbackDestinationRace -Created }
        'rollback preserves a replacement destination edited after validation' = { Test-RollbackDestinationRace }
        'interrupted recovery rejects an unexpected stage file' = { Test-RecoveryArtifactConflict stage }
        'interrupted recovery rejects an unexpected undo file' = { Test-RecoveryArtifactConflict undo }
        'cleanup preserves an undo file edited after validation' = { Test-CleanupArtifactRace }
        'cleanup rejects an undo path recreated after capture' = { Test-CleanupArtifactRace -Recreated }
        'conflict restoration preserves a second edit made during recovery' = { Test-RecoveryDestinationRace }
        'recovery resumes after interruption during rollback capture' = { Test-InterruptedCapture -DuringRollback }
        'recovery resumes after interruption during cleanup capture' = { Test-InterruptedCapture }
    }
    if ($IsLinux -or $IsMacOS) {
        $transactionCases['recovery resumes after staging an exchange input'] = { Test-InterruptedLinuxExchange }
        $transactionCases['recovery checks displaced bytes after an interrupted exchange'] = { Test-InterruptedLinuxExchange -After }
    }
    if ($IsWindows) {
        $transactionCases['recovery resumes after capturing a Windows destination'] = { Test-WindowsPublication }
        $transactionCases['recovery resumes after preparing a Windows publication'] = { Test-WindowsPublication -AfterPrivateReplace }
        $transactionCases['Windows publication preserves a newly appeared external file'] = {
            Test-WindowsPublication -AfterPrivateReplace -ExternalAppearance
        }
    }
    $failed = @(foreach ($case in $transactionCases.GetEnumerator()) {
        try { & $case.Value; Write-Host "PASS $($case.Key)" }
        catch { "$($case.Key): $_" }
    })
    if ($failed.Count) { throw ($failed -join "`n") }
    Write-Host "PASS $script:assertionCount assertions across fixture checks including $($transactionCases.Count) transaction scenarios. Platform skips $script:platformSkips. Client loading not exercised."
} finally {
    if (Test-Path -LiteralPath $session) {
        $expected = Resolve-CirnetPath -Root ([IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath([IO.Path]::GetTempPath()))) -Relative 'toolkit-tests'
        $null = Resolve-CirnetRoot -Path $session
        $sessionItem = Get-Item -LiteralPath $session -Force
        if ($sessionItem.Parent.FullName -cne $expected -or $sessionItem.Name -cnotmatch '^installer-[0-9a-f]{32}$') {
            throw "Refusing fixture cleanup outside the test session: $session"
        }
        Remove-Item -LiteralPath $sessionItem.FullName -Recurse -Force
    }
}
