#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot 'Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'Checkpoint.psm1')
Import-Module (Join-Path $PSScriptRoot 'Artifacts.psm1')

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

function Enter-StorageLease([string]$Root) {
    $lock = Resolve-CirnetPath $Root '.cirnet/storage-operation.lock'
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $lock))
    try { [IO.File]::Open($lock, 'OpenOrCreate', 'ReadWrite', 'None') }
    catch [IO.IOException] { throw 'Another storage operation holds this root.' }
}

function Get-StorageFile([string]$Path, [int]$Limit) {
    try { $bytes = Read-ContinuityBytes $Path $Limit }
    catch {
        if ($_.Exception.GetBaseException() -is [IO.FileNotFoundException] -or
            $_.Exception.GetBaseException() -is [IO.DirectoryNotFoundException]) { return }
        throw
    }
    @{ bytes = $bytes; hash = Get-CirnetPayloadHash $bytes }
}

function ConvertFrom-DashboardStorageDocument([byte[]]$Bytes) {
    $document = ConvertFrom-ContinuityJson $Bytes -UniqueProperties
    if ($document -isnot [Collections.IDictionary] -or $document.schemaVersion -isnot [long] -or
        $document.schemaVersion -ne 1 -or @($document.Keys | Where-Object { $_ -cnotin @('schemaVersion','directory') }).Count -or
        ($document.Contains('directory') -and ($document.directory -isnot [string] -or
            ![IO.Path]::IsPathFullyQualified($document.directory)))) {
        throw 'Invalid Dashboard storage.json.'
    }
    $document
}

function Get-DashboardStorageDocument($Paths) {
    $file = Get-StorageFile $Paths.storage 16384
    if ($file) { return ConvertFrom-DashboardStorageDocument $file.bytes }
    foreach ($legacyFile in @('.cirnet/storage-archives/cirnet-testing/dashboard/storage.json', 'cirnet-testing-storage/dashboard/storage.json')) {
        $previous = Get-StorageFile (Resolve-CirnetPath $Paths.root $legacyFile) 16384
        if ($previous) { return ConvertFrom-DashboardStorageDocument $previous.bytes }
    }
    $legacy = Get-StorageFile (Get-CirnetStorageDiscoveryPath $Paths.root) 16384
    if ($legacy) { return ConvertFrom-DashboardStorageDocument $legacy.bytes }
    @{ schemaVersion = 1 }
}

function Get-DashboardLaunchPaths($Repository, $Paths, [string]$LegacySettings) {
    $key = Get-CirnetDashboardWorktreeKey $Repository
    $buildKey = $key.Substring(0,16)
    $parent = Split-Path -Parent $Repository.root
    $legacy = @(
        if ($LegacySettings) { $LegacySettings }
        $Paths.previousSettings
        Join-Path $Paths.root 'cirnet-testing-storage/dashboard/dashboard.ini'
        foreach ($base in @($Paths.root, $parent, (Join-Path $parent 'Branch')) | Select-Object -Unique) {
            foreach ($name in @('cirnet-devkit','cirnet-testing','cirnet-rules')) {
                Join-Path $base ".cirnet-build-output/$name/dashboard/$buildKey/dashboard.ini"
            }
        }
    )
    $Paths.worktreeKey = $key
    # An unavailable optional source must not mask a working canonical destination.
    $Paths.legacy = @(foreach ($path in ($legacy | Select-Object -Unique)) {
        try {
            $localFile = Resolve-CirnetRoot $path
            $file = Get-StorageFile $localFile 4MB
            if ($file) { @{ path = $localFile; sha256 = $file.hash } }
        }
        catch { @{ path = $path; error = 'The legacy INI could not be read.' } }
    })
    $Paths
}

function Enter-DashboardSettingsLease($Paths) {
    $lock = Resolve-CirnetPath $Paths.directory 'dashboard.session'
    [void][IO.Directory]::CreateDirectory($Paths.directory)
    try { [IO.File]::Open($lock, 'OpenOrCreate', 'ReadWrite', 'None') }
    catch [IO.IOException] { throw 'Close the Dashboard using these settings, then retry.' }
}

