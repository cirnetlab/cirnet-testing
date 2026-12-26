function ConvertTo-VerificationActivityTime($Value) {
    if ($Value -is [datetime]) { return [datetimeoffset]::new($Value.ToUniversalTime()) }
    if ($Value -isnot [string] -or $Value -cnotmatch '^\d{4}-\d{2}-\d{2}(?:T\d{2}:\d{2}:\d{2}(?:\.\d{1,7})?(?:Z|[+-]\d{2}:\d{2}))?$') {
        throw 'Activity dates require an ISO date or a timestamp with a time zone.'
    }
    [datetimeoffset]::Parse($Value, [Globalization.CultureInfo]::InvariantCulture,
        [Globalization.DateTimeStyles]::AssumeUniversal).ToUniversalTime()
}

function Read-VerificationActivityFile([IO.DirectoryInfo]$Directory, [string]$Name, [string[]]$Repositories, [ref]$ByteBudget) {
    $path = Join-Path $Directory.FullName $Name
    $file = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue
    if (!$file) { return }
    if ($file.Name -cne $Name -or $file.PSIsContainer -or ($file.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Unsupported verification activity record path.'
    }
    $record = ConvertFrom-ContinuityJson (Read-ContinuityBytes $path $script:reportLimit $ByteBudget) -UniqueProperties
    if ($record['repository'] -cnotin $Repositories) { return }
    if ($record['schemaVersion'] -ne 1 -or $record['runId'] -cne $Directory.Name -or
        $record['revision'] -cnotmatch '^[a-f0-9]{40}$' -or
        $record['checkId'] -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}$') {
        throw 'Invalid verification activity record.'
    }
    $record
}

function Get-VerificationActivityRow([IO.DirectoryInfo]$Directory, [string[]]$Repositories, [ref]$ByteBudget) {
    # The storage root and enumerated run directory were checked once. Avoid a
    # fresh scan of sibling run names for each file.
    $record = Read-VerificationActivityFile $Directory 'report.json' $Repositories $ByteBudget
    $completed = $null -ne $record
    if (!$completed) {
        $record = Read-VerificationActivityFile $Directory 'status.json' $Repositories $ByteBudget
        if (!$record) { return }
        if (Test-VerificationOwnerRunning $record) {
            $record['state'] = if ([IO.File]::Exists((Join-Path $Directory.FullName 'cancel.requested'))) { 'Cancelling' } else { 'Running' }
            $record['status'] = 'NOT_RUN'
        }
        else {
            $record['state'] = 'Interrupted'
            $record['status'] = 'BLOCKED'
            $record['reason'] = 'The verification host could not be confirmed before recording results.'
        }
        # A report may have been published while inspecting the owner process.
        $terminal = Read-VerificationActivityFile $Directory 'report.json' $Repositories $ByteBudget
        if ($terminal) { $record = $terminal; $completed = $true }
    }
    if ($record['status'] -cnotin @('PASS', 'FAIL', 'BLOCKED', 'NOT_RUN', 'CANCELLED')) {
        throw 'Unsupported verification activity status.'
    }
    $started = ConvertTo-VerificationActivityTime $record['startedAt']
    $finished = if ($record['completedAt']) { (ConvertTo-VerificationActivityTime $record['completedAt']).ToString('o') }
    $kind = $record['kind']
    if (!$kind) { $kind = if ($record['benchmark'] -or $record['checkId'] -ceq 'rust-benchmark') { 'software-benchmark' } else { 'test' } }
    $benchmark = if ($record['benchmark'] -is [Collections.IDictionary]) {
        $stats = [ordered]@{}
        foreach ($key in @('workload','methodology','unit','warmupCount','sampleCount','minMs','meanMs','medianMs',
            'p90Ms','p95Ms','p99Ms','maxMs','totalMs','rangeMs','standardDeviationMs','varianceMs2','coefficientVariationPercent','throughput','throughputUnit','measurementStatus','compatibilityKey')) {
            if ($record['benchmark'].Contains($key)) { $stats[$key] = $record['benchmark'][$key] }
        }
        $stats
    }
    $profile = if ($record['provenance'] -is [Collections.IDictionary] -and
        $record['provenance']['profile'] -is [Collections.IDictionary] -and $record['provenance']['profile']['sha256'] -cmatch '^[a-f0-9]{64}$') {
        $record['provenance']['profile']['sha256']
    } elseif ($record['profileSha256'] -cmatch '^[a-f0-9]{64}$') { $record['profileSha256'] }
    $benchmarkConfiguration = if ($profile -and $completed -and $kind -ceq 'software-benchmark' -and
        $record['provenance'] -is [Collections.IDictionary] -and
        $record['provenance']['profile'] -is [Collections.IDictionary] -and
        $record['provenance']['profile']['benchmarkConfigurationSha256'] -cmatch '^[a-f0-9]{64}$') {
        $record['provenance']['profile']['benchmarkConfigurationSha256']
    }
    $benchmarkProfile = if ($benchmarkConfiguration) { "configuration:$benchmarkConfiguration" } else { "profile:$profile" }
    [ordered]@{
        runId = $Directory.Name; checkId = $record['checkId']; repository = $record['repository']; revision = $record['revision']
        kind = $kind; status = $record['status']; state = $record['state']; completed = $completed
        startedAt = $started.ToString('o'); completedAt = $finished; durationMs = $record['durationMs']
        reportPath = if ($completed) { Join-Path $Directory.FullName 'report.json' }
        step = $record['step']; completedSteps = $record['completedSteps']; totalSteps = $record['totalSteps']
        reason = $record['reason']; benchmark = $benchmark; counts = $record['counts']; profile = $profile
        benchmarkProfile = $benchmarkProfile
    }
}

