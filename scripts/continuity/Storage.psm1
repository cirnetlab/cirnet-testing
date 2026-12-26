#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot 'Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'Checkpoint.psm1')
Import-Module (Join-Path $PSScriptRoot 'Artifacts.psm1')

. (Join-Path $PSScriptRoot '../../runtime/storage/Inventory.ps1')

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

. (Join-Path $PSScriptRoot '../../runtime/storage/Dashboard.ps1')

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

. (Join-Path $PSScriptRoot '../../runtime/storage/Transfer.ps1')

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
