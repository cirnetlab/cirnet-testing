Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot 'OperationalPackage.psm1')

$script:Utf8 = [Text.UTF8Encoding]::new($false, $true)
$script:BeginMarker = '<!-- CIRNET TOOLKIT BEGIN -->'
$script:EndMarker = '<!-- CIRNET TOOLKIT END -->'
$script:ClaudeImport = '@cirnet/AGENTS.md'
# Format 1 bundles predate configurable defaults.
$script:Format1DefaultSkills = 'cirnet-implementation', 'cirnet-debugging', 'cirnet-verification'

function Get-CirnetInstallLayout {
    param([string]$Agent, [string]$HomeRoot, [string]$CodexHome)

    $homePath = if ($HomeRoot) { Resolve-CirnetRoot -Path $HomeRoot } else { Resolve-CirnetRoot -Path $HOME }
    $clientPath = $homePath
    $baselineScope = 'home'
    $common = $null
    switch ($Agent) {
        'Codex' {
            $clientPath = if ($CodexHome) { Resolve-CirnetRoot -Path $CodexHome }
            elseif (-not $HomeRoot -and $env:CODEX_HOME) { Resolve-CirnetRoot -Path $env:CODEX_HOME }
            else { Resolve-CirnetPath -Root $homePath -Relative '.codex' }
            $baselineScope = 'client'
            $baseline = 'AGENTS.md'
            $skills = '.agents/skills'
            $otherSkills = @(@{ Scope = 'client'; Path = 'skills' })
            $otherRules = @(@{ Scope = 'client'; Path = 'AGENTS.override.md' })
        }
        'Claude' {
            $baseline = '.claude/CLAUDE.md'
            $common = '.claude/cirnet/AGENTS.md'
            $skills = '.claude/skills'
            $otherSkills = @()
            $otherRules = @()
        }
        'Antigravity' {
            $baseline = '.gemini/AGENTS.md'
            $skills = '.gemini/config/skills'
            $otherSkills = @(
                @{ Scope = 'home'; Path = '.gemini/antigravity-cli/skills' },
                @{ Scope = 'home'; Path = '.gemini/skills' }
            )
            $otherRules = @(
                @{ Scope = 'home'; Path = '.gemini/GEMINI.md' },
                @{ Scope = 'home'; Path = '.gemini/config/AGENTS.md' },
                @{ Scope = 'home'; Path = '.gemini/config/GEMINI.md' }
            )
        }
    }
    if ($Agent -ne 'Codex' -and $CodexHome) { throw '-CodexHome applies only to Codex.' }
    $id = $Agent.ToLowerInvariant()
    [pscustomobject]@{
        Agent = $id; Home = $homePath; Client = $clientPath
        Baseline = $baseline; BaselineScope = $baselineScope; Common = $common; Skills = $skills
        OtherRules = $otherRules; OtherSkills = $otherSkills
        State = ".cirnet-toolkit/$id/state.json"; Backups = ".cirnet-toolkit/$id/backups"
    }
}

function Get-TargetPath($Layout, [string]$Scope, [string]$Relative) {
    $root = if ($Scope -ceq 'client') { $Layout.Client } else { $Layout.Home }
    Resolve-CirnetPath -Root $root -Relative $Relative
}

function Read-FileBytes([string]$Path) {
    if ([IO.Directory]::Exists($Path)) { throw "Conflict: expected a file at $Path." }
    if ([IO.File]::Exists($Path)) { return ,([IO.File]::ReadAllBytes($Path)) }
}

function Get-BytesHash([AllowNull()][byte[]]$Bytes) {
    if ($null -eq $Bytes) { return $null }
    $sha256 = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha256.ComputeHash($Bytes)).Replace('-', '').ToLowerInvariant() }
    finally { $sha256.Dispose() }
}

function ConvertFrom-FileJson([byte[]]$Bytes, [string]$Path, [int[]]$Formats = @(1)) {
    try {
        $data = $script:Utf8.GetString($Bytes) | ConvertFrom-Json -AsHashtable
        if ($data -isnot [Collections.IDictionary] -or $data['format'] -isnot [long] -or $data['format'] -notin $Formats) {
            throw 'Invalid format.'
        }
        return $data
    } catch { throw "Invalid CIRNET metadata at ${Path}: $_" }
}

function Enter-CirnetInstallGuard {
    param([int]$TimeoutSeconds)

    # Use one OS-owned mutex for install layouts, including nested or shared roots.
    # A process can die before its finally block. The OS then releases the mutex.
    $name = 'CIRNET.Toolkit.InstallRestore.v1'
    if ($IsWindows) { $name = 'Global\' + $name }
    $mutex = [Threading.Mutex]::new($false, $name)
    try {
        try { $acquired = $mutex.WaitOne([TimeSpan]::FromSeconds($TimeoutSeconds)) }
        catch [Threading.AbandonedMutexException] { $acquired = $true }
        if (-not $acquired) {
            throw "Timed out after $TimeoutSeconds seconds waiting for the CIRNET install transaction guard. Retry after the other operation finishes."
        }
        return $mutex
    } catch {
        $mutex.Dispose()
        throw
    }
}

function ConvertTo-FileJson($Data) {
    return ,$script:Utf8.GetBytes(($Data | ConvertTo-Json -Depth 8) + "`n")
}

function Test-OwnedRelative($Layout, [string]$Relative) {
    if ($Layout.Agent -ceq 'operational-windows-x64') {
        return $Relative.StartsWith('app/', [StringComparison]::Ordinal) -and
            (Test-CirnetOperationalPath $Relative.Substring(4))
    }
    if ($Layout.Common -and $Relative -ceq $Layout.Common) { return $true }
    $prefix = [regex]::Escape($Layout.Skills)
    return $Relative -cmatch "^$prefix/cirnet-[a-z0-9]+(?:-[a-z0-9]+)*/.+$"
}

function Read-Ownership($Layout, [byte[]]$Bytes, [string]$Path) {
    $owned = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
    if ($null -eq $Bytes) { return $owned }
    $data = ConvertFrom-FileJson $Bytes $Path
    if ($data['agent'] -isnot [string] -or $data['agent'] -cne $Layout.Agent -or $data['files'] -isnot [array]) {
        throw "Invalid CIRNET ownership metadata at $Path."
    }
    foreach ($record in $data['files']) {
        if ($record -isnot [Collections.IDictionary] -or $record['relative'] -isnot [string] -or
            -not (Test-OwnedRelative $Layout $record['relative']) -or -not (Test-OptionalHash $record['hash']) -or
            $null -eq $record['hash'] -or
            -not $owned.TryAdd($record['relative'], $record['hash'])) {
            throw "Invalid or duplicate ownership record at $Path."
        }
        [void](Get-TargetPath $Layout 'home' $record['relative'])
    }
    return $owned
}

function Get-ManagedBlock([byte[]]$Bytes, [string]$Path) {
    try { $text = if ($null -eq $Bytes) { '' } else { $script:Utf8.GetString($Bytes) } }
    catch { throw "Conflict: expected UTF-8 in $Path. $_" }
    if ($text.Contains("`0")) { throw "Conflict: binary instruction file at $Path." }
    $bom = ''
    if ($text.StartsWith([string][char]0xfeff, [StringComparison]::Ordinal)) {
        $bom = $text.Substring(0, 1)
        $text = $text.Substring(1)
    }
    $candidates = @([regex]::Matches($text, '(?im)^[^\r\n]*<!--\s*/?CIRNET TOOLKIT[^\r\n]*'))
    $begin = [regex]::Match($text, '(?m)^' + [regex]::Escape($script:BeginMarker) + '(\r?\n)')
    $end = [regex]::Match($text, '(?m)^' + [regex]::Escape($script:EndMarker) + '(?=\r?$)')
    if ($candidates.Count -eq 0) {
        $newline = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }
        $separator = if ($text.Length -eq 0) { '' }
        elseif ($text.EndsWith("`n", [StringComparison]::Ordinal)) { $newline }
        else { $newline + $newline }
        return [pscustomobject]@{ Present = $false; Before = $bom + $text + $separator; After = $newline; Body = ''; Newline = $newline; Outside = $text }
    }
    if ($candidates.Count -ne 2 -or -not $begin.Success -or -not $end.Success -or $begin.Index -ge $end.Index) {
        throw "Conflict: malformed or duplicate CIRNET block in $Path."
    }
    $bodyStart = $begin.Index + $begin.Length
    $body = $text.Substring($bodyStart, $end.Index - $bodyStart).TrimEnd("`r", "`n")
    $before = $text.Substring(0, $begin.Index)
    $after = $text.Substring($end.Index + $end.Length)
    [pscustomobject]@{
        Present = $true; Before = $bom + $before; After = $after; Body = $body
        Newline = $begin.Groups[1].Value; Outside = $before + $after
    }
}

