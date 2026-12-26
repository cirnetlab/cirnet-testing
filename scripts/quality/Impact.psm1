#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')

$dependencyPattern = '(?:^|/)(?:Cargo\.(?:toml|lock)|rust-toolchain(?:\.toml)?|package(?:-lock)?\.json|(?:pnpm-lock|pnpm-workspace)\.yaml|yarn\.lock|bun\.lockb?|CMakeLists\.txt|CMake(?:User)?Presets\.json|requirements[^/]*\.(?:lock|txt)|pyproject\.toml|vcpkg(?:-configuration)?\.json|conanfile\.(?:txt|py)|\.gitattributes|\.gitmodules|\.npmrc|(?:\.cargo|\.github/workflows)/.+|(?:vite|vitest|eslint|playwright)\.config\.[^/]+|tsconfig(?:\.[^/]+)?\.json)\z'
$documentationPattern = '\.(?:md|rst|adoc)\z'
$requirementPattern = '(?:^|/)(?:requirements|acceptance|criteria|coverage-mapping|specs?|plans?|verification)(?:[./-]|\z)|(?:^|/)(?:AGENTS|SKILL)\.md\z|^management/context/'
$contractPattern = '(?:^|/)(?:contracts?|schemas?|generated|bindings|sdk|openapi)(?:/|[-.])|(?:^|/)(?:release-set|contracts-version|public-sdk)[^/]*\.(?:json|toml)\z|\.(?:proto|fbs)\z'
$fixtureUnitPattern = '^src/.+\.mjs\z|^tests/(?!docs\.test\.mjs\z).+\.mjs\z'
$fixtureDocsPattern = '^docs/.+\.md\z|^tests/docs\.test\.mjs\z'
$reviewedNativePattern = '^(?:core/|scripts/(?:quality|continuity|shared|execution|verification|benchmark|management)/|tests/(?:core|quality|continuity|execution|verification|benchmark|management)/)|^scripts/(?:task-quality|task-continuity|task-execution|verify-claim|report-claim|development-plan|run-verification)\.ps1\z'
$ownerGuides = @{
    'cirnet-rules' = @('en/docs/development-management.md', 'en/docs/distribution.md', 'en/rules/testing.md')
    'cirnet-contracts' = @('docs/en/verification.md', 'docs/en/api/compatibility.md')
    'cirnet-interface' = @('docs/en/contributing/verification.md')
    'cirnet-remote' = @('docs/en/contributing/rust-verification.md')
    'cirnet-simulator' = @('docs/en/contributing/verification.md')
    'cirnet-embedded-hardware' = @('docs/en/verification.md')
}
$contractConsumers = @{
    'cirnet-contracts' = @('cirnet-hardware', 'cirnet-interface', 'cirnet-remote')
    'cirnet-remote' = @('cirnet-hardware', 'cirnet-interface')
    'cirnet-hardware' = @('cirnet-remote')
    'cirnet-format-project' = @('cirnet-project-manager')
}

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

