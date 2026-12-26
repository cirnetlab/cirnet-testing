function Get-KnowledgeProfile {
    if ($script:knowledgeProfile) { return $script:knowledgeProfile }
    $explicit = $options.Contains('knowledgeProfile')
    $id = if ($explicit) { $options['knowledgeProfile'] } else { 'default' }
    if ($id -isnot [string] -or $id -cnotmatch '^[a-z0-9][a-z0-9-]{0,63}\z') { throw 'Select a valid knowledge profile ID.' }
    $path = "profiles/$id/knowledge.tsv"
    $tree = Invoke-ContinuityGit $Repository @('ls-tree','-z',$Revision,'--',$path)
    if (!$tree.Text -and !$explicit) {
        $script:knowledgeProfile = @{ languages=[ordered]@{en='en';vi='vi'}; kinds=[ordered]@{
            policies='policies'; rules='rules'; skills='skills'; docs='docs' } }
    } elseif ($tree.Text -cnotmatch '^100(?:644|755) blob [a-f0-9]{40,64}\t[^\x00]+\x00\z') {
        throw "Knowledge profile '$id' is unavailable or invalid at local revision '$Revision'."
    } else {
        $script:knowledgeProfile = ConvertFrom-CirnetKnowledgeProfile (Read-Blob $path).text
    }
    $script:knowledgeProfile
}

function Get-ReferenceTitle([string]$Name) {
    $words = (($Name -creplace '^cirnet-', '') -replace '[-_]+', ' ').Trim()
    $title = [Globalization.CultureInfo]::InvariantCulture.TextInfo.ToTitleCase($words)
    [regex]::Replace($title, '\b(?:Api|Cad|Ci|Cli|Ui|Ux|Git|Readme)\b', {
        param($match)
        if ($match.Value -ceq 'Git') { 'Git' } else { $match.Value.ToUpperInvariant() }
    })
}

function Read-TechnicalReferences([string[]]$Paths) {
    $profile = Get-KnowledgeProfile
    $languages = $profile.languages
    if (!$Paths) {
        $Paths = @('AGENTS.md'; if ($languages.Contains('vi')) { "$($languages.vi)/AGENTS.md" }) + @(foreach ($root in $languages.Values) {
            foreach ($relative in $profile.kinds.Values) { "$root/$relative" }
        })
    }
    $tree = Invoke-ContinuityGit $Repository (@('ls-tree','-r','-l','-z',$Revision,'--') + $Paths)
    foreach ($record in (Get-GitRecords $tree)) {
        if ($record -cnotmatch '(?s)^100(?:644|755) blob ([a-f0-9]{40,64}) +(\d+)\t(.+)\z') { continue }
        $oid, $size, $path = $Matches[1], [long]$Matches[2], $Matches[3]
        if ($path -cnotmatch '^(?:[^/\\:\p{C}]+/)*[^/\\:\p{C}]+\.[mM][dD]\z' -or
            $path -cmatch '(?:^|/)\.\.?(?:/|$)') { continue }
        $language = if ($languages.Contains('vi') -and $path.StartsWith("$($languages.vi)/", [StringComparison]::Ordinal)) { 'vi' } else { 'en' }
        $key = if ($path -ceq 'AGENTS.md') { $path }
            elseif ($path.StartsWith("$($languages[$language])/", [StringComparison]::Ordinal)) { $path.Substring($languages[$language].Length + 1) }
            else { continue }
        $kind = if ($key -ceq 'AGENTS.md') { 'instructions' } else {
            foreach ($name in $profile.kinds.Keys) {
                if ($key.StartsWith("$($profile.kinds[$name])/", [StringComparison]::Ordinal)) { $name; break }
            }
        }
        if (!$kind) { continue }
        $category = $kind
        $legacy = if ($key -ceq 'AGENTS.md') { 'AGENTS.md' } elseif ($key -cin $referenceAliases.Keys) { $referenceAliases[$key] }
        $id = if ($legacy) { if ($language -ceq 'vi') { "vi-$legacy" } else { $legacy } } else { "reference:$path" }
        $parts = $key.Split('/')
        $groups = @()
        if ($parts.Length -gt 2) {
            for ($i = 1; $i -lt $parts.Length - 1; $i++) { $groups += Get-ReferenceTitle $parts[$i] }
        }
        $title = if ($key -ceq 'AGENTS.md') {
            if ($language -ceq 'vi') { 'Quy tắc chung cho Agent CIRNET' } else { 'CIRNET Common Agent Rules' }
        } elseif ($category -ceq 'skills' -and $parts[-1] -ceq 'SKILL.md' -and $groups.Count) {
            $groups[-1]
        } else { Get-ReferenceTitle ([IO.Path]::GetFileNameWithoutExtension($path)) }
        @{ id=$id; key=$key; title=$title; path=$path; category=$category; language=$language;
           available=$true; groups=$groups; oid=$oid; size=$size
           navigationIndex=($key -ceq "$($profile.kinds.skills)/README.md") }
    }
}

function Resolve-ReferenceDocument([string]$Id) {
    $languages = (Get-KnowledgeProfile).languages
    if (!$languages.Contains('vi') -and $Id.StartsWith('vi-', [StringComparison]::Ordinal)) { throw 'No translation root in the selected profile.' }
    if ($Id.StartsWith('reference:', [StringComparison]::Ordinal)) {
        $path = $Id.Substring(10)
    } elseif ($Id -cin @('AGENTS.md', 'vi-AGENTS.md')) {
        $path = if ($Id -ceq 'AGENTS.md') { 'AGENTS.md' } else { "$($languages.vi)/AGENTS.md" }
    } else {
        $lang = if ($Id.StartsWith('vi-', [StringComparison]::Ordinal)) { 'vi' } else { 'en' }
        $alias = if ($lang -ceq 'vi') { $Id.Substring(3) } else { $Id }
        $path = $null
        foreach ($key in $referenceAliases.Keys) {
            if ($alias -ceq $referenceAliases[$key]) { $path = "$($languages[$lang])/$key"; break }
        }
        if (!$path) { return }
    }
    if ($path -cnotmatch '^(?:[^/\\:\p{C}]+/)*[^/\\:\p{C}]+\.[mM][dD]\z' -or
        $path -cmatch '(?:^|/)\.\.?(?:/|$)') { throw 'Reference is outside the approved documentation scope.' }
    $row = Read-TechnicalReferences @($path) | Where-Object { $_.path -ceq $path -and $_.id -ceq $Id } | Select-Object -First 1
    if (!$row) { throw "Reference '$path' is unavailable at local revision '$Revision'." }
    $row.path
}

function Get-ArchiveDocuments($Import) {
    foreach ($item in $Import.files.Values) {
        $path = $item['destination']
        if ($path -cmatch '^(archive/|decisions/|known-issues/|reports/)[a-z0-9_./-]+\.md\z' -and
            $path -cnotmatch '(?:^|/)\.\.?(?:/|$)') { $item }
    }
}
