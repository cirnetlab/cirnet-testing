#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot 'Repository.psm1')
Import-Module (Join-Path $PSScriptRoot 'Checkpoint.psm1')

$script:artifactMarker = '.cirnet-artifact-session.json'
$script:sessionPattern = '^(?:cirnet|netcircuit)-[a-zA-Z0-9]+\z'
$script:purposePattern = '^[a-z0-9][a-z0-9-]{0,63}\z'
$script:taskKeyPattern = '^[0-9a-f]{32}\z'

function Get-CirnetArtifactParent($Repository, $Configuration, [switch]$Shared) {
    if (!$Shared) { return Get-CirnetStorageNamespace $Repository $Configuration artifacts }
    $parent = Resolve-CirnetPath $Configuration.root '.cirnet-build-output/cirnet-shared-repository'
    Assert-CirnetStoragePath $Repository $parent
    $parent
}

function Read-ArtifactSession([string]$Directory) {
    if ((Split-Path -Leaf $Directory) -cnotmatch $script:sessionPattern) { throw 'Invalid artifact session name.' }
    $marker = Resolve-CirnetPath $Directory $script:artifactMarker
    $bytes = Read-ContinuityBytes $marker 16384
    $record = ConvertFrom-ContinuityJson $bytes -UniqueProperties
    if ($record['version'] -ne 2 -or $record['directory'] -cne $Directory -or
        $record['context'] -isnot [Collections.IDictionary] -or $record.context['version'] -ne 1 -or
        $record.context['roots'] -isnot [array] -or !$record.context.roots.Count -or
        $record.context['owner'] -isnot [string] -or
        $record['id'] -cnotmatch '^[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}\z' -or
        $record['purpose'] -cnotmatch $script:purposePattern -or
        ($record.Contains('taskKey') -and $record['taskKey'] -cnotmatch $script:taskKeyPattern)) {
        throw 'Invalid artifact ownership marker.'
    }
    @{ record = $record; sha256 = Get-CirnetPayloadHash $bytes }
}

function New-ArtifactSession([string]$Parent, [string]$Directory, $Context, [string]$TaskKey, [string]$Purpose) {
    $null = [IO.Directory]::CreateDirectory($Parent)
    $id = [guid]::NewGuid().ToString()
    $stage = Resolve-CirnetPath $Parent ".artifact-$id"
    $marker = Resolve-CirnetPath $stage $script:artifactMarker
    $null = [IO.Directory]::CreateDirectory($stage)
    try {
        $record = [ordered]@{ version = 2; directory = $Directory; context = $Context }
        if ($TaskKey) { $record.taskKey = $TaskKey }
        $record.id = $id
        $record.createdAt = [datetime]::UtcNow.ToString('o')
        $record.purpose = $Purpose
        Write-ContinuityNewFile $marker (ConvertTo-ContinuityBytes $record)
        try { [IO.Directory]::Move($stage, $Directory) }
        catch [IO.IOException] { if (![IO.Directory]::Exists($Directory)) { throw } }
    }
    finally {
        if ([IO.Directory]::Exists($stage)) {
            [IO.File]::Delete($marker)
            [IO.Directory]::Delete($stage)
        }
    }
}

