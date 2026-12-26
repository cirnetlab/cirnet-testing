#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')

$utf8 = [Text.UTF8Encoding]::new($false, $true)
$pathComparison = if ($IsWindows) { [StringComparison]::OrdinalIgnoreCase } else { [StringComparison]::Ordinal }

# The last retained sealed import and the commit that removed its checked-out files.
$script:contextArchive = @{
    revision = '69c60bd5a80a26fbce793f57924dac48ee642396'
    removal = '68899944af5a3ea6a5b913ffecf6a93946882f2b'
    manifest = 'management/context/migration-manifest.json'
    sha256 = 'f90a61c9882930741c5948176ea977a6bf982e1f5d98fdb092911f58cc4ac334'
}

function Get-ContinuityContextArchive {
    $script:contextArchive.Clone()
}

function Get-ContinuityTextHash([string]$Text) {
    Get-CirnetPayloadHash -Bytes $utf8.GetBytes($Text)
}

function ConvertTo-CanonicalValue($Value) {
    if ($Value -is [Collections.IDictionary]) {
        $keys = [string[]]@($Value.psbase.Keys)
        [Array]::Sort($keys, [StringComparer]::Ordinal)
        $ordered = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
        foreach ($key in $keys) { $ordered[$key] = ConvertTo-CanonicalValue $Value[$key] }
        return $ordered
    }
    if ($Value -is [array]) {
        return ,@(foreach ($element in $Value) { ConvertTo-CanonicalValue $element })
    }
    $Value
}

function Get-ContinuityValueHash($Value) {
    Get-ContinuityTextHash (ConvertTo-Json -InputObject (ConvertTo-CanonicalValue $Value) -Depth 20 -Compress)
}

function Invoke-ContinuityGit {
    param([string]$Root, [string[]]$GitArgs, [int[]]$Allowed = @(0), [string]$StandardInput, [switch]$RawOutput)

    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = (Get-Command git -CommandType Application | Select-Object -First 1).Path
    $info.WorkingDirectory = $Root
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.RedirectStandardInput = $PSBoundParameters.ContainsKey('StandardInput')
    foreach ($name in @('GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE', 'GIT_COMMON_DIR', 'GIT_NAMESPACE',
            'GIT_OBJECT_DIRECTORY', 'GIT_ALTERNATE_OBJECT_DIRECTORIES', 'GIT_CONFIG_PARAMETERS', 'GIT_CONFIG_COUNT',
            'GIT_CONFIG')) {
        [void]$info.Environment.Remove($name)
    }
    $info.Environment['GIT_NO_LAZY_FETCH'] = '1'
    $info.Environment['GIT_ALLOW_PROTOCOL'] = ''
    $info.Environment['GIT_TERMINAL_PROMPT'] = '0'
    $options = @('--no-optional-locks', '--no-replace-objects', '--no-pager', '-c', 'core.fsmonitor=false', '-c', 'core.untrackedCache=false')
    if ($GitArgs[0] -cne 'check-ignore') { $options += '--literal-pathspecs' }
    foreach ($arg in $options + $GitArgs) {
        $info.ArgumentList.Add($arg)
    }
    $inputArgs = @{}
    if ($info.RedirectStandardInput) { $inputArgs.InputBytes = $utf8.GetBytes($StandardInput) }
    $result = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 30 -StdoutLimit 64MB @inputArgs
    if ($result.State -ne 'Finished') { throw "Read-only Git failed ($($GitArgs[0]), $($result.State))." }
    if ($result.ExitCode -notin $Allowed) {
        throw "Read-only Git failed ($($GitArgs[0]), exit $($result.ExitCode))."
    }
    if ($result.StdoutOverflow) { throw "Read-only Git output exceeded the capture limit ($($GitArgs[0]))." }
    if ($RawOutput) { return @{ Bytes = $result.Stdout; Code = $result.ExitCode } }
    $stream = [IO.MemoryStream]::new($result.Stdout)
    $reader = [IO.StreamReader]::new($stream, $utf8)
    try {
        @{ Text = $reader.ReadToEnd(); Code = $result.ExitCode }
    }
    finally { $reader.Dispose() }
}

