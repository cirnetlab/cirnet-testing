#requires -Version 7.0
[CmdletBinding(SupportsShouldProcess, DefaultParameterSetName = 'Package')]
param(
    [string]$Source = (Split-Path -Parent $PSScriptRoot),
    [Parameter(Mandatory, ParameterSetName = 'Package')][string]$Output,
    [Parameter(ParameterSetName = 'Package')][string]$Revision,
    [Parameter(ParameterSetName = 'Package')][ValidatePattern('^[a-z0-9][a-z0-9-]{0,63}\z')][string]$KnowledgeProfile = 'default',
    [Parameter(ParameterSetName = 'Package')][switch]$AllowDirty,
    [Parameter(ParameterSetName = 'Package')][switch]$Apply,
    [Parameter(ParameterSetName = 'Package')][string]$Components,
    [Parameter(ParameterSetName = 'Package')][string]$ComponentsSha256,
    [Parameter(Mandatory, ParameterSetName = 'Verify')][switch]$Verify,
    [Parameter(ParameterSetName = 'Verify')][switch]$Operational,
    [Parameter(ParameterSetName = 'Verify')][string]$ManifestSha256
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'shared/Bundle.psm1') -Force
Import-Module (Join-Path $PSScriptRoot 'shared/KnowledgeProfile.psm1')