function Get-CirnetArtifactWorkspace {
    param($Repository, [string[]]$RelatedRepository, [string]$Purpose = 'build', [string]$TaskKey,
        [string]$Session, [switch]$Create, [switch]$RequireExisting)
    if ($Purpose -cnotmatch $script:purposePattern) { throw 'Invalid artifact purpose.' }
    if ($TaskKey -and $env:CIRNET_ARTIFACTS_TASK_KEY -and $TaskKey -cne $env:CIRNET_ARTIFACTS_TASK_KEY) {
        throw 'CIRNET_ARTIFACTS_TASK_KEY differs from the selected Task Key.'
    }
    if (!$TaskKey) { $TaskKey = $env:CIRNET_ARTIFACTS_TASK_KEY }
    if ($TaskKey -and $TaskKey -cnotmatch $script:taskKeyPattern) { throw 'Invalid artifact Task Key.' }
    if ($Session -and $env:CIRNET_ARTIFACTS_SESSION -and
        (Resolve-CirnetRoot $Session) -cne (Resolve-CirnetRoot $env:CIRNET_ARTIFACTS_SESSION)) {
        throw 'CIRNET_ARTIFACTS_SESSION differs from the selected artifact session.'
    }
    if (!$Session) { $Session = $env:CIRNET_ARTIFACTS_SESSION }

    $configuration = Get-CirnetStorageConfiguration $Repository
    if (!$configuration) { throw 'Configure CIRNET_STORAGE or select a saved Storage root before allocating build output.' }
    $inherited = if ($env:CIRNET_ARTIFACTS_CONTEXT) {
        $record = ConvertFrom-ContinuityJson ([Text.Encoding]::UTF8.GetBytes($env:CIRNET_ARTIFACTS_CONTEXT)) -UniqueProperties
        if ($record -isnot [Collections.IDictionary] -or $record['roots'] -isnot [array] -or !$record['roots'].Count) {
            throw 'CIRNET_ARTIFACTS_CONTEXT must identify the artifact owner and repository set.'
        }
        $record
    }
    if ($inherited -and !$RelatedRepository) { $RelatedRepository = $inherited['roots'] }
    $participants = @($Repository; foreach ($path in $RelatedRepository) { Get-ContinuityRepository $path })
    $roots = [string[]]@($participants.root | Sort-Object -Unique -CaseSensitive)
    [Array]::Sort($roots, [StringComparer]::Ordinal)
    foreach ($checkout in $participants) { $null = Get-CirnetRepositoryId $checkout }
    $parent = Get-CirnetArtifactParent $Repository $configuration -Shared:($roots.Count -gt 1)
    $context = [ordered]@{ version = 1; owner = "git:$($Repository.root)"; roots = $roots }
    $identity = Get-ContinuityValueHash @{ context = $context; taskKey = [string]$TaskKey; purpose = $Purpose }
    if ($roots.Count -gt 1) {
        $legacyParent = Resolve-CirnetPath $configuration.root 'cirnet-testing-storage/shared-builds'
        $name = "cirnet-$($identity.Substring(0,20))"
        $legacySession = Resolve-CirnetPath $legacyParent $name
        $newSession = Resolve-CirnetPath $parent $name
        if (($Session -and (Split-Path -Parent (Resolve-CirnetRoot $Session)) -ceq $legacyParent) -or
            (!$Session -and [IO.Directory]::Exists($legacySession) -and ![IO.Directory]::Exists($newSession))) {
            $parent = $legacyParent
        }
    }
    foreach ($checkout in $participants) { Assert-CirnetStoragePath $checkout $parent }

    if ($env:CIRNET_ARTIFACTS_DIR -and (Resolve-CirnetRoot $env:CIRNET_ARTIFACTS_DIR) -cne $parent) {
        throw 'CIRNET_ARTIFACTS_DIR differs from the resolved artifact namespace.'
    }
    if ($inherited -and (Get-ContinuityValueHash $inherited) -cne (Get-ContinuityValueHash $context)) {
        throw 'CIRNET_ARTIFACTS_CONTEXT differs from the resolved artifact owner or repository set.'
    }
    $directory = if ($Session) { Resolve-CirnetRoot $Session }
        else { Resolve-CirnetPath $parent "cirnet-$($identity.Substring(0,20))" }
    if ((Split-Path -Parent $directory) -cne $parent) { throw 'The selected artifact session is outside its resolved namespace.' }
    Assert-CirnetStoragePath $Repository $directory
    if ($Create -and !$Session -and ![IO.Directory]::Exists($directory)) {
        New-ArtifactSession $parent $directory $context $TaskKey $Purpose
    }
    $ownership = if ($Session -or $Create -or $RequireExisting -or [IO.Directory]::Exists($directory)) {
        Read-ArtifactSession $directory
    }
    if ($ownership) {
        $record = $ownership.record
        if ((Get-ContinuityValueHash $record.context) -cne (Get-ContinuityValueHash $context) -or
            [string]$record['taskKey'] -cne [string]$TaskKey -or (!$Session -and $record['purpose'] -cne $Purpose)) {
            throw 'The artifact session belongs to a different repository set, task or purpose.'
        }
    }
    $paths = [ordered]@{
        cargoTarget = Resolve-CirnetPath $directory 'cargo-target'
        cmakeBuild = Resolve-CirnetPath $directory 'cmake-build'
        cache = Resolve-CirnetPath $directory 'cache'
        scratch = Resolve-CirnetPath $directory 'scratch'
        logs = Resolve-CirnetPath $directory 'logs'
    }
    foreach ($path in $paths.Values) { Assert-CirnetStoragePath $Repository $path }
    if ($Create) {
        foreach ($path in $paths.Values) { $null = [IO.Directory]::CreateDirectory($path) }
    }
    $environment = [ordered]@{
        CIRNET_ARTIFACTS_DIR = $parent
        CIRNET_ARTIFACTS_SESSION = $directory
        CIRNET_ARTIFACTS_TASK_KEY = [string]$TaskKey
        CIRNET_ARTIFACTS_CONTEXT = ConvertTo-Json -InputObject $context -Compress
        CARGO_TARGET_DIR = $paths.cargoTarget
        CARGO_BUILD_BUILD_DIR = $paths.cargoTarget
        XDG_CACHE_HOME = $paths.cache
        npm_config_cache = $paths.cache
        TEMP = $paths.scratch
        TMP = $paths.scratch
        TMPDIR = $paths.scratch
    }
    if ($configuration.source -cne 'profile') { $environment[$configuration.source] = $configuration.root }
    foreach ($name in @('DIR','SESSION','CONTEXT')) {
        $environment["NETCIRCUIT_ARTIFACTS_$name"] = $environment["CIRNET_ARTIFACTS_$name"]
    }
    @{
        root = $configuration.root; source = $configuration.source; parent = $parent; directory = $directory
        context = $context; taskKey = [string]$TaskKey; purpose = $Purpose
        markerSha256 = if ($ownership) { $ownership.sha256 }
        paths = $paths; environment = $environment
    }
}

