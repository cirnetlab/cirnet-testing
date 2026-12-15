#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Import-Module (Join-Path $repo 'scripts/shared/Bundle.psm1') -Force
Import-Module (Join-Path $repo 'scripts/continuity/Repository.psm1')
Import-Module (Join-Path $repo 'scripts/continuity/Artifacts.psm1')

$workspace = Get-CirnetArtifactWorkspace -Repository (Get-ContinuityRepository $repo) -Purpose documentation -Create
$target = $workspace.paths.scratch
$fixture = Resolve-CirnetPath -Root $target -Relative ('changed-docs-test-' + [guid]::NewGuid().ToString('N'))
$utf8 = [Text.UTF8Encoding]::new($false)
$bridge = Join-Path $repo 'scripts/check-changed-docs.ps1'

function Write-Document([string]$Path, [string]$Text) {
    $destination = Join-Path $fixture $Path
    New-Item -ItemType Directory -Path (Split-Path -Parent $destination) -Force | Out-Null
    [IO.File]::WriteAllText($destination, $Text, $utf8)
}

function Write-Pair([string]$Path, [string]$English, [string]$Vietnamese) {
    Write-Document "en/$Path" $English
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath (Join-Path $fixture "en/$Path")).Hash.ToLowerInvariant()
    Write-Document "vi/$Path" "$Vietnamese`n<!-- source: en/$Path -->`n<!-- source-sha256: $hash -->`n"
}

function Invoke-FixtureGit([string[]]$GitArgs) {
    $hooks = Join-Path $fixture '.git/disabled-fixture-hooks'
    $excludes = Join-Path $fixture '.git/absent-excludes'
    $result = & git -C $fixture -c core.autocrlf=false -c core.fsmonitor=false -c "core.hooksPath=$hooks" -c "core.excludesFile=$excludes" @GitArgs
    if ($LASTEXITCODE -ne 0) { throw "Fixture Git failed: $($GitArgs[0])" }
    $result
}

function Invoke-Bridge([string]$Base, [int]$ExpectedCode, [int]$GitTimeoutSeconds) {
    $timeout = if ($GitTimeoutSeconds) { @{ GitTimeoutSeconds = $GitTimeoutSeconds } } else { @{} }
    $output = (& $bridge -Root $fixture -Base $Base @timeout 3>&1 | Out-String)
    if ($LASTEXITCODE -ne $ExpectedCode) {
        throw "Expected checker exit $ExpectedCode, got $LASTEXITCODE.`n$output"
    }
    $output
}

function Assert-OwnedStopped {
    $child = Get-Process -Id ([int][IO.File]::ReadAllText($env:CIRNET_FIXTURE_GIT_PID)) -ErrorAction SilentlyContinue
    if ($null -ne $child) {
        try { if (-not $child.WaitForExit(500)) { throw 'An owned Git fixture was still running.' } }
        finally { $child.Dispose() }
    }
}

function Assert-ConsumerFailure([scriptblock]$Action, [string]$Reason, [int]$Bound) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $failure = try { & $Action | Out-Null; '' } catch { $_.Exception.Message }
    if ($failure -notlike "*$Reason*" -or $clock.Elapsed.TotalSeconds -gt $Bound) {
        throw "Expected Git failure '$Reason' within $Bound seconds. Received '$failure' after $($clock.Elapsed)."
    }
}

