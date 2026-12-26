#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')

$ledgerPath = 'management/development-plans.json'
$masterRef = 'refs/heads/master'
$upstreamRef = 'refs/remotes/origin/master'
$utf8 = [Text.UTF8Encoding]::new($false, $true)
$recordFields = @('id', 'kind', 'title', 'parentId', 'scope', 'repository', 'revision', 'paths', 'status',
    'priority', 'order', 'description', 'dependencies', 'requirements', 'acceptanceCriteria',
    'specification', 'specificationPath', 'references', 'checkpointKey')
$lifecycleTargets = @{ Archive = 'archived'; Delete = 'deleted'; Restore = 'active' }
$progressFields = @('id', 'summary', 'status', 'changes', 'decisions', 'blockers', 'checkpointKey', 'repositoryRevision', 'evidence')

function Stop-PlanOperation([string]$Message, [string]$Status = 'FAIL') {
    $failure = [InvalidOperationException]::new($Message)
    $failure.Data['PlanStatus'] = $Status
    throw $failure
}

function Assert-PlanFields($Value, [string[]]$Allowed, [string]$Label) {
    if ($Value -isnot [Collections.IDictionary]) { Stop-PlanOperation "$Label must be a JSON object." }
    foreach ($field in $Value.psbase.Keys) {
        if ($field -cnotin $Allowed) { Stop-PlanOperation "$Label contains an unsupported field." }
    }
}

function ConvertFrom-PlanElement([Text.Json.JsonElement]$Element) {
    switch ($Element.ValueKind) {
        'Object' {
            $items = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
            foreach ($property in $Element.EnumerateObject()) {
                if ($items.Contains($property.Name)) { Stop-PlanOperation 'JSON contains a duplicate field.' }
                $items.Add($property.Name, (ConvertFrom-PlanElement $property.Value))
            }
            return $items
        }
        'Array'   { return ,@(foreach ($value in $Element.EnumerateArray()) { ConvertFrom-PlanElement $value }) }
        'String'  { return $Element.GetString() }
        'Number'  {
            $integer = 0
            if ($Element.TryGetInt32([ref]$integer)) { return $integer }
            Stop-PlanOperation 'Numeric fields must be 32-bit integers.'
        }
        'True'    { return $true }
        'False'   { return $false }
        'Null'    { return $null }
        default   { Stop-PlanOperation 'Unsupported JSON value.' }
    }
}

function ConvertFrom-PlanJson([string]$Text) {
    $options = [Text.Json.JsonDocumentOptions]::new()
    $options.MaxDepth = 16
    try { $document = [Text.Json.JsonDocument]::Parse($Text.TrimStart([char]0xfeff), $options) }
    catch { Stop-PlanOperation 'Expected valid, bounded JSON.' }
    try { ConvertFrom-PlanElement $document.RootElement }
    finally { $document.Dispose() }
}

function Read-PlanText([IO.Stream]$Stream, [int]$Limit) {
    $buffer = [byte[]]::new(8192)
    $contents = [IO.MemoryStream]::new()
    try {
        while (($count = $Stream.Read($buffer, 0, $buffer.Length)) -gt 0) {
            if ($contents.Length + $count -gt $Limit) { Stop-PlanOperation 'JSON exceeds the size limit.' }
            $contents.Write($buffer, 0, $count)
        }
        try { $utf8.GetString($contents.GetBuffer(), 0, [int]$contents.Length) }
        catch { Stop-PlanOperation 'Expected valid UTF-8.' }
    }
    finally { $contents.Dispose() }
}

function Get-PlanString($Value, [string]$Label, [int]$Maximum, [switch]$Required) {
    if ($null -eq $Value -and -not $Required) { return '' }
    if ($Value -isnot [string] -or $Value.Length -gt $Maximum -or $Value -match '[\x00-\x08\x0b\x0c\x0e-\x1f]' -or
        ($Required -and [string]::IsNullOrWhiteSpace($Value))) {
        Stop-PlanOperation "$Label requires valid text of at most $Maximum characters."
    }
    $Value
}

function Get-PlanId($Value, [string]$Label) {
    $id = Get-PlanString $Value $Label 80 -Required
    if ($id -cnotmatch '^[a-z0-9][a-z0-9_-]{0,79}\z') {
        Stop-PlanOperation "$Label must use lowercase letters, digits, hyphens or underscores."
    }
    $id
}

function Get-PlanChoice($Value, [string]$Label, [string[]]$Choices, [string]$Default = '') {
    if ($null -eq $Value -and $Default) { return $Default }
    if ($Value -isnot [string] -or $Value -cnotin $Choices) {
        Stop-PlanOperation "$Label must be one of $($Choices -join ', ')."
    }
    $Value
}

function Get-PlanArray($Value, [string]$Label, [int]$Maximum = 64) {
    if ($null -eq $Value) { return ,@() }
    if ($Value -isnot [array] -or $Value.Count -gt $Maximum) {
        Stop-PlanOperation "$Label must be a JSON array with at most $Maximum entries."
    }
    return ,$Value
}

function Get-PlanPath($Value, [string]$Label, [switch]$AllowRoot) {
    $path = Get-PlanString $Value $Label 1024 -Required
    if ($AllowRoot -and $path -ceq '.') { return $path }
    foreach ($component in $path.Split('/')) {
        if ($component -in @('', '.', '..', '.git') -or $component -match '[\\:*?"<>|\x00-\x1f]|[ .]\z|^(?i:CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])(?:\.|$)') {
            Stop-PlanOperation "$Label requires a repository-relative path using forward slashes."
        }
    }
    $path
}

function Get-PlanRevision($Value, [string]$Label) {
    $revision = Get-PlanString $Value $Label 64
    if ($revision -and $revision -notmatch '^(?:[a-f0-9]{40}|[a-f0-9]{64})\z') {
        Stop-PlanOperation "$Label requires a full Git commit hash."
    }
    $revision.ToLowerInvariant()
}

function Get-PlanCheckpoint($Value) {
    $key = Get-PlanString $Value 'checkpointKey' 192
    if ($key -and $key -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.:-]*\z') {
        Stop-PlanOperation 'checkpointKey contains unsupported characters.'
    }
    $key
}

function Assert-UniqueValues([array]$Values, [string]$Label) {
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($value in $Values) {
        if (-not $seen.Add($value)) { Stop-PlanOperation "$Label contains a duplicate value." }
    }
}

function ConvertTo-PlanRecord($Value) {
    Assert-PlanFields $Value $recordFields 'record'
    $id = Get-PlanId $Value['id'] 'record.id'
    $kind = Get-PlanChoice $Value['kind'] 'kind' @('roadmap', 'milestone', 'plan')
    $title = Get-PlanString $Value['title'] 'title' 240 -Required
    $parentId = if ($null -ne $Value['parentId']) { Get-PlanId $Value['parentId'] 'parentId' }
    if ($kind -ceq 'roadmap' -and $null -ne $parentId) { Stop-PlanOperation 'A roadmap cannot have a parent.' }

    $repository = Get-PlanString $Value['repository'] 'repository' 192
    if ($repository -and $repository -notmatch '^[a-z0-9](?:[a-z0-9_.-]*[a-z0-9])?(?:/[a-z0-9](?:[a-z0-9_.-]*[a-z0-9])?)?\z') {
        Stop-PlanOperation 'repository requires a repository name or owner/name.'
    }
    $defaultScope = if ($repository) { 'repository' } else { 'organization' }
    $scope = Get-PlanChoice $Value['scope'] 'scope' @('organization', 'repository') $defaultScope
    $revision = Get-PlanRevision $Value['revision'] 'revision'
    $paths = @(foreach ($path in (Get-PlanArray $Value['paths'] 'paths')) { Get-PlanPath $path 'paths' -AllowRoot })
    $status = Get-PlanChoice $Value['status'] 'status' @('draft', 'approved') 'draft'
    if ($scope -ceq 'organization' -and ($repository -or $revision -or $paths.Count)) {
        Stop-PlanOperation 'Organization scope cannot specify a repository, revision or paths.'
    }
    if ($scope -ceq 'repository' -and -not $repository -and ($status -ceq 'approved' -or $revision -or $paths.Count)) {
        Stop-PlanOperation 'Repository scope requires a repository name.'
    }

    $order = 0
    if ($Value.Contains('order')) {
        $order = $Value['order']
        if ($order -isnot [int] -or $order -lt 0) { Stop-PlanOperation 'order requires a nonnegative integer.' }
    }
    $dependencies = @(foreach ($dependency in (Get-PlanArray $Value['dependencies'] 'dependencies')) {
        Get-PlanId $dependency 'dependencies'
    })
    $requirements = @(foreach ($requirement in (Get-PlanArray $Value['requirements'] 'requirements')) {
        Assert-PlanFields $requirement @('id', 'text') 'requirement'
        [ordered]@{
            id = Get-PlanId $requirement['id'] 'requirement.id'
            text = Get-PlanString $requirement['text'] 'requirement.text' 4000 -Required
        }
    })
    $requirementIds = @($requirements | ForEach-Object { $_['id'] })
    Assert-UniqueValues $requirementIds 'requirements'
    $criteria = @(foreach ($criterion in (Get-PlanArray $Value['acceptanceCriteria'] 'acceptanceCriteria')) {
        Assert-PlanFields $criterion @('id', 'text', 'requirementIds', 'referencePaths') 'acceptance criterion'
        $links = @(foreach ($link in (Get-PlanArray $criterion['requirementIds'] 'requirementIds')) {
            $requiredId = Get-PlanId $link 'requirementIds'
            if ($requiredId -cnotin $requirementIds) { Stop-PlanOperation 'An acceptance criterion links to an unknown requirement.' }
            $requiredId
        })
        Assert-UniqueValues $links 'requirementIds'
        $normalized = [ordered]@{
            id = Get-PlanId $criterion['id'] 'criterion.id'
            text = Get-PlanString $criterion['text'] 'criterion.text' 4000 -Required
            requirementIds = $links
        }
        if ($criterion.Contains('referencePaths')) {
            if ($null -eq $criterion['referencePaths']) {
                Stop-PlanOperation 'criterion.referencePaths must be an array when provided.'
            }
            $pathsForCriterion = @(foreach ($path in (Get-PlanArray $criterion['referencePaths'] 'criterion.referencePaths')) {
                Get-PlanPath $path 'criterion.referencePaths'
            })
            Assert-UniqueValues $pathsForCriterion 'criterion.referencePaths'
            $normalized['referencePaths'] = $pathsForCriterion
        }
        $normalized
    })
    if ($kind -ceq 'plan' -and $status -ceq 'approved' -and
        ($scope -cne 'repository' -or -not $revision -or -not $paths.Count -or -not $criteria.Count)) {
        Stop-PlanOperation 'Plan approval requires repository scope, a full revision, implementation paths and acceptance criteria.'
    }
    $references = @(foreach ($path in (Get-PlanArray $Value['references'] 'references')) { Get-PlanPath $path 'references' })
    $specification = Get-PlanString $Value['specification'] 'specification' 12000
    $specificationPath = Get-PlanString $Value['specificationPath'] 'specificationPath' 1024
    if ($specificationPath) { $specificationPath = Get-PlanPath $specificationPath 'specificationPath' }
    elseif ($specification -match '^[A-Za-z0-9_.-]+(?:/[A-Za-z0-9_.-]+)*\.(?:md|txt|rst|json)\z') {
        # Earlier callers can use a simple documentation path in the specification field.
        $specificationPath = Get-PlanPath $specification 'specification'
    }
    Assert-UniqueValues $paths 'paths'
    Assert-UniqueValues $references 'references'
    foreach ($criterion in $criteria) {
        foreach ($reference in $criterion['referencePaths']) {
            if ($reference -cnotin $references -and $reference -cne $specificationPath) {
                Stop-PlanOperation 'A criterion reference must be declared in the plan references or specification path.'
            }
        }
    }
    Assert-UniqueValues $dependencies 'dependencies'
    Assert-UniqueValues @($criteria | ForEach-Object { $_['id'] }) 'acceptanceCriteria'

    [ordered]@{
        id = $id
        kind = $kind
        title = $title
        parentId = $parentId
        scope = $scope
        repository = $repository
        revision = $revision
        paths = $paths
        status = $status
        priority = Get-PlanString $Value['priority'] 'priority' 80
        order = $order
        description = Get-PlanString $Value['description'] 'description' 8000
        dependencies = $dependencies
        requirements = $requirements
        acceptanceCriteria = $criteria
        specification = $specification
        specificationPath = $specificationPath
        references = $references
        checkpointKey = Get-PlanCheckpoint $Value['checkpointKey']
    }
}

function Get-RecordIndex($Ledger) {
    $index = [ordered]@{}
    foreach ($row in $Ledger.records) { $index[$row.versions[-1].record.id] = $row }
    $index
}

function Get-PlanLifecycle($Version) {
    $Version['lifecycle'] ?? 'active'
}