function Get-GitLine($Result) {
    $Result.Text.TrimEnd([char[]]@(13, 10))
}

function Get-GitRecords($Result) {
    if ($Result.Text -and -not $Result.Text.EndsWith([char]0)) { throw 'Git returned an incomplete record.' }
    $Result.Text.Split([char]0, [StringSplitOptions]::RemoveEmptyEntries)
}

function Get-ContinuityRepository([string]$Path) {
    $root = Resolve-CirnetRoot -Path $Path
    if (-not [IO.Directory]::Exists($root)) { throw 'The selected worktree is unavailable.' }
    $identity = Invoke-ContinuityGit $root @('rev-parse', '--path-format=absolute', '--show-toplevel',
        '--absolute-git-dir', '--git-common-dir', '--git-path', 'index')
    $paths = (Get-GitLine $identity) -split '\r?\n'
    if ($paths.Count -ne 4 -or ($paths | Where-Object { -not [IO.Path]::IsPathFullyQualified($_) })) {
        # Git emits raw paths. A Git administrative path can contain newlines,
        # so use individual controlled reads when the record boundaries are ambiguous.
        $paths = @(
            Get-GitLine (Invoke-ContinuityGit $root @('rev-parse', '--show-toplevel'))
            Get-GitLine (Invoke-ContinuityGit $root @('rev-parse', '--absolute-git-dir'))
            Get-GitLine (Invoke-ContinuityGit $root @('rev-parse', '--path-format=absolute', '--git-common-dir'))
            Get-GitLine (Invoke-ContinuityGit $root @('rev-parse', '--path-format=absolute', '--git-path', 'index'))
        )
    }
    if (-not $root.Equals([IO.Path]::GetFullPath($paths[0]), $pathComparison)) {
        throw 'Repository must select the Git worktree root.'
    }
    @{
        root = $root
        gitDirectory = [IO.Path]::GetFullPath($paths[1])
        commonDirectory = [IO.Path]::GetFullPath($paths[2])
        index = [IO.Path]::GetFullPath($paths[3])
    }
}

function Get-ContinuityHead($Repository) {
    Get-GitLine (Invoke-ContinuityGit $Repository.root @('rev-parse', '--verify', '--quiet', 'HEAD^{commit}') @(0, 1))
}

function Get-ContinuityLocalOrigin($Repository) {
    Get-GitRecords (Invoke-ContinuityGit $Repository.root @('config', '--local', '--no-includes', '--null', '--get-all', 'remote.origin.url') @(0, 1))
}

function Get-CirnetRepositoryId($Repository, [switch]$Optional) {
    $origins = @(Get-ContinuityLocalOrigin $Repository)
    if ($origins.Count -eq 1 -and
        $origins[0] -match '^(?:https://github\.com/|git@github\.com:|ssh://git@github\.com/)cirnetlab/(cirnet-[a-z0-9]+(?:-[a-z0-9]+)*)(?:\.git)?\z') {
        $id = $Matches[1].ToLowerInvariant()
    } else {
        # Explicit opt-in from local Git configuration, never from a tracked file.
        $mode = @(Get-GitRecords (Invoke-ContinuityGit $Repository.root @('config','--local','--no-includes','--null','--get-all','cirnet.storageIdentity') @(0,1)))
        if ($mode.Count -eq 1 -and $mode[0] -ceq 'origin-v1') {
            if ($origins.Count -ne 1 -or
                $origins[0] -cnotmatch '^https://[a-zA-Z0-9.-]+(?::[0-9]{1,5})?/(?:[a-zA-Z0-9_-][a-zA-Z0-9_.-]*/)+[a-zA-Z0-9_-][a-zA-Z0-9_.-]*\z') {
                throw 'An opted-in Storage repository requires one HTTPS origin without credentials, query or fragment.'
            }
            return 'repo-' + (Get-ContinuityTextHash $origins[0])
        }
        if ($Optional) { return }
        throw 'Storage requires one canonical CIRNETLAB GitHub origin or an explicit local cirnet.storageIdentity binding.'
    }
    if ($id -ceq 'cirnet-shared-repository' -or $id.Length -gt 100) { throw 'Reserved or unsupported CIRNET repository identity.' }
    if ($id -ceq 'cirnet-rules' -or $id -ceq 'cirnet-testing') { return 'cirnet-devkit' }
    $id
}

