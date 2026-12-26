Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function ConvertFrom-CirnetKnowledgeProfile([string]$Text) {
    if ($Text.Length -gt 16384) { throw 'Knowledge profile exceeds its size limit.' }
    $identifier = '^[a-z0-9]+(?:-[a-z0-9]+)*\z'
    $path = '^[a-zA-Z0-9_-]+(?:/[a-zA-Z0-9_-]+)*\z'
    $lines = @($Text -split '\r?\n' | Where-Object { $_ -ne '' -and !$_.StartsWith('#') })
    if ($lines.Count -lt 3 -or $lines[0] -cne "version`t1") { throw 'Unsupported knowledge profile version.' }
    $language = $lines[1].Split([char]9)
    if ($language.Count -ne 3 -or $language[0] -cne 'languages' -or
        $language[1] -cnotmatch $path -or $language[2] -cnotmatch $path -or $language[1] -ieq $language[2] -or
        $language[1].StartsWith("$($language[2])/", [StringComparison]::OrdinalIgnoreCase) -or
        $language[2].StartsWith("$($language[1])/", [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Expected two distinct non-overlapping repository-relative language roots.'
    }
    $kinds = [ordered]@{}
    $defaults = [Collections.Generic.List[string]]::new()
    foreach ($line in $lines[2..($lines.Count - 1)]) {
        $fields = $line.Split([char]9)
        if ($fields.Count -eq 3 -and $fields[0] -ceq 'kind' -and $fields[1] -cmatch $identifier -and
            $fields[2] -cmatch $path -and !$kinds.Contains($fields[1]) -and
            $fields[1] -cne 'instructions' -and
            !($kinds.Values | Where-Object { $_ -ieq $fields[2] -or $_.StartsWith("$($fields[2])/", [StringComparison]::OrdinalIgnoreCase) -or
                $fields[2].StartsWith("$_/", [StringComparison]::OrdinalIgnoreCase) })) {
            $kinds.Add($fields[1], $fields[2])
        } elseif ($fields.Count -eq 2 -and $fields[0] -ceq 'default-skill' -and
            $fields[1] -cmatch '^cirnet-[a-z0-9]+(?:-[a-z0-9]+)*\z' -and !$defaults.Contains($fields[1])) {
            $defaults.Add($fields[1])
        } else { throw "Invalid or duplicate knowledge profile row: '$($fields[0])'." }
    }
    if (!$kinds.Contains('skills')) { throw 'Knowledge profile must declare a skills directory.' }
    @{ languages = [ordered]@{ en=$language[1]; vi=$language[2] }; kinds=$kinds; defaultSkills=@($defaults.ToArray()) }
}

Export-ModuleMember -Function ConvertFrom-CirnetKnowledgeProfile
