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
