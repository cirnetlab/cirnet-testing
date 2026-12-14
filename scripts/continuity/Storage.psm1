#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot 'Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'Checkpoint.psm1')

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
    if (!$DiscoveryRoot -and $Config -and $Config.source -ceq 'profile') {
        $preferencePath = Get-CirnetStorageDiscoveryPath $Config.root
        if ([IO.File]::Exists($preferencePath)) {
            $preference = ConvertFrom-ContinuityJson (Read-ContinuityBytes $preferencePath 16384) -UniqueProperties
            if ($preference.schemaVersion -ne 1 -or $preference.directory -isnot [string] -or
                ![IO.Path]::IsPathFullyQualified($preference.directory)) { throw 'Invalid CIRNET discovery preference.' }
            $DiscoveryRoot = $preference.directory
        }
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
                    if ($id -ceq 'cirnet-testing') {
                        $legacy = Resolve-CirnetPath $Config.root '.cirnet-build-output/cirnet-rules'
                        if ($legacy -cne $row.artifacts -and [IO.Directory]::Exists($legacy)) {
                            $row.legacyArtifacts = $legacy
                            $locations += $legacy
                        }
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
        archiveRoot = if ($Config) { Resolve-CirnetPath $Config.root '.cirnet/storage-archives' }
        stagingRoot = $stages
        shared = $shared; sharedBytes = if ($shared) { (Get-StorageTree $shared -Inventory).bytes }
        interrupted = $interrupted
    }
}

function Enter-StorageLease([string]$Root) {
    $lock = Resolve-CirnetPath $Root '.cirnet/storage-operation.lock'
    [void][IO.Directory]::CreateDirectory((Split-Path -Parent $lock))
    try { [IO.File]::Open($lock, 'OpenOrCreate', 'ReadWrite', 'None') }
    catch [IO.IOException] { throw 'Another storage operation holds this root.' }
}

function New-StorageConfigurationPlan($Repository, [string]$Root, [string]$DiscoveryRoot) {
    $selection = Get-CirnetStorageSelection
    if ($selection -and $selection.source -cne 'profile') {
        throw "The $($selection.source) environment override controls this process. Update it before saving a root here."
    }
    $rootPath = Resolve-CirnetStorageBase $Repository $Root
    $config = @{ root = $rootPath; source = 'profile' }
    $namespaces = @(foreach ($area in @('checkpoints','artifacts','shared')) { Get-CirnetStorageNamespace $Repository $config $area })
    $file = Get-CirnetStorageConfigPath
    $basis = if ([IO.File]::Exists($file)) { Get-CirnetHash $file } else { '' }
    $plan = [ordered]@{ action = 'Configure'; source = $file; destination = $rootPath; basis = $basis
        affected = $namespaces; bytes = 0; integrity = 'PASS' }
    if ($DiscoveryRoot) {
        if ($IsWindows -and $DiscoveryRoot -match '^[\\/]{2}') { throw 'Discovery requires a local directory.' }
        $discovery = Resolve-CirnetRoot $DiscoveryRoot
        if (![IO.Directory]::Exists($discovery)) { throw 'The selected discovery directory is unavailable.' }
        $preference = Get-CirnetStorageDiscoveryPath $rootPath
        $plan.discoveryRoot = $discovery
        $plan.discoveryBasis = if ([IO.File]::Exists($preference)) { Get-CirnetHash $preference } else { '' }
    }
    $plan
}

function Write-StorageProfile([string]$Path, $Value) {
    $pending = "$Path.$([guid]::NewGuid().ToString('N')).tmp"
    try {
        [void][IO.Directory]::CreateDirectory((Split-Path -Parent $Path))
        Write-ContinuityNewFile $pending (ConvertTo-ContinuityBytes $Value)
        [IO.File]::Move($pending, $Path, $true)
    }
    finally { [IO.File]::Delete($pending) }
}