function Assert-PackageGitLifetime([string]$Bin) {
    $package = Join-Path $repo 'scripts/package.ps1'
    $destination = Join-Path $Bin 'incomplete.zip'
    $plan = { & $package -Source $fixture -Output $destination -AllowDirty -Apply }
    $otherInfo = [Diagnostics.ProcessStartInfo]::new((Get-Process -Id $PID).Path)
    foreach ($arg in @('-NoProfile', '-NonInteractive', '-Command', 'Start-Sleep -Seconds 90')) {
        $otherInfo.ArgumentList.Add($arg)
    }
    $otherInfo.UseShellExecute = $false
    $other = [Diagnostics.Process]::Start($otherInfo)
    try {
        $env:CIRNET_FIXTURE_GIT_COMMAND = 'rev-parse'
        foreach ($case in @(
            @{ Mode = 'nonzero'; Reason = 'exit 17'; Bound = 12 },
            @{ Mode = 'inherited-streams'; Reason = 'DescendantsOutlivedParent'; Bound = 12 },
            @{ Mode = 'timeout-long'; Reason = 'TimedOut'; Bound = 45 }
        )) {
            $env:CIRNET_FIXTURE_GIT_MODE = $case.Mode
            $env:CIRNET_FIXTURE_GIT_PID = Join-Path $Bin "package-$($case.Mode).pid"
            Assert-ConsumerFailure $plan $case.Reason $case.Bound
            if ($case.Mode -ne 'nonzero') { Assert-OwnedStopped }
            if ($other.HasExited -or [IO.File]::Exists($destination)) {
                throw 'Failed package Git execution affected an unrelated process or produced an archive.'
            }
            Write-Host "PASS Package Git $($case.Mode)"
        }
    }
    finally {
        if (-not $other.HasExited) { $other.Kill(); $null = $other.WaitForExit(1000) }
        $other.Dispose()
    }
}