function Invoke-DashboardSettingsSession($Repository, [string]$LegacySettings) {
    if (![Console]::IsInputRedirected) { throw 'The Dashboard settings session requires a client pipe.' }
    $paths = Get-CirnetDashboardPaths $Repository (Get-CirnetStorageConfiguration $Repository)
    $lease = Enter-DashboardSettingsLease $paths
    try {
        $current = Get-CirnetDashboardPaths $Repository (Get-CirnetStorageConfiguration $Repository)
        if ($current.directory -cne $paths.directory) { throw 'The Storage root changed during Dashboard startup. Retry.' }
        # INI access can continue while a damaged storage.json is repaired through Configure.
        try {
            $document = Get-DashboardStorageDocument $paths
            if (!(Get-StorageFile $paths.storage 16384)) {
                Write-StorageFile $paths.storage (ConvertTo-ContinuityBytes $document)
            }
        }
        catch { $paths.warning = $_.Exception.Message }
        if (Get-CirnetStorageSelection) {
            try {
                $workspace = Get-CirnetArtifactWorkspace -Repository $Repository -Purpose verification -Create
                $paths.verificationStorage = Resolve-CirnetPath $workspace.directory 'verification/v1'
            }
            catch {
                if (!$paths.Contains('warning')) { $paths.warning = $_.Exception.Message }
            }
        }
        $result = Get-DashboardLaunchPaths $Repository $paths $LegacySettings
        [Console]::WriteLine((ConvertTo-Json @{ status = 'PASS'; result = $result } -Depth 7 -Compress))
        [Console]::Out.Flush()
        $null = [Console]::Read()
    }
    finally { $lease.Dispose() }
}

function Read-DashboardTransferSettings($Paths) {
    $settings = Get-StorageFile $Paths.settings 4MB
    if ($settings) {
        $settings.path = $Paths.settings
        return $settings
    }
    $previous = @(foreach ($path in $Paths.previousSettings) {
        $path = Resolve-CirnetRoot $path
        $file = Get-StorageFile $path 4MB
        if ($file) {
            $file.path = $path
            $file
        }
    })
    if (@($previous | ForEach-Object hash | Select-Object -Unique).Count -gt 1) {
        throw 'Prior Dashboard settings conflict. Resolve the source in Dashboard before transferring it.'
    }
    if ($previous.Count) { return $previous[0] }
}

function Get-DashboardTransfer($Source, $Destination, [switch]$KeepDashboardSettings) {
    if ($Source -and $Source.settings -ceq $Destination.settings) { return }
    $to = if (!$KeepDashboardSettings) { Read-DashboardTransferSettings $Destination }
    $from = if (!$KeepDashboardSettings) { Read-DashboardTransferSettings $Source }
    $conflict = $from -and $to -and $from.hash -cne $to.hash
    @{
        source = if ($from) { $from.path } elseif ($Source) { $Source.settings }; destination = $Destination.settings
        sourceSha256 = if ($from) { $from.hash }; destinationSha256 = if ($to) { $to.hash }
        bytes = if ($from) { $from.bytes.Length } else { 0 }
        decision = if ($KeepDashboardSettings) { 'keep-destination' } elseif ($conflict) { 'conflict' }
            elseif ($from -and !$to) { 'copy' } else { 'unchanged' }
    }
}

function Copy-DashboardSettings($Transfer) {
    if (!$Transfer) { return }
    if ($Transfer.decision -ceq 'conflict') {
        throw 'Dashboard preferences differ at the destination. Preserve them with -KeepDashboardSettings or choose an empty destination.'
    }
    if ($Transfer.decision -cne 'copy') { return }
    $source = Get-StorageFile $Transfer.source 4MB
    if (!$source -or $source.hash -cne $Transfer.sourceSha256) { throw 'The source Dashboard INI changed. Preview again.' }
    Write-StorageFile $Transfer.destination $source.bytes -ExpectedSha256 $source.hash
}

