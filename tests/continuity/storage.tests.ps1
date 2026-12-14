#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$manager = Join-Path $repo 'scripts/task-continuity.ps1'
$storage = Join-Path $repo 'scripts/continuity/storage.ps1'
$pwsh = (Get-Process -Id $PID).Path
$temp = [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath([IO.Path]::GetTempPath()))
$fixture = Join-Path $temp ('cirnet-storage-test-' + [guid]::NewGuid().ToString('N'))
$original = @($env:CIRNET_STORAGE, $env:CIRNET_LOCAL_STORAGE_ROOT, $env:LOCALAPPDATA)

function Assert([bool]$Condition, [string]$Message) { if (!$Condition) { throw $Message } }

function Invoke-Git([string]$Directory, [string[]]$Arguments) {
    $result = & git -C $Directory -c core.autocrlf=false -c commit.gpgsign=false -c "core.hooksPath=$fixture/no-hooks" @Arguments
    if ($LASTEXITCODE) { throw "Git fixture failed: $($Arguments[0])" }
    $result
}

function New-Worktree([string]$Name, [string]$Origin) {
    $path = Join-Path $fixture $Name
    [void][IO.Directory]::CreateDirectory($path)
    Invoke-Git $path @('init','--quiet','--template=','-b','master')
    [IO.File]::WriteAllText((Join-Path $path 'AGENTS.md'), 'Fixture')
    Invoke-Git $path @('add','AGENTS.md')
    Invoke-Git $path @('-c','user.name=Fixture','-c','user.email=fixture@example.invalid','commit','--quiet','-m','seed')
    Invoke-Git $path @('remote','add','origin',$Origin)
    $path
}

function Invoke-Storage([string[]]$Arguments, [string]$Reason) {
    $json = & $pwsh -NoProfile -NonInteractive -File $storage -Repository $primary @Arguments
    $exitCode = $LASTEXITCODE
    $reply = $json | ConvertFrom-Json
    if ($Reason) {
        Assert ($exitCode -ne 0 -and $reply.status -ceq 'BLOCKED' -and $reply.reason -like "*$Reason*") "Expected '$Reason': $json"
        return
    }
    Assert ($exitCode -eq 0 -and $reply.status -ceq 'PASS') "Storage failed: $json"
    $reply.result
}

function Apply-Storage([string[]]$Arguments, $Preview, [string]$Reason) {
    Invoke-Storage ($Arguments + @('-ExpectedPreview',$Preview.fingerprint,'-ConfirmChange')) $Reason
}