function Format-ManagedBlock($Block, [string]$Body) {
    $newline = $Block.Newline
    $managed = $Body.TrimEnd("`r", "`n") -replace '\r?\n', $newline
    $text = $Block.Before + $script:BeginMarker + $newline + $managed + $newline + $script:EndMarker + $Block.After
    return ,$script:Utf8.GetBytes($text)
}

function Assert-ClaudeAdapter($Block, [string]$Path, [string]$Target) {
    if ($Block.Present -and $Block.Body -cne $script:ClaudeImport) {
        throw "Conflict: the CIRNET block in $Path does not contain the expected Claude import."
    }
    foreach ($match in [regex]::Matches($Block.Outside, '(?m)(?:^|\s)@((?:\\ |[^\s`])+)')) {
        $candidate = $match.Groups[1].Value.Replace('\ ', ' ')
        if ($candidate -notmatch 'AGENTS\.md$') { continue }
        if ($candidate.StartsWith('~/')) {
            # The adapter lives under .claude, one level below the selected home.
            $candidate = '../' + $candidate.Substring(2)
        }
        try { $resolved = [IO.Path]::GetFullPath($candidate.Replace('\', '/'), [IO.Path]::GetDirectoryName($Path)) }
        catch { continue }
        if ([string]::Equals($resolved, $Target, [StringComparison]::OrdinalIgnoreCase)) {
            throw "Conflict: duplicate or unowned CIRNET import in $Path."
        }
    }
}

function New-Change([string]$Scope, [string]$Relative, [string]$Path, [byte[]]$Before, [byte[]]$After) {
    [pscustomobject]@{
        Scope = $Scope; Relative = $Relative; Path = $Path; Before = $Before; After = $After
        BeforeHash = Get-BytesHash $Before; AfterHash = Get-BytesHash $After
        Stage = $null; Undo = $null; ReceiptIndex = -1
    }
}

function Write-ScopeWarnings($Layout, [string[]]$Skills) {
    foreach ($location in $Layout.OtherRules) {
        try { $path = Get-TargetPath $Layout $location.Scope $location.Path }
        catch { Write-Warning "Could not inspect additional instruction source $($location.Path): $_"; continue }
        if ([IO.File]::Exists($path)) { Write-Warning "Another instruction source may affect discovery or precedence: $path" }
    }
    $primary = @{ Scope = 'home'; Path = $Layout.Skills }
    foreach ($location in (@($primary) + $Layout.OtherSkills)) {
        try { $path = Get-TargetPath $Layout $location.Scope $location.Path }
        catch {
            if ($location -eq $primary) { throw }
            Write-Warning "Could not inspect additional skill scope $($location.Path): $_"
            continue
        }
        if (-not [IO.Directory]::Exists($path)) { continue }
        foreach ($directory in Get-ChildItem -LiteralPath $path -Directory -Force) {
            if ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                Write-Warning "Linked skill may affect name resolution: $($directory.FullName)"
                continue
            }
            $name = $directory.Name
            $skill = Join-Path $directory.FullName 'SKILL.md'
            if ($location -eq $primary -and $name -in $Skills) { continue }
            if ($name -in ('implementation', 'debugging', 'verification')) {
                Write-Warning "Review legacy skill ownership before migrating: $($directory.FullName)"
            }
            if ([IO.File]::Exists($skill) -and -not (([IO.File]::GetAttributes($skill)) -band [IO.FileAttributes]::ReparsePoint)) {
                $header = [regex]::Match([IO.File]::ReadAllText($skill), '\A---\r?\n(?:(?!^---\r?$)[\s\S])*?^name:[ \t]*["'']?([a-z0-9-]+)["'']?[ \t]*\r?$', 'Multiline')
                if ($header.Success) { $name = $header.Groups[1].Value }
            }
            if ($name -in $Skills) { Write-Warning "A skill with the same name may also be discovered: $skill" }
        }
    }
}

function Test-ContainedPath([string]$Root, [string]$Path) {
    $relative = [IO.Path]::GetRelativePath($Root, $Path).Replace('\', '/')
    return ($relative -ne '..' -and -not $relative.StartsWith('../') -and -not [IO.Path]::IsPathRooted($relative))
}

function Get-CirnetOperationalLayout {
    param([Parameter(Mandatory)][string]$InstallRoot)
    if (!$IsWindows -or [Runtime.InteropServices.RuntimeInformation]::OSArchitecture -ne 'X64') {
        throw 'Operational installation currently requires Windows x64.'
    }
    $root = Resolve-CirnetRoot -Path $InstallRoot
    [pscustomobject]@{
        Agent = 'operational-windows-x64'; Home = $root; Client = $root
        Baseline = ''; BaselineScope = 'home'
        State = '.cirnet-operational/state.json'; Backups = '.cirnet-operational/backups'
    }
}

function Get-CirnetOperationalInstallPlan {
    param([string]$Source, [string]$ManifestSha256, $Layout, [switch]$CheckPending)
    $bundle = Read-CirnetOperationalPackage -Source $Source -ManifestSha256 $ManifestSha256
    if ((Test-ContainedPath $bundle.Root $Layout.Home) -or (Test-ContainedPath $Layout.Home $bundle.Root)) {
        throw 'Operational installation and package roots must not overlap.'
    }
    $state = Get-TargetPath $Layout 'home' $Layout.State
    if ($CheckPending) { Assert-TransactionMarkers @($state) }
    $beforeState = Read-FileBytes $state
    $owned = Read-Ownership $Layout $beforeState $state
    $entries = [Collections.Generic.List[object]]::new()
    $expected = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
    $app = Get-TargetPath $Layout 'home' 'app'
    if ([IO.Directory]::Exists($app)) {
        foreach ($item in Get-ChildItem -LiteralPath $app -Force -Recurse) {
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Operational installation contains a reparse point: '$($item.FullName)'."
            }
            if ($item.PSIsContainer) { continue }
            $relative = [IO.Path]::GetRelativePath($Layout.Home, $item.FullName).Replace('\', '/')
            if (!$owned.ContainsKey($relative)) { throw "Operational installation contains an unowned file: '$relative'." }
        }
    }
    foreach ($path in $bundle.Files.Keys) { $expected.Add("app/$path", $bundle.Files[$path]) }
    foreach ($relative in (@($expected.Keys) + @($owned.Keys) | Sort-Object -Unique)) {
        $target = Get-TargetPath $Layout 'home' $relative
        $before = Read-FileBytes $target
        if ((Get-BytesHash $before) -cne $owned[$relative]) { throw "Operational installation ownership differs at '$relative'." }
        $after = $null
        if ($expected.ContainsKey($relative)) {
            $path = Resolve-CirnetPath -Root $bundle.Root -Relative $relative.Substring(4)
            $after = Read-FileBytes $path
            if ((Get-BytesHash $after) -cne $expected[$relative]) { throw "Operational package changed while reading '$path'." }
        }
        $entries.Add((New-Change 'home' $relative $target $before $after))
    }
    $files = @(foreach ($relative in ($expected.Keys | Sort-Object -CaseSensitive)) {
        [ordered]@{ relative = $relative; hash = $expected[$relative] }
    })
    $afterState = ConvertTo-FileJson ([ordered]@{ format = 1; agent = $Layout.Agent; files = $files })
    $entries.Add((New-Change 'home' $Layout.State $state $beforeState $afterState))
    [pscustomobject]@{ Layout = $Layout; Entries = $entries; Manifest = $bundle.Manifest }
}

function Get-CirnetInstallPlan {
    param([string]$Source, $Layout, [AllowEmptyCollection()][string[]]$Skills, [switch]$CheckPending)

    $bundle = Read-CirnetBundle -Source $Source
    if ($null -eq $Skills) {
        $Skills = if ($bundle.Manifest.format -eq 2) { @($bundle.Manifest.defaultSkills) } else { $script:Format1DefaultSkills }
    }
    $selected = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($name in $Skills) {
        if ($name -cnotmatch '^cirnet-[a-z0-9]+(?:-[a-z0-9]+)*$' -or -not $selected.Add($name)) {
            throw "Invalid or duplicate selected skill: '$name'."
        }
        if ("skills/$name/SKILL.md" -cnotin $bundle.Manifest.files.path) { throw "Skill '$name' is absent from the bundle." }
    }
    Write-ScopeWarnings $Layout $Skills
    $statePath = Get-TargetPath $Layout 'home' $Layout.State
    $baseline = Get-TargetPath $Layout $Layout.BaselineScope $Layout.Baseline
    if ($CheckPending) { Assert-TransactionMarkers @($statePath, $baseline) }
    $stateBytes = Read-FileBytes $statePath
    $owned = Read-Ownership $Layout $stateBytes $statePath
    $entries = [Collections.Generic.List[object]]::new()
    $sourcePath = Resolve-CirnetPath -Root $bundle.Root -Relative 'AGENTS.md'
    $commonBytes = Read-FileBytes $sourcePath
    $commonHash = ($bundle.Manifest.files | Where-Object path -CEQ 'AGENTS.md').sha256
    if ((Get-BytesHash $commonBytes) -cne $commonHash) { throw "Bundle changed while reading $sourcePath." }
    $baselineBytes = Read-FileBytes $baseline
    $block = Get-ManagedBlock $baselineBytes $baseline
    $body = $script:Utf8.GetString($commonBytes)
    if ($body.Contains("`0") -or $body.StartsWith([string][char]0xfeff, [StringComparison]::Ordinal) -or
        $body -match '<!--\s*/?CIRNET TOOLKIT') {
        throw "Invalid baseline text or reserved managed block markers in $sourcePath."
    }
    $payload = [ordered]@{}
    if ($Layout.Common) {
        $commonPath = Get-TargetPath $Layout 'home' $Layout.Common
        Assert-ClaudeAdapter $block $baseline $commonPath
        $payload[$Layout.Common] = $commonBytes
        $body = $script:ClaudeImport
    }
    $entries.Add((New-Change $Layout.BaselineScope $Layout.Baseline $baseline $baselineBytes (Format-ManagedBlock $block $body)))

    foreach ($name in $Skills) {
        $relative = "$($Layout.Skills)/$name"
        $skillPath = Get-TargetPath $Layout 'home' $relative
        if ($CheckPending) { Assert-TransactionMarkers @((Get-TargetPath $Layout 'home' "$relative/SKILL.md")) }
        if ([IO.File]::Exists($skillPath)) { throw "Conflict: expected a skill directory at $skillPath." }
        if ([IO.Directory]::Exists($skillPath) -and -not $owned.ContainsKey("$relative/SKILL.md")) {
            $unowned = Get-ChildItem -LiteralPath $skillPath -Force -Recurse | Where-Object {
                -not $_.PSIsContainer -or ($_.Attributes -band [IO.FileAttributes]::ReparsePoint)
            } | Select-Object -First 1
            if ($unowned) { throw "Conflict: existing skill directory has no CIRNET ownership record: $skillPath" }
        }
    }
    foreach ($file in $bundle.Manifest.files) {
        $parts = $file.path.Split('/', 3)
        if ($parts.Count -lt 3 -or $parts[0] -cne 'skills' -or -not $selected.Contains($parts[1])) { continue }
        $path = Resolve-CirnetPath -Root $bundle.Root -Relative $file.path
        $bytes = Read-FileBytes $path
        if ((Get-BytesHash $bytes) -cne $file.sha256) { throw "Bundle changed while reading $path." }
        $payload["$($Layout.Skills)/$($parts[1])/$($parts[2])"] = $bytes
    }
    foreach ($relative in $owned.Keys) {
        if ($relative.StartsWith("$($Layout.Skills)/", [StringComparison]::Ordinal) -and
            $selected.Contains($relative.Split('/')[$Layout.Skills.Split('/').Count]) -and -not $payload.Contains($relative)) {
            Write-Warning "Previously installed resource is absent from the selected bundle and was retained: $relative"
        }
    }
    foreach ($relative in $payload.Keys) {
        $path = Get-TargetPath $Layout 'home' $relative
        $before = Read-FileBytes $path
        if ($null -ne $before -and (-not $owned.ContainsKey($relative) -or (Get-BytesHash $before) -cne $owned[$relative])) {
            throw "Conflict: existing file has no matching CIRNET ownership hash: $path"
        }
        $entry = New-Change 'home' $relative $path $before $payload[$relative]
        $entries.Add($entry)
        $owned[$relative] = $entry.AfterHash
    }
    if ($owned.Count -gt 0) {
        $files = @(foreach ($relative in ($owned.Keys | Sort-Object -CaseSensitive)) { [ordered]@{ relative = $relative; hash = $owned[$relative] } })
        $newState = ConvertTo-FileJson ([ordered]@{ format = 1; agent = $Layout.Agent; files = $files })
        $entries.Add((New-Change 'home' $Layout.State $statePath $stateBytes $newState))
    }
    $paths = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($entry in $entries) {
        if (-not $paths.Add($entry.Path) -or (Test-ContainedPath $bundle.Root $entry.Path)) {
            throw "Conflict: overlapping destination or bundle path: $($entry.Path)"
        }
    }
    $backupRoot = Get-TargetPath $Layout 'home' $Layout.Backups
    if (Test-ContainedPath $bundle.Root $backupRoot) { throw "Conflict: backup location overlaps bundle path: $backupRoot" }
    [pscustomobject]@{ Layout = $Layout; Entries = $entries; Manifest = $bundle.Manifest }
}

function Show-CirnetInstallPlan {
    param($Plan, [string]$Action)
    Write-Host "$Action for $($Plan.Layout.Agent) under $($Plan.Layout.Home)"
    foreach ($entry in $Plan.Entries) {
        $status = if ($entry.BeforeHash -ceq $entry.AfterHash) { 'unchanged' }
        elseif ($null -eq $entry.BeforeHash) { 'create' }
        elseif ($null -eq $entry.AfterHash) { 'remove' }
        else { 'replace' }
        Write-Host "  $status $($entry.Path)"
    }
}

function Assert-Unchanged($Layout, $Entry) {
    $path = Get-TargetPath $Layout $Entry.Scope $Entry.Relative
    if ((Get-BytesHash (Read-FileBytes $path)) -cne $Entry.BeforeHash) {
        throw "Conflict: destination changed since planning: $path"
    }
}

function Save-CirnetInstall {
    param($Plan, [object[]]$Changes)

    $layout = $Plan.Layout
    Assert-TransactionMarkers @($Plan.Entries.Path)
    if ($Changes.Count -eq 0) { return }
    foreach ($entry in $Plan.Entries) { Assert-Unchanged $layout $entry }
    $id = [guid]::NewGuid().ToString('N')
    $backup = Get-TargetPath $layout 'home' "$($layout.Backups)/$id"
    $receipt = Get-TargetPath $layout 'home' "$($layout.Backups)/$id/receipt.json"
    $marker = $null
    try {
        $receiptHash = Write-InstallBackup $Plan $Changes $backup $receipt $id
        Write-Host "Backup receipt $receipt"
        $marker = New-TransactionMarker $receipt $receiptHash
        Invoke-CirnetChanges -Layout $layout -Changes $Changes -StageId $id -BeforeWrite {
            Write-TransactionMarkers $Changes $marker
        }
        Clear-TransactionMarkers $Changes $marker
    } catch {
        $cause = $_
        if ($null -ne $marker) {
            try {
                foreach ($entry in $Changes) { Assert-Unchanged $layout $entry }
                Assert-NoTransactionArtifacts $Changes
                Clear-TransactionMarkers $Changes $marker
            } catch { Write-Warning "Pending transaction data retained for '$receipt': $_" }
        }
        throw "Install failed. Backup receipt destination was '$receipt'. $cause"
    }
    if ($layout.Agent -ceq 'operational-windows-x64') {
        Write-Host 'Installed the CIRNET Windows operational package.'
        return [pscustomobject]@{ Backup = $receipt; InstallRoot = $layout.Home; Revision = $Plan.Manifest.revision }
    }
    Write-Host 'Installed selected CIRNET rules and skills.'
}

function Write-InstallBackup($Plan, [object[]]$Changes, [string]$Backup, [string]$Receipt, [string]$Id) {
    $layout = $Plan.Layout
    [void][IO.Directory]::CreateDirectory((Resolve-CirnetRoot -Path $Backup))
    $baseline = if ($layout.Baseline) { Get-TargetPath $layout $layout.BaselineScope $layout.Baseline }
    $records = @(for ($index = 0; $index -lt $Changes.Count; $index++) {
        $entry = $Changes[$index]
        $oldFile = if ($null -ne $entry.Before) { Write-BackupCopy $Backup "file-$index.bin" $entry.Before $entry.BeforeHash }
        $afterFile = if ($entry.Path -ceq $baseline -or
            ($entry.Scope -ceq 'home' -and $entry.Relative -ceq $layout.State)) {
            Write-BackupCopy $Backup "after-$index.bin" $entry.After $entry.AfterHash
        }
        [ordered]@{
            scope = $entry.Scope; relative = $entry.Relative; before = $entry.BeforeHash
            after = $entry.AfterHash; backup = $oldFile; after_backup = $afterFile
        }
    })
    $data = [ordered]@{
        format = 2; id = $Id; agent = $layout.Agent; home = $layout.Home; client = $layout.Client
        version = $Plan.Manifest.version; revision = $Plan.Manifest.revision; dirty = $Plan.Manifest.dirty; files = $records
    }
    $receiptBytes = ConvertTo-FileJson $data
    $hash = Get-BytesHash $receiptBytes
    $null = Write-BackupCopy $Backup 'receipt.next' $receiptBytes $hash
    $digest = $script:Utf8.GetBytes($hash)
    $null = Write-BackupCopy $Backup 'receipt.sha256' $digest (Get-BytesHash $digest)
    Move-TransactionFile (Resolve-CirnetPath -Root $backup -Relative 'receipt.next') (Resolve-CirnetRoot -Path $Receipt)
    return $hash
}

function Write-BackupCopy([string]$Backup, [string]$Name, [byte[]]$Bytes, [string]$Hash) {
    $path = Resolve-CirnetPath -Root $Backup -Relative $Name
    Write-NewFile $path $Bytes
    if ((Get-CirnetHash -Path $path) -cne $Hash) { throw "Backup hash mismatch at $path." }
    return $Name
}

function Get-TransactionMarker([string]$Target) {
    $name = [IO.Path]::GetFileName($target).ToUpperInvariant()
    $key = Get-BytesHash ($script:Utf8.GetBytes($name))
    Resolve-CirnetPath -Root ([IO.Path]::GetDirectoryName($target)) -Relative ".cirnet-pending-$key.json"
}

function New-TransactionMarker([string]$Receipt, [string]$Hash) {
    ConvertTo-FileJson ([ordered]@{ format = 1; receipt = $Receipt; hash = $Hash })
}

function Assert-TransactionMarkers([string[]]$Targets, [byte[]]$Allowed) {
    $allowedHash = Get-BytesHash $Allowed
    foreach ($target in $Targets) {
        $path = Get-TransactionMarker $target
        foreach ($captured in Get-CapturedPaths $path 'retired') {
            Assert-ArtifactHash $captured $allowedHash
        }
        $bytes = Read-FileBytes $path
        if ($null -eq $bytes -or (Get-BytesHash $bytes) -ceq $allowedHash) { continue }
        $record = ConvertFrom-FileJson $bytes $path
        throw "Pending CIRNET transaction at '$path'. Resolve receipt '$($record['receipt'])' before changing '$target'."
    }
}

function Write-TransactionMarkers([object[]]$Entries, [byte[]]$Marker) {
    foreach ($entry in $Entries) {
        $path = Get-TransactionMarker $entry.Path
        if (-not [IO.File]::Exists($path)) {
            $name = '.cirnet-' + [guid]::NewGuid().ToString('N') + '.next'
            $stage = Resolve-CirnetPath -Root ([IO.Path]::GetDirectoryName($path)) -Relative $name
            $hash = Get-BytesHash $Marker
            try {
                Write-NewFile $stage $Marker
                if ((Get-CirnetHash -Path $stage) -cne $hash) { throw "Pending marker staging hash mismatch at $stage." }
                Move-TransactionFile $stage $path
            } finally { Clear-KnownArtifact (Resolve-CirnetRoot -Path $stage) $hash }
        }
        Assert-TransactionMarkers @($entry.Path) $Marker
    }
}

function Clear-TransactionMarkers([object[]]$Entries, [byte[]]$Marker) {
    $hash = Get-BytesHash $Marker
    $artifacts = @(foreach ($entry in $Entries) { @{ Path = Get-TransactionMarker $entry.Path; Hash = $hash } })
    Clear-TransactionArtifacts $artifacts
}

function Test-OptionalHash($Value) {
    return ($null -eq $Value -or ($Value -is [string] -and $Value -cmatch '^[0-9a-f]{64}\z'))
}

function Get-CirnetRestorePlan {
    param($Layout, [string]$Backup, [switch]$RecoverInterrupted)

    $receipt = Resolve-CirnetRoot -Path $Backup
    $relativeReceipt = [IO.Path]::GetRelativePath($Layout.Home, $receipt).Replace('\', '/')
    if ($relativeReceipt -cnotmatch ('^' + [regex]::Escape($Layout.Backups) + '/([0-9a-f]{32})/receipt\.json\z')) {
        throw "Backup must be a receipt inside $($Layout.Home)/$($Layout.Backups)."
    }
    $id = $Matches[1]
    $receiptBytes = Read-FileBytes $receipt
    if ($null -eq $receiptBytes) { throw "Backup receipt missing at $receipt." }
    $data = ConvertFrom-FileJson $receiptBytes $receipt @(1, 2)
    $backupRoot = [IO.Path]::GetDirectoryName($receipt)
    $digestPath = Resolve-CirnetPath -Root $backupRoot -Relative 'receipt.sha256'
    $marker = $null
    if ($data['format'] -eq 2) {
        $digest = Read-FileBytes $digestPath
        $hash = Get-BytesHash $receiptBytes
        $digestHash = Get-BytesHash ($script:Utf8.GetBytes($hash))
        if ($data['id'] -isnot [string] -or $data['id'] -cne $id -or (Get-BytesHash $digest) -cne $digestHash) {
            throw "Backup receipt integrity check failed at $receipt."
        }
        $marker = New-TransactionMarker $receipt $hash
    } elseif ($RecoverInterrupted -or [IO.File]::Exists($digestPath)) {
        throw "Interrupted recovery requires an integrity-checked format 2 backup receipt at $receipt."
    }
    if ($data['agent'] -isnot [string] -or $data['agent'] -cne $Layout.Agent -or
        $data['home'] -isnot [string] -or $data['home'] -cne $Layout.Home -or
        $data['client'] -isnot [string] -or $data['client'] -cne $Layout.Client -or
        $data['version'] -isnot [string] -or $data['version'] -cnotmatch '^\d+\.\d+\.\d+(?:-[a-zA-Z0-9.-]+)?\z' -or
        $data['revision'] -isnot [string] -or $data['revision'] -cnotmatch '^[0-9a-f]{40}\z' -or
        $data['dirty'] -isnot [bool] -or $data['files'] -isnot [array] -or $data['files'].Count -eq 0) {
        throw "Invalid backup receipt or root mismatch at $receipt."
    }
    $entries = [Collections.Generic.List[object]]::new()
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $backupFiles = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $installedState = $null
    $stateEntryRecorded = $false
    for ($index = 0; $index -lt $data['files'].Count; $index++) {
        $record = $data['files'][$index]
        if ($record -isnot [Collections.IDictionary] -or $record['scope'] -isnot [string] -or $record['relative'] -isnot [string] -or
            -not $record.Contains('before') -or -not (Test-OptionalHash $record['before']) -or
            -not $record.Contains('after') -or -not (Test-OptionalHash $record['after']) -or
            ($null -eq $record['after'] -and ($Layout.Agent -cne 'operational-windows-x64' -or $null -eq $record['before']))) {
            throw "Invalid backup record $index in $receipt."
        }
        $scope = $record['scope']
        $relative = $record['relative']
        $baseline = $scope -ceq $Layout.BaselineScope -and $relative -ceq $Layout.Baseline
        $owned = $scope -ceq 'home' -and (Test-OwnedRelative $Layout $relative)
        $state = $scope -ceq 'home' -and $relative -ceq $Layout.State
        if (-not ($baseline -or $owned -or $state)) { throw "Invalid backup destination '$relative' in $receipt." }
        $target = Get-TargetPath $Layout $scope $relative
        if (-not $seen.Add($target)) { throw "Duplicate backup destination $target." }
        $current = Read-FileBytes $target
        $currentHash = Get-BytesHash $current
        $interrupted = $null
        if ($IsWindows -and $RecoverInterrupted -and $null -eq $currentHash -and $null -ne $record['before']) {
            $interrupted = Find-InterruptedReplacement $target $id $index $marker $record['before'] $record['after']
        }
        if ($null -eq $interrupted -and $currentHash -cne $record['after'] -and
            (-not $RecoverInterrupted -or $currentHash -cne $record['before'])) {
            throw "Restore conflict: file matches neither an allowed state nor the required installation hash: $target"
        }
        $previous = $null
        if ($null -ne $record['before']) {
            if ($record['backup'] -isnot [string] -or $record['backup'] -cnotmatch '^file-[0-9]+\.bin\z' -or
                -not $backupFiles.Add($record['backup'])) {
                throw "Invalid or repeated backup file name in record $index at $receipt."
            }
            $file = Resolve-CirnetPath -Root $backupRoot -Relative $record['backup']
            $previous = Read-FileBytes $file
            if ((Get-BytesHash $previous) -cne $record['before']) { throw "Missing or corrupt backup at $file." }
        } elseif ($null -ne $record['backup']) { throw "Unexpected backup file name in record $index at $receipt." }
        $installed = $current
        if ($data['format'] -eq 2) {
            if ($baseline -or $state) {
                if ($record['after_backup'] -cne "after-$index.bin") { throw "Invalid intended-state copy in record $index at $receipt." }
                $installedPath = Resolve-CirnetPath -Root $backupRoot -Relative $record['after_backup']
                $installed = Read-FileBytes $installedPath
                if ((Get-BytesHash $installed) -cne $record['after']) { throw "Missing or corrupt intended-state backup at $installedPath." }
            } elseif ($null -ne $record['after_backup']) { throw "Unexpected intended-state copy in record $index at $receipt." }
        }
        if ($baseline) {
            $installedBlock = Get-ManagedBlock $installed $target
            $previousBlock = Get-ManagedBlock $previous $target
            $expected = Format-ManagedBlock $previousBlock $installedBlock.Body
            if (-not $installedBlock.Present -or (Get-BytesHash $expected) -cne $record['after']) {
                throw "Invalid backup: restore would change bytes outside the managed block in $target."
            }
        }
        if ($state) {
            $stateEntryRecorded = $true
            $installedState = $installed
            $previousState = $previous
        }
        $entry = New-Change $scope $relative $target $current $previous
        $entry.ReceiptIndex = $index
        $entry | Add-Member -NotePropertyMembers @{
            InstallHash = $record['after']; PreviousHash = $record['before']; Interrupted = $interrupted
        }
        $entries.Add($entry)
    }
    $statePath = Get-TargetPath $Layout 'home' $Layout.State
    if (-not $stateEntryRecorded) {
        $installedState = Read-FileBytes $statePath
        $previousState = $installedState
    }
    $installedOwnership = Read-Ownership $Layout $installedState $statePath
    $previousOwnership = Read-Ownership $Layout $previousState $statePath
    $changes = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($entry in $entries) {
        if ($entry.Scope -cne 'home' -or -not (Test-OwnedRelative $Layout $entry.Relative)) { continue }
        if ($installedOwnership[$entry.Relative] -cne $entry.InstallHash -or
            ($null -ne $entry.PreviousHash -and $previousOwnership[$entry.Relative] -cne $entry.PreviousHash)) {
            throw "Backup conflicts with ownership records for $($entry.Path)."
        }
        $changes.Add($entry.Relative, $entry)
    }
    foreach ($relative in (@($installedOwnership.Keys) + @($previousOwnership.Keys) | Sort-Object -Unique)) {
        if ($installedOwnership[$relative] -cne $previousOwnership[$relative] -and -not $changes.ContainsKey($relative)) {
            throw "Backup omits a file whose ownership would change: $relative"
        }
    }
    [pscustomobject]@{ Layout = $Layout; Entries = $entries; Id = $id; Marker = $marker }
}

function Save-CirnetRestore {
    param($Plan, [switch]$RecoverInterrupted)

    $layout = $Plan.Layout
    $marker = $Plan.Marker
    if ($RecoverInterrupted) { Assert-TransactionMarkers @($Plan.Entries.Path) $marker }
    else { Assert-TransactionMarkers @($Plan.Entries.Path) }
    foreach ($entry in $Plan.Entries) { Assert-Unchanged $layout $entry }
    if ($RecoverInterrupted) {
        Clear-ReceiptArtifacts $Plan
    }
    $changes = @($Plan.Entries | Where-Object { $_.BeforeHash -cne $_.AfterHash })
    if ($changes.Count -gt 0) {
        try {
            if ($null -ne $marker) {
                Invoke-CirnetChanges -Layout $layout -Changes $changes -StageId "$($Plan.Id)-restore" -BeforeWrite {
                    Write-TransactionMarkers $changes $marker
                }
            } else { Invoke-CirnetChanges -Layout $layout -Changes $changes }
        } catch {
            $cause = $_
            if (-not $RecoverInterrupted -and $null -ne $marker) {
                try {
                    foreach ($entry in $changes) { Assert-Unchanged $layout $entry }
                    Assert-NoTransactionArtifacts $changes
                    Clear-TransactionMarkers $Plan.Entries $marker
                } catch { Write-Warning "Pending restore transaction data retained: $_" }
            }
            throw $cause
        }
    }
    if ($null -ne $marker) { Clear-TransactionMarkers $Plan.Entries $marker }
}

function Clear-ReceiptArtifacts($Plan) {
    $artifacts = @(foreach ($entry in $Plan.Entries) {
        $index = $entry.ReceiptIndex
        Get-ChangeArtifacts (Get-StagingPaths $entry "$($Plan.Id)-$index") $entry.PreviousHash $entry.InstallHash
        Get-ChangeArtifacts (Get-StagingPaths $entry "$($Plan.Id)-restore-$index") $entry.InstallHash $entry.PreviousHash
    })
    $interrupted = @($Plan.Entries | Where-Object { $null -ne $_.Interrupted })
    if ($interrupted.Count -gt 0) {
        # Keep the only proof of an interrupted publication until the expected
        # bytes are back at the public path. A move cannot clobber a new file.
        Assert-TransactionArtifacts $artifacts
        foreach ($entry in $interrupted) {
            $path = Get-TargetPath $Plan.Layout $entry.Scope $entry.Relative
            $source = Resolve-CirnetRoot -Path $entry.Interrupted.Path
            Move-TransactionFile $source $path
            $bytes = Read-FileBytes $path
            if ((Get-BytesHash $bytes) -cne $entry.Interrupted.Hash) {
                throw "Conflict: restored capture changed during recovery at '$path'."
            }
            $entry.Before = $bytes
            $entry.BeforeHash = $entry.Interrupted.Hash
        }
    }
    Clear-TransactionArtifacts $artifacts
}

function Find-InterruptedReplacement([string]$Target, [string]$Id, [int]$Index, [byte[]]$Marker, [string]$Previous, [string]$Installed) {
    if ($null -eq $Marker -or (Get-BytesHash (Read-FileBytes (Get-TransactionMarker $Target))) -cne (Get-BytesHash $Marker)) { return }
    $entry = @{ Path = $Target }
    $install = Get-StagingPaths $entry "$Id-$Index"
    $restore = Get-StagingPaths $entry "$Id-restore-$Index"
    $captures = @(
        @{ Undo = $install.Undo; Role = 'displaced'; Hash = $Previous }
        @{ Undo = $install.Undo; Role = 'rollback'; Hash = $Installed }
        @{ Undo = $restore.Undo; Role = 'displaced'; Hash = $Installed }
        @{ Undo = $restore.Undo; Role = 'rollback'; Hash = $Previous }
    )
    foreach ($capture in $captures) {
        foreach ($path in Get-CapturedPaths $capture.Undo $capture.Role) {
            if ((Get-BytesHash (Read-FileBytes $path)) -ceq $capture.Hash) { return @{ Path = $path; Hash = $capture.Hash } }
        }
    }
}

function Get-CapturedPaths([string]$Path, [string]$Role) {
    $parent = [IO.Path]::GetDirectoryName($Path)
    if (-not [IO.Directory]::Exists($parent)) { return }
    $prefix = "$([IO.Path]::GetFileName($Path)).$Role-"
    $pattern = '^(' + [regex]::Escape($prefix) + '[0-9a-f]{32}'
    if ($Role -cne 'retired') { $pattern += '(?:\.publish)?' }
    $pattern += ')'
    if ($Role -cne 'retired') { $pattern += '(?:\.retired-[0-9a-f]{32})?' }
    $names = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($candidate in [IO.Directory]::EnumerateFileSystemEntries($parent, "$prefix*")) {
        if ([IO.Path]::GetFileName($candidate) -cmatch ($pattern + '\z') -and $names.Add($Matches[1])) {
            Resolve-CirnetPath -Root $parent -Relative $Matches[1]
        }
    }
}

function New-CapturePath([string]$Path, [string]$Role) {
    $name = "$([IO.Path]::GetFileName($Path)).$Role-$([guid]::NewGuid().ToString('N'))"
    Resolve-CirnetPath -Root ([IO.Path]::GetDirectoryName($Path)) -Relative $name
}

function Invoke-UnixRename([string]$Source, [string]$Destination, [switch]$Exchange) {
    if (-not ('Cirnet.Distribution.UnixTransactionRename' -as [type])) {
        Add-Type -TypeDefinition @'
using System.Runtime.InteropServices;

namespace Cirnet.Distribution
{
    public static class UnixTransactionRename
    {
        [DllImport("libc", EntryPoint = "renameat2", SetLastError = true)]
        private static extern int RenameAt2(int sourceDirectory,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string source, int destinationDirectory,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string destination, uint flags);

        [DllImport("libc", EntryPoint = "renamex_np", SetLastError = true)]
        private static extern int RenameDarwin([MarshalAs(UnmanagedType.LPUTF8Str)] string source,
            [MarshalAs(UnmanagedType.LPUTF8Str)] string destination, uint flags);

        public static int Rename(string source, string destination, bool exchange)
        {
            const int workingDirectory = -100;
            const uint noReplace = 1;
            const uint exchangePaths = 2;
            const uint darwinExclusive = 4;
            int result = RuntimeInformation.IsOSPlatform(OSPlatform.OSX)
                ? RenameDarwin(source, destination, exchange ? exchangePaths : darwinExclusive)
                : RenameAt2(workingDirectory, source, workingDirectory, destination,
                exchange ? exchangePaths : noReplace);
            return result == 0 ? 0 : Marshal.GetLastWin32Error();
        }
    }
}
'@
    }
    $errorCode = [Cirnet.Distribution.UnixTransactionRename]::Rename($Source, $Destination, [bool]$Exchange)
    if ($errorCode -ne 0) {
        $reason = [ComponentModel.Win32Exception]::new($errorCode).Message
        throw "Atomic transaction rename failed from '$Source' to '$Destination' (errno ${errorCode}: $reason)."
    }
}

function Move-TransactionFile([string]$Source, [string]$Destination) {
    if ($IsLinux -or $IsMacOS) { Invoke-UnixRename $Source $Destination }
    else { [IO.File]::Move($Source, $Destination) }
}

function Replace-TransactionFile([string]$Source, [string]$Destination, [string]$Capture) {
    if ($IsLinux -or $IsMacOS) {
        # On Linux .NET backs up the destination separately from overwriting it.
        # Exchange both names atomically using a capture that recovery can find.
        Move-TransactionFile $Source $Capture
        Invoke-UnixRename $Capture $Destination -Exchange
    } elseif ($IsWindows) {
        # ReplaceFile preserves destination metadata but can overwrite a new
        # file between its two renames. Use it only on private siblings.
        $publication = Resolve-CirnetRoot -Path "$Capture.publish"
        Move-TransactionFile $Destination $publication
        [IO.File]::Replace($Source, $publication, $Capture, $false)
        Move-TransactionFile $publication $Destination
    } else { [IO.File]::Replace($Source, $Destination, $Capture, $false) }
}

function Get-ChangeArtifacts($Paths, $BeforeHash, $AfterHash) {
    if (-not $Paths.Stage) { return }
    $stageHash = if ($null -eq $AfterHash) { Get-BytesHash ([byte[]]::new(0)) } else { $AfterHash }
    @{ Path = $Paths.Stage; Hash = $stageHash }
    @{ Path = $Paths.Undo; Hash = $BeforeHash }
    # A Unix exchange can be interrupted while its capture contains either
    # the prepared input or the displaced output. Both hashes are in the receipt.
    foreach ($path in Get-CapturedPaths $Paths.Undo 'displaced') {
        $hash = if ($IsLinux -or $IsMacOS -or $path.EndsWith('.publish')) { @($BeforeHash, $AfterHash) } else { $BeforeHash }
        @{ Path = $path; Hash = $hash }
    }
    foreach ($path in Get-CapturedPaths $Paths.Undo 'rollback') {
        $hash = if ($IsLinux -or $IsMacOS -or $path.EndsWith('.publish')) { @($BeforeHash, $AfterHash) } else { $AfterHash }
        @{ Path = $path; Hash = $hash }
    }
}

function Assert-ArtifactHash([string]$Path, $Hash) {
    $actual = Get-BytesHash (Read-FileBytes $Path)
    if ($null -ne $actual -and $actual -cnotin @($Hash)) {
        throw "Conflict: transaction artifact has unexpected bytes and was retained: $Path"
    }
}

function Assert-NoTransactionArtifacts([object[]]$Changes) {
    $artifacts = @(foreach ($entry in $Changes) { Get-ChangeArtifacts $entry $entry.BeforeHash $entry.AfterHash })
    Assert-NoArtifacts $artifacts
}

function Assert-NoArtifacts([object[]]$Artifacts) {
    foreach ($artifact in $Artifacts) {
        Assert-ArtifactHash $artifact.Path $null
        foreach ($path in Get-CapturedPaths $artifact.Path 'retired') { Assert-ArtifactHash $path $null }
    }
}

function Assert-TransactionArtifacts([object[]]$Artifacts) {
    # An existing conflict blocks cleanup of the entire receipt or transaction.
    foreach ($artifact in $Artifacts) {
        Assert-ArtifactHash $artifact.Path $artifact.Hash
        foreach ($path in Get-CapturedPaths $artifact.Path 'retired') { Assert-ArtifactHash $path $artifact.Hash }
    }
}

function Clear-TransactionArtifacts([object[]]$Artifacts) {
    Assert-TransactionArtifacts $Artifacts
    foreach ($artifact in $Artifacts) { Clear-KnownArtifact $artifact.Path $artifact.Hash }
    Assert-NoArtifacts $Artifacts
}

function Clear-KnownArtifact([string]$Path, $Hash) {
    $captured = @(Get-CapturedPaths $Path 'retired')
    $actual = Get-BytesHash (Read-FileBytes (Resolve-CirnetRoot -Path $Path))
    if ($null -ne $actual) {
        if ($actual -cnotin @($Hash)) { throw "Conflict: transaction artifact has unexpected bytes and was retained: $Path" }
        # Rename without overwrite, then validate the bytes actually removed.
        # The receipt can discover the capture if cleanup is interrupted.
        $retired = New-CapturePath $Path 'retired'
        Move-TransactionFile $Path $retired
        $captured += $retired
    }
    foreach ($retired in $captured) {
        Assert-ArtifactHash (Resolve-CirnetRoot -Path $retired) $Hash
        [IO.File]::Delete($retired)
    }
}

function Write-NewFile([string]$Path, [byte[]]$Bytes) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try { $stream.Write($Bytes, 0, $Bytes.Length); $stream.Flush($true) }
    finally { $stream.Dispose() }
}

function Get-StagingPaths($Entry, [string]$Token) {
    $parent = [IO.Path]::GetDirectoryName($Entry.Path)
    [pscustomobject]@{
        Undo = Resolve-CirnetPath -Root $parent -Relative ".cirnet-$Token.undo"
        Stage = Resolve-CirnetPath -Root $parent -Relative ".cirnet-$Token.stage"
    }
}

function Initialize-Change($Layout, $Entry, $CreatedDirectories, [string]$Token) {
    Assert-Unchanged $Layout $Entry
    $parent = [IO.Path]::GetDirectoryName($Entry.Path)
    $missing = [Collections.Generic.Stack[string]]::new()
    for ($part = $parent; -not [IO.Directory]::Exists($part); $part = [IO.Path]::GetDirectoryName($part)) {
        [void](Resolve-CirnetRoot -Path $part)
        $missing.Push($part)
    }
    foreach ($part in $missing) {
        [void][IO.Directory]::CreateDirectory($part)
        $CreatedDirectories.Add($part)
    }
    if ($null -ne $Entry.Before) {
        $file = [IO.File]::Open($Entry.Path, 'Open', 'ReadWrite', 'ReadWrite, Delete')
        $file.Dispose()
    }
    $paths = Get-StagingPaths $Entry $Token
    $Entry.Stage = $paths.Stage
    $Entry.Undo = $paths.Undo
    if ([IO.File]::Exists($paths.Undo) -or [IO.Directory]::Exists($paths.Undo)) {
        throw "Rollback destination already exists at $($paths.Undo)."
    }
    $bytes = $Entry.After
    if ($null -eq $bytes) { $bytes = [byte[]]::new(0) }
    Write-NewFile $paths.Stage $bytes
    if ((Get-CirnetHash -Path $Entry.Stage) -cne (Get-BytesHash $bytes)) { throw "Staging hash mismatch at $($Entry.Stage)." }
}

function Set-Change($Entry) {
    if ($null -eq $Entry.After) { Move-TransactionFile $Entry.Path $Entry.Undo }
    elseif ($null -eq $Entry.Before) { Move-TransactionFile $Entry.Stage $Entry.Path }
    else {
        # File.Replace can overwrite its backup path. Publish that backup
        # without overwrite so a file that appeared at .undo stays intact.
        $displaced = New-CapturePath $Entry.Undo 'displaced'
        Replace-TransactionFile $Entry.Stage $Entry.Path $displaced
        Move-TransactionFile $displaced $Entry.Undo
    }
}

function Assert-ReplacedBytes($Layout, $Entry) {
    if ($null -eq $Entry.Before) { return }
    $undo = Resolve-CirnetRoot -Path $Entry.Undo
    $hash = Get-BytesHash (Read-FileBytes $undo)
    if ($hash -ceq $Entry.BeforeHash) { return }

    # The move can race an editor between the last hash read and the write.
    # The rollback copy identifies the actual bytes displaced by the write.
    $path = Get-TargetPath $Layout $Entry.Scope $Entry.Relative
    if ($null -ne $hash -and (Get-BytesHash (Read-FileBytes $path)) -ceq $Entry.AfterHash) {
        Restore-DisplacedFile $Entry $path $undo $hash
        throw "Conflict: destination changed during the write; external bytes were restored at $path."
    }
    throw "Conflict: could not confirm which bytes were replaced at '$path'. Inspect rollback copy '$undo'."
}

function Restore-DisplacedFile($Entry, [string]$Path, [string]$Undo, [string]$UndoHash) {
    if ($null -eq $Entry.After) { Move-TransactionFile $Undo $Path }
    else {
        $captured = New-CapturePath $Undo 'rollback'
        Replace-TransactionFile $Undo $Path $captured
        Assert-RollbackCapture $captured $Entry.AfterHash
    }
    if ((Get-BytesHash (Read-FileBytes $Path)) -cne $UndoHash) {
        throw "Conflict: the restored destination '$Path' does not match the rollback copy. Inspect the pending transaction."
    }
}

function Assert-RollbackCapture([string]$Path, [string]$Hash) {
    if ((Get-BytesHash (Read-FileBytes (Resolve-CirnetRoot -Path $Path))) -cne $Hash) {
        throw "Conflict: destination changed during rollback. Inspect captured bytes at '$Path'."
    }
}

function Undo-Change($Layout, $Entry) {
    $path = Get-TargetPath $Layout $Entry.Scope $Entry.Relative
    $hash = Get-BytesHash (Read-FileBytes $path)
    if ($hash -cne $Entry.AfterHash) { throw "File changed during rollback: $path" }
    if ($null -eq $Entry.Before) {
        $captured = New-CapturePath $Entry.Undo 'rollback'
        Move-TransactionFile $path $captured
        Assert-RollbackCapture $captured $Entry.AfterHash
    } else {
        $undo = Resolve-CirnetRoot -Path $Entry.Undo
        if ((Get-BytesHash (Read-FileBytes $undo)) -cne $Entry.BeforeHash) { throw "Rollback copy mismatch for $path." }
        Restore-DisplacedFile $Entry $path $undo $Entry.BeforeHash
    }
}

function Invoke-CirnetChanges {
    param($Layout, [object[]]$Changes, [scriptblock]$BeforeWrite, [string]$StageId)

    $applied = [Collections.Generic.Stack[object]]::new()
    $directories = [Collections.Generic.List[string]]::new()
    $cause = $null
    $failure = @()
    $cleanupFailure = $null
    try {
        for ($index = 0; $index -lt $Changes.Count; $index++) {
            $entry = $Changes[$index]
            $token = [guid]::NewGuid().ToString('N')
            if ($StageId) {
                $recordIndex = if ($entry.ReceiptIndex -ge 0) { $entry.ReceiptIndex } else { $index }
                $token = "$StageId-$recordIndex"
            }
            Initialize-Change $Layout $entry $directories $token
        }
        if ($BeforeWrite) { & $BeforeWrite }
        foreach ($entry in $Changes) {
            Assert-Unchanged $Layout $entry
            [void](Resolve-CirnetRoot -Path $entry.Stage)
            [void](Resolve-CirnetRoot -Path $entry.Undo)
            $stageHash = $entry.AfterHash
            if ($null -eq $stageHash) { $stageHash = Get-BytesHash ([byte[]]::new(0)) }
            if ((Get-CirnetHash -Path $entry.Stage) -cne $stageHash -or
                [IO.File]::Exists($entry.Undo) -or [IO.Directory]::Exists($entry.Undo)) {
                throw "Conflict: transaction staging or rollback path changed: $($entry.Path)"
            }
            try { Set-Change $entry }
            catch {
                # A failed filesystem replacement can still leave a partially changed destination.
                $current = Get-BytesHash (Read-FileBytes $entry.Path)
                if ($current -cne $entry.BeforeHash) { $applied.Push($entry) }
                throw
            }
            Assert-ReplacedBytes $Layout $entry
            $applied.Push($entry)
        }
        foreach ($entry in $Changes) {
            $path = Get-TargetPath $Layout $entry.Scope $entry.Relative
            if ((Get-BytesHash (Read-FileBytes $path)) -cne $entry.AfterHash) {
                throw "Conflict: destination changed during application: $path"
            }
        }
    } catch {
        $cause = $_
        $failure = @(foreach ($entry in $applied) {
            try { Undo-Change $Layout $entry }
            catch { "$($entry.Path): $_" }
        })
    } finally {
        if ($failure.Count -eq 0) {
            try {
                $artifacts = @(foreach ($entry in $Changes) { Get-ChangeArtifacts $entry $entry.BeforeHash $entry.AfterHash })
                Clear-TransactionArtifacts $artifacts
            } catch { $cleanupFailure = $_ }
        }
        for ($i = $directories.Count - 1; $i -ge 0; $i--) {
            try {
                $directory = Resolve-CirnetRoot -Path $directories[$i]
                if ([IO.Directory]::Exists($directory) -and -not @(Get-ChildItem -LiteralPath $directory -Force).Count) {
                    [IO.Directory]::Delete($directory)
                }
            } catch { Write-Warning "Could not remove empty staging directory $($directories[$i]). $_" }
        }
    }
    if ($failure.Count -gt 0) {
        throw "Write failed ($cause). Rollback incomplete for $($failure -join '; '). Recovery copies retained where available."
    }
    if ($null -ne $cleanupFailure) {
        if ($null -ne $cause) { throw "Write failed ($cause). Transaction cleanup incomplete. $cleanupFailure" }
        throw "Transaction cleanup incomplete. $cleanupFailure"
    }
    if ($null -ne $cause) { throw "Write failed ($cause). Target changes rolled back ($($applied.Count) files)." }
}

Export-ModuleMember -Function Enter-CirnetInstallGuard, Get-CirnetInstallLayout, Get-CirnetInstallPlan, Show-CirnetInstallPlan,
    Save-CirnetInstall, Get-CirnetRestorePlan, Save-CirnetRestore, Get-CirnetOperationalLayout, Get-CirnetOperationalInstallPlan
