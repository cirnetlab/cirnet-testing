#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$module = Join-Path $PSScriptRoot '../../scripts/continuity/Repository.psm1'
Import-Module $module
$module = (Get-Module Repository).Path
$temp = [IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath([IO.Path]::GetTempPath()))
$root = Join-Path $temp ('continuity-snapshot-test-' + [guid]::NewGuid().ToString('N'))

function Invoke-FixtureGit([string[]]$GitArgs) {
    $result = & git -C $root -c core.autocrlf=false -c core.hooksPath=absent-hooks @GitArgs
    if ($LASTEXITCODE -ne 0) { throw "Fixture Git failed: $($GitArgs[0])" }
    $result
}

function Assert-True([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Write-SameSizeFixtureEdit([string]$Path, [string]$Text) {
    $modified = [IO.File]::GetLastWriteTimeUtc($Path)
    $length = [IO.FileInfo]::new($Path).Length
    [IO.File]::WriteAllText($Path, $Text)
    [IO.File]::SetLastWriteTimeUtc($Path, $modified)
    Assert-True ([IO.FileInfo]::new($Path).Length -eq $length -and
        [IO.File]::GetLastWriteTimeUtc($Path) -eq $modified) 'Fixture edit changed its timestamp or size.'
}

function Assert-CaptureRace([string]$Command, [int]$Invocation, [scriptblock]$Change, [string]$Expected, [switch]$Audit) {
    $state = @{ Calls = 0; Changed = $false }
    $inject = {
        $state.Calls++
        if ($state.Calls -eq $Invocation) {
            & $Change
            $state.Changed = $true
        }
    }.GetNewClosure()
    $breakpoint = Set-PSBreakpoint -Script $module -Command $Command -Action $inject
    try {
        try { $null = Get-ContinuityGitSnapshot $repository -IncludeIgnored:$Audit }
        catch {
            if ($state.Changed -and $_.Exception.Message -like "*$Expected*") { return }
            throw
        }
        throw "Snapshot capture accepted the $Command race (calls: $($state.Calls), fixture changed: $($state.Changed))."
    }
    finally { Remove-PSBreakpoint -Breakpoint $breakpoint }
}

try {
    [void][IO.Directory]::CreateDirectory($root)
    Invoke-FixtureGit @('init', '--quiet', '--template=', '-b', 'main')
    $tracked = Join-Path $root 'tracked.txt'
    $untracked = Join-Path $root 'Mixed note [1].txt'
    $ignored = Join-Path $root 'ignored.txt'
    [IO.File]::WriteAllText($tracked, 'old')
    [IO.File]::WriteAllText((Join-Path $root '.gitignore'), '/ignored.txt')
    Invoke-FixtureGit @('add', '--all')
    $tree = Invoke-FixtureGit @('write-tree')
    $author = @('-c', 'user.name=Fixture', '-c', 'user.email=fixture@example.invalid')
    $head = Invoke-FixtureGit ($author + @('commit-tree', $tree, '-m', 'base'))
    Invoke-FixtureGit @('update-ref', 'HEAD', $head)
    [IO.File]::WriteAllText($untracked, 'old')
    [IO.File]::WriteAllText($ignored, 'old')
    $identity = @{ Calls = 0 }
    $countIdentity = { $identity.Calls++ }.GetNewClosure()
    $identityBreakpoint = Set-PSBreakpoint -Script $module -Command Invoke-ContinuityGit -Action $countIdentity
    try { $repository = Get-ContinuityRepository $root }
    finally { Remove-PSBreakpoint -Breakpoint $identityBreakpoint }
    Assert-True ($identity.Calls -eq 1) "Worktree identification used $($identity.Calls) Git invocations instead of one."
    $gitDirectory = Join-Path $root '.git'
    Assert-True ($repository.root -ceq $root -and $repository.gitDirectory -ceq $gitDirectory -and
        $repository.commonDirectory -ceq $gitDirectory -and
        $repository.index -ceq (Join-Path $gitDirectory 'index')) 'An ordinary checkout did not resolve all Git paths.'

    $first = Get-ContinuityGitSnapshot $repository
    $legacyEntries = Get-ContinuityIndexEntries $root
    Assert-True ($first.entriesSha256 -ceq (Get-ContinuityTextHash $legacyEntries.Text) -and
        $first.branch -ceq 'refs/heads/main' -and $first.head -ceq $head -and
        $first.untracked.Count -eq 1 -and $first.untracked[0] -ceq 'Mixed note [1].txt') 'Batched Git capture changed sealed index or worktree semantics.'
    Assert-True ((Get-ContinuityGitFingerprint $first) -ceq
        (Get-ContinuityGitFingerprint (Get-ContinuityGitSnapshot $repository))) 'An unchanged worktree produced a different fingerprint.'
    Write-SameSizeFixtureEdit $tracked 'new'
    Write-SameSizeFixtureEdit $untracked 'new'
    $changed = Get-ContinuityGitSnapshot $repository
    $drift = Compare-ContinuityGit $first $changed
    Assert-True (-not $drift.Matches -and $drift.Changes.Files['tracked.txt'] -ceq 'modified' -and
        $drift.Changes.Files['Mixed note [1].txt'] -ceq 'modified') 'Same-size, timestamp-preserved tracked or untracked drift was missed.'
    Write-Host 'PASS: Stable snapshots and tracked/untracked content drift'

    # Stage the changed blob without relying on Git's stat cache for the timestamp-preserved edit.
    $blob = Invoke-FixtureGit @('hash-object', '-w', '--', 'tracked.txt')
    Invoke-FixtureGit @('update-index', '--cacheinfo', "100644,$blob,tracked.txt")
    $staged = Get-ContinuityGitSnapshot $repository
    Assert-True ($changed.indexSha256 -cne $staged.indexSha256 -and
        $changed.entriesSha256 -cne $staged.entriesSha256 -and $staged.staged -ccontains 'tracked.txt') 'Staging drift was missed.'
    $next = Invoke-FixtureGit ($author + @('commit-tree', $tree, '-p', $head, '-m', 'next'))
    Invoke-FixtureGit @('update-ref', 'HEAD', $next, $head)
    $moved = Get-ContinuityGitSnapshot $repository
    Assert-True ($staged.head -ceq $head -and $moved.head -ceq $next -and $staged.indexSha256 -ceq $moved.indexSha256) 'HEAD-only drift was missed.'
    Write-Host 'PASS: Index and HEAD drift'

    $auditBefore = Get-ContinuityGitSnapshot $repository -IncludeIgnored
    Write-SameSizeFixtureEdit $ignored 'new'
    Invoke-FixtureGit @('config', '--local', 'cirnet.fixture', 'new')
    $auditAfter = Get-ContinuityGitSnapshot $repository -IncludeIgnored
    $auditDrift = Compare-ContinuityGit $auditBefore $auditAfter
    Assert-True (-not $auditDrift.Matches -and $auditDrift.Changes.Files['ignored.txt'] -ceq 'modified' -and
        $auditDrift.Changes.Fields -ccontains 'gitMetadataSha256') 'Audited ignored bytes or Git metadata drift was missed.'
    Write-Host 'PASS: Ignored contents and Git metadata drift'

    $editUntracked = { [IO.File]::WriteAllText($untracked, 'race') }.GetNewClosure()
    Assert-CaptureRace Read-GitSnapshot 2 $editUntracked 'state changed during capture'
    $localConfig = Join-Path $repository.gitDirectory 'config'
    $changedConfig = [IO.File]::ReadAllText($localConfig) + [char]10 + '[cirnet]' + [char]10 + 'race = changed' + [char]10
    $editConfig = { [IO.File]::WriteAllText($localConfig, $changedConfig) }.GetNewClosure()
    Assert-CaptureRace Read-GitSnapshot 2 $editConfig 'state changed during capture' -Audit
    $addedFile = Join-Path $root 'new inventory.txt'
    $addUntracked = { [IO.File]::WriteAllText($addedFile, 'new') }.GetNewClosure()
    Assert-CaptureRace Assert-NoGitFilters 1 $addUntracked 'inventory changed during Git capture'
    $renamed = Join-Path $root ('new inven' + [char]0x00ad + 'tory.txt')
    $renameUntracked = { [IO.File]::Move($addedFile, $renamed) }.GetNewClosure()
    Assert-CaptureRace Read-GitSnapshot 2 $renameUntracked 'state changed during capture'
    Write-Host 'PASS: Content, metadata and inventory capture races'

    $linked = Join-Path $root 'linked worktree'
    Invoke-FixtureGit @('worktree', 'add', '--quiet', '--detach', $linked)
    $linkedRepository = Get-ContinuityRepository $linked
    $linkedGit = & git -C $linked rev-parse --absolute-git-dir
    Assert-True ($LASTEXITCODE -eq 0 -and $linkedRepository.root -ceq $linked -and
        $linkedRepository.gitDirectory -ceq [IO.Path]::GetFullPath($linkedGit) -and
        $linkedRepository.gitDirectory -cne $gitDirectory -and $linkedRepository.commonDirectory -ceq $gitDirectory -and
        $linkedRepository.index -ceq (Join-Path $linkedRepository.gitDirectory 'index')) 'The linked checkout resolved a wrong Git path.'
    if ($IsLinux) {
        $separate = Join-Path $root 'separate worktree'
        $admin = Join-Path $root "admin`nwith newline"
        Invoke-FixtureGit @('init', '--quiet', '--template=', '--separate-git-dir', $admin, $separate)
        $separateRepository = Get-ContinuityRepository $separate
        Assert-True ($separateRepository.root -ceq $separate -and $separateRepository.gitDirectory -ceq $admin -and
            $separateRepository.commonDirectory -ceq $admin -and
            $separateRepository.index -ceq (Join-Path $admin 'index')) 'A multiline Git directory lost its path boundaries.'
    }
    else { Write-Host 'NOT_RUN: multiline Git directory fixture uses Linux paths' }
    Write-Host 'PASS: Worktree identity, Git invocation count and linked paths'
}
finally {
    $resolved = [IO.Path]::GetFullPath($root)
    if ([IO.Path]::GetDirectoryName($resolved) -cne $temp -or
        [IO.Path]::GetFileName($resolved) -cnotmatch '^continuity-snapshot-test-[a-f0-9]{32}$') {
        throw 'Unexpected fixture cleanup path.'
    }
    if ([IO.Directory]::Exists($resolved)) { Remove-Item -LiteralPath $resolved -Recurse -Force }
}

# These are the exact read-only pins found in the Phase 2–7 Windows checkpoints.
Import-Module (Join-Path $PSScriptRoot '../../scripts/continuity/Verification.psm1')
$testing = Get-ContinuityRepository (Resolve-Path "$PSScriptRoot/../..").ProviderPath
$revision = 'bbe97ecb7cd8ffd0bc24dd3128b3b34bebb862bf'
$legacy = @{id='cirnet-context';revision=$revision;access='read'}
$legacyDigests = @{
    'decisions/dec-001.md' = '2050405150f8e025a7492486bdab49786397bab4319aa7be412e959354c9bc32'
    'decisions/dec-003.md' = 'bcd74797f1bf8dc5f750f818d702fa8c9b06bfc3a44ca686912a0964bec1223f'
    'decisions/dec-008.md' = 'e85e63555f2773d27d4bbad6b209c61d529817d19c63266f041b1fe3dfc13192'
}
$pins = @{ documents=@(foreach ($path in $legacyDigests.Keys) {
    @{repository=$legacy.id; kind='spec'; path=$path; revision=$revision; sha256=$legacyDigests[$path]}
}); relatedRepositories=@($legacy) }
$problems = @(Get-ContinuityReferenceProblems $testing $root $pins @{})
Assert-True (!$problems.Count) "Local Context recovery failed: $problems"
$originalDigest = $pins.documents[0].sha256
$pins.documents[0].sha256 = '0' * 64
Assert-True (@(Get-ContinuityReferenceProblems $testing $root $pins @{}).Count -eq 1) 'Recovery accepted a different document digest.'
$pins.documents[0].sha256 = $originalDigest
$legacy.access = 'edit'
Assert-True (@(Get-ContinuityReferenceProblems $testing $root $pins @{}).Count -eq 1) 'Historical recovery satisfied an edit binding.'
Write-Host 'PASS: Exact offline legacy references and rejection of changed digests or edit scope'