try {
    $primary = New-Worktree 'primary' 'https://github.com/cirnetlab/cirnet-testing.git'
    $other = New-Worktree 'future-tool' 'git@github.com:cirnetlab/cirnet-future-tool.git'
    $null = New-Worktree 'unrelated' 'https://github.com/unrelated/cirnet-future-tool.git'
    $main = Join-Path $fixture 'central'
    $target = Join-Path $fixture 'destination'
    $restore = Join-Path $fixture 'restored'
    foreach ($path in @($main,$target,$restore)) { [void][IO.Directory]::CreateDirectory($path) }
    if ($IsWindows) { $env:LOCALAPPDATA = Join-Path $fixture 'profile' }
    $env:CIRNET_LOCAL_STORAGE_ROOT = Join-Path $fixture 'unavailable'
    $env:CIRNET_STORAGE = $main
    $inspection = Invoke-Storage @('-Action','Inspect','-DiscoveryRoot',$fixture)
    Assert ($inspection.source -ceq 'CIRNET_STORAGE') 'Canonical environment precedence failed.'
    Assert ($inspection.repositories.Count -eq 2 -and $inspection.repositories.id -ccontains 'cirnet-future-tool' -and
        $inspection.rejectedCheckouts -eq 1) 'Repository discovery did not validate new identities dynamically.'
    $null = Invoke-Storage @('-Action','Configure','-Root',$target) 'environment override'

    $scope = @{ Repository=$primary; AgentFamily='codex'; ConfirmScope=$true }
    $seed = @{ TaskFile=(Join-Path $fixture 'task.md'); ProgressFile=(Join-Path $fixture 'progress.md')
        ReferencesFile=(Join-Path $fixture 'refs.json'); RequiredCheck=@('fixture-test') }
    @'
## Original Task
Check the storage fixture.
## Objectives
Verify storage resolution and copying.
## Acceptance Criteria
- Verify the fixture.
## Architecture & Rules
Use the isolated workspace.
## Scope & Authorization
Operate on created test files.
## Plans & Specs
Restore the fixture.
'@ | Set-Content $seed.TaskFile
    @'
## Completed Work
Prepared the fixture.
## Pending Work
Verify the fixture.
## Decisions & Blockers
Use exact worktree identity.
## Next Action
Run the local check.
## Re-verification
Inspect pointers and seals.
'@ | Set-Content $seed.ProgressFile
    $references = @{ documents = @(@{repository='primary';kind='architecture';path='AGENTS.md'},@{repository='primary';kind='rules';path='AGENTS.md'})
        relatedRepositories = @() }
    $references | ConvertTo-Json -Depth 8 | Set-Content $seed.ReferencesFile
    $single = & $manager save @scope @seed -TaskId storage-local
    Assert ($single.CheckpointDirectory -like '*cirnet-testing*') 'Single task used the wrong namespace.'
    $revision = Invoke-Git $other @('rev-parse','HEAD')
    $references.relatedRepositories = @(@{id='cirnet-future-tool';revision=$revision;access='read'})
    $references | ConvertTo-Json -Depth 8 | Set-Content $seed.ReferencesFile
    $shared = & $manager save @scope @seed -TaskId storage-shared -RelatedRoot @{'cirnet-future-tool'=$other}
    Assert ($shared.CheckpointDirectory -like '*cirnet-shared-repository*') 'Multi-repository task used the wrong namespace.'
    $state = Get-Content -LiteralPath (Join-Path $shared.CheckpointDirectory 'state.json') -Raw | ConvertFrom-Json
    Assert ($state.references.relatedRepositories[0].worktree -ceq $other) 'Related worktree was not sealed.'
    $resumed = & $manager resume @scope -TaskId storage-shared -RelatedRoot @{'cirnet-future-tool'=$other}
    Assert ($resumed.CheckpointId -ceq $shared.CheckpointId -and !$resumed.ReferenceProblems.Count) 'Shared resume lost the exact binding.'
    $blocked = & $manager resume @scope -TaskId storage-shared -RelatedRoot @{'cirnet-future-tool'=$primary}
    Assert ($blocked.ReferenceProblems.Count -gt 0) 'Shared resume accepted the wrong related worktree.'
    $catalog = Invoke-Storage @('-Action','List','-Operation','Migrate','-Area','checkpoints')
    Assert ($catalog.items.Count -eq 1 -and $catalog.items[0].id -ceq 'storage-local') 'The repository catalog exposed the wrong checkpoint.'
    $catalog = Invoke-Storage @('-Action','List','-Operation','Migrate','-Area','shared')
    Assert ($catalog.items.Count -eq 1 -and $catalog.items[0].id -ceq 'storage-shared') 'The shared catalog exposed the wrong checkpoint.'
    $catalog = Invoke-Storage @('-Action','List','-Operation','Archive','-Area','checkpoints')
    Assert ($catalog.items.Count -eq 0) 'An open checkpoint appeared as an archive candidate.'
    $null = Invoke-Storage @('-Action','List','-Operation','Cleanup','-ConfirmChange','-ExpectedPreview',('a'*64)) 'read-only'
    Write-Output 'PASS resolver, dynamic discovery, scoped catalogs and shared worktree seals'

    $move = @('-Action','migrate','-Area','CHECKPOINTS','-Item','storage-local','-TargetRoot',$target)
    $preview = Invoke-Storage $move
    Assert ($preview.plan.integrity -eq 'PASS' -and $preview.plan.entries -gt 4 -and
        !(Test-Path -LiteralPath $preview.plan.destination)) 'Migration preview did not verify without mutation.'
    $null = Invoke-Storage ($move + @('-ExpectedPreview',$preview.fingerprint)) 'explicit confirmation'
    $applied = Apply-Storage $move $preview
    Assert ($applied.applied -and (Test-Path -LiteralPath $applied.plan.source)) 'Migration did not retain original data.'
    $null = Invoke-Storage $move 'already exists'
    $env:CIRNET_STORAGE = $target
    $resumed = & $manager resume @scope -TaskId storage-local
    Assert ($resumed.TaskKey -ceq $single.TaskKey -and $resumed.CheckpointId -ceq $single.CheckpointId) 'Migration broke checkpoint resume.'
    $env:CIRNET_STORAGE = $main
    $null = Invoke-Storage @('-Action','Archive','-Item','storage-local') 'open checkpoint'
    Write-Output 'PASS migration confirmation, conflict rejection and exact checkpoint resume'

    $artifact = Join-Path $main '.cirnet-build-output/cirnet-testing/dashboard'
    [void][IO.Directory]::CreateDirectory($artifact)
    $file = Join-Path $artifact 'build.json'
    [IO.File]::WriteAllText($file, 'artifact fixture')
    $lock = [IO.File]::Open((Join-Path $artifact 'build.lock'), 'OpenOrCreate', 'ReadWrite', 'None')
    $catalog = Invoke-Storage @('-Action','List','-Operation','Archive','-Area','artifacts')
    Assert ($catalog.items.Count -eq 1 -and $catalog.items[0].path -ceq $artifact) 'Artifact catalog did not select the resolved folder.'
    $archive = @('-Action','Archive','-Area','artifacts','-Item',$catalog.items[0].id)
    try { $null = Invoke-Storage $archive 'active build' }
    finally { $lock.Dispose() }
    $preview = Invoke-Storage $archive
    [IO.File]::WriteAllText($file, 'new fixture bytes')
    $null = Apply-Storage $archive $preview 'preview changed'
    $archived = Apply-Storage $archive (Invoke-Storage $archive)
    $catalog = Invoke-Storage @('-Action','List','-Operation','Restore','-Area','artifacts')
    Assert ($catalog.items.Count -eq 1 -and $catalog.items[0].state -ceq 'archived') 'Archive catalog did not resolve the receipt.'
    $restoreArgs = @('-Action','Restore','-Area','artifacts','-Item',$catalog.items[0].id,'-TargetRoot',$restore)
    $restored = Apply-Storage $restoreArgs (Invoke-Storage $restoreArgs)
    Assert ((Get-FileHash $file).Hash -ceq (Get-FileHash (Join-Path $restored.plan.destination 'build.json')).Hash) 'Restored bytes differ.'
    [IO.File]::WriteAllText((Join-Path $archived.plan.destination 'payload/build.json'), 'tampered')
    $null = Invoke-Storage @('-Action','Restore','-Area','artifacts','-Item','dashboard','-TargetRoot',$target) 'integrity'
    $null = Invoke-Storage @('-Action','Migrate','-Area','artifacts','-Item','../dashboard','-TargetRoot',$target) 'directory name'
    Write-Output 'PASS active build protection, stale preview rejection, archive and artifact restore'

    $verify = Join-Path $repo 'scripts/run-verification.ps1'
    $run = [guid]::NewGuid().ToString('N')
    $runPath = Join-Path $main ".cirnet-build-output/cirnet-testing/verification/v1/$run"
    [void][IO.Directory]::CreateDirectory($runPath)
    $revision = Invoke-Git $primary @('rev-parse','HEAD')
    $reportPath = Join-Path $runPath 'report.json'
    $record = @{schemaVersion=1;runId=$run;repository=$primary;revision=$revision;checkId='fixture'
        kind='test';status='PASS';state='Finished';counts=@{total=1;passed=1};benchmark=$null
        completedAt='2026-12-14T00:00:00Z';reportPath=$reportPath}
    $record | ConvertTo-Json | Set-Content $reportPath
    $historyJson = & $pwsh -NoProfile -File $verify -Action History -Repository $primary -Revision $revision
    Assert (!$LASTEXITCODE -and ($historyJson | ConvertFrom-Json).result.runs[0].runId -ceq $run) 'Central verification history lookup failed.'
    $request = Join-Path $fixture 'export.json'
    @{runId=$run} | ConvertTo-Json | Set-Content $request
    $export = & $pwsh -NoProfile -File $verify -Action Export -Repository $primary -Revision $revision -RequestFile $request
    Assert (!$LASTEXITCODE -and ($export | ConvertFrom-Json).result.report.reportPath -ceq $reportPath) 'Central verification artifact retrieval failed.'
    Write-Output 'PASS central Testing history and artifact retrieval'

    $id = [guid]::NewGuid().ToString('N')
    $stage = Join-Path $main ".cirnet/storage-staging/$id"
    [void][IO.Directory]::CreateDirectory($stage)
    [IO.File]::WriteAllText((Join-Path $stage 'stage.json'), ('{"schemaVersion":1,"kind":"cirnet-storage-stage","id":"' + $id + '"}'))
    [IO.File]::WriteAllText((Join-Path $stage 'incomplete.tmp'), 'partial')
    $catalog = Invoke-Storage @('-Action','List','-Operation','Cleanup')
    Assert ($catalog.items.Count -eq 1 -and $catalog.items[0].id -ceq $id) 'Cleanup catalog did not validate the staging transaction.'
    $cleanup = @('-Action','Cleanup','-Item',$catalog.items[0].id)
    $preview = Invoke-Storage $cleanup
    $lock = [IO.File]::Open((Join-Path $main '.cirnet/storage-operation.lock'), 'Open', 'ReadWrite', 'None')
    try { $null = Apply-Storage $cleanup $preview 'holds this root' }
    finally { $lock.Dispose() }
    $null = Apply-Storage $cleanup $preview
    Assert (!(Test-Path -LiteralPath $stage) -and (Test-Path -LiteralPath $file)) 'Recovery removed data outside staging.'
    if ($IsWindows) {
        $env:CIRNET_STORAGE = $env:CIRNET_LOCAL_STORAGE_ROOT = $null
        $null = New-Worktree 'discovery/another' 'https://github.com/cirnetlab/cirnet-discovered.git'
        $discovery = Join-Path $fixture 'discovery'
        $configure = @('-Action','Configure','-Root',$main,'-DiscoveryRoot',$discovery)
        $preview = Invoke-Storage $configure
        Assert ($preview.plan.discoveryRoot -ceq $discovery) 'The preview did not bind the discovery folder.'
        $null = Apply-Storage @('-Action','Configure','-Root',$main,'-DiscoveryRoot',$fixture) $preview 'preview changed'
        $null = Apply-Storage $configure $preview
        $profileData = Get-Content -LiteralPath (Join-Path $env:LOCALAPPDATA 'CIRNET/storage.json') -Raw | ConvertFrom-Json -AsHashtable
        Assert ($profileData.Count -eq 2 -and $profileData.root -ceq $main) 'Saving discovery changed the root profile schema.'
        $configured = Invoke-Storage @('-Action','Inspect')
        Assert ($configured.discovery -ceq $discovery -and $configured.repositories.id -ccontains 'cirnet-discovered') 'The saved discovery folder was not reused.'
        Assert ($configured.repositories.id -cnotcontains 'cirnet-future-tool') 'The saved discovery folder was ignored.'
        Assert ((Invoke-Storage @('-Action','Inspect')).source -ceq 'profile') 'Saved profile was not selected by the CLI.'
        Assert ((& $manager resume @scope -TaskId storage-local).CheckpointId -ceq $single.CheckpointId) 'Agent cannot read saved storage configuration.'
    }
    Write-Output 'PASS interrupted staging recovery and persistent configuration'
}
finally {
    $env:CIRNET_STORAGE, $env:CIRNET_LOCAL_STORAGE_ROOT, $env:LOCALAPPDATA = $original
    if ((Split-Path -Parent $fixture) -ceq $temp -and (Split-Path -Leaf $fixture) -match '^cirnet-storage-test-[a-f0-9]{32}$' -and
        (Test-Path -LiteralPath $fixture)) { Remove-Item -LiteralPath $fixture -Recurse -Force }
}
