Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function ConvertFrom-CirnetKnowledgeProfile([string]$Text) {
    if ([Text.Encoding]::UTF8.GetByteCount($Text) -gt 16384) { throw 'Knowledge profile exceeds its size limit.' }
    $identifier = '^(?=.{1,64}\z)[a-z0-9]+(?:-[a-z0-9]+)*\z'
    $path = '^(?!(?:[^/]+/)*(?i:con|prn|aux|nul|com[1-9]|lpt[1-9])(?:/|\z))[a-zA-Z0-9_-]+(?:/[a-zA-Z0-9_-]+)*\z'
    $lines = @($Text -split '\r?\n' | Where-Object { $_ -ne '' -and !$_.StartsWith('#') })
    if ($lines.Count -lt 3 -or $lines[0] -cne "version`t1") { throw 'Unsupported knowledge profile version.' }
    $language = $lines[1].Split([char]9)
    if ($language.Count -eq 2 -and $language[0] -ceq 'languages' -and $language[1] -cmatch $path) {
        $roots = [ordered]@{ en=$language[1] }
    } elseif ($language.Count -ne 3 -or $language[0] -cne 'languages' -or
        $language[1] -cnotmatch $path -or $language[2] -cnotmatch $path -or $language[1] -ieq $language[2] -or
        $language[1].StartsWith("$($language[2])/", [StringComparison]::OrdinalIgnoreCase) -or
        $language[2].StartsWith("$($language[1])/", [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Expected one or two non-overlapping repository-relative language roots.'
    } else { $roots = [ordered]@{ en=$language[1]; vi=$language[2] } }
    $kinds = [ordered]@{}
    $defaults = [Collections.Generic.List[string]]::new()
    $binding = $null
    $stages = [Collections.Generic.List[string]]::new()
    foreach ($line in $lines[2..($lines.Count - 1)]) {
        $fields = $line.Split([char]9)
        if ($fields.Count -eq 3 -and $fields[0] -ceq 'kind' -and $fields[1] -cmatch $identifier -and
            $fields[2] -cmatch $path -and !$kinds.Contains($fields[1]) -and
            $fields[1] -cne 'instructions' -and
            !($kinds.Values | Where-Object { $_ -ieq $fields[2] -or $_.StartsWith("$($fields[2])/", [StringComparison]::OrdinalIgnoreCase) -or
                $fields[2].StartsWith("$_/", [StringComparison]::OrdinalIgnoreCase) })) {
            $kinds.Add($fields[1], $fields[2])
        } elseif ($fields.Count -eq 5 -and $fields[0] -ceq 'workspace' -and !$binding -and
            $fields[1] -cin @('selected','registry') -and $fields[2] -ceq 'toolchains' -and $fields[3] -ceq 'pinned' -and
            $fields[4] -cmatch $identifier -and $fields[4] -cmatch $path) {
            $binding = @{ repositories=$fields[1]; provider=$fields[2]; resolution=$fields[3]; workflow=$fields[4] }
        } elseif ($fields.Count -eq 2 -and $fields[0] -ceq 'stage' -and $binding -and
            $fields[1] -cmatch $identifier -and !$stages.Contains($fields[1])) {
            $stages.Add($fields[1])
        } elseif ($fields.Count -eq 2 -and $fields[0] -ceq 'default-skill' -and
            $fields[1].Length -le 64 -and $fields[1] -cmatch '^cirnet-[a-z0-9]+(?:-[a-z0-9]+)*\z' -and !$defaults.Contains($fields[1])) {
            $defaults.Add($fields[1])
        } else { throw "Invalid or duplicate knowledge profile row: '$($fields[0])'." }
    }
    if (!$kinds.Contains('skills')) { throw 'Knowledge profile must declare a skills directory.' }
    if ($binding) {
        if (!$kinds.Contains('workflows') -or $stages.Count -lt 2) { throw 'Workspace requires workflows and at least two distinct stages.' }
        $binding.path = "$($roots.en)/$($kinds.workflows)/$($binding.workflow).md"
        $binding.stages = $stages.ToArray()
    }
    @{ languages = $roots; kinds=$kinds; defaultSkills=@($defaults.ToArray()); workspace=$binding }
}

Export-ModuleMember -Function ConvertFrom-CirnetKnowledgeProfile