function Assert-PlanGraph($Index) {
    $remaining = @{}
    $dependents = @{}
    $ready = [Collections.Generic.Queue[string]]::new()
    foreach ($row in $Index.psbase.Values) {
        $version = $row.versions[-1]
        $plan = $version.record
        $targets = @($plan.dependencies)
        if ($plan.parentId) {
            $parent = $Index[$plan.parentId]
            $expected = if ($plan.kind -ceq 'plan') { 'milestone' } else { 'roadmap' }
            if ($null -eq $parent -or $parent.versions[-1].record.kind -cne $expected) {
                Stop-PlanOperation "A $($plan.kind) parent must be an existing $expected."
            }
            $targets += $plan.parentId
        }
        $active = (Get-PlanLifecycle $version) -ceq 'active'
        foreach ($target in $targets) {
            if (-not $Index.Contains($target)) { Stop-PlanOperation 'A dependency references an unknown record.' }
            if ($active -and (Get-PlanLifecycle $Index[$target].versions[-1]) -cne 'active') {
                Stop-PlanOperation "Active record $($plan.id) references inactive record $target." 'BLOCKED'
            }
            if (!$dependents.ContainsKey($target)) {
                $dependents[$target] = [Collections.Generic.List[string]]::new()
            }
            $dependents[$target].Add($plan.id)
        }
        $remaining[$plan.id] = $targets.Count
        if (!$targets.Count) { $ready.Enqueue($plan.id) }
    }

    # Resolve each edge once, including when a dependency chain spans the ledger.
    $resolved = 0
    while ($ready.Count) {
        $node = $ready.Dequeue()
        $resolved++
        foreach ($dependent in $dependents[$node]) {
            if (--$remaining[$dependent] -eq 0) { $ready.Enqueue($dependent) }
        }
    }
    if ($resolved -ne $Index.psbase.Count) { Stop-PlanOperation 'The plan hierarchy or dependencies contain a cycle.' }
}

function ConvertTo-ProgressEntry($Value, $Record) {
    Assert-PlanFields $Value $progressFields 'entry'
    $criteria = @($Record.acceptanceCriteria | ForEach-Object { $_.id })
    $evidence = @(foreach ($item in (Get-PlanArray $Value['evidence'] 'evidence')) {
        Assert-PlanFields $item @('criterionId', 'observation', 'result', 'artifact', 'sha256') 'evidence item'
        $criterion = Get-PlanId $item['criterionId'] 'criterionId'
        if ($criterion -cnotin $criteria) { Stop-PlanOperation 'Evidence must refer to a criterion in the observed plan revision.' }
        $artifact = Get-PlanString $item['artifact'] 'artifact' 1024
        if ($artifact) { $artifact = Get-PlanPath $artifact 'artifact' }
        $hash = Get-PlanString $item['sha256'] 'sha256' 64
        if (($artifact -and $hash -notmatch '^[a-f0-9]{64}\z') -or (-not $artifact -and $hash)) {
            Stop-PlanOperation 'An artifact reference requires its SHA-256, and a SHA-256 requires its artifact reference.'
        }
        [ordered]@{
            criterionId = $criterion
            observation = Get-PlanString $item['observation'] 'observation' 4000 -Required
            result = Get-PlanChoice $item['result'] 'result' @('PASS', 'FAIL', 'NOT_RUN', 'BLOCKED')
            artifact = $artifact
            sha256 = $hash.ToLowerInvariant()
        }
    })
    $normalized = [ordered]@{
        id = Get-PlanId $Value['id'] 'entry.id'
        summary = Get-PlanString $Value['summary'] 'entry.summary' 4000 -Required
        status = Get-PlanChoice $Value['status'] 'entry.status' @('in-progress', 'blocked', 'implemented', 'verified')
        checkpointKey = Get-PlanCheckpoint $Value['checkpointKey']
        repositoryRevision = Get-PlanRevision $Value['repositoryRevision'] 'repositoryRevision'
    }
    foreach ($label in @('changes', 'decisions', 'blockers')) {
        $normalized[$label] = @(foreach ($text in (Get-PlanArray $Value[$label] $label)) {
            Get-PlanString $text $label 2000 -Required
        })
    }
    $normalized['evidence'] = $evidence
    $normalized
}

function Get-PlanTimestamp {
    [DateTime]::UtcNow.ToString('o', [Globalization.CultureInfo]::InvariantCulture)
}

function Assert-PlanTimestamp($Value) {
    $observed = [DateTime]::MinValue
    if ($Value -isnot [string] -or -not [DateTime]::TryParseExact($Value, 'o', [Globalization.CultureInfo]::InvariantCulture,
        [Globalization.DateTimeStyles]::RoundtripKind, [ref]$observed) -or $observed.Kind -ne [DateTimeKind]::Utc) {
        Stop-PlanOperation 'Plan ledger has an invalid UTC timestamp.'
    }
}

function Assert-PlanLedger($Ledger, [switch]$PassThru) {
    Assert-PlanFields $Ledger @('schemaVersion', 'records', 'progress', 'retiredIds') 'ledger'
    if ($Ledger['schemaVersion'] -isnot [int] -or $Ledger['schemaVersion'] -ne 1 -or
        $Ledger['records'] -isnot [array] -or $Ledger['progress'] -isnot [array]) {
        Stop-PlanOperation 'Plan ledger schema is unsupported.'
    }
    $retired = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    if ($Ledger.Contains('retiredIds')) {
        if ($Ledger.retiredIds -isnot [array]) { Stop-PlanOperation 'retiredIds must be an array.' }
        foreach ($id in $Ledger.retiredIds) {
            if (!$retired.Add((Get-PlanId $id 'retired ID'))) { Stop-PlanOperation 'Retired IDs must be unique.' }
        }
    }
    $ids = [Collections.Generic.HashSet[string]]::new($retired, [StringComparer]::Ordinal)
    foreach ($row in $Ledger.records) {
        Assert-PlanFields $row @('versions') 'revision history'
        if ($row['versions'] -isnot [array] -or $row.versions.Count -eq 0) {
            Stop-PlanOperation 'Plan ledger has an empty revision history.'
        }
        $first = $null
        $previous = $null
        for ($i = 0; $i -lt $row.versions.Count; $i++) {
            $version = $row.versions[$i]
            Assert-PlanFields $version @('revisionNumber', 'savedAt', 'record', 'lifecycle') 'record version'
            if ($version['revisionNumber'] -isnot [int] -or $version.revisionNumber -ne ($i + 1)) {
                Stop-PlanOperation 'Plan revisions must have consecutive numbers.'
            }
            Assert-PlanTimestamp $version['savedAt']
            $normalized = ConvertTo-PlanRecord $version['record']
            if ($retired.Contains([string]$normalized.parentId) -or $retired.Overlaps([string[]]$normalized.dependencies)) {
                Stop-PlanOperation 'A retained revision references a permanently deleted record.'
            }
            if ($null -eq $first) {
                $first = $normalized
                if (-not $ids.Add($first.id)) { Stop-PlanOperation 'Plan IDs must be unique.' }
            }
            elseif ($normalized.id -cne $first.id -or $normalized.kind -cne $first.kind) {
                Stop-PlanOperation 'Plan ID and kind must remain stable across revisions.'
            }
            if ($version.Contains('lifecycle')) {
                $lifecycle = $version.lifecycle
                $from = if ($previous) { Get-PlanLifecycle $previous }
                if ($lifecycle -cnotin @('active', 'archived', 'deleted') -or $lifecycle -isnot [string] -or
                    $null -eq $previous -or (($from -ceq 'active') -eq ($lifecycle -ceq 'active') -and
                        -not ($from -ceq 'archived' -and $lifecycle -ceq 'deleted')) -or
                    (Get-ContinuityValueHash $previous.record) -cne (Get-ContinuityValueHash $normalized)) {
                    Stop-PlanOperation 'Invalid lifecycle transition in plan revision history.'
                }
            }
            elseif ($null -ne $previous -and (Get-PlanLifecycle $previous) -cne 'active') {
                Stop-PlanOperation 'Inactive planning records require an explicit restore revision.'
            }
            $version['record'] = $normalized
            $previous = $version
        }
    }
    $index = Get-RecordIndex $Ledger
    Assert-PlanGraph $index
    $entryIds = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($event in $Ledger.progress) {
        Assert-PlanFields $event @('planId', 'revisionNumber', 'recordedAt', 'entry', 'evidenceBasis') 'progress event'
        $planId = Get-PlanId $event['planId'] 'planId'
        $row = $index[$planId]
        $number = $event['revisionNumber']
        if ($null -eq $row -or $number -isnot [int] -or $number -lt 1 -or $number -gt $row.versions.Count) {
            Stop-PlanOperation 'Progress refers to an unknown plan revision.'
        }
        $record = $row.versions[$number - 1].record
        if ($record.kind -cne 'plan' -or $record.status -cne 'approved') {
            Stop-PlanOperation 'Progress requires a previously approved plan.'
        }
        Assert-PlanTimestamp $event['recordedAt']
        $event['entry'] = ConvertTo-ProgressEntry $event['entry'] $record
        if ($event.Contains('evidenceBasis')) {
            $criteria = @($event.entry.evidence | ForEach-Object { $_.criterionId })
            Assert-PlanFields $event.evidenceBasis $criteria 'recorded evidence basis'
            foreach ($digest in $event.evidenceBasis.psbase.Values) {
                if ($digest -isnot [string] -or $digest -cnotmatch '^[0-9a-f]{64}\z') {
                    Stop-PlanOperation 'A recorded evidence basis must contain SHA-256 digests.'
                }
            }
        }
        if (-not $entryIds.Add("$planId/$($event.entry.id)")) { Stop-PlanOperation 'Progress IDs must be unique within a plan.' }
    }
    if ($PassThru) { $index }
}

function Get-PlanReferencePaths($Record) {
    foreach ($path in $Record.references) { $path }
    if ($Record.specificationPath) { $Record.specificationPath }
}

function Get-PlanReferenceInputs($Ledger) {
    $paths = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $localOnly = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($row in $Ledger.records) {
        $record = $row.versions[-1].record
        $paths.UnionWith([string[]]$record.references)
        if ($record.specificationPath) { [void]$paths.Add($record.specificationPath) }
        foreach ($criterion in $record.acceptanceCriteria) {
            if ($criterion.Contains('referencePaths')) { $localOnly.UnionWith([string[]]$criterion.referencePaths) }
        }
    }
    @{ paths = $paths; localOnly = $localOnly }
}

function Get-LocalPlanReferences($Inputs, [string]$Root) {
    $references = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
    $missing = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($relative in $Inputs.paths) {
        try {
            $path = Resolve-ContinuityFile $Root $relative
            if ([IO.File]::Exists($path) -and [IO.FileInfo]::new($path).Length -le 16MB) {
                $references[$relative] = @{ source = 'management-worktree'; sha256 = Get-ContinuityFileDigest $path }
            }
            elseif ([IO.Directory]::Exists($path) -or [IO.File]::Exists($path)) {
                $references[$relative] = @{ source = 'unavailable' }
            }
            else { [void]$missing.Add($relative) }
        }
        catch { $references[$relative] = @{ source = 'unavailable' } }
    }
    foreach ($relative in $Inputs.localOnly) {
        if ($missing.Remove($relative)) { $references[$relative] = @{ source = 'unavailable' } }
    }
    if ($missing.Count) {
        # Read the index and HEAD once. An absent path known to the worktree is not an external reference.
        foreach ($argsForGit in @(@('ls-files', '-z'), @('ls-tree', '-r', '--name-only', '-z', 'HEAD'))) {
            foreach ($relative in (Get-GitRecords (Invoke-ContinuityGit $Root $argsForGit))) {
                if ($missing.Remove($relative)) { $references[$relative] = @{ source = 'unavailable' } }
            }
            if (!$missing.Count) { break }
        }
    }
    $references
}


function Get-PlanUpstreamRevision($Repository, [string]$Ref) {
    $symbolic = Invoke-ContinuityGit $Repository.root @('symbolic-ref', '--quiet', '--no-recurse', $Ref) @(0, 1, 128)
    if ($symbolic.Code -eq 0) { Stop-PlanOperation 'The Git upstream ref is symbolic and requires review.' 'BLOCKED' }
    $revision = (Invoke-ContinuityGit $Repository.root @('rev-parse', '--quiet', '--verify', $Ref) @(0, 1)).Text.Trim()
    if ($revision -and $revision -cnotmatch '^[0-9a-f]{40}\z') {
        Stop-PlanOperation 'The Git upstream ref has an unsupported object identity.' 'BLOCKED'
    }
    $revision
}

function Test-PlanAncestor($Repository, [string]$Ancestor, [string]$Descendant) {
    $Ancestor -ceq $Descendant -or
        (Invoke-ContinuityGit $Repository.root @('merge-base', '--is-ancestor', $Ancestor, $Descendant) @(0, 1)).Code -eq 0
}

