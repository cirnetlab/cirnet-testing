#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$Base,
    [string]$Root = (Split-Path -Parent $PSScriptRoot),
    [ValidateRange(1, 300)][int]$GitTimeoutSeconds = 30
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'shared/ControlledProcess.psm1')
$checkout = (Get-Item -LiteralPath $Root).FullName
$manifest = Join-Path (Split-Path -Parent $PSScriptRoot) 'Cargo.toml'
$utf8 = [Text.UTF8Encoding]::new($false, $true)

function Invoke-ReadOnlyGit([string[]]$GitArgs) {
    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = (Get-Command git -CommandType Application | Select-Object -First 1).Path
    $info.WorkingDirectory = $checkout
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    # Prevent automatic object fetches and deny transports on older Git, too.
    $info.Environment['GIT_NO_LAZY_FETCH'] = '1'
    $info.Environment['GIT_ALLOW_PROTOCOL'] = ''
    foreach ($arg in @('--no-optional-locks', '--no-replace-objects') + $GitArgs) {
        $info.ArgumentList.Add($arg)
    }
    $result = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds $GitTimeoutSeconds -StdoutLimit 64MB -StderrLimit 1MB
    if ($result.State -cne 'Finished') {
        throw [IO.IOException]::new("Local Git did not complete ($($result.State)).")
    }
    if ($result.StdoutOverflow -or $result.StderrOverflow) {
        throw [IO.IOException]::new('Local Git exceeded the output limit.')
    }
    [pscustomobject]@{ Code = [int]$result.ExitCode; Text = $utf8.GetString($result.Stdout) }
}

function Select-CheckedMarkdown([string]$Path) {
    $parts = $Path.Split('/')
    if ($parts[-1] -notmatch '.+\.md\z' -or
        ($parts.Count -gt 1 -and $parts[0] -cnotin @('en', 'vi') -and $Path -cnotlike 'docs/changelogs/*') -or
        ($parts | Where-Object { $_ -in @('.git', '.superpowers') })) {
        return
    }
    if ($Path -match '[\\:\p{Cc}]' -or ($parts | Where-Object { $_ -in @('', '.', '..') })) {
        Write-Warning 'Skipping an unsupported Markdown path in the Git diff. Use a plain relative filename.'
        return
    }
    $current = $checkout
    for ($index = 0; $index -lt $parts.Count; $index++) {
        $part = $parts[$index]
        $current = Join-Path $current $part
        $entry = Get-Item -LiteralPath $current -Force -ErrorAction SilentlyContinue
        if ($null -eq $entry -or $entry.Name -cne $part -or
            ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            ($entry.PSIsContainer -ne ($index -lt $parts.Count - 1))) {
            Write-Warning 'Skipping a Markdown path that is not a regular file in the checkout.'
            return
        }
    }
    "--new-file=$Path"
}

$added = @()
$unavailable = 'Supply a nonzero full local Git commit SHA.'
$gitFailure = $false
if ($Base -match '^(?:[0-9a-f]{40}|[0-9a-f]{64})\z' -and $Base -notmatch '^0+\z') {
    try {
        $prefix = Invoke-ReadOnlyGit @('rev-parse', '--show-prefix')
        if ($prefix.Code -ne 0) {
            throw [IO.IOException]::new("Local Git root lookup failed (exit $($prefix.Code)).")
        }
        $before = Invoke-ReadOnlyGit @('rev-parse', '--quiet', '--verify', '--end-of-options', "$Base^{commit}")
        if ($before.Code -notin @(0, 1)) {
            throw [IO.IOException]::new("Local Git base lookup failed (exit $($before.Code)).")
        }
        if ($prefix.Text.TrimEnd() -ne '' -or $before.Code -ne 0 -or $before.Text.TrimEnd() -ne $Base) {
            $unavailable = 'The Git root or base commit could not be verified locally.'
        }
        else {
            $ancestor = Invoke-ReadOnlyGit @('merge-base', '--is-ancestor', $Base, 'HEAD')
            if ($ancestor.Code -eq 1) {
                $unavailable = 'The base is not a confirmed ancestor of checkout HEAD.'
            }
            elseif ($ancestor.Code -ne 0) {
                throw [IO.IOException]::new("Local Git ancestry lookup failed (exit $($ancestor.Code)).")
            }
            else {
                $diff = Invoke-ReadOnlyGit @('diff', '--no-ext-diff', '--no-textconv', '--find-renames', '--name-only', '--diff-filter=A', '-z', $Base, 'HEAD', '--')
                if ($diff.Code -ne 0 -or ($diff.Text -and -not $diff.Text.EndsWith([char]0))) {
                    throw [IO.IOException]::new("Local Git diff did not complete with valid paths (exit $($diff.Code)).")
                }
                $added = @($diff.Text.Split([char]0, [StringSplitOptions]::RemoveEmptyEntries) | ForEach-Object { Select-CheckedMarkdown $_ })
                $unavailable = $null
            }
        }
    }
    catch [IO.IOException] {
        $unavailable = $_.Exception.Message
        $gitFailure = $true
    }
    catch [System.ComponentModel.Win32Exception], [Text.DecoderFallbackException], [System.Management.Automation.CommandNotFoundException] {
        $unavailable = 'Local Git could not run or return valid UTF-8 paths.'
        $gitFailure = $true
    }
}

if ($gitFailure) {
    Write-Warning "new-file review failed: $unavailable Running the regular documentation check."
}
elseif ($unavailable) {
    Write-Warning "new-file review skipped: $unavailable Running the regular documentation check."
}
else {
    Write-Host "Reviewing $($added.Count) added Markdown file(s) from Git base to checkout HEAD."
}
$checkerArgs = @('run', '--manifest-path', $manifest, '--offline', '--locked', '--bin', 'check-docs', '--', '--root', $checkout) + $added
Import-Module (Join-Path $PSScriptRoot 'continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'continuity/Artifacts.psm1')
Import-Module (Join-Path $PSScriptRoot 'shared/Bundle.psm1')
$tempEnvironment = @{}
try {
    if (Get-CirnetStorageSelection) {
        $owner = Get-ContinuityRepository (Split-Path -Parent $PSScriptRoot)
        $workspace = Get-CirnetArtifactWorkspace -Repository $owner -Purpose documentation -Create
        $scratch = Resolve-CirnetPath $workspace.directory 'scratch'
        $cargoTarget = Resolve-CirnetPath $workspace.directory 'cargo-target'
        foreach ($path in @($scratch, $cargoTarget)) { Assert-CirnetStoragePath $owner $path }
        $null = [IO.Directory]::CreateDirectory($scratch)
        foreach ($name in @('TEMP','TMP','TMPDIR')) {
            $tempEnvironment[$name] = [Environment]::GetEnvironmentVariable($name)
            [Environment]::SetEnvironmentVariable($name, $scratch)
        }
        $checkerArgs = @('run', '--target-dir', $cargoTarget) +
            $checkerArgs[1..($checkerArgs.Count - 1)]
    }
    & cargo @checkerArgs
    $exitCode = $LASTEXITCODE
}
finally {
    foreach ($name in $tempEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($name, $tempEnvironment[$name] ?? [NullString]::Value)
    }
}
if ($gitFailure -and $exitCode -eq 0) { exit 1 }
exit $exitCode
