#requires -Version 7.2
[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$root = (Get-Item "$PSScriptRoot/../..").FullName
Import-Module "$root/scripts/shared/KnowledgeProfile.psm1"
foreach ($case in Get-Content "$root/profiles/schema/conformance.tsv") {
    $expected, $text = $case.Split('|', 2)
    $valid = $true
    try { $null = ConvertFrom-CirnetKnowledgeProfile ($text.Replace('|', [char]10)) }
    catch { $valid = $false }
    if ($valid -ne ($expected -ceq 'valid')) { throw "Profile parity failed for $case" }
}
$fixture = Join-Path ([IO.Path]::GetTempPath()) ('workflow-' + [guid]::NewGuid().ToString('N'))
$repo = Join-Path $fixture 'project'
$store = Join-Path $fixture 'storage'
$previous = $env:CIRNET_STORAGE
$manager = Join-Path $root 'scripts/task-continuity.ps1'
function Write-InputFile($Path, $Content) {
    $path = Join-Path $fixture $Path
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
    [IO.File]::WriteAllText($path, $Content)
}
try {
    [void][IO.Directory]::CreateDirectory($store)
    $env:CIRNET_STORAGE = $store
    Write-InputFile 'project/profiles/demo/knowledge.tsv' ("version 1|languages manual|kind skills abilities|kind workflows steps|workspace selected toolchains pinned review|stage read|stage edit|stage verify".Replace(' ',[char]9).Replace('|',[char]10))
    Write-InputFile 'project/manual/steps/review.md' '# Review'
    Write-InputFile 'project/AGENTS.md' '# Local rules'
    Write-InputFile 'project/manual/design.md' '# Design'
    & git -C $repo init -q --template=
    & git -C $repo remote add origin https://example.invalid/team/editor.git
    & git -C $repo config --local cirnet.storageIdentity origin-v1
    & git -C $repo add -- .
    & git -C $repo -c user.name=Fixture -c user.email=fixture@example.invalid -c commit.gpgsign=false -c core.hooksPath=disabled commit -qm start
    if ($LASTEXITCODE) { throw 'Cannot seed local project.' }
    $revision = & git -C $repo rev-parse HEAD
    Write-InputFile 'task.md' (@('Original Task','Objectives','Acceptance Criteria','Architecture & Rules','Scope & Authorization','Plans & Specs') | ForEach-Object { "## $_" + [char]10 + '- Test the isolated workflow.' + [char]10 } | Out-String)
    Write-InputFile 'progress.md' (@('Completed Work','Pending Work','Decisions & Blockers','Next Action','Re-verification') | ForEach-Object { "## $_" + [char]10 + 'Fixture initialized.' + [char]10 } | Out-String)
    Write-InputFile 'acceptance.json' '[{"id":"workflow","checks":[]}]'
    Write-InputFile 'refs.json' '{"documents":[{"repository":"primary","kind":"rules","path":"AGENTS.md"},{"repository":"primary","kind":"architecture","path":"manual/design.md"}],"relatedRepositories":[]}'
    Import-Module "$root/scripts/continuity/Repository.psm1"
    $id = Get-CirnetRepositoryId (Get-ContinuityRepository $repo)
    if ($id -cnotmatch '^repo-[a-f0-9]{64}$') { throw 'Missing explicit storage binding.' }
    $identity = @{ repository=$id; managementOwner=$id; storageNamespace=$id }
    $profile = @{ schemaVersion=1; knowledgeProfile='demo'; workspaceIdentity=$identity }
    $shell = (Get-Process -Id $PID).Path
    foreach ($expected in 'PASS','BLOCKED') {
        Write-InputFile 'profile.json' ($profile | ConvertTo-Json)
        $reply = & $shell -NoProfile -File "$root/desktop/read-core.ps1" -Query Workspace -Repository $repo -Revision $revision -Engine unused -Profile "$fixture/profile.json" | ConvertFrom-Json
        if ($reply.sections[0].status -cne $expected) { throw "Unexpected workspace response for $expected." }
        if ($expected -ceq 'PASS' -and $reply.sections[0].data.binding.identity.managementOwner -cne $id) { throw 'Unbound owner.' }
        $identity.managementOwner = 'cirnet-devkit'
    }
    $task = @{Repository=$repo; TaskId='profile-test'; AgentFamily='codex'; ConfirmScope=$true}
    $seed = @{TaskFile="$fixture/task.md"; ProgressFile="$fixture/progress.md"; ReferencesFile="$fixture/refs.json"; AcceptanceFile="$fixture/acceptance.json"}
    $binding = @{WorkflowProfile='demo'; WorkflowRevision=$revision}
    $start = & $manager save @task @seed @binding -WorkflowStage read
    foreach ($stage in 'verify','unknown') {
        $rejected = $false
        try { & $manager save @task @binding -ExpectedCheckpointId $start.CheckpointId -WorkflowStage $stage }
        catch { if ($_.Exception.Message -notlike '*current or next*') { throw }; $rejected = $true }
        if (!$rejected) { throw 'Invalid transition was accepted.' }
    }
    $rejected = $false
    try { & $manager save @task -ExpectedCheckpointId $start.CheckpointId -WorkflowProfile demo -WorkflowRevision ('0'*40) -WorkflowStage edit }
    catch { $rejected = $true }
    if (!$rejected) { throw 'Unavailable workflow revision accepted.' }
    $next = & $manager save @task @binding -ExpectedCheckpointId $start.CheckpointId -WorkflowStage edit
    $resumed = & $manager resume @task -ConfirmContinuation
    if (!$resumed.CanContinue -or $resumed.CheckpointId -cne $next.CheckpointId -or
        !$resumed.Progress.Contains("demo $revision ") -or !$resumed.Progress.Contains(' edit -->')) { throw 'Workflow checkpoint not recovered.' }
    'PASS shared profile conformance and offline non-CIRNET workflow transitions'
} finally {
    $env:CIRNET_STORAGE = $previous
}