function Get-StorageTransfer($Repository, $Config, [string]$Action, [string]$Area, [string]$Item, [string]$TargetRoot) {
    if ($Area -ceq 'artifacts') {
        if ($Item -cnotmatch '^[a-zA-Z0-9][a-zA-Z0-9_.-]{0,95}$') { throw 'Select one artifact directory name.' }
    } else { Assert-ContinuityId $Item }
    $owner = Get-CirnetRepositoryId $Repository
    $archive = Resolve-CirnetPath $Config.root ".cirnet/storage-archives/$owner/$Area/$Item"
    $live = Resolve-CirnetPath (Get-CirnetStorageNamespace $Repository $Config $Area) $Item
    $target = if ($TargetRoot) { Resolve-CirnetStorageBase $Repository $TargetRoot } else { $Config.root }
    if ($Action -ceq 'Archive' -and $TargetRoot) { throw 'Archive uses the selected storage root.' }
    $source = $live
    $destination = $archive
    if (![IO.Directory]::Exists($source) -and $Area -ceq 'artifacts' -and $owner -ceq 'cirnet-testing') {
        $legacy = Resolve-CirnetPath $Config.root ".cirnet-build-output/cirnet-rules/$Item"
        if ([IO.Directory]::Exists($legacy)) { $source = $legacy }
    }
    if ($Action -cne 'Archive') {
        if ($Action -ceq 'Restore') { $source = Resolve-CirnetPath $archive 'payload' }
        $targetConfig = @{ root = $target; source = $Config.source }
        $namespace = Get-CirnetStorageNamespace $Repository $targetConfig $Area
        if ($Action -ceq 'Migrate' -and (Split-Path (Split-Path $source -Parent) -Leaf) -ceq 'cirnet-rules' -and
            (Split-Path $namespace -Leaf) -ceq 'cirnet-testing') {
            if ([IO.Directory]::Exists($namespace)) { throw 'The destination already uses the canonical Testing namespace.' }
            $namespace = Resolve-CirnetPath (Split-Path $namespace -Parent) 'cirnet-rules'
        }
        $destination = Resolve-CirnetPath $namespace $Item
    }
    if ((Test-ContinuityInside $source $destination) -or (Test-ContinuityInside $destination $source)) {
        throw 'The source and destination storage paths overlap.'
    }
    if (Test-Path -LiteralPath $destination) { throw "The destination already exists: $destination" }
    @{ source = $source; destination = $destination; target = $target; archive = $archive; owner = $owner }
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
    if ($record.schemaVersion -ne 1 -or $record.repository -cne $Owner -or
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
        'Restore' { Resolve-CirnetPath $Config.root ".cirnet/storage-archives/$owner/$Area" }
        default {
            $primary = Get-CirnetStorageNamespace $Repository $Config $Area
            $primary
            if ($Area -ceq 'artifacts' -and $owner -ceq 'cirnet-testing') {
                $legacy = Resolve-CirnetPath $Config.root '.cirnet-build-output/cirnet-rules'
                if ($legacy -cne $primary) { $legacy }
            }
        }
    })
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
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
            if (!$seen.Add($entry.Name)) { continue }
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
                $rows.Add([ordered]@{ id = $entry.Name; path = $path; state = $state })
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
        [string]$Operation, [int]$Offset)
    if ($Action -cin @('Inspect','List') -and ($ConfirmChange -or $ExpectedPreview)) {
        throw 'Storage inspection is read-only.'
    }
    if ($ConfirmChange -ne [bool]$ExpectedPreview -or ($ExpectedPreview -and $ExpectedPreview -cnotmatch '^[a-f0-9]{64}$')) {
        throw 'Apply requires explicit confirmation and the exact reviewed preview fingerprint.'
    }
    if ($Action -ceq 'Configure') {
        if ($ConfirmChange) {
            $profile = Get-CirnetStorageConfigPath
            [void][IO.Directory]::CreateDirectory((Split-Path -Parent $profile))
            $profileLock = Resolve-CirnetPath (Split-Path -Parent $profile) 'storage.lock'
            $lease = [IO.File]::Open($profileLock, 'OpenOrCreate', 'ReadWrite', 'None')
        }
        try {
            $plan = New-StorageConfigurationPlan $Repository $Root $DiscoveryRoot
            $fingerprint = Get-ContinuityValueHash $plan
            if ($ConfirmChange) {
                if ($ExpectedPreview -cne $fingerprint) { throw 'The storage configuration preview changed.' }
                if ($plan.Contains('discoveryRoot')) {
                    # Publish the preference before selecting its root. Old readers still consume the unchanged root profile.
                    $preference = Get-CirnetStorageDiscoveryPath $plan.destination
                    Write-StorageProfile $preference ([ordered]@{ schemaVersion=1; directory=$plan.discoveryRoot })
                }
                Write-StorageProfile $profile ([ordered]@{ schemaVersion=1; root=$plan.destination })
            }
            return @{ plan = $plan; fingerprint = $fingerprint; applied = $ConfirmChange.IsPresent }
        }
        finally { if ($ConfirmChange) { $lease.Dispose() } }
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
            $transfer = Get-StorageTransferPlan $Repository $paths $Action $Area $Item
            $plan = $transfer.plan
        }
        $fingerprint = Get-ContinuityValueHash $plan
        if ($ConfirmChange) {
            if ($ExpectedPreview -cne $fingerprint) { throw 'The storage operation preview changed. Inspect it again.' }
            if ($Action -ceq 'Cleanup') { [IO.Directory]::Delete($plan.source, $true) }
            else { Complete-StorageTransfer $paths $transfer $Action $Area $Item }
        }
        @{ plan = $plan; fingerprint = $fingerprint; applied = $ConfirmChange.IsPresent }
    }
    finally {
        if ($transfer -and $transfer.lock) { $transfer.lock.Dispose() }
        foreach ($lease in $leases) { $lease.Dispose() }
    }
}

Export-ModuleMember -Function Invoke-CirnetStorageOperation