function Get-VerificationActivity([string]$Storage, [string]$Repository, $Request, [switch]$DiscoverStorage, [string]$Revision) {
    $limit = $Request['limit'] ?? 30
    $offset = $Request['offset'] ?? 0
    if ($limit -isnot [long] -and $limit -isnot [int]) { throw 'Activity limit requires an integer.' }
    if ($offset -isnot [long] -and $offset -isnot [int]) { throw 'Activity offset requires an integer.' }
    $scanLimit = 4096
    if ($limit -lt 1 -or $limit -gt 100 -or $offset -lt 0 -or $offset -gt $scanLimit) {
        throw 'Activity limit must be between 1 and 100 and offset between 0 and 4096.'
    }
    $allowed = @{
        kind = @('test', 'analysis', 'software-benchmark')
        status = @('PASS', 'FAIL', 'BLOCKED', 'NOT_RUN', 'CANCELLED')
        state = @('active', 'completed', 'interrupted', 'monitoring')
        lifecycle = @('Running', 'Cancelling', 'Interrupted')
        sort = @('checkId', 'status', 'state', 'startedAt', 'durationMs', 'repository', 'runId')
    }
    foreach ($key in $allowed.Keys) {
        if ($Request.Contains($key) -and $Request[$key] -cnotin $allowed[$key]) { throw "Invalid Activity $key filter." }
    }
    if ($Request.Contains('lifecycle') -and $Request['state'] -cne 'monitoring') {
        throw 'Activity lifecycle requires the monitoring scope.'
    }
    if ($Request.Contains('descending') -and $Request['descending'] -isnot [bool]) { throw 'Activity descending requires a boolean.' }
    $baselineFor = $Request['baselineFor']
    if ($Request.Contains('baselineFor') -and ($baselineFor -isnot [string] -or $baselineFor -cnotmatch '^[a-f0-9]{32}\z' -or
        $Request.Contains('repositories') -or $Request.Contains('lifecycle'))) { throw 'Activity baseline discovery requires one candidate in the selected repository.' }
    $workloadFilter = $Request['workload']
    if ($Request.Contains('workload') -and ($workloadFilter -isnot [string] -or $workloadFilter -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}\z')) {
        throw 'Invalid Activity workload filter.'
    }
    $search = $Request['search']
    if ($Request.Contains('search') -and ($search -isnot [string] -or $search.Length -gt 256)) {
        throw 'Activity search accepts up to 256 text characters.'
    }
    $from = if ($Request.Contains('from')) { ConvertTo-VerificationActivityTime $Request['from'] }
    $through = if ($Request.Contains('to')) { ConvertTo-VerificationActivityTime $Request['to'] }
    if ($Request['to'] -is [string] -and $Request['to'] -cmatch '^\d{4}-\d{2}-\d{2}$') {
        $through = $through.AddDays(1).AddTicks(-1)
    }
    if ($from -and $through -and $from -gt $through) { throw 'Invalid Activity date range.' }

    $repositories = @($Repository)
    if ($Request.Contains('repositories')) {
        $roots = $Request['repositories']
        if ($roots -isnot [array] -or !$roots.Count -or $roots.Count -gt 129) {
            throw 'Activity repositories requires an array of 1 to 129 approved worktree roots.'
        }
        $repositories = @(foreach ($root in $roots) {
            if ($root -isnot [string] -or ![IO.Path]::IsPathFullyQualified($root) -or ($IsWindows -and $root -match '^[\\/]{2}')) {
                throw 'Activity repositories must be absolute local Git worktree roots.'
            }
            # As for Status, a selected repository must resolve to its Git worktree root.
            if ($root -ceq $Repository) { $Repository }
            else { (Get-ContinuityRepository $root).root }
        })
    }

    $pathComparison = if ($IsWindows) { [StringComparer]::OrdinalIgnoreCase } else { [StringComparer]::Ordinal }
    $approvedRoots = [Collections.Generic.HashSet[string]]::new([string[]]$repositories, $pathComparison)
    $revisions = [Collections.Generic.Dictionary[string,string]]::new($pathComparison)
    if ($Revision -and $approvedRoots.Contains($Repository)) { $revisions[$Repository] = $Revision }
    if ($Request.Contains('workingRevisions')) {
        $bindings = $Request['workingRevisions']
        if ($bindings -isnot [Collections.IDictionary] -or $bindings.Count -lt 1 -or $bindings.Count -gt $repositories.Count) {
            throw 'Activity working revisions must bind approved repository roots.'
        }
        $revisions.Clear()
        foreach ($root in $bindings.Keys) {
            $path = [IO.Path]::GetFullPath($root)
            $bound = $bindings[$root]
            if (!$approvedRoots.Contains($path) -or $revisions.ContainsKey($path) -or $bound -isnot [string] -or
                $bound -cnotmatch '^[a-f0-9]{40}$') { throw 'Invalid Activity working revision binding.' }
            $revisions[$path] = $bound
        }
    }

    $scanned = $unreadable = 0
    $bytesLeft = 32MB
    $truncated = $false
    $rows = [Collections.Generic.List[object]]::new()
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $stores = @(if ($DiscoverStorage) {
        foreach ($root in $repositories) { Get-VerificationReadStores (Get-ContinuityRepository $root) }
    } else { $Storage })
    foreach ($store in ($stores | Select-Object -Unique)) {
        if ($truncated) { break }
        if ($Request['state'] -ceq 'monitoring') {
            try { $attributes = [IO.File]::GetAttributes($store) }
            catch [IO.FileNotFoundException], [IO.DirectoryNotFoundException] { continue }
            if (!($attributes -band [IO.FileAttributes]::Directory)) {
                throw 'Verification monitor storage is unavailable.'
            }
        } elseif (![IO.Directory]::Exists($store)) { continue }
        foreach ($directory in [IO.DirectoryInfo]::new($store).EnumerateDirectories()) {
            if ($scanned -eq $scanLimit -or $bytesLeft -lt (3 * $script:reportLimit)) { $truncated = $true; break }
            $scanned++
            if ($directory.Name -cnotmatch '^[a-f0-9]{32}$' -or ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint)) { continue }
            try { $row = Get-VerificationActivityRow $directory $repositories ([ref]$bytesLeft) }
            catch { $unreadable++; continue }
            if (!$row -or !$seen.Add($row.repository + [char]0 + $row.runId)) { continue }
            if (($Request['kind'] -and $row.kind -cne $Request['kind']) -or
                ($Request['status'] -and $row.status -cne $Request['status'])) { continue }
            $state = if ($row.completed) { 'completed' } elseif ($row.state -ceq 'Interrupted') { 'interrupted' } else { 'active' }
            if ($Request['state'] -and $Request['state'] -cne 'monitoring' -and $state -cne $Request['state']) { continue }
            if ($workloadFilter -and $row.checkId -cne $workloadFilter) { continue }
            $started = ConvertTo-VerificationActivityTime $row.startedAt
            if (($from -and $started -lt $from) -or ($through -and $started -gt $through)) { continue }
            if ($search -and (($row.checkId, $row.runId, $row.repository, $row.revision -join ' ').IndexOf(
                $search, [StringComparison]::OrdinalIgnoreCase) -lt 0)) { continue }
            $rows.Add($row)
        }
    }
    $ordered = @($rows | Sort-Object @{ Expression = { $_.startedAt }; Descending = $true }, @{ Expression = { $_.runId } }, @{ Expression = { $_.repository } })
    if ($baselineFor) {
        $candidate = $ordered | Where-Object runId -CEQ $baselineFor | Select-Object -First 1
        $compatible = @(if ($candidate -and $candidate.completed -and $candidate.status -ceq 'PASS' -and
            $candidate.kind -ceq 'software-benchmark' -and (Test-VerificationMeasurement $candidate.benchmark)) {
            foreach ($row in $ordered) {
                if ($row.runId -ceq $baselineFor -or !$row.completed -or $row.status -cne 'PASS' -or
                    $row.kind -cne 'software-benchmark' -or !(Test-VerificationMeasurement $row.benchmark) -or
                    $row.benchmark['compatibilityKey'] -cne $candidate.benchmark['compatibilityKey']) { continue }
                $row
            }
        })
        return @{
            runs = @($compatible | Select-Object -Skip $offset -First $limit); total = $compatible.Count
            nextOffset = if ($offset + $limit -lt $compatible.Count) { $offset + $limit }
            truncated = $truncated; unreadable = $unreadable
        }
    }
    $visibleRows = $ordered
    $lifecycleCounts = $null
    if ($Request['state'] -ceq 'monitoring') {
        $lifecycleCounts = [ordered]@{ Running = 0; Cancelling = 0; Interrupted = 0 }
        $lifecycle = $Request['lifecycle']
        $visibleRows = @(foreach ($row in $ordered) {
            if ($row.state -ceq 'Interrupted' -or (!$row.completed -and $row.state -cin @('Running', 'Cancelling'))) {
                $lifecycleCounts[$row.state]++
                if (!$lifecycle -or $row.state -ceq $lifecycle) { $row }
            }
        })
    }
    $visibleRows = @($visibleRows)
    $pageOrder = $visibleRows
    $sortField = $Request['sort'] ?? 'startedAt'
    $descending = $Request['descending'] ?? $true
    if ($sortField -cne 'startedAt' -or !$descending) {
        $pageOrder = @($visibleRows | Sort-Object @{ Expression = { $null -eq $_[$sortField] } },
            @{ Expression = { if ($sortField -ceq 'repository') { Split-Path -Leaf $_.repository } else { $_[$sortField] } }; Descending = $descending },
            @{ Expression = { $_.startedAt }; Descending = $true }, @{ Expression = { $_.runId } }, @{ Expression = { $_.repository } })
    }
    # Resolve each workload before pagination. An interrupted or blocked retry does not clear a failed check.
    $attempts = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $decisions = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $currentIssues = [Collections.Generic.List[object]]::new()
    $currentTestsPassed = $currentTestFailures = $currentFailures = $currentBlocked = $currentBenchmarkFailures = 0
    $successfulBenchmarks = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $currentTestRun = $null
    $currentBenchmarkRun = $null
    $byResult = @($ordered | Sort-Object @{ Expression = { ConvertTo-VerificationActivityTime ($_.completedAt ?? $_.startedAt) }; Descending = $true }, runId)
    foreach ($row in $byResult) {
        if (!$revisions.ContainsKey($row.repository) -or $row.revision -cne $revisions[$row.repository] -or
            $row.status -cnotin @('PASS', 'FAIL', 'BLOCKED')) { continue }
        $key = $row.repository + [char]0 + $row.kind + [char]0 + $row.checkId + [char]0 + $row.profile
        $latestAttempt = $attempts.Add($key)
        $latestDecision = $row.status -cne 'BLOCKED' -and $row.completed -and $decisions.Add($key)
        if ($latestDecision) {
            if ($row.kind -ceq 'test') {
                if (!$currentTestRun) { $currentTestRun = $row }
                if ($row.status -ceq 'PASS') { $currentTestsPassed++ }
            }
            if ($row.kind -ceq 'software-benchmark') {
                if (!$currentBenchmarkRun) { $currentBenchmarkRun = $row }
                if ($row.status -ceq 'PASS' -and $row.benchmark -and
                    $row.benchmark['measurementStatus'] -ceq 'MEASURED' -and $row.benchmark['medianMs'] -gt 0) {
                    $benchmarkKey = $row.repository + [char]0 + $row.checkId + [char]0 + $row.benchmarkProfile
                    $null = $successfulBenchmarks.TryAdd($benchmarkKey, $row)
                }
            }
        }
        $blocked = $latestAttempt -and $row.status -ceq 'BLOCKED'
        $failed = $latestDecision -and $row.status -ceq 'FAIL'
        if ($blocked) { $currentBlocked++ }
        if ($failed) {
            $currentFailures++
            if ($row.kind -ceq 'test') { $currentTestFailures++ }
            if ($row.kind -ceq 'software-benchmark') { $currentBenchmarkFailures++ }
        }
        if ($blocked -or $failed) {
            $reason = [string]$row.reason
            $currentIssues.Add(@{ runId = $row.runId; checkId = $row.checkId; kind = $row.kind; profile = $row.profile
                status = $row.status; repository = $row.repository; reason = $reason.Substring(0, [Math]::Min(240, $reason.Length)) })
        }
    }
    $active = $passed = $decided = 0
    $oldestActive = ''
    $daily = [Collections.Generic.SortedDictionary[string,object]]::new([StringComparer]::Ordinal)
    $pairs = @{}
    foreach ($row in $rows) {
        if (!$row.completed -and $row.state -cin @('Running', 'Cancelling')) {
            $active++
            if (!$oldestActive -or $row.startedAt -clt $oldestActive) { $oldestActive = $row.startedAt }
        }
        if ($row.kind -cne 'software-benchmark' -and $row.state -cnotin @('Running','Cancelling') -and
            $row.status -cin @('PASS', 'FAIL', 'BLOCKED', 'CANCELLED')) {
            # Activity filters and day buckets share the run start date in UTC.
            $day = $row.startedAt.Substring(0, 10)
            if (!$daily.ContainsKey($day)) { $daily.Add($day, [ordered]@{ PASS=0; FAIL=0; BLOCKED=0; CANCELLED=0 }) }
            $daily[$day][$row.status]++
        }
        if ($row.completed -and $row.kind -ceq 'test' -and $row.status -cin @('PASS', 'FAIL')) {
            $decided++
            if ($row.status -ceq 'PASS') { $passed++ }
        }
        $measurement = $row.benchmark
        if ($row.status -cne 'PASS' -or !$row.completedAt -or !(Test-VerificationMeasurement $measurement)) { continue }
        $key = $row.repository + [char]10 + $measurement.compatibilityKey
        $point = @{ completed = $row.completedAt; workload = $row.checkId; runId = $row.runId }
        foreach ($metric in @('minMs', 'maxMs', 'meanMs', 'medianMs', 'p90Ms', 'p95Ms', 'p99Ms', 'totalMs', 'standardDeviationMs', 'sampleCount', 'unit')) {
            if ($measurement.Contains($metric)) { $point[$metric] = $measurement[$metric] }
        }
        $series = $pairs[$key]
        $rank = $point.completed + $point.runId
        if (!$series) { $pairs[$key] = @($point); continue }
        if ($rank -cgt ($series[0].completed + $series[0].runId)) {
            $pairs[$key] = @($point, $series[0])
        } elseif ($series.Count -eq 1 -or $rank -cgt ($series[1].completed + $series[1].runId)) {
            $pairs[$key] = @($series[0], $point)
        }
    }
    $latest = $null
    foreach ($series in $pairs.Values) {
        if ($series.Count -eq 2 -and (!$latest -or
            ($series[0].completed + $series[0].runId) -cgt ($latest[0].completed + $latest[0].runId))) { $latest = $series }
    }
    $issuesByWorkload = @{}
    $baselinesByWorkload = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    $candidateRepeats = [Collections.Generic.Dictionary[string,object]]::new([StringComparer]::Ordinal)
    # Compare against earlier compatible observations, retaining separate runs for a reproducibility check.
    foreach ($row in $byResult) {
        $measurement = $row.benchmark
        if ($row.kind -cne 'software-benchmark' -or $row.status -cne 'PASS' -or !$row.completed -or !$row.completedAt -or
            !$measurement -or $measurement['measurementStatus'] -cne 'MEASURED' -or
            !$measurement['compatibilityKey'] -or $measurement['medianMs'] -le 0) { continue }
        $key = $row.repository + [char]0 + $row.checkId + [char]0 + $row.benchmarkProfile
        $candidate = $successfulBenchmarks[$key]
        if (!$candidate -or $row.runId -ceq $candidate.runId -or
            $measurement['compatibilityKey'] -cne $candidate.benchmark['compatibilityKey'] -or
            (ConvertTo-VerificationActivityTime $row.completedAt) -ge (ConvertTo-VerificationActivityTime $candidate.completedAt)) { continue }
        if ($row.revision -ceq $candidate.revision) {
            $null = $candidateRepeats.TryAdd($key, $row)
            continue
        }
        if (!$baselinesByWorkload.TryAdd($key, @{ revision = $row.revision; first = $row; repeat = $null })) {
            $baseline = $baselinesByWorkload[$key]
            if (!$baseline.repeat -and $row.revision -ceq $baseline.revision) { $baseline.repeat = $row }
        }
    }
    $workingIssues = @(foreach ($issue in $currentIssues | Sort-Object -Stable @{ Expression = { $_.status -cne 'FAIL' } }) {
        $key = $issue.repository + [char]0 + $issue.kind + [char]0 + $issue.checkId + [char]0 + $issue.profile
        if (!$issuesByWorkload.ContainsKey($key)) {
            $issuesByWorkload[$key] = $true
            $issue
        }
    })
    $missingBaselines = $regressions = $slower = 0
    $benchmarkIssues = @(foreach ($key in ($successfulBenchmarks.Keys | Sort-Object)) {
        $candidate = $successfulBenchmarks[$key]
        $baselines = $baselinesByWorkload[$key]
        $baseline = if ($baselines) { $baselines.first }
        $change = $null
        $status = if (!$baseline) {
                if (!$truncated -and $unreadable -eq 0) { $missingBaselines++; 'BASELINE' }
            }
            else {
                $change = (Get-VerificationComparison $baseline $candidate).changePercent
                if ($change -gt 0) {
                    if (!$truncated -and $unreadable -eq 0 -and
                        (Test-ReproducibleBenchmarkSlowdown $baseline $baselines.repeat $candidate $candidateRepeats[$key])) {
                        $regressions++
                        'REGRESSION'
                    } else {
                        $slower++
                    }
                }
            }
        $workloadKey = $candidate.repository + [char]0 + $candidate.kind + [char]0 + $candidate.checkId + [char]0 + $candidate.profile
        if ($status -and !$issuesByWorkload.ContainsKey($workloadKey)) {
            @{ runId = $candidate.runId; checkId = $candidate.checkId; kind = $candidate.kind
               status = $status; repository = $candidate.repository; profile = $candidate.profile; changePercent = $change
               baselineRunId = if ($baseline) { $baseline.runId } }
        }
    })
    $overviewIssues = @($workingIssues + $benchmarkIssues | Sort-Object -Stable @{
        Expression = { switch -CaseSensitive ($_.status) { 'FAIL' { 0 } 'REGRESSION' { 1 } 'BLOCKED' { 2 } default { 3 } } }
    })
    $testBlocked = 0
    $benchmarkBlocked = 0
    foreach ($issue in $workingIssues) {
        if ($issue.status -cne 'BLOCKED') { continue }
        if ($issue.kind -ceq 'test') { $testBlocked++ }
        if ($issue.kind -ceq 'software-benchmark') { $benchmarkBlocked++ }
    }
    $testIssue = $overviewIssues | Where-Object kind -CEQ 'test' | Select-Object -First 1
    $benchmarkIssue = $overviewIssues | Where-Object kind -CEQ 'software-benchmark' | Select-Object -First 1
    $excerpt = { param($row) if ($row) { @{ runId = $row.runId; repository = $row.repository } } }
    [ordered]@{
        summary = @{
            active = $active; oldestActiveAt = $oldestActive; testsPassed = $passed; testsDecided = $decided
            daily = $daily; benchmarkPair = @($latest | Where-Object { $_ })
            currentBenchmarkNeedsBaseline = $missingBaselines -gt 0
            currentBenchmarksMeasured = $successfulBenchmarks.Count
            currentMissingBaselines = @($benchmarkIssues | Where-Object status -CEQ 'BASELINE' | ForEach-Object {
                @{ repository = $_.repository; workload = $_.checkId; runId = $_.runId }
            })
            currentBenchmarkFailures = $currentBenchmarkFailures
            currentBenchmarkBlocked = $benchmarkBlocked
            currentBenchmarkRegressions = $regressions
            currentBenchmarkSlower = $slower
            currentBenchmarkMissingBaselines = $missingBaselines
            currentTestBlocked = $testBlocked
            currentTestRun = & $excerpt ($testIssue ?? $currentTestRun)
            currentBenchmarkRun = & $excerpt ($benchmarkIssue ?? $currentBenchmarkRun)
            overviewIssues = @($overviewIssues | Select-Object -First 24)
            overviewIssueCount = $overviewIssues.Count
            currentTestFailures = $currentTestFailures
            currentRevision = $Revision; currentTestsPassed = $currentTestsPassed
            currentFailures = $currentFailures; currentBlocked = $currentBlocked
            currentIssues = @(foreach ($status in 'FAIL','BLOCKED') {
                $currentIssues | Where-Object status -CEQ $status | Select-Object -First 3
            })
            workingIssues = @($workingIssues | Select-Object -First 24)
            workingIssueCount = $workingIssues.Count
        }
        runs = @(foreach ($row in ($pageOrder | Select-Object -Skip $offset -First $limit)) {
            $row.Remove('benchmarkProfile')
            $row
        })
        offset = $offset; limit = $limit; total = $visibleRows.Count
        nextOffset = if ($offset + $limit -lt $visibleRows.Count) { $offset + $limit }
        observedAt = [datetimeoffset]::UtcNow.ToString('o')
        lifecycleCounts = $lifecycleCounts
        recentCompletions = if ($Request['state'] -ceq 'monitoring') {
            @(foreach ($row in ($byResult | Where-Object { $_.completed -and $_.state -cne 'Interrupted' } | Select-Object -First $limit)) {
                @{ runId = $row.runId; checkId = $row.checkId; status = $row.status; state = $row.state }
            })
        }
        truncated = $truncated; unreadable = $unreadable
    }
}
