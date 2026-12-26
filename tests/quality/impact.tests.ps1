#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$temp = (Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName
$root = Join-Path $temp ('cirnet-impact-test-' + [guid]::NewGuid().ToString('N'))
$repo = Join-Path $root 'repository'
$module = Join-Path $PSScriptRoot '../../scripts/quality/Impact.psm1'

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Invoke-FixtureGit([string[]]$GitArgs) {
    $output = & git -C $repo -c "core.hooksPath=$root/absent-hooks" -c core.autocrlf=false `
        -c core.fsmonitor=false -c commit.gpgsign=false -c 'user.name=CIRNET Fixture' `
        -c user.email=fixture@example.invalid @GitArgs
    if ($LASTEXITCODE) { throw "Fixture Git failed: $($GitArgs[0])." }
    $output
}

function Write-Fixture([string]$Path, [string]$Content) {
    $file = Join-Path $repo $Path
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file))
    [IO.File]::WriteAllText($file, $Content)
}

try {
    [void][IO.Directory]::CreateDirectory($repo)
    Invoke-FixtureGit @('init', '--quiet', '--template=', '-b', 'main')
    Invoke-FixtureGit @('remote', 'add', 'origin', 'https://fixture.invalid/quality')
    Write-Fixture 'src/calc.mjs' "export const result = 1;`n"
    Write-Fixture 'src/rename.mjs' "export const renameMarker = 12;`n"
    Write-Fixture 'src/remove.mjs' "export const removeMarker = 42;`n"
    Write-Fixture 'docs/guide.md' "# Guide`n"
    Write-Fixture 'tests/source.test.mjs' "// source tests`n"
    Write-Fixture 'tests/docs.test.mjs' "// docs tests`n"
    Write-Fixture 'package.json' '{"scripts":{"test":"node -e \"require(''fs'').writeFileSync(''executed.txt'',''unexpected'')\""}}'
    Write-Fixture 'package-lock.json' '{}'
    Invoke-FixtureGit @('add', '--all')
    Invoke-FixtureGit @('commit', '--quiet', '-m', 'Seed impact fixture')
    $baseline = Invoke-FixtureGit @('rev-parse', 'HEAD')

    Write-Fixture 'src/calc.mjs' "export const result = 2;`n"
    Invoke-FixtureGit @('mv', '--', 'src/rename.mjs', 'src/renamed module.mjs')
    Invoke-FixtureGit @('rm', '--quiet', '--', 'src/remove.mjs')
    Invoke-FixtureGit @('add', '--all')
    Invoke-FixtureGit @('commit', '--quiet', '-m', 'Change source')
    $candidate = Invoke-FixtureGit @('rev-parse', 'HEAD')

    Assert-True ([IO.File]::Exists($module)) 'The change-impact planner module must exist.'
    Import-Module $module
    $sourceOnly = Get-CirnetQualityImpact -Repository $repo -Baseline $baseline -Candidate $candidate
    Assert-True ($sourceOnly.baseline -ceq $baseline -and $sourceOnly.candidate -ceq $candidate) 'Explicit commits must appear in the result.'
    Assert-True ($sourceOnly.requiredChecks.Count -eq 1 -and $sourceOnly.requiredChecks[0].id -ceq 'fixture-unit') 'A fixture source change must select the unit check.'
    Assert-True ($sourceOnly.unaffectedChecks.id -contains 'fixture-docs') 'Untouched fixture documentation keeps its verification obligation available for reuse.'
    Assert-True ($sourceOnly.requiredChecks[0].inputPaths -ccontains 'tests/source.test.mjs' -and
        $sourceOnly.requiredChecks[0].inputPaths -ccontains 'package-lock.json' -and
        $sourceOnly.requiredChecks[0].inputPaths -cnotcontains 'tests/docs.test.mjs') 'Fixture unit input scope must cover its implementation, tests and dependencies.'

    $rename = @($sourceOnly.changes | Where-Object status -CEQ 'R')
    Assert-True ($rename.Count -eq 1 -and $rename[0].source -ceq 'committed' -and
        $rename[0].previousPath -ceq 'src/rename.mjs' -and $rename[0].path -ceq 'src/renamed module.mjs') 'Preserve both names and the Git comparison for a committed rename.'
    Assert-True (@($sourceOnly.changes | Where-Object { $_.status -ceq 'D' -and $_.path -ceq 'src/remove.mjs' }).Count -eq 1) 'A committed removal must be included.'
    Assert-True ($sourceOnly.discovery.commands.id -ccontains 'npm:test' -and $sourceOnly.discovery.executionStatus -ceq 'NOT_RUN' -and
        -not [IO.File]::Exists((Join-Path $repo 'executed.txt'))) 'Manifest discovery must preview a command without executing it.'

    Write-Fixture 'docs/guide.md' "# Updated guide`n"
    Invoke-FixtureGit @('add', '--', 'docs/guide.md')
    Invoke-FixtureGit @('commit', '--quiet', '-m', 'Change documentation')
    $docCandidate = Invoke-FixtureGit @('rev-parse', 'HEAD')
    $docOnly = Get-CirnetQualityImpact -Repository $repo -Baseline $candidate -Candidate $docCandidate
    Assert-True ($docOnly.requiredChecks.Count -eq 1 -and $docOnly.requiredChecks[0].id -ceq 'fixture-docs' -and
        $docOnly.unaffectedChecks.id -ccontains 'fixture-unit') 'A documentation-only change preserves the unit check for evidence reuse.'
    $candidate = $docCandidate

    Invoke-FixtureGit @('update-index', '--assume-unchanged', '--', 'src/calc.mjs')
    Write-Fixture 'src/calc.mjs' "export const result = 3;`n"
    $hiddenInput = Get-CirnetQualityImpact -Repository $repo -Baseline $candidate -Candidate $candidate -IncludeWorktree
    Assert-True (@($hiddenInput.unresolvedImpact | Where-Object path -CEQ 'src/calc.mjs').Count -eq 1 -and
        $hiddenInput.requiredChecks.id -ccontains 'owner-review-required') 'A Git-suppressed path needs explicit owner review.'
    Invoke-FixtureGit @('update-index', '--no-assume-unchanged', '--', 'src/calc.mjs')

    Invoke-FixtureGit @('mv', '--', 'docs/guide.md', 'docs/renamed.md')
    Invoke-FixtureGit @('add', '--', 'src/calc.mjs')
    Write-Fixture 'src/calc.mjs' "export const result = 4;`n"
    Write-Fixture 'src/new.mjs' "export const added = 1;`n"
    Write-Fixture 'package-lock.json' '{"lockfileVersion":3}'
    Write-Fixture 'unmapped.unknown' 'new mutable input'
    $withLocal = Get-CirnetQualityImpact -Repository $repo -Baseline $candidate -Candidate $candidate -IncludeWorktree
    $localChange = @($withLocal.changes | Where-Object path -CEQ 'src/calc.mjs')
    Assert-True ($localChange.Count -eq 2 -and $localChange[0].source -ceq 'staged' -and
        $localChange[1].source -ceq 'unstaged') 'Distinguish staged and unstaged versions of one path.'
    Assert-True (@($withLocal.changes | Where-Object { $_.status -ceq 'R' -and $_.source -ceq 'staged' -and
        $_.previousPath -ceq 'docs/guide.md' -and $_.path -ceq 'docs/renamed.md' }).Count -eq 1) 'Provide both paths for an index rename.'
    Assert-True (@($withLocal.changes | Where-Object { $_.status -ceq 'A' -and $_.source -ceq 'untracked' -and
        $_.path -ceq 'src/new.mjs' }).Count -eq 1) 'Include a new untracked source file.'
    Assert-True ($withLocal.requiredChecks.id -ccontains 'dependency-review') 'A lockfile change must require dependency review.'
    Assert-True ($withLocal.requiredChecks.id -ccontains 'owner-review-required' -and
        $withLocal.unresolvedImpact.path -ccontains 'unmapped.unknown' -and $withLocal.unaffectedChecks.Count -eq 0) 'Unmapped changes must prevent automatic exclusion of known obligations.'
    Assert-True ($withLocal.requiredChecks.id -ccontains 'fixture-docs') 'Both rename paths participate in obligation selection.'

    $again = Get-CirnetQualityImpact -Repository $repo -Baseline $candidate -Candidate $candidate -IncludeWorktree
    Assert-True (($withLocal | ConvertTo-Json -Depth 12 -Compress) -ceq ($again | ConvertTo-Json -Depth 12 -Compress)) 'Repeated impact planning for the same inputs must be deterministic.'

    try {
        $null = Get-CirnetQualityImpact -Repository $repo -Baseline HEAD -Candidate $candidate
        throw 'An implicit baseline was accepted.'
    } catch { Assert-True ($_.Exception.Message -match 'full.*commit') 'Reject ambiguous revision selectors.' }
    try {
        $null = Get-CirnetQualityImpact -Repository $repo -Baseline $baseline -Candidate $baseline -IncludeWorktree
        throw 'An unrelated overlay was accepted.'
    } catch { Assert-True ($_.Exception.Message -match 'candidate.*HEAD') 'A local overlay must belong to the selected candidate.' }

    Invoke-FixtureGit @('remote', 'set-url', 'origin', 'https://github.com/cirnetlab/cirnet-contracts.git')
    Write-Fixture 'contracts/schemas/new.json' '{}'
    Invoke-FixtureGit @('add', '--', 'contracts/schemas/new.json')
    Invoke-FixtureGit @('commit', '--quiet', '-m', 'Change contract producer boundary')
    $newCandidate = Invoke-FixtureGit @('rev-parse', 'HEAD')
    $contracts = Get-CirnetQualityImpact -Repository $repo -Baseline $candidate -Candidate $newCandidate
    $compatibility = @($contracts.requiredChecks | Where-Object id -CEQ 'contract-compatibility')
    Assert-True ($compatibility.Count -eq 1 -and $compatibility[0].criterionIds.Count -gt 0 -and
        $contracts.affectedComponents -ccontains 'cirnet-contracts' -and
        $contracts.affectedComponents -ccontains 'cirnet-interface' -and $contracts.affectedComponents -ccontains 'cirnet-remote') 'Contract producers retain compatibility obligations for known direct consumers.'
    Assert-True ($contracts.requiredChecks.id -ccontains 'owner-review-required') 'Unpinned consumer relationships require owner review.'

    Write-Fixture 'en/docs/development-management.md' "# Workflow guide`n"
    Write-Fixture 'scripts/development-plan.ps1' "# Workflow entry point`n"
    Invoke-FixtureGit @('add', '--', 'en/docs/development-management.md', 'scripts/development-plan.ps1')
    Invoke-FixtureGit @('commit', '--quiet', '-m', 'Change testing workflow')
    $toolkitCandidate = Invoke-FixtureGit @('rev-parse', 'HEAD')
    foreach ($origin in @('cirnet-rules', 'cirnet-testing', 'cirnet-devkit')) {
        Invoke-FixtureGit @('remote', 'set-url', 'origin', "https://github.com/cirnetlab/$origin.git")
        $toolkit = Get-CirnetQualityImpact -Repository $repo -Baseline $newCandidate -Candidate $toolkitCandidate
        Assert-True ($toolkit.affectedComponents -ccontains 'cirnet-rules' -and
            $toolkit.discovery.ownerGuides -ccontains 'en/docs/development-management.md' -and
            $toolkit.requiredChecks.id -ccontains 'native-test' -and
            $toolkit.requiredChecks.id -ccontains 'documentation' -and
            $toolkit.unresolvedImpact.Count -eq 0) "The $origin origin lost the stable toolkit evidence scope and owner guidance."
    }
    $newCandidate = $toolkitCandidate

    Write-Fixture '.gitattributes' "src/calc.mjs filter=fixture-unavailable`n"
    Invoke-FixtureGit @('config', 'filter.fixture-unavailable.clean', 'cirnet-fixture-unavailable')
    try {
        $null = Get-CirnetQualityImpact -Repository $repo -Baseline $newCandidate -Candidate $newCandidate -IncludeWorktree
        throw 'An external Git filter was accepted.'
    } catch { Assert-True ($_.Exception.Message -match 'external Git filter') 'Fail safely when an external Git filter applies.' }

    'Quality impact tests passed.'
}
finally {
    $fullRoot = [IO.Path]::GetFullPath($root)
    $expectedPrefix = [IO.Path]::TrimEndingDirectorySeparator($temp) + [IO.Path]::DirectorySeparatorChar + 'cirnet-impact-test-'
    if ($fullRoot.StartsWith($expectedPrefix, [StringComparison]::Ordinal) -and [IO.Directory]::Exists($fullRoot)) {
        Remove-Item -LiteralPath $fullRoot -Recurse -Force
    }
}
