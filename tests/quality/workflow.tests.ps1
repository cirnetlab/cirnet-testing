#requires -Version 7.2
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Engine, [string]$SoftwareReportPath, [string]$AgentSessionPath)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$rules = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
$engine = (Get-Item -LiteralPath $Engine).FullName
$scriptPath = Join-Path $rules 'scripts/task-quality.ps1'
$shell = Join-Path $PSHOME ($IsWindows ? 'pwsh.exe' : 'pwsh')
$temp = [IO.Path]::TrimEndingDirectorySeparator((Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName)
$root = Join-Path $temp ('quality-test-' + [guid]::NewGuid().ToString('N'))
$repository = Join-Path $root 'fixture'
$base = $null
$candidate = $null

function Assert-Test([bool]$Condition,[string]$Message) { if (!$Condition) { throw $Message } }

function Git-Test([string[]]$Arguments) {
    $value = & git -C $repository -c core.autocrlf=false -c commit.gpgsign=false `
        -c user.name='CIRNET Quality Fixture' -c user.email=fixture@example.invalid @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) { throw "Synthetic Git failure: $value" }
    $value
}

function Quality([string]$Action,[string[]]$More=@(),[switch]$Blocked,[switch]$Worktree) {
    $arguments = @('-NoProfile','-NonInteractive','-File',$scriptPath,'-Action',$Action,'-Engine',$engine,
        '-Repository',$repository,'-Baseline',$base,'-Candidate',$candidate) + $More
    if ($Worktree) { $arguments += '-IncludeWorktree' }
    $output = & $shell @arguments 2>&1
    $code = $LASTEXITCODE
    try { $json = ($output -join "`n") | ConvertFrom-Json -AsHashtable }
    catch { throw "Invalid $Action response (exit $code): $($output -join ' ')" }
    $expectedExit = if ($Blocked) { 2 } else { 0 }
    Assert-Test ($code -eq $expectedExit -and $json.schemaVersion -eq 1) "Unexpected $Action result (exit $code): $($output -join ' ')"
    if ($Blocked) { Assert-Test ($json.status -ceq 'BLOCKED') 'Blocked action did not report status.'; return $json }
    $json.result
}

function Approve([string]$Check) {
    $preview = Quality Prepare @('-CheckId',$Check)
    Assert-Test ($preview.authorization -ceq 'NOT_GRANTED_BY_PREVIEW' -and $preview.checkId -ceq $Check) 'Invalid approval preview.'
    $directory = Join-Path $repository '.cirnet/quality-authorizations'
    Assert-Test (([IO.Path]::GetDirectoryName($preview.receiptPath)) -ceq $directory) 'Unsafe receipt location.'
    [void][IO.Directory]::CreateDirectory($directory)
    [IO.File]::WriteAllText($preview.receiptPath,$preview.receipt)
}

try {
    [void][IO.Directory]::CreateDirectory($repository)
    foreach ($name in 'src','docs','tests') { [void][IO.Directory]::CreateDirectory((Join-Path $repository $name)) }
    $null = Git-Test @('init','--quiet','--template=','-b','main')
    $null = Git-Test @('remote','add','origin','https://fixture.invalid/quality')
    [IO.File]::WriteAllText((Join-Path $repository '.gitignore'),"/.cirnet/`n")
    $codePath = Join-Path $repository 'src/calc.mjs'
    $guidePath = Join-Path $repository 'docs/guide.md'
    [IO.File]::WriteAllText($codePath,"export const answer = 40;`n")
    [IO.File]::WriteAllText($guidePath,"# Quality fixture`n")
    [IO.File]::Copy((Join-Path $PSScriptRoot 'fixtures/quality-source.mjs'),(Join-Path $repository 'tests/source.test.mjs'))
    [IO.File]::Copy((Join-Path $PSScriptRoot 'fixtures/quality-docs.mjs'),(Join-Path $repository 'tests/docs.test.mjs'))
    $null = Git-Test @('add','--','.')
    $null = Git-Test @('commit','--quiet','-m','Synthetic quality baseline')
    $base = (Git-Test @('rev-parse','HEAD')).Trim()

    [IO.File]::WriteAllText($codePath,"export const answer = 42;`n")
    [IO.File]::WriteAllText($guidePath,"# Quality fixture`n`nA changed guide.`n")
    $null = Git-Test @('add','--','src/calc.mjs','docs/guide.md')
    $null = Git-Test @('commit','--quiet','-m','Synthetic candidate with two affected checks')
    $candidate = (Git-Test @('rev-parse','HEAD')).Trim()
    $plan = Quality Plan
    Assert-Test ($plan.requiredChecks.Count -eq 2 -and $plan.requiredChecks.id -ccontains 'fixture-unit' -and
        $plan.requiredChecks.id -ccontains 'fixture-docs') 'The source and guide checks must both be selected.'
    $initial = Quality Report
    Assert-Test (!$initial.technical.technicalChecksSatisfied -and $initial.technical.outstanding.Count -eq 2) 'Missing mandatory checks must remain outstanding.'
    $unapproved = Quality Execute @('-CheckId','fixture-unit') -Blocked
    Assert-Test ($unapproved.reason -like '*owner receipt*') 'A preview must not grant execution authority.'
    Write-Output 'PASS selected two scoped checks and rejected execution without the exact owner receipt'

    Approve 'fixture-unit'
    $unit = Quality Execute @('-CheckId','fixture-unit')
    Assert-Test ($unit.originalVerdict -ceq 'PASS' -and $unit.provenance -ceq 'machine-observation' -and
        $unit.applicability -ceq 'applicable') 'Unit execution did not produce a current measured result.'
    Approve 'fixture-docs'
    $docs = Quality Execute @('-CheckId','fixture-docs')
    Assert-Test ($docs.originalVerdict -ceq 'PASS' -and $docs.applicability -ceq 'applicable') 'Guide execution did not produce a current measured result.'
    $complete = Quality Report
    Assert-Test ($complete.technical.technicalVerdict -ceq 'PASS' -and !$complete.acceptance.ownerAccepted -and
        $complete.checks.Count -eq 2) 'Technical success must not record owner acceptance.'
    Write-Output "PASS executed both checks through Task Continuity checkpoint $($docs.checkpointId)"

    [IO.File]::WriteAllText($codePath,"export const answer = 44;`n")
    $overlay = Quality Report -Worktree
    Assert-Test ((@($overlay.checks | Where-Object id -CEQ 'fixture-unit')[0]).applicability -ceq 'stale' -and
        (@($overlay.checks | Where-Object id -CEQ 'fixture-docs')[0]).applicability -ceq 'applicable') 'Worktree change invalidated unrelated evidence or missed affected input.'
    $null = Git-Test @('add','--','src/calc.mjs')
    $null = Git-Test @('commit','--quiet','-m','Subsequent source-only change')
    $candidate = (Git-Test @('rev-parse','HEAD')).Trim()
    $changed = Quality Report
    Assert-Test ($changed.technical.technicalVerdict -ceq 'BLOCKED' -and $changed.technical.outstanding[0] -ceq 'fixture-unit' -and
        (@($changed.checks | Where-Object id -CEQ 'fixture-docs')[0]).applicability -ceq 'applicable') 'Equivalent guide evidence must be reusable across commits.'
    $null = Quality Execute @('-CheckId','fixture-unit') -Blocked
    Approve 'fixture-unit'
    $rerun = Quality Execute @('-CheckId','fixture-unit')
    Assert-Test ($rerun.originalVerdict -ceq 'PASS' -and $rerun.checkpointId -cne $unit.checkpointId) 'The affected check was not reexecuted.'
    $final = Quality Report
    $guideProof = @($final.checks | Where-Object id -CEQ 'fixture-docs')[0].evidence
    Assert-Test ($final.technical.technicalVerdict -ceq 'PASS' -and
        $guideProof.sourceFingerprint -ceq $docs.evidence.sourceFingerprint) 'Guide evidence was unexpectedly repeated.'
    Write-Output 'PASS reused guide evidence across commits and reran only the changed unit obligation'

    $requirements = Join-Path $root 'requirements.json'
    [IO.File]::WriteAllText($requirements,'{"schemaVersion":1,"requiredChecks":[{"id":"owner-extra","criterionIds":["AC-09"]},{"id":"fixture-unit","criterionIds":["AC-99"]}]}')
    $extra = Quality Report @('-RequirementsPath',$requirements,'-RequirementsSha256',
        (Get-FileHash -LiteralPath $requirements).Hash.ToLowerInvariant())
    Assert-Test (!$extra.technical.technicalChecksSatisfied -and $extra.technical.outstanding -ccontains 'owner-extra' -and
        $extra.technical.outstanding -ccontains 'owner-coverage-fixture-unit') 'Pinned unknown acceptance obligation was omitted.'
    $artifact = Join-Path $root 'report.json'
    [IO.File]::WriteAllText($artifact,'{broken')
    $null = Quality Normalize @('-Tool','eslint','-ArtifactPath',$artifact,'-ArtifactSha256',('a'*64)) -Blocked
    $null = Quality Normalize @('-Tool','eslint','-ArtifactPath',$artifact,'-ArtifactSha256',
        (Get-FileHash -LiteralPath $artifact).Hash.ToLowerInvariant()) -Blocked
    Write-Output 'PASS required a pinned owner check and rejected wrong or malformed tool artifacts'

    [IO.File]::WriteAllText($artifact,'{"directed":true,"multigraph":false,"graph":{},"nodes":[{"id":"a"},{"id":"b"}],"links":[{"source":"a","target":"b"}]}')
    $graphHash = (Get-FileHash -LiteralPath $artifact).Hash.ToLowerInvariant()
    foreach ($action in 'Normalize','Report') {
        $rejected = Quality $action @('-Tool','graphify','-ArtifactPath',$artifact,'-ArtifactSha256',$graphHash) -Blocked
        Assert-Test ($rejected.reason -ceq "Tool 'graphify' has no supported result format.") "$action did not reject the retired Graphify format."
    }
    Assert-Test ((Get-FileHash -LiteralPath $artifact).Hash.ToLowerInvariant() -ceq $graphHash) 'Rejecting Graphify altered the original artifact.'
    Write-Output 'PASS Normalize and Report reject the retired Graphify format and preserve original bytes'
    if ($SoftwareReportPath -or $AgentSessionPath) {
        Assert-Test ($SoftwareReportPath -and $AgentSessionPath) 'Supply both existing benchmark domains for the extended workflow.'
        $merged = Quality Report @(
            '-SoftwareReportPath',$SoftwareReportPath,'-SoftwareReportSha256',(Get-FileHash -LiteralPath $SoftwareReportPath).Hash.ToLowerInvariant(),
            '-AgentSessionPath',$AgentSessionPath,'-AgentManifestSha256',
            (Get-FileHash -LiteralPath (Join-Path $AgentSessionPath 'manifest.json')).Hash.ToLowerInvariant(),
            '-TaskId','NV-005','-ManagementRevision','8517e1a5bb618f5371bc0fadb0ec4833e0490404'
        )
        Assert-Test ($merged.technical.technicalVerdict -ceq 'PASS' -and $merged.task.result.task.id -ceq 'NV-005' -and
            $merged.domains.softwarePerformance.measurementStatus -ceq 'MEASURED' -and
            $merged.domains.agentBenchmark.status -ceq 'NOT_RUN') 'Unified report lost a benchmark or task evidence domain.'
        Write-Output 'PASS unified observed checks, staged task context, owner software metrics and the zero-model Agent preview'
    }
}
finally {
    if ([IO.Directory]::Exists($root)) {
        $absolute = (Get-Item -LiteralPath $root).FullName
        if ([IO.Path]::GetDirectoryName($absolute) -cne $temp -or [IO.Path]::GetFileName($absolute) -cnotmatch '^quality-test-[0-9a-f]{32}$' -or
            ([IO.File]::GetAttributes($absolute) -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unexpected synthetic cleanup path.' }
        Remove-Item -LiteralPath $absolute -Recurse -Force
    }
}
exit 0
