#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Checkpoint.psm1')
Import-Module (Join-Path $PSScriptRoot './Evidence.psm1')
Import-Module (Join-Path $PSScriptRoot './Adapters.psm1')

$rulesRoot = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
$continuity = Join-Path $rulesRoot 'scripts/task-continuity.ps1'
$checks = [ordered]@{
    'fixture-docs'=@{source='docs/guide.md';test='tests/docs.test.mjs';trusted='quality-docs.mjs'}
    'fixture-unit'=@{source='src/calc.mjs';test='tests/source.test.mjs';trusted='quality-source.mjs'}
}
$origin = 'https://fixture.invalid/quality'

function Get-QualityFixtureArgs($Repository) {
    @{
        Repository=$Repository.root; CheckpointRoot=Resolve-CirnetPath $Repository.root '.cirnet/tasks'
        TaskId='quality-fixture'; AgentFamily='codex'; RelatedRoot=@{'cirnet-rules'=$rulesRoot}
    }
}

function Get-QualityFixtureRepository([string]$Repository) {
    $repo = Get-ContinuityRepository $Repository
    $temp = Resolve-CirnetRoot -Path (Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName
    $origins = @(Get-ContinuityLocalOrigin $repo)
    $admin = Resolve-CirnetPath $repo.root '.git'
    if ($repo.root -ceq $temp -or !(Test-ContinuityInside $temp $repo.root) -or
        $repo.gitDirectory -cne $admin -or $repo.commonDirectory -cne $admin -or
        $origins.Count -ne 1 -or $origins[0] -cne $origin) {
        throw 'Quality execution is supported only for the approved standalone local synthetic fixture.'
    }
    $repo
}

function Read-QualityFixtureCheckpoint($ArgsForContinuity) {
    $path = Resolve-CirnetPath $ArgsForContinuity.CheckpointRoot $ArgsForContinuity.TaskId
    if (![IO.Directory]::Exists($path)) { return }
    $status = & $continuity status @ArgsForContinuity
    if ($status.IntegrityStatus -cne 'PASS' -or $status.Lifecycle -cne 'open' -or $status.GitConflicted) {
        throw 'Existing quality checkpoint is damaged, closed or conflicted.'
    }
    $status
}

function Get-QualityFixtureCheck($Repository, $Plan, $Check) {
    if ($Check.id -cnotin @($checks.psbase.Keys)) { throw 'There is no executable synthetic adapter for this check.' }
    $definition = $checks[$Check.id]
    $git = Get-ContinuityGitSnapshot $Repository
    if (!$Plan.includeWorktree -and ($git.head -cne $Plan.candidate -or
        $git.staged.Count -or $git.unstaged.Count -or $git.untracked.Count)) {
        throw 'Quality evidence requires the pinned clean checkout or the opted-in worktree candidate.'
    }
    if ($git.head -cne $Plan.candidate -or $git.Contains('unmerged') -or !$git.branch) {
        throw 'Fixture check candidate does not match the current worktree.'
    }
    $inventory = @('.gitignore','docs/guide.md','src/calc.mjs','tests/docs.test.mjs','tests/source.test.mjs')
    if (@(Compare-Object @($inventory | Sort-Object) @($git.files.psbase.Keys | Sort-Object)).Count) {
        throw 'Fixture contains unexpected paths or lacks a required file.'
    }
    $allowed = @($definition.source,$definition.test,'.gitignore')
    if (@($Check.inputPaths | Where-Object {$_ -cnotin $allowed}).Count) {
        throw 'Unmapped fixture check inputs prevent automatic execution and evidence reuse.'
    }
    $test = Resolve-ContinuityFile $Repository.root $definition.test
    $trusted = Join-Path $rulesRoot "tests/quality/fixtures/$($definition.trusted)"
    if ((Get-CirnetHash $test) -cne (Get-CirnetHash $trusted)) {
        throw 'Fixture test differs from its source-owned check definition.'
    }
    $sourcePath = Resolve-ContinuityFile $Repository.root $definition.source
    $content = [Text.UTF8Encoding]::new($false,$true).GetString((Read-ContinuityBytes $sourcePath 8192))
    if ($Check.id -ceq 'fixture-unit' -and $content -cnotmatch '\Aexport const answer = (?:[0-9]{1,3});\n\z') {
        throw 'Fixture source contains a statement outside the fixed synthetic grammar.'
    }
    $ignore = Resolve-ContinuityFile $Repository.root '.gitignore'
    if ([IO.File]::ReadAllText($ignore) -cne "/.cirnet/`n") { throw 'Fixture uses an unexpected output policy.' }
    $node = (Get-Command node -CommandType Application -ErrorAction Stop | Select-Object -First 1).Path
    $version = [Text.Encoding]::UTF8.GetString((Invoke-CirnetQualityTool $node $Repository.root @('--version')).Stdout).Trim()
    if ($version -cnotmatch '^v[0-9]+\.[0-9]+\.[0-9]+(?:[-+][a-zA-Z0-9.-]+)?$') {
        throw 'Could not identify the supported local Node runtime.'
    }
    $inputPaths = @($allowed | Sort-Object -CaseSensitive)
    $inputs = [ordered]@{}
    foreach ($path in $inputPaths) {
        $inputs[$path] = Get-CirnetHash (Resolve-ContinuityFile $Repository.root $path)
    }
    $arguments = @('--test','--test-reporter=tap',$definition.test)
    $basis = [ordered]@{
        checkId=$Check.id; criterionIds=@($Check.criterionIds | Sort-Object -CaseSensitive -Unique); inputs=$inputs
        commandSha256=Get-ContinuityValueHash @($node,$arguments)
        toolSha256=Get-CirnetHash $node
        environmentSha256=Get-ContinuityValueHash @{
            os=[Environment]::OSVersion.VersionString; architecture=[Runtime.InteropServices.RuntimeInformation]::OSArchitecture.ToString()
            node=$version; nodeEnvironment='cleared'
        }
        configurationSha256=Get-ContinuityValueHash @{fixturePolicy=1;outputPolicy=$inputs['.gitignore']}
    }
    $artifact = ".cirnet/quality-results/$($Check.id)-$(Get-ContinuityValueHash $basis).tap"
    $arguments = @('--test','--test-reporter=tap',"--test-reporter-destination=$artifact",$definition.test)
    @{
        repository=$Repository; node=$node; version=$version; arguments=$arguments; basis=$basis
        inputPaths=$inputPaths; git=$git; fingerprint=Get-ContinuityGitFingerprint $git
        artifactRelative=$artifact; artifactPath=Resolve-CirnetPath $Repository.root $artifact
    }
}

function Get-QualityFixtureReceipt($Prepared, $Plan, [string]$EngineDigest) {
    $parent = Resolve-CirnetPath $Prepared.repository.root '.cirnet/quality-authorizations'
    $path = Resolve-CirnetPath $parent ($Prepared.basis.checkId + '.json')
    $basisDigest = Get-ContinuityValueHash $Prepared.basis
    $receipt = [ordered]@{
        schemaVersion=1; authority='synthetic-quality-execution'; repository=$Prepared.repository.root
        baseline=$Plan.baseline; candidate=$Plan.candidate; includeWorktree=$Plan.includeWorktree
        gitFingerprint=$Prepared.fingerprint; checkId=$Prepared.basis.checkId; basisSha256=$basisDigest
        engineSha256=$EngineDigest; attempts=1; timeoutSeconds=15
    }
    @{path=$path; text=(ConvertTo-Json -InputObject $receipt -Compress) + "`n"; basisSha256=$basisDigest}
}

function New-QualityFixtureCheckpoint($ArgsForContinuity) {
    $directory = Resolve-CirnetPath $ArgsForContinuity.Repository ('.cirnet/quality-input-' + [guid]::NewGuid().ToString('N'))
    $null = [IO.Directory]::CreateDirectory($directory)
    $paths = @(foreach($name in 'task.md','progress.md','refs.json','criteria.json') { Join-Path $directory $name })
    $task = @'
# Isolated quality workflow

## Original Task

Verify the exact selected local synthetic source and guide using the existing controlled runner.

## Objectives

Keep independent unit and guide evidence reusable when their authorized inputs are equivalent.

## Acceptance Criteria

- AC-04 Verify the fixed fixture unit behavior.
- AC-05 Verify the fixed fixture guide checks.

## Architecture & Rules

Use the Task Continuity store and immutable check observations.

## Scope & Authorization

One local disposable fixture. Require owner receipt for each exact check basis.

## Plans & Specs

Use the quality plan and basis fields. Read the pinned Rules references.
'@
    $progress = @'
# Isolated quality fixture

## Completed Work

Verified the fixture binding and authorized observed check.

## Pending Work

Run outstanding applicable checks and wait for review.

## Decisions & Blockers

Evidence reuse depends on the exact applicable input basis.

## Next Action

Run one authorized check or inspect current evidence.

## Re-verification

Read the existing measured checkpoint and compare exact basis.
'@
    $head = Get-ContinuityHead (Get-ContinuityRepository $rulesRoot)
    $refs = @{
        relatedRepositories=@(@{id='cirnet-rules';revision=$head;access='read'})
        documents=@(
            @{repository='cirnet-rules';kind='architecture';path='knowledge/en/policies/architecture.md'}
            @{repository='cirnet-rules';kind='rules';path='knowledge/en/rules/coding.md'}
        )
    }
    try {
        [IO.File]::WriteAllText($paths[0],$task)
        [IO.File]::WriteAllText($paths[1],$progress)
        [IO.File]::WriteAllText($paths[2],(ConvertTo-Json -InputObject $refs -Depth 8 -Compress))
        [IO.File]::WriteAllText($paths[3],'[{"id":"ac-04","checks":["fixture-unit"]},{"id":"ac-05","checks":["fixture-docs"]}]')
        & $continuity save @ArgsForContinuity -ConfirmScope -TaskFile $paths[0] -ProgressFile $paths[1] `
            -ReferencesFile $paths[2] -AcceptanceFile $paths[3]
    }
    finally {
        foreach($path in $paths) { [IO.File]::Delete($path) }
        [IO.Directory]::Delete($directory)
    }
}

function Get-QualityFixtureObservation($Prepared, $Checkpoint) {
    $row = Get-CirnetQualityObservedCheck $Prepared.basis $Checkpoint $Prepared.node $Prepared.arguments
    if ($row.applicability -ceq 'applicable') {
        try {
            $path = $Prepared.artifactPath
            if (![IO.File]::Exists($path)) { throw 'The measured fixture report is unavailable.' }
            $digest = Get-CirnetHash $path
            $raw = Read-CirnetQualityArtifact $path $digest
            $parsed = ConvertFrom-CirnetQualityResult -Tool 'node-test' -Bytes $raw
            if ($parsed.technicalVerdict -cne $row.originalVerdict -or
                $parsed.counts.total -ne 1 -or $parsed.counts.skipped -ne 0) {
                throw 'Fixture report disagrees with the one measured test.'
            }
            $row.toolReport = [ordered]@{
                path=$Prepared.artifactRelative; sha256=$digest; provenance='record-consistent'
                boundToProcess=$false; counts=$parsed.counts
            }
        }
        catch {
            $row.toolReport = @{provenance='unavailable';boundToProcess=$false;reason=$_.Exception.Message}
        }
    }
    $row
}

function Invoke-QualityFixtureCheck($Prepared, $Plan, [string]$EngineDigest) {
    $receipt = Get-QualityFixtureReceipt $Prepared $Plan $EngineDigest
    if (![IO.File]::Exists($receipt.path) -or
        [Text.UTF8Encoding]::new($false,$true).GetString((Read-ContinuityBytes $receipt.path 16384)) -cne $receipt.text) {
        throw 'Missing or mismatched fixture owner receipt for this exact operation.'
    }
    $argsForContinuity = Get-QualityFixtureArgs $Prepared.repository
    $checkpoint = Read-QualityFixtureCheckpoint $argsForContinuity
    if ($checkpoint) {
        if (@($checkpoint.Checks | Where-Object Phase -CEQ 'running').Count) {
            throw 'An interrupted quality check must be reconciled before executing.'
        }
        $prior = Get-QualityFixtureObservation $Prepared $checkpoint
        if ($prior.applicability -ceq 'applicable') { return $prior }
        $null = & $continuity save @argsForContinuity -ConfirmScope -AcceptGitDrift -ExpectedCheckpointId $checkpoint.CheckpointId
    }
    else { $null = New-QualityFixtureCheckpoint $argsForContinuity }

    $current = Get-ContinuityGitSnapshot $Prepared.repository
    if ((Get-ContinuityGitFingerprint $current) -cne $Prepared.fingerprint -or
        [Text.UTF8Encoding]::new($false,$true).GetString((Read-ContinuityBytes $receipt.path 16384)) -cne $receipt.text) {
        throw 'Fixture state or owner approval changed before dispatch.'
    }
    if ([IO.File]::Exists($Prepared.artifactPath)) { throw 'Existing fixture evidence requires reconciliation before another write.' }
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Prepared.artifactPath))
    $vars=@{}
    try {
        $nodeEnvironment = @([Environment]::GetEnvironmentVariables().Keys | Where-Object { $_ -match '^NODE_' })
        foreach ($name in $nodeEnvironment + @('CIRNET_QUALITY_BASIS')) {
            $vars[$name]=[Environment]::GetEnvironmentVariable($name)
            [Environment]::SetEnvironmentVariable($name,$null)
        }
        [Environment]::SetEnvironmentVariable('CIRNET_QUALITY_BASIS',$receipt.basisSha256)
        # The repository, fixed check and owner receipt were validated above.
        $null = & $continuity run @argsForContinuity -ConfirmScope -IsolatedFixture -Kind test -Executable $Prepared.node `
            -Arguments $Prepared.arguments -InputPath $Prepared.inputPaths -EnvironmentName CIRNET_QUALITY_BASIS `
            -EvidenceId $Prepared.basis.checkId -TimeoutSeconds 15
        $observed = Read-QualityFixtureCheckpoint $argsForContinuity
        Get-QualityFixtureObservation $Prepared $observed
    }
    finally {
        foreach($name in $vars.Keys) { [Environment]::SetEnvironmentVariable($name,$vars[$name]) }
    }
}

Export-ModuleMember -Function Get-QualityFixtureRepository, Get-QualityFixtureArgs, Read-QualityFixtureCheckpoint,
    Get-QualityFixtureCheck, Get-QualityFixtureReceipt, Get-QualityFixtureObservation, Invoke-QualityFixtureCheck