function Get-PlanSyncRefs($Repository, [string]$Head, [string]$Branch, [switch]$SkipPosition) {
    $published = Get-PlanUpstreamRevision $Repository $upstreamRef
    $position = 'local'
    if ($Branch -cne $masterRef) {
        $position = 'other-branch'
    }
    elseif ($published -ceq $Head) {
        $position = 'published'
    }
    elseif ($published -and !$SkipPosition) {
        $position = if (Test-PlanAncestor $Repository $published $Head) { 'ahead' }
        elseif (Test-PlanAncestor $Repository $Head $published) { 'behind' }
        else { 'conflicting' }
    }
    @{ head = $Head; branch = $Branch; published = $published; position = $position; reason = '' }
}

function Get-CommitPlanLedger($Repository, [string]$Revision, [switch]$Required, $ValidatedLedger, [string]$ValidatedText) {
    $tree = (Invoke-ContinuityGit $Repository.root @('ls-tree', '-r', '-z', $Revision, '--', $ledgerPath)).Text
    if (-not $tree) {
        if ($Required) { Stop-PlanOperation 'The committed planning ledger is absent at the selected revision.' 'BLOCKED' }
        return @{ schemaVersion = 1; records = @(); progress = @() }
    }
    if ($tree -cnotmatch '^100644 blob [0-9a-f]{40}\tmanagement/development-plans\.json\x00\z') {
        Stop-PlanOperation 'The committed planning ledger must be a regular file.' 'BLOCKED'
    }
    $content = (Invoke-ContinuityGit $Repository.root @('cat-file', 'blob', "${Revision}:$ledgerPath") -RawOutput).Bytes
    $stream = [IO.MemoryStream]::new($content)
    try { $text = Read-PlanText $stream 16MB }
    finally { $stream.Dispose() }
    if ($null -ne $ValidatedLedger -and [string]::Equals($text, $ValidatedText, [StringComparison]::Ordinal)) {
        return $ValidatedLedger
    }
    $ledger = ConvertFrom-PlanJson $text
    Assert-PlanLedger $ledger
    $ledger
}

function Get-PlanProgressKey($Progress) {
    "$($Progress.planId)/$($Progress.entry.id)"
}

function Get-PlanRetirementBlockers($Before, $After, [string[]]$Ids) {
    $selected = [Collections.Generic.HashSet[string]]::new($Ids, [StringComparer]::Ordinal)
    $beforeIndex = Get-RecordIndex $Before
    foreach ($id in $Ids) {
        $row = $beforeIndex[$id]
        if (!$row) { continue }
        $checkpoint = $approval = $false
        foreach ($version in $row.versions) {
            $checkpoint = $checkpoint -or [bool]$version.record.checkpointKey
            $approval = $approval -or $version.record.status -ceq 'approved'
        }
        if ($checkpoint) { @{ id = $id; relationship = 'checkpoint' } }
        if ($approval) { @{ id = $id; relationship = 'approved-revision' } }
    }
    foreach ($event in $Before.progress) {
        if ($selected.Contains($event.planId)) {
            @{ id = $event.planId; relationship = 'progress-evidence'; sourceId = $event.entry.id }
        }
    }
    foreach ($row in $After.records) {
        foreach ($version in $row.versions) {
            $record = $version.record
            if ($selected.Contains([string]$record.parentId)) {
                @{ id = $record.parentId; relationship = 'child'; sourceId = $record.id; revisionNumber = $version.revisionNumber }
            }
            foreach ($id in $record.dependencies) {
                if ($selected.Contains($id)) {
                    @{ id = $id; relationship = 'dependent'; sourceId = $record.id; revisionNumber = $version.revisionNumber }
                }
            }
        }
    }
}

function Get-PlanLedgerDelta($Before, $After) {
    $previous = Get-RecordIndex $Before
    $current = Get-RecordIndex $After
    $changes = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
    $oldRetired = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    if ($Before.Contains('retiredIds')) { $oldRetired.UnionWith([string[]]$Before.retiredIds) }
    $newRetired = if ($After.Contains('retiredIds')) { $After.retiredIds }
    $allRetired = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    if ($newRetired) { $allRetired.UnionWith([string[]]$newRetired) }
    if (!$oldRetired.IsSubsetOf($allRetired)) { return }
    $retired = @(foreach ($id in $newRetired) { if (!$oldRetired.Contains($id)) { $id } })
    $retiredSet = [Collections.Generic.HashSet[string]]::new([string[]]$retired, [StringComparer]::Ordinal)
    if ($retired.Count -and (Get-PlanRetirementBlockers $Before $After $retired | Select-Object -First 1)) { return }
    foreach ($id in $retired) {
        $title = if ($previous.Contains($id)) { $previous[$id].versions[-1].record.title } else { $id }
        $changes[$id] = [ordered]@{
            id = $id; title = $title; revisionCount = 0; revisionNumbers = @(); progressCount = 0; progressIds = @()
            permanentlyDeleted = $true
        }
    }
    foreach ($id in $previous.psbase.Keys) {
        $old = $previous[$id].versions
        if ($retiredSet.Contains($id)) { continue }
        if (-not $current.Contains($id) -or $current[$id].versions.Count -lt $old.Count) { return }
        $versions = $current[$id].versions
        if ([object]::ReferenceEquals($old, $versions)) { continue }
        for ($i = 0; $i -lt $old.Count; $i++) {
            if (![object]::ReferenceEquals($old[$i], $versions[$i]) -and
                (Get-ContinuityValueHash $old[$i]) -cne (Get-ContinuityValueHash $versions[$i])) { return }
        }
    }
    foreach ($id in $current.psbase.Keys) {
        $count = if ($previous.Contains($id)) { $previous[$id].versions.Count } else { 0 }
        $latest = $current[$id].versions
        $newCount = $latest.Count - $count
        if ($newCount) {
            $changes[$id] = [ordered]@{
                id = $id; title = $latest[-1].record.title; revisionCount = $newCount
                revisionNumbers = @(($count + 1)..$latest.Count); progressCount = 0; progressIds = @()
            }
        }
    }
    $observed = [Collections.Generic.Dictionary[string, object]]::new([StringComparer]::Ordinal)
    foreach ($event in $After.progress) { $observed.Add((Get-PlanProgressKey $event), $event) }
    foreach ($event in $Before.progress) {
        $key = Get-PlanProgressKey $event
        if (-not $observed.ContainsKey($key) -or (![object]::ReferenceEquals($event, $observed[$key]) -and
            (Get-ContinuityValueHash $event) -cne (Get-ContinuityValueHash $observed[$key]))) { return }
        [void]$observed.Remove($key)
    }
    foreach ($event in $After.progress) {
        if (-not $observed.ContainsKey((Get-PlanProgressKey $event))) { continue }
        $id = $event.planId
        if (-not $changes.Contains($id)) {
            $changes[$id] = [ordered]@{
                id = $id; title = $current[$id].versions[-1].record.title; revisionCount = 0
                revisionNumbers = @(); progressCount = 0; progressIds = @()
            }
        }
        $changes[$id].progressCount++
        $changes[$id].progressIds += $event.entry.id
    }
    @{ changes = $changes; newProgress = $observed }
}