function Assert-CirnetStoragePath($Repository, [string]$Path) {
    Assert-ContinuityDestination $Repository $Path -Directory
    for ($ancestor = $Path; $ancestor; $ancestor = [IO.Path]::GetDirectoryName($ancestor)) {
        if ((Get-ContinuityAttributes (Join-Path $ancestor '.git')) -or
            ((Get-ContinuityAttributes (Join-Path $ancestor 'HEAD')) -and
             (Get-ContinuityAttributes (Join-Path $ancestor 'objects')))) {
            throw 'Centralized CIRNET storage must be outside Git checkouts and administrative directories.'
        }
    }
    if ([IO.File]::Exists($Path)) { throw 'The selected CIRNET storage path is not a directory.' }
}

function Get-CirnetStorageConfigPath {
    $folder = if ($IsWindows -and $env:LOCALAPPDATA) { $env:LOCALAPPDATA }
        else { [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData) }
    if (!$folder) { $folder = Join-Path ([Environment]::GetFolderPath([Environment+SpecialFolder]::UserProfile)) '.local/share' }
    Resolve-CirnetPath $folder 'CIRNET/storage.json'
}

function Get-CirnetStorageDiscoveryPath([string]$Root) {
    $profileDirectory = Split-Path -Parent (Get-CirnetStorageConfigPath)
    $identity = Get-ContinuityTextHash $Root
    Resolve-CirnetPath $profileDirectory "storage-discovery/$identity.json"
}

function Get-CirnetDashboardPaths($Repository, $Configuration) {
    $root = if ($Configuration) { $Configuration.root } else {
        $profileHome = Split-Path -Parent (Split-Path -Parent (Get-CirnetStorageConfigPath))
        Resolve-CirnetPath $profileHome 'CIRNET_STORAGE'
    }
    $directory = Resolve-CirnetPath $root '.cirnet/storage-archives/cirnet-devkit/dashboard'
    Assert-CirnetStoragePath $Repository $directory
    @{
        root = $root
        directory = $directory
        storage = Resolve-CirnetPath $directory 'storage.json'
        settings = Resolve-CirnetPath $directory 'dashboard.ini'
        previousSettings = @(foreach ($name in 'cirnet-testing','cirnet-rules') {
            Join-Path $root ".cirnet/storage-archives/$name/dashboard/dashboard.ini"
        })
    }
}

function Get-CirnetDashboardWorktreeKey($Repository) {
    $path = if ($IsWindows) { $Repository.root.ToUpperInvariant() } else { $Repository.root }
    Get-ContinuityTextHash $path
}

function Resolve-CirnetStorageBase($Repository, [string]$Path) {
    if (!$Path -or ($IsWindows -and $Path -match '^[\\/]{2}')) {
        throw 'CIRNET storage requires an existing absolute local directory.'
    }
    $root = Resolve-CirnetRoot $Path
    if (![IO.Directory]::Exists($root)) { throw 'The configured CIRNET storage root is unavailable.' }
    Assert-CirnetStoragePath $Repository $root
    $root
}

