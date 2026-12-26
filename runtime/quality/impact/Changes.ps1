function Get-ImpactRevisionType([string]$Root, [string]$ObjectId) {
    (Invoke-ContinuityGit $Root @('cat-file', '-t', $ObjectId)).Text.TrimEnd()
}

function Get-ImpactTree([string]$Root, [string]$Commit) {
    $tree = [Collections.Generic.Dictionary[string, object]]::new([StringComparer]::Ordinal)
    foreach ($entry in (Get-GitRecords (Invoke-ContinuityGit $Root @('ls-tree', '-rz', '--full-tree', $Commit)))) {
        if ($entry -cnotmatch '\A([0-7]{6}) (?:blob|commit) ([0-9a-f]+)\t([\s\S]+)\z') { throw 'Git returned an invalid tree entry.' }
        $tree.Add($Matches[3], @{ mode = $Matches[1]; objectId = $Matches[2] })
    }
    return ,$tree
}

function Get-ImpactChanges($Result, [string]$Source) {
    $items = @(Get-GitRecords $Result)
    $changes = [Collections.Generic.SortedDictionary[string, object]]::new([StringComparer]::Ordinal)
    for ($i = 0; $i -lt $items.Count; $i++) {
        if ($items[$i] -cnotmatch '\A:([0-7]{6}) ([0-7]{6}) ([0-9a-f]+) ([0-9a-f]+) ([ACDMRTUXB])([0-9]{1,3})?\z') {
            throw 'Git returned an invalid raw change record.'
        }
        $oldMode, $mode, $oldObject, $object, $status = $Matches[1], $Matches[2], $Matches[3], $Matches[4], $Matches[5]
        $end = $i + $(if ($status -cin @('R', 'C')) { 2 } else { 1 })
        if ($end -ge $items.Count) { throw 'Git returned an incomplete raw change record.' }
        $previous = if ($end -eq $i + 2) { $items[$i + 1] }
        $path = $items[$end]
        $changes.Add($path + [char]0 + $status, [ordered]@{
            status = $status; path = $path; previousPath = $previous; source = $Source
            previousMode = $oldMode; mode = $mode
            previousObjectId = if ($oldObject -cnotmatch '\A0+\z') { $oldObject }
            objectId = if ($object -cnotmatch '\A0+\z') { $object }
        })
        $i = $end
    }
    $changes.Values
}

function Get-ImpactOverlay($Repository, [string]$Commit, [string[]]$DiffOptions) {
    if ((Get-ContinuityHead $Repository) -cne $Commit) { throw 'The worktree overlay requires the selected candidate to equal HEAD.' }
    $root = $Repository.root
    $index = Get-ContinuityIndexEntries $root
    $tracked = @(foreach ($entry in (Get-GitRecords $index)) {
        $tab = $entry.IndexOf([char]9)
        if ($tab -lt 0) { throw 'Git returned an invalid index entry.' }
        $entry.Substring($tab + 1)
    })
    $untracked = Invoke-ContinuityGit $root @('ls-files', '--others', '--exclude-standard', '-z', '--')
    $untrackedPaths = @(Get-GitRecords $untracked)
    $flags = Invoke-ContinuityGit $root @('ls-files', '-v', '-z', '--')
    $hiddenPaths = @(foreach ($entry in (Get-GitRecords $flags)) {
        # Lowercase flags mean assume-unchanged. S means skip-worktree.
        if ($entry -cmatch '\A(?:[a-z]|S) ([\s\S]+)\z') { $Matches[1] }
    })
    Assert-NoGitFilters $root $tracked $untrackedPaths
    $staged = Invoke-ContinuityGit $root (@('diff', '--cached') + $DiffOptions + @($Commit, '--'))
    $unstaged = Invoke-ContinuityGit $root (@('diff') + $DiffOptions + @('--'))
    if ((Get-ContinuityIndexEntries $root).Text -cne $index.Text -or
        (Invoke-ContinuityGit $root @('ls-files', '-v', '-z', '--')).Text -cne $flags.Text -or
        (Invoke-ContinuityGit $root @('ls-files', '--others', '--exclude-standard', '-z', '--')).Text -cne $untracked.Text -or
        (Invoke-ContinuityGit $root (@('diff') + $DiffOptions + @('--'))).Text -cne $unstaged.Text -or
        (Get-ContinuityHead $Repository) -cne $Commit) {
        throw 'The worktree change inventory changed during planning. Retry with a stable worktree.'
    }
    @{
        hiddenPaths = $hiddenPaths
        changes = @(
            Get-ImpactChanges $staged 'staged'
            Get-ImpactChanges $unstaged 'unstaged'
            [Array]::Sort($untrackedPaths, [StringComparer]::Ordinal)
            foreach ($path in $untrackedPaths) {
                $mode = $null
                try {
                    $fullPath = Resolve-ContinuityFile $root $path -AllowLeafLink
                    $attributes = [IO.File]::GetAttributes($fullPath)
                    if ($attributes -band [IO.FileAttributes]::ReparsePoint) { $mode = '120000' }
                    elseif (-not ($attributes -band [IO.FileAttributes]::Directory)) { $mode = '100644' }
                } catch { }
                [ordered]@{
                    status = 'A'; path = $path; previousPath = $null; source = 'untracked'
                    previousMode = $null; mode = $mode; previousObjectId = $null; objectId = $null
                }
            }
        )
    }
}

function Get-ImpactOwner($Repository) {
    $origins = @(Get-ContinuityLocalOrigin $Repository)
    if ($origins.Count -eq 1) {
        if ($origins[0] -cmatch '\Ahttps://fixture\.invalid/[a-z0-9][a-z0-9-]*\z') { return 'fixture' }
        if ($origins[0] -match '\A(?:https://github\.com/|git@github\.com:|ssh://git@github\.com/)cirnetlab/(cirnet-[a-z0-9-]+)(?:\.git)?\z') {
            $owner = $Matches[1].ToLowerInvariant()
            # Preserve the owner ID used by evidence and coverage mappings before the rename.
            if ($owner -ceq 'cirnet-testing' -or $owner -ceq 'cirnet-devkit') { return 'cirnet-rules' }
            return $owner
        }
    }
    'unclassified-repository'
}