function Get-ImpactDiscovery($Repository, $Owner, $Files, [string[]]$ChangedPaths, [switch]$IncludeWorktree) {
    $manifestNames = @('Cargo.toml', 'package.json', 'CMakePresets.json')
    $manifests = [Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
    foreach ($name in $manifestNames) { [void]$manifests.Add($name) }
    foreach ($path in $ChangedPaths) {
        for ($slash = $path.LastIndexOf('/'); $slash -ge 0; $slash = $path.LastIndexOf('/', $slash - 1)) {
            foreach ($name in $manifestNames) { [void]$manifests.Add($path.Substring(0, $slash + 1) + $name) }
            if ($slash -eq 0) { break }
        }
    }
    $present = @($manifests | Where-Object { $Files.ContainsKey($_) -and $Files[$_].mode -in @('100644', '100755') })
    $result = [ordered]@{
        status = 'UNAVAILABLE'; provenance = 'scripts/preview-owner-checks.mjs'
        ownerGuides = @($ownerGuides[$Owner] | Where-Object { $_ -and $Files.ContainsKey($_) })
        sources = @(); commands = @(); executionStatus = 'NOT_RUN'; authorization = 'NOT_GRANTED_BY_PREVIEW'
        inputKind = if ($IncludeWorktree) { 'worktree' } else { 'candidate-tree' }
        reason = 'No supported manifest was identified in the selected scope.'
    }
    if (-not $present.Count) { return $result }
    $node = Get-Command node -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $node -or $present.Count -gt 16) {
        $result.reason = 'Node is unavailable or the supported manifest preview limit was exceeded.'
        return $result
    }
    $scriptPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'preview-owner-checks.mjs'
    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = $node.Path
    $info.WorkingDirectory = [IO.Path]::GetDirectoryName($scriptPath)
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $info.RedirectStandardError = $true
    foreach ($name in @('NODE_OPTIONS', 'NODE_PATH', 'NODE_V8_COVERAGE', 'NODE_COMPILE_CACHE')) {
        [void]$info.Environment.Remove($name)
    }
    $info.Environment['NODE_DISABLE_COMPILE_CACHE'] = '1'
    foreach ($value in @($scriptPath, '--root', $Repository.root)) { $info.ArgumentList.Add($value) }
    foreach ($manifest in $present) { $info.ArgumentList.Add('--manifest'); $info.ArgumentList.Add($manifest) }
    $process = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 20 -StdoutLimit 512KB -StderrLimit 32KB
    if ($process.State -ne 'Finished' -or $process.ExitCode -ne 0 -or $process.StdoutOverflow) {
        $result.status = 'BLOCKED'
        $result.reason = 'The bounded owner manifest preview could not be read safely.'
        return $result
    }
    $parsed = [Text.Encoding]::UTF8.GetString($process.Stdout) | ConvertFrom-Json -AsHashtable
    foreach ($source in $parsed.sources) {
        if (-not $IncludeWorktree) {
            $oid = $Files[$source.path].objectId
            $size = (Invoke-ContinuityGit $Repository.root @('cat-file', '-s', $oid)).Text.TrimEnd()
            if ($size -cnotmatch '\A[0-9]{1,6}\z' -or [int]$size -gt 128KB) { continue }
            $bytes = (Invoke-ContinuityGit $Repository.root @('cat-file', 'blob', $oid) -RawOutput).Bytes
            $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([byte[]]$bytes)).ToLowerInvariant()
            if ($digest -cne $source.sha256) { continue }
        }
        $result.sources += $source
        $result.commands += @($parsed.checks | Where-Object source -CEQ $source.path)
    }
    if ($result.commands.Count) {
        $result.status = 'DISCOVERED'
        $result.reason = 'Previewed owner-declared checks. Coverage and execution authorization still require owner evidence.'
    } else {
        $result.reason = 'No owner-declared check was available from manifests matching the selected inputs.'
    }
    $result
}