function Get-CirnetStorageSelection {
    foreach ($name in @('CIRNET_STORAGE', 'CIRNET_LOCAL_STORAGE_ROOT')) {
        $value = [Environment]::GetEnvironmentVariable($name)
        if ($null -ne $value) { return @{ root = $value; source = $name } }
    }
    $path = Get-CirnetStorageConfigPath
    $attributes = Get-ContinuityAttributes $path
    if ($null -eq $attributes) { return }
    if ($attributes -band [IO.FileAttributes]::Directory) { throw 'The CIRNET storage profile is not a regular file.' }
    if ([IO.FileInfo]::new($path).Length -gt 16384) { throw 'The CIRNET storage profile exceeds its size limit.' }
    $config = $null
    try {
        $config = [Text.Json.JsonDocument]::Parse([IO.File]::ReadAllText($path, $utf8))
        $object = $config.RootElement
        if (@($object.EnumerateObject()).Count -ne 2 -or $object.GetProperty('schemaVersion').GetInt32() -ne 1) {
            throw 'Invalid CIRNET storage profile.'
        }
        $root = $object.GetProperty('root').GetString()
        if (!$root -or ![IO.Path]::IsPathFullyQualified($root) -or ($IsWindows -and $root -match '^[\\/]{2}')) {
            throw 'Invalid CIRNET storage profile.'
        }
        @{ root = $root; source = 'profile' }
    }
    catch { throw 'Invalid CIRNET storage profile.' }
    finally { if ($config) { $config.Dispose() } }
}

function Get-CirnetStorageConfiguration($Repository) {
    $selection = Get-CirnetStorageSelection
    if (!$selection) { return }
    $selection.root = Resolve-CirnetStorageBase $Repository $selection.root
    $selection
}

function Get-CirnetStorageNamespace($Repository, $Configuration,
    [ValidateSet('checkpoints', 'artifacts', 'shared')][string]$Kind) {
    $id = Get-CirnetRepositoryId $Repository
    $parent = if ($Kind -eq 'artifacts') { '.cirnet-build-output' } else { '.cirnet/tasks' }
    if ($Kind -eq 'shared') { $id = 'cirnet-shared-repository' }
    # Reuse an existing namespace from the historical Rules and Testing identities.
    $candidates = if ($id -ceq 'cirnet-devkit') { @('cirnet-devkit', 'cirnet-testing', 'cirnet-rules') } else { @($id) }
    $existing = @($candidates | ForEach-Object { Resolve-CirnetPath $Configuration.root "$parent/$_" } |
        Where-Object { $null -ne (Get-ContinuityAttributes $_) })
    if ($existing.Count -gt 1) {
        throw "Conflicting CIRNET repository namespaces under $parent."
    }
    $destination = if ($existing.Count -eq 1) { $existing[0] } else { Resolve-CirnetPath $Configuration.root "$parent/$id" }
    Assert-CirnetStoragePath $Repository $destination
    $destination
}

function Get-ContinuityLocalStorage($Repository, [ValidateSet('checkpoints', 'artifacts', 'shared')][string]$Kind) {
    $config = Get-CirnetStorageConfiguration $Repository
    if ($config) { Get-CirnetStorageNamespace $Repository $config $Kind }
}

function Get-ContinuityIndexEntries([string]$Root) {
    Invoke-ContinuityGit $Root @('ls-files', '--stage', '-z', '--')
}

function Test-ContinuityWorktree($Repository, $RecordedGit) {
    $Repository.root -ceq $RecordedGit.worktree -and $Repository.gitDirectory -ceq $RecordedGit.gitDirectory -and
        $Repository.commonDirectory -ceq $RecordedGit.repository
}

function Test-ContinuityReferenceConflict($Repository, [string[]]$Paths) {
    if (-not $Paths.Count) { return $false }
    $unmerged = Invoke-ContinuityGit $Repository.root (@('ls-files', '--unmerged', '-z', '--') + $Paths)
    return $unmerged.Text.Length -gt 0
}

