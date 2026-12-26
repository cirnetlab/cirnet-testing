#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Scratch)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$toolkit = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$cli = Join-Path $toolkit 'scripts/continuity/storage.ps1'
$verification = Join-Path $toolkit 'scripts/run-verification.ps1'
$continuity = Join-Path $toolkit 'scripts/task-continuity.ps1'
$benchmark = Join-Path $toolkit 'scripts/benchmark/run.ps1'
$role = Join-Path $toolkit 'scripts/benchmark/role.ps1'
$shell = (Get-Process -Id $PID).Path
# GetTempPath supplies a trailing separator, while DirectoryInfo.Parent omits it.
$scratchRoot = [IO.Path]::TrimEndingDirectorySeparator((Get-Item -LiteralPath $Scratch).FullName)
if ($IsMacOS) {
    # macOS exposes /var via a symlink. Canonicalize the harness root before
    # creating fixtures so production reparse-point checks stay enabled.
    Push-Location -LiteralPath $scratchRoot
    try { $scratchRoot = & /bin/pwd -P; if ($LASTEXITCODE) { throw 'Cannot resolve scratch directory.' } }
    finally { Pop-Location }
}
$fixture = Join-Path $scratchRoot ('af-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$root = Join-Path $fixture 'storage'
$profile = Join-Path $fixture 'profile'
$owner = Join-Path $fixture 'testing'
$peer = Join-Path $fixture 'contracts'
$third = Join-Path $fixture 'hardware'
$null = [IO.Directory]::CreateDirectory($root)
$null = [IO.Directory]::CreateDirectory($profile)

function Assert($Value, [string]$Message) { if (!$Value) { throw $Message } }
function Invoke-Storage([string[]]$Arguments, [string]$Blocked, [string]$Repository = $owner) {
    $reply = & $shell -NoProfile -File $cli -Repository $Repository @Arguments | ConvertFrom-Json -AsHashtable
    $exitCode = $LASTEXITCODE
    if ($Blocked) {
        Assert ($exitCode -eq 1 -and $reply.status -ceq 'BLOCKED' -and $reply.reason -like "*$Blocked*") "Unexpected rejection: $($reply.reason)"
        return
    }
    Assert ($exitCode -eq 0 -and $reply.status -ceq 'PASS') "Storage call failed: $($reply['reason'])"
    $reply.result
}

function Assert-Rejected([scriptblock]$Invoke, [string]$Reason) {
    try { & $Invoke | Out-Null }
    catch {
        Assert ($_.Exception.Message -like "*$Reason*") "Expected '$Reason': $($_.Exception.Message)"
        return
    }
    throw "Expected rejection containing '$Reason'."
}

function Invoke-Verification([string]$Action, $Request, [string]$OutputPath, [string]$Blocked) {
    $requestPath = Join-Path $fixture 'verification.json'
    $Request | ConvertTo-Json -Compress | Set-Content -LiteralPath $requestPath
    $arguments = @('-Action', $Action, '-Repository', $toolkit, '-Revision', $revision, '-RequestFile', $requestPath)
    if ($Action -in @('Preview','Run')) { $arguments += @('-Engine', $compiler) }
    if ($OutputPath) { $arguments += @('-StorageRoot', $OutputPath) }
    $reply = & $shell -NoProfile -NonInteractive -File $verification @arguments | ConvertFrom-Json -AsHashtable
    $code = $LASTEXITCODE
    if ($Blocked) {
        Assert ($code -eq 2 -and $reply.status -ceq 'BLOCKED' -and $reply.reason -like "*$Blocked*") "Unexpected verification rejection: $($reply['reason'])"
        return
    }
    Assert ($code -eq 0 -and $reply.status -ceq 'PASS') "Verification failed: $($reply['reason'])"
    $reply.result
}

function Set-FixtureProfile([string]$Directory) {
    $env:LOCALAPPDATA = $env:XDG_DATA_HOME = $Directory
    if ($IsMacOS) {
        $env:HOME = $env:CFFIXED_USER_HOME = $Directory
        $config = & $shell -NoProfile -Command '[Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData)'
        if (!$config) { $config = Join-Path $Directory '.local/share' }
        if (!$config.StartsWith("$Directory/", [StringComparison]::Ordinal)) { throw 'macOS fixture did not isolate application data.' }
        [void][IO.Directory]::CreateDirectory($config)
        $env:LOCALAPPDATA = $config
    }
}
$names = @('HOME','CFFIXED_USER_HOME','CIRNET_STORAGE','CIRNET_LOCAL_STORAGE_ROOT','LOCALAPPDATA','XDG_DATA_HOME','CIRNET_ARTIFACTS_TASK_KEY',
    'CIRNET_ARTIFACTS_SESSION','CIRNET_ARTIFACTS_CONTEXT','CIRNET_ARTIFACTS_DIR')
$original = @{}
foreach ($name in $names) {
    $original[$name] = [Environment]::GetEnvironmentVariable($name)
    [Environment]::SetEnvironmentVariable($name, [NullString]::Value)
}
try {
    foreach ($path in @($owner,$peer,$third)) {
        $null = [IO.Directory]::CreateDirectory($path)
        & git -C $path init --quiet --template=
        Assert ($LASTEXITCODE -eq 0) 'Unable to initialize artifact fixture.'
        & git -C $path remote add origin "https://github.com/cirnetlab/cirnet-$(Split-Path -Leaf $path).git"
        Assert ($LASTEXITCODE -eq 0) 'Unable to set canonical artifact fixture identity.'
    }
    Set-FixtureProfile $profile
    Invoke-Storage @('-Action','AllocateArtifacts') 'Configure CIRNET_STORAGE'
    $env:CIRNET_STORAGE = $root
    $env:CIRNET_ARTIFACTS_TASK_KEY = 'a' * 32
    $planned = Invoke-Storage @('-Action','ResolveArtifacts')
    Assert (!(Test-Path -LiteralPath $planned.directory)) 'ResolveArtifacts allocated a directory.'
    $first = Invoke-Storage @('-Action','AllocateArtifacts')
    Assert ($first.directory -ceq $planned.directory -and $first.markerSha256 -cmatch '^[a-f0-9]{64}$') 'Allocation differs from the preview.'
    Assert ((Split-Path -Parent $first.directory) -ceq (Join-Path $root '.cirnet-build-output/cirnet-devkit').Replace('/', [IO.Path]::DirectorySeparatorChar)) 'Single-repository namespace differs.'

    $otherProfile = Join-Path $fixture 'other-profile'
    $null = [IO.Directory]::CreateDirectory($otherProfile)
    Set-FixtureProfile $otherProfile
    Push-Location $peer
    try { $again = Invoke-Storage @('-Action','AllocateArtifacts') }
    finally { Pop-Location }
    Assert ($first.directory -ceq $again.directory -and $first.markerSha256 -ceq $again.markerSha256) 'New process, profile or CWD changed the allocation.'
    $env:CIRNET_ARTIFACTS_SESSION = $first.directory
    $resumed = Invoke-Storage @('-Action','ResolveArtifacts')
    Assert ($resumed.markerSha256 -ceq $first.markerSha256) 'Resumed ownership changed.'
    $env:CIRNET_ARTIFACTS_TASK_KEY = 'b' * 32
    Invoke-Storage @('-Action','AllocateArtifacts') 'different repository set, task or purpose'
    $env:CIRNET_ARTIFACTS_TASK_KEY = 'a' * 32
    $env:CIRNET_ARTIFACTS_SESSION = $null
    $env:CIRNET_ARTIFACTS_DIR = Join-Path $root 'arbitrary'
    Invoke-Storage @('-Action','AllocateArtifacts') 'differs from the resolved artifact namespace'
    Assert (!(Test-Path -LiteralPath $env:CIRNET_ARTIFACTS_DIR)) 'A conflicting parent was created.'
    $env:CIRNET_ARTIFACTS_DIR = $null

    $env:CIRNET_ARTIFACTS_CONTEXT = '{"roots":[]}'
    Invoke-Storage @('-Action','AllocateArtifacts') 'must identify the artifact owner'
    $env:CIRNET_ARTIFACTS_CONTEXT = @{ version = 1; owner = "git:$owner"; roots = @($peer,$third,$owner) | Sort-Object -CaseSensitive } |
        ConvertTo-Json -Compress
    $shared = Invoke-Storage @('-Action','AllocateArtifacts')
    $env:CIRNET_ARTIFACTS_SESSION = $shared.directory
    $sharedAgain = Invoke-Storage @('-Action','ResolveArtifacts')
    Assert ($shared.markerSha256 -ceq $sharedAgain.markerSha256 -and $shared.context.roots.Count -eq 3) 'Shared session did not resume.'
    Assert ((Split-Path -Parent $shared.directory) -ceq (Join-Path $root '.cirnet-build-output/cirnet-shared-repository').Replace('/', [IO.Path]::DirectorySeparatorChar)) 'Shared namespace differs.'
    $env:CIRNET_ARTIFACTS_CONTEXT = $env:CIRNET_ARTIFACTS_SESSION = $null

    $unowned = Join-Path $first.parent 'cirnet-unowned'
    $null = [IO.Directory]::CreateDirectory($unowned)
    Invoke-Storage @('-Action','AllocateArtifacts','-Session',$unowned) 'artifact-session'

    $env:CIRNET_STORAGE = $null
    $env:CIRNET_LOCAL_STORAGE_ROOT = $root
    $legacy = Invoke-Storage @('-Action','AllocateArtifacts')
    Assert ($legacy.directory -ceq $first.directory) 'Legacy root selection changed the canonical artifact namespace.'
    Assert ($legacy.environment['CIRNET_LOCAL_STORAGE_ROOT'] -ceq $root -and !$legacy.environment.Contains('CIRNET_STORAGE')) 'Exporting the environment changed Storage precedence.'
    $env:CIRNET_LOCAL_STORAGE_ROOT = $null
    Set-FixtureProfile $profile
    $locator = Join-Path $env:LOCALAPPDATA 'CIRNET/storage.json'
    $null = [IO.Directory]::CreateDirectory((Split-Path -Parent $locator))
    @{ schemaVersion = 1; root = $root } | ConvertTo-Json -Compress | Set-Content -LiteralPath $locator
    $saved = Invoke-Storage @('-Action','ResolveArtifacts')
    Assert ($saved.source -ceq 'profile' -and $saved.directory -ceq $first.directory) 'Saved root changed the artifact selection.'
    $env:CIRNET_STORAGE = Join-Path $fixture 'missing'
    Invoke-Storage @('-Action','AllocateArtifacts') 'unavailable'

    $revision = (& git -C $toolkit rev-parse HEAD).Trim()
    $compiler = (& rustup which rustc).Trim()
    Assert ($LASTEXITCODE -eq 0 -and [IO.File]::Exists($compiler)) 'A reviewed local Rust compiler is required for verification preview coverage.'
    $check = @{ checkId = 'rust-test' }
    $historical = Join-Path $fixture 'historical/verification/v1'
    $env:CIRNET_STORAGE = $root
    $verificationWorkspace = Invoke-Storage @('-Action','AllocateArtifacts','-Purpose','verification') -Repository $toolkit
    $verificationRoot = Join-Path $verificationWorkspace.directory 'verification/v1'
    $plan = Invoke-Verification Preview $check $verificationRoot
    $request = $check + @{ authorized = $true; fingerprint = $plan.fingerprint; runId = [guid]::NewGuid().ToString('N') }
    $env:CIRNET_ARTIFACTS_SESSION = $verificationWorkspace.directory
    Assert ((Invoke-Verification Preview $check).fingerprint -ceq $plan.fingerprint) 'Verification did not resume the owned plan.'
    $env:CIRNET_ARTIFACTS_SESSION = $null
    $otherWorkspace = Invoke-Storage @('-Action','AllocateArtifacts','-Purpose','build') -Repository $toolkit
    $env:CIRNET_ARTIFACTS_SESSION = $otherWorkspace.directory
    Invoke-Verification Run $request $verificationRoot 'differs from the selected artifact session'
    $env:CIRNET_ARTIFACTS_SESSION = $env:CIRNET_STORAGE = $null
    Set-FixtureProfile $otherProfile
    Invoke-Verification Preview $check $historical 'Configure CIRNET_STORAGE'
    Invoke-Verification Run $request $verificationRoot 'Configure CIRNET_STORAGE'
    $legacyRun = [guid]::NewGuid().ToString('N')
    $legacyRunPath = Join-Path $historical $legacyRun
    $null = [IO.Directory]::CreateDirectory($legacyRunPath)
    @{ schemaVersion = 1; runId = $legacyRun; repository = $toolkit; state = 'Finished'; status = 'PASS' } |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $legacyRunPath 'report.json')
    Assert ((Invoke-Verification Export @{runId=$legacyRun} $historical).report.runId -ceq $legacyRun) 'Legacy evidence is unavailable without configured Storage.'
    Assert (![IO.Directory]::Exists((Join-Path $verificationRoot $request.runId))) 'A rejected verification wrote a run directory.'
    'PASS verification ownership, preview/resume, and historical export'

    '/.local/' | Set-Content -LiteralPath (Join-Path $owner '.gitignore')
    '# Fixture instructions' | Set-Content -LiteralPath (Join-Path $owner 'AGENTS.md')
    $null = [IO.Directory]::CreateDirectory((Join-Path $owner '.local'))
    & git -C $owner add -- .gitignore AGENTS.md
    Assert ($LASTEXITCODE -eq 0) 'Unable to stage the continuity fixture.'
    $null = & git -C $owner -c user.name=Fixture -c user.email=fixture@example.invalid -c commit.gpgsign=false commit --quiet -m seed
    Assert ($LASTEXITCODE -eq 0) 'Unable to commit the continuity fixture.'
    $task = @{
        Repository = $owner; TaskId = 'artifact-check'; AgentFamily = 'codex'; ConfirmScope = $true
        CheckpointRoot = (Join-Path $fixture 'checkpoints')
    }
    $taskFile = Join-Path $fixture 'task.md'
    $progressFile = Join-Path $fixture 'progress.md'
    $referencesFile = Join-Path $fixture 'references.json'
    @{ documents = @(
        @{ kind = 'rules'; repository = 'primary'; path = 'AGENTS.md' }
        @{ kind = 'architecture'; repository = 'primary'; path = 'AGENTS.md' }
    ); relatedRepositories = @() } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $referencesFile
    @'
## Original Task
Observe a managed test.
## Objectives
Use the allocated workspace.
## Acceptance Criteria
Observe the child's allocated paths.
## Architecture & Rules
Use the fixture repository.
## Scope & Authorization
Run the disposable fixture.
## Plans & Specs
Use the test below.
'@ | Set-Content -LiteralPath $taskFile
    @'
## Completed Work
Created the fixture.
## Pending Work
Run the test.
## Decisions & Blockers
Use the fixture Storage.
## Next Action
Verify the output paths.
## Re-verification
Repeat with the resumed Task Key.
'@ | Set-Content -LiteralPath $progressFile
    $savedTask = & $continuity save @task -TaskFile $taskFile -ProgressFile $progressFile -ReferencesFile $referencesFile -RequiredCheck 'paths'
    $env:CIRNET_ARTIFACTS_TASK_KEY = $null
    $probe = Join-Path $fixture 'artifact-probe.ps1'
    @'
param([string]$TaskKey)
$workspace = $env:CIRNET_ARTIFACTS_SESSION
if (!$workspace -or $env:CIRNET_ARTIFACTS_TASK_KEY -cne $TaskKey -or
    $env:CARGO_TARGET_DIR -cne (Join-Path $workspace 'cargo-target') -or
    $env:XDG_CACHE_HOME -cne (Join-Path $workspace 'cache') -or
    (Split-Path -Parent $env:TMPDIR) -cne (Join-Path $workspace 'scratch') -or
    ![IO.File]::Exists((Join-Path $workspace '.cirnet-artifact-session.json'))) { exit 17 }
exit 0
'@ | Set-Content -LiteralPath $probe
    $probeArgs = @('-NoProfile','-NonInteractive','-File',$probe,$savedTask.TaskKey)
    $run = @{ Kind = 'test'; EvidenceId = 'paths'; Executable = $shell; Arguments = $probeArgs }
    Assert-Rejected { & $continuity run @task @run } 'Configure CIRNET_STORAGE'
    $claim = @{ Kind = 'test'; EvidenceId = 'claim'; Executable = $shell; ClaimOutputPath = '.local/claim.json'
        Arguments = @('-NoProfile','-NonInteractive','-File',(Join-Path $toolkit 'scripts/verify-claim.ps1')) }
    Assert-Rejected { & $continuity run @task @claim } 'Configure CIRNET_STORAGE'
    Assert-Rejected { & $continuity run @task @run -IsolatedFixture } 'CIRNET worktrees require'
    $env:CIRNET_STORAGE = $root
    $env:CIRNET_ARTIFACTS_DIR = $fixture
    Assert-Rejected { & $continuity run @task @run } 'differs from the resolved artifact namespace'
    $env:CIRNET_ARTIFACTS_DIR = $null
    Assert ((& $continuity run @task @run).ExitCode -eq 0) 'Fresh continuity test did not use allocated paths.'
    $continuityWorkspace = Invoke-Storage @('-Action','ResolveArtifacts','-Purpose','continuity','-TaskKey',$savedTask.TaskKey)
    $env:CIRNET_ARTIFACTS_SESSION = $continuityWorkspace.directory
    $env:CIRNET_ARTIFACTS_TASK_KEY = $savedTask.TaskKey
    Assert ((& $continuity run @task @run).ExitCode -eq 0) 'Resumed continuity test did not use the same paths.'
    Assert ((Invoke-Storage @('-Action','ResolveArtifacts')).markerSha256 -ceq $continuityWorkspace.markerSha256) 'Continuity replaced the session marker on resume.'
    $env:CIRNET_ARTIFACTS_SESSION = $env:CIRNET_ARTIFACTS_TASK_KEY = $null
    'PASS continuity blocks unmanaged execution and reuses the checkpoint Task Key'

    $env:CIRNET_STORAGE = $null
    Assert-Rejected { & (Join-Path $toolkit 'scripts/check-changed-docs.ps1') } 'Configure CIRNET_STORAGE'
    if ($IsWindows) {
        Assert-Rejected { & (Join-Path $toolkit 'Start-Dashboard.ps1') -Build } 'Configure CIRNET_STORAGE'
    }
    Assert-Rejected { & $benchmark -Session unmanaged -CaseId E02 -OutputRoot $fixture } 'Configure CIRNET_STORAGE'
    Assert-Rejected { & $role -Session unmanaged -CaseId E02 -RulesRoot $toolkit -OutputRoot $fixture } 'Configure CIRNET_STORAGE'
    Assert-Rejected { & $benchmark -Session native-fixture -CaseId E02 -OutputRoot $fixture -IsolatedFixture -Execute -MaxNativeCalls 1 } 'only local shims'
    $env:CIRNET_STORAGE = $root
    $null = & $benchmark -Session fresh -CaseId E02
    $benchmarkWorkspace = Invoke-Storage @('-Action','ResolveArtifacts','-Purpose','agent-benchmark') -Repository $toolkit
    Assert ([IO.File]::Exists((Join-Path $benchmarkWorkspace.directory 'fresh/manifest.json'))) 'Benchmark preview was not allocated.'
    $env:CIRNET_ARTIFACTS_SESSION = $benchmarkWorkspace.directory
    Assert-Rejected { & $benchmark -Session conflicting -CaseId E02 -OutputRoot $root } 'under the approved benchmark root'
    Assert-Rejected { & $role -Session conflicting -CaseId E02 -RulesRoot $toolkit -OutputRoot $root } 'under the approved benchmark root'
    $null = & $benchmark -Session resumed -CaseId E02 -OutputRoot $benchmarkWorkspace.directory
    $null = & $role -Session role-preview -CaseId E02 -RulesRoot $toolkit -OutputRoot $benchmarkWorkspace.directory
    Assert ([IO.File]::Exists((Join-Path $benchmarkWorkspace.directory 'resumed/manifest.json')) -and
        [IO.File]::Exists((Join-Path $benchmarkWorkspace.directory 'role-preview/session.json'))) 'Benchmark and role did not resume under the owned session.'
    'PASS benchmark and role reject missing or conflicting Storage and reuse a valid session'

    "PASS single session $($first.directory) SHA-256 $($first.markerSha256)"
    "PASS shared session $($shared.directory) SHA-256 $($shared.markerSha256)"
}
finally {
    foreach ($name in $names) {
        [Environment]::SetEnvironmentVariable($name, $original[$name] ?? [NullString]::Value)
    }
    $resolved = Get-Item -LiteralPath $fixture
    $comparison = if ($IsWindows) { [StringComparison]::OrdinalIgnoreCase } else { [StringComparison]::Ordinal }
    if (!$resolved.Parent.FullName.Equals($scratchRoot, $comparison) -or $resolved.Name -cnotmatch '^af-[a-f0-9]{8}$' -or
        $resolved.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Unsafe artifact fixture cleanup path.' }
    Remove-Item -LiteralPath $resolved.FullName -Recurse -Force
}
exit 0