function New-StorageConfigurationPlan($Repository, [string]$Root, [string]$DiscoveryRoot, [switch]$KeepDashboardSettings) {
    $rootPath = Resolve-CirnetStorageBase $Repository $Root
    $file = Get-CirnetStorageConfigPath
    $profile = Get-StorageFile $file 16384
    $repairProfile = $false
    try { $selection = Get-CirnetStorageSelection }
    catch {
        if (!$profile) { throw }
        $selection = $null
        $repairProfile = $true
    }
    if ($selection -and $selection.source -cne 'profile') {
        throw "The $($selection.source) environment override controls this process. Update it before saving a root here."
    }
    $sourcePaths = if (!$KeepDashboardSettings) { Get-CirnetDashboardPaths $Repository $selection }
    $targetPaths = Get-CirnetDashboardPaths $Repository @{ root = $rootPath }
    $config = @{ root = $rootPath; source = 'profile' }
    $namespaces = @(foreach ($area in @('checkpoints','artifacts','shared')) { Get-CirnetStorageNamespace $Repository $config $area })
    $current = Get-StorageFile $targetPaths.storage 16384
    $repairStorage = $false
    try { $document = Get-DashboardStorageDocument $targetPaths }
    catch { $document = @{ schemaVersion = 1 }; $repairStorage = $true }
    if ($DiscoveryRoot) {
        if ($IsWindows -and $DiscoveryRoot -match '^[\\/]{2}') { throw 'Discovery requires a local directory.' }
        $discovery = Resolve-CirnetRoot $DiscoveryRoot
        if (![IO.Directory]::Exists($discovery)) { throw 'The selected discovery directory is unavailable.' }
        $document.directory = $discovery
    }
    $transfer = Get-DashboardTransfer $sourcePaths $targetPaths -KeepDashboardSettings:$KeepDashboardSettings
    [ordered]@{
        action = 'Configure'; source = $file; destination = $rootPath
        basis = if ($profile) { $profile.hash } else { '' }; repairProfile = $repairProfile
        affected = $namespaces + @($targetPaths.storage, $targetPaths.settings)
        bytes = if ($transfer) { $transfer.bytes } else { 0 }
        integrity = if ($transfer -and $transfer.decision -ceq 'conflict') { 'CONFLICT' } else { 'PASS' }
        dashboard = $transfer; dashboardSource = if ($sourcePaths) { $sourcePaths.directory }
        dashboardStorage = $targetPaths.storage; storageBasis = if ($current) { $current.hash }
        storageDocument = $document; repairStorage = $repairStorage
        discoveryRoot = $document['directory']; discoveryBasis = if ($current) { $current.hash } else { '' }
    }
}

function Write-StorageFile([string]$Path, [byte[]]$Bytes, [string]$ExpectedSha256, [switch]$Replace) {
    $pending = "$Path.$([guid]::NewGuid().ToString('N')).tmp"
    try {
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $Path))
        Write-ContinuityNewFile $pending $Bytes
        if ($ExpectedSha256 -and (Get-CirnetHash $pending) -cne $ExpectedSha256) {
            throw 'Dashboard settings transfer failed its SHA-256 check.'
        }
        [IO.File]::Move($pending, $Path, $Replace.IsPresent)
    }
    finally { [IO.File]::Delete($pending) }
}

function Backup-StorageFile([string]$Path, [string]$Sha256) {
    if (!$Sha256) { return }
    $original = Get-StorageFile $Path 16384
    if (!$original -or $original.hash -cne $Sha256) { throw 'Storage configuration changed. Preview again.' }
    $backup = Resolve-CirnetPath (Split-Path -Parent $Path) "$(Split-Path -Leaf $Path).$Sha256.backup"
    $existing = Get-StorageFile $backup 16384
    if (!$existing) { Write-StorageFile $backup $original.bytes -ExpectedSha256 $Sha256 }
    elseif ($existing.hash -cne $Sha256) { throw 'A Storage backup failed its SHA-256 check.' }
}

