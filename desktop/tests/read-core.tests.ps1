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
if (($overview | Where-Object id -CEQ 'Working plans').status -cne 'PASS' -or
    ($overview | Where-Object { $_.id -cin @('Validation','Project','Execution') })) {
    throw 'Current overview must use the working ledger without historical task execution.'
}
$roadmap = Read-Dashboard Roadmap
if ($roadmap.id -cne 'Working plans' -or $roadmap.status -cne 'PASS') { throw 'Current roadmap did not use the ledger.' }
if (!(Read-Dashboard Quality | Where-Object id -CEQ 'Tools') -or
    !(Read-Dashboard Benchmark | Where-Object id -CEQ 'Benchmark evidence')) {
    throw 'The independent quality and benchmark routes were lost.'
}
$task = Read-Dashboard Task NV-010
if ($task[0].data.result.task.id -cne 'NV-010' -or $task[1].data.text -notmatch 'Acceptance criteria') {
    throw 'Pinned task detail or verified source content missing.'
}
$historyRevision = $task[0].data.revision
if ($task[1].data.revision -cne $historyRevision) { throw 'Task details and source disagree on the archive revision.' }
$operationsId = 'NV-010@' + $task[0].data.result.task.executionSha256
$handoff = Read-Dashboard TaskHandoff $operationsId
if ($historyRevision -cne $revision) {
    if ($historyRevision -cne '69c60bd5a80a26fbce793f57924dac48ee642396' -or $handoff.status -cne 'BLOCKED' -or
        (Read-Dashboard TaskVerification $operationsId).status -cne 'BLOCKED') {
        throw 'Historical fallback broadened the active task operation boundary.'
    }
} elseif ($handoff.status -cne 'PASS' -or $handoff.data.managementRevision -cne $revision -or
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
if ($Profile -and $historyRevision -ceq $revision) {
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
$workspace = Read-Dashboard Workspace
if ($workspace.status -cne 'PASS' -or $workspace.data.revision -cne $revision) { throw 'Workspace revision mismatch.' }
$roots = @('AGENTS.md'; foreach ($language in $workspace.data.languages.Keys) {
    $prefix = $workspace.data.languages[$language]
    if ($language -ceq 'vi') { "$prefix/AGENTS.md" }
    foreach ($kind in $workspace.data.categories.Values) { "$prefix/$kind" }
})
$expected = @(git -C $Repository ls-tree -r --name-only $revision -- @roots | Where-Object { $_ -match '\.md$' })
if (Compare-Object ($references.data.path | Sort-Object) ($expected | Sort-Object) -CaseSensitive) {
    throw 'Reference catalog does not match the pinned Markdown inventory.'
}
foreach ($pair in ($references.data | Group-Object { $_.key } -CaseSensitive)) {
    if ($pair.Count -gt 2 -or @($pair.Group.language | Sort-Object -Unique).Count -ne $pair.Count) {
        throw "Duplicated pinned reference variant: $($pair.Name)."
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
$indexed = @($search.data.documents | Where-Object route -CEQ 'Rules')
if ($search.status -cne 'PASS' -or !$search.data.referenceCatalogAvailable -or $search.data.incomplete -or
    (Compare-Object ($references.data.path | Sort-Object) ($indexed.path | Sort-Object) -CaseSensitive) -or
    $search.data.referenceTotal -ne $references.data.Count -or $search.data.indexedReferences -ne $indexed.Count -or
    (Compare-Object ($references.data.id | Sort-Object) ($indexed.id | Sort-Object) -CaseSensitive) -or
    !($search.data.documents | Where-Object id -CEQ 'decisions/dec-008.md')) {
    throw 'Global search omitted available reference or Archive content.'
}
$navigation = @($references.data | Where-Object navigationIndex -eq $true)
if ((($navigation.path | Sort-Object) -join ',') -cne $(if (git -C $Repository ls-tree --name-only $revision -- knowledge/en/skills/README.md) {
    'knowledge/en/skills/README.md,knowledge/vi/skills/README.md'
} else { 'en/skills/README.md,vi/skills/README.md' })) {
    throw 'Only the Skills navigation indexes should be hidden in the library.'
}
$archive = Read-Dashboard Archive
$decision = $archive.data | Where-Object path -CEQ 'decisions/dec-008.md'
$decisionSource = Read-Dashboard Document 'decisions/dec-008.md'
if (!$decision -or $decision.revision -cne $historyRevision -or $decisionSource.status -cne 'PASS' -or
    $decisionSource.data.revision -cne $decision.revision -or $decisionSource.data.sha256 -cne $decision.sha256) {
    throw 'The imported decision and document read disagree on the historical source.'
}
$unknown = Read-Dashboard Task NV-999
if (!$unknown -or ($unknown | Where-Object status -CNE 'BLOCKED')) { throw 'Unavailable task escaped the read boundary.' }
$invalid = Read-Dashboard Task '../AGENTS.md'
if (!$invalid -or ($invalid | Where-Object status -CNE 'BLOCKED')) { throw 'Traversal argument was accepted.' }
foreach ($query in 'Step','Execute','Apply','save','publish') {
    & $pwsh @arguments -Revision $revision -Query $query 2>$null
    if ($LASTEXITCODE -eq 0) { throw "Dashboard exposed a write operation ($query)." }
}
# This repository lives in the isolated test output and never touches the owner's ledger.
$fixture = [IO.Directory]::CreateTempSubdirectory('cirnet-reference-')
try {
    $fixtureRoot = $fixture.FullName
    function Invoke-FixtureGit([string[]]$GitArgs) {
        $result = git -C $fixtureRoot -c user.name='Reference Fixture' -c user.email='fixture@example.invalid' @GitArgs
        if ($LASTEXITCODE) { throw "Reference fixture Git operation failed: $($GitArgs[0])." }
        $result
    }
    function Write-FixtureDocument([string]$Path, [string]$Contents) {
        $absolute = Join-Path $fixtureRoot $Path
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($absolute))
        [IO.File]::WriteAllText($absolute, $Contents)
    }
    function Read-FixtureReference([string]$Commit, [string]$Query, [string]$Id = '', [string]$Pack = '') {
        $parameters = @('-NoProfile','-NonInteractive','-File',$bridge,'-Repository',$fixtureRoot,
            '-Revision',$Commit,'-Engine',$Engine,'-Query',$Query)
        if ($Id) { $parameters += @('-Record',$Id) }
        if ($Pack) {
            $settings = Join-Path $fixtureRoot 'selected.json'
            [IO.File]::WriteAllText($settings, (@{schemaVersion=1; knowledgeProfile=$Pack} | ConvertTo-Json))
            $parameters += @('-Profile',$settings)
        }
        $value = & $pwsh @parameters | ConvertFrom-Json -AsHashtable -Depth 48
        $value.sections[0]
    }

    Invoke-FixtureGit @('init','--quiet','--template=') | Out-Null
    Write-FixtureDocument 'en/skills/cirnet-example/SKILL.md' "# Example"
    Write-FixtureDocument 'en/skills/cirnet-example/references/README.md' "# Readme milestone phrase"
    Write-FixtureDocument 'en/docs/outside.txt' 'outside'
    Write-FixtureDocument 'en/references/outside.md' '# Outside'
    Write-FixtureDocument 'vi/AGENTS.md' '# Vietnamese Agent instructions'
    Invoke-FixtureGit @('add','--','en','vi') | Out-Null
    $object = Invoke-FixtureGit @('rev-parse',':en/docs/outside.txt')
    Invoke-FixtureGit @('update-index','--add','--cacheinfo',"120000,$object,en/docs/link.md") | Out-Null
    Invoke-FixtureGit @('commit','-qm','Reference fixture before change') | Out-Null
    $old = Invoke-FixtureGit @('rev-parse','HEAD')
    Write-FixtureDocument 'en/skills/cirnet-example/references/README.md' '# Uncommitted text must not be read'
    $before = Read-FixtureReference $old Rules
    $readmeId = 'reference:en/skills/cirnet-example/references/README.md'
    $readme = $before.data | Where-Object id -CEQ $readmeId
    if ($before.data.Count -ne 3 -or !$readme -or $readme.groups.Count -ne 2 -or $readme.title -cne 'README') {
        throw 'The nested README, untranslated skill or Vietnamese Agent instructions were not classified correctly.'
    }
    $pinned = Read-FixtureReference $old Document $readmeId
    if ($pinned.status -cne 'PASS' -or $pinned.data.text -cne '# Readme milestone phrase') { throw 'Reader did not use the pinned blob.' }
    $content = Read-FixtureReference $old SearchDocuments
    if (!$content.data.incomplete) { throw 'Search declared complete coverage without a Context archive.' }
    if (!($content.data.documents | Where-Object { $_.id -ceq $readmeId -and $_.text -eq $pinned.data.text })) {
        throw 'Global Search did not index the same nested document.'
    }
    foreach ($id in 'reference:en/docs/link.md','reference:en/references/outside.md','reference:en/docs/../references/outside.md') {
        if ((Read-FixtureReference $old Document $id).status -cne 'BLOCKED') { throw "Reader accepted $id." }
    }

    Write-FixtureDocument 'profiles/default/knowledge.tsv' "version`t1`nlanguages`ten`tvi`nkind`tskills`tskills`nkind`tdocs`tdocs`nkind`thooks`thooks`n"
    Write-FixtureDocument 'profiles/review/knowledge.tsv' "version`t1`nlanguages`tmanual`nkind`tskills`tguides`nkind`tworkflows`tsteps`nworkspace`tselected`ttoolchains`tpinned`treview`nstage`tread`nstage`tcheck`n"
    Write-FixtureDocument 'manual/steps/review.md' '# Review'
    Write-FixtureDocument 'manual/guides/inspect/SKILL.md' "---`nname: inspect`ndescription: Read local inputs.`n---`n"
    Invoke-FixtureGit @('add','--','profiles/review','manual') | Out-Null
    Write-FixtureDocument 'en/hooks/inspect.md' "# Inspect`n"
    Write-FixtureDocument 'en/hooks/never-execute.ps1' 'throw "A catalog must not dispatch this file."'
    Write-FixtureDocument 'vi/skills/cirnet-example/SKILL.md' '# Ví dụ'
    Write-FixtureDocument 'en/docs/New Guide.md' '# New guide'
    Invoke-FixtureGit @('rm','--cached','-f','--','en/skills/cirnet-example/references/README.md') | Out-Null
    Invoke-FixtureGit @('add','--','vi/skills','en/docs/New Guide.md','profiles/default/knowledge.tsv','en/hooks') | Out-Null
    Invoke-FixtureGit @('commit','-qm','Reference fixture after change') | Out-Null
    $new = Invoke-FixtureGit @('rev-parse','HEAD')
    $alternate = Read-FixtureReference $new Workspace read review
    if ($alternate.status -cne 'PASS' -or $alternate.data.binding.next -cne 'check' -or
        $alternate.data.binding.oid -cne (Invoke-FixtureGit @('rev-parse', "${new}:manual/steps/review.md")) -or
        (Read-FixtureReference $new Workspace unknown review).status -cne 'BLOCKED' -or
        (Read-FixtureReference $old Workspace read review).status -cne 'BLOCKED') {
        throw "Pinned workflow selection failed: $($alternate | ConvertTo-Json -Depth 5)"
    }
    $guides = (Read-FixtureReference $new Rules '' review).data
    if (@($guides | Where-Object path -Like 'manual/*').Count -ne 2 -or
        @($guides | Where-Object path -Match '^(en|vi)/').Count) { throw 'Workspace knowledge leaked across profiles.' }
    $manifest = Read-FixtureReference $new Workspace
    $hooks = @($manifest.data.hooks)
    if ($hooks.Count -ne 1 -or $hooks[0].path -cne 'en/hooks/never-execute.ps1' -or
        $hooks[0].activated -ne $false -or $hooks[0].permissions.Count -or
        $hooks[0].oid -cne (Invoke-FixtureGit @('rev-parse', "${new}:en/hooks/never-execute.ps1"))) {
        throw 'Hook discovery must be pinned and grant no permissions.'
    }
    $after = Read-FixtureReference $new Rules
    $hook = @($after.data | Where-Object category -CEQ 'hooks')
    if ($hook.Count -ne 1 -or $hook[0].path -cne 'en/hooks/inspect.md' -or
        (Read-FixtureReference $new Document $hook[0].id).status -cne 'PASS') {
        throw 'Pinned profile did not discover the new knowledge category as read-only Markdown.'
    }
    $pair = @($after.data | Where-Object key -CEQ 'skills/cirnet-example/SKILL.md')
    if ($pair.Count -ne 2 -or !(($after.data | Where-Object id -CEQ 'reference:en/docs/New Guide.md').title -ceq 'New Guide') -or
        ($after.data | Where-Object id -CEQ $readmeId)) {
        throw 'Addition, removal or bilingual pairing did not follow the pinned revision.'
    }
    $missing = Read-FixtureReference $new Document $readmeId
    if ($missing.status -cne 'BLOCKED' -or $missing.reason -cnotlike "*$new*" -or
        $missing.reason -cnotlike '*en/skills/cirnet-example/references/README.md*' -or
        (Read-FixtureReference $old Document $readmeId).status -cne 'PASS') {
        throw 'A missing path did not identify its revision or reference lookups leaked between pins.'
    }
    $absentRevision = '0' * 40
    $unavailable = Read-FixtureReference $absentRevision Document $readmeId
    if ($unavailable.status -cne 'BLOCKED' -or $unavailable.reason -cnotlike "*$absentRevision*local checkout*") {
        throw 'An unavailable commit did not produce an explicit local revision diagnostic.'
    }
} finally {
    $tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
    if ([IO.Path]::GetFullPath($fixture.FullName).StartsWith($tempRoot, [StringComparison]::OrdinalIgnoreCase) -and
        $fixture.Name.StartsWith('cirnet-reference-', [StringComparison]::Ordinal)) {
        Remove-Item -LiteralPath $fixture.FullName -Recurse -Force
    }
}
'PASS committed records, bilingual reference discovery by revision, read-only boundary, Global Search and Archive'
exit 0
