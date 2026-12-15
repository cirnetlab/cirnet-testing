#requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Scratch)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$toolkit = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$cli = Join-Path $toolkit 'scripts/continuity/storage.ps1'
$shell = (Get-Process -Id $PID).Path
$scratchRoot = (Get-Item -LiteralPath $Scratch).FullName
$fixture = Join-Path $scratchRoot ('af-' + [guid]::NewGuid().ToString('N').Substring(0,8))
$root = Join-Path $fixture 'storage'
$profile = Join-Path $fixture 'profile'
$owner = Join-Path $fixture 'testing'
$peer = Join-Path $fixture 'contracts'
$third = Join-Path $fixture 'hardware'
$null = [IO.Directory]::CreateDirectory($root)
$null = [IO.Directory]::CreateDirectory($profile)

function Assert($Value, [string]$Message) { if (!$Value) { throw $Message } }
function Invoke-Storage([string[]]$Arguments, [string]$Blocked) {
    $reply = & $shell -NoProfile -File $cli -Repository $owner @Arguments | ConvertFrom-Json -AsHashtable
    $exitCode = $LASTEXITCODE
    if ($Blocked) {
        Assert ($exitCode -eq 1 -and $reply.status -ceq 'BLOCKED' -and $reply.reason -like "*$Blocked*") "Unexpected rejection: $($reply.reason)"
        return
    }
    Assert ($exitCode -eq 0 -and $reply.status -ceq 'PASS') "Storage call failed: $($reply['reason'])"
    $reply.result
}

$names = @('CIRNET_STORAGE','CIRNET_LOCAL_STORAGE_ROOT','LOCALAPPDATA','XDG_DATA_HOME','CIRNET_ARTIFACTS_TASK_KEY',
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
    $env:LOCALAPPDATA = $env:XDG_DATA_HOME = $profile
    Invoke-Storage @('-Action','AllocateArtifacts') 'Configure CIRNET_STORAGE'
    $env:CIRNET_STORAGE = $root
    $env:CIRNET_ARTIFACTS_TASK_KEY = 'a' * 32
    $planned = Invoke-Storage @('-Action','ResolveArtifacts')
    Assert (!(Test-Path -LiteralPath $planned.directory)) 'ResolveArtifacts allocated a directory.'
    $first = Invoke-Storage @('-Action','AllocateArtifacts')
    Assert ($first.directory -ceq $planned.directory -and $first.markerSha256 -cmatch '^[a-f0-9]{64}$') 'Allocation differs from the preview.'
    Assert ((Split-Path -Parent $first.directory) -ceq (Join-Path $root '.cirnet-build-output/cirnet-testing').Replace('/', [IO.Path]::DirectorySeparatorChar)) 'Single-repository namespace differs.'

    $otherProfile = Join-Path $fixture 'other-profile'
    $null = [IO.Directory]::CreateDirectory($otherProfile)
    $env:LOCALAPPDATA = $env:XDG_DATA_HOME = $otherProfile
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

    $env:CIRNET_ARTIFACTS_CONTEXT = @{ version = 1; owner = "git:$owner"; roots = @($peer,$third,$owner) | Sort-Object -CaseSensitive } |
        ConvertTo-Json -Compress
    $shared = Invoke-Storage @('-Action','AllocateArtifacts')
    $env:CIRNET_ARTIFACTS_SESSION = $shared.directory
    $sharedAgain = Invoke-Storage @('-Action','ResolveArtifacts')
    Assert ($shared.markerSha256 -ceq $sharedAgain.markerSha256 -and $shared.context.roots.Count -eq 3) 'Shared session did not resume.'
    Assert ((Split-Path -Parent $shared.directory) -ceq (Join-Path $root 'cirnet-testing-storage/shared-builds').Replace('/', [IO.Path]::DirectorySeparatorChar)) 'Shared namespace differs.'
    $env:CIRNET_ARTIFACTS_CONTEXT = $env:CIRNET_ARTIFACTS_SESSION = $null

    $unowned = Join-Path $first.parent 'cirnet-unowned'
    $null = [IO.Directory]::CreateDirectory($unowned)
    Invoke-Storage @('-Action','AllocateArtifacts','-Session',$unowned) 'artifact-session'

    $env:CIRNET_STORAGE = $null
    $env:CIRNET_LOCAL_STORAGE_ROOT = $root
    $legacy = Invoke-Storage @('-Action','AllocateArtifacts')
    Assert ($legacy.directory -ceq $first.directory) 'Legacy root selection changed the canonical artifact namespace.'
    $env:CIRNET_LOCAL_STORAGE_ROOT = $null
    $env:LOCALAPPDATA = $env:XDG_DATA_HOME = $profile
    $locator = Join-Path $profile 'CIRNET/storage.json'
    $null = [IO.Directory]::CreateDirectory((Split-Path -Parent $locator))
    @{ schemaVersion = 1; root = $root } | ConvertTo-Json -Compress | Set-Content -LiteralPath $locator
    $saved = Invoke-Storage @('-Action','ResolveArtifacts')
    Assert ($saved.source -ceq 'profile' -and $saved.directory -ceq $first.directory) 'Saved root changed the artifact selection.'
    $env:CIRNET_STORAGE = Join-Path $fixture 'missing'
    Invoke-Storage @('-Action','AllocateArtifacts') 'unavailable'

    "PASS single session $($first.directory) SHA-256 $($first.markerSha256)"
    "PASS shared session $($shared.directory) SHA-256 $($shared.markerSha256)"
}
finally {
    foreach ($name in $names) {
        [Environment]::SetEnvironmentVariable($name, $original[$name] ?? [NullString]::Value)
    }
}
exit 0