function Get-StorageTransfer($Repository, $Config, [string]$Action, [string]$Area, [string]$Item, [string]$TargetRoot) {
    $owner = Get-CirnetRepositoryId $Repository
    $aliases = if ($owner -ceq 'cirnet-devkit') { @($owner,'cirnet-testing','cirnet-rules') } else { @($owner) }
    $namespace = ''
    if ($Item -cmatch '^([a-z0-9-]+)/([a-zA-Z0-9][a-zA-Z0-9_.-]{0,95})\z') {
        $namespace = $Matches[1]
        $Item = $Matches[2]
        if ($namespace -cnotin $aliases) { throw 'Storage item namespace differs from the selected repository.' }
    }
    if ($Area -ceq 'artifacts') {
        if ($Item -cnotmatch '^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,95}$') { throw 'Select one artifact directory name.' }
    } else { Assert-ContinuityId $Item }
    $archive = Resolve-CirnetPath $Config.root ".cirnet/storage-archives/$owner/$Area/$Item"
    $live = if ($Action -cne 'Restore' -and $Area -cne 'artifacts') {
        Resolve-CirnetPath (Get-CirnetStorageNamespace $Repository $Config $Area) $Item
    }
    $target = if ($TargetRoot) { Resolve-CirnetStorageBase $Repository $TargetRoot } else { $Config.root }
    if ($Action -ceq 'Archive' -and $TargetRoot) { throw 'Archive uses the selected storage root.' }
    $source = $live
    $destination = $archive
    if ($Action -ceq 'Restore' -or $Area -ceq 'artifacts') {
        $choices = @(foreach ($candidate in $aliases) {
            if ($namespace -and $candidate -cne $namespace) { continue }
            $path = if ($Action -ceq 'Restore') {
                Resolve-CirnetPath $Config.root ".cirnet/storage-archives/$candidate/$Area/$Item"
            } else { Resolve-CirnetPath $Config.root ".cirnet-build-output/$candidate/$Item" }
            if ([IO.Directory]::Exists($path)) { @{ namespace=$candidate; path=$path } }
        })
        if ($choices.Count -gt 1) { throw "Storage item '$Item' is ambiguous. Select its namespace explicitly." }
        if (!$choices.Count) { throw "Storage item '$Item' is unavailable in the selected namespace." }
        $namespace = $choices[0].namespace
        if ($Action -ceq 'Restore') { $archive = $choices[0].path }
        else { $source = $choices[0].path }
    } elseif ($namespace) {
        throw 'Namespace-qualified selection applies to archives and artifacts.'
    }
    if ($Action -cne 'Archive') {
        if ($Action -ceq 'Restore') { $source = Resolve-CirnetPath $archive 'payload' }
        $targetConfig = @{ root = $target; source = $Config.source }
        $destinationRoot = if ($Action -ceq 'Migrate' -and $Area -ceq 'artifacts') {
            Resolve-CirnetPath $target ".cirnet-build-output/$namespace"
        } else { Get-CirnetStorageNamespace $Repository $targetConfig $Area }
        $destination = Resolve-CirnetPath $destinationRoot $Item
    }
    if ((Test-ContinuityInside $source $destination) -or (Test-ContinuityInside $destination $source)) {
        throw 'The source and destination storage paths overlap.'
    }
    if (Test-Path -LiteralPath $destination) { throw "The destination already exists: $destination" }
    @{ source = $source; destination = $destination; target = $target; archive = $archive; owner = $owner
        item = $Item; namespace = $namespace }
}

function Get-StorageTransferPlan($Repository, $Paths, [string]$Action, [string]$Area, [string]$Item) {
    $lock = $null
    $heldLock = ''
    try {
        $dependencies = @()
        if ($Area -cne 'artifacts') {
            $heldLock = Resolve-CirnetPath $Paths.source '.lock'
            $lock = Enter-ContinuityLock $Paths.source -ReadOnly
            $checkpoint = Read-ContinuityCheckpoint $Paths.source $Item
            if (!(Test-ContinuityWorktree $Repository $checkpoint.State.git)) { throw 'The checkpoint belongs to a different worktree.' }
            if (($Action -ceq 'Archive' -and $checkpoint.State.lifecycle -cne 'closed') -or
                @($checkpoint.State.checks.psbase.Values | Where-Object phase -CEQ 'running').Count) {
                throw 'An open checkpoint cannot be archived. A running checkpoint cannot be copied.'
            }
            $usage = Get-ContinuityStorageUsage $Paths.source $checkpoint -VerifySnapshots
            if ($usage.IncompleteSnapshotCount) { throw 'Checkpoint history contains an incomplete snapshot. Resolve the recovery state before copying.' }
            $dependencies = @($checkpoint.State.git.worktree, $checkpoint.State.git.head)
            $dependencies += @($checkpoint.State.references.relatedRepositories | ForEach-Object { "$($_.id) @ $($_.revision)" })
            $dependencies += @($checkpoint.State.references.documents | ForEach-Object { "$($_.repository)/$($_.path)" })
        }
        $tree = Get-StorageTree $Paths.source -Hash -HeldLock $heldLock
        $seal = Get-StorageTreeSeal $tree
        if ($Action -ceq 'Restore') {
            $record = Get-StorageArchive $Paths.archive $Paths.owner $Area $Item
            if ($record.sha256 -cne $seal) {
                throw 'Archive integrity or identity validation failed.'
            }
        }
        # The original is retained because stored receipts can contain absolute artifact paths.
        $dependencies += $Paths.source
        @{
            tree = $tree; lock = $lock; heldLock = $heldLock
            plan = [ordered]@{ action = $Action; area = $Area; item = $Item; repository = $Paths.owner
                namespace = $Paths.namespace
                source = $Paths.source; destination = $Paths.destination; bytes = $tree.bytes
                entries = $tree.rows.Count; sha256 = $seal; dependencies = $dependencies; integrity = 'PASS' }
        }
        $lock = $null
    }
    finally { if ($lock) { $lock.Dispose() } }
}