function Get-PublishedPlanState($Repository, $Revision) {
    if ($Revision -isnot [string] -or $Revision -cnotmatch '^[0-9a-f]{40}\z') {
        Stop-PlanOperation 'publishedRevision must be an exact lowercase 40-character Git commit ID.'
    }
    $known = Get-PlanUpstreamRevision $Repository $upstreamRef
    $present = (Invoke-ContinuityGit $Repository.root @('rev-parse', '--quiet', '--verify', "$Revision^{commit}") @(0, 1)).Text.Trim()
    if (-not $known -or $present -cne $Revision -or -not (Test-PlanAncestor $Repository $Revision $known)) {
        Stop-PlanOperation 'The exact commit is not available in the locally observed origin/master history.' 'BLOCKED'
    }
    @{
        basis = $null; ledger = Get-CommitPlanLedger $Repository $Revision -Required
        references = @{}; publishedRevision = $Revision; authority = 'published-master'
    }
}
function Get-PlanState($Repository, [switch]$SkipDelta, $BasisOnlyFrom, [string]$ValidatedHead) {
    $path = Resolve-ContinuityFile $Repository.root $ledgerPath
    $head = Get-ContinuityHead $Repository
    if (-not $head) { Stop-PlanOperation 'The selected Git worktree requires a committed HEAD.' 'BLOCKED' }
    $ref = (Invoke-ContinuityGit $Repository.root @('symbolic-ref', '--quiet', 'HEAD') @(0, 1)).Text.Trim()
    $stage = (Invoke-ContinuityGit $Repository.root @('ls-files', '--stage', '-z', '--', $ledgerPath)).Text
    if ($stage -and $stage -cnotmatch '^100(?:644|755) [a-f0-9]+ 0\tmanagement/development-plans\.json\x00\z') {
        Stop-PlanOperation 'The planning ledger has a Git conflict or unsupported index entry.' 'BLOCKED'
    }

    if ([IO.Directory]::Exists($path)) { Stop-PlanOperation 'The planning ledger path must be a regular file.' 'BLOCKED' }
    $exists = [IO.File]::Exists($path)
    if ($exists) {
        $stream = [IO.File]::Open($path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
            [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
        try {
            try { $raw = Read-PlanText $stream 16MB }
            finally { $stream.Dispose() }
            if ($null -eq $BasisOnlyFrom) {
                $ledger = ConvertFrom-PlanJson $raw
                $index = Assert-PlanLedger $ledger -PassThru
            }
        }
        catch {
            $detail = if ($_.Exception.Data.Contains('PlanStatus')) { $_.Exception.Message }
            else { 'Its structure could not be read.' }
            Stop-PlanOperation "The local planning ledger needs review. $detail" 'BLOCKED'
        }
    }
    else {
        $trackedAtHead = (Invoke-ContinuityGit $Repository.root @('ls-tree', '-z', 'HEAD', '--', $ledgerPath)).Text
        if ($stage -or $trackedAtHead) { Stop-PlanOperation 'The tracked planning ledger is missing from the worktree.' 'BLOCKED' }
        $raw = ''
        $ledger = [ordered]@{ schemaVersion = 1; records = @(); progress = @() }
        $index = Get-RecordIndex $ledger
    }
    # A basis recheck rereads the bytes, Git refs/index and reference contents.
    # An identical ledger provides the same validated reference inputs even if the candidate was edited in memory.
    if ($null -ne $BasisOnlyFrom) {
        if (![string]::Equals($raw, $BasisOnlyFrom.raw, [StringComparison]::Ordinal)) {
            return @{ basis = $null }
        }
        $referenceInputs = $BasisOnlyFrom.referenceInputs
    } else { $referenceInputs = Get-PlanReferenceInputs $ledger }
    $refs = Get-PlanSyncRefs $Repository $head $ref -SkipPosition:($SkipDelta -or $null -ne $BasisOnlyFrom)
    $references = Get-LocalPlanReferences $referenceInputs $Repository.root
    $basis = Get-ContinuityValueHash @{
        root = $Repository.root
        references = $references
        head = $head
        ref = $ref
        index = $stage
        bytes = Get-ContinuityTextHash $raw
        exists = $exists
        published = $refs.published
    }
    if ($null -ne $BasisOnlyFrom) { return @{ basis = $basis } }
    # A post-write read needs the new worktree validated. Its immutable HEAD ledger was
    # already checked by the same operation, unless HEAD has changed in the meantime.
    $baseLedger = if (!$SkipDelta -or $head -cne $ValidatedHead) {
        Get-CommitPlanLedger $Repository $head -ValidatedLedger $ledger -ValidatedText $raw
    }
    $delta = if (!$SkipDelta) {
        if ([object]::ReferenceEquals($baseLedger, $ledger)) {
            @{ changes = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
               newProgress = [Collections.Generic.Dictionary[string, object]]::new([StringComparer]::Ordinal) }
        } else { Get-PlanLedgerDelta $baseLedger $ledger }
    }
    @{
        path = $path; basis = $basis; exists = $exists; ledger = $ledger; index = $index; references = $references
        raw = $raw; referenceInputs = $referenceInputs
        authority = 'working-ledger'; publishedRevision = $null; sync = $refs; baseLedger = $baseLedger; delta = $delta
    }
}

function Assert-PlanWriteScope($Repository, [bool]$Isolated) {
    $origins = @(Get-ContinuityLocalOrigin $Repository)
    if ($Isolated) {
        if ($origins.Count) { Stop-PlanOperation 'Isolated writes require an originless Git worktree.' 'BLOCKED' }
    }
    else {
        $branch = (Invoke-ContinuityGit $Repository.root @('symbolic-ref', '--quiet', 'HEAD') @(0, 1)).Text.Trim()
        if ($branch -cne $masterRef) {
            Stop-PlanOperation 'Open the canonical master worktree to edit planning records.' 'BLOCKED'
        }
        if ($origins.Count -ne 1 -or $origins[0] -notmatch '^(?:https://github\.com/|git@github\.com:|ssh://git@github\.com/)cirnetlab/cirnet-(?:devkit|testing|rules)(?:\.git)?/?\z') {
            Stop-PlanOperation 'Writes require the verified CIRNET DevKit Git origin or an explicit isolated worktree.' 'BLOCKED'
        }
        $ledgerEntry = Invoke-ContinuityGit $Repository.root @('ls-tree', '-z', 'HEAD', '--', $ledgerPath)
        if ($ledgerEntry.Text -cnotmatch '^100644 blob [a-f0-9]+\tmanagement/development-plans\.json\x00\z') {
            Stop-PlanOperation 'The selected checkout lacks the committed Development Management ledger.' 'BLOCKED'
        }
    }
    $ignored = Invoke-ContinuityGit $Repository.root @('check-ignore', '--no-index', '--quiet', '--', "./$ledgerPath") @(0, 1)
    if ($ignored.Code -eq 0) { Stop-PlanOperation 'The planning ledger must remain Git-trackable.' 'BLOCKED' }
}

function Lock-PlanWorktree([string]$Root) {
    $key = if ($IsWindows) { $Root.ToUpperInvariant() } else { $Root }
    $hash = Get-ContinuityTextHash $key
    $mutex = [Threading.Mutex]::new($false, "cirnet-development-plans-$hash")
    try {
        try { $acquired = $mutex.WaitOne(5000) }
        catch [Threading.AbandonedMutexException] { $acquired = $true }
        if (-not $acquired) { Stop-PlanOperation 'Another planning operation owns this worktree. Refresh and retry.' 'BLOCKED' }
        $mutex
    }
    catch { $mutex.Dispose(); throw }
}

function Write-PlanState($Repository, $State) {
    $contents = $utf8.GetBytes((ConvertTo-Json -InputObject $State.ledger -Depth 16) + [char]10)
    if ($contents.Length -gt 16MB) { Stop-PlanOperation 'The planning ledger has reached its size limit.' 'BLOCKED' }
    $directory = [IO.Path]::GetDirectoryName($State.path)
    [void][IO.Directory]::CreateDirectory($directory)
    $target = Resolve-ContinuityFile $Repository.root $ledgerPath
    $staged = [IO.Path]::Combine($directory, ".development-plans-$([guid]::NewGuid().ToString('N')).tmp")
    $opened = $false
    try {
        $stream = [IO.File]::Open($staged, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
        $opened = $true
        try {
            $stream.Write($contents, 0, $contents.Length)
            $stream.Flush($true)
        }
        finally { $stream.Dispose() }
        if ((Get-PlanState $Repository -BasisOnlyFrom $State).basis -cne $State.basis) {
            Stop-PlanOperation 'The ledger or Git basis changed during the write. Refresh and retry.' 'BLOCKED'
        }
        [IO.File]::Move($staged, $target, $State.exists)
        $opened = $false
    }
    finally {
        if ($opened) { [IO.File]::Delete($staged) }
    }
    Get-PlanState $Repository -SkipDelta -ValidatedHead $State.sync.head
}

function Get-SortedPlanValues([string[]]$Values) {
    $orderedValues = [string[]]@($Values)
    [Array]::Sort($orderedValues, [StringComparer]::Ordinal)
    return ,$orderedValues
}

function Get-PlanReferenceProvenance($Record, $Local) {
    $provenance = [Collections.Specialized.OrderedDictionary]::new([StringComparer]::Ordinal)
    foreach ($path in (Get-PlanReferencePaths $Record)) {
        $provenance[$path] = if ($Local.Contains($path)) { $Local[$path] }
        elseif ($Record.repository -and $Record.revision) {
            @{ source = 'declared-repository-revision'; repository = $Record.repository; revision = $Record.revision }
        }
        else { @{ source = 'unavailable' } }
    }
    $provenance
}

function Get-PlanDependencyMaterials($Record, $Index, $Local, $MaterialCache) {
    $materials = [ordered]@{}
    $pending = [Collections.Generic.Queue[string]]::new()
    foreach ($dependency in $Record.dependencies) { $pending.Enqueue($dependency) }
    while ($pending.Count) {
        $id = $pending.Dequeue()
        if ($materials.Contains($id)) { continue }
        $dependency = $Index[$id].versions[-1].record
        if ($MaterialCache.ContainsKey($id)) {
            $materials[$id] = $MaterialCache[$id]
            foreach ($nested in $dependency.dependencies) { $pending.Enqueue($nested) }
            continue
        }
        $requirements = [ordered]@{}
        $criteria = [ordered]@{}
        foreach ($item in $dependency.requirements) { $requirements[$item.id] = $item.text }
        foreach ($item in $dependency.acceptanceCriteria) {
            $criteria[$item.id] = @{ text = $item.text; requirementIds = Get-SortedPlanValues $item.requirementIds }
            if ($item.Contains('referencePaths')) {
                $criteria[$item.id]['referencePaths'] = Get-SortedPlanValues $item.referencePaths
            }
        }
        $materials[$id] = @{
            status = $dependency.status
            scope = $dependency.scope
            repository = $dependency.repository
            revision = $dependency.revision
            paths = Get-SortedPlanValues $dependency.paths
            description = $dependency.description
            specification = $dependency.specification
            references = Get-PlanReferenceProvenance $dependency $Local
            dependencies = Get-SortedPlanValues $dependency.dependencies
            requirements = $requirements
            criteria = $criteria
        }
        $MaterialCache[$id] = $materials[$id]
        foreach ($nested in $dependency.dependencies) { $pending.Enqueue($nested) }
    }
    $materials
}

function Get-PlanEvidenceBasis($Record, $Index, $Local, $Unavailable = @{}, $MaterialCache = @{}, [switch]$ReferencesOnly) {
    $basis = [ordered]@{}
    if ($Record.status -cne 'approved' -or $Record.kind -cne 'plan') { return $basis }
    $scope = @{
        scope = $Record.scope
        repository = $Record.repository
        revision = $Record.revision
        paths = Get-SortedPlanValues $Record.paths
        dependencies = Get-SortedPlanValues $Record.dependencies
        description = $Record.description
        specification = $Record.specification
        references = Get-SortedPlanValues @(Get-PlanReferencePaths $Record)
    }
    $dependencyUnavailable = @()
    if ($null -ne $Local) {
        $planReferences = Get-PlanReferenceProvenance $Record $Local
        $dependencyMaterials = Get-PlanDependencyMaterials $Record $Index $Local $MaterialCache
        $dependencyUnavailable = @(foreach ($entry in $dependencyMaterials.GetEnumerator()) {
            foreach ($path in $entry.Value.references.psbase.Keys) {
                if ($entry.Value.references[$path].source -ceq 'unavailable') { "$($entry.Key): $path" }
            }
        })
        $scope['referenceProvenance'] = $planReferences
        $scope['dependencyMaterials'] = $dependencyMaterials
    }
    foreach ($criterion in $Record.acceptanceCriteria) {
        $criterionScope = $scope
        $scoped = $criterion.Contains('referencePaths')
        if ($scoped) {
            $criterionScope = $scope.Clone()
            $criterionScope['referencePaths'] = Get-SortedPlanValues $criterion.referencePaths
            $criterionScope.Remove('references')
            if ($Record.specification -ceq $Record.specificationPath) { $criterionScope.Remove('specification') }
        }
        if ($null -ne $Local) {
            $unread = @($dependencyUnavailable)
            if ($scoped) {
                $relevant = [ordered]@{}
                foreach ($path in $criterion.referencePaths) {
                    if (!$Local.Contains($path) -or $Local[$path].source -cne 'management-worktree') { $unread += $path }
                    else { $relevant[$path] = $Local[$path] }
                }
                $criterionScope['referenceProvenance'] = $relevant
            } else {
                $unread += @($planReferences.psbase.Keys | Where-Object { $planReferences[$_].source -ceq 'unavailable' })
            }
            if ($unread.Count) {
                $Unavailable[$criterion.id] = Get-SortedPlanValues $unread
                continue
            }
        }
        if ($ReferencesOnly) { continue }
        $requirements = [ordered]@{}
        foreach ($requirement in $Record.requirements) {
            if (-not $criterion.requirementIds.Count -or $requirement.id -cin $criterion.requirementIds) {
                $requirements[$requirement.id] = $requirement.text
            }
        }
        $basis[$criterion.id] = Get-ContinuityValueHash @{ scope = $criterionScope; criterion = $criterion.text; requirements = $requirements }
    }
    $basis
}

function Get-PlanEvidenceObservation($Record, $Index, $Local, $Projection, [switch]$ReferencesOnly) {
    $existing = $Projection.observations[$Record.id]
    if (!$existing -or (!$ReferencesOnly -and $existing.referencesOnly)) {
        $unavailable = @{}
        $basis = Get-PlanEvidenceBasis $Record $Index $Local $unavailable $Projection.dependencies -ReferencesOnly:$ReferencesOnly
        $Projection.observations[$Record.id] = @{ basis = $basis; unavailable = $unavailable; referencesOnly = [bool]$ReferencesOnly }
    }
    $Projection.observations[$Record.id]
}

function Get-PlanVersionMeta($Version, $Index, $Local, $Projection = @{ observations = @{}; dependencies = @{} }) {
    [ordered]@{
        revisionNumber = $Version.revisionNumber
        savedAt = $Version.savedAt
        evidenceBasis = (Get-PlanEvidenceObservation $Version.record $Index $Local $Projection).basis
        referenceProvenance = Get-PlanReferenceProvenance $Version.record $Local
    }
}

function Get-PlanAmendment($Row) {
    if ($Row.versions.Count -lt 2) { return $null }
    $previous = $Row.versions[-2]
    $current = $Row.versions[-1]
    $before = Get-PlanEvidenceBasis $previous.record
    $after = Get-PlanEvidenceBasis $current.record
    [ordered]@{
        fromRevision = $previous.revisionNumber
        toRevision = $current.revisionNumber
        changedCriteria = @($before.psbase.Keys | Where-Object { $after.Contains($_) -and $before[$_] -cne $after[$_] })
        addedCriteria = @($after.psbase.Keys | Where-Object { -not $before.Contains($_) })
        removedCriteria = @($before.psbase.Keys | Where-Object { -not $after.Contains($_) })
    }
}

function Get-PlanProgressView($State, $Index, $PlanIds, $Projection = @{ observations = @{}; dependencies = @{} }) {
    $structural = @{}
    $scope = if ($null -ne $PlanIds) {
        ,([Collections.Generic.HashSet[string]]::new([string[]]$PlanIds, [StringComparer]::Ordinal))
    }
    for ($i = $State.ledger.progress.Count - 1; $i -ge 0; $i--) {
        $event = $State.ledger.progress[$i]
        $planId = $event.planId
        if ($null -ne $scope -and !$scope.Contains($planId)) { continue }
        $row = $Index[$planId]
        $latest = $row.versions[-1]
        # Older progress events can lack a digest to compare, but still report missing references.
        $hasRecordedBasis = $event.Contains('evidenceBasis') -and $event.evidenceBasis.psbase.Count -gt 0
        $current = Get-PlanEvidenceObservation $latest.record $Index $State.references $Projection -ReferencesOnly:(!$hasRecordedBasis)
        $recordedPlan = $row.versions[$event.revisionNumber - 1].record
        $approvedRevision = $recordedPlan.revision
        $evidence = @(foreach ($observation in $event.entry.evidence) {
            $id = $observation.criterionId
            $recorded = if ($event.Contains('evidenceBasis')) { $event.evidenceBasis[$id] }
            $applicable = $null -ne $recorded -and $current.basis[$id] -ceq $recorded
            $missingReferences = $current.unavailable[$id]
            $basisStatus = if ($applicable) { 'current' }
            elseif ($missingReferences -or ($recorded -and $State.publishedRevision)) { 'unverified' }
            elseif ($recorded) { 'stale' }
            else { 'not-recorded' }
            $basisReason = if ($applicable) { $null }
            elseif ($State.publishedRevision) { 'historical-snapshot' }
            elseif ($missingReferences) { 'reference-unavailable' }
            elseif (!$recorded) { 'fingerprint-not-recorded' }
            elseif ($latest.revisionNumber -eq $event.revisionNumber) { 'reference-or-dependency-changed' }
            else {
                if (!$structural.ContainsKey($planId)) {
                    $structural[$planId] = @{ current = Get-PlanEvidenceBasis $latest.record; recorded = @{} }
                }
                $materials = $structural[$planId]
                if (!$materials.recorded.ContainsKey($event.revisionNumber)) {
                    $materials.recorded[$event.revisionNumber] = Get-PlanEvidenceBasis $recordedPlan
                }
                if (!$materials.current.Contains($id)) { 'criterion-no-longer-approved' }
                elseif ($materials.current[$id] -cne $materials.recorded[$event.revisionNumber][$id]) { 'criterion-scope-changed' }
                else { 'reference-or-dependency-changed' }
            }
            [ordered]@{
                criterionId = $id
                observation = $observation.observation
                result = $observation.result
                artifact = $observation.artifact
                sha256 = $observation.sha256
                evidenceBasis = $recorded
                applicable = $applicable
                basisStatus = $basisStatus
                basisReason = $basisReason
                unavailableReferences = @($missingReferences | Where-Object { $_ })
                provenance = [ordered]@{
                    source = 'self-reported'
                    approvedRevision = $approvedRevision
                    reportedRevision = $event.entry.repositoryRevision
                    artifactStatus = if ($observation.artifact) { 'declared-sha256' } else { 'unattached' }
                    artifactAvailability = if ($observation.artifact) { 'unverified' } else { 'unattached' }
                }
            }
        })
        [ordered]@{
            planId = $planId
            planTitle = $recordedPlan.title
            planLifecycle = Get-PlanLifecycle $latest
            revisionNumber = $event.revisionNumber
            repository = $recordedPlan.repository
            recordedAt = $event.recordedAt
            entry = $event.entry
            evidence = $evidence
        }
    }
}

function Get-WorkingPlanMetrics($Snapshot) {
    $latest = @{}
    $evidenceByPlan = @{}
    $staleByPlan = @{}
    $reasonsByPlan = @{}
    foreach ($event in $Snapshot.progress) {
        $id = $event.planId
        if (!$latest.ContainsKey($id)) { $latest[$id] = $event }
        if (!$evidenceByPlan.ContainsKey($id)) { $evidenceByPlan[$id] = @{} }
        if (!$staleByPlan.ContainsKey($id)) { $staleByPlan[$id] = @{} }
        if (!$reasonsByPlan.ContainsKey($id)) { $reasonsByPlan[$id] = @{} }
        $evidence = $evidenceByPlan[$id]
        foreach ($observation in $event.evidence) {
            if ($observation.result -cnotin @('PASS','FAIL')) { continue }
            $basis = $observation['basisStatus']
            $criterionId = $observation.criterionId
            if ($observation.applicable -eq $true -and $basis -ceq 'current') {
                if (!$evidence.ContainsKey($criterionId)) { $evidence[$criterionId] = $observation.result }
            } else {
                if ($basis -ceq 'stale') { $staleByPlan[$id][$criterionId] = $basis }
                if (!$reasonsByPlan[$id].ContainsKey($criterionId) -or
                    ($basis -ceq 'stale' -and $reasonsByPlan[$id][$criterionId].basisStatus -cne 'stale')) {
                    $reasonsByPlan[$id][$criterionId] = $observation
                }
            }
        }
    }

    $plans = [Collections.Generic.List[object]]::new()
    $groups = [ordered]@{}
    foreach ($record in $Snapshot.records) {
        if ($record.kind -cin @('roadmap', 'milestone') -and $record['lifecycle'] -cnotin @('archived', 'deleted')) {
            $groups[$record.id] = [ordered]@{
                id = $record.id; title = $record.title; kind = $record.kind; parentId = $record.parentId
                approvedPlans = 0; criteriaPassed = 0; criteriaTotal = 0
            }
        }
    }

    $criteriaPassed = $criteriaTotal = 0
    $active = $blocked = $verified = 0
    foreach ($record in $Snapshot.records) {
        if ($record.kind -cne 'plan' -or $record.status -cne 'approved' -or $record['lifecycle'] -cin @('archived', 'deleted')) { continue }
        $total = $record.acceptanceCriteria.Count
        $results = $evidenceByPlan[$record.id]
        $passed = $failed = $stale = 0
        $historical = $staleByPlan[$record.id]
        $reasons = $reasonsByPlan[$record.id]
        $criteriaIssues = @(foreach ($criterion in $record.acceptanceCriteria) {
            if ($results -and $results.ContainsKey($criterion.id)) { continue }
            if (!$reasons -or !$reasons.ContainsKey($criterion.id)) { continue }
            $reason = $reasons[$criterion.id]
            @{ criterionId = $criterion.id; basisStatus = $reason.basisStatus
               basisReason = $reason['basisReason']; unavailableReferences = @($reason['unavailableReferences'] | Where-Object { $_ }) }
        })
        foreach ($criterion in $record.acceptanceCriteria) {
            $result = if ($results) { $results[$criterion.id] }
            if ($result -ceq 'PASS') { $passed++ }
            elseif ($result -ceq 'FAIL') { $failed++ }
            elseif ($historical -and $historical[$criterion.id] -ceq "stale") { $stale++ }
        }
        $event = $latest[$record.id]
        $revisionNumber = if ($record['meta']) { $record['meta']['revisionNumber'] }
        $currentEvent = $event -and (!$revisionNumber -or $revisionNumber -eq $event['revisionNumber'])
        $reportedState = if ($currentEvent) { $event.entry.status }
        $technicallyVerified = $total -gt 0 -and $passed -eq $total -and $reportedState -cnotin @('blocked', 'in-progress')
        $state = if ($reportedState -cin @('blocked', 'in-progress')) { $reportedState }
        elseif ($technicallyVerified) { 'verified' }
        elseif ($stale -gt 0) { 'reverification-needed' }
        elseif ($reportedState -ceq 'implemented') { 'implemented' }
        elseif ($event) { 'unverified' }
        else { 'not-started' }
        if ($state -ceq 'in-progress') { $active++ }
        if ($state -ceq 'blocked') { $blocked++ }
        if ($technicallyVerified) { $verified++ }
        $criteriaPassed += $passed
        $criteriaTotal += $total
        $plans.Add([ordered]@{
            id = $record.id; title = $record.title; parentId = $record.parentId; repository = $record.repository
            revisionNumber = $revisionNumber
            state = $state; criteriaPassed = $passed; criteriaFailed = $failed; criteriaTotal = $total
            criteriaStale = $stale; criteriaUnverified = $total - $passed - $failed - $stale
            criteriaIssues = $criteriaIssues
            technicallyVerified = [bool]$technicallyVerified
            recent = if ($event) { @{
                recordedAt = $event['recordedAt']; summary = $event.entry['summary']
                status = $event.entry.status; currentPlanRevision = [bool]$currentEvent
                currentlyVerified = $technicallyVerified -and @(
                    $event.evidence | Where-Object { $_.applicable -eq $true -and $_['basisStatus'] -ceq 'current' -and $_.result -ceq 'PASS' }
                ).Count -gt 0
                blockers = @($event.entry['blockers'] | Where-Object { $_ } | Select-Object -First 1)
            } }
        })
        for ($parent = $record.parentId; $parent; $parent = $group.parentId) {
            $group = $groups[$parent]
            if (!$group) { break }
            $group.approvedPlans++
            $group.criteriaPassed += $passed
            $group.criteriaTotal += $total
        }
    }
    [ordered]@{
        activePlans = $active; blockedPlans = $blocked; technicallyVerifiedPlans = $verified
        criteriaPassed = $criteriaPassed; criteriaTotal = $criteriaTotal; ownerAcceptance = $null
        planMetrics = @($plans); roadmapProgress = @($groups.psbase.Values | ForEach-Object { $_ })
    }
}

function Get-PlanReadResult($State, $Index, [string]$Id, [bool]$Context) {
    $row = $Index[$Id]
    if ($null -eq $row) { Stop-PlanOperation 'The requested planning record was not found.' 'BLOCKED' }
    $latest = $row.versions[-1]
    $record = $latest.record
    $lifecycle = Get-PlanLifecycle $latest
    if ($Context -and $lifecycle -cne 'active') {
        Stop-PlanOperation 'Context requires an active planning record. Restore this record first.' 'BLOCKED'
    }
    if ($Context -and $record.status -cne 'approved') {
        Stop-PlanOperation 'Context requires an approved planning record.' 'BLOCKED'
    }
    # Share evidence observations only within one validated snapshot.
    $projection = @{ observations = @{}; dependencies = @{} }
    $result = [ordered]@{
        authority = $State.authority
        sourcePath = $ledgerPath
        publishedRevision = $State.publishedRevision
        basis = $State.basis
        record = $record
        lifecycle = $lifecycle
        recordMeta = Get-PlanVersionMeta $latest $Index $State.references $projection
        amendment = Get-PlanAmendment $row
        history = @(for ($i = 0; $i -lt $row.versions.Count - 1; $i++) { $row.versions[$i] })
    }
    $planIds = @($Id)
    if ($Context) {
        $plans = @(foreach ($candidate in $Index.psbase.Values) {
            $version = $candidate.versions[-1]
            $possible = $version.record
            if ($possible.kind -cne 'plan' -or $possible.status -cne 'approved' -or
                (Get-PlanLifecycle $version) -cne 'active') { continue }
            $ancestor = $possible
            while ($null -ne $ancestor) {
                if ($ancestor.id -ceq $Id) { $possible; break }
                $ancestor = if ($ancestor.parentId) { $Index[$ancestor.parentId].versions[-1].record }
            }
        })
        $plans = @($plans | Sort-Object -Property { $_.order }, { $_.id })
        $planIds = @($plans | ForEach-Object { $_.id })
        $result['approvedPlans'] = $plans
        $result['approvedScope'] = if ($record.kind -ceq 'plan') {
            [ordered]@{ repository = $record.repository; revision = $record.revision; paths = $record.paths }
        }
        $result['references'] = $record.references
        $result['dependencies'] = @(foreach ($key in $record.dependencies) { $Index[$key].versions[-1].record })
    }
    $result['progress'] = @(Get-PlanProgressView $State $Index $planIds $projection)
    $result['planMetric'] = if ($record.kind -ceq 'plan' -and $record.status -ceq 'approved' -and $lifecycle -ceq 'active') {
        $metricRecord = @{ meta = $result.recordMeta; lifecycle = $lifecycle }
        foreach ($field in $recordFields) { $metricRecord[$field] = $record[$field] }
        (Get-WorkingPlanMetrics @{ records = @($metricRecord); progress = $result.progress }).planMetrics[0]
    }
    $result['affectedEvidence'] = @(foreach ($event in $result.progress) {
        foreach ($item in $event.evidence) {
            if (-not $item.applicable) {
                [ordered]@{
                    planId = $event.planId; progressId = $event.entry.id; criterionId = $item.criterionId
                    evidenceBasis = $item.evidenceBasis; basisStatus = $item.basisStatus
                    basisReason = $item.basisReason; unavailableReferences = $item.unavailableReferences
                }
            }
        }
    })
    if ($Context) {
        $result['checkpointKey'] = $record.checkpointKey
        foreach ($event in $result.progress) {
            if ($event.planId -ceq $Id -and $event.entry.checkpointKey) {
                $result['checkpointKey'] = $event.entry.checkpointKey
                break
            }
        }
    }
    $result
}

function Get-PlanLifecyclePreview($State, $Index, [string]$Id, [string]$Operation) {
    $row = $Index[$Id]
    if ($null -eq $row) { Stop-PlanOperation 'The requested planning record was not found.' 'BLOCKED' }
    $version = $row.versions[-1]
    $record = $version.record
    $current = Get-PlanLifecycle $version
    $target = $lifecycleTargets[$Operation]
    $valid = if ($Operation -ceq 'Restore') { $current -cne 'active' }
    elseif ($Operation -ceq 'Delete') { $current -cne 'deleted' }
    else { $current -ceq 'active' }
    $blockers = @(
        if ($valid -and $Operation -ceq 'Restore') {
            foreach ($requiredId in @($record.parentId) + $record.dependencies) {
                if (-not $requiredId) { continue }
                $required = $Index[$requiredId].versions[-1]
                if ((Get-PlanLifecycle $required) -cne 'active') {
                    $relationship = if ($requiredId -ceq $record.parentId) { 'parent' } else { 'dependency' }
                    @{ id = $requiredId; title = $required.record.title; relationship = $relationship }
                }
            }
        }
        elseif ($valid) {
            foreach ($candidate in $Index.psbase.Values) {
                $dependent = $candidate.versions[-1]
                if ((Get-PlanLifecycle $dependent) -cne 'active') { continue }
                $other = $dependent.record
                $relationship = if ($other.parentId -ceq $Id) { 'child' }
                    elseif ($Id -cin $other.dependencies) { 'dependent' }
                if ($relationship) { @{ id = $other.id; title = $other.title; relationship = $relationship } }
            }
        }
    )
    [ordered]@{
        id = $Id; title = $record.title; kind = $record.kind; revisionNumber = $version.revisionNumber
        lifecycle = $current; targetLifecycle = $target; basis = $State.basis
        canApply = $valid -and $blockers.Count -eq 0
        blockers = $blockers
    }
}

function Assert-PlanBasis($Request, $State) {
    if ($Request['basis'] -isnot [string] -or $Request['basis'] -cne $State.basis) {
        Stop-PlanOperation 'The ledger or Git basis changed. Refresh and retry against the exact current basis.' 'BLOCKED'
    }
}

function Get-PlanPermanentDelete($State, $Index, $Request) {
    $ids = @(foreach ($value in (Get-PlanArray $Request['recordIds'] 'recordIds' 1024)) {
        Get-PlanId $value 'record ID'
    })
    Assert-UniqueValues $ids 'recordIds'
    if (!$ids.Count) { Stop-PlanOperation 'Select at least one planning record.' }
    foreach ($id in $ids) {
        if (!$Index.Contains($id)) { Stop-PlanOperation 'A selected record no longer exists. Refresh the planning records.' 'BLOCKED' }
    }
    $ids = Get-SortedPlanValues $ids
    $retired = @(if ($State.ledger.Contains('retiredIds')) { $State.ledger.retiredIds })
    $selected = [Collections.Generic.HashSet[string]]::new([string[]]$ids, [StringComparer]::Ordinal)
    $ledger = [ordered]@{
        schemaVersion = 1
        records = @(foreach ($row in $State.ledger.records) {
            if (!$selected.Contains($row.versions[-1].record.id)) { $row }
        })
        progress = $State.ledger.progress
        retiredIds = Get-SortedPlanValues ($retired + $ids)
    }
    $blockers = @(
        Get-PlanRetirementBlockers $State.ledger $ledger $ids
        if ($null -eq $State.delta) { @{ id = ''; relationship = 'ledger-conflict' } }
    )
    if (!$blockers.Count -and ![object]::ReferenceEquals($State.baseLedger, $State.ledger)) {
        # A dirty ledger must also prove the result against the committed history.
        # For an identical validated snapshot, the blockers already verify closure over
        # retained revisions and progress. The candidate only removes rows and reserves IDs.
        Assert-PlanLedger $ledger
        if ($null -eq (Get-PlanLedgerDelta $State.baseLedger $ledger)) {
            $blockers = @(@{ id = ''; relationship = 'committed-reference' })
        }
    }
    @{
        ledger = $ledger
        preview = [ordered]@{
            recordIds = $ids; basis = $State.basis; canApply = !$blockers.Count; blockers = $blockers
            fingerprint = Get-ContinuityValueHash @{ basis = $State.basis; recordIds = $ids; operation = 'PermanentDelete' }
            records = @(foreach ($id in $ids) {
                $row = $Index[$id]
                @{ id = $id; title = $row.versions[-1].record.title; revisionCount = $row.versions.Count
                   lifecycle = Get-PlanLifecycle $row.versions[-1] }
            })
        }
    }
}


function Get-PlanPublicationTarget($Repository, [bool]$Isolated) {
    $origins = @(Get-ContinuityLocalOrigin $Repository)
    if ($Isolated) {
        if ($origins.Count -ne 1 -or -not [IO.Path]::IsPathFullyQualified($origins[0])) {
            Stop-PlanOperation 'An isolated push requires one explicit local bare Git origin.' 'BLOCKED'
        }
        $origin = [IO.Path]::GetFullPath($origins[0])
        if ([IO.Path]::GetDirectoryName($origin) -ine [IO.Path]::GetDirectoryName($Repository.root) -or
            -not [IO.Directory]::Exists($origin) -or
            ((Get-Item -LiteralPath $origin).Attributes -band [IO.FileAttributes]::ReparsePoint) -or
            (Invoke-ContinuityGit $origin @('rev-parse', '--is-bare-repository')).Text.Trim() -cne 'true') {
            Stop-PlanOperation 'The isolated push destination must be a regular sibling bare repository.' 'BLOCKED'
        }
        $protocol = 'file'
    }
    else {
        Assert-PlanWriteScope $Repository $false
        $origin = $origins[0]
        if ($origin -cnotmatch '^(?:https://github\.com/|git@github\.com:|ssh://git@github\.com/)cirnetlab/cirnet-(?:devkit|testing|rules)(?:\.git)?/?\z') {
            Stop-PlanOperation 'Publication requires the canonical CIRNET DevKit origin.' 'BLOCKED'
        }
        $protocol = if ($origin.StartsWith('https://')) { 'https' } else { 'ssh' }
    }
    $fetch = (Invoke-ContinuityGit $Repository.root @('remote', 'get-url', '--all', 'origin')).Text.TrimEnd([char[]]@(10, 13))
    $push = (Invoke-ContinuityGit $Repository.root @('remote', 'get-url', '--push', '--all', 'origin')).Text.TrimEnd([char[]]@(10, 13))
    if ($fetch -cne $origins[0] -or $push -cne $origins[0]) {
        Stop-PlanOperation 'The configured Git destination differs from the verified origin.' 'BLOCKED'
    }
    @{ address = $origin; protocol = $protocol }
}

function Invoke-PlanRemoteGit($Repository, [string[]]$Arguments, [string]$Protocol, $Guard) {
    $process = [Diagnostics.ProcessStartInfo]::new((Get-Command git -CommandType Application | Select-Object -First 1).Path)
    $process.WorkingDirectory = $Repository.root
    $process.UseShellExecute = $false
    $process.RedirectStandardOutput = $true
    $process.RedirectStandardError = $true
    $process.RedirectStandardInput = $true
    foreach ($name in @('GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE', 'GIT_COMMON_DIR', 'GIT_NAMESPACE',
            'GIT_OBJECT_DIRECTORY', 'GIT_ALTERNATE_OBJECT_DIRECTORIES', 'GIT_CONFIG_PARAMETERS',
            'GIT_CONFIG_COUNT', 'GIT_CONFIG', 'GIT_PROTOCOL_FROM_USER')) {
        [void]$process.Environment.Remove($name)
    }
    $process.Environment['GIT_NO_LAZY_FETCH'] = '1'
    $process.Environment['GIT_ALLOW_PROTOCOL'] = $Protocol
    $process.Environment['GIT_TERMINAL_PROMPT'] = '0'
    $hooks = Join-Path $Repository.gitDirectory 'HEAD'
    if ($null -ne $Guard) {
        $hooks = $Guard.directory
        $process.Environment['CIRNET_PLAN_REMOTE'] = $Guard.address
        $process.Environment['CIRNET_PLAN_OLD_OID'] = $Guard.old
        $process.Environment['CIRNET_PLAN_NEW_OID'] = $Guard.new
    }
    $options = @('--no-optional-locks', '--no-replace-objects', '--no-pager',
        '-c', "core.hooksPath=$hooks", '-c', 'core.fsmonitor=false',
        '-c', 'remote.origin.mirror=false', '-c', 'push.pushOption=', '-c', 'http.followRedirects=false')
    foreach ($argument in ($options + $Arguments)) { $process.ArgumentList.Add($argument) }
    $result = Invoke-CirnetControlledProcess -Info $process -TimeoutSeconds 45 -StdoutLimit 64KB -StderrLimit 64KB -InputBytes ([byte[]]@())
    if ($result.State -ne 'Finished' -or $result.ExitCode -ne 0 -or $result.StdoutOverflow) {
        Stop-PlanOperation 'Git publication did not complete. Review remote access and refresh origin/master before retrying.' 'BLOCKED'
    }
    $utf8.GetString($result.Stdout).TrimEnd([char[]]@(10, 13))
}

function Get-PlanSyncStatus($Repository, $State) {
    $refs = $State.sync
    $status = [ordered]@{
        state = 'local'; sourcePath = $ledgerPath; destination = $masterRef; upstream = $upstreamRef
        publicationObservation = 'local-remote-tracking-ref'
        committedRevision = $refs.head; publishedRevision = $refs.published
        pendingRecordIds = @(); canCommit = $false; canPush = $false; reason = $refs.reason
        commitBlocker = ''; pushBlocker = ''
    }
    if (-not $status.reason -and $null -eq $State.delta) {
        $status.reason = 'The local ledger rewrites or omits revisions or progress committed on HEAD. Review both histories.'
    }
    if (-not $status.reason -and $refs.position -ceq 'conflicting') {
        $status.reason = 'Local master and origin/master diverged. Reconcile both exact histories with Git.'
    }
    if ($status.reason) {
        $status.state = 'conflicting'
        return $status
    }
    if ($refs.position -cin @('other-branch', 'behind')) {
        $status.state = $refs.position
        $status.reason = if ($refs.position -ceq 'behind') {
            'Local master is behind the observed origin/master. Review and fast-forward with Git before publishing.'
        } else { 'Select the canonical master worktree to publish management records.' }
        return $status
    }

    $status.pendingRecordIds = Get-SortedPlanValues @($State.delta.changes.psbase.Keys)
    if ($status.pendingRecordIds.Count) {
        $index = (Invoke-ContinuityGit $Repository.root @('ls-files', '-v', '-z', '--', $ledgerPath)).Text
        $staged = (Invoke-ContinuityGit $Repository.root @('diff', '--cached', '--quiet', $refs.head, '--', $ledgerPath) @(0, 1)).Code
        $status.canCommit = $index -ceq "H $ledgerPath$([char]0)" -and $staged -eq 0
        if (-not $status.canCommit) {
            $status.commitBlocker = 'The canonical ledger must be normally tracked, with no staged ledger change. Review and unstage the ledger with Git before committing from this dialog.'
        }
    }
    if ($refs.position -ceq 'ahead') {
        try {
            $null = Get-PlanPushCommits $Repository $refs
            $status.canPush = $true
        }
        catch {
            if (-not $_.Exception.Data.Contains('PlanStatus')) { throw }
            $status.pushBlocker = $_.Exception.Message
        }
    }
    $status.state = if ($status.pendingRecordIds.Count) { 'modified' }
    elseif ($refs.position -ceq 'ahead') { 'committed' }
    elseif ($refs.position -ceq 'published') { 'published' }
    else { 'local' }
    $status
}

function Select-PlanPublication($State, [string[]]$Ids) {
    $selection = [Collections.Generic.HashSet[string]]::new($Ids, [StringComparer]::Ordinal)
    $baseIndex = Get-RecordIndex $State.baseLedger
    $currentIndex = Get-RecordIndex $State.ledger
    $records = @(foreach ($id in $baseIndex.psbase.Keys) {
        if ($selection.Contains($id) -and !$currentIndex.Contains($id)) { continue }
        if ($selection.Contains($id)) { $currentIndex[$id] } else { $baseIndex[$id] }
    })
    $records += @(foreach ($id in $currentIndex.psbase.Keys) {
        if ($selection.Contains($id) -and -not $baseIndex.Contains($id)) { $currentIndex[$id] }
    })
    $progress = $State.baseLedger.progress + @(foreach ($event in $State.ledger.progress) {
        if ($selection.Contains($event.planId) -and $State.delta.newProgress.ContainsKey((Get-PlanProgressKey $event))) {
            $event
        }
    })
    $ledger = [ordered]@{ schemaVersion = 1; records = $records; progress = $progress }
    $retired = @(if ($State.baseLedger.Contains('retiredIds')) { $State.baseLedger.retiredIds })
    if ($State.ledger.Contains('retiredIds')) {
        $retired += @($State.ledger.retiredIds | Where-Object { $_ -cnotin $retired -and $selection.Contains($_) })
    }
    if ($retired.Count) { $ledger['retiredIds'] = Get-SortedPlanValues $retired }
    try { Assert-PlanLedger $ledger }
    catch { Stop-PlanOperation 'The selected records do not form a valid ledger. Include their required parent or dependency changes and preview again.' 'BLOCKED' }
    if ($null -eq (Get-PlanLedgerDelta $State.baseLedger $ledger)) {
        Stop-PlanOperation 'The selected changes would remove referenced records or protected history.' 'BLOCKED'
    }
    $ledger
}

function Get-PlanPushCommits($Repository, $Refs) {
    $range = "$($Refs.published)..$($Refs.head)"
    $commits = (Invoke-ContinuityGit $Repository.root @('rev-list', '--reverse', '--max-count=257', $range)).Text.Trim() -split '\r?\n'
    if ($commits.Count -gt 256) { Stop-PlanOperation 'The unpublished master history exceeds the management review limit.' 'BLOCKED' }
    $parent = $Refs.published
    foreach ($commit in $commits) {
        $line = (Invoke-ContinuityGit $Repository.root @('rev-list', '--parents', '--max-count=1', $commit)).Text.Trim()
        if ($line -cne "$commit $parent") {
            Stop-PlanOperation 'The unpublished master range includes a merge. Review and publish that range using the normal Git workflow.' 'BLOCKED'
        }
        $changed = (Invoke-ContinuityGit $Repository.root @('diff-tree', '--no-commit-id', '--name-only',
            '--no-renames', '-r', '-z', $commit)).Text
        if ($changed -cne "$ledgerPath$([char]0)") {
            Stop-PlanOperation 'The unpublished master range includes a commit outside planning. Review and publish that range using the normal Git workflow.' 'BLOCKED'
        }
        $parent = $commit
    }
    $commits
}

function Get-PlanPushLedger($Repository, $State, [string[]]$Commits) {
    $before = Get-CommitPlanLedger $Repository $State.sync.published
    $prior = $before
    foreach ($commit in $Commits) {
        $ledger = Get-CommitPlanLedger $Repository $commit
        if ($null -eq (Get-PlanLedgerDelta $prior $ledger)) {
            Stop-PlanOperation 'The unpublished master range rewrites prior planning records or progress.' 'BLOCKED'
        }
        $prior = $ledger
    }
    @{ ledger = $prior; delta = Get-PlanLedgerDelta $before $prior }
}

function Get-PlanPublicationPreview($Repository, $State, $Request, [bool]$Isolated) {
    $operation = Get-PlanChoice $Request['operation'] 'operation' @('commit', 'push')
    $status = Get-PlanSyncStatus $Repository $State
    if ($status.reason) { Stop-PlanOperation $status.reason 'BLOCKED' }
    $unmerged = (Invoke-ContinuityGit $Repository.root @('ls-files', '--unmerged', '-z')).Text
    $interrupted = @('MERGE_HEAD', 'CHERRY_PICK_HEAD', 'REVERT_HEAD', 'rebase-merge', 'rebase-apply', 'sequencer') |
        Where-Object { Test-Path -LiteralPath (Join-Path $Repository.gitDirectory $_) }
    if ($unmerged -or $interrupted) { Stop-PlanOperation 'Finish the active Git operation before publishing.' 'BLOCKED' }
    $target = $null
    $commits = @()
    if ($operation -ceq 'commit') {
        Assert-PlanWriteScopeForPublication $Repository $Isolated
        if ($status.commitBlocker) { Stop-PlanOperation $status.commitBlocker 'BLOCKED' }
        if (-not $status.canCommit) { Stop-PlanOperation 'There are no pending planning record changes to commit.' 'BLOCKED' }
        $ids = @(foreach ($value in (Get-PlanArray $Request['recordIds'] 'recordIds' 1024)) {
            Get-PlanId $value 'record ID'
        })
        Assert-UniqueValues $ids 'recordIds'
        if (-not $ids.Count) { $ids = $status.pendingRecordIds }
        foreach ($id in $ids) {
            if (-not $State.delta.changes.Contains($id)) { Stop-PlanOperation 'A selected record has no pending changes.' 'BLOCKED' }
        }
        $ids = Get-SortedPlanValues $ids
        $ledger = Select-PlanPublication $State $ids
        $delta = $State.delta
    }
    else {
        if ($Request.Contains('recordIds')) { Stop-PlanOperation 'Push publishes the exact approved Git commits and takes no recordIds.' }
        if ($status.pushBlocker) { Stop-PlanOperation $status.pushBlocker 'BLOCKED' }
        if (-not $status.canPush) { Stop-PlanOperation 'There are no reviewed master commits ahead of the observed origin/master.' 'BLOCKED' }
        $target = Get-PlanPublicationTarget $Repository $Isolated
        $commits = @(Get-PlanPushCommits $Repository $State.sync)
        $prepared = Get-PlanPushLedger $Repository $State $commits
        $ledger = $prepared.ledger
        $delta = $prepared.delta
        $ids = Get-SortedPlanValues @($delta.changes.psbase.Keys)
    }
    $text = (ConvertTo-Json -InputObject $ledger -Depth 16).Replace("`r`n", "`n") + [char]10
    if ($utf8.GetByteCount($text) -gt 16MB) { Stop-PlanOperation 'The publication ledger exceeds the supported size limit.' 'BLOCKED' }
    $preview = [ordered]@{
        operation = $operation; sourcePath = $ledgerPath; destination = $masterRef
        remote = if ($target) { $target.address }; recordIds = $ids; commits = $commits
        committedRevision = $State.sync.head; publishedRevision = $State.sync.published
        ledgerSha256 = Get-ContinuityTextHash $text
        changes = @(foreach ($id in $ids) { $delta.changes[$id] })
    }
    $preview['fingerprint'] = Get-ContinuityValueHash @{ preview = $preview; worktree = $State.basis }
    @{ preview = $preview; text = $text; target = $target }
}

function Assert-PlanWriteScopeForPublication($Repository, [bool]$Isolated) {
    if ($Isolated -and @(Get-ContinuityLocalOrigin $Repository).Count) {
        $null = Get-PlanPublicationTarget $Repository $true
        return
    }
    Assert-PlanWriteScope $Repository $Isolated
}

function Write-PlanGitHook([string]$Path, [string]$Script) {
    [IO.File]::WriteAllText($Path, $Script.Replace([string][char]13, '').TrimStart([char]10) + [char]10, $utf8)
    if (!$IsWindows) {
        [IO.File]::SetUnixFileMode($Path, [IO.UnixFileMode]::UserRead -bor
            [IO.UnixFileMode]::UserWrite -bor [IO.UnixFileMode]::UserExecute)
    }
}

function Save-PlanPublication($Repository, $State, $Publication) {
    $root = $Repository.root
    $scratch = [IO.Directory]::CreateTempSubdirectory('cirnet-master-commit-')
    $management = Join-Path $scratch.FullName 'management'
    $file = Join-Path $scratch.FullName $ledgerPath
    $hook = Join-Path $scratch.FullName 'reference-transaction'
    try {
        [void][IO.Directory]::CreateDirectory($management)
        [IO.File]::WriteAllText($file, $Publication.text, $utf8)
        $blob = (Invoke-ContinuityGit $root @('hash-object', '--no-filters', '--', $file)).Text.Trim()
        $expected = $State.sync.head
        # Git owns the branch and index transaction. The guard validates its actual old ref and approved bytes.
        Write-PlanGitHook $hook @"
#!/bin/sh
[ "`$1" = prepared ] || exit 0
master=
head=
zero=0000000000000000000000000000000000000000
while IFS=' ' read -r old new ref; do
    case "`$ref" in
        $masterRef)
            [ "`$old" = "$expected" ] || exit 1
            # Git holds the real index lock. Ignore the temporary commit index passed to hooks.
            env -u GIT_INDEX_FILE git diff --cached --quiet "$expected" -- "$ledgerPath" || exit 1
            [ "`$(env -u GIT_INDEX_FILE git ls-files -v -- "$ledgerPath" | tr -d '\r')" = "H $ledgerPath" ] || exit 1
            [ "`$(git rev-parse "`$new:$ledgerPath" | tr -d '\r')" = "$blob" ] || exit 1
            [ "`$(git diff-tree --no-commit-id --name-only --no-renames -r "`$new" | tr -d '\r')" = "$ledgerPath" ] || exit 1
            master=1 ;;
        HEAD) [ "`$old" = "$expected" ] || exit 1; head=1 ;;
        AUTO_MERGE) [ "`$old`$new" = "`$zero`$zero" ] || exit 1 ;;
        *) exit 1 ;;
    esac
done
[ -z "`$head" ] || [ "`$master" = 1 ]
"@
        if ((Get-PlanState $Repository -BasisOnlyFrom $State).basis -cne $State.basis) {
            Stop-PlanOperation 'The planning ledger or Git basis changed. Review a fresh preview.' 'BLOCKED'
        }
        # git commit --only builds the complete tree from HEAD and keeps unrelated entries in the real index.
        $result = Invoke-ContinuityGit $root @("--work-tree=$($scratch.FullName)", '-c',
            "core.hooksPath=$($scratch.FullName)", 'commit', '--only', '--no-gpg-sign',
            '-m', 'Update reviewed development records', '--', $ledgerPath) @(0, 1, 128)
        if ($result.Code -ne 0) {
            Stop-PlanOperation 'Git could not commit the exact selected records on master. Review the repository state before retrying.' 'BLOCKED'
        }
    }
    finally {
        [IO.File]::Delete($hook)
        [IO.File]::Delete($file)
        if ([IO.Directory]::Exists($management)) { [IO.Directory]::Delete($management) }
        $scratch.Delete()
    }
}