function Test-ContinuityInside([string]$Root, [string]$Path) {
    $prefix = [IO.Path]::TrimEndingDirectorySeparator($Root) + [IO.Path]::DirectorySeparatorChar
    $Path.Equals($Root, $pathComparison) -or $Path.StartsWith($prefix, $pathComparison)
}

function Assert-ContinuityDestination($Repository, [string]$Path, [switch]$Directory, [switch]$OwningWorktree) {
    if ($Path -match '(?i)(?:^|[\\/])\.git(?:[\\/]|$)' -or
        (Test-ContinuityInside $Repository.gitDirectory $Path) -or
        (Test-ContinuityInside $Repository.commonDirectory $Path)) {
        throw 'CheckpointRoot and export destinations must be outside Git administrative storage.'
    }

    # External storage can be in another checkout only when that checkout ignores it.
    $parent = [IO.Path]::GetDirectoryName($Path)
    while ($parent) {
        if ([IO.File]::Exists((Join-Path $parent '.git')) -or [IO.Directory]::Exists((Join-Path $parent '.git'))) {
            if ($OwningWorktree -and !$parent.Equals($Repository.root, $pathComparison)) {
                throw 'Claim output must stay in the owning worktree.'
            }
            $relative = [IO.Path]::GetRelativePath($parent, $Path).Replace([IO.Path]::DirectorySeparatorChar, '/')
            if ($Directory) { $relative += '/' }
            $tracked = Invoke-ContinuityGit $parent @('ls-files', '--cached', '-z', '--', $relative)
            $ignored = Invoke-ContinuityGit $parent @('check-ignore', '--no-index', '--quiet', '--', "./$relative") @(0, 1)
            if ($tracked.Text -or $ignored.Code -ne 0) {
                throw 'CheckpointRoot and export destinations inside a worktree must be Git-ignored and untracked.'
            }
            return
        }
        $parent = [IO.Path]::GetDirectoryName($parent)
    }
    if (Test-ContinuityInside $Repository.root $Path) { throw 'CheckpointRoot must be below the worktree root.' }
}

function Get-ContinuityAttributes([string]$Path) {
    try { [IO.File]::GetAttributes($Path) }
    catch [IO.FileNotFoundException], [IO.DirectoryNotFoundException] { $null }
}

function Resolve-ContinuityFile([string]$Root, [string]$Relative, [switch]$AllowLeafLink) {
    $parts = $Relative.Split('/')
    $path = $Root
    for ($i = 0; $i -lt $parts.Count; $i++) {
        $part = $parts[$i]
        if ($part -in @('', '.', '..', '.git') -or $part.IndexOfAny([IO.Path]::GetInvalidFileNameChars()) -ge 0 -or
            ($IsWindows -and $part -match '[ .]\z|^(?i:CON|PRN|AUX|NUL|CONIN\$|CONOUT\$|COM[1-9¹²³]|LPT[1-9¹²³])(?:\.|$)')) {
            throw 'An unsupported repository-relative path was encountered.'
        }
        $path = [IO.Path]::Combine($path, $part)
        if ($AllowLeafLink -and $i -eq $parts.Count - 1) { break }
        if ((Get-ContinuityAttributes $path) -band [IO.FileAttributes]::ReparsePoint) {
            throw 'A repository-relative path traverses a link or reparse point.'
        }
    }
    $path
}

function Get-ContinuityFileDigest([string]$Path) {
    $attributes = Get-ContinuityAttributes $Path
    if ($null -eq $attributes) { throw 'A required file is missing or inaccessible.' }
    if ($attributes -band ([IO.FileAttributes]::Directory -bor [IO.FileAttributes]::ReparsePoint)) {
        throw 'A required file must be regular and cannot be a link.'
    }
    Get-CirnetHash -Path $Path
}

