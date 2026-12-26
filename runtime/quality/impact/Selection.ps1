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
