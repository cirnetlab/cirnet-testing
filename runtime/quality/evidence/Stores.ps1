function Get-VerificationStorage([string]$Root, $Repository, [string[]]$RelatedRepository,
    [switch]$Build, [switch]$Create) {
    if ($Build) {
        $requested = if ($Root) { Resolve-CirnetRoot $Root }
        $session = if ($requested) {
            if ((Split-Path -Leaf $requested) -cne 'v1' -or
                (Split-Path -Leaf (Split-Path -Parent $requested)) -cne 'verification') {
                throw 'Verification output must use verification/v1 within the resolved artifact session.'
            }
            Split-Path -Parent (Split-Path -Parent $requested)
        }
        $workspace = Get-CirnetArtifactWorkspace -Repository $Repository -RelatedRepository $RelatedRepository `
            -Purpose verification -Session $session -Create:$Create
        $managed = Resolve-CirnetPath $workspace.directory 'verification/v1'
        Assert-CirnetStoragePath $Repository $managed
        return $managed
    }
    if (!$Root) {
        $base = [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData)
        if (!$base) { $base = Join-Path ([Environment]::GetFolderPath([Environment+SpecialFolder]::UserProfile)) '.local/share' }
        if ([IO.Directory]::Exists($base)) { $base = (Get-Item -LiteralPath $base).FullName }
        $Root = Join-Path $base 'CIRNET/verification/v1'
    }
    $storage = Resolve-CirnetRoot -Path $Root
    if ($IsWindows -and $storage -match '^[\\/]{2}') { throw 'Verification storage must be local.' }
    for ($parent = $storage; $parent; $parent = [IO.Path]::GetDirectoryName($parent)) {
        if (Test-Path -LiteralPath (Join-Path $parent '.git')) { throw 'Verification storage must be outside Git worktrees.' }
    }
    $storage
}

function Get-VerificationReadStores($Repository) {
    $config = Get-CirnetStorageConfiguration $Repository
    $id = Get-CirnetRepositoryId $Repository -Optional
    if ($config -and $id) {
        Get-CirnetArtifactVerificationStores $Repository $config
        $legacyIds = if ($id -ceq 'cirnet-devkit') { @('cirnet-devkit','cirnet-testing','cirnet-rules') } else { @($id) }
        $worktree = (Get-CirnetDashboardWorktreeKey $Repository).Substring(0, 16)
        foreach ($legacyId in $legacyIds) {
            $parent = Resolve-CirnetPath $config.root ".cirnet-build-output/$legacyId"
            foreach ($suffix in @('verification/v1', "runs/$worktree", "dashboard/$worktree/verification")) {
                $path = Resolve-CirnetPath $parent $suffix
                if ([IO.Directory]::Exists($path)) { $path }
            }
        }
    }
    Get-VerificationStorage ''
}

function Select-VerificationRunStore([string[]]$Stores, [string]$RunId) {
    foreach ($store in $Stores) {
        if ([IO.Directory]::Exists((Resolve-CirnetPath $store $RunId))) { return $store }
    }
    $Stores[0]
}

function Write-VerificationJson([string]$Path, $Value, [switch]$Replace) {
    $temporary = "$Path.$([guid]::NewGuid().ToString('N')).tmp"
    try {
        Write-ContinuityNewFile $temporary (ConvertTo-ContinuityBytes $Value)
        [IO.File]::Move($temporary, $Path, $Replace.IsPresent)
    }
    finally { [IO.File]::Delete($temporary) }
}

function Read-VerificationRecord([string]$Storage, [string]$RunId, [string]$Name, [string]$Repository) {
    $path = Resolve-CirnetPath -Root $Storage -Relative "$RunId/$Name"
    if (![IO.File]::Exists($path)) { return }
    $record = ConvertFrom-ContinuityJson (Read-ContinuityBytes $path $script:reportLimit) -UniqueProperties
    if ($record['schemaVersion'] -ne 1 -or $record['repository'] -cne $Repository -or $record['runId'] -cne $RunId) {
        throw 'The verification record does not belong to the selected repository and run.'
    }
    $record
}

function Get-VerificationConfigurationChoices($Repository, [string]$StorageRoot, $ProfilePaths, [bool]$ProfilesOnly) {
    if ($ProfilePaths -isnot [array] -or $ProfilePaths.Count -gt 24 -or
        @($ProfilePaths | Where-Object { $_ -isnot [string] -or $_.Length -gt 1024 }).Count) {
        throw 'Expected up to 24 previously selected profile paths.'
    }
    $head = Get-ContinuityHead $Repository
    $commits = @(if (!$ProfilesOnly) { foreach ($record in (Get-GitRecords (Invoke-ContinuityGit $Repository.root @(
        'log', '-z', '--all', '--reflog', '--max-count=60', '--format=%H%x09%cs%x09%s') @(0, 128)))) {
        $parts = $record.Split([char]9, 3)
        if ($parts.Count -eq 3 -and $parts[0] -cmatch '^[a-f0-9]{40}\z') {
            [ordered]@{ hash = $parts[0]; date = $parts[1]; subject = $parts[2].Substring(0, [Math]::Min(160, $parts[2].Length)) }
        }
    } })
    $directories = [Collections.Generic.List[string]]::new()
    if ($StorageRoot) {
        try {
            $local = Get-VerificationStorage $StorageRoot
            $directories.Add((Resolve-CirnetPath $local 'profiles'))
        } catch { }
    }
    try {
        $config = Get-CirnetStorageConfiguration $Repository
        if ($config -and (Get-CirnetRepositoryId $Repository -Optional)) {
            $parent = Get-CirnetArtifactParent $Repository $config
            $directories.Add((Resolve-CirnetPath $parent 'profiles'))
            if ([IO.Directory]::Exists($parent)) {
                foreach ($session in ([IO.DirectoryInfo]::new($parent).EnumerateDirectories() | Select-Object -First 256 |
                    Sort-Object LastWriteTimeUtc -Descending)) {
                    if ($session.Name -cnotmatch '^(?:cirnet|netcircuit)-[a-zA-Z0-9]+\z' -or
                        $session.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
                    try { $directories.Add((Resolve-CirnetPath $session.FullName 'profiles')) } catch { }
                }
            }
        }
    } catch { }
    $candidates = @($ProfilePaths) + @(& {
        foreach ($directory in $directories) {
            if ([IO.Directory]::Exists($directory)) {
                [IO.DirectoryInfo]::new($directory).EnumerateFiles('*.json') | Select-Object -First 256 |
                    Sort-Object LastWriteTimeUtc -Descending | ForEach-Object FullName
            }
        }
    } | Select-Object -First (320 - $ProfilePaths.Count))
    $comparison = if ($IsWindows) { [StringComparison]::OrdinalIgnoreCase } else { [StringComparison]::Ordinal }
    $comparer = if ($IsWindows) { [StringComparer]::OrdinalIgnoreCase } else { [StringComparer]::Ordinal }
    $seen = [Collections.Generic.HashSet[string]]::new($comparer)
    $profiles = [Collections.Generic.List[object]]::new()
    $bytesLeft = 4MB
    foreach ($candidate in $candidates) {
        if ($profiles.Count -ge 100 -or $bytesLeft -lt 64KB) { break }
        try {
            if ($IsWindows -and $candidate -match '^[\\/]{2}') { continue }
            $path = Resolve-CirnetRoot $candidate
            if (!$seen.Add($path) -or ![IO.File]::Exists($path) -or [IO.Path]::GetExtension($path) -ine '.json') { continue }
            $file = Get-Item -LiteralPath $path
            if ($file.Attributes -band [IO.FileAttributes]::Device) { continue }
            if (!$IsWindows -and $file.PSObject.Properties['UnixMode'] -and $file.UnixMode -notmatch '^-') { continue }
            $profile = ConvertFrom-ContinuityJson (Read-ContinuityBytes $path 64KB ([ref]$bytesLeft)) -UniqueProperties
            if ($profile -isnot [Collections.IDictionary] -or $profile['schemaVersion'] -notin @(1, 2) -or
                $profile['repository'] -isnot [string] -or $profile['revision'] -isnot [string] -or
                $profile.revision -cnotmatch '^[a-f0-9]{40}\z' -or $profile['checks'] -isnot [array] -or
                !$profile.checks.Count -or $profile.checks.Count -gt 128 -or
                !(Resolve-CirnetRoot $profile.repository).Equals($Repository.root, $comparison)) { continue }
            $profiles.Add([ordered]@{ path = $path; revision = $profile.revision; checkCount = $profile.checks.Count })
        } catch { continue }
    }
    [ordered]@{ repository = $Repository.root; head = $head; commits = $commits; profiles = $profiles.ToArray() }
}

function Get-VerificationHistory([string]$Storage, [string]$Repository) {
    if (![IO.Directory]::Exists($Storage)) { return }
    $directories = [IO.DirectoryInfo]::new($Storage).EnumerateDirectories() | Where-Object {
        $_.Name -cmatch '^[a-f0-9]{32}\z' -and -not ($_.Attributes -band [IO.FileAttributes]::ReparsePoint)
    } | Sort-Object LastWriteTimeUtc -Descending
    $count = 0
    foreach ($item in $directories) {
        $path = Resolve-CirnetPath -Root $Storage -Relative "$($item.Name)/report.json"
        if (![IO.File]::Exists($path)) { continue }
        try { $report = Read-VerificationRecord $Storage $item.Name 'report.json' $Repository }
        catch { continue }
        [ordered]@{
            runId = $report.runId; checkId = $report.checkId; repository = $report.repository; revision = $report.revision
            kind = $report['kind']; status = $report.status; state = $report.state; completedAt = $report.completedAt; reportPath = $report.reportPath
            benchmark = $report.benchmark; counts = $report.counts
            durationMs = $report['durationMs']; resourceSummary = $report['resourceSummary']; artifactSummary = $report['artifactSummary']
        }
        if (++$count -ge 30) { break }
    }
}