function Send-PlanPublication($Repository, $State, $Publication) {
    $target = $Publication.target
    if ((Get-PlanState $Repository -BasisOnlyFrom $State).basis -cne $State.basis -or
        (Get-PlanPublicationTarget $Repository ($target.protocol -ceq 'file')).address -cne $target.address) {
        Stop-PlanOperation 'The Git basis or verified origin changed. Review a fresh preview before pushing.' 'BLOCKED'
    }
    # Match the advertisement from this ordinary push. Git also checks the advertised old object on the server.
    $directory = [IO.Directory]::CreateTempSubdirectory('cirnet-master-push-')
    $hookPath = Join-Path $directory.FullName 'pre-push'
    try {
        Write-PlanGitHook $hookPath @"
#!/bin/sh
set -f
[ "`$1" = origin ] && [ "`$2" = "`$CIRNET_PLAN_REMOTE" ] || exit 1
IFS=' ' read -r local_ref local_oid remote_ref remote_oid extra || exit 1
[ -z "`$extra" ] && [ "`$local_oid" = "`$CIRNET_PLAN_NEW_OID" ] &&
  [ "`$remote_ref" = "$masterRef" ] && [ "`$remote_oid" = "`$CIRNET_PLAN_OLD_OID" ] || exit 1
if IFS= read -r extra; then exit 1; fi
exit 0
"@
        $guard = @{ directory = $directory.FullName; address = $target.address; old = $State.sync.published; new = $State.sync.head }
        $null = Invoke-PlanRemoteGit $Repository @('push', '--porcelain', '--no-follow-tags', '--no-signed',
            '--recurse-submodules=no', '--receive-pack=git-receive-pack', 'origin',
            "$($State.sync.head):$masterRef") $target.protocol $guard
    }
    finally {
        [IO.File]::Delete($hookPath)
        $directory.Delete()
    }
}

