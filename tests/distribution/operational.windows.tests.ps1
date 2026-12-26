#requires -Version 7.2
param(
    [Parameter(Mandatory)][string]$Packages,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][ValidatePattern('^[a-f0-9]{40}\z')][string]$Revision,
    [Parameter(Mandatory)][string]$CheckpointReference
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if (!$IsWindows) { throw 'This integration test requires Windows and a native desktop session.' }
$rules = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$distribution = Join-Path $rules 'scripts'
$candidatePackages = Get-Content -LiteralPath $Packages -Raw | ConvertFrom-Json
$root = Join-Path (Resolve-Path -LiteralPath $Output).ProviderPath ('roundtrip-' + [guid]::NewGuid().ToString('N').Substring(0,8))
[void][IO.Directory]::CreateDirectory($root)
$authority = Join-Path $root 'record-authority'
$install = Join-Path $root 'CIRNET local'
$client = Join-Path $root 'client profile'
$git = (Get-Command git -CommandType Application | Select-Object -First 1).Path
$originalPath = $env:Path
$temp = Join-Path $root 'scratch'
[void][IO.Directory]::CreateDirectory($temp)
$env:TEMP = $temp
$env:TMP = $temp
$shell = (Get-Process -Id $PID).Path
$installScript = Join-Path $distribution 'install.ps1'
$verifyScript = Join-Path $distribution 'verify-install.ps1'
$restoreScript = Join-Path $distribution 'restore.ps1'
$journal = [Collections.Generic.List[object]]::new()

function Assert-Result($Condition, [string]$Message) { if (!$Condition) { throw $Message } }
function Get-Hash([string]$Path) { (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant() }
function Assert-Rejected([scriptblock]$Action, [string]$Pattern) {
    try { & $Action | Out-Null }
    catch { if ($_.Exception.Message -match $Pattern) { return }; throw }
    throw "Expected rejection matching '$Pattern'."
}
function Add-Result([string]$Check, $Evidence) {
    $journal.Add([ordered]@{ check=$Check; status='PASS'; evidence=$Evidence })
    $journal | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $root 'results.json') -Encoding utf8NoBOM
}
function New-InstallArgs($Package) {
    @{ Operational=$true; Source=$Package.extracted; ManifestSha256=$Package.manifestSha256; InstallRoot=$install }
}

$probe = Join-Path $root 'read-window.ps1'
@'
param([long]$Window)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$element = [Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Window)
$all = $element.FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition)
@($all | ForEach-Object { $_.Current.Name } | Where-Object { $_ }) | ConvertTo-Json -Compress
'@ | Set-Content -LiteralPath $probe -Encoding utf8

