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
