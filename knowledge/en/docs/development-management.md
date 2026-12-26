# Development management

## Owner and Agent workflow

Testing provides shared development infrastructure for CIRNETLAB. Routine
changes to Testing can proceed within the authorized scope using the
applicable repository rules and checks. Roadmaps, milestones, development
plans and planning approval are optional for that work. When the owner
chooses to manage work through an approved plan, use this workflow.

1. Discuss the roadmap, milestone and plan with AI Chat. In **Roadmap &
   Plans**, the owner saves the approved scope, requirements and acceptance
   criteria. Use another task only when it helps split the work.
2. Open the Agent directly on the authorized worktree and provide the
   approved management checkout and plan ID. The agent retrieves the plan and
   applicable references, checks scope and continuity, then implements the
   agreed work.
3. The agent follows [Verification](../skills/cirnet-verification/SKILL.md#verify-and-correct-the-current-plan)
   for the approved plan, correcting failures and reverifying affected results
   until technical completion or a material blocker. The agent records the
   outcome against that plan revision. Refresh **Progress & Changelog** to
   review the dated entries.
4. The owner reviews results and records acceptance through the applicable
   approval process. Use **Testing** and **Benchmark** for independent checks.

For example, tell the Agent “Implement approved plan plan-1 from this
management checkout in the approved worktree. Read the current plan and
checkpoint, then record actual changes and verification results.”

The shared CLI `scripts/development-plan.ps1` reads and writes
`management/development-plans.json` in the selected Git worktree. List the
records and load an approved plan with the Dashboard closed.

```powershell
./scripts/development-plan.ps1 -Action List -Repository $management
'{"id":"plan-1"}' |
    pwsh -NoProfile -NonInteractive -File scripts/development-plan.ps1 -Action Context -Repository $management
```

The owner uses `Save` to create or revise roadmap, milestone and plan
records. Use the current `result.basis`, the intended record and
`-ConfirmOwner` or `confirmOwner: true` for a write. Record actual
changes through `RecordProgress` using the selected plan ID, basis and
progress entry. Record each criterion's `criterionId`, `result` and
`observation` under `evidence`. Include an artifact reference and its SHA-256
when available. Record corrections in `changes` and unresolved blockers in
`blockers`. Use `verified` for progress when all required technical criteria
pass, and `blocked` when owner intervention is needed. Dated progress entries
form the planning changelog. Structured JSON can also be passed through
`-RequestFile`. Reload on a conflict and review the affected work before
reapplying a change.
A material amendment keeps earlier revisions and observations while
reassessing applicability. Use [Task Continuity](distribution.md#task-continuity)
for checkpoints and interrupted work. Plan approval identifies scope. Changes
to requirements, independent acceptance and publication each require authorization.

Each acceptance criterion can optionally declare a `referencePaths` JSON
array. Select paths from the plan's reference files or specification path.
The planning editor uses the same JSON array syntax in the criterion row.
Omitting the field or leaving the cell blank inherits all plan reference
files. An empty array means that the criterion uses none of those files.
The fingerprint still covers the criterion, linked requirements, approved
implementation scope and technical dependencies. Existing criteria keep
their inherited scope until an owner reviews and approves a narrower one.

A missing or unreadable required reference leaves applicability undetermined.
The criterion remains unverified and the evidence detail lists the missing
sources. Reverification is needed when a recorded fingerprint and the
observable current inputs differ. Restoring identical inputs can make a
historical observation applicable again. Progress & Changelog identifies
the status reported at the time separately from the current plan state.

**Progress & Changelog** has two read-only modes with a shared timeline and
detail panel. **Development updates** shows ledger entries under the plan
title recorded for that revision and identifies archived plans and plans in
Trash. **Source updates** reads the existing Storage history and also covers
routine changes without a Development Plan. All repositories reads the shared
history. A repository selection reads its own log. Search and date filters
apply to the loaded range. **Custom date range** includes both selected dates
in the display time zone. Select a development plan, reported status, or
display time zone directly on the workspace to apply it immediately. Plan
and status selectors are available in **Development updates**. Use **Load
older updates** to extend the loaded range. Entries in older formats remain
readable, with unavailable metadata left blank.

For rehearsal, pass `-Isolated` with a disposable Git worktree that has a
local commit and no origin. The Dashboard launch option `--isolated-authoring`
enables that same scope. Imported Context records are read-only. See
[Development Management authority](#development-management-authority).

### Archive, delete and restore planning records

Roadmap & Plans uses one tree with an **All types** filter. Standalone plans
appear alongside the hierarchy. Click the arrow to expand or collapse a
branch. Click the record icon, title, or metadata to open it. Click elsewhere
in the row to select it, then press Enter or Space to open it. Search and
filters show the ancestors of matching records. Refresh preserves selection, scroll
position and manually expanded branches. **Development status**, **Planning
state**, and **Plan order** are on the same toolbar as Search. The status and
planning-state filters apply when the list includes Development Plans.
Repository shorthand and its CIRNETLAB-qualified identity share a filter.

The **Milestones** and **Development Plans** tabs show only active children of
the current record, ordered by ledger order. Each row shows the child's
repository or organization scope and status. **Back** retraces the previous
visit and restores its tab, focus and scroll position. **Roadmap & Plans**
returns directly to the list. The other breadcrumb links follow the record's
actual ancestors.
Development Plans have a **Requirements & criteria** tab and link to their
timeline in **Progress & Changelog**. All types retain **Revision history**.
The Overview shows dependencies, document references and technical metadata
when recorded. Expand a reference or technical metadata to view and copy
complete paths, revisions and digests.

Roadmap & Plans and the Development Overview share the ledger's development
status. **Verified** requires applicable PASS evidence for each criterion.
**Reverification needed** identifies affected criteria with stale evidence.
The approval label and lifecycle are displayed separately. Open the record
to inspect its requirements, criteria and recorded history.

**Roadmap & Plans** shows active records and their individual revision
histories. Right-click a record to archive it or move it to **Trash**.
Open **Archive** in the sidebar to search and filter **Archived records** and
**Trash** by repository and record type. The lists default to newest first
using the saved time of the lifecycle transition. Restore a record with its
saved approval state, or move an archived record to Trash. Record details
show retained children and their lifecycle states. Active references open in
**Roadmap & Plans**. **Historical tasks** and **Imported documents** show
their sealed source revision. When the configured commit descends from the
Context removal, archive reads use the retained Git revision. Rules & Skills
still uses **Settings → Pinned source commit**, and live plans use the working ledger.

The confirmation shows the exact record, revision and resulting state.
Archive and Delete are blocked while active children or dependents refer to
the record. Restore requires its parent and dependencies to be active.
Resolve the listed records before retrying. Each recoverable action appends one
revision and has no cascade. Inactive plans cannot supply approved execution
context or accept new progress.

Choose **Permanently delete** from an individual record's menu, or select
multiple records in Trash and choose **Permanently delete selected**. Eligible
active, archived and trashed records can be removed directly, including
eligible drafts already committed to Git. Review the exact selection,
including each record's lifecycle and revision count, then confirm. Refresh
and review a new preview if the ledger changed. One atomic update removes the selected records and reserves their IDs.
A retained child or dependency in any revision, any approved revision, a
checkpoint link, or recorded progress or evidence blocks the entire selection.
Archive completed records to remove them from active development while
keeping their approval and evidence provenance available. Git history,
imported records, and external checkpoint and evidence files remain available.

CLI callers can use **PreviewLifecycle** with an ID and operation, then
pass the returned basis with the ID and explicit owner confirmation:

```powershell
'{"id":"plan-1","operation":"Archive"}' |
    pwsh -NoProfile -File scripts/development-plan.ps1 -Action PreviewLifecycle -Repository $management
'{"id":"plan-1","basis":"<basis from preview>","confirmOwner":true}' |
    pwsh -NoProfile -File scripts/development-plan.ps1 -Action Archive -Repository $management
```

**Delete** and **Restore** take the same write request. Use **List** with
`{"includeInactive":true}` to include inactive records. **Read** supports
inspection by ID across all states. If the ledger or Git basis changes,
preview the operation again before authorizing it.

For permanent deletion, call **PreviewLifecycle** with
`{"operation":"PermanentDelete","recordIds":["draft-1","draft-2"]}`.
Call **PermanentDelete** with exactly those `recordIds`, the returned
`basis` and `fingerprint`, and `"confirmOwner":true`. The existing worktree
lock and basis check reject conflicts before the atomic ledger update.

### Publish planning records on master

Source and development records share the canonical `master` branch.
`management/development-plans.json` holds roadmaps, milestones, plans,
revision history and dated progress entries that form the changelog.
Dashboard and headless authors edit the local ledger in the approved
`master` worktree. **Planning Sync** and `SyncStatus` report
the local state and the last observed `origin/master` revision.

1. Call `PreviewPublication` with `{"operation":"commit","recordIds":["plan-1"]}`
   to review the selected records. Omit `recordIds` to review every pending
   record. After authorization, use `Publish` with the same selection,
   its `fingerprint` and `"confirmOwner":true`. The commit advances
   `master` and changes only the ledger. Unselected records remain in the
   worktree. Other staged and unstaged files retain their contents.
2. Preview `{"operation":"push"}` and authorize the push separately. The
   push preview lists the exact management-only commits between
   `origin/master` and local `master`. Apply it with its own fingerprint.
   If that range includes source or merge commits, review and publish it
   through the normal Git workflow with separate authorization.
3. An authorized GitHub reader pins the commit at `refs/heads/master` and
   reads `management/development-plans.json` at that commit. Pass the same
   exact commit as `publishedRevision` to CLI `List`, `Read`, `Context` or
   `Export` when it is available in local `origin/master` history.
   Evidence links retain their provenance and require access to the artifacts.

A behind or divergent master, an active merge, and a staged ledger
require review. For a separately authorized refresh, fetch the upstream
with `git fetch origin master`. Reconcile with Git, then reopen the
publication preview. The Dashboard refresh only rereads local Git state.

CI validates the ledger schema and append-only history when the ledger changes.
A verifiable range that touches only the ledger uses the management check.
Ranges that also touch source, tools, tests or Context snapshots run the
technical matrix as well. An unverifiable range uses the technical matrix.

## Desktop navigation and views

Use **Search** or **Ctrl+K** to find pages, working plan IDs, pinned tasks,
documents and local runs for the selected repository. Open a result to
inspect its exact record. **Notices** retains recent application messages
and observed run completions for the session. Select a run notice to open
its report.

**Dashboard** opens one **Development Overview**. Use the repository selector
to scope the overview and follow **Needs Attention** to the affected working
plan, saved checkpoint, check, or evidence. **All repositories** includes the
working planning ledger and verification for validated repository bindings.
Verification issues use exact selected revisions and keep workload types and
profiles distinct. Related prerequisite warnings are grouped by repository
and cause. Open a prerequisite warning to inspect the exact repository,
revision and workload after discovery, including blocked workloads. The toolbar
shows when the overview refresh began. Expand it to see the scope and
observation time of each source. Checkpoint discovery covers the Testing
workspace. **All repositories** queues prerequisite discovery for each
validated binding and reuses recent observations. Discovery reads capabilities
without executing checks. **Partial coverage** indicates incomplete reads
within the supported scope. **Limited scope** identifies sources designed for
a subset of the selected repositories, such as Testing workspace checkpoints.

The **Development verification** bar covers approved criteria recorded in the
planning ledger. It shows applicable PASS and FAIL results, confirmed stale
evidence, and unverified criteria. An applicable result survives a plan
revision while the canonical criterion basis still matches. Needs Attention
links stale criteria to their plans. Verified plans count toward the verified
KPI. Review requests follow their recorded workflow. Recent activity
distinguishes historical verification from applicable evidence.
Engineering quality opens Testing, Benchmark, and supporting reports.
A slower median is shown as a measurement trend. The overview confirms a
benchmark regression when independent measurements repeated on each revision
have non-overlapping observed ranges and the candidate is consistently slower.
Product comparisons use the reviewed configuration across pinned revisions.
Reports without a configuration digest still require matching profile
provenance. Candidate repeats alone still require a compatible baseline. The
overview shows owner acceptance when the matching report records acceptance or readiness for
owner acceptance. Source details explain when the report is unconfigured,
unavailable, out of scope, or has no recorded acceptance. See the Archive
requirements above when opening historical Context records.

Open **Reports & Evidence → Run monitoring** to view run activity. Select a run to inspect its report. To choose visible table columns,
use **Columns** or right-click a
table header. **Alt+C** opens the same menu when the table has focus.
Column order, width and visibility are saved locally. Task and document
filters are restored when reopening their views.

## Resolve local references

For another registered repository, select its canonical identity in
**Repositories** and confirm **Binding ready**. Use the listed **Local
checkout** and append the repository-relative path from the reference.
Check the spelling and case. If the reference specifies a commit, match it
against the binding or check that exact Git object in the verified checkout.
A missing binding, path or commit is a blocker. A different revision cannot
supply the cited evidence.

A historical GitHub permalink records the owner, full SHA, original path
and any fragment. Retrieve its source from the verified local checkout.
In PowerShell, run this from the approved `cirnet-devkit` checkout after
setting `$checkout` from the Registry, `$revision` to the full commit SHA,
and `$relativePath` to the original Git path without the fragment.

```powershell
Import-Module ./scripts/continuity/Repository.psm1
$repository = Get-ContinuityRepository $checkout
$pin = Invoke-ContinuityGit $repository.root @('rev-parse', '--verify', '--quiet', "${revision}^{commit}") @(0,1)
if ($pin.Code -ne 0 -or $pin.Text.Trim() -cne $revision) {
    throw "Exact commit '$revision' is unavailable in the local checkout."
}
$blob = Invoke-ContinuityGit $repository.root @('cat-file', 'blob', "${revision}:$relativePath") -RawOutput
```

This reads committed bytes with network transports and lazy fetching disabled.
Check any recorded artifact digest against `$blob.Bytes` and locate the cited
heading in the retrieved Markdown. For a tree permalink, inspect the same
commit with `ls-tree`. Record a missing path or object before proceeding.
For generated records, find the session through
[CIRNET Storage](distribution.md#reuse-a-tasks-artifact-session).

## Independent testing and benchmark

Open **Repositories** to inspect the local registry. Startup and **Refresh**
discover Git checkouts in the Storage discovery folder and observe existing
bindings. The list shows **Git status** and **Verification status**. Choose
**Verification needs attention** to find unavailable checkouts, commits or
incompatible profiles. **Binding ready** means the registry verified the
checkout, revision and any configured profile association. Review workload
prerequisites in Testing or Benchmark. Right-click the header to configure
columns. Select a row to inspect the checkout, HEAD, manifests, local upstream
and **Last observed** timestamp.

Use **Edit binding** to track HEAD, pin an exact commit, or choose a product
profile. Save checks the checkout, commit and profile association before
updating the binding. If validation fails, the dialog shows the reason and
keeps the previously saved binding. Registry changes take effect after settings
are written successfully. A save failure leaves the previous binding or
selection in place. Check the settings file and write access before retrying.
The configured revision and profile stay
saved when unavailable and appear in the repository details.
**Use for verification** and repository links from the Development Overview
recheck the binding before setting the shared context. If the binding is
unavailable or a linked workload's revision has changed, the Overview shows
the reason and stays open.
The registry checks recorded identity and history before reusing a binding at
a restored path. Changing the discovery root keeps old bindings and labels
those outside the new root. **All repositories** in the Development Overview
uses in-root bindings and the Testing workspace for verification. The coverage
details show when discovery is incomplete and why. Outside bindings remain
available as individual selections.

Use the table's context menu to **Remove obsolete binding**. An inactive
binding is eligible when its checkout is confirmed missing, its directory
no longer has a Git marker, or its checkout is outside the verified discovery
root. The menu explains why removal is unavailable, including when the binding
is selected for verification or an in-root checkout is protected. Confirming
removal clears the saved revision and profile association. Checkout files,
product profiles and verification evidence remain on disk. Use **Tools &
Environments** to review the tools and workload prerequisites for the selected
product profile.

In **Testing**, check the repository, exact commit and Product profile in the
context panel. Open **Configuration** to edit those inputs or choose a reviewed
compiler. Use **Find checks** in **Test Explorer**, then search or filter by
category, execution availability or integration type. **Local execution**,
**Fixture only** and **Separate workflow** describe the adapter's integration.
Explorer and Details show availability and the current session's result
separately. Overview shows the adapter
requirements, any reported blocker, and how to proceed. Review successful
command previews in Diagnostics, then authorize **Run approved command**.
**Cancel run** becomes available when the engine observes an active run.
An in-progress preview or run stays visible while filters change. **Results**
shows the recorded commit and timing, available counts, and a link to the saved
report. Execution rate divides executed cases by the reported total when the
adapter accounts for that total. Pass rate divides passed by passed plus failed
cases. PASS is the technical outcome of the selected check. Owner acceptance
follows its own workflow. **Diagnostics** shows reported failures and steps,
with exit codes and duration when available. Switch between Raw JSON and recorded
stdout or stderr excerpts. Search or copy the displayed output. The report keeps
the paths and hashes for the original logs.

Use **Test reports** to search by check, commit or run ID, filter by result
including ERROR, and sort or resize table columns. Select a visible row to
inspect its evidence or export a completed JSON report. If a filter hides
that row, select another row before inspecting or exporting. Testing retains
active runs when you navigate away.
In **Benchmark**, choose a workload and preview it before authorizing the run.
Benchmark history shows saved samples or summary measurements with millisecond
tooltips. In **Reports & Evidence**, use **Run reports** for completed reports,
**Quality evidence** for quality comparison reports, and
**Run monitoring** for running, cancelling and interrupted runs. The monitor
shows execution state, progress and elapsed time when available, and opens the
related run details. Choose Running, Cancelling, or Interrupted to filter
before pagination. Lifecycle counts reflect the repository, workload, search,
and date scope. Partial scans show counts for states actually observed.
Use the date selector on the toolbar for presets or an inclusive custom UTC
range. Previously saved result filters continue to
apply when loaded, and choosing a lifecycle state replaces the saved result
filter for the current view. Search and filters remain available when there are
no runs to monitor.

**Quality evidence** displays the comparison report from the local evidence
profile. The header shows the full pinned commit and observation time.
If the report is **Not configured**, open evidence profile settings and supply
an exact baseline commit. Use **Open progress update** to jump to a recent
ledger update that contains recorded evidence. In **Progress & Changelog**,
expand the recorded evidence to inspect results, applicability, and provenance.

In Run reports, **Filters** contains Exact workload ID and actions to save,
apply or clear filters. The toolbar indicates when an advanced filter is active.
Copy the full Run ID from the row menu. The report detail shows both the
recorded result and execution state. Both run tabs use the same toolbar date
selector and inclusive UTC custom range. Sorting and filters apply before pagination
within the scanned records. A partial scan labels the totals as provisional.

Open a report to see its overview, results, provenance, artifacts and logs, or
the raw JSON. In Results, **Find baselines** searches the selected run's
repository independently of the displayed page. Results lists recorded
measurements with units. A comparison validates report compatibility and
shows paired measurements with their deltas. Recorded samples are shown when
available. Selecting a different baseline clears the previous comparison.
A partial scan or a capped list of candidates is indicated.

Select rows to export shared summary fields as CSV, JSON, Excel-compatible XML,
or PDF. A single completed run can also be exported as a full JSON report.
Bulk selection applies to the displayed page. Run monitoring and Run reports
keep their own saved views and column layouts.

Use an absolute path to a reviewed native `rustc` executable obtained with
`rustup which rustc` when using Rustup. This example previews and runs a
software test after the owner approves the preview.

```powershell
$target = @('-Repository', $checkout, '-Revision', $commit, '-Engine', $rustc)
./scripts/run-verification.ps1 -Action Discover -Repository $checkout -Revision $commit -Engine $rustc
$preview = '{"checkId":"rust-test"}' |
    pwsh -NoProfile -NonInteractive -File scripts/run-verification.ps1 -Action Preview @target |
    ConvertFrom-Json
# Review the preview before supplying authorization.
$run = @{
    checkId = 'rust-test'
    fingerprint = $preview.result.fingerprint
    authorized = $true
    runId = [guid]::NewGuid().ToString('N')
}
$run | ConvertTo-Json -Compress |
    pwsh -NoProfile -NonInteractive -File scripts/run-verification.ps1 -Action Run @target
```

In Testing **Configuration** or Benchmark **Configuration details**, type a
value or use the drop-down arrow for **Checkout**, **Exact commit**, **Product
profile** and **Reviewed Rust compiler**. Selecting a checkout scans its local
Git history and stored profiles in the background. **Refresh lists** reads
changes again. Selecting an item fills the full path or SHA.

- A checkout selected in Testing or Benchmark applies to that verification
  session. Recent checkout choices are stored separately from the registry.
- The commit picker is shared by **Edit binding**, Testing, Benchmark and
  Workspace settings. It lists commits reachable from local HEAD and available
  refs in newest-first order. Search by subject or any part of the SHA. The
  picker marks HEAD and stores the full SHA when you choose a commit. Use the
  refresh control in the picker to read changed local refs.
- In **Edit binding**, **Track HEAD** resolves HEAD when the registry observes
  the checkout. **Pin exact commit** opens the picker and verifies the commit
  before saving. Other configuration screens use an exact commit.
- Profiles are listed for the selected checkout and exact commit. Use **Generate
  software profile**, save and associate a reviewed profile in **Tools &
  Environments**, or browse to an existing compatible JSON file.
- The compiler field starts with the Rust compiler bound in **Tools &
  Environments**, if configured. Use the drop-down to select an installed
  toolchain or a recent compiler, or use **Browse** to select a local executable.

In the Testing **AI session** tab, type a Task ID or select a recent ID. Typing
an ID and leaving the field adds it to the recent list.

For CLI, Interface, Contracts, Remote and Database, select the exact checkout
and commit and use **Generate software profile** in the workspace configuration.
It creates a draft profile in the allocated Storage output from committed tests.
Review its executable, dependencies, test scope and any related repositories
before previewing and authorizing the command. Rust checks include full suites,
individual integration targets, compile checks and Clippy. Interface checks
include unit groups, script tests, TypeScript, contract and boundary checks,
browser test groups and production build. Remote pins the exact Contracts and
Database sibling commits; missing reviewed tools or dependencies are blocked.

Cargo release test suites (including all targets), warm Cargo checks,
Interface unit-test groups, TypeScript checks and Vite production builds measure
20 runs after one warmup, including the overhead of their stated commands.
The existing CLI help and component-palette workloads remain available. Timing
reports with raw samples include p50, p90, p95, p99, minimum, maximum, mean,
range, standard deviation, variance, total time, coefficient of variation and
workload runs per second. For completed contained processes, reports also
include measured user/kernel CPU time, CPU utilization relative to one core,
and peak memory. Linux reports the largest reaped child RSS; Windows reports
peak committed job memory. These memory definitions are distinct. Owner
summaries expose only their published metrics. Completed Linux processes also
report minor/major page faults, file-system input/output operation counts and
voluntary/involuntary context switches. Windows processes report job page
faults, process count, I/O operation counts and byte totals. The runner
records resources per measured sample, reported test-suite counts and durations,
and verified published artifact sizes. Missing counters stay unavailable.
Testing Results and Benchmark Measurements provide selectable line, step,
area, bar, histogram, box, heatmap and scatter charts with hover details. Each chart
has visible, solid axis lines with tick marks, axis titles, units and available
observations. **Data…** opens the recorded values and observation labels.
When there is just one recorded value, the chart labels that value directly.
All eight styles remain selectable. Line, step and area display isolated points
until consecutive observations exist. A one-value box plot collapses to its
recorded value and a one-value heatmap displays a single cell. Missing
observations remain gaps. When a run ends before all samples complete, the
Measurements page identifies the incomplete sample count. Expand **Execution
diagnostics** to inspect observed command steps separately from measured samples.
Compatible saved benchmark runs add latency ranges and resource trends.
Browser JSON reports include reported expected, unexpected, flaky and skipped
outcomes, attempt counts and durations. The owner component-palette report
adds search scaling, query latency and match counts, index construction,
CPU thumbnail phases and model resource lifecycle measurements.
Memory charts show peak observations per sample or step. Software measurements do not establish physical-device performance.

Testing and Benchmark stage source, dependencies, build intermediates and
executables in temporary local application-data scratch. The selected CIRNET
Storage continues to own run status, reports, logs and reviewed owner
artifacts. The runner removes the local execution directory after a completed,
failed or cancelled run with confirmed process cleanup. It preserves scratch
only if process cleanup remains unconfirmed or scratch removal fails, and
records the reason in the report. Interface unit checks also pin the offline
Contracts artifact selection and four reviewed caches to SHA-256 at preview;
the runner stages them and rewrites their selection paths to local scratch.
A reviewed Interface unit check can set an absolute `artifactRoot` containing
`selection.json` and the locked artifacts, and pair it with the matching
`dependencyRoot`. Preview checks the matching Remote OpenAPI’s assignment
operations when the selected Interface revision uses them.
**Run logs** opens an updating viewer during or after Testing and Benchmark.
Each run's report folder contains timestamped `run-events.jsonl` (staging,
commands, completed samples, outcome) and per-command `*.stdout.log` and
`*.stderr.log` streamed as output arrives. Interrupted runs retain the bounded
partial log with its recorded completeness and hash.

Choose `rust-benchmark` for the software benchmark. It records one warm-up
and 20 measured runs. `History` lists recent completed runs. For the
monitoring and reporting views, `Activity` reads a page of observed running,
interrupted and completed results from the selected local verification
storage. It accepts `kind`, `status`, `state` (`active`, `completed` or
`interrupted`), `search`, `from`, `to`, `limit` and `offset`. Dates use
UTC day boundaries and date ranges are inclusive. Omit `repositories` for the
selected repository or supply an array of approved local worktree roots.
Use `nextOffset` to request another page. A `truncated` result indicates the
scan bound was reached. Full reports remain available through `Status`
and `Export`, which take a `runId`. `Cancel` also takes a
`runId`. `Compare` takes the candidate `runId` and
`baselineRunId` and checks whether measurements are compatible. Use the
existing [quality CLI](#unified-quality-management) for the broader adapter
catalog, change impact, evidence reuse and fixture integrations. Optional
[Agent benchmarking](behavioral-evaluation.md) uses its own authorization.

### Product verification profiles

In **Testing** or **Benchmark**, set **Product profile** to the reviewed
JSON file for the selected worktree and exact revision. The CLI uses the same
profile and engine.

```powershell
./scripts/run-verification.ps1 -Action Discover -Repository $checkout -Revision $commit -ProductProfile $profile
```

Set `$profile` to an absolute local path. A profile binds the product
checkout and revision, reviewed workload selector, executable, owner guide
and dependency location. Review the command and prerequisites in Preview.
Pass the returned fingerprint to the existing Run request after authorization.
A changed profile or source requires a new preview. Keep raw results and
compare runs only when the workload and measured environment are compatible.

For example, build a local profile for Interface's owner-defined boundaries
check from a reviewed checkout, full commit and installed Node path.

    @{
        schemaVersion = 1
        repository = $checkout
        revision = $commit
        checks = @(@{
            id = 'npm:check:boundaries'
            adapter = 'npm-node'
            selector = 'check:boundaries'
            executable = $node
            ownerGuide = 'docs/en/contributing/verification.md'
        })
    } | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $profile -Encoding utf8

Supported product selectors include Cargo tests and Clippy, direct Node
package scripts, Vitest, Playwright, ESLint and the Interface component-palette
benchmark. Provide an existing dependency directory with dependencyRoot when
the selected check needs one. For Playwright select the reviewed local browser
cache with browserRoot. Discovery may report missing prerequisites. Keep the
CMake/CTest and RTL paths with the existing owner verification engines.

## Development Management authority

Use the working ledger for local planning and the exact published revision
for shared records. Owner approval, technical verification, and acceptance
are recorded independently.

## Historical Context and native reads

Development Management owns current plans and progress. The Task Engine
reads the sealed Context import from local Git objects and provides the
independent quality catalog and verdict aggregation. Historical records
carry provenance only. Task Continuity owns checkpoints and same-family handoff.

The archived [migration manifest](https://github.com/cirnetlab/cirnet-testing/blob/69c60bd5a80a26fbce793f57924dac48ee642396/management/context/migration-manifest.json) pins the
original source revision and Git tree. Imported specifications are available
for [NV-003](https://github.com/cirnetlab/cirnet-testing/blob/69c60bd5a80a26fbce793f57924dac48ee642396/management/context/tasks/nv-003.md), [NV-004](https://github.com/cirnetlab/cirnet-testing/blob/69c60bd5a80a26fbce793f57924dac48ee642396/management/context/tasks/nv-004.md) and
[NV-005](https://github.com/cirnetlab/cirnet-testing/blob/69c60bd5a80a26fbce793f57924dac48ee642396/management/context/tasks/nv-005.md). See [ISSUE-005](https://github.com/cirnetlab/cirnet-testing/blob/69c60bd5a80a26fbce793f57924dac48ee642396/management/context/known-issues/issue-005.md)
for the related historical issue. The [cutover ledger](https://github.com/cirnetlab/cirnet-testing/blob/7dd97179d07910b6370ccb73891ae41c70fdf796/management/development-plans.json)
retains the transfer and its verified observations.

Use the local cirnet-task binary for a read-only inspection:

```powershell
$archive = '69c60bd5a80a26fbce793f57924dac48ee642396'
& $binary --json --repo $repo --rev $archive tasks
& $binary --json --repo $repo --rev $archive context NV-005
```

The reader checks the import seal and uses the exact commit. Phase 2–7
prototype and pilot details are retained in the [previous guide](https://github.com/cirnetlab/cirnet-testing/blob/03bf36c499c55c85ea666bf96870a24f0d698616/en/docs/development-management.md).

## Unified quality management

[Quality CLI](../../../scripts/task-quality.ps1) produces schema version 1 JSON. It reads the native adapter catalog and uses the existing Git inspection, Task Continuity, provider and benchmark boundaries. Add `-Human` for an interactive summary. Output record IDs, criterion IDs and Git paths remain case sensitive. Checks are ordered by ID, and Git change rows retain their source layer and rename endpoints. Optional evidence, measurements or scopes use `null` when unavailable. A rejected request exits with code `2` and a `BLOCKED` diagnostic. A successful read can contain individual `FAIL`, `NOT_RUN` or `BLOCKED` observations.

`Tools`, `Prepare`, `Execute` and `Report` require the native engine catalog to
match this checkout's supported adapter IDs and result formats. If the catalog
differs, rebuild or update `cirnet-task`. `Normalize` and `Report` accept
artifacts from supported adapters. Retained reports for retired tools remain
historical records.

| Action | Result |
| --- | --- |
| `Tools` | Native catalog, detected versions, prerequisites and preview-only commands. |
| `Plan` | Scoped changes, components, required and unaffected obligations, and unresolved impact. Use exact `-Baseline` and `-Candidate` commits. Add `-IncludeWorktree` only for the selected candidate HEAD. |
| `Normalize` | Parse a selected `-Tool` result at `-ArtifactPath` and `-ArtifactSha256`. Retains original artifact identity and distinguishes format consistency from observed execution. |
| `Applicability` | Compare an expected and recorded basis in a pinned v1 JSON input. Returns applicability and reason. |
| `Prepare` / `Execute` | Preview or run one supported synthetic `-CheckId`. The owner supplies the exact previewed receipt separately. |
| `Report` | Required-check verdicts, original observations, applicability, review state and the selected test, software benchmark and Agent benchmark domains. |

```powershell
./scripts/task-quality.ps1 -Action Tools -Engine $binary -Repository $repo
./scripts/task-quality.ps1 -Action Plan -Repository $repo -Baseline $base -Candidate $head -IncludeWorktree
./scripts/task-quality.ps1 -Action Report -Engine $binary -Repository $repo -Baseline $base -Candidate $head
./tests/quality/workflow.tests.ps1 -Engine $binary
```

An optional `-RequirementsPath` and `-RequirementsSha256` pins a v1 object with a `requiredChecks` array. Each entry has `id` and `criterionIds`. An unmapped mandatory obligation remains outstanding. The owner-discovery preview cannot grant execution or erase unresolved coverage.

`Report` accepts optional `-TaskId` and `-ManagementRevision` for exact staged task, plan and milestone references. An existing strict claim can be read using the current `report-claim` result and checkpoint pins. Use `-ClaimCheckId` to link it to a known obligation only when the candidate and sealed criterion mapping agree. `-SoftwareReportPath` with `-SoftwareReportSha256` reads owner workload metrics. `-AgentSessionPath` with `-AgentManifestSha256` reads a preview or a pinned completed session. Completed sessions also require `-AgentSummarySha256`, and independently reviewed sessions provide `-AgentEvidenceIndexSha256` and `-AgentQualityReportSha256`.

Use `applicable`, `stale`, `incompatible`, `incomplete` and `unavailable` separately from the original technical verdict. Confirmed selective reuse requires the measured check, criterion coverage, relevant inputs, tool and environment. A changed source revision can keep relevant inputs equivalent. Acceptance is a separate management record. Reports preserve the original owner evidence in place and refer to it by digest or current Task Continuity identity.

## Qt Dashboard

### Launch from the repository on Windows

From the repository root, run the launcher with PowerShell 7.2 or later.

~~~powershell
./Start-Dashboard.ps1
~~~

The launcher verifies the recorded Qt and Management Core source fingerprint,
checks the executable and deployed runtime hashes, and opens the Dashboard on
the current Git HEAD. Use `-Check` to validate the build without opening a window.
An unrelated commit or documentation edit outside the native source trees can
reuse the build.

If the launcher reports a missing, outdated or damaged build, prepare a fresh
local runtime with `./Start-Dashboard.ps1 -Build`. For the first build, put CMake,
Cargo and the Qt kit's matching C++ toolchain on PATH. If CMake needs the Qt
location, add `-QtRoot $qt` with the local Qt kit directory, or set
`CIRNET_DASHBOARD_QT_ROOT`. When the CMake cache records an absolute compiler
path, the launcher adds its directory to PATH for the build and restores PATH
afterward. The build deploys the Qt libraries and Windows platform plugin with
the selected kit's `windeployqt`.

The launcher requires a [configured Storage root](distribution.md#shared-storage-and-lifecycle).
It allocates or reuses the Dashboard session under
`<root>/.cirnet-build-output/cirnet-devkit/`. `-Build` and `-Check` report
the workspace and its marker SHA-256. Use the same session and Qt kit on the
next launch. For a different compiler or generator, allocate a separate
session and select it with `CIRNET_ARTIFACTS_SESSION`.
The Dashboard saves [preferences in shared Storage](distribution.md#dashboard-settings)
so the build directory can be replaced or cleaned independently.

### Manual build and launch

The Dashboard reads historical records from an exact Testing commit and refreshes working plans from the local Development Management ledger.
Use a trusted CIRNET Testing checkout, an existing build of cirnet-task, and
PowerShell 7.2 or later. Build with Qt 6.5+ Widgets and Concurrent, C++20
and CMake 3.22+.
Enable testing when the Qt Test component is available.
Apply the [allocated session environment](distribution.md#reuse-a-tasks-artifact-session)
before running these commands.

```powershell
$build = $workspace.paths.cmakeBuild
$log = Join-Path $workspace.paths.logs "qt-$([guid]::NewGuid().ToString('N')).log"
cmake -S desktop -B $build "-DCMAKE_PREFIX_PATH=$qt" -DBUILD_TESTING=ON 2>&1 | Tee-Object -FilePath $log
if ($LASTEXITCODE) { throw 'Qt configure failed.' }
cmake --build $build --config Release 2>&1 | Tee-Object -FilePath $log -Append
if ($LASTEXITCODE) { throw 'Qt build failed.' }
ctest --test-dir $build -C Release --output-on-failure 2>&1 | Tee-Object -FilePath $log -Append
if ($LASTEXITCODE) { throw 'Qt tests failed.' }
./desktop/tests/read-core.tests.ps1 -Engine $binary
& $dashboard --repository $repo --revision $head --engine $binary --pwsh $pwsh
```

Use the Qt runtime that matches the build compiler. On Windows, add its bin
directory to the session PATH, then launch cirnet-dashboard.exe from the build
output. The base Qt directory, output directory, executable paths and exact
CIRNET Testing commit in the example refer to local selections.

Use `--verification-storage <path>` to select an absolute local evidence
directory outside Git worktrees for independent runs. The CLI accepts the
same directory through `-StorageRoot`.

Development Overview shows working plans and observed verification at validated
repository revisions. Its indicators distinguish unavailable observations from zero. Milestone progress counts only current, applicable
criterion evidence. A plan's recorded progress is shown separately from an
actually running verification job. Owner acceptance and measurement history
are shown when their authoritative evidence is available.

In Settings, browse for trusted local paths or fill blank fields with available
suggestions. Use current HEAD to fill the exact local commit, then select Apply.
Settings also saves light or dark appearance, English or Vietnamese, text size
and active-view refresh. Use Ctrl+B to collapse the sidebar, Ctrl+F to search
Tasks or documents, and F5 to refresh. Double-click a task or document to read
its pinned source. Cancel refresh to stop a request. A failed page refresh
marks the retained observation as stale.

**Progress & Changelog**, **Reports & Evidence**, and **Archive** share a
full-width tab bar. Tab captions stay at their natural width and scroll when
space is limited. Use Left and Right when the bar has keyboard focus. Tab
height follows Density, and captions follow Interface text size.

Dashboard tables size automatic columns to their contents and share the
available window width. Drag a divider in the header or table body to set and
save a column width. When every visible column has a saved width, a trailing
column takes any extra space. The saved widths still apply when space changes.
Double-click a divider to fit that column. Right-click the header or press Alt+C
while the table has focus to fit the visible columns or reset manual widths.
Reset keeps column order and visibility. Refresh keeps existing rows visible
while new data is loading where a previous result is available.

Open an accent, background or text color swatch to open the same color picker.
Choose from the color plane, hue slider or suggested colors, or enter a
six-digit HEX code. A check mark
identifies a matching suggested color. Restore default selects the current
theme's color. Apply updates the Dashboard and saves the selection. Cancel
discards it.

An optional version 1 local JSON profile selected with --profile supplies:

- checkpointRoot and checkpointTask for read-only Continuity discovery
  and verification. Existing profiles may drop the obsolete Context checkout
  binding. Dashboard repository inspection uses the selected Testing checkout.
- qualityRepository, qualityBaseline and qualityCandidate for the existing
  quality plan and report. The Rules checkout and selected snapshot are
  defaults for the quality repository and candidate. Pinned Requirements and
  Claim inputs follow the quality CLI fields documented above. ClaimResultPath
  is relative to the selected quality repository. Run strict claim review from
  the original pinned verifier checkout when the checkpoint binds its path.
- SoftwareReportPath and SoftwareReportSha256, AgentSessionPath and
  AgentManifestSha256 with optional AgentSummarySha256, AgentEvidenceIndexSha256
  and AgentQualityReportSha256. Select existing evidence with its exact hashes.
  Tool, ArtifactPath and ArtifactSha256 optionally select a normalized adapter
  artifact under the current quality contract.

Keep profile files in approved local storage. The read-only bridge accepts a
fixed query list and returns versioned JSON with repository, revision, mode,
record and observation time. The Task Engine reads historical records. Development Management owns the working ledger.
Task Continuity owns checkpoint status.
The execution and quality entrypoints own provider probes and evidence
interpretation. Publication, owner acceptance, applicability, verification and
execution progress remain separate source fields. The dashboard stores only
local UI preferences and connection settings.

### Recover pinned checkpoint references

The originals for [DEC-001](https://github.com/cirnetlab/cirnet-testing/blob/69c60bd5a80a26fbce793f57924dac48ee642396/management/recovery/context/decisions/dec-001.md), [DEC-003](https://github.com/cirnetlab/cirnet-testing/blob/69c60bd5a80a26fbce793f57924dac48ee642396/management/recovery/context/decisions/dec-003.md) and [DEC-008](https://github.com/cirnetlab/cirnet-testing/blob/69c60bd5a80a26fbce793f57924dac48ee642396/management/recovery/context/decisions/dec-008.md) are available at the historical revision. Task Continuity verifies these three read-only checkpoint references directly from sealed local Git objects, including the recorded Windows line-ending digests. If those objects are unavailable, supply the authorized source checkout at the exact recorded revision.
