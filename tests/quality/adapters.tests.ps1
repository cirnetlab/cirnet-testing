#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$modulePath = Join-Path $repo 'scripts/quality/Adapters.psm1'
if (-not [IO.File]::Exists($modulePath)) { throw 'The quality adapter contract is missing.' }
Import-Module $modulePath

function Read-Result([string]$Tool, [string]$Text) {
    ConvertFrom-CirnetQualityResult -Tool $Tool -Bytes ([Text.Encoding]::UTF8.GetBytes($Text))
}

function Assert-Result([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

function Assert-Malformed([string]$Tool, [string]$Text) {
    $rejected = $false
    try { $null = Read-Result $Tool $Text }
    catch { $rejected = $true }
    Assert-Result $rejected "Malformed $Tool result must be rejected."
}

# Synthetic fixtures follow the producer files and revisions in the acceptance matrix.
$cargo = Read-Result 'cargo-test' @'
running 3 tests
test test_pass ... ok
test test_fail ... FAILED
test test_ignore ... ignored
test result: FAILED. 1 passed; 1 failed; 1 ignored; 0 measured; 2 filtered out; finished in 0.00s
'@
Assert-Result ($cargo.technicalVerdict -ceq 'FAIL' -and $cargo.counts.total -eq 3 -and
    $cargo.counts.skipped -eq 1 -and $cargo.counts.failed -eq 1 -and $cargo.counts.filtered -eq 2) 'Cargo test outcomes changed.'
Assert-Malformed 'cargo-test' 'running 2 tests'
Assert-Malformed 'cargo-test' 'test result: ok. 1 passed; 1 failed; 0 ignored; 0 measured; 0 filtered out; finished in 0.00s'

$node = Read-Result 'node-test' @'
TAP version 13
ok 1 - pass
ok 2 - skip # SKIP
not ok 3 - regression
1..3
# tests 3
# suites 0
# pass 1
# fail 1
# cancelled 0
# skipped 1
# todo 0
# duration_ms 10.25
'@
Assert-Result ($node.counts.failed -eq 1 -and $node.counts.skipped -eq 1 -and
    $node.technicalVerdict -ceq 'FAIL' -and $node.details.durationMs -eq 10.25) 'Node TAP outcomes changed.'
Assert-Malformed 'node-test' "TAP version 13`n# tests 1`n# pass 1"

$coverageText = @'
{"type":"llvm.coverage.json.export","version":"2.0.1","data":[{"totals":{"lines":{"count":10,"covered":8,"percent":80},"functions":{"count":2,"covered":1,"percent":50}}},{"totals":{"lines":{"count":5,"covered":5,"percent":100}}}]}
'@
foreach ($id in 'llvm-cov', 'cargo-llvm-cov') {
    $coverage = Read-Result $id $coverageText
    Assert-Result ($coverage.coverage.Count -eq 3 -and $coverage.coverage[0].kind -ceq 'lines' -and
        $coverage.coverage[0].covered -eq 8 -and $coverage.coverage[0].unit -ceq 'percent' -and
        $coverage.coverage[2].dataset -eq 1 -and $coverage.technicalVerdict -ceq 'NOT_RUN') 'Coverage datasets or units changed.'
    Assert-Malformed $id ($coverageText.Replace('"covered":8', '"covered":18'))
    Assert-Malformed $id ($coverageText.Replace('"version":"2.0.1"', '"version":"9.0.0"'))
}

$clippy = Read-Result 'clippy' @'
{"reason":"compiler-message","message":{"level":"warning","message":"unused variable","code":{"code":"unused_variables"},"spans":[{"is_primary":true,"file_name":"src/main.rs","line_start":2,"column_start":5}],"children":[]}}
{"reason":"build-finished","success":true}
'@
Assert-Result ($clippy.counts.errors -eq 0 -and $clippy.counts.warnings -eq 1 -and
    $clippy.diagnostics[0].ruleId -ceq 'unused_variables' -and $clippy.diagnostics[0].path -ceq 'src/main.rs') 'Clippy diagnostic provenance changed.'
Assert-Malformed 'clippy' '{"reason":"compiler-message","message":{"level":"error","message":"build error"}}'

$auditText = @'
{"database":{"advisory-count":230,"last-commit":"1234567890123456789012345678901234567890","last-updated":"2020-01-01T00:00:00Z"},"lockfile":{"dependency-count":3},"settings":{"ignore":[],"informational_warnings":[],"target_arch":[],"target_os":[],"severity":null},"vulnerabilities":{"found":false,"count":0,"list":[]},"warnings":{}}
'@
$audit = Read-Result 'rustsec' $auditText
Assert-Result ($audit.technicalVerdict -ceq 'BLOCKED' -and $audit.advisoryFreshness.status -ceq 'UNVERIFIED' -and
    $audit.counts.vulnerabilities -eq 0) 'Offline report granted current security clearance.'
$finding = '{"advisory":{"id":"RUSTSEC-2000-0001"},"package":{"name":"fixture","version":"1.0.0"}}'
$auditWithFinding = Read-Result 'rustsec' ($auditText.Replace('"found":false,"count":0,"list":[]', ('"found":true,"count":1,"list":[' + $finding + ']')))
Assert-Result ($auditWithFinding.technicalVerdict -ceq 'FAIL' -and $auditWithFinding.findings[0].advisoryId -ceq 'RUSTSEC-2000-0001') 'Security finding was lost.'
Assert-Malformed 'rustsec' ($auditText.Replace('"found":false', '"found":true'))

$vitest = Read-Result 'vitest' @'
{"numTotalTests":3,"numPassedTests":1,"numFailedTests":0,"numPendingTests":1,"numTodoTests":1,"numFailedTestSuites":0,"success":true,"testResults":[{"name":"src/a.test.ts","status":"passed","message":"","assertionResults":[{"fullName":"works","status":"passed","failureMessages":[],"benchmarks":[{"name":"fixture workload","tasks":[{"name":"prior","latency":{"mean":0.25,"samplesCount":25},"throughput":{"mean":4000},"totalTime":6.25,"period":0.25,"rank":1,"fromStore":true}]}]},{"fullName":"skips","status":"skipped","failureMessages":[]},{"fullName":"later","status":"todo","failureMessages":[]}]}]}
'@
Assert-Result ($vitest.counts.total -eq 3 -and $vitest.counts.skipped -eq 1 -and
    $vitest.counts.todo -eq 1 -and $vitest.technicalVerdict -ceq 'PASS') 'Vitest did not distinguish skipped and todo.'
Assert-Result ($vitest.details.benchmarks[0].fromStore -and $vitest.details.benchmarks[0].throughput.unit -ceq 'operations/second' -and
    $vitest.details.benchmarks[0].latency.samplesCount -eq 25 -and $null -eq $vitest.details.benchmarks[0].warmup) 'Vitest replayed benchmark lost provenance or acquired fabricated measures.'
Assert-Malformed 'vitest' '{"numFailedTests":0,"success":true}'
$webCoverage = Read-Result 'vitest' @'
{"total":{"lines":{"total":10,"covered":8,"skipped":0,"pct":80},"statements":{"total":12,"covered":8,"skipped":0,"pct":66.66}}}
'@
Assert-Result ($webCoverage.format -ceq 'istanbul-coverage-summary' -and $webCoverage.coverage[1].value -eq 66.66 -and
    $webCoverage.technicalVerdict -ceq 'NOT_RUN') 'Vitest coverage altered an Istanbul percentage or issued a threshold verdict.'

$playwright = Read-Result 'playwright' @'
{"suites":[{"specs":[{"title":"fixture","file":"test.js","tests":[{"expectedStatus":"failed","status":"expected","results":[{"status":"failed","retry":0,"duration":10}]},{"expectedStatus":"skipped","status":"skipped","results":[]},{"expectedStatus":"passed","status":"flaky","results":[{"status":"failed","retry":0,"duration":2},{"status":"passed","retry":1,"duration":1}]}]}]}],"errors":[{"message":"browser failed to start"}],"stats":{"duration":12.4,"expected":1,"skipped":1,"unexpected":0,"flaky":1}}
'@
Assert-Result ($playwright.counts.flaky -eq 1 -and $playwright.counts.expected -eq 1 -and
    $playwright.technicalVerdict -ceq 'FAIL') 'Playwright outcome or runner error was lost.'
$playwrightThrownValue = Read-Result 'playwright' '{"suites":[],"errors":[{"value":"thrown non-Error"}],"stats":{"duration":1,"expected":0,"skipped":0,"unexpected":0,"flaky":0}}'
Assert-Result ($playwrightThrownValue.technicalVerdict -ceq 'FAIL' -and
    $playwrightThrownValue.details.runnerErrors[0] -ceq 'thrown non-Error') 'Playwright runner lost a thrown non-Error value.'
Assert-Malformed 'playwright' '{"stats":{"expected":1,"skipped":1,"unexpected":0,"flaky":1}}'
Assert-Malformed 'playwright' '{"suites":[],"errors":[],"stats":{"duration":1,"expected":1,"skipped":0,"unexpected":0,"flaky":0}}'
Assert-Result ($playwright.details.tests[0].expectedStatus -ceq 'failed' -and
    $playwright.details.tests[2].attempts[1].retry -eq 1) 'Playwright lost expected-failure or retry semantics.'

$eslint = Read-Result 'eslint' @'
[{"filePath":"fixture.js","errorCount":1,"warningCount":1,"fatalErrorCount":1,"messages":[{"ruleId":null,"fatal":true,"severity":2,"message":"parse error","line":1,"column":2},{"ruleId":"no-console","severity":1,"message":"avoid console","line":2,"column":2}],"suppressedMessages":[]}]
'@
Assert-Result ($eslint.counts.fatal -eq 1 -and $eslint.counts.warnings -eq 1 -and
    $eslint.technicalVerdict -ceq 'FAIL' -and $eslint.diagnostics[1].ruleId -ceq 'no-console') 'ESLint severity or lint rule was lost.'
Assert-Malformed 'eslint' '[{"filePath":"fixture.js","errorCount":0,"warningCount":0,"fatalErrorCount":0,"messages":[{"severity":2,"message":"hidden error"}]}]'
Assert-Malformed 'eslint' '{"errorCount":0}'

$sarif = Read-Result 'clang-tidy' @'
{"version":"2.1.0","runs":[{"tool":{"driver":{"name":"clang-tidy","rules":[{"id":"modernize-use-nullptr"}]}},"results":[{"ruleIndex":0,"level":"warning","message":{"text":"prefer nullptr"},"locations":[{"physicalLocation":{"artifactLocation":{"uri":"fixture.cpp"},"region":{"startLine":3,"startColumn":9}}}]}]}]}
'@
Assert-Result ($sarif.counts.warnings -eq 1 -and $sarif.diagnostics[0].ruleId -ceq 'modernize-use-nullptr' -and
    $sarif.diagnostics[0].line -eq 3) 'Clang-tidy SARIF rule location changed.'
Assert-Malformed 'clang-tidy' '{"version":"2.1.0","runs":[]}'

$graph = Read-Result 'graphify' '{"directed":true,"multigraph":false,"graph":{},"nodes":[{"id":"a"},{"id":"b"}],"links":[{"source":"a","target":"b","confidence":"EXTRACTED"}]}'
Assert-Result ($graph.counts.nodes -eq 2 -and $graph.counts.edges -eq 1 -and
    $graph.technicalVerdict -ceq 'NOT_RUN') 'Graphify result implied verification authority.'
Assert-Malformed 'graphify' '{"nodes":[{"id":"a"}],"links":[{"source":"a","target":"absent"}]}'
Assert-Malformed 'solidcraft' '{}'
Assert-Malformed 'unknown' '{}'
Assert-Malformed 'vitest' '{"success":false,"success":true}'
Assert-Malformed 'eslint' '[{"filePath":"fixture.js","errorCount":0,"warningCount":0,"fatalErrorCount":0,"messages":[]},]'

$catalog = @(Get-CirnetQualityTools -Repository $repo)
Assert-Result ($catalog.Count -eq 10 -and @($catalog.id | Sort-Object -Unique).Count -eq 10) 'Quality tool IDs are incomplete or collide.'
Assert-Result (-not ($catalog | Where-Object { $_.id -cin @('graphify','solidcraft') })) 'Reference-only entries leaked into tool discovery.'
Assert-Result (($catalog | Where-Object id -CEQ 'rustsec').preview.arguments -ccontains '--no-fetch') 'RustSec preview may fetch the advisory database.'
Assert-Result ((@($catalog | Where-Object { $_.prerequisites.Count -eq 0 })).Count -eq 0) 'A tool has no prerequisite contract.'

Write-Output 'Phase 5 quality adapter contracts passed.'
