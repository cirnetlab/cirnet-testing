# Called under the existing checkpoint lock. A stage records intent only.
function Get-WorkflowBlob($Repository, [string]$Revision, [string]$Path, [int]$Limit) {
    $tree = Invoke-ContinuityGit $Repository.root @('ls-tree','-l','-z',$Revision,'--',$Path)
    if ($tree.Text -cnotmatch '^100(?:644|755) blob ([a-f0-9]{40,64}) +([0-9]+)\t([^\x00]+)\x00\z' -or
        $Matches[3] -cne $Path -or [long]$Matches[2] -gt $Limit -or [long]$Matches[2] -lt 1) {
        throw "Missing or invalid workflow input '$Path' at '$Revision'."
    }
    $Matches[1]
}

function Update-WorkflowProgress($Repository, $Checkpoint, [string]$Progress, [string]$Profile,
    [string]$Revision, [string]$Stage, [string]$Expected) {
    $prefix = '<!-- devkit-workflow '
    $previous = if ($Checkpoint) { [string]$Checkpoint.Progress } else { '' }
    $marker = if ($previous.StartsWith($prefix, [StringComparison]::Ordinal)) { $previous.Split([char]10)[0].TrimEnd() } else { '' }
    if ($marker -and $Progress.StartsWith($marker, [StringComparison]::Ordinal)) {
        $Progress = $Progress.Substring($marker.Length).TrimStart([char[]]@(10,13))
    }
    if ($Progress.Contains($prefix)) { throw 'Workflow state is managed by the checkpoint transition.' }
    if (!$Stage) { return $marker + [char]10 + $Progress }
    if (($Checkpoint -and $Expected -cne $Checkpoint.State.checkpointId) -or
        $Revision -cnotmatch '^(?:[a-f0-9]{40}|[a-f0-9]{64})\z' -or
        $Profile -cnotmatch '^[a-z0-9][a-z0-9-]{0,63}\z' -or
        (!$marker -and $Revision -cne (Get-ContinuityHead $Repository))) {
        throw 'Review the exact checkpoint, profile ID and starting HEAD before advancing.'
    }
    $config = Get-WorkflowBlob $Repository $Revision "profiles/$Profile/knowledge.tsv" 16384
    $bytes = (Invoke-ContinuityGit $Repository.root @('cat-file','blob',$config) -RawOutput).Bytes
    $profileData = ConvertFrom-CirnetKnowledgeProfile ([Text.UTF8Encoding]::new($false,$true).GetString($bytes))
    $binding = $profileData.workspace
    if (!$binding) { throw 'This profile has no configured workflow.' }
    $definition = Get-WorkflowBlob $Repository $Revision $binding.path 1MB
    $basis = "$prefix$Profile $Revision $config $definition "
    $index = [Array]::IndexOf($binding.stages, $Stage)
    $current = -1
    if ($marker) {
        if (!$marker.StartsWith($basis, [StringComparison]::Ordinal)) { throw 'Workflow profile or revision changed.' }
        $current = [Array]::IndexOf($binding.stages, $marker.Substring($basis.Length).Replace(' -->',''))
        if ($current -lt 0) { throw 'Invalid checkpoint stage.' }
    }
    if ($index -lt 0 -or $index -lt $current -or $index -gt ($current + 1)) { throw 'Choose the current or next workflow stage.' }
    "$basis$Stage -->" + [char]10 + $Progress
}
