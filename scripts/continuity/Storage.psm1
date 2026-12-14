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

function New-StorageConfigurationPlan($Repository, [string]$Root) {
    $selection = Get-CirnetStorageSelection
    if ($selection -and $selection.source -cne 'profile') {
        throw "The $($selection.source) environment override controls this process. Update it before saving a root here."
    }
    $rootPath = Resolve-CirnetStorageBase $Repository $Root
    $config = @{ root = $rootPath; source = 'profile' }
    $namespaces = @(foreach ($area in @('checkpoints','artifacts','shared')) { Get-CirnetStorageNamespace $Repository $config $area })
    $file = Get-CirnetStorageConfigPath
    $basis = if ([IO.File]::Exists($file)) { Get-CirnetHash $file } else { '' }
    [ordered]@{ action = 'Configure'; source = $file; destination = $rootPath; basis = $basis
        affected = $namespaces; bytes = 0; integrity = 'PASS' }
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
            $receipt = Resolve-CirnetPath $Paths.archive 'archive.json'
            $record = ConvertFrom-ContinuityJson (Read-ContinuityBytes $receipt 16384) -UniqueProperties
            if ($record.schemaVersion -ne 1 -or $record.repository -cne $Paths.owner -or
                $record.area -cne $Area -or $record.item -cne $Item -or $record.sha256 -cne $seal) {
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

function Remove-StorageStage([string]$Root, [string]$Item) {
    if ($Item -cnotmatch '^[a-f0-9]{32}$') { throw 'Select a valid staging transaction ID.' }
    $stage = Resolve-CirnetPath $Root ".cirnet/storage-staging/$Item"
    $marker = Resolve-CirnetPath $stage 'stage.json'
    $record = ConvertFrom-ContinuityJson (Read-ContinuityBytes $marker 4096) -UniqueProperties
    if ($record.schemaVersion -ne 1 -or $record.kind -cne 'cirnet-storage-stage' -or $record.id -cne $Item) {
        throw 'The staging transaction does not belong to CIRNET storage.'
    }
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
        [string]$Item, [string]$TargetRoot, [string]$ExpectedPreview, [switch]$ConfirmChange)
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
            $plan = New-StorageConfigurationPlan $Repository $Root
            $fingerprint = Get-ContinuityValueHash $plan
            if ($ConfirmChange) {
                if ($ExpectedPreview -cne $fingerprint) { throw 'The storage configuration preview changed.' }
                $pending = "$profile.$([guid]::NewGuid().ToString('N')).tmp"
                try {
                    Write-ContinuityNewFile $pending (ConvertTo-ContinuityBytes ([ordered]@{ schemaVersion=1; root=$plan.destination }))
                    [IO.File]::Move($pending, $profile, $true)
                }
                finally { [IO.File]::Delete($pending) }
            }
            return @{ plan = $plan; fingerprint = $fingerprint; applied = $ConfirmChange.IsPresent }
        }
        finally { if ($ConfirmChange) { $lease.Dispose() } }
    }

    $config = if ($Root) { @{ root = Resolve-CirnetStorageBase $Repository $Root; source = 'explicit' } }
        else { Get-CirnetStorageConfiguration $Repository }
    if ($Action -ceq 'Inspect') { return Get-StorageRootInfo $Repository $config $DiscoveryRoot }
    if (!$config) { throw 'Select or configure a CIRNET storage root first.' }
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
