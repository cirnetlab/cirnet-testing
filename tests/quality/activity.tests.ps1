#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$repo = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
$entry = Join-Path $repo 'scripts/run-verification.ps1'
$hostExecutable = (Get-Process -Id $PID).Path
$tempRoot = [IO.Path]::TrimEndingDirectorySeparator((Get-Item -LiteralPath ([IO.Path]::GetTempPath())).FullName)
$fixture = New-Item -ItemType Directory -Path (Join-Path $tempRoot ('cirnet-activity-' + [guid]::NewGuid().ToString('N')))
$storage = Join-Path $fixture.FullName 'runs'
$revision = 'a' * 40

function New-ActivityRecord([string]$Name, [string]$Date, [string]$Status = 'PASS', [switch]$Active, [string]$Attempt = '') {
    $id = (Get-FileHash -InputStream ([IO.MemoryStream]::new([Text.Encoding]::UTF8.GetBytes($Name + $Attempt)))).Hash.ToLowerInvariant().Substring(0,32)
    $folder = New-Item -ItemType Directory -Path (Join-Path $storage $id) -Force
    $summary = @{
        schemaVersion = 1; runId = $id; checkId = $Name; repository = $repo; revision = $revision
        kind = 'test'; status = $Status; state = 'Finished'; startedAt = $Date; completedAt = $Date
        counts = @{ total = 4; passed = 4 }; benchmark = $null; durationMs = 8
        reportPath = (Join-Path $folder.FullName 'report.json')
    }
    if ($Active) {
        $summary.status = 'NOT_RUN'
        $summary.state = 'Running'
        $summary.ownerPid = $PID
        $summary.ownerIdentity = if ($IsLinux) {
            $stat = [IO.File]::ReadAllText("/proc/$PID/stat")
            $fields = $stat.Substring($stat.LastIndexOf(')') + 2).Split(' ')
            $boot = [IO.File]::ReadAllText('/proc/sys/kernel/random/boot_id').Trim()
            "linux:${boot}:$($fields[19])"
        } else {
            "start-time:$((Get-Process -Id $PID).StartTime.ToUniversalTime().Ticks)"
        }
        $summary.completedAt = $null
        $summary.durationMs = $null
        $summary.reportPath = $null
        $summary.step = 'prepare'
        $summary.completedSteps = 0
        $summary.totalSteps = 2
    }
    $filename = if ($Active) { 'status.json' } else { 'report.json' }
    $summary | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $folder.FullName $filename)
    $summary
}

function Activity($Request, [int]$ExpectedExit = 0) {
    $inputPath = Join-Path $fixture.FullName 'request.json'
    $Request | ConvertTo-Json -Depth 8 -Compress | Set-Content -LiteralPath $inputPath
    $reply = & $hostExecutable -NoProfile -NonInteractive -File $entry -Action Activity -Repository $repo -Revision $revision -StorageRoot $storage -RequestFile $inputPath
    if ($LASTEXITCODE -ne $ExpectedExit) { throw "Activity returned unexpected exit: $reply" }
    return (ConvertFrom-Json -InputObject $reply -AsHashtable)
}