function Get-CirnetArtifactFixtureBase {
    Resolve-CirnetRoot (Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName
}

function Assert-CirnetArtifactFixturePath([string]$Path) {
    $temp = Get-CirnetArtifactFixtureBase
    $directory = Resolve-CirnetRoot $Path
    if ($directory -eq $temp -or !(Test-ContinuityInside $temp $directory) -or ![IO.Directory]::Exists($directory)) {
        throw 'An isolated fixture requires an existing directory below the OS temporary directory.'
    }
}

function Get-CirnetArtifactVerificationStores($Repository, $Configuration) {
    foreach ($parent in @((Get-CirnetArtifactParent $Repository $Configuration),
                         (Get-CirnetArtifactParent $Repository $Configuration -Shared),
                         (Resolve-CirnetPath $Configuration.root 'cirnet-testing-storage/shared-builds'))) {
        if (![IO.Directory]::Exists($parent)) { continue }
        foreach ($entry in ([IO.DirectoryInfo]::new($parent).EnumerateDirectories() | Select-Object -First 4096)) {
            if ($entry.Name -cnotmatch $script:sessionPattern -or $entry.Attributes -band [IO.FileAttributes]::ReparsePoint) { continue }
            try {
                $ownership = Read-ArtifactSession $entry.FullName
                if ($ownership.record.context.owner -cne "git:$($Repository.root)") { continue }
                $store = Resolve-CirnetPath $entry.FullName 'verification/v1'
                if ([IO.Directory]::Exists($store)) { $store }
            }
            catch { continue }
        }
    }
}

Export-ModuleMember -Function Get-CirnetArtifactWorkspace, Get-CirnetArtifactParent, Get-CirnetArtifactVerificationStores,
    Get-CirnetArtifactFixtureBase, Assert-CirnetArtifactFixturePath