function Get-StorageStage([string]$Root, [string]$Item) {
    if ($Item -cnotmatch '^[a-f0-9]{32}$') { throw 'Select a valid staging transaction ID.' }
    $stage = Resolve-CirnetPath $Root ".cirnet/storage-staging/$Item"
    $marker = Resolve-CirnetPath $stage 'stage.json'
    $record = ConvertFrom-ContinuityJson (Read-ContinuityBytes $marker 4096) -UniqueProperties
    if ($record.schemaVersion -ne 1 -or $record.kind -cne 'cirnet-storage-stage' -or $record.id -cne $Item) {
        throw 'The staging transaction does not belong to CIRNET storage.'
    }
    $stage
}

function Get-StorageArchive([string]$Archive, [string]$Owner, [string]$Area, [string]$Item) {
    $receipt = Resolve-CirnetPath $Archive 'archive.json'
    $record = ConvertFrom-ContinuityJson (Read-ContinuityBytes $receipt 16384) -UniqueProperties
    $owners = if ($Owner -ceq 'cirnet-devkit') { @('cirnet-devkit', 'cirnet-testing', 'cirnet-rules') } else { @($Owner) }
    if ($record.schemaVersion -ne 1 -or $record.repository -cnotin $owners -or
        $record.area -cne $Area -or $record.item -cne $Item -or $record.sha256 -cnotmatch '^[a-f0-9]{64}$') {
        throw 'Archive integrity or identity validation failed.'
    }
    $record
}

