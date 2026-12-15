#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$entry = Join-Path $PSScriptRoot '../../scripts/run-verification.ps1'
$node = (Get-Command node -CommandType Application -ErrorAction Stop | Select-Object -First 1).Path
$temp = (Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName
$root = Join-Path $temp ('cirnet-product-' + [guid]::NewGuid().ToString('N').Substring(0, 12))
$repository = Join-Path $root 'repository'
. (Join-Path $PSScriptRoot '../fixtures/StorageEnvironment.ps1')
$profile = Join-Path $root 'review.json'
$requestPath = Join-Path $root 'request.json'
$shell = Join-Path $PSHOME ($IsWindows ? 'pwsh.exe' : 'pwsh')

function Assert-Test([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}
function Write-TestJson([string]$Path, $Value) {
    [IO.File]::WriteAllText($Path, (ConvertTo-Json -InputObject $Value -Depth 8 -Compress))
}
function Invoke-Product([string]$Action, $Request = @{}) {
    Write-TestJson $requestPath $Request
    $options = @('-Action', $Action, '-Repository', $repository, '-Revision', $revision,
        '-ProductProfile', $profile, '-RequestFile', $requestPath)
    $output = & $shell -NoProfile -NonInteractive -File $entry @options 2>&1
    $code = $LASTEXITCODE
    $result = ($output -join [char]10) | ConvertFrom-Json -AsHashtable
    $expected = @{ PASS = 0; FAIL = 1; BLOCKED = 2; NOT_RUN = 3; CANCELLED = 4 }
    Assert-Test ($result.schemaVersion -eq 1 -and $code -eq $expected[$result.status]) 'Product verification returned an invalid status envelope.'
    $result
}
function Invoke-TestGit([string[]]$Arguments) {
    $output = & git -C $repository @Arguments
    if ($LASTEXITCODE -ne 0) { throw 'Cannot prepare the isolated product fixture.' }
    $output
}

[void][IO.Directory]::CreateDirectory($repository)
$previousStorage = Enter-TestStorageEnvironment $root
try {
    Write-TestJson (Join-Path $repository 'package.json') @{ scripts = @{
        test = 'node --test passing.test.mjs'
        'test:fail' = 'node --test failing.test.mjs'
        'test:unsafe' = 'node --test passing.test.mjs && node --test failing.test.mjs'
    } }
    Write-TestJson (Join-Path $repository 'package-lock.json') @{ lockfileVersion = 3; packages = @{} }
    [IO.File]::WriteAllText((Join-Path $repository 'README.md'), "Run the package's test scripts.")
    [IO.File]::WriteAllText((Join-Path $repository 'passing.test.mjs'), "import test from 'node:test'; test('native test', () => {});")
    [IO.File]::WriteAllText((Join-Path $repository 'failing.test.mjs'), "import test from 'node:test'; test('native test', () => { throw Error('fixture failure'); });")
    $null = Invoke-TestGit @('init', '--quiet', '--template=')
    $null = Invoke-TestGit @('remote', 'add', 'origin', 'https://github.com/cirnetlab/cirnet-product-fixture.git')
    $null = Invoke-TestGit @('add', '--all')
    $null = Invoke-TestGit @('-c','commit.gpgsign=false','-c','user.name=Fixture','-c','user.email=fixture@example.invalid',
        'commit','--quiet','--no-verify','-m','Fixture')
    $revision = (Invoke-TestGit @('rev-parse','HEAD')).Trim()
    $dependencies = Join-Path $repository 'node_modules'
    [void][IO.Directory]::CreateDirectory($dependencies)
    $dependency = Join-Path $dependencies 'reviewed-input.txt'
    [IO.File]::WriteAllText($dependency, 'first revision')
    $review = [ordered]@{ schemaVersion = 1; repository = $repository; revision = $revision; checks = @(
        [ordered]@{ id = 'npm:test'; adapter = 'npm-node'; selector = 'test'; executable = $node; ownerGuide = 'README.md'; dependencyRoot = $dependencies }
        [ordered]@{ id = 'npm:test:fail'; adapter = 'npm-node'; selector = 'test:fail'; executable = $node; ownerGuide = 'README.md' }
        [ordered]@{ id = 'npm:test:unsafe'; adapter = 'npm-node'; selector = 'test:unsafe'; executable = $node; ownerGuide = 'README.md' }
    ) }
    Write-TestJson $profile $review

    $discovery = Invoke-Product 'Discover'
    Assert-Test (@($discovery.result.capabilities | Where-Object { $_.id -ceq 'npm:test' -and $_.availability -ceq 'AVAILABLE' }).Count -eq 1) 'A reviewed manifest script was not discovered.'
    Assert-Test (@($discovery.result.capabilities | Where-Object { $_.id -ceq 'npm:test:unsafe' -and $_.availability -ceq 'BLOCKED' }).Count -eq 1) 'A script requiring a shell was offered for execution.'
    $preview = Invoke-Product 'Preview' @{ checkId = 'npm:test' }
    Assert-Test ($preview.status -ceq 'PASS' -and $preview.result.commands[0].arguments[0] -ceq '--test' -and
        $preview.result.profile.sha256 -cmatch '^[a-f0-9]{64}$' -and ![IO.Directory]::Exists($preview.result.storageRoot)) 'The preview was not bound to its profile or was not read-only.'
    $launch = @{ checkId = 'npm:test'; fingerprint = $preview.result.fingerprint; authorized = $false; runId = [guid]::NewGuid().ToString('N') }
    Assert-Test ((Invoke-Product 'Run' $launch).status -ceq 'BLOCKED') 'Run accepted missing authorization.'
    $launch.authorized = $true
    [IO.File]::AppendAllText($profile, [Environment]::NewLine)
    Assert-Test ((Invoke-Product 'Run' $launch).status -ceq 'BLOCKED') 'Run accepted different profile bytes after preview.'
    Write-TestJson $profile $review
    [IO.File]::WriteAllText($dependency, 'second revision')
    Assert-Test ((Invoke-Product 'Run' $launch).status -ceq 'BLOCKED') 'Run accepted changed dependency bytes after preview.'
    [IO.File]::WriteAllText($dependency, 'first revision')

    [IO.File]::WriteAllText((Join-Path $repository 'passing.test.mjs'), "throw Error('uncommitted bytes executed');")
    $passed = Invoke-Product 'Run' $launch
    Assert-Test ($passed.status -ceq 'PASS' -and $passed.result.counts.passed -eq 1 -and
        [IO.File]::Exists($passed.result.steps[0].stdout.path)) "The committed Node tests did not produce a passing evidence record. $($passed['reason'])"
    $failedPreview = (Invoke-Product 'Preview' @{ checkId = 'npm:test:fail' }).result
    $launch = @{ checkId = $failedPreview.checkId; fingerprint = $failedPreview.fingerprint; authorized = $true; runId = [guid]::NewGuid().ToString('N') }
    $failed = Invoke-Product 'Run' $launch
    Assert-Test ($failed.status -ceq 'FAIL' -and $failed.result.counts.failed -eq 1) 'The failing Node test did not retain its normalized failure.'
    Assert-Test ((Invoke-Product 'Export' @{ runId = $failed.result.runId }).result.report.status -ceq 'FAIL') 'The product evidence could not be exported.'
    Assert-Test (@((Invoke-Product 'History').result.runs).Count -eq 2) 'The product runs were missing from history.'
    [void][IO.Directory]::CreateDirectory((Join-Path $root 'node_modules'))
    Assert-Test ((Invoke-Product 'Preview' @{ checkId = 'npm:test' }).status -ceq 'BLOCKED') 'Node could inherit unreviewed dependencies from an output ancestor.'
}
finally {
    Exit-TestStorageEnvironment $previousStorage
    $target = [IO.Path]::GetFullPath($root)
    if ($target.StartsWith($temp + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        Remove-Item -LiteralPath $target -Recurse -Force
    }
}
Write-Output 'Independent product verification tests passed.'
exit 0
