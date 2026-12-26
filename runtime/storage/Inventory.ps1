function Get-StorageTree([string]$Root, [switch]$Hash, [string]$HeldLock, [switch]$Inventory) {
    $Root = Resolve-CirnetRoot $Root
    $rows = [Collections.Generic.List[object]]::new()
    $bytes = [long]0
    $scanned = $skipped = 0
    $limit = $false
    if (![IO.Directory]::Exists($Root)) {
        return @{ rows = $rows; bytes = $bytes; exists = $false; skipped = $skipped; limit = $limit }
    }
    $pending = [Collections.Generic.Stack[string]]::new()
    $pending.Push($Root)
    while ($pending.Count -and !$limit) {
        $directory = $pending.Pop()
        $names = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        foreach ($entry in [IO.DirectoryInfo]::new($directory).EnumerateFileSystemInfos()) {
            if (++$scanned -gt 100000) {
                if (!$Inventory) { throw 'Storage tree exceeds the inspection limit. Select a smaller item.' }
                $limit = $true
                break
            }
            if ($entry.Name -ieq '.git' -or !$names.Add($entry.Name) -or
                $entry.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                if (!$Inventory) { throw 'Storage contains a Git directory, a path collision or a linked entry.' }
                $skipped++
                continue
            }
            $isDirectory = $entry -is [IO.DirectoryInfo]
            $length = if ($isDirectory) { 0 } else { $entry.Length }
            if ($isDirectory) { $pending.Push($entry.FullName) }
            $bytes += $length
            if ($Inventory) { continue }
            $path = [IO.Path]::GetRelativePath($Root, $entry.FullName).Replace('\', '/')
            $digest = if ($Hash -and !$isDirectory) {
                if ($entry.Name -cin @('build.lock', 'run.lock', '.lock') -and $entry.FullName -cne $HeldLock) {
                    try { $probe = [IO.File]::Open($entry.FullName, 'Open', 'Read', 'None'); $probe.Dispose() }
                    catch [IO.IOException] { throw 'An active build, run or checkpoint holds a storage lock.' }
                }
                if ($entry.FullName -ceq $HeldLock) {
                    if ($length) { throw 'The checkpoint lock contains unexpected data.' }
                    Get-ContinuityTextHash ''
                } else { Get-CirnetHash $entry.FullName }
            }
            $rows.Add([ordered]@{ path = $path; directory = $isDirectory; bytes = $length; sha256 = $digest })
        }
    }
    @{ rows = @($rows | Sort-Object path -CaseSensitive); bytes = $bytes; exists = $true; skipped = $skipped; limit = $limit }
}

function Get-StorageTreeSeal($Tree) {
    if (!$Tree.exists) { throw 'The selected storage item is unavailable.' }
    Get-ContinuityValueHash $Tree.rows
}

function Get-StorageRootInfo($Repository, $Config, [string]$DiscoveryRoot) {
    $dashboardIssue = ''
    if (!$DiscoveryRoot -and $Config) {
        try { $DiscoveryRoot = (Get-DashboardStorageDocument (Get-CirnetDashboardPaths $Repository $Config))['directory'] }
        catch { $dashboardIssue = $_.Exception.Message }
    }
    if (!$DiscoveryRoot) { $DiscoveryRoot = Split-Path -Parent $Repository.root }
    $discovery = Resolve-CirnetRoot $DiscoveryRoot
    $owners = [ordered]@{}
    $excluded = 0
    $candidates = @($Repository.root)
    if ([IO.Directory]::Exists($discovery)) {
        $candidates += @([IO.DirectoryInfo]::new($discovery).EnumerateDirectories() |
            Where-Object { -not ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) } |
            Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName '.git') } |
            Select-Object -First 130 | ForEach-Object FullName)
    }
    if ($candidates.Count -gt 129) { throw 'Repository discovery exceeded its limit. Select a narrower discovery folder.' }
    foreach ($location in ($candidates | Select-Object -Unique)) {
        try { $checkout = Get-ContinuityRepository $location; $id = Get-CirnetRepositoryId $checkout }
        catch { $excluded++; continue }
        if (!$owners.Contains($id)) { $owners[$id] = [Collections.Generic.List[object]]::new() }
        $owners[$id].Add($checkout)
    }
    $repositories = @(
        foreach ($id in ($owners.Keys | Sort-Object)) {
            $worktrees = $owners[$id]
            $row = [ordered]@{ id = $id; checkout = $worktrees[0].root; worktrees = @($worktrees | ForEach-Object { $_.root })
                checkpoints = ''; artifacts = ''; verification = ''; bytes = $null; health = 'UNCONFIGURED'; reason = '' }
            if ($Config) {
                try {
                    $row.checkpoints = Get-CirnetStorageNamespace $worktrees[0] $Config checkpoints
                    $row.artifacts = Get-CirnetStorageNamespace $worktrees[0] $Config artifacts
                    $row.verification = Resolve-CirnetPath $row.artifacts 'verification/v1'
                    $locations = @($row.checkpoints, $row.artifacts)
                    if ($id -ceq 'cirnet-devkit') {
                        $legacyPaths = @()
                        foreach ($legacyId in @('cirnet-testing', 'cirnet-rules')) {
                            $legacy = Resolve-CirnetPath $Config.root ".cirnet-build-output/$legacyId"
                            if ($legacy -cne $row.artifacts -and [IO.Directory]::Exists($legacy)) {
                                $legacyPaths += $legacy
                                $locations += $legacy
                            }
                        }
                        if ($legacyPaths.Count -eq 1) { $row.legacyArtifacts = $legacyPaths[0] }
                        elseif ($legacyPaths.Count -gt 1) { $row.legacyArtifacts = $legacyPaths }
                    }
                    $row.bytes = [long]0
                    $row.health = 'PASS'
                    $issues = @(foreach ($location in $locations) {
                        $usage = Get-StorageTree $location -Inventory
                        $row.bytes += $usage.bytes
                        if ($usage.skipped -or $usage.limit) {
                            "Partial usage at $location (excluded Git metadata, links or collisions: $($usage.skipped); entry limit reached: $($usage.limit))."
                        }
                    })
                    if ($issues.Count) { $row.health = 'BLOCKED'; $row.reason = $issues -join ' ' }
                }
                catch { $row.health = 'BLOCKED'; $row.reason = $_.Exception.Message }
            }
            $row
        }
    )
    $shared = if ($Config) { Get-CirnetStorageNamespace $Repository $Config shared }
    $dashboardSettings = try { (Get-CirnetDashboardPaths $Repository $Config).directory }
        catch { $dashboardIssue = $_.Exception.Message }
    $stages = if ($Config) { Resolve-CirnetPath $Config.root '.cirnet/storage-staging' }
    $interrupted = @(
        if ($stages -and [IO.Directory]::Exists($stages)) {
            foreach ($entry in [IO.DirectoryInfo]::new($stages).EnumerateDirectories()) {
                if ($entry.Name -cmatch '^[a-f0-9]{32}$' -and !($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                    $entry.Name
                }
            }
        }
    )
    [ordered]@{
        root = if ($Config) { $Config.root } else { '' }
        source = if ($Config) { $Config.source } else { 'defaults' }
        discovery = $discovery; repositories = $repositories; rejectedCheckouts = $excluded
        checkpointsRoot = if ($Config) { Resolve-CirnetPath $Config.root '.cirnet/tasks' }
        artifactsRoot = if ($Config) { Resolve-CirnetPath $Config.root '.cirnet-build-output' }
        sharedBuildsRoot = if ($Config) { Get-CirnetArtifactParent $Repository $Config -Shared }
        archiveRoot = if ($Config) { Resolve-CirnetPath $Config.root '.cirnet/storage-archives' }
        stagingRoot = $stages
        shared = $shared; sharedBytes = if ($shared) { (Get-StorageTree $shared -Inventory).bytes }
        interrupted = $interrupted; dashboardIssue = $dashboardIssue; dashboardSettings = $dashboardSettings
    }
}