function Get-StorageItems($Repository, $Config, [string]$Operation, [string]$Area, [int]$Offset) {
    if (!$Operation) { throw 'Select a lifecycle operation to list storage items.' }
    $owner = Get-CirnetRepositoryId $Repository
    $roots = @(switch ($Operation) {
        'Cleanup' { Resolve-CirnetPath $Config.root '.cirnet/storage-staging' }
        'Restore' {
            Resolve-CirnetPath $Config.root ".cirnet/storage-archives/$owner/$Area"
            if ($owner -ceq 'cirnet-devkit') {
                foreach ($legacyId in @('cirnet-testing', 'cirnet-rules')) {
                    $legacy = Resolve-CirnetPath $Config.root ".cirnet/storage-archives/$legacyId/$Area"
                    if ([IO.Directory]::Exists($legacy)) { $legacy }
                }
            }
        }
        default {
            if ($Area -ceq 'artifacts' -and $owner -ceq 'cirnet-devkit') {
                foreach ($namespace in @($owner,'cirnet-testing','cirnet-rules')) {
                    Resolve-CirnetPath $Config.root ".cirnet-build-output/$namespace"
                }
            } else { Get-CirnetStorageNamespace $Repository $Config $Area }
        }
    })
    $rows = [Collections.Generic.List[object]]::new()
    $scanned = $excluded = $eligible = 0
    $partial = $false
    $next = $null
    $budget = 32MB
    :catalog foreach ($location in $roots) {
        if (![IO.Directory]::Exists($location)) { continue }
        $directories = @([IO.DirectoryInfo]::new($location).EnumerateDirectories() | Select-Object -First 4097)
        if ($directories.Count -gt 4096) { $partial = $true }
        foreach ($entry in ($directories | Select-Object -First 4096 | Sort-Object Name -CaseSensitive)) {
            if (++$scanned -gt 4096 -or $budget -le 0) { $partial = $true; break catalog }
            if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) { $excluded++; continue }
            $state = ''
            try {
                if ($Operation -ceq 'Cleanup') { $null = Get-StorageStage $Config.root $entry.Name }
                elseif ($Operation -ceq 'Restore') {
                    $null = Get-StorageArchive $entry.FullName $owner $Area $entry.Name
                    $payload = Resolve-CirnetPath $entry.FullName 'payload'
                    if (![IO.Directory]::Exists($payload)) { throw 'Missing archive payload.' }
                    if ($Area -cne 'artifacts') {
                        $checkpoint = Read-ContinuityCheckpoint $payload $entry.Name -RemainingBytes ([ref]$budget)
                        if (!(Test-ContinuityWorktree $Repository $checkpoint.State.git)) { continue }
                    }
                    $state = 'archived'
                }
                elseif ($Area -ceq 'artifacts') {
                    if ($entry.Name -cnotmatch '^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,95}$') { continue }
                }
                else {
                    if (![IO.File]::Exists((Resolve-CirnetPath $entry.FullName 'current.json'))) { continue }
                    Assert-ContinuityId $entry.Name
                    $checkpoint = Read-ContinuityCheckpoint $entry.FullName $entry.Name -RemainingBytes ([ref]$budget)
                    if (!(Test-ContinuityWorktree $Repository $checkpoint.State.git)) { continue }
                    $state = $checkpoint.State.lifecycle
                    if (@($checkpoint.State.checks.psbase.Values | Where-Object phase -CEQ 'running').Count) { $state = 'running' }
                    if ($state -ceq 'running' -or ($Operation -ceq 'Archive' -and $state -cne 'closed')) { continue }
                }
                # Resolve the exact spelling before returning a selectable name.
                $path = Resolve-CirnetPath $location $entry.Name
                if ($eligible++ -lt $Offset) { continue }
                if ($rows.Count -eq 80) { $next = $Offset + $rows.Count; break catalog }
                $namespace = if ($Operation -ceq 'Restore') { Split-Path (Split-Path $location -Parent) -Leaf }
                    elseif ($Area -ceq 'artifacts' -and $Operation -cne 'Cleanup') { Split-Path $location -Leaf }
                $selection = if ($namespace) { "$namespace/$($entry.Name)" } else { $entry.Name }
                $rows.Add([ordered]@{ id=$entry.Name; repository=$owner; namespace=$namespace; selection=$selection; path=$path; state=$state })
            }
            catch { $excluded++ }
        }
    }
    @{ root = $Config.root; items = @($rows.ToArray()); nextOffset = $next; partial = $partial; excluded = $excluded }
}

function Remove-StorageStage([string]$Root, [string]$Item) {
    $stage = Get-StorageStage $Root $Item
    $tree = Get-StorageTree $stage -Hash
    $plan = [ordered]@{ action = 'Cleanup'; source = $stage; destination = ''; item = $Item; bytes = $tree.bytes
        entries = $tree.rows.Count; sha256 = (Get-StorageTreeSeal $tree); integrity = 'PASS' }
    $plan
}