function Test-InstalledStartup([string]$Label, $Package) {
    $app = Join-Path $install 'app'
    $core = Join-Path $app 'bin/cirnet-task.exe'
    $bridge = Join-Path $app 'desktop/read-core.ps1'
    $oldPlatform = $env:QT_QPA_PLATFORM
    $process = $null
    try {
        $env:QT_QPA_PLATFORM = 'windows'
        $env:Path = @([IO.Path]::GetDirectoryName($git), "$env:SystemRoot\System32", $env:SystemRoot) -join ';'
        $snapshot = & $shell -NoProfile -NonInteractive -File $bridge -Repository $authority -Engine $core -Revision $Revision -Query Overview | ConvertFrom-Json
        Assert-Result ($snapshot.revision -ceq $Revision -and $snapshot.repository -ceq $authority -and
            @($snapshot.sections | Where-Object { $_.status -eq 'PASS' }).Count -gt 1) 'The installed bridge did not retrieve the pinned management snapshot.'
        $snapshot | ConvertTo-Json -Depth 18 | Set-Content -LiteralPath (Join-Path $root "$Label-overview.json")
        $task = & $shell -NoProfile -NonInteractive -File $bridge -Repository $authority -Engine $core -Revision $Revision -Query Task -Record NV-010 | ConvertFrom-Json
        $selection = 'NV-010@' + $task.sections[0].data.result.task.executionSha256
        $handoff = & $shell -NoProfile -NonInteractive -File $bridge -Repository $authority -Engine $core -Revision $Revision -Query TaskHandoff -Record $selection | ConvertFrom-Json
        Assert-Result ($handoff.sections[0].status -ceq 'PASS' -and
            $handoff.sections[0].data.result.managementAuthority -ceq 'staged-read-only' -and
            $handoff.sections[0].data.result.taskId -ceq 'NV-010') 'Installed bridge did not preview the selected task.'
        $handoff | ConvertTo-Json -Depth 24 | Set-Content -LiteralPath (Join-Path $root "$Label-handoff.json")
        $launch = & (Join-Path $app 'Start-Dashboard.ps1') -Repository $authority -Revision $Revision -ManifestSha256 $Package.manifestSha256
        $process = [Diagnostics.Process]::GetProcessById($launch.Id)
        $elapsed = [Diagnostics.Stopwatch]::StartNew()
        $observed = $null
        $nodes = @()
        while ($elapsed.Elapsed.TotalSeconds -lt 55) {
            $process.Refresh()
            if ($process.HasExited) { throw "Installed Dashboard exited early ($($process.ExitCode))." }
            if ($process.MainWindowHandle -ne [IntPtr]::Zero) {
                $nodes = @(& $shell -NoLogo -NoProfile -NonInteractive -File $probe $process.MainWindowHandle.ToInt64() | ConvertFrom-Json)
                $observed = $nodes | Where-Object { $_ -cmatch '^Observed .+' } | Select-Object -First 1
                if ($observed) { break }
            }
            Start-Sleep -Milliseconds 350
        }
        $nodes | Set-Content -LiteralPath (Join-Path $root "$Label-window-accessibility.txt")
        Assert-Result ($process.MainWindowTitle -ceq 'CIRNET Dashboard' -and $observed) 'Native Dashboard did not show an observed Core response.'
        $qtModules = @($process.Modules | Where-Object { $_.ModuleName -in @('Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','qwindows.dll') })
        Assert-Result ($qtModules.Count -eq 4 -and @($qtModules | Where-Object {
            !$_.FileName.StartsWith((Join-Path $app 'bin') + '\', [StringComparison]::OrdinalIgnoreCase)
        }).Count -eq 0) 'The native process failed to load the expected installed Qt modules.'
        Add-Result $Label ([ordered]@{ window=$process.MainWindowTitle; observed=$observed; coreSha256=(Get-Hash $core)
            bridgeSha256=(Get-Hash $bridge); revision=$snapshot.revision; qtModules=$qtModules.FileName })
    } finally {
        if ($process) {
            if (!$process.HasExited -and (!$process.CloseMainWindow() -or !$process.WaitForExit(5000))) {
                $process.Kill()
                $process.WaitForExit()
            }
            $process.Dispose()
        }
        $env:Path = $originalPath
        $env:QT_QPA_PLATFORM = $oldPlatform
    }
}

# Reuse the actual snapshot in an isolated repository with no developer copy of the bridge.
$snapshotBundle = Join-Path $root 'authority.gitbundle'
Assert-Result ((& $git -C $rules rev-parse HEAD).Trim() -ceq $Revision) 'The selected management revision must match local HEAD.'
& $git -C $rules bundle create $snapshotBundle HEAD
Assert-Result ($LASTEXITCODE -eq 0) 'Could not read the isolated snapshot source.'
& $git init --quiet $authority
Assert-Result ($LASTEXITCODE -eq 0) 'Could not initialize the isolated authority.'
& $git -C $authority bundle unbundle $snapshotBundle
Assert-Result ($LASTEXITCODE -eq 0 -and !(Test-Path -LiteralPath "$authority/desktop/read-core.ps1")) 'Isolated snapshot preparation failed.'
& $git -C $authority update-ref refs/heads/pilot-read $Revision
Assert-Result ($LASTEXITCODE -eq 0) 'Could not pin the isolated worktree reference.'
& $git -C $authority symbolic-ref HEAD refs/heads/pilot-read
Assert-Result ($LASTEXITCODE -eq 0) 'Could not select the isolated worktree reference.'

$oldToolkit = Join-Path $candidatePackages.base.extracted 'toolkit'
& $installScript -Source $oldToolkit -Agent Codex -HomeRoot $client -Apply
& $verifyScript -Source $oldToolkit -Agent Codex -HomeRoot $client
$clientRule = Get-Hash (Join-Path $client '.codex/AGENTS.md')
$base = New-InstallArgs $candidatePackages.base
$upgrade = New-InstallArgs $candidatePackages.upgrade
$wrongIdentity = $base.Clone()
$wrongIdentity.ManifestSha256 = '0' * 64
Assert-Rejected { & $installScript @wrongIdentity -Apply } 'Operational manifest SHA-256'
$tampered = Join-Path $root 'tampered-package'
Copy-Item -LiteralPath $candidatePackages.upgrade.extracted -Destination $tampered -Recurse
[IO.File]::AppendAllText((Join-Path $tampered 'desktop/read-core.ps1'), "`n# altered package byte`n")
$bad = $upgrade.Clone()
$bad.Source = $tampered
Assert-Rejected { & $installScript @bad -Apply } 'Operational file.+SHA-256'
Assert-Result (!(Test-Path -LiteralPath $install)) 'Rejected package changed the destination.'
Add-Result 'rejected unpinned or altered package' $tampered

$omitted = Join-Path $root 'omitted-required-component'
Copy-Item -LiteralPath $candidatePackages.base.extracted -Destination $omitted -Recurse
$omittedManifest = Join-Path $omitted 'operational.json'
$omittedPath = 'scripts/shared/ControlledProcess.psm1'
$omittedData = Get-Content -LiteralPath $omittedManifest -Raw | ConvertFrom-Json
$omittedData.files = @($omittedData.files | Where-Object path -CNE $omittedPath)
$omittedData | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $omittedManifest -Encoding utf8NoBOM
[IO.File]::Delete((Join-Path $omitted $omittedPath))
$missing = $base.Clone()
$missing.Source = $omitted
$missing.ManifestSha256 = Get-Hash $omittedManifest
Assert-Rejected { & $installScript @missing -Apply } 'missing required file'
Add-Result 'rejected repinned package without required dependency' $omittedPath

$first = & $installScript @base -Apply
Assert-Result ([IO.File]::Exists($first.Backup)) 'Clean install emitted no backup receipt.'
& $verifyScript @base
Assert-Result ((Get-Hash (Join-Path $client '.codex/AGENTS.md')) -ceq $clientRule) 'Existing Rules and Skills profile changed.'
$data = Join-Path $install 'data'
[void][IO.Directory]::CreateDirectory($data)
$settings = Join-Path $data 'dashboard.ini'
$checkpoint = Join-Path $data 'checkpoint-reference.txt'
[IO.File]::WriteAllText($settings, "[General]`nfontSize=11`n")
[IO.File]::WriteAllText($checkpoint, $CheckpointReference)
$settingsHash = Get-Hash $settings
$checkpointHash = Get-Hash $checkpoint
$recordHash = Get-Hash $snapshotBundle
$continuity = Join-Path $install 'app/scripts/task-continuity.ps1'
$taskFile = Join-Path $root 'package-task.md'
$progressFile = Join-Path $root 'package-progress.md'
'## Original Task','Check isolated package recovery.','','## Objectives','Retain the local checkpoint.','',
'## Acceptance Criteria','- Preserve checkpoint identity.','','## Architecture & Rules','Test scratch scope.','',
'## Scope & Authorization','Only the generated package integration fixture.','','## Plans & Specs','Install, upgrade and restore.' |
    Set-Content -LiteralPath $taskFile
'## Completed Work','Clean package installed.','','## Pending Work','Update and restore.','',
'## Decisions & Blockers','Fixture scope.','','## Next Action','Restore previous runtime.','',
'## Re-verification','Verify original checkpoint after restoration.' | Set-Content -LiteralPath $progressFile
$checkpointStore = Join-Path $data 'checkpoint-store'
$checkpointArgs = @{Repository=$authority;CheckpointRoot=$checkpointStore;TaskId='package-recovery';AgentFamily='codex'}
$refs = Join-Path $root 'package-refs.json'
Import-Module (Join-Path $install 'app/scripts/continuity/Repository.psm1')
$documents = @(
    @{repository='primary';path='knowledge/en/policies/architecture.md';kind='architecture'},
    @{repository='primary';path='knowledge/en/rules/coding.md';kind='rules'}
)
foreach ($document in $documents) {
    $local = Join-Path $authority $document.path
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($local))
    $record = Invoke-ContinuityGit -Root $authority -GitArgs @('cat-file','blob',($Revision + ':' + $document.path)) -RawOutput
    [IO.File]::WriteAllBytes($local, $record.Bytes)
}
@{documents=$documents;relatedRepositories=@()} | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $refs
$criteria = Join-Path $root 'package-criteria.json'
'[{"id":"preserve-checkpoint","checks":[]}]' | Set-Content -LiteralPath $criteria
$saved = & $continuity save @checkpointArgs -TaskFile $taskFile -ProgressFile $progressFile -ReferencesFile $refs -AcceptanceFile $criteria -ConfirmScope
Assert-Result $saved.CheckpointId 'Could not initialize the scratch checkpoint.'
Test-InstalledStartup 'clean native startup' $candidatePackages.base

