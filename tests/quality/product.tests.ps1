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
function Invoke-Product([string]$Action, $Request = @{}, [string]$Candidate = $revision, [string]$ReviewProfile = $profile) {
    Write-TestJson $requestPath $Request
    $options = @('-Action', $Action, '-Repository', $repository, '-Revision', $Candidate,
        '-ProductProfile', $ReviewProfile, '-RequestFile', $requestPath)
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
    Write-TestJson (Join-Path $repository 'package.json') @{ name = '@cirnet/web'; scripts = @{
        test = 'node --test passing.test.mjs'
        'test:fail' = 'node --test failing.test.mjs'
        'test:unsafe' = 'node --test passing.test.mjs && node --test failing.test.mjs'
    } }
    Write-TestJson (Join-Path $repository 'package-lock.json') @{ lockfileVersion = 3; packages = @{} }
    [IO.File]::WriteAllText((Join-Path $repository 'README.md'), "Run the package's test scripts.")
    [IO.File]::WriteAllText((Join-Path $repository 'passing.test.mjs'), @'
import test from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { resolve } from 'node:path';
import { statSync, writeFileSync } from 'node:fs';
test('native test with reviewed Git artifact context', () => {
  const [root] = JSON.parse(process.env.CIRNET_ARTIFACTS_CONTEXT).roots;
  const env = { ...process.env, GIT_TEST_ASSUME_DIFFERENT_OWNER: '1' };
  // Match the artifact helper's removal of command-scope Git overrides.
  for (const name of ['GIT_CONFIG_COUNT', 'GIT_CONFIG_PARAMETERS', 'GIT_CONFIG']) delete env[name];
  const git = (...args) => execFileSync('git', args, { env, encoding: 'utf8' }).trim();
  assert.equal(resolve(env.GIT_CONFIG_GLOBAL), resolve(env.HOME, '.gitconfig'));
  assert.deepEqual(git('config', '--global', '--get-all', 'safe.directory').split(/\r?\n/), [process.platform === 'win32' ? root.replaceAll('\\', '/') : root]);
  assert.equal(resolve(git('-C', root, 'rev-parse', '--show-toplevel')), resolve(root));
  writeFileSync(resolve(process.env.CIRNET_ARTIFACTS_DIR, 'sample.txt'), 'abc');
  if (process.platform !== 'win32') {
    const dependency = 'node_modules/@esbuild/' + process.platform + '-' + process.arch + '/bin/esbuild';
    assert.equal(execFileSync(resolve(dependency), { encoding: 'utf8' }).trim(), 'esbuild fixture');
    assert.equal(statSync(resolve(root, dependency)).mode & 0o111, 0);
    assert.equal(statSync(resolve('node_modules/reviewed-input.txt')).mode & 0o111, 0);
  }
});
'@)
    [IO.File]::WriteAllText((Join-Path $repository 'failing.test.mjs'), "import test from 'node:test'; test('native test', () => { throw Error('fixture failure'); });")
    [void][IO.Directory]::CreateDirectory((Join-Path $repository 'scripts'))
    [IO.File]::WriteAllText((Join-Path $repository 'scripts/test.mjs'), "import './fixture.test.mjs';")
    [IO.File]::WriteAllText((Join-Path $repository 'scripts/fixture.test.mjs'), @'
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { createHash } from 'node:crypto';
test('benchmark fixture receives verified, local artifact inputs', () => {
  const selection = JSON.parse(readFileSync('.artifacts/selection.json','utf8'));
  const lock = JSON.parse(readFileSync('integration/contracts-artifacts.json','utf8'));
  for (const key of ['dev_npm','npm','native_crate','remote_openapi']) {
    const local = resolve('.artifacts',lock[key].filename);
    assert.equal(selection[key].path,local);
    assert.equal(createHash('sha256').update(readFileSync(local)).digest('hex'),selection[key].sha256);
  }
});
'@)
    [void][IO.Directory]::CreateDirectory((Join-Path $repository 'integration'))
    $lock = [ordered]@{ schemaVersion = 1 }
    foreach ($key in @('dev_npm','npm','native_crate','remote_openapi')) { $lock[$key] = @{ filename = "$key.fixture" } }
    Write-TestJson (Join-Path $repository 'integration/contracts-artifacts.json') $lock
    $bindings = Join-Path $repository 'src/services/api'
    [void][IO.Directory]::CreateDirectory($bindings)
    [IO.File]::WriteAllText((Join-Path $bindings 'assignmentDocuments.ts'), "export const read = () => callOperation(apiClient, 'getAssignmentDocumentV3', {});")
    Write-TestJson (Join-Path $repository 'tsconfig.json') @{}
    $null = Invoke-TestGit @('init', '--quiet', '--template=')
    $null = Invoke-TestGit @('remote', 'add', 'origin', 'https://github.com/cirnetlab/cirnet-product-fixture.git')
    $null = Invoke-TestGit @('add', '--all')
    $null = Invoke-TestGit @('-c','commit.gpgsign=false','-c','user.name=Fixture','-c','user.email=fixture@example.invalid',
        'commit','--quiet','--no-verify','-m','Fixture')
    $revision = (Invoke-TestGit @('rev-parse','HEAD')).Trim()
    $artifactCache = Join-Path $repository '.artifacts'
    [void][IO.Directory]::CreateDirectory($artifactCache)
    $selection = [ordered]@{}
    foreach ($key in @('dev_npm','npm','native_crate','remote_openapi')) {
        $file = Join-Path $artifactCache $lock[$key].filename
        if ($key -ceq 'remote_openapi') {
            Write-TestJson $file @{ paths = @{ '/assignments' = @{ get = @{ operationId = 'getAssignmentDocumentV3' } } } }
        } else { [IO.File]::WriteAllText($file, "verified $key") }
        $selection[$key] = @{ path = $file; sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash.ToLowerInvariant() }
    }
    Write-TestJson (Join-Path $artifactCache 'selection.json') $selection
    $dependencies = Join-Path $repository 'node_modules'
    [void][IO.Directory]::CreateDirectory($dependencies)
    $dependency = Join-Path $dependencies 'reviewed-input.txt'
    [IO.File]::WriteAllText($dependency, 'first revision')
    if (!$IsWindows) {
        $platform = $IsMacOS ? 'darwin-arm64' : 'linux-x64'
        $binary = Join-Path $dependencies "@esbuild/$platform/bin/esbuild"
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($binary))
        [IO.File]::WriteAllText($binary, "#!/bin/sh`nprintf 'esbuild fixture\n'`n")
        & chmod 0644 $binary $dependency
        Assert-Test ($LASTEXITCODE -eq 0) 'Could not simulate dependency modes from network storage.'
    }
    $typeTool = Join-Path $dependencies 'vue-tsc/bin/vue-tsc.js'
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($typeTool))
    [IO.File]::WriteAllText($typeTool, "process.exit(0);")
    $review = [ordered]@{ schemaVersion = 1; repository = $repository; revision = $revision; checks = @(
        [ordered]@{ id = 'npm:test'; adapter = 'npm-node'; selector = 'test'; executable = $node; ownerGuide = 'README.md'; dependencyRoot = $dependencies }
        [ordered]@{ id = 'npm:test:fail'; adapter = 'npm-node'; selector = 'test:fail'; executable = $node; ownerGuide = 'README.md' }
        [ordered]@{ id = 'npm:test:unsafe'; adapter = 'npm-node'; selector = 'test:unsafe'; executable = $node; ownerGuide = 'README.md' }
        [ordered]@{ id = 'unit:benchmark'; adapter = 'interface-unit-benchmark'; selector = 'all'; executable = $node; ownerGuide = 'README.md'; dependencyRoot = $dependencies }
        [ordered]@{ id = 'typecheck:benchmark'; adapter = 'interface-typecheck-benchmark'; selector = 'tsconfig.json'; executable = $node; ownerGuide = 'README.md'; dependencyRoot = $dependencies }
    ) }
    Write-TestJson $profile $review
    $unrelatedProfile = Join-Path $root 'unrelated.json'
    $unrelated = [ordered]@{ schemaVersion = 1; revision = $revision; checks = $review.checks }
    $unrelated.repository = $root
    Write-TestJson $unrelatedProfile $unrelated
    $choices = Invoke-Product 'ConfigurationChoices' @{ profilePaths = @($unrelatedProfile, $profile, $profile) }
    $profileChoices = Invoke-Product 'ProfileChoices' @{ profilePaths = @($unrelatedProfile, $profile, $profile) }
    Assert-Test ($profileChoices.status -ceq 'PASS' -and $profileChoices.result.head -ceq $revision -and
        @($profileChoices.result.commits).Count -eq 0 -and $profileChoices.result.profiles.Count -eq 1 -and
        $profileChoices.result.profiles[0].path -ceq $profile) 'Profile discovery did not preserve the binding independently of history.'
    Assert-Test ($choices.status -ceq 'PASS' -and $choices.result.head -ceq $revision -and
        $choices.result.commits[0].hash -ceq $revision -and $choices.result.profiles.Count -eq 1 -and
        $choices.result.profiles[0].path -ceq $profile -and $choices.result.profiles[0].revision -ceq $revision) 'Configuration scan did not retain the local commit and matching profile only.'

    $discovery = Invoke-Product 'Discover'
    Assert-Test ($discovery.status -ceq 'PASS') "Product discovery failed: $($discovery['reason'])"
    $reviewed = @($discovery.result.capabilities | Where-Object { $_.id -ceq 'npm:test' })
    $discoveryReason = ($reviewed | ForEach-Object { $_.reason }) -join ', '
    Assert-Test (@($reviewed | Where-Object { $_.availability -ceq 'AVAILABLE' }).Count -eq 1) "A reviewed manifest script was not discovered. $discoveryReason"
    Assert-Test (@($discovery.result.capabilities | Where-Object { $_.id -ceq 'npm:test:unsafe' -and $_.availability -ceq 'BLOCKED' }).Count -eq 1) 'A script requiring a shell was offered for execution.'
    $typePreview = Invoke-Product 'Preview' @{ checkId = 'typecheck:benchmark' }
    Assert-Test ($typePreview.status -ceq 'PASS' -and $typePreview.result.benchmark.sampleCount -eq 20 -and $typePreview.result.commands[0].arguments -contains '--noEmit') 'TypeScript timing preview was incomplete.'
    $nextRevision = (Invoke-TestGit @('-c','commit.gpgsign=false','-c','user.name=Fixture','-c','user.email=fixture@example.invalid',
        'commit-tree', "${revision}^{tree}", '-p', $revision, '-m', 'Equivalent fixture revision')).Trim()
    $nextProfile = Join-Path $root 'next-review.json'
    $nextReview = [ordered]@{ schemaVersion = 1; repository = $repository; revision = $nextRevision; checks = $review.checks }
    Write-TestJson $nextProfile $nextReview
    $nextPreview = Invoke-Product 'Preview' @{ checkId = 'typecheck:benchmark' } $nextRevision $nextProfile
    Assert-Test ($nextPreview.status -ceq 'PASS' -and
        $typePreview.result.profile.benchmarkConfigurationSha256 -cmatch '^[a-f0-9]{64}$' -and
        $typePreview.result.profile.benchmarkConfigurationSha256 -ceq $nextPreview.result.profile.benchmarkConfigurationSha256 -and
        $typePreview.result.profile.sha256 -cne $nextPreview.result.profile.sha256) 'Equivalent profiles on two pinned revisions do not share a benchmark configuration.'
    'PASS: Benchmark previews preserve equivalent configuration across pinned revisions.'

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
    Assert-Test ($passed.result.artifactSummary.fileCount -eq 1 -and $passed.result.artifactSummary.bytes -eq 3) 'Published output statistics are incorrect.'
    Assert-Test ($passed.result.suiteMetrics.Count -eq 1 -and $passed.result.suiteMetrics[0].passed -eq 1 -and $passed.result.suiteMetrics[0].durationMs -ge 0) 'Native suite metrics were not retained.'
    if ($IsLinux) {
        $resources = $passed.result.steps[0].resources
        Assert-Test ($resources.minorPageFaults -gt 0 -and $resources.majorPageFaults -ge 0 -and $resources.voluntaryContextSwitches -ge 0 -and
            $passed.result.resourceSummary.counters.minorPageFaults.total -eq $resources.minorPageFaults) 'Linux process counters were not retained and aggregated.'
    }
    $passedScratch = $passed.result.executionDirectory
    Assert-Test ($passedScratch -and !$passedScratch.StartsWith($root, [StringComparison]::OrdinalIgnoreCase) -and
        ![IO.Directory]::Exists($passedScratch) -and $passed.result.reportPath.StartsWith($root, [StringComparison]::OrdinalIgnoreCase) -and
        $passed.result.steps[0].stdout.path.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) 'Successful verification did not separate and clean local execution scratch.'
    $failedPreview = (Invoke-Product 'Preview' @{ checkId = 'npm:test:fail' }).result
    $launch = @{ checkId = $failedPreview.checkId; fingerprint = $failedPreview.fingerprint; authorized = $true; runId = [guid]::NewGuid().ToString('N') }
    $failed = Invoke-Product 'Run' $launch
    Assert-Test ($failed.status -ceq 'FAIL' -and $failed.result.counts.failed -eq 1) "The failing Node test did not retain its normalized failure. $($failed['status']) $($failed['reason'])"
    Assert-Test ($failed.result.executionDirectory -and ![IO.Directory]::Exists($failed.result.executionDirectory)) 'Failed verification left local execution scratch.'
    Assert-Test ((Invoke-Product 'Export' @{ runId = $failed.result.runId }).result.report.status -ceq 'FAIL') 'The product evidence could not be exported.'
    Assert-Test (@((Invoke-Product 'History').result.runs).Count -eq 2) 'The product runs were missing from history.'
    $unitPreview = (Invoke-Product 'Preview' @{ checkId = 'unit:benchmark' }).result
    Assert-Test (@($unitPreview.dependencies | Where-Object { $_.target -ceq 'work/.artifacts' -and $_.count -eq 5 }).Count -eq 1) 'Interface profile did not pin the offline selection and archives.'
    $timed = Invoke-Product 'Run' @{ checkId = $unitPreview.checkId; fingerprint = $unitPreview.fingerprint; authorized = $true; runId = [guid]::NewGuid().ToString('N') }
    Assert-Test ($timed.status -ceq 'PASS' -and $timed.result.benchmark.sampleCount -eq 20 -and $timed.result.benchmark.sampleResources.Count -eq 20 -and
        $timed.result.benchmark.sampleResources[0].durationMs -eq $timed.result.benchmark.samplesMs[0]) "Interface timing fixture did not retain aligned samples. $($timed['reason'])"
    $events = @(Get-Content -LiteralPath $timed.result.logPath | ForEach-Object { $_ | ConvertFrom-Json -AsHashtable })
    Assert-Test (@($events | Where-Object { $_.event -ceq 'sample-recorded' }).Count -eq 20 -and
        $timed.result.benchmarkProgress.completedSamples -eq 20) 'Live events did not retain all twenty recorded samples.'
    Assert-Test ($timed.result.steps[0].stdout.complete -and (Test-Path -LiteralPath $timed.result.steps[0].stdout.path)) 'Live stdout was not retained as final evidence.'
    $openApiPath = Join-Path $artifactCache $lock.remote_openapi.filename
    Write-TestJson $openApiPath @{ paths = @{} }
    $selection.remote_openapi.sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $openApiPath).Hash.ToLowerInvariant()
    Write-TestJson (Join-Path $artifactCache 'selection.json') $selection
    $mismatch = Invoke-Product 'Preview' @{ checkId = 'unit:benchmark' }
    Assert-Test ($mismatch.status -ceq 'BLOCKED' -and $mismatch.reason -match 'missing getAssignmentDocumentV3') 'Hash-valid but incompatible Remote OpenAPI was not blocked.'
    [IO.File]::AppendAllText((Join-Path $artifactCache $lock.npm.filename),'altered')
    Assert-Test ((Invoke-Product 'Preview' @{ checkId = 'unit:benchmark' }).status -ceq 'BLOCKED') 'Changed cached archive was not rejected by SHA256.'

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