function Invoke-PlanPublication($Repository, [string]$Action, $Request, [bool]$Owner, [bool]$Isolated) {
    $fields = @('operation', 'recordIds')
    if ($Action -ceq 'Publish') { $fields += @('fingerprint', 'confirmOwner') }
    Assert-PlanFields $Request $fields "$Action request"
    if ($Action -ceq 'PreviewPublication') {
        return (Get-PlanPublicationPreview $Repository (Get-PlanState $Repository) $Request $Isolated).preview
    }
    if ($Request.Contains('confirmOwner') -and $Request['confirmOwner'] -isnot [bool]) {
        Stop-PlanOperation 'confirmOwner must be a boolean.'
    }
    if (-not ($Owner -or $Request['confirmOwner'])) {
        Stop-PlanOperation 'Publication requires explicit owner confirmation for the reviewed operation.' 'BLOCKED'
    }
    $worktreeLock = Lock-PlanWorktree $Repository.root
    try {
        $state = Get-PlanState $Repository
        $publication = Get-PlanPublicationPreview $Repository $state $Request $Isolated
        if ($Request['fingerprint'] -isnot [string] -or $Request['fingerprint'] -cne $publication.preview.fingerprint) {
            Stop-PlanOperation 'Publication scope or Git state changed. Review a fresh preview before confirming.' 'BLOCKED'
        }
        if ($publication.preview.operation -ceq 'commit') { Save-PlanPublication $Repository $state $publication }
        else { Send-PlanPublication $Repository $state $publication }
        Get-PlanSyncStatus $Repository (Get-PlanState $Repository)
    }
    finally {
        try { $worktreeLock.ReleaseMutex() }
        finally { $worktreeLock.Dispose() }
    }
}
function Test-PlanCommittedHistory($Repository, $Request) {
    Assert-PlanFields $Request @('baseRevision', 'revision') 'ValidateHistory request'
    foreach ($field in @('baseRevision', 'revision')) {
        $value = $Request[$field]
        if ($value -isnot [string] -or $value -cnotmatch '^[a-f0-9]{40}\z') {
            Stop-PlanOperation 'ValidateHistory requires two exact lowercase commit IDs.'
        }
        $commit = (Invoke-ContinuityGit $Repository.root @('rev-parse', '--verify', '--quiet', "$value^{commit}") @(0, 1)).Text.Trim()
        if ($commit -cne $value) { Stop-PlanOperation 'An exact validation commit is not available.' 'BLOCKED' }
    }
    $base = $Request['baseRevision']
    $head = $Request['revision']
    if (-not (Test-PlanAncestor $Repository $base $head)) {
        Stop-PlanOperation 'The ledger validation base is outside the selected commit history.' 'BLOCKED'
    }
    $edges = (Invoke-ContinuityGit $Repository.root @('log', '--format=%H %P', '--full-history', '--reverse',
        '--diff-merges=first-parent', "$base..$head", '--', $ledgerPath)).Text -split '\r?\n'
    $baseLedger = Get-CommitPlanLedger $Repository $base
    $lastCommit = $base
    $lastLedger = $baseLedger
    foreach ($edge in $edges) {
        if (-not $edge) { continue }
        $commit, $parent = $edge.Split(' ', [StringSplitOptions]::RemoveEmptyEntries) | Select-Object -First 2
        # Validate introduced ledger changes against their actual first parent, including intermediate changes.
        $previous = if ($parent -ceq $lastCommit) { $lastLedger }
        elseif ($parent) { Get-CommitPlanLedger $Repository $parent }
        else { @{ schemaVersion = 1; records = @(); progress = @() } }
        $lastLedger = Get-CommitPlanLedger $Repository $commit -Required
        $lastCommit = $commit
        if ($null -eq (Get-PlanLedgerDelta $previous $lastLedger)) {
            Stop-PlanOperation "Commit $commit rewrites or omits existing planning revisions or progress."
        }
    }
    $finalLedger = if ($lastCommit -ceq $head -and $lastCommit -cne $base) { $lastLedger }
    else { Get-CommitPlanLedger $Repository $head -Required }
    $delta = Get-PlanLedgerDelta $baseLedger $finalLedger
    if ($null -eq $delta) { Stop-PlanOperation 'The final ledger rewrites or omits existing revisions or progress.' }
    @{ baseRevision = $base; revision = $head; sourcePath = $ledgerPath }
}