function Assert-WorkingPlanMetrics {
    Import-Module (Join-Path $repo 'scripts/management/DevelopmentPlan.psm1') -ErrorAction Stop
    $criterion = @{ id = 'criterion-1' }
    $snapshot = @{
        records = @(
            @{ id = 'roadmap'; title = 'Roadmap'; kind = 'roadmap'; parentId = $null }
            @{ id = 'milestone'; title = 'Milestone'; kind = 'milestone'; parentId = 'roadmap' }
            @{ id = 'ready'; title = 'Current'; kind = 'plan'; status = 'approved'; parentId = 'milestone'
                repository = 'cirnet-testing'; acceptanceCriteria = @($criterion) }
            @{ id = 'blocked'; title = 'Stale'; kind = 'plan'; status = 'approved'; parentId = 'milestone'
                repository = 'cirnet-testing'; acceptanceCriteria = @($criterion) }
            @{ id = 'active'; title = 'Active'; kind = 'plan'; status = 'approved'; parentId = $null
                repository = 'cirnet-cli'; acceptanceCriteria = @($criterion) }
        )
        progress = @(
            @{ planId = 'ready'; entry = @{ status = 'verified' }; evidence = @(@{ criterionId = 'criterion-1'; applicable = $true; basisStatus = 'current'; result = 'PASS' }) }
            @{ planId = 'blocked'; entry = @{ status = 'blocked' }; evidence = @(@{ criterionId = 'criterion-1'; applicable = $false; basisStatus = 'stale'; result = 'PASS' }) }
            @{ planId = 'active'; entry = @{ status = 'in-progress' }; evidence = @(
                @{ criterionId = 'criterion-1'; applicable = $false; basisStatus = 'unverified'; result = 'PASS' }) }
            @{ planId = 'ready'; entry = @{ status = 'implemented' }; evidence = @(
                @{ criterionId = 'criterion-1'; applicable = $true; basisStatus = 'current'; result = 'NOT_RUN' }) }
            @{ planId = 'ready'; entry = @{ status = 'implemented' }; evidence = @(@{ criterionId = 'criterion-1'; applicable = $true; basisStatus = 'current'; result = 'FAIL' }) }
        )
    }
    $metrics = & (Get-Module DevelopmentPlan) { param($inputSnapshot) Get-WorkingPlanMetrics $inputSnapshot } $snapshot
    $stale = $metrics.planMetrics | Where-Object id -CEQ 'blocked'
    $unverified = $metrics.planMetrics | Where-Object id -CEQ 'active'
    if ($metrics.activePlans -ne 1 -or $metrics.blockedPlans -ne 1 -or $metrics.technicallyVerifiedPlans -ne 1 -or
        $metrics.criteriaPassed -ne 1 -or $metrics.criteriaTotal -ne 3 -or $null -ne $metrics.ownerAcceptance -or
        $stale.criteriaStale -ne 1 -or $stale.criteriaUnverified -ne 0 -or $unverified.criteriaUnverified -ne 1 -or
        $metrics.roadmapProgress.Count -ne 2 -or @($metrics.roadmapProgress | Where-Object {
            $_.approvedPlans -ne 2 -or $_.criteriaPassed -ne 1 -or $_.criteriaTotal -ne 2
        }).Count -ne 0) { throw 'Dashboard metrics misrepresented plan evidence, hierarchy, or owner acceptance.' }
}