function Get-ContinuityGitMetadataHash($Repository) {
    # Record local Git administration by hash, without exporting config or ref names.
    $metadata = [ordered]@{}
    foreach ($location in @(
        @{ Root = $Repository.commonDirectory; Prefix = 'common'; Names = @('config', 'info/exclude', 'info/attributes', 'packed-refs') }
        @{ Root = $Repository.gitDirectory; Prefix = 'worktree'; Names = @('HEAD', 'config.worktree') }
    )) {
        $directory = Resolve-CirnetRoot $location.Root
        foreach ($name in $location.Names) {
            $path = Resolve-ContinuityFile $directory $name
            $key = "$($location.Prefix)/$name"
            if ($null -eq (Get-ContinuityAttributes $path)) {
                $metadata[$key] = 'absent'
                continue
            }
            $file = [IO.FileInfo]::new($path)
            if (-not $file.Exists -or $file.LinkType -eq 'HardLink' -or $file.Length -gt 1MB) {
                throw 'An audited Git metadata file is unsafe or exceeds the size limit.'
            }
            $metadata[$key] = Get-ContinuityFileDigest $path
        }
    }
    $refs = Invoke-ContinuityGit $Repository.root @('for-each-ref', '--sort=refname', '--format=%(refname)%00%(objectname)%00%(symref)')
    if ($utf8.GetByteCount($refs.Text) -gt 1MB) { throw 'The audited Git ref inventory exceeds the size limit.' }
    $metadata.refs = Get-ContinuityTextHash $refs.Text
    Get-ContinuityValueHash $metadata
}

function Assert-NoGitFilters([string]$Root, [string[]]$Tracked, [string[]]$Untracked) {
    $keys = @(Get-GitRecords (Invoke-ContinuityGit $Root @('config', '--null', '--name-only', '--get-regexp', '^filter\..*\.(clean|process)$') @(0, 1)))
    if ($keys.Count -eq 0 -or ($Tracked.Count + $Untracked.Count) -eq 0) { return }
    $filters = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($key in $keys) {
        [void]$filters.Add($key.Substring(7, $key.LastIndexOf('.') - 7))
    }
    $paths = ($Tracked + $Untracked) -join [char]0
    # Empty fields would affect the path/attribute/value grouping.
    $attributes = @(Get-GitRecords (Invoke-ContinuityGit -Root $Root -GitArgs @('check-attr', '-z', '--stdin', 'filter') -StandardInput ($paths + [char]0)))
    if ($attributes.Count % 3 -ne 0) { throw 'Git returned incomplete attributes.' }
    for ($i = 2; $i -lt $attributes.Count; $i += 3) {
        if ($filters.Contains($attributes[$i])) {
            throw 'A worktree path uses an external Git filter. Git status cannot be collected without running that filter.'
        }
    }
}

function Get-WorktreeDigest([string]$Root, [string]$Relative) {
    $path = Resolve-ContinuityFile $Root $Relative -AllowLeafLink
    $attributes = Get-ContinuityAttributes $path
    if ($null -eq $attributes) { return 'absent' }
    if ($attributes -band [IO.FileAttributes]::ReparsePoint) {
        $target = [IO.FileInfo]::new($path).LinkTarget
        if ($null -eq $target) { throw 'An unsupported reparse point was encountered in the worktree.' }
        return 'link:' + (Get-ContinuityTextHash $target)
    }
    # A deleted indexed file may have been replaced by a directory with new files.
    if ($attributes -band [IO.FileAttributes]::Directory) { return 'directory' }
    'file:' + (Get-ContinuityFileDigest $path)
}

