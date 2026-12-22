#requires -Version 7.2
param(
    [Parameter(Mandatory)][string]$Engine,
    [string]$Repository = (Resolve-Path "$PSScriptRoot/../..").Path,
    [string]$Profile
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$revision = (git -C $Repository rev-parse HEAD).Trim()
$bridge = Join-Path $PSScriptRoot '../read-core.ps1'
$pwsh = (Get-Process -Id $PID).Path
$arguments = @('-NoProfile','-NonInteractive','-File',$bridge,
    '-Repository',$Repository,'-Engine',$Engine)
if ($Profile) { $arguments += @('-Profile',$Profile) }
function Read-Dashboard([string]$Query, [string]$Record = '', [string]$SourceRevision = $revision) {
    $selection = @('-Query',$Query,'-Revision',$SourceRevision)
    if ($Record) { $selection += @('-Record',$Record) }
    $response = & $pwsh @arguments @selection | ConvertFrom-Json -AsHashtable -Depth 48
    if ($LASTEXITCODE -ne 0 -or $response.schemaVersion -ne 1 -or
        $response.repository -cne $Repository -or $response.revision -cne $SourceRevision -or
        $response.mode -cne 'actual' -or $response.query -cne $Query -or $response.record -cne $Record) {
        throw "Dashboard response identity mismatch for $Query."
    }
    $response.sections
}

$overview = Read-Dashboard Overview
$validation = $overview | Where-Object id -CEQ 'Validation'
if ($validation.status -cne 'PASS' -or $validation.data.result.taskCount -lt 1) { throw 'Actual task summary missing.' }
$task = Read-Dashboard Task NV-010
if ($task[0].data.result.task.id -cne 'NV-010' -or $task[1].data.text -notmatch 'Acceptance criteria') {
    throw 'Pinned task detail or verified source content missing.'
}
$operationsId = 'NV-010@' + $task[0].data.result.task.executionSha256
$handoff = Read-Dashboard TaskHandoff $operationsId
if ($handoff.status -cne 'PASS' -or $handoff.data.managementRevision -cne $revision -or
    $handoff.data.result.taskId -cne 'NV-010' -or $handoff.data.result.state -cne 'handoff-only' -or
    $handoff.data.result.managementAuthority -cne 'staged-read-only' -or
    $handoff.data.result.context.task.executionSha256 -cne $task[0].data.result.task.executionSha256) {
    throw 'The selected task handoff does not preserve the exact staged identity.'
}
foreach ($operation in 'TaskHandoff','TaskVerification') {
    $bad = Read-Dashboard $operation ('NV-010@' + ('0' * 64))
    if ($bad.status -cne 'BLOCKED') { throw "Stale task selection was accepted by $operation." }
}
$parent = (git -C $Repository rev-parse "HEAD^").Trim()
$staleRevision = Read-Dashboard TaskHandoff $operationsId $parent
if ($staleRevision.status -cne 'BLOCKED' -or $staleRevision.reason -notmatch 'worktree HEAD differs') {
    throw 'A stale management revision was accepted for handoff.'
}
if ($Profile) {
    $verification = Read-Dashboard TaskVerification $operationsId
    if ($verification.status -cne 'PASS' -or $verification.data.result.task.revision -cne $revision -or
        $verification.data.result.task.result.task.id -cne 'NV-010' -or
        $verification.data.result.acceptance.ownerAccepted) {
        throw 'The verification preview lost its selected task, revision, or external acceptance gate.'
    }
}
$legacyProfile = [IO.Path]::GetTempFileName()
try {
    @{ schemaVersion = 1; contextRepository = 'unused-relative-context-path' } | ConvertTo-Json |
        Set-Content -LiteralPath $legacyProfile
    foreach ($query in @('Repositories', 'Continuity')) {
        $probe = @('-NoProfile', '-NonInteractive', '-File', $bridge, '-Repository', $Repository, '-Engine', $Engine,
            '-Revision', $revision, '-Query', $query, '-Profile', $legacyProfile)
        $response = & $pwsh @probe | ConvertFrom-Json -AsHashtable -Depth 48
        if ($LASTEXITCODE -ne 0 -or !$response.sections -or @($response.sections | Where-Object status -CNE 'PASS').Count) {
            throw "An obsolete Context profile path affected $query."
        }
        if ($query -ceq 'Repositories' -and ($response.sections.Count -ne 1 -or
            $response.sections[0].id -cne 'Selected Rules worktree' -or $response.sections[0].data.path -cne $Repository)) {
            throw 'Repository inspection did not resolve only the Testing checkout.'
        }
    }
}
finally { [IO.File]::Delete($legacyProfile) }
$references = Read-Dashboard Rules
if ($references.status -cne 'PASS' -or @($references.data | Where-Object { !$_.available }).Count -ne 0) {
    throw 'Pinned reference catalog is incomplete.'
}
foreach ($pair in ($references.data | Group-Object { $_.key })) {
    if ($pair.Count -ne 2 -or (($pair.Group.language | Sort-Object) -join ',') -cne 'en,vi') {
        throw "Unpaired pinned reference: $($pair.Name)."
    }
}
foreach ($id in 'AGENTS.md','vi-architecture','verification-skill','vi-verification-skill') {
    $row = $references.data | Where-Object id -CEQ $id
    $document = Read-Dashboard Document $id
    if (!$row -or $document.status -cne 'PASS' -or $document.data.path -cne $row.path -or
        $document.data.revision -cne $revision -or $document.data.sha256 -cnotmatch '^[0-9a-f]{64}\z' -or
        !$document.data.text) {
        throw "Pinned reference identity or contents missing for $id."
    }
}
$forbiddenDocument = Read-Dashboard Document '../AGENTS.md'
if ($forbiddenDocument.status -cne 'BLOCKED') { throw 'The document reader accepted traversal.' }
$search = Read-Dashboard SearchDocuments
if ($search.status -cne 'PASS' -or !($search.data.documents | Where-Object id -CEQ 'vi-architecture') -or
    !($search.data.documents | Where-Object id -CEQ 'decisions/dec-008.md')) {
    throw 'Global search omitted available reference or Archive content.'
}
$archive = Read-Dashboard Archive
if (!($archive.data | Where-Object path -CEQ 'decisions/dec-008.md')) { throw 'Imported decision missing.' }
$unknown = Read-Dashboard Task NV-999
if (!$unknown -or ($unknown | Where-Object status -CNE 'BLOCKED')) { throw 'Unavailable task escaped the read boundary.' }
$invalid = Read-Dashboard Task '../AGENTS.md'
if (!$invalid -or ($invalid | Where-Object status -CNE 'BLOCKED')) { throw 'Traversal argument was accepted.' }
foreach ($query in 'Step','Execute','Apply','save','publish') {
    & $pwsh @arguments -Revision $revision -Query $query 2>$null
    if ($LASTEXITCODE -eq 0) { throw "Dashboard exposed a write operation ($query)." }
}
'PASS committed records, pinned operation previews and bilingual references, stale-ref/digest rejection, global search, archive and read-only boundary'
exit 0