function Invoke-PlanAction($Repository, [string]$Action, $Request, [bool]$Owner, [bool]$Isolated) {
    if ($Action -ceq 'ValidateHistory') { return Test-PlanCommittedHistory $Repository $Request }
    if ($Action -in @('PreviewPublication', 'Publish')) {
        return Invoke-PlanPublication $Repository $Action $Request $Owner $Isolated
    }
    if ($Action -ceq 'SyncStatus') {
        if ($null -ne $Request) { Assert-PlanFields $Request @() 'SyncStatus request' }
        try { return Get-PlanSyncStatus $Repository (Get-PlanState $Repository) }
        catch {
            if (-not $_.Exception.Data.Contains('PlanStatus')) { throw }
            $unavailable = @{ sync = @{ head = ''; published = ''; position = 'conflicting'; reason = $_.Exception.Message }; delta = $null }
            return Get-PlanSyncStatus $Repository $unavailable
        }
    }
    switch ($Action) {
        'Save' {
            Assert-PlanFields $Request @('basis', 'confirmOwner', 'record') 'Save request'
            if ($Request.Contains('confirmOwner') -and $Request['confirmOwner'] -isnot [bool]) {
                Stop-PlanOperation 'confirmOwner must be a boolean.'
            }
            if (-not ($Owner -or $Request['confirmOwner'])) {
                Stop-PlanOperation 'Saving an owner revision requires explicit owner confirmation.' 'BLOCKED'
            }
        }
        'PreviewLifecycle' {
            $fields = if ($Request -is [Collections.IDictionary] -and $Request['operation'] -ceq 'PermanentDelete') {
                @('recordIds', 'operation')
            } else { @('id', 'operation') }
            Assert-PlanFields $Request $fields 'PreviewLifecycle request'
        }
        'PermanentDelete' {
            Assert-PlanFields $Request @('recordIds', 'basis', 'fingerprint', 'confirmOwner') 'PermanentDelete request'
            if ($Request['confirmOwner'] -isnot [bool] -or !$Request['confirmOwner']) {
                Stop-PlanOperation 'Permanent deletion requires explicit confirmation of the reviewed selection.' 'BLOCKED'
            }
        }
        { $_ -cin @('Archive', 'Delete', 'Restore') } {
            Assert-PlanFields $Request @('id', 'basis', 'confirmOwner') "$Action request"
            if ($Request.Contains('confirmOwner') -and $Request['confirmOwner'] -isnot [bool]) {
                Stop-PlanOperation 'confirmOwner must be a boolean.'
            }
            if (-not ($Owner -or $Request['confirmOwner'])) {
                Stop-PlanOperation 'A lifecycle change requires explicit owner confirmation.' 'BLOCKED'
            }
        }
        'RecordProgress' {
            Assert-PlanFields $Request @('id', 'basis', 'entry') 'RecordProgress request'
            Assert-PlanFields $Request['entry'] $progressFields 'entry'
        }
        { $_ -in @('Read', 'Context') } { Assert-PlanFields $Request @('id', 'publishedRevision') "$Action request" }
        'List' {
            if ($null -ne $Request) {
                Assert-PlanFields $Request @('publishedRevision', 'includeInactive', 'summaryOnly') 'List request'
                foreach ($name in @('includeInactive', 'summaryOnly')) {
                    if ($Request.Contains($name) -and $Request[$name] -isnot [bool]) {
                        Stop-PlanOperation "$name must be a boolean."
                    }
                }
            }
        }
        'Export' { Assert-PlanFields $Request @('publishedRevision') 'Export request' }
    }
    $writes = $Action -in @('Save', 'RecordProgress', 'Archive', 'Delete', 'Restore', 'PermanentDelete')
    $mutex = if ($writes) { Lock-PlanWorktree $Repository.root }
    try {
        if ($writes) { Assert-PlanWriteScope $Repository $Isolated }
        $fromPublication = $null -ne $Request -and $Request.Contains('publishedRevision')
        if ($Action -ceq 'Export' -and -not $fromPublication) {
            Stop-PlanOperation 'Export requires an exact publishedRevision.'
        }
        $retirement = $Action -ceq 'PermanentDelete' -or
            ($Action -ceq 'PreviewLifecycle' -and $Request['operation'] -ceq 'PermanentDelete')
        $state = if ($fromPublication) { Get-PublishedPlanState $Repository $Request['publishedRevision'] }
        else {
            $local = Get-PlanState $Repository -SkipDelta:(!$retirement)
            if (-not $Isolated -and $local.sync.branch -cne $masterRef) {
                Stop-PlanOperation 'Open the master worktree or supply the exact publishedRevision on origin/master.' 'BLOCKED'
            }
            $local
        }
        $index = if ($fromPublication) { Get-RecordIndex $state.ledger } else { $state.index }

        switch ($Action) {
            'Export' {
                return [ordered]@{
                    authority = $state.authority; sourcePath = $ledgerPath
                    publishedRevision = $state.publishedRevision; ledger = $state.ledger
                }
            }
            'List' {
                $includeInactive = $null -ne $Request -and $Request['includeInactive']
                $summaryOnly = $null -ne $Request -and $Request['summaryOnly']
                $projection = @{ observations = @{}; dependencies = @{} }
                $fields = if ($summaryOnly) {
                    @('id', 'kind', 'title', 'parentId', 'scope', 'repository', 'status', 'order', 'acceptanceCriteria')
                } else { $recordFields }
                $records = @(
                    $versions = @(foreach ($row in $index.psbase.Values) {
                        $latest = $row.versions[-1]
                        if ($includeInactive -or (Get-PlanLifecycle $latest) -ceq 'active') { $latest }
                    })
                    foreach ($version in ($versions | Sort-Object -Property { $_.record.order }, { $_.record.id })) {
                        $lifecycle = Get-PlanLifecycle $version
                        $summary = [ordered]@{}
                        foreach ($field in $fields) { $summary[$field] = $version.record[$field] }
                        $summary['lifecycle'] = $lifecycle
                        $summary['meta'] = if ($summaryOnly) {
                            @{ revisionNumber = $version.revisionNumber; savedAt = $version.savedAt }
                        } else { Get-PlanVersionMeta $version $index $state.references $projection }
                        $summary
                    }
                )
                $progressScope = if ($summaryOnly) {
                    ,@(foreach ($record in $records) {
                        if ($record.kind -ceq 'plan' -and $record.status -ceq 'approved' -and $record.lifecycle -ceq 'active') {
                            $record.id
                        }
                    })
                }
                $progress = @(Get-PlanProgressView $state $index $progressScope $projection)
                $planningState = Get-WorkingPlanMetrics @{ records = $records; progress = $progress }
                if ($summaryOnly) {
                    foreach ($record in $records) { $record.Remove('acceptanceCriteria') }
                }
                return [ordered]@{
                    authority = $state.authority
                    sourcePath = $ledgerPath
                    publishedRevision = $state.publishedRevision
                    basis = $state.basis
                    records = $records
                    progress = @(if (!$summaryOnly) { $progress })
                    planningState = $planningState
                }
            }
            'PreviewLifecycle' {
                if ($Request['operation'] -ceq 'PermanentDelete') {
                    return (Get-PlanPermanentDelete $state $index $Request).preview
                }
                $id = Get-PlanId $Request['id'] 'id'
                $operation = Get-PlanChoice $Request['operation'] 'operation' @('Archive', 'Delete', 'Restore')
                return Get-PlanLifecyclePreview $state $index $id $operation
            }
            'PermanentDelete' {
                Assert-PlanBasis $Request $state
                $operation = Get-PlanPermanentDelete $state $index $Request
                if ($Request['fingerprint'] -cne $operation.preview.fingerprint) {
                    Stop-PlanOperation 'The exact deletion preview no longer matches the selection. Review a fresh preview.' 'BLOCKED'
                }
                if (!$operation.preview.canApply) {
                    Stop-PlanOperation 'The selection contains protected records or retained references. Review a fresh deletion preview.' 'BLOCKED'
                }
                $state.ledger = $operation.ledger
                $saved = Write-PlanState $Repository $state
                return @{ basis = $saved.basis; removedRecordIds = $operation.preview.recordIds }
            }
            { $_ -cin @('Archive', 'Delete', 'Restore') } {
                Assert-PlanBasis $Request $state
                $id = Get-PlanId $Request['id'] 'id'
                $preview = Get-PlanLifecyclePreview $state $index $id $Action
                if (-not $preview.canApply) {
                    $ids = @($preview.blockers | ForEach-Object { $_.id } | Sort-Object -Unique)
                    if ($ids.Count) {
                        $listed = ($ids | Select-Object -First 10) -join ', '
                        Stop-PlanOperation "$Action is blocked by $($ids.Count) related record(s): $listed." 'BLOCKED'
                    }
                    Stop-PlanOperation "$Action is not available for the current lifecycle state." 'BLOCKED'
                }
                $row = $index[$id]
                $row.versions += [ordered]@{
                    revisionNumber = $row.versions.Count + 1; savedAt = Get-PlanTimestamp
                    record = $row.versions[-1].record; lifecycle = $preview.targetLifecycle
                }
                Assert-PlanGraph $index
            }
            'Save' {
                Assert-PlanBasis $Request $state
                $record = ConvertTo-PlanRecord $Request['record']
                $id = $record.id
                $row = $index[$id]
                if ($null -eq $row) {
                    if ($state.ledger.Contains('retiredIds') -and $id -cin $state.ledger.retiredIds) {
                        Stop-PlanOperation 'This ID belongs to a permanently deleted record. Choose a new ID.' 'BLOCKED'
                    }
                    $row = [ordered]@{ versions = @() }
                    $state.ledger.records += $row
                    $index[$id] = $row
                }
                else {
                    if ((Get-PlanLifecycle $row.versions[-1]) -cne 'active') {
                        Stop-PlanOperation 'Restore the inactive planning record before editing it.' 'BLOCKED'
                    }
                    $latest = $row.versions[-1].record
                    if ($latest.kind -cne $record.kind) { Stop-PlanOperation 'An existing record cannot change kind.' }
                    if ((Get-ContinuityValueHash $latest) -ceq (Get-ContinuityValueHash $record)) {
                        return Get-PlanReadResult $state $index $id $false
                    }
                }
                $row.versions += [ordered]@{ revisionNumber = $row.versions.Count + 1; savedAt = Get-PlanTimestamp; record = $record }
                Assert-PlanGraph $index
            }
            'RecordProgress' {
                $id = Get-PlanId $Request['id'] 'id'
                $row = $index[$id]
                if ($null -eq $row) { Stop-PlanOperation 'The requested plan was not found.' 'BLOCKED' }
                if ((Get-PlanLifecycle $row.versions[-1]) -cne 'active') {
                    Stop-PlanOperation 'Restore the inactive plan before recording progress.' 'BLOCKED'
                }
                $entryId = Get-PlanId $Request['entry']['id'] 'entry.id'
                foreach ($event in $state.ledger.progress) {
                    if ($event.planId -cne $id -or $event.entry.id -cne $entryId) { continue }
                    $retry = ConvertTo-ProgressEntry $Request['entry'] $row.versions[$event.revisionNumber - 1].record
                    if ((Get-ContinuityValueHash $retry) -ceq (Get-ContinuityValueHash $event.entry)) {
                        return Get-PlanReadResult $state $index $id $false
                    }
                    Stop-PlanOperation 'This progress ID has already been recorded with different contents.' 'BLOCKED'
                }
                Assert-PlanBasis $Request $state
                $latest = $row.versions[-1]
                if ($latest.record.kind -cne 'plan' -or $latest.record.status -cne 'approved') {
                    Stop-PlanOperation 'Progress requires a current approved plan.' 'BLOCKED'
                }
                $entry = ConvertTo-ProgressEntry $Request['entry'] $latest.record
                $currentBasis = Get-PlanEvidenceBasis $latest.record $index $state.references
                $evidenceBasis = [ordered]@{}
                foreach ($observation in $entry.evidence) {
                    if ($currentBasis.Contains($observation.criterionId)) {
                        $evidenceBasis[$observation.criterionId] = $currentBasis[$observation.criterionId]
                    }
                }
                $state.ledger.progress += [ordered]@{
                    planId = $id
                    revisionNumber = $latest.revisionNumber
                    recordedAt = Get-PlanTimestamp
                    evidenceBasis = $evidenceBasis
                    entry = $entry
                }
            }
            default { return Get-PlanReadResult $state $index (Get-PlanId $Request['id'] 'id') ($Action -ceq 'Context') }
        }
        $saved = Write-PlanState $Repository $state
        Get-PlanReadResult $saved $saved.index $id $false
    }
    finally {
        if ($null -ne $mutex) {
            try { $mutex.ReleaseMutex() }
            finally { $mutex.Dispose() }
        }
    }
}

Export-ModuleMember -Function Stop-PlanOperation, ConvertFrom-PlanJson, Read-PlanText, Invoke-PlanAction