function Get-CirnetQualityImpact {
    <#
    .SYNOPSIS
    Selects local verification obligations using full commits and an optional overlay of the candidate HEAD.
    .DESCRIPTION
    Reads Git and previews supported owner manifests without invoking discovered commands. Missing coverage
    promotes known obligations to required and supplies an explicit owner-review blocker.
    #>
    [CmdletBinding()]
    param(
        [Parameter(Mandatory)][string]$Repository,
        [Parameter(Mandatory)][string]$Baseline,
        [Parameter(Mandatory)][string]$Candidate,
        [switch]$IncludeWorktree
    )

    if ($Repository -match '\A[\\/]{2}') { throw 'Select an absolute local Git worktree root.' }
    $checkout = Get-ContinuityRepository $Repository
    $root = $checkout.root
    $format = (Invoke-ContinuityGit $root @('rev-parse', '--show-object-format')).Text.TrimEnd()
    $revisionPattern = switch -CaseSensitive ($format) {
        'sha1' { '\A[0-9a-fA-F]{40}\z' }
        'sha256' { '\A[0-9a-fA-F]{64}\z' }
        default { throw 'The selected Git object format is unsupported.' }
    }
    foreach ($commit in @($Baseline, $Candidate)) {
        if ($commit -cnotmatch $revisionPattern) { throw 'Select a full local Git commit ID for both revisions.' }
        if ((Get-ImpactRevisionType $root $commit) -cne 'commit') { throw 'Both revisions must identify full local Git commits.' }
    }
    $Baseline = $Baseline.ToLowerInvariant()
    $Candidate = $Candidate.ToLowerInvariant()
    $diffOptions = @('--raw', '-z', '--no-abbrev', '--no-ext-diff', '--no-textconv', '--no-relative',
        '--ignore-submodules=dirty', '--find-renames=50%', '-l1000')
    $changes = @(Get-ImpactChanges (Invoke-ContinuityGit $root (@('diff-tree', '-r', '--no-commit-id') +
        $diffOptions + @($Baseline, $Candidate, '--'))) 'committed')
    $files = Get-ImpactTree $root $Candidate
    if ($IncludeWorktree) {
        $overlay = Get-ImpactOverlay $checkout $Candidate $diffOptions
        $changes += $overlay.changes
        foreach ($change in $overlay.changes) {
            if ($change.status -ceq 'R') { [void]$files.Remove($change.previousPath) }
            if ($change.status -ceq 'D') { [void]$files.Remove($change.path) }
            else { $files[$change.path] = @{ mode = $change.mode; objectId = $null } }
        }
    }

    $owner = Get-ImpactOwner $checkout
    $fixture = $owner -ceq 'fixture'
    $nativeCheck = if ($fixture) { 'fixture-unit' } else { 'native-test' }
    $docCheck = if ($fixture) { 'fixture-docs' } else { 'documentation' }
    $paths = [Collections.Generic.SortedSet[string]]::new($files.Keys, [StringComparer]::Ordinal)
    $changedPaths = [Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
    $affected = [Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
    $unresolved = [Collections.Generic.SortedDictionary[string, string]]::new([StringComparer]::Ordinal)
    $reasons = @{}
    foreach ($change in $changes) {
        foreach ($path in @($change.path, $change.previousPath)) {
            if (-not $path) { continue }
            [void]$changedPaths.Add($path)
            [void]$affected.Add($owner)
            if ($change.status -cin @('U', 'X', 'B') -or $change.mode -cin @('120000', '160000', $null) -or
                $change.previousMode -cin @('120000', '160000')) {
                $unresolved[$path] = 'An unresolved Git state, link or submodule needs owner verification.'
            }
            if ($path -match $dependencyPattern) {
                $reasons['dependency-review'] = 'A manifest, lockfile or build configuration changed.'
                $reasons[$nativeCheck] = 'Build or dependency inputs can affect native and software checks.'
                if ($fixture -and $path -match '(?:^|/)package\.json\z') {
                    $reasons[$docCheck] = 'The fixture package execution configuration changed.'
                }
                if ($contractConsumers.ContainsKey($owner) -or $owner -cin @('cirnet-interface', 'cirnet-project-manager')) {
                    $reasons['contract-compatibility'] = 'A build or dependency input may change the selected producer or consumer artifact.'
                    foreach ($consumer in $contractConsumers[$owner]) { [void]$affected.Add($consumer) }
                    $unresolved[$path] = 'Verify the selected contract artifacts and owner compatibility against the changed build or dependency input.'
                }
            } elseif ($path -match $contractPattern -or
                ($owner -ceq 'cirnet-contracts' -and $path -match '^(?:src/|tools/codegen/|tests/)')) {
                $reasons['contract-compatibility'] = 'A producer, consumer, generated output or selected contract boundary changed.'
                $reasons[$nativeCheck] = 'The producer or consumer must validate its local implementation and fixtures.'
                foreach ($consumer in $contractConsumers[$owner]) { [void]$affected.Add($consumer) }
                $unresolved[$path] = 'Resolve exact producer and consumer revisions, generated outputs and owner compatibility checks.'
            } elseif ($fixture -and $path -cmatch $fixtureDocsPattern) {
                [void]$affected.Add('fixture-docs')
                $reasons[$docCheck] = 'A fixture documentation or documentation-test input changed.'
            } elseif ($fixture -and $path -cmatch $fixtureUnitPattern) {
                [void]$affected.Add('fixture-source')
                $reasons[$nativeCheck] = 'A fixture implementation or unit-test input changed.'
            } elseif (-not $fixture -and $path -match $documentationPattern -and $path -notmatch $requirementPattern) {
                if ($owner -cne 'cirnet-rules') {
                    $unresolved[$path] = 'This owner has no mapped documentation-only verification boundary.'
                }
                $reasons[$docCheck] = 'A documentation input changed.'
            } elseif ($owner -ceq 'cirnet-rules' -and $path -cmatch $reviewedNativePattern) {
                $reasons[$nativeCheck] = 'A CIRNET Testing management implementation or its test inputs changed.'
            } else {
                $unresolved[$path] = if ($path -match $requirementPattern) {
                    'Approved requirements or verification instructions changed. Resolve criterion coverage with the owner.'
                } else { 'No approved coverage mapping identifies all verification obligations for this path.' }
            }
        }
    }
    if ($IncludeWorktree) {
        foreach ($path in $overlay.hiddenPaths) { $unresolved[$path] = 'Git can suppress this path from its worktree comparison. Verify its effective contents with the owner.' }
        foreach ($path in $paths) {
            if ($files[$path].mode -ceq '160000') { $unresolved[$path] = 'Submodule worktree changes require separately selected revisions and owner verification.' }
        }
    }
    if ($unresolved.Count) { [void]$affected.Add($owner) }

    $definitions = [ordered]@{}
    if ($fixture) {
        $definitions[$nativeCheck] = @{ criteria = @('AC-04'); paths = @($paths | Where-Object { $_ -cmatch $fixtureUnitPattern -or $_ -match $dependencyPattern -or $_ -ceq '.gitignore' }) }
        $definitions[$docCheck] = @{ criteria = @('AC-05'); paths = @($paths | Where-Object { $_ -cmatch $fixtureDocsPattern -or $_ -cin @('.gitignore', 'package.json') }) }
    } else {
        $definitions[$nativeCheck] = @{ criteria = @('AC-02'); paths = @($paths | Where-Object { $_ -notmatch $documentationPattern }) }
        $definitions[$docCheck] = @{ criteria = @('AC-02'); paths = @($paths | Where-Object { $_ -match $documentationPattern }) }
    }
    $dependencies = @($paths | Where-Object { $_ -match $dependencyPattern })
    if ($dependencies.Count -or $reasons.ContainsKey('dependency-review')) {
        $definitions['dependency-review'] = @{ criteria = @('AC-02'); paths = $dependencies }
    }
    $contracts = @($paths | Where-Object { $_ -match $contractPattern })
    if ($contracts.Count -or $reasons.ContainsKey('contract-compatibility')) {
        $definitions['contract-compatibility'] = @{ criteria = @('AC-02'); paths = $contracts + $dependencies }
    }
    if ($unresolved.Count) {
        $definitions['owner-review-required'] = @{ criteria = @('AC-02'); paths = @($unresolved.Keys) }
        $reasons['owner-review-required'] = 'Coverage, dependency or repository ownership is unresolved.'
    }
    $required = [Collections.Generic.List[object]]::new()
    $unaffected = [Collections.Generic.List[object]]::new()
    foreach ($id in $definitions.Keys) {
        $requiredNow = $reasons.ContainsKey($id) -or $unresolved.Count -gt 0
        $check = [ordered]@{
            id = $id; criterionIds = $definitions[$id].criteria; inputPaths = $definitions[$id].paths
            reason = if ($reasons.ContainsKey($id)) { $reasons[$id] }
                elseif ($requiredNow) { 'Incomplete coverage keeps this known obligation in the verification plan.' }
                else { 'No selected change intersects the mapped obligation.' }
        }
        if ($requiredNow) { $required.Add($check) } else { $unaffected.Add($check) }
    }
    [ordered]@{
        repository = $root; baseline = $Baseline; candidate = $Candidate; includeWorktree = [bool]$IncludeWorktree
        changes = $changes; affectedComponents = @($affected); requiredChecks = $required.ToArray()
        unaffectedChecks = $unaffected.ToArray(); unresolvedImpact = @(foreach ($path in $unresolved.Keys) {
            [ordered]@{ path = $path; reason = $unresolved[$path] }
        })
        discovery = Get-ImpactDiscovery $checkout $owner $files @($changedPaths) -IncludeWorktree:$IncludeWorktree
    }
}

Export-ModuleMember -Function Get-CirnetQualityImpact