function Complete-StorageTransfer($Paths, $Transfer, [string]$Action, [string]$Area, [string]$Item) {
    $id = [guid]::NewGuid().ToString('N')
    $stage = Resolve-CirnetPath $Paths.target ".cirnet/storage-staging/$id"
    $stagedItem = Resolve-CirnetPath $stage 'publish'
    $payload = if ($Action -ceq 'Archive') { Resolve-CirnetPath $stagedItem 'payload' } else { $stagedItem }
    [void][IO.Directory]::CreateDirectory($stage)
    [IO.File]::WriteAllText((Join-Path $stage 'stage.json'), ('{"schemaVersion":1,"kind":"cirnet-storage-stage","id":"' + $id + '"}'))
    try {
        [void][IO.Directory]::CreateDirectory($payload)
        foreach ($entry in $Transfer.tree.rows) {
            $source = Resolve-ContinuityFile $Paths.source $entry.path
            $target = Resolve-ContinuityFile $payload $entry.path
            if ($entry.directory) { [void][IO.Directory]::CreateDirectory($target) }
            elseif ($source -ceq $Transfer.heldLock) { Write-ContinuityNewFile $target ([byte[]]::new(0)) }
            else { [IO.File]::Copy($source, $target, $false) }
        }
        if ((Get-StorageTreeSeal (Get-StorageTree $payload -Hash)) -cne $Transfer.plan.sha256 -or
            (Get-StorageTreeSeal (Get-StorageTree $Paths.source -Hash -HeldLock $Transfer.heldLock)) -cne $Transfer.plan.sha256) {
            throw 'Storage changed during the copy or the staged bytes failed verification.'
        }
        if ($Action -ceq 'Archive') {
            $receipt = [ordered]@{ schemaVersion = 1; repository = $Paths.owner; area = $Area; item = $Item; sha256 = $Transfer.plan.sha256 }
            Write-ContinuityNewFile (Join-Path $stagedItem 'archive.json') (ConvertTo-ContinuityBytes $receipt)
        }
        $destination = Resolve-CirnetRoot $Paths.destination
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $destination))
        [IO.Directory]::Move($stagedItem, $destination)
    }
    finally {
        # Interrupted transactions are left discoverable if rollback cannot remove the verified staging tree.
        $validated = Resolve-CirnetPath $Paths.target ".cirnet/storage-staging/$id"
        $null = Get-StorageTree $validated
        [IO.Directory]::Delete($validated, $true)
    }
}