function Assert-GitLifetime([string]$Base) {
    $bin = Join-Path $fixture '.git/lifetime-bin'
    New-Item -ItemType Directory -Path $bin | Out-Null
    $executable = if ($IsWindows) { 'git.exe' } else { 'git' }
    & rustc --edition=2021 -o (Join-Path $bin $executable) (Join-Path $PSScriptRoot 'git-lifetime-fixture.rs')
    if ($LASTEXITCODE -ne 0) { throw 'Could not compile the controlled Git fixture.' }
    $oldPath = $env:PATH
    $oldGit = $env:CIRNET_FIXTURE_GIT_REAL
    $oldMode = $env:CIRNET_FIXTURE_GIT_MODE
    $oldPid = $env:CIRNET_FIXTURE_GIT_PID
    $oldCommand = $env:CIRNET_FIXTURE_GIT_COMMAND
    $oldArm = $env:CIRNET_FIXTURE_GIT_ARM
    try {
        $env:CIRNET_FIXTURE_GIT_REAL = (Get-Command git -CommandType Application | Select-Object -First 1).Path
        $env:PATH = "$bin$([IO.Path]::PathSeparator)$oldPath"
        $env:CIRNET_FIXTURE_GIT_COMMAND = 'diff'
        $env:CIRNET_FIXTURE_GIT_ARM = $null
        foreach ($case in @(
            @{ Mode = 'nonzero'; Timeout = 0; Reason = 'exit 17' },
            @{ Mode = 'timeout'; Timeout = 1; Reason = 'TimedOut' },
            @{ Mode = 'inherited-streams'; Timeout = 2; Reason = 'DescendantsOutlivedParent' }
        )) {
            $env:CIRNET_FIXTURE_GIT_MODE = $case.Mode
            $env:CIRNET_FIXTURE_GIT_PID = Join-Path $bin "$($case.Mode).pid"
            $clock = [Diagnostics.Stopwatch]::StartNew()
            $review = Invoke-Bridge -Base $Base -ExpectedCode 1 -GitTimeoutSeconds $case.Timeout
            if ($review -notmatch "new-file review failed:.*$($case.Reason)" -or
                $review -notmatch 'PASS: bilingual documentation checks' -or $review -match 'NEW_DOCUMENT_REVIEW') {
                throw "Git failure did not fail new-file review and retain regular checking ($($case.Mode)).`n$review"
            }
            if ($case.Timeout -and $clock.ElapsedMilliseconds -gt 18000) {
                throw "Git fixture exceeded bounded return ($($case.Mode))."
            }
            if ($case.Timeout) {
                Assert-OwnedStopped
            }
            Write-Host "PASS Git $($case.Mode) ($($clock.ElapsedMilliseconds) ms)"
        }

        $repository = Get-Module Repository
        $env:CIRNET_FIXTURE_GIT_COMMAND = 'status'
        $env:CIRNET_FIXTURE_GIT_MODE = 'nonzero'
        $allowed = & $repository { param($Root) Invoke-ContinuityGit $Root @('status') @(0, 17) } $fixture
        if ($allowed.Code -ne 17 -or $allowed.Text -cne '') { throw 'Continuity rejected an allowed Git exit.' }
        Assert-ConsumerFailure { & $repository { param($Root) Invoke-ContinuityGit $Root @('status') } $fixture } 'exit 17' 12

        $env:CIRNET_FIXTURE_GIT_COMMAND = 'check-attr'
        $env:CIRNET_FIXTURE_GIT_MODE = 'timeout-long'
        $env:CIRNET_FIXTURE_GIT_PID = Join-Path $bin 'blocked-check-attr.pid'
        Assert-ConsumerFailure {
            & $repository {
                param($Root)
                Invoke-ContinuityGit -Root $Root -GitArgs @('check-attr', '-z', '--stdin', 'filter') `
                    -StandardInput ('fixture.txt' + ([char]0) + ('x' * 4MB))
            } $fixture
        } 'check-attr, TimedOut' 45
        Assert-OwnedStopped
        Write-Host 'PASS Continuity allowed Git exits and bounded blocked input'
        Assert-PackageGitLifetime $bin
    }
    finally {
        $env:PATH = $oldPath
        $env:CIRNET_FIXTURE_GIT_REAL = $oldGit
        $env:CIRNET_FIXTURE_GIT_MODE = $oldMode
        $env:CIRNET_FIXTURE_GIT_PID = $oldPid
        $env:CIRNET_FIXTURE_GIT_COMMAND = $oldCommand
        $env:CIRNET_FIXTURE_GIT_ARM = $oldArm
    }
}

try {
    New-Item -ItemType Directory -Path $fixture | Out-Null
    Invoke-FixtureGit @('init', '--quiet', '--template=')
    Write-Document 'VERSION' "1.2.0`n"
    Write-Document 'Cargo.toml' "[package]`nname = 'fixture'`nversion = `"1.2.0`"`n"
    Write-Document 'AGENTS.md' "# Fixture instructions`n"
    Write-Document 'CLAUDE.md' "@AGENTS.md`n"
    Write-Pair 'AGENTS.md' "# Fixture instructions`n" "# Chỉ dẫn thử nghiệm`n"
    Write-Document 'CHANGELOG.md' "# Changes`n`n[Versions](docs/changelogs/README.md)`n"
    Write-Document 'docs/changelogs/README.md' "# Versions`n`n[Version 1](CHANGELOG_V1.md)`n"
    Write-Document 'docs/changelogs/CHANGELOG_V1.md' "# Version 1`n`n## Unreleased`n`n## v1.2.0 — Candidate`n"
    Write-Pair 'skills/test-skill/SKILL.md' "---`nname: test-skill`ndescription: Test skill.`n---`n`n# Skill`n" "# Kỹ năng thử nghiệm`n"
    Write-Document 'move-from.md' "# Rename example`n`nThis existing document will move with its contents unchanged.`n"
    Write-Document 'existing.md' "# Existing document`n`nThe earlier value is three bins.`n"
    Invoke-FixtureGit @('add', '--all')
    Invoke-FixtureGit @('-c','user.name=Fixture','-c','user.email=fixture@example.invalid','-c','commit.gpgsign=false','commit','--quiet','-m','fixture base')
    $base = Invoke-FixtureGit @('rev-parse', 'HEAD')

    Invoke-FixtureGit @('mv', '--', 'move-from.md', 'move-to.md')
    Write-Document 'docs/changelogs/CHANGELOG_V0.md' "# Version 0`n`n## v0.5.0 — Historical baseline`n`n### Changed`n`n- Preserve older compatibility documentation.`n"
    Write-Document 'docs/changelogs/README.md' "# Versions`n`n[Version 1](CHANGELOG_V1.md)`n[Version 0](CHANGELOG_V0.md)`n"
    Write-Document 'existing.md' "# Existing document`n`nThe current value is four bins.`n"
    $unicodeName = 'docs/Đường dẫn $tên ; & bản mới.md'
    Write-Pair $unicodeName "# Local printer`n`nSpecify the connection and paper trays.`n" "# Máy in cục bộ`n`nNêu kết nối và khay giấy.`n"
    Write-Document '--looks-like-an-option.md' "# Root document`n`nRecord the checked release date in the manifest.`n"
    Write-Document 'external/not-in-scan.md' "# Outside checker inventory`n"
    Write-Document 'en/docs/settings.json' "{}`n"
    Write-Document 'en/.superpowers/hidden.md' "# Excluded input`n"
    if (-not $IsWindows) {
        # POSIX supports a literal LF in a filename. The selector must not split it.
        Write-Document "control`nname.md" "# Unsupported control character`n"
    }
    Invoke-FixtureGit @('add', '--all')
    Invoke-FixtureGit @('-c','user.name=Fixture','-c','user.email=fixture@example.invalid','-c','commit.gpgsign=false','commit','--quiet','-m','fixture head')
    Write-Document 'only-staged.md' "# Unpublished work`n`nThis file was staged after the checked commit.`n"
    Invoke-FixtureGit @('add', '--', 'only-staged.md')
    Write-Document 'only-untracked.md' "# Draft note`n`nThis file has not been added to Git.`n"
    $before = Invoke-FixtureGit @('status', '--porcelain=v1', '--untracked-files=all')

    $review = Invoke-Bridge -Base $base -ExpectedCode 0
    foreach ($path in @("en/$unicodeName", "vi/$unicodeName", '--looks-like-an-option.md', 'docs/changelogs/CHANGELOG_V0.md')) {
        if ($review -notmatch ('NEW_DOCUMENT_REVIEW\s+file: ' + [regex]::Escape($path) + '\s')) {
            throw "New Markdown path did not reach the checker: $path`n$review"
        }
    }
    if ([regex]::Matches($review, 'NEW_DOCUMENT_REVIEW\s+file:').Count -ne 4) {
        throw "An unsupported path was nominated for new-file review.`n$review"
    }
    if (-not $IsWindows -and $review -notmatch 'unsupported Markdown path') {
        throw "The bridge did not report the control-filename limitation.`n$review"
    }

    # Confirm the checker exit from the bridge, not just successful argument forwarding.
    Write-Document 'first-copy.md' "# Duplicate test`n`nAllocate the new verification run under the owned trace directory.`n"
    Write-Document 'second-copy.md' "# Duplicate test`n`nAllocate the new verification run under the owned trace directory.`n"
    Invoke-FixtureGit @('add', '--', 'first-copy.md', 'second-copy.md')
    Invoke-FixtureGit @('-c','user.name=Fixture','-c','user.email=fixture@example.invalid','-c','commit.gpgsign=false','commit','--quiet','-m','fixture duplicate','--','first-copy.md','second-copy.md')
    $duplicate = Invoke-Bridge -Base $base -ExpectedCode 1
    if ($duplicate -notmatch 'ERROR: DOC_NEW_DUPLICATE') { throw "Missing projected duplicate error.`n$duplicate" }
    $unrelated = Invoke-FixtureGit @('-c','user.name=Fixture','-c','user.email=fixture@example.invalid','-c','commit.gpgsign=false','commit-tree','HEAD^{tree}','-m','unrelated fixture commit')
    foreach ($invalid in @('','--help',('0' * 40),('f' * 40),$unrelated)) {
        $fallback = Invoke-Bridge -Base $invalid -ExpectedCode 0
        if ($fallback -notmatch 'new-file review skipped' -or $fallback -match 'NEW_DOCUMENT_REVIEW|DOC_NEW_DUPLICATE' -or $fallback -notmatch 'PASS: bilingual documentation checks') {
            throw "The fallback did not report the missing base and run the regular check.`n$fallback"
        }
    }
    $after = Invoke-FixtureGit @('status', '--porcelain=v1', '--untracked-files=all')
    if (($before -join "`n") -cne ($after -join "`n")) { throw 'The bridge changed fixture files or its index.' }
    Write-Host 'PASS: read-only changed Markdown selection and checker exit propagation'
    Assert-GitLifetime $base
}
finally {
    $resolved = Resolve-CirnetRoot -Path $fixture
    if ([IO.Path]::GetDirectoryName($resolved) -cne $target -or [IO.Path]::GetFileName($resolved) -cnotmatch '^changed-docs-test-[0-9a-f]{32}$') {
        throw 'Unexpected fixture cleanup path.'
    }
    if (Test-Path -LiteralPath $resolved) { Remove-Item -LiteralPath $resolved -Recurse -Force }
}

# The CI shell forwards $LASTEXITCODE. The failure fixtures leave it nonzero
# after their assertions pass, so return success after all checks and cleanup.
exit 0
