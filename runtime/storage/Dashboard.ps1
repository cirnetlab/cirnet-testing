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