function Invoke-CirnetStorageOperation {
    param($Repository, [string]$Action, [string]$Root, [string]$DiscoveryRoot, [string]$Area,
        [string]$Item, [string]$TargetRoot, [string]$ExpectedPreview, [switch]$ConfirmChange,
        [string]$Operation, [int]$Offset, [string]$LegacySettings, [switch]$KeepDashboardSettings)
    if ($Action -cin @('Inspect','List','Dashboard') -and ($ConfirmChange -or $ExpectedPreview)) {
        throw 'Storage inspection is read-only.'
    }
    if ($ConfirmChange -ne [bool]$ExpectedPreview -or ($ExpectedPreview -and $ExpectedPreview -cnotmatch '^[a-f0-9]{64}$')) {
        throw 'Apply requires explicit confirmation and the exact reviewed preview fingerprint.'
    }
    if ($Action -ceq 'Dashboard') {
        $paths = Get-CirnetDashboardPaths $Repository (Get-CirnetStorageConfiguration $Repository)
        return Get-DashboardLaunchPaths $Repository $paths $LegacySettings
    }
    if ($KeepDashboardSettings -and $Action -cnotin @('Configure','TransferDashboard')) {
        throw 'Use -KeepDashboardSettings with Configure or TransferDashboard.'
    }
    if ($Action -ceq 'TransferDashboard') {
        $from = Get-CirnetDashboardPaths $Repository @{ root = Resolve-CirnetStorageBase $Repository $Root }
        $to = Get-CirnetDashboardPaths $Repository @{ root = Resolve-CirnetStorageBase $Repository $TargetRoot }
        if ($from.directory -ceq $to.directory) { throw 'Select distinct Dashboard Storage roots.' }
        $leases = [Collections.Generic.List[IDisposable]]::new()
        try {
            if ($ConfirmChange) {
                foreach ($paths in (@($from, $to) | Sort-Object { $_.directory })) {
                    $leases.Add((Enter-DashboardSettingsLease $paths))
                }
            }
            $plan = Get-DashboardTransfer $from $to -KeepDashboardSettings:$KeepDashboardSettings
            $fingerprint = Get-ContinuityValueHash $plan
            if ($ConfirmChange) {
                if ($ExpectedPreview -cne $fingerprint) { throw 'The Dashboard transfer preview changed.' }
                Copy-DashboardSettings $plan
            }
            return @{ plan = $plan; fingerprint = $fingerprint; applied = $ConfirmChange.IsPresent }
        }
        finally { foreach ($lease in $leases) { $lease.Dispose() } }
    }
    if ($Action -ceq 'Configure') {
        $leases = [Collections.Generic.List[IDisposable]]::new()
        try {
            if ($ConfirmChange) {
                $profile = Get-CirnetStorageConfigPath
                [void][IO.Directory]::CreateDirectory((Split-Path -Parent $profile))
                $profileLock = Resolve-CirnetPath (Split-Path -Parent $profile) 'storage.lock'
                $leases.Add([IO.File]::Open($profileLock, 'OpenOrCreate', 'ReadWrite', 'None'))
            }
            $plan = New-StorageConfigurationPlan $Repository $Root $DiscoveryRoot -KeepDashboardSettings:$KeepDashboardSettings
            if ($ConfirmChange) {
                $directories = @((Split-Path -Parent $plan.dashboardStorage)
                    if (!$KeepDashboardSettings) { $plan.dashboardSource })
                foreach ($directory in ($directories | Sort-Object -Unique)) {
                    $leases.Add((Enter-DashboardSettingsLease @{ directory = $directory }))
                }
                $plan = New-StorageConfigurationPlan $Repository $Root $DiscoveryRoot -KeepDashboardSettings:$KeepDashboardSettings
            }
            $fingerprint = Get-ContinuityValueHash $plan
            if ($ConfirmChange) {
                if ($ExpectedPreview -cne $fingerprint) { throw 'The storage configuration preview changed.' }
                Copy-DashboardSettings $plan.dashboard
                $document = ConvertTo-ContinuityBytes $plan.storageDocument
                if ((Get-CirnetPayloadHash $document) -cne $plan.storageBasis) {
                    Backup-StorageFile $plan.dashboardStorage $plan.storageBasis
                    Write-StorageFile $plan.dashboardStorage $document -Replace:([bool]$plan.storageBasis)
                }
                # Publish the locator last so an interrupted transfer leaves the old root selected.
                $locator = ConvertTo-ContinuityBytes ([ordered]@{ schemaVersion=1; root=$plan.destination })
                if ((Get-CirnetPayloadHash $locator) -cne $plan.basis) {
                    Backup-StorageFile $profile $plan.basis
                    Write-StorageFile $profile $locator -Replace:([bool]$plan.basis)
                }
            }
            return @{ plan = $plan; fingerprint = $fingerprint; applied = $ConfirmChange.IsPresent }
        }
        finally { foreach ($lease in $leases) { $lease.Dispose() } }
    }

    $config = if ($Root) { @{ root = Resolve-CirnetStorageBase $Repository $Root; source = 'explicit' } }
        else { Get-CirnetStorageConfiguration $Repository }
    if ($Action -ceq 'Inspect') { return Get-StorageRootInfo $Repository $config $DiscoveryRoot }
    if (!$config) { throw 'Select or configure a CIRNET storage root first.' }
    if ($Action -ceq 'List') { return Get-StorageItems $Repository $config $Operation $Area $Offset }
    if ($Action -ceq 'Migrate' -and !$TargetRoot) { throw 'Migration requires a destination storage root.' }
    $paths = $null
    if ($Action -cin @('Migrate', 'Archive', 'Restore')) {
        $paths = Get-StorageTransfer $Repository $config $Action $Area $Item $TargetRoot
    }
    $leases = [Collections.Generic.List[IDisposable]]::new()
    $transfer = $null
    try {
        if ($ConfirmChange) {
            $roots = @($config.root)
            if ($paths -and $paths.target) { $roots += $paths.target }
            foreach ($location in ($roots | Sort-Object -Unique)) { $leases.Add((Enter-StorageLease $location)) }
        }
        if ($Action -ceq 'Cleanup') { $plan = Remove-StorageStage $config.root $Item }
        else {
            $paths = Get-StorageTransfer $Repository $config $Action $Area $Item $TargetRoot
            $transfer = Get-StorageTransferPlan $Repository $paths $Action $Area $paths.item
            $plan = $transfer.plan
        }
        $fingerprint = Get-ContinuityValueHash $plan
        if ($ConfirmChange) {
            if ($ExpectedPreview -cne $fingerprint) { throw 'The storage operation preview changed. Inspect it again.' }
            if ($Action -ceq 'Cleanup') { [IO.Directory]::Delete($plan.source, $true) }
            else { Complete-StorageTransfer $paths $transfer $Action $Area $paths.item }
        }
        @{ plan = $plan; fingerprint = $fingerprint; applied = $ConfirmChange.IsPresent }
    }
    finally {
        if ($transfer -and $transfer.lock) { $transfer.lock.Dispose() }
        foreach ($lease in $leases) { $lease.Dispose() }
    }
}

Export-ModuleMember -Function Invoke-CirnetStorageOperation, Invoke-DashboardSettingsSession