if ($Operational -or $Components) { Import-Module (Join-Path $PSScriptRoot 'distribution/OperationalPackage.psm1') }
if ($Verify) {
    if ($Operational) { return Read-CirnetOperationalPackage -Source $Source -ManifestSha256 $ManifestSha256 }
    if ($ManifestSha256) { throw '-ManifestSha256 requires -Verify -Operational.' }
    return Read-CirnetBundle -Source $Source
}
if ([bool]$Components -ne [bool]$ComponentsSha256) { throw '-Components and -ComponentsSha256 must be used together.' }
if ($Components -and (!$IsWindows -or [Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64')) {
    throw 'Operational packaging currently requires Windows x64.'
}

Import-Module (Join-Path $PSScriptRoot 'shared/ControlledProcess.psm1')

function Invoke-SourceGit([string[]]$GitArgs, [switch]$NullTerminated) {
    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = (Get-Command git -CommandType Application | Select-Object -First 1).Path
    $info.WorkingDirectory = $root
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    # Older Git releases do not recognize --no-lazy-fetch. Deny transports on
    # every version and opt out of lazy fetching where Git supports it.
    $info.Environment['GIT_NO_LAZY_FETCH'] = '1'
    $info.Environment['GIT_ALLOW_PROTOCOL'] = ''
    $info.Environment['GIT_TERMINAL_PROMPT'] = '0'
    foreach ($arg in @('--no-optional-locks', '--no-replace-objects', '-c', 'core.fsmonitor=false',
            '-c', 'core.quotepath=false') + $GitArgs) {
        $info.ArgumentList.Add($arg)
    }
    $result = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 30 -StdoutLimit 64MB
    if ($result.State -ne 'Finished') {
        throw "Git could not read the package source ($($GitArgs[0]), $($result.State))."
    }
    if ($result.ExitCode -ne 0) {
        throw "Git could not read the package source ($($GitArgs[0]), exit $($result.ExitCode))."
    }
    if ($result.StdoutOverflow) { throw "Git package source output exceeded the capture limit ($($GitArgs[0]))." }
    $stream = [IO.MemoryStream]::new($result.Stdout)
    $text = [IO.StreamReader]::new($stream, [Text.UTF8Encoding]::new($false, $true))
    try {
        if ($NullTerminated) {
            $records = $text.ReadToEnd()
            if (!$records.EndsWith([char]0)) { throw 'Incomplete Git source inventory.' }
            return $records.Split([char]0, [StringSplitOptions]::RemoveEmptyEntries)
        }
        while ($null -ne ($line = $text.ReadLine())) { $line }
    }
    finally { $text.Dispose() }
}

function Get-ReleaseBlobId([byte[]]$Bytes) {
    $header = [Text.Encoding]::ASCII.GetBytes("blob $($Bytes.Length)`0")
    $sha = [Security.Cryptography.IncrementalHash]::CreateHash([Security.Cryptography.HashAlgorithmName]::SHA1)
    try {
        $sha.AppendData($header)
        $sha.AppendData($Bytes)
        return [BitConverter]::ToString($sha.GetHashAndReset()).Replace('-', '').ToLowerInvariant()
    }
    finally { $sha.Dispose() }
}

function Write-ZipEntry($Zip, [string]$Path, [byte[]]$Bytes) {
    $stream = $Zip.CreateEntry($Path).Open()
    try { $stream.Write($Bytes, 0, $Bytes.Length) }
    finally { $stream.Dispose() }
}

if (-not $AllowDirty -and -not $Revision) { throw 'A release package requires an explicit -Revision (commit or tag). Use -AllowDirty for development.' }
$root = Resolve-CirnetRoot -Path $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Source)
if (-not [IO.Directory]::Exists($root)) { throw "Package source directory '$root' is missing." }
$gitRoot = Resolve-CirnetRoot -Path (Invoke-SourceGit @('rev-parse', '--show-toplevel'))
if ($root -cne $gitRoot) { throw "Package source must be the Git worktree root '$gitRoot'." }
$head = Invoke-SourceGit @('rev-parse', '--verify', 'HEAD^{commit}')
if ($head -cnotmatch '^[0-9a-f]{40}\z') { throw 'Bundle format 1 requires a SHA-1 Git revision.' }
if ($Revision) {
    $selector = $Revision
    try {
        if ($selector -notmatch '^[0-9a-f]{40}\z') {
            if ($selector -cnotmatch '^refs/tags/') { $selector = "refs/tags/$selector" }
            Invoke-SourceGit @('check-ref-format', $selector) | Out-Null
        }
        $selected = Invoke-SourceGit @('rev-parse', '--verify', '--quiet', '--end-of-options', "$selector^{commit}")
    }
    catch { throw 'Selected -Revision is not a locally available Git commit or tag.' }
    if ($head -cne $selected) { throw 'Selected -Revision does not match the source HEAD.' }
}
$statusArgs = @('status', '--porcelain=v1', '--untracked-files=all', '--ignore-submodules=none')
$dirty = [bool](Invoke-SourceGit $statusArgs)
if ($dirty -and -not $AllowDirty) { throw 'Release packaging requires a clean source worktree. Use -AllowDirty for development.' }

$versionPath = Resolve-CirnetPath -Root $root -Relative 'VERSION'
$versionBytes = [IO.File]::ReadAllBytes($versionPath)
$versionLine = [Text.Encoding]::UTF8.GetString($versionBytes)
if (-not $versionLine.EndsWith("`n")) { throw 'VERSION must have one toolkit version line ending in LF.' }
$version = $versionLine.Substring(0, $versionLine.Length - 1)
if (-not (Test-CirnetVersion -Version $version)) { throw 'VERSION must have one MAJOR.MINOR.PATCH line ending in LF.' }
$profilePath = "profiles/$KnowledgeProfile/knowledge.tsv"
$profileBytes = [IO.File]::ReadAllBytes((Resolve-CirnetPath $root $profilePath))
$profile = ConvertFrom-CirnetKnowledgeProfile ([Text.UTF8Encoding]::new($false, $true).GetString($profileBytes))
$skillRoot = "$($profile.languages.en)/$($profile.kinds.skills)"
$payload = Get-CirnetPayload -Root $root -SkillRoot $skillRoot
foreach ($name in $profile.defaultSkills) {
    if (!$payload.ContainsKey("skills/$name/SKILL.md")) { throw "Default skill '$name' is absent from the selected profile." }
}
$paths = [string[]]@($payload.Keys)
[Array]::Sort($paths, [StringComparer]::Ordinal)

# Use one pinned tree for dependency selection and every clean checkout blob check.
if (!$dirty -or $Components) {
    $blobs = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::Ordinal)
    foreach ($entry in Invoke-SourceGit @('ls-tree','-r','-z',$head) -NullTerminated) {
        if ($entry -cnotmatch '\A([0-9]{6}) (?:blob|commit) ([0-9a-f]{40})\t([\s\S]+)\z') {
            throw 'Invalid Git source inventory.'
        }
        $path = $Matches[3]
        if ($Matches[1] -cnotin @('100644','100755')) {
            if ($path.StartsWith("$skillRoot/", [StringComparison]::Ordinal) -or
                ($Components -and (Test-CirnetOperationalPath $path))) { throw "Unsafe package source '$path'." }
            continue
        }
        $blobs.Add($path, $Matches[2])
    }
}
if (-not $dirty) {
    $gitSkills = @($blobs.Keys | Where-Object { $_.StartsWith("$skillRoot/", [StringComparison]::Ordinal) } |
        ForEach-Object { $_.Substring($skillRoot.Length+1) } |
        Where-Object { $_ -cmatch '^[^/]+/SKILL\.md\z' } | ForEach-Object { $_.Split('/')[0] })
    $packagedSkills = @($paths | ForEach-Object {
        if ($_ -cmatch '^skills/([^/]+)/SKILL\.md\z') { $Matches[1] }
    })
    if ($gitSkills.Count -ne $packagedSkills.Count -or @($gitSkills | Where-Object { $_ -cnotin $packagedSkills }).Count -gt 0) {
        throw 'The checkout skills differ from the selected Git revision.'
    }
    $tracked = @{ VERSION = $versionBytes; $profilePath = $profileBytes }
    foreach ($path in $paths) {
        $tracked[(Get-CirnetPayloadSourcePath $path $skillRoot)] = $payload[$path]
    }
    foreach ($relative in $tracked.Keys) {
        $expected = $blobs[$relative]
        if ($expected -cne (Get-ReleaseBlobId $tracked[$relative])) {
            throw "Checkout bytes differ from the selected Git revision at '$relative'."
        }
    }
}
if ($head -cne (Invoke-SourceGit @('rev-parse', '--verify', 'HEAD^{commit}')) -or
    $dirty -ne [bool](Invoke-SourceGit $statusArgs)) {
    throw 'The package source changed during selection. Run packaging again once it is stable.'
}