function Read-GitSnapshot($Repository, [switch]$IncludeIgnored) {
    $root = $Repository.root
    # Capture both values in one process for a normal, attached worktree.
    # Preserve Git's handling of detached, ambiguous and unborn HEADs.
    $identity = Invoke-ContinuityGit $root @('rev-parse', 'HEAD^{commit}', '--symbolic-full-name', 'HEAD') @(0, 128)
    if ($identity.Code -eq 0 -and $identity.Text -cmatch '\A([a-f0-9]{40}|[a-f0-9]{64})\r?\n(refs/heads/[^\r\n]+)\r?\n\z') {
        $head = $Matches[1]
        $branch = $Matches[2]
    } else {
        $head = Get-ContinuityHead $Repository
        $branch = Get-GitLine (Invoke-ContinuityGit $root @('symbolic-ref', '--quiet', 'HEAD') @(0, 1))
    }
    $indexHash = if ([IO.File]::Exists($Repository.index)) { Get-ContinuityFileDigest $Repository.index } else { '' }
    # Tags distinguish untracked paths (including tabs and newlines) from stage records.
    # Strip the tags before hashing to preserve the original sealed index representation.
    $inventory = Invoke-ContinuityGit $root @('ls-files', '-t', '--stage', '--others', '--exclude-standard', '-z', '--')
    $entries = [Text.StringBuilder]::new()
    $other = [Collections.Generic.List[string]]::new()
    $unmerged = [Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
    $tracked = @(
        foreach ($record in (Get-GitRecords $inventory)) {
            if ($record.StartsWith('? ')) { $other.Add($record.Substring(2)); continue }
            if ($record.Length -lt 3 -or $record[1] -ne ' ') { throw 'Git returned an invalid inventory tag.' }
            $entry = $record.Substring(2)
            [void]$entries.Append($entry).Append([char]0)
            $tab = $entry.IndexOf([char]9)
            if ($tab -lt 0) { throw 'Git returned an invalid index entry.' }
            if ($entry.StartsWith('160000 ')) { throw 'Gitlink state needs a separate submodule-aware check.' }
            $relative = $entry.Substring($tab + 1)
            if ($entry.Substring(0, $tab) -match ' [123]$') { [void]$unmerged.Add($relative) }
            $relative
        }
    )
    $untracked = $other.ToArray()
    $untrackedPaths = [Collections.Generic.HashSet[string]]::new([string[]]$untracked, [StringComparer]::Ordinal)
    Assert-NoGitFilters $root $tracked $untracked
    $status = @(Get-GitRecords (Invoke-ContinuityGit $root @('status', '--porcelain=v1', '-z', '--untracked-files=all', '--no-renames', '--ignore-submodules=all')))
    $paths = [Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
    foreach ($path in $tracked + $untracked) { [void]$paths.Add($path) }
    $staged = [Collections.Generic.List[string]]::new()
    $unstaged = [Collections.Generic.List[string]]::new()
    foreach ($entry in $status) {
        if ($entry.Length -lt 4 -or $entry[2] -cne ' ') { throw 'Git returned an invalid status entry.' }
        $path = $entry.Substring(3)
        if ($entry.StartsWith('?? ')) {
            if (-not $untrackedPaths.Contains($path)) { throw 'Worktree inventory changed during Git capture.' }
            continue
        }
        [void]$paths.Add($path)
        if ($entry[0] -cne ' ') { $staged.Add($path) }
        if ($entry[1] -cne ' ') { $unstaged.Add($path) }
    }
    $files = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
    foreach ($path in $paths) { $files.Add($path, (Get-WorktreeDigest $root $path)) }
    if ($IncludeIgnored) {
        $ignored = @(Get-GitRecords (Invoke-ContinuityGit $root @('ls-files', '--others', '--ignored', '--exclude-standard', '-z', '--')))
        if ($ignored.Count -gt 1024) { throw 'Ignored file inventory exceeds the audit limit.' }
        $remaining = 32MB
        foreach ($path in $ignored) {
            $file = [IO.FileInfo]::new((Resolve-ContinuityFile $root $path))
            if (-not $file.Exists -or $file.LinkType -or $file.Length -gt $remaining) {
                throw 'An ignored file is unsafe or exceeds the audit content budget.'
            }
            $remaining -= $file.Length
            $files.Add($path, (Get-WorktreeDigest $root $path))
        }
    }
    $snapshot = [ordered]@{
        worktree = $root
        gitDirectory = $Repository.gitDirectory
        repository = $Repository.commonDirectory
        branch = $branch
        head = $head
        indexSha256 = $indexHash
        entriesSha256 = Get-ContinuityTextHash $entries.ToString()
        staged = $staged.ToArray()
        unstaged = $unstaged.ToArray()
        untracked = $untracked
        files = $files
    }
    # Keep conflict-free fingerprints compatible with existing checkpoints.
    if ($unmerged.Count) { $snapshot.unmerged = @($unmerged) }
    if ($IncludeIgnored) { $snapshot.gitMetadataSha256 = Get-ContinuityGitMetadataHash $Repository }
    $snapshot
}

function Get-ContinuityGitFingerprint($Snapshot) {
    Get-ContinuityValueHash $Snapshot
}

function Get-ContinuityGitSnapshot($Repository, [switch]$IncludeIgnored) {
    $first = Read-GitSnapshot $Repository -IncludeIgnored:$IncludeIgnored
    $second = Read-GitSnapshot $Repository -IncludeIgnored:$IncludeIgnored
    # Both captures have deterministic field and path order and independently hash all relevant bytes.
    # Compare the complete representations. Persisted fingerprints still use canonical hashes.
    $firstJson = ConvertTo-Json -InputObject $first -Depth 20 -Compress
    $secondJson = ConvertTo-Json -InputObject $second -Depth 20 -Compress
    if (-not [string]::Equals($firstJson, $secondJson, [StringComparison]::Ordinal)) {
        throw 'Git or worktree state changed during capture. Retry after it is stable.'
    }
    $second
}

function Compare-ContinuityGit($Saved, $Current) {
    $fields = @(
        foreach ($field in @('worktree', 'gitDirectory', 'repository', 'branch', 'head', 'indexSha256', 'entriesSha256', 'gitMetadataSha256')) {
            if ($Saved[$field] -cne $Current[$field]) { $field }
        }
    )
    $files = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
    foreach ($path in $Saved.files.psbase.Keys) {
        if (-not $Current.files.Contains($path)) { $files.Add($path, 'removed') }
        elseif ($Saved.files[$path] -cne $Current.files[$path]) { $files.Add($path, 'modified') }
    }
    foreach ($path in $Current.files.psbase.Keys) {
        if (-not $Saved.files.Contains($path)) { $files.Add($path, 'added') }
    }
    @{
        Matches = (Get-ContinuityGitFingerprint $Saved) -ceq (Get-ContinuityGitFingerprint $Current)
        Changes = @{ Fields = $fields; Files = $files }
        Recorded = $Saved
        Current = $Current
    }
}

Export-ModuleMember -Function Get-ContinuityRepository, Get-ContinuityHead, Get-ContinuityLocalOrigin, Get-ContinuityLocalStorage,
    Get-CirnetRepositoryId, Get-CirnetStorageConfigPath, Get-CirnetStorageDiscoveryPath, Resolve-CirnetStorageBase, Get-CirnetStorageSelection, Get-CirnetStorageConfiguration,
    Get-CirnetDashboardPaths, Get-CirnetDashboardWorktreeKey,
    Get-CirnetStorageNamespace, Assert-CirnetStoragePath, Get-ContinuityValueHash, Test-ContinuityWorktree,
    Test-ContinuityReferenceConflict, Get-ContinuityIndexEntries, Get-ContinuityTextHash,
    Assert-ContinuityDestination, Test-ContinuityInside, Resolve-ContinuityFile, Get-ContinuityFileDigest,
    Get-ContinuityGitFingerprint, Get-ContinuityGitSnapshot, Get-ContinuityGitMetadataHash, Compare-ContinuityGit,
    Invoke-ContinuityGit, Get-GitRecords, Assert-NoGitFilters, Get-ContinuityContextArchive