$manifest = Join-Path $install 'app/operational.json'
$held = [IO.File]::Open($manifest, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
try { Assert-Rejected { & $installScript @upgrade -Apply } 'Install failed' }
finally { $held.Dispose() }
& $verifyScript @base
Add-Result 'locked update refused and previous install stayed verified' (Get-Hash $manifest)

$updated = & $installScript @upgrade -Apply
& $verifyScript @upgrade
Assert-Result ((Get-Hash (Join-Path $install 'app/bin/cirnet-dashboard.exe')) -ceq $candidatePackages.upgrade.dashboardSha256) 'Upgrade did not install the second binary identity.'
Test-InstalledStartup 'upgraded native startup' $candidatePackages.upgrade
& $restoreScript -Operational -InstallRoot $install -Backup $updated.Backup -Apply
& $verifyScript @base
Test-InstalledStartup 'restored native startup' $candidatePackages.base
$restoredCheckpoint = & $continuity bootstrap @checkpointArgs -ConfirmScope -ExpectedCheckpointId $saved.CheckpointId -Compact
Assert-Result ($restoredCheckpoint.CheckpointId -ceq $saved.CheckpointId -and
    $restoredCheckpoint.IntegrityStatus -ceq 'PASS' -and $restoredCheckpoint.Git.Matches) 'Checkpoint was not readable with restored tooling.'
Add-Result 'restored tooling reads original scratch checkpoint' $restoredCheckpoint.CheckpointId
Assert-Result ((Get-Hash $settings) -ceq $settingsHash -and (Get-Hash $checkpoint) -ceq $checkpointHash -and
    (Get-Hash $snapshotBundle) -ceq $recordHash -and (Get-Hash (Join-Path $client '.codex/AGENTS.md')) -ceq $clientRule) 'Upgrade or restore changed retained data.'
Add-Result 'user settings records and checkpoint reference preserved' ([ordered]@{ settingsSha256=$settingsHash
    checkpointReferenceSha256=$checkpointHash; recordBundleSha256=$recordHash; clientRuleSha256=$clientRule; upgradeReceipt=$updated.Backup })
Write-Host "Operational Windows integration evidence: $(Join-Path $root 'results.json')"