$records = @(
    foreach ($path in $paths) {
        [ordered]@{ path = $path; sha256 = Get-CirnetPayloadHash -Bytes $payload[$path] }
    }
)
$profileHash = Get-CirnetPayloadHash -Bytes $profileBytes
$manifest = [ordered]@{ format = 3; profile = $KnowledgeProfile; profileSha256 = $profileHash; version = $version; revision = $head; dirty = $dirty
    defaultSkills = @($profile.defaultSkills); files = $records }
$suffixedRevision = $head.Substring(0, 12)
if ($dirty) { $suffixedRevision += '-dirty' }
$outputRoot = Resolve-CirnetRoot -Path $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$manifestHash = $null
$name = "cirnet-devkit-$version-$suffixedRevision-$KnowledgeProfile-$($profileHash.Substring(0,16))"
if ($Components) {
    $sourcePaths = @(Get-CirnetOperationalSourcePaths -TrackedPaths @($blobs.Keys))
    if ($profilePath -cnotin $sourcePaths) { $sourcePaths += $profilePath }
    $payload = Get-CirnetOperationalPayload -Root $root -Components $Components -ComponentsSha256 $ComponentsSha256 `
        -SourcePaths $sourcePaths -ToolkitPayload $payload -ToolkitManifest $manifest
    if (-not $dirty) {
        foreach ($relative in $sourcePaths) {
            $expected = $blobs[$relative]
            if ($expected -cne (Get-ReleaseBlobId $payload[$relative])) { throw "Checkout bytes differ at '$relative'." }
        }
        $launcher = $blobs['scripts/distribution/Start-Dashboard.ps1']
        if ($launcher -cne (Get-ReleaseBlobId $payload['Start-Dashboard.ps1'])) { throw 'Checkout launcher bytes differ.' }
    }
    if ($head -cne (Invoke-SourceGit @('rev-parse', '--verify', 'HEAD^{commit}')) -or
        $dirty -ne [bool](Invoke-SourceGit $statusArgs)) { throw 'The operational source changed during collection.' }
    $paths = [string[]]@($payload.Keys)
    [Array]::Sort($paths, [StringComparer]::Ordinal)
    $manifestHash = Get-CirnetPayloadHash -Bytes $payload['operational.json']
    $name += "-operational-windows-x64-$($manifestHash.Substring(0, 12))"
}
$archive = Resolve-CirnetPath -Root $outputRoot -Relative "$name.zip"
$report = [pscustomobject]@{ Archive = $archive; Version = $version; Revision = $head; Dirty = $dirty; Applied = $false }
if ($Components) { $report | Add-Member -NotePropertyName ManifestSha256 -NotePropertyValue $manifestHash }
Write-Host "Package destination: $archive"
if (-not $Apply -or -not $PSCmdlet.ShouldProcess($archive, 'Create local bundle')) { return $report }
if (Test-Path -LiteralPath $archive) { throw "Package destination already exists: '$archive'." }

[void][IO.Directory]::CreateDirectory($outputRoot)
$staging = Join-Path $outputRoot ('.cirnet-package-' + [guid]::NewGuid().ToString('N') + '.tmp')
$handle = [IO.File]::Open($staging, [IO.FileMode]::CreateNew, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
try {
    try {
        $zip = [IO.Compression.ZipArchive]::new($handle, [IO.Compression.ZipArchiveMode]::Create, $true, [Text.Encoding]::UTF8)
        try {
            foreach ($path in $paths) { Write-ZipEntry $zip $path $payload[$path] }
            if (!$Components) {
                $manifestBytes = [Text.Encoding]::UTF8.GetBytes(($manifest | ConvertTo-Json -Depth 5) + "`n")
                Write-ZipEntry $zip 'bundle.json' $manifestBytes
            }
        }
        finally { $zip.Dispose() }
    }
    finally { $handle.Dispose() }
    [IO.File]::Move($staging, $archive)
}
finally { [IO.File]::Delete($staging) }
$report.Applied = $true
return $report
