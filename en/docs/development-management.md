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
pinned, read-only Context records with source details.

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
unavailable, out of scope, or has no recorded acceptance. **History** opens the
read-only historical tasks, committed evidence, and document archive.

Open **Reports & Evidence → Run monitoring** to view run activity and use
**Customize cards** to show, hide or reorder monitoring cards. Open a card's
supporting Roadmap or Reports view for detail. To choose visible table columns,
use **Columns** or right-click a
table header. **Alt+C** opens the same menu when the table has focus.
Column order, width and visibility are saved locally. Task and document
filters are restored when reopening their views.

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
**Fixture only** and **Reference only** describe the adapter's integration.
Explorer and Details show availability
and the current session's result separately. Overview shows the adapter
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
**Quality evidence** for recorded verdicts and their applicability, and
**Run monitoring** for running, cancelling and interrupted runs. The monitor
shows execution state, progress and elapsed time when available, and opens the
related run details. Choose Running, Cancelling, or Interrupted to filter
before pagination. Lifecycle counts reflect the repository, workload, search,
and date scope. Partial scans show counts for states actually observed.
Use **Filters** for dates in UTC. Previously saved result filters continue to
apply when loaded, and choosing a lifecycle state replaces the saved result
filter for the current view.

In **Quality evidence**, switch between recorded criterion evidence from the
development ledger and the comparison report from the local evidence profile.
Recorded entries show their timestamp, plan revision, and applicability. Open
the linked update in Progress & Changelog or the plan in Roadmap & Plans.
Expand **Technical metadata** to see available artifacts and provenance. The
library covers up to six recent progress records and eight observations per
record, and identifies partial coverage. If the comparison is **Not configured**,
open evidence profile settings and supply an exact baseline commit.

In Run reports, **Filters** contains Exact workload ID and actions to save,
apply or clear filters. The toolbar indicates when an advanced filter is active.
Copy the full Run ID from the row menu. The **State**
column is hidden by default and is available under **Columns**. Run dates and
inclusive custom ranges use UTC. Sorting and filters apply before pagination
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

## Historical Context and retained engineering interfaces