. (Join-Path $PSScriptRoot '../fixtures/StorageEnvironment.ps1')
$configuredStorage = [IO.Directory]::CreateDirectory((Join-Path $fixture.FullName 'configured-storage')).FullName
$previousStorage = Enter-TestStorageEnvironment $configuredStorage
try {
    Assert-WorkingPlanMetrics
    $empty = (Activity @{}).result
    if ($empty.runs.Count -ne 0 -or $empty.total -ne 0) { throw 'Empty storage was not observed.' }

    $old = New-ActivityRecord 'old' '2025-01-01T00:00:00Z'
    $failed = New-ActivityRecord 'new-failure' '2025-01-02T12:00:00Z' 'FAIL'
    $live = New-ActivityRecord 'live' '2025-01-03T11:00:00Z' -Active
    $gone = New-ActivityRecord 'interrupted' '2025-01-04T00:00:00Z' -Active
    $gone.ownerIdentity = 'fixture-does-not-match'
    $gone | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $storage "$($gone.runId)/status.json")
    $stranger = New-ActivityRecord 'unbound' '2025-01-05T00:00:00Z'
    $stranger.repository = $fixture.FullName
    $stranger | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $storage "$($stranger.runId)/report.json")
    $corrupt = New-ActivityRecord 'corrupt' '2025-01-05T00:00:00Z'
    Set-Content -LiteralPath (Join-Path $storage "$($corrupt.runId)/report.json") -Value 'not-json'

    $page = (Activity @{ limit = 2 }).result
    if ($page.total -ne 4 -or $page.nextOffset -ne 2 -or $page.runs[0].state -cne 'Interrupted' -or
        $page.runs[0].status -cne 'BLOCKED' -or $page.runs[1].runId -cne $live.runId -or
        $page.runs[1].completedSteps -ne 0 -or $page.runs[1].state -cne 'Running' -or
        $page.runs[1]['ownerPid'] -or $page.truncated) {
        throw 'Paged activity did not preserve stable live and interrupted state.'
    }
    $second = (Activity @{ limit = 2; offset = $page.nextOffset }).result
    if ($page.summary.daily['2025-01-01'].PASS -ne 1 -or $page.summary.daily['2025-01-02'].FAIL -ne 1 -or
        $page.summary.daily['2025-01-04'].BLOCKED -ne 1 -or $page.unreadable -ne 1 -or
        ($page.summary.daily | ConvertTo-Json -Compress) -cne ($second.summary.daily | ConvertTo-Json -Compress)) {
        throw 'Daily UTC totals depend on pagination or omitted interrupted and unreadable states.'
    }
    if ($second.runs.Count -ne 2 -or $second.runs[0].runId -cne $failed.runId -or $null -ne $second.nextOffset) {
        throw 'Second page did not return older runs.'
    }
    if ($page.summary.active -ne 1 -or $page.summary.testsPassed -ne 1 -or $page.summary.testsDecided -ne 2 -or
        $page.summary.testsPassed -ne $second.summary.testsPassed -or $page.summary.active -ne $second.summary.active) {
        throw 'Activity KPI depends on the visible page.'
    }
    $filtered = (Activity @{ from = '2025-01-02'; to = '2025-01-02'; status = 'FAIL'; search = 'new-' }).result
    if ($filtered.runs.Count -ne 1 -or $filtered.runs[0].runId -cne $failed.runId -or
        $filtered.summary.testsDecided -ne 1 -or $filtered.summary.testsPassed -ne 0 -or $filtered.summary.active -ne 0) { throw 'Date, status or search filter misclassified an observed result.' }
    $completed = (Activity @{ state = 'completed' }).result
    if ($completed.runs.Count -ne 2) { throw 'Completed filter misclassified an active or interrupted record.' }
    Remove-Item -LiteralPath (Join-Path $storage "$($corrupt.runId)/report.json") -ErrorAction Stop
    if ((Activity @{ limit = 0 } 2).status -cne 'BLOCKED' -or
        (Activity @{ from = '2025-02-01'; to = '2025-01-01' } 2).status -cne 'BLOCKED') {
        throw 'Invalid activity query was accepted.'
    }
    $null = New-ActivityRecord 'end-of-day' '2025-02-01T23:59:59.9999999Z' 'CANCELLED'
    $null = New-ActivityRecord 'after-day' '2025-02-02T00:00:00Z'
    $boundary = (Activity @{ from = '2025-02-01'; to = '2025-02-01' }).result
    if ($boundary.total -ne 1 -or $boundary.summary.daily['2025-02-01'].CANCELLED -ne 1 -or
        $boundary.summary.daily.Contains('2025-02-02')) {
        throw 'The UTC end of day filter discarded a cancellation or included the next day.'
    }
    foreach ($index in 1..3) {
        $run = New-ActivityRecord "benchmark-$index" "2025-01-0${index}T00:00:00Z"
        $run.kind = 'software-benchmark'
        $run.benchmark = @{ measurementStatus = 'MEASURED'; medianMs = 100 - $index
            compatibilityKey = if ($index -eq 3) { 'unrelated' } else { 'shared' } }
        $run | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $storage "$($run.runId)/report.json")
    }
    $measurements = (Activity @{ kind = 'software-benchmark'; limit = 1 }).result
    $pair = $measurements.summary.benchmarkPair
    if ($measurements.runs[0].checkId -cne 'benchmark-3' -or $pair.Count -ne 2 -or !$measurements.summary.currentBenchmarkNeedsBaseline -or
        $pair[0].workload -cne 'benchmark-2' -or $pair[1].workload -cne 'benchmark-1') {
        throw 'Benchmark comparison did not span pages or included an incompatible baseline.'
    }
    $null = New-ActivityRecord 'new-failure' '2025-02-03T00:00:00Z' 'BLOCKED' -Attempt '-blocked'
    $foreign = New-ActivityRecord 'new-failure' '2025-02-04T00:00:00Z' -Attempt '-foreign'
    $foreign.revision = 'b' * 40
    $foreign | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $storage "$($foreign.runId)/report.json")
    $attention = (Activity @{ limit = 1 }).result.summary
    if ($attention.currentFailures -ne 1 -or $attention.currentBlocked -ne 2 -or
        $attention.currentTestsPassed -ne 2 -or $failed.runId -cnotin $attention.currentIssues.runId -or
        $attention.workingIssueCount -ne 2) {
        throw "Current issues ignored pagination, revision binding, or an unresolved failed workload. Observed $($attention | ConvertTo-Json -Depth 5 -Compress)"
    }
    $null = New-ActivityRecord 'new-failure' '2025-02-05T00:00:00Z' -Attempt '-passed'
    $resolved = (Activity @{ limit = 1 }).result.summary
    if ($resolved.currentFailures -ne 0 -or $resolved.currentBlocked -ne 1 -or $resolved.currentTestsPassed -ne 3) {
        throw "The latest passing result did not resolve the previous failure and blocked retry. Observed $($resolved | ConvertTo-Json -Depth 5 -Compress)"
    }
    $scoped = (Activity @{ repositories = @($repo); workingRevisions = @{ $repo = ('b' * 40) }; limit = 1 }).result.summary
    if ($scoped.currentTestsPassed -ne 1 -or $scoped.workingIssueCount -ne 0) {
        throw 'The scoped projection mixed observations from a different revision.'
    }
    if ((Activity @{ workingRevisions = @{ $fixture.FullName = $revision } } 2).status -cne 'BLOCKED') {
        throw 'Activity accepted a revision binding outside the approved roots.'
    }
    $profiled = New-ActivityRecord 'new-failure' '2025-02-04T12:00:00Z' 'FAIL' -Attempt '-custom-profile'
    $profiled.provenance = @{ profile = @{ sha256 = 'c' * 64 } }
    $profiled | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $storage "$($profiled.runId)/report.json")
    $profiles = (Activity @{ limit = 1 }).result.summary
    if ($profiles.currentFailures -ne 1 -or $profiled.runId -cnotin $profiles.workingIssues.runId) {
        throw 'A passing result from a different verification profile cleared an unresolved failure.'
    }
    $other = [IO.Directory]::CreateDirectory((Join-Path $fixture.FullName 'other-worktree')).FullName
    git -C $other init --quiet
    if ($LASTEXITCODE) { throw 'Unable to initialize isolated Activity worktree fixture.' }
    $otherRun = New-ActivityRecord 'second-repository-test' '2025-02-06T00:00:00Z'
    $otherRun.repository = $other
    $otherRun.revision = 'b' * 40
    $otherRun | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $storage "$($otherRun.runId)/report.json")
    $aggregate = (Activity @{ repositories = @($repo, $other); limit = 1
        workingRevisions = @{ $repo = $revision; $other = ('b' * 40) } }).result
    if ($aggregate.runs[0].runId -cne $otherRun.runId -or $aggregate.summary.currentTestsPassed -ne 4 -or
        $aggregate.summary.currentFailures -ne 1 -or $aggregate.summary.workingIssueCount -ne 2) {
        throw 'Registered repository bindings did not preserve revision scope across Activity pagination.'
    }
    foreach ($attempt in @(
        @{ day='07'; median=10; revision='b'*40; status='PASS'; name='performance' },
        @{ day='08'; median=15; revision=$revision; status='PASS'; name='performance' },
        @{ day='09'; median=3; revision='b'*40; status='PASS'; name='performance' },
        @{ day='10'; median=0; revision=$revision; status='FAIL'; name='failing-benchmark' }
    )) {
        $run = New-ActivityRecord $attempt.name "2025-02-$($attempt.day)T00:00:00Z" $attempt.status -Attempt $attempt.day
        $run.kind = 'software-benchmark'
        $run.revision = $attempt.revision
        if ($attempt.median) {
            $run.benchmark = @{ measurementStatus='MEASURED'; compatibilityKey='performance'; medianMs=$attempt.median }
        }
        $run | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $storage "$($run.runId)/report.json")
    }
    $quality = (Activity @{ limit = 1 }).result.summary
    $regressions = @($quality.overviewIssues | Where-Object status -CEQ 'REGRESSION')
    if ($quality.currentBenchmarkFailures -ne 1 -or $quality.currentBenchmarkRegressions -ne 0 -or
        $quality.currentBenchmarksMeasured -ne 4 -or $quality.currentBenchmarkMissingBaselines -ne 3 -or
        $regressions.Count -ne 0 -or $quality.currentBenchmarkSlower -ne 1 -or $quality.overviewIssues[0].status -cne 'FAIL') {
        throw 'A slower median without variability or repeats should remain a slower reading.'
    }
    foreach ($name in 'separated','overlap') {
        foreach ($i in 1..4) {
            $isBaseline = $i -le 2
            $run = New-ActivityRecord $name "2025-03-0$($i)T00:00:00Z" -Attempt "$i"
            $run.kind = 'software-benchmark'
            $run.revision = if ($isBaseline) { 'b' * 40 } else { $revision }
            if ($name -ceq 'separated') {
                $run.provenance = @{ profile = @{
                    sha256 = if ($isBaseline) { 'a' * 64 } else { 'b' * 64 }
                    benchmarkConfigurationSha256 = 'c' * 64
                } }
            }
            $run.benchmark = @{ measurementStatus='MEASURED'; compatibilityKey=$name; sampleCount=5
                medianMs=if ($isBaseline) { 10 } else { 15 }
                minMs=if ($isBaseline) { 9 } elseif ($name -ceq 'overlap') { 10 } else { 14 }
                maxMs=if ($isBaseline) { 12 } else { 16 } }
            $run | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $storage "$($run.runId)/report.json")
        }
    }
    foreach ($reading in @(
        @{ name='separated'; day='01'; time='12:00:00'; revision='c'*40; median=15; profileConfig='c'*64 },
        @{ name='candidate-only'; day='01'; time='12:00:00'; revision='c'*40; median=10; profileConfig='e'*64 },
        @{ name='candidate-only'; day='01'; time='00:00:00'; revision=$revision; median=10; profileConfig='d'*64 },
        @{ name='candidate-only'; day='02'; time='00:00:00'; revision=$revision; median=15; profileConfig='d'*64 }
    )) {
        $run = New-ActivityRecord $reading.name "2025-03-$($reading.day)T$($reading.time)Z" -Attempt $reading.time
        $run.kind = 'software-benchmark'
        $run.revision = $reading.revision
        $run.provenance = @{ profile = @{ sha256 = 'd' * 64; benchmarkConfigurationSha256 = $reading.profileConfig } }
        $run.benchmark = @{ measurementStatus='MEASURED'; compatibilityKey=$reading.name; sampleCount=5
            medianMs=$reading.median; minMs=$reading.median; maxMs=$reading.median }
        $run | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $storage "$($run.runId)/report.json")
    }
    $observed = (Activity @{ limit = 1 }).result.summary
    $regressions = @($observed.overviewIssues | Where-Object status -CEQ 'REGRESSION')
    if ($observed.currentBenchmarkRegressions -ne 1 -or $observed.currentBenchmarkSlower -ne 2 -or
        $regressions.Count -ne 1 -or $regressions[0].checkId -cne 'separated' -or $regressions[0].changePercent -ne 50) {
        throw 'Repeated non-overlapping runs must be separated from overlapping slower measurements.'
    }
    if (@($observed.overviewIssues | Where-Object { $_.status -ceq 'BASELINE' -and $_.checkId -ceq 'candidate-only' }).Count -ne 1) {
        throw 'Repeated candidate measurements must still request a compatible baseline revision.'
    }
    $sorted = (Activity @{ sort='checkId'; descending=$false; limit=2; offset=2; state='completed' }).result
    $allSorted = (Activity @{ sort='checkId'; descending=$false; limit=100; state='completed' }).result
    if ($allSorted.total -lt 4 -or $sorted.total -ne $allSorted.total -or
        ($sorted.runs.runId -join ',') -cne ($allSorted.runs[2..3].runId -join ',')) {
        throw 'Sorting did not precede pagination.'
    }
    $monitoring = (Activity @{ state='monitoring' }).result
    if ($monitoring.total -ne 2 -or $monitoring.runs[0].state -cne 'Interrupted' -or $monitoring.runs[1].state -cne 'Running' -or
        !$monitoring.recentCompletions.Count -or $monitoring.recentCompletions[0].state -cne 'Finished') {
        throw 'Monitoring included finished runs or omitted an interrupted run.'
    }
    foreach ($day in '06','07') {
        $cancelling = New-ActivityRecord "cancelling-$day" "2025-04-${day}T12:00:00Z" -Active
        Set-Content -LiteralPath (Join-Path $storage "$($cancelling.runId)/cancel.requested") -Value 'fixture'
    }
    $lifecycle = (Activity @{ state='monitoring'; lifecycle='Cancelling'; limit=1 }).result
    $lifecycleNext = (Activity @{ state='monitoring'; lifecycle='Cancelling'; limit=1; offset=1 }).result
    if ($lifecycle.total -ne 2 -or $lifecycle.nextOffset -ne 1 -or $lifecycle.runs[0].checkId -cne 'cancelling-07' -or
        $lifecycleNext.runs[0].checkId -cne 'cancelling-06' -or $lifecycleNext.nextOffset -ne $null -or
        $lifecycle.lifecycleCounts.Running -ne 1 -or $lifecycle.lifecycleCounts.Cancelling -ne 2 -or
        $lifecycle.lifecycleCounts.Interrupted -ne 1 -or !$lifecycle.recentCompletions.Count) {
        throw 'Monitoring lifecycle filtering did not precede pagination or changed scoped counts and completion notifications.'
    }
    $dailyLifecycle = (Activity @{ state='monitoring'; lifecycle='Running'; from='2025-04-06'; to='2025-04-06' }).result
    if ($dailyLifecycle.total -ne 0 -or $dailyLifecycle.lifecycleCounts.Running -ne 0 -or
        $dailyLifecycle.lifecycleCounts.Cancelling -ne 1) { throw 'Lifecycle counts did not observe the same date scope.' }
    $null = Activity @{ state='completed'; lifecycle='Running' } 2
    $null = Activity @{ state='monitoring'; lifecycle='Finished' } 2
    $fixtureStore = $storage
    try {
        $storage = Join-Path $fixture.FullName 'no-records-yet'
        $emptyStore = Activity @{ state='monitoring' }
        if ($emptyStore.result.total -ne 0 -or $emptyStore.result.lifecycleCounts.Running -ne 0) {
            throw 'An unused storage path did not return an empty observation.'
        }
        $storage = Join-Path $fixture.FullName 'not-a-directory'
        Set-Content -LiteralPath $storage -Value 'fixture'
        $unavailable = Activity @{ state='monitoring' } 2
        if ($unavailable.status -ne 'BLOCKED' -or $unavailable.result) {
            throw 'An unavailable monitor store produced run counts.'
        }
    } finally { $storage = $fixtureStore }
    $sample = (Activity @{ state='completed'; workload='separated'; sort='startedAt'; descending=$true; limit=1 }).result
    $candidate = $sample.runs[0]
    Set-Content -LiteralPath (Join-Path $storage "$($corrupt.runId)/report.json") -Value 'not-json'
    $baselines = (Activity @{ baselineFor=$candidate.runId; limit=80 }).result
    if ($sample.total -lt 3 -or $sample.runs.Count -ne 1 -or $baselines.total -lt 2 -or $baselines.unreadable -lt 1 -or
        @($baselines.runs | Where-Object { $_.runId -ceq $candidate.runId -or $_.benchmark.compatibilityKey -cne $candidate.benchmark.compatibilityKey }).Count) {
        throw 'Bounded baseline discovery lost off-page matches, incompatible filtering, or partial coverage.'
    }
    $compareRequest = Join-Path $fixture.FullName 'compare-incompatible.json'
    @{ runId=$candidate.runId; baselineRunId=($allSorted.runs | Where-Object checkId -CEQ 'overlap' | Select-Object -First 1).runId } |
        ConvertTo-Json -Compress | Set-Content -LiteralPath $compareRequest
    $rejected = & $hostExecutable -NoProfile -NonInteractive -File $entry -Action Compare -Repository $repo -Revision $revision -StorageRoot $storage -RequestFile $compareRequest | ConvertFrom-Json
    if ($LASTEXITCODE -ne 2 -or $rejected.reason -cnotmatch 'Comparison requires') { throw 'Compare accepted incompatible reports.' }
    $null = Activity @{ sort='unknown' } 2
    $null = Activity @{ baselineFor=$candidate.runId; repositories=@($repo) } 2
    'PASS: Activity isolates approved repositories and reports bounded, date-filtered live and historical runs.'
}
finally {
    Exit-TestStorageEnvironment $previousStorage
    $actual = Get-Item -LiteralPath $fixture.FullName
    if ($actual.Parent.FullName -ne $tempRoot -or $actual.Name -cnotmatch '^cirnet-activity-[a-f0-9]{32}$' -or
        ($actual.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw 'Unsafe Activity fixture cleanup path.' }
    $actual.Delete($true)
}
exit 0