The [imported Context snapshot](../../management/context/project-state.md) is
read-only history. Testing reads this snapshot from its own checkout for
historical queries. The original [governance record](https://github.com/cirnetlab/cirnet-context/blob/bbe97ecb7cd8ffd0bc24dd3128b3b34bebb862bf/AGENTS.md)
records the authority in effect at import. A change to adoption or ownership
requires explicit owner authorization. The current authority is recorded below.

### Migration manifest and proposed record ownership

The [file manifest](../../management/context/migration-manifest.json) pins
Context commit `bbe97ecb7cd8ffd0bc24dd3128b3b34bebb862bf` and tree
`24f6fc9a9c86f28ba9dba8aac82026272069bf0c`. The local reconciliation against
Testing baseline `d1923f3bb8dfb8bb064db469038f4f4355bdc53a` verified all 73
source files. The import contains 24 operational and 22 historical files.
The recovery bundle preserves 27 snapshot-only files, including the original
architecture, Rules, Skills and Project Instructions. The imported bytes
match the original except for the 103 link rewrites listed in the manifest.
[Context license](../../management/context/LICENSE)

| Record | Retained mapping and owner after authorized cutover |
| --- | --- |
| Live roadmap, milestones, plans, progress and revision history | Testing's `management/development-plans.json` is the sole live planning ledger. The [imported roadmap](../../management/context/roadmap.md) and [State](../../management/context/project-state.md) preserve legacy priorities, requirements, dependencies and blockers. |
| Open legacy tasks | Stable IDs `NV-003` and `NV-004` remain `IN_REVIEW`, and `NV-005` remains `APPROVED`. Testing retains these records in [tasks](../../management/context/tasks/README.md). The corresponding ledger IDs are `nv-003`, `nv-004` and `nv-005`. The review cases remain non-executable and NV-005 retains its existing approved scope. The sealed task files retain original status, approval and evidence. |
| Decisions and issues | Testing retains `DEC-001` through `DEC-011` and open `ISSUE-001`, `ISSUE-004` and `ISSUE-005` in the [decision index](../../management/context/decisions.md) and [issue index](../../management/context/known-issues.md). The adopted governance records must document any authorized replacement and preserve the previous decision history. |
| Archived records | `NV-001`, `NV-002`, `NV-006`, `NV-007`, `NV-008`, `NV-009`, `NV-010` and `NV-011`, resolved `ISSUE-002` and `ISSUE-003`, and [dated history](../../management/context/archive/changelog.md) stay in the sealed archive. Keep original IDs, statuses, approval references, evidence links and the verified bundle. |
| Execution, Rules and evidence | [Task Continuity](task-continuity.md) in each owning worktree holds checkpoints, Task Keys and repository bindings. Technical Rules, Skills and [architecture sources](../policies/architecture.md) retain their existing owners. Verification engines and product owners retain their evidence. Preserve exact revisions and report access limits for local evidence. |

Reconciliation found no content drift or ledger collisions at the reviewed
revisions. The import preserves product-roadmap deferrals, unresolved scope,
and the records that still require review. Historical readers can resolve
exact IDs, including archived ones. Any future successor mapping requires
owner review of the source ID, requirements, dependencies, pending acceptance
and evidence before it can acquire authority.

## Read and validate with Python

The native Rust core also reads the staged Markdown records and exposes
queries as text and JSON.

Run from the CIRNET Testing checkout using Python 3.10 or later and its standard library.

```powershell
python -I -B management/records.py get NV-004
python -I -B management/records.py get DEC-008
python -I -B management/records.py history 2026-12-07
python -I -B management/records.py validate
python -I -B management/records.py validate --verify-import
```

Lookup resolves exactly one record per ID. Validation checks lifecycle placement, local links and sealed archive digests. The import option also compares initial operational file digests. These checks run on the local tree. Use the retained migration bundle for the original source tree and recovery objects.

## Task Engine boundary

The [native Task Engine](../../management/task-engine-poc/Cargo.toml) extends the Phase 2 crate at its existing path. It reads raw Git objects for `management/context/` from an exact, locally available 40-character hexadecimal commit ID in the selected CIRNET Testing worktree. It checks the migration manifest, Context license and sealed archive inventory and content before validating records and returning results. The reader uses local Git objects and disables remote transports. [Upstream provenance and notices](../../management/task-engine-poc/PROVENANCE.md)

| Boundary | Contract |
| --- | --- |
| Planning and compatibility | The core models Project → Roadmap → Milestone → Specification → Plan → Task, with explicit repository and dependency references. Each stable CIRNET ID has one Markdown record. Imported tasks, decisions and issues retain their recorded lifecycle and provenance. Missing planning, repository, writable scope and dependency mappings are reported as unresolved. |
| Execution and acceptance | Task Continuity owns execution progress. Scope approval, evidence submission and owner acceptance are distinct. Imported completion without verified acceptance evidence remains `completion-unverified` and cannot satisfy a dependency. A cancelled prerequisite requires an explicit approved replacement that has verified acceptance. |
| Readiness | The core validates the whole corpus before filtering. Invalid metadata, duplicate IDs, invalid references, self-dependencies and cycles are errors. Eligibility requires verified scope approvals and accepted prerequisites, including milestone gates. `next` chooses the lowest milestone order, then the lowest numeric priority, then the lexicographically first task ID. |
| Milestones and ongoing work | Milestone summaries report accepted and in-review task counts. In-progress records surface as `continuity` and direct agents to the existing checkpoint. In-review records stay outside new work selection. |

### Native CLI

Run from the CIRNET Testing checkout with a supported Rust toolchain and
the [allocated artifact environment](distribution.md#reuse-a-tasks-artifact-session).
These commands use the Phase 2 baseline commit to inspect the staged import.

```powershell
$engine = 'management/task-engine-poc/Cargo.toml'
$source = @('--json', '--repo', (Get-Location).Path, '--rev', 'a0ba3a4d7ad0f8928ce0f7d34953fad27f1c1f98')
cargo run --offline --locked --manifest-path $engine -- @source validate
cargo run --offline --locked --manifest-path $engine -- @source explain NV-005
cargo run --offline --locked --manifest-path $engine -- @source context NV-005
cargo run --offline --locked --manifest-path $engine -- @source next
```

Place `--json` first for deterministic `schemaVersion: 1` output with `revision`, `authority` and `result`. Omit it for human-readable output. Exit code `0` indicates success, including a `null` result from `next` when no task is eligible. Exit code `2` reports an error on stderr.

For a structured repository record, put `--bind ID PATH` after `--rev FULL_COMMIT` and before the query to check a local binding. The path must be a Git worktree root with the recorded HTTPS origin and exact HEAD revision. The check uses local Git metadata. A historical binding is provenance and cannot authorize current work.

| Command | Result |
| --- | --- |
| `project`, `bindings`, `roadmap`, `milestones`, `specs`, `plans`, `plan ID` | Inspect planning records, source references and repository bindings. |
| `tasks [--state STATE]`, `task ID`, `record ID`, `ready`, `blocked`, `in-review` | List or inspect current and historical work. The state filter also accepts `continuity`, `accepted`, `cancelled` and `completion-unverified`. |
| `explain ID`, `next`, `context ID`, `validate` | See dependencies and blockers, select work, retrieve execution references or validate the store. |

Inspect `plan ID`, select with `next`, and retrieve `context ID`. Each reference gives a revision, a store-relative path, a SHA-256 and any relevant section names. Use `git show "<revision>:management/context/<source.path>"` for a committed record or open `generations/<revision>/files/<source.path>` within the fixture. Verify the record digest and read the named sections for full requirements, constraints, exclusions, technical references, acceptance criteria and applicable Rules and Skills. Check the repository bindings, writable scope, approvals, evidence, stop conditions and any Task Continuity checkpoint before starting authorized work. The committed import has unresolved mappings and reports no eligible task. The `staged-read-only` status identifies the historical wire format. Obtain live planning context with `scripts/development-plan.ps1 -Action Context` for the exact owner-approved plan.

### Synthetic fixture transactions

Create a fixture at a new `fixture-<lowercase-name>` path below the OS temporary directory, outside Git checkouts. Its bundled plan has two synthetic repository bindings. `FIX-DEPENDENT` becomes eligible after the accepted completion of `FIX-PREREQUISITE`.

```powershell
$fixture = Join-Path ([IO.Path]::GetTempPath()) ('fixture-' + [guid]::NewGuid().ToString('N'))
cargo run --offline --locked --manifest-path $engine -- --json fixture-init $fixture
cargo run --offline --locked --manifest-path $engine -- --json --fixture $fixture plan FIX-PLAN
cargo run --offline --locked --manifest-path $engine -- --json --fixture $fixture next
cargo run --offline --locked --manifest-path $engine -- --json --fixture $fixture context FIX-PREREQUISITE
```

| Syntax after `--fixture PATH` | Result |
| --- | --- |
| `preview REV (OP PATH EXPECTED_SHA256_OR_NONE INPUT_FILE)+` | Validate and show the exact record changes, old and new digests, affected record references and required receipt bytes. |
| `apply REV APPROVAL_ID (OP PATH EXPECTED_SHA256_OR_NONE INPUT_FILE)+` | Revalidate the same request and publish it using the matching owner receipt. |
| `recover` | Resolve a pending publication or report a conflict. |

Use `create`, `edit` or `transition` for `OP`. Use the current fixture revision, relative store paths, exact expected record digests (`none` for creation) and UTF-8 input files. After approving the exact preview, the fixture owner installs `requiredOwnerReceiptBytes` out of band at `owner-approvals/<approval-id>.txt`, preserving its LF bytes. The receipt binds the fixture identity and preview digest. The approval ID only locates that receipt.

Fixture scope approval and acceptance use separate records under `receipts/`. Scope approval binds exact record bytes and the fingerprint of the applicable plan, specification, milestone, roadmap, project and repository records. Acceptance binds task bytes, the approved scope and previously submitted evidence. The accepted scope is immutable. These controls rely on a trusted local fixture owner and cooperating processes. They provide no independent reviewer authentication or protection against malicious programs using the same OS account.

Transactions use a bounded OS lock, revalidate requests under the lock and record the operation, affected paths, prior and new digests, and approval reference. The engine publishes a sealed generation by atomically switching `CURRENT` on the local fixture filesystem. `recover` checks `PENDING`, finishes a valid authorized publication, or discards the pending intent if its receipt was removed before publication. Conflicting or corrupt state requires review. These guarantees cover cooperating readers and writers and supported local filesystem operations. Power-loss durability and publication into Git-backed Context are outside this fixture boundary.

## Controlled Agent execution

This retained interface supports isolated fixtures and separately authorized Agent evaluation.

The [execution coordinator](../../scripts/task-execution.ps1) consumes the existing native selection and execution context. `Providers` probes native CLI identity and capabilities only. `Handoff` returns read-only context at an exact committed revision. Codex and Claude Code use same-family Task Continuity handoff when exact provider containment is unavailable. The coordinator assumes trusted local binaries and never establishes approval by observing a CLI flag or a process exit.

| Action | Result |
| --- | --- |
| `Providers` | Report native availability, version and observed flags. |
| `Handoff` | Retrieve pinned context for an authorized same-family handoff. Use `-Repository` and `-Revision`, with optional `-TaskId`. |
| Fixture `Prepare` | Select eligible work or the existing unfinished checkpoint and describe the exact execution receipt. |
| Fixture `Step` | Execute one bounded synthetic implementation or verification step. The same Task Continuity task is reused after a pause. |
| Fixture `Reconcile -ConfirmStopped` | Reconcile the same checkpoint after an interrupted edit when the owner confirms it stopped and the exact scoped result is already present. |
| Fixture `Progress` | Reconstruct task, plan and milestone projections from current machine observations, checkpoint state and separate acceptance records. |

Fixture actions take a trusted `-Engine` executable, the isolated `-Fixture`, a `-BindingsFile`, and the `-AgentFamily`. Create the fixture with `fixture-init PATH --execution-bases RULES_COMMIT CONSUMER_COMMIT` and use the exact HEADs of two disposable repositories beside it in the OS temporary directory. The v1 bindings JSON contains `schemaVersion: 1` and a `worktrees` object mapping `FIX-RULES` and `FIX-CONSUMER` to absolute paths. Local origins are `https://fixture.invalid/rules` and `https://fixture.invalid/consumer`. The runnable workflow test supplies the fixture and illustrates the receipt and recovery contracts.

```powershell
./scripts/task-execution.ps1 -Action Providers -AgentFamily codex
./scripts/task-execution.ps1 -Action Progress -Engine $binary -Fixture $fixture -BindingsFile $bindings
./tests/execution/workflow.tests.ps1 -Engine $binary
```

JSON uses schema version 1. Add `-Human` for a readable view. The owner installs the exact receipt returned by `Prepare` out of band. `Step` checks the receipt, digest-bound context, clean or reconciled worktree and checkpoint before dispatch. Implementation and verification each have one attempt. A lost or interrupted observation requires reconciliation. `-Cancel` stops before dispatch, and interrupting a controlled process uses the existing process cleanup. Both worktrees and the fixture are coordinated with bounded local locks.

Observed implementation leads to `verification-pending`. A later `Step` verifies without repeating the edit and then stops at `awaiting-review`. Separate Phase 3 owner transactions submit evidence and accept the prerequisite. The next invocation can then select its dependent. Technical verification and accepted task counts stay distinct. This automation writes only the designated files in the disposable fixture. [Task Continuity and handoff](distribution.md#task-continuity) · [Fixture trace](../../tests/execution/workflow.tests.ps1)

## Unified quality management

[Quality CLI](../../scripts/task-quality.ps1) produces schema version 1 JSON. It reads the native adapter catalog and uses the existing Git inspection, Task Continuity, provider and benchmark boundaries. Add `-Human` for an interactive summary. Output record IDs, criterion IDs and Git paths remain case sensitive. Checks are ordered by ID, and Git change rows retain their source layer and rename endpoints. Optional evidence, measurements or scopes use `null` when unavailable. A rejected request exits with code `2` and a `BLOCKED` diagnostic. A successful read can contain individual `FAIL`, `NOT_RUN` or `BLOCKED` observations.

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

`Report` accepts optional `-TaskId` and `-ManagementRevision` for exact staged task, plan and milestone references, and `-ProgressFixture` with `-ProgressBindingsFile` for the existing Phase 4 progress projection. An existing strict claim can be read using the current `report-claim` result and checkpoint pins. Use `-ClaimCheckId` to link it to a known obligation only when the candidate and sealed criterion mapping agree. `-SoftwareReportPath` with `-SoftwareReportSha256` reads owner workload metrics. `-AgentSessionPath` with `-AgentManifestSha256` reads a preview or a pinned completed session. Completed sessions also require `-AgentSummarySha256`, and independently reviewed sessions provide `-AgentEvidenceIndexSha256` and `-AgentQualityReportSha256`.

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
`<root>/.cirnet-build-output/cirnet-testing/`. `-Build` and `-Check` report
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
- fixture and fixtureBindings for the engine's isolated fixture and existing
  execution bindings. Select --fixture explicitly for each application session.

Keep profile files in approved local storage. The read-only bridge accepts a
fixed query list and returns versioned JSON with repository, revision, mode,
record and observation time. The Task Engine reads historical records and evaluates
synthetic fixture eligibility. Development Management owns the working ledger.
Task Continuity owns checkpoint status.
The execution and quality entrypoints own provider probes and evidence
interpretation. Publication, owner acceptance, applicability, verification and
execution progress remain separate source fields. The dashboard stores only
local UI preferences and connection settings.

The historical Qt shell at commit 52c163e638578bc8f8afe03b3d7bf7e2c0d21b8c
informed the sidebar, content pane and appearance controls. The implementation
and assets in desktop were independently authored for this checkout.

### Recover pinned checkpoint references

The originals for [DEC-001](../../management/recovery/context/decisions/dec-001.md),
[DEC-003](../../management/recovery/context/decisions/dec-003.md) and
[DEC-008](../../management/recovery/context/decisions/dec-008.md) come from the
manifest-verified Git bundle. Task Continuity uses them to verify pinned
read-only references to the imported revision without the original checkout.
The checkpoint digest must match the exact original bytes or the legacy
Windows CRLF representation. Checkpoints retain their identity, revision and
seal. Recover other unavailable references from the recorded offline backup.
Original worktree Git and authorization checks still apply.

## Phase 7 pilot and governance gates

Phase 7 evaluated supervised Windows installation and recovery from a
reviewed operational package. The existing fixture and Task Engine preserve
that evidence and its authorization model. Task Continuity retains the
original task identities and seals. Technical results and owner acceptance
are distinct records.

The current GitHub repository is [CIRNET Testing](https://github.com/cirnetlab/cirnet-testing)
(ID `1449897513`). Its former repository URL identifies the same repository.
Use the name and path of the verified local checkout. Checkpoint and artifact
discovery accepts either origin and uses the original namespace. Historical
records keep their original repository IDs and references.

### Development Management authority

The CIRNETLAB owner authorized the transfer and publication on 2026-12-13.
The cutover takes effect at the first published master commit containing the
ledger plan `development-management-cutover` and this decision. Its parent
source baseline is 2006baa3957b400553af09c083ebae7a9d0c1f54. The frozen
Context import remains pinned at bbe97ecb7cd8ffd0bc24dd3128b3b34bebb862bf.
Its migration manifest pins the original Git tree and backup bundle.

Testing is the sole authority for new development-management events. This
decision supersedes the original Context write routing for those events and
preserves explicit owner authorization for each write, approved scope,
evidence, and independent acceptance. The CLI accepts normal writes only
in the canonical Testing master worktree with a committed ledger. Local
work uses the working ledger. Shared consumers read the exact published
master revision. Historical task IDs, decisions and archive entries remain
readable from the committed import. The original repository stays available
for provenance and recovery.

The ledger maps NV-003 and NV-004 to review-only plans in draft status and
preserves NV-005 as approved for its pinned measure-first scope. The legacy
specifications retain their original lifecycle, acceptance and evidence.
Review the [current Project Instructions](../../agent-chat.md) when pointing
an authorized Agent to Testing. A fresh session should resolve the exact
published revision, read the roadmap, plan and progress, and retrieve a
legacy ID and a dated archive entry.

For rollback, pause routine planning writes and preserve all Testing
revisions and authorized events. Reconcile any post-cutover changes with
the owner before reopening an authority. Revalidate pinned reads,
checkpoint and bundle recovery, and consumer configuration.

## Roadmap

Historical toolkit implementation phases

1. Clean Foundation & Context Archive.
2. Planning & Task Management.
3. Agent Execution & Progress Tracking.
4. Testing, Benchmark & Evidence.
5. Qt Dashboard.
6. Pilot & Final Migration.

6. Pilot & Final Migration.
