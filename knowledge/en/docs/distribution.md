# Bundle and upgrade

`VERSION` is the toolkit version. The Cargo checker and first release entry
in each language changelog use the same version. Product versions are separate.
Version 0.2.0 is a candidate because it changes the default skill names and adds
the local distribution format.

## Native CI and managed verification

Windows Server 2025 x64 with MSVC, Ubuntu 26.04 LTS x64 and macOS 26 ARM64 run the native checks. The workflow pins Toolchains and CLI by commit, validates the host and Rust, exercises Protocol V1 and stages the checker and Task Engine with SHA-256 checksums. Qt tests require a compatible SDK. Operational Dashboard packages remain Windows-only.

Testing discovers the selected client under LocalAppData, XDG data or Library/Application Support on macOS. Explicit client and state paths take priority. Darwin commands and descendants must remain in their assigned process group. Detached descendants are outside supervision. Use storage supporting atomic file exchange.

Only an unassigned `macos-26` job with no steps and both GitHub capacity diagnostics can retry automatically. Three total attempts include manual runs. Exhaustion reports BLOCKED and keeps CI failed. Native CI verification and production acceptance are separate decisions.

## Prepare a local bundle

Run the toolkit checker first. Use PowerShell 7, Git and an output directory you own.
Package creation uses the managed Git runner on Windows, Linux and macOS. If the
runner cannot confirm completion and output collection, packaging stops.
For a release bundle, select a reviewed revision equal to the clean checkout
HEAD. The second example creates a development bundle from a dirty checkout.
The scripts default to preview. Add `-Apply` to create the archive.

```powershell
./scripts/package.ps1 -Output $output -Revision $reviewedRevision -Apply
./scripts/package.ps1 -Output $output -AllowDirty -Apply
```

`$output` is the archive destination directory and `$reviewedRevision` is the
full 40-character Git commit ID or a local tag. Choose the command that matches your source. A
development manifest records the actual revision and dirty state. Inspect
`Archive` from the command result, extract to another directory, then set
`$bundle` to the extracted directory containing the manifest.

```powershell
./scripts/package.ps1 -Verify -Source $bundle
```

Format 1 includes file paths and SHA-256 hashes, toolkit version, Git revision
and dirty state. The payload is the baseline, license and notices, and English
skills with linked local resources. A matching checksum detects content changes.
Use a bundle from a source you trust. The manifest describes payload bytes.
ZIP timestamps and container metadata can differ between builds.

Provide the Agent with an approved toolkit checkout or an approved extracted
architecture artifact so it can read architecture on demand.
Start at [architecture policy](../policies/architecture.md); keep the source revision
and verify the needed bytes against
[`docs/architecture-sources.tsv`](../../../docs/architecture-sources.tsv). The
bundle installs guidance and leaves the architecture sources outside the
installed payload. If an approved reference is unavailable, record that limit
before making architecture decisions.

The bundle makes Repository Structure and Documentation Synchronization
available for explicit selection. The default install remains Implementation,
Debugging and Verification. If a relevant Skill is absent from Agent
discovery, read its English definition in the approved checkout under
`knowledge/en/skills/`. Keep the checkout available for the
[organization standard](../rules/repository-organization.md) and
[documentation policy](../policies/documentation.md). Package verification
and isolated installation checks establish file availability and provenance.
The Windows, Ubuntu and macOS checks verify the package manifest, payload hashes and
round trips through isolated Codex, Claude Code and Antigravity file layouts.
For evidence of actual Agent discovery, follow [setup](setup.md).

## Qualify the Windows operational package

The operational composition adds the Windows x64 Dashboard, Task Engine,
local bridge, Rules and verification entrypoints to the toolkit bundle.
Current archives use the `cirnet-devkit-` prefix and format 3. Filenames identify the profile and the first 16 hex digits of its SHA-256. Both manifests pin the full knowledge profile digest. Readers accept formats 2 and 1, including its original Backlog notice paths. The containing
manifest must cover exactly one complete notice layout. Format 2 and 3 toolkit
bundles record default Skills from the selected source profile. Use a trusted reviewed checkout and the local component
staging directory. Its components.json pins the Git revision, format, platform,
toolchain, source fingerprints, build evidence hashes and SHA-256 of each
approved runtime or notice file. Get-CirnetOperationalBuildIdentity in the
distribution module computes the current Core and Dashboard fingerprints.
Keep the component lock and build logs with the qualification evidence.

```powershell
./scripts/package.ps1 -Output $output -Revision $reviewedRevision -Components $stage -ComponentsSha256 $componentHash -Apply
./scripts/package.ps1 -Verify -Operational -Source $expanded -ManifestSha256 $manifestHash
./scripts/install.ps1 -Operational -Source $expanded -InstallRoot $isolated -ManifestSha256 $manifestHash -Apply
./scripts/verify-install.ps1 -Operational -Source $expanded -InstallRoot $isolated -ManifestSha256 $manifestHash
& "$isolated/app/Start-Dashboard.ps1" -Repository $checkout -Revision $managementRevision -ManifestSha256 $manifestHash
```

Use the manifest SHA-256 from the reviewed package result. Launch with
PowerShell 7.2+ and an approved local Git checkout. The launcher resolves the
packaged Core and Qt runtime relative to the installed application. The host
must provide Git and the Windows runtime dependencies for the native Core.
The launcher uses the [shared Dashboard settings](#dashboard-settings) and
accepts a local evidence profile. Add `-IsolatedAuthoring` only for an
originless demonstration worktree. Checkpoints and canonical records retain
their existing storage and authority. Benchmark workloads and strict pinned
claim review use the approved originating checkout when their engines or
retained evidence require its Git and verifier identities.

For an upgrade, use the same install root and the reviewed new manifest.
Keep the backup receipt printed by the installer. To reverse an authorized
upgrade, pass that receipt to restore.ps1 with -Operational, -InstallRoot
and -Apply. Use -RecoverInterrupted for a supported incomplete transaction.
Verify the restored installation against its original package manifest.

The bundle is for local qualification. Before broader distribution, review
the exact Qt and toolchain notices, runtime replacement, and corresponding
source obligations for the kit in use. [Qt LGPL guidance](https://www.qt.io/development/open-source-lgpl-obligations)

## Browse pinned technical references

Open **Rules & Skills** to browse `AGENTS.md`, `knowledge/vi/AGENTS.md`, and Markdown
under `knowledge/en/` and `knowledge/vi/` in the policies, rules, skills, and docs directories at
the pinned Git revision. The library groups nested documents and pairs
translations at matching relative paths. The Skills navigation README files
stay searchable and can be opened from Global Search.

Use **Filter documents** or the category selector to narrow the tree while
keeping the current document open. Use **Ctrl+F** to find text in that document.
Global Search can open a matching passage in its exact language. It reports
the number of indexed reference variants and whether document coverage is
complete or limited. The reader uses your last EN/VI
choice, defaults to the interface language, and labels missing translations.
Expand **Source metadata** to copy the checkout, Git document path, full
revision, and SHA-256. **Refresh** reloads from the same pinned revision.

## Task Continuity

Run `scripts/task-continuity.ps1` and its modules with PowerShell 7 from an
approved `cirnet-devkit` checkout at a reviewed revision. The installed bundle
supplies the baseline and Skills. Grant separate read access to the checkout.
Set `Repository` to the owning worktree root and use the current
`AgentFamily` (`codex` or `claude-code`). Use the original lowercase
`TaskId` for operations on an identified task.

### Shared storage and lifecycle

Select an existing local directory outside Git using **Settings → Storage →
Manage storage**, or set `CIRNET_STORAGE` before starting Dashboard, CLI or an
Agent. The resolver uses `CIRNET_STORAGE`, then
`CIRNET_LOCAL_STORAGE_ROOT`, then the saved per-user CIRNET profile. Explicit
`-CheckpointRoot` selects an existing alternate checkpoint store. Verification
can read historical evidence with `-StorageRoot`. A managed run accepts that
option only for `verification/v1` within an owned session.

CIRNETLAB identity comes from a single canonical local GitHub origin.
Discovery scans the chosen directory's immediate worktrees without contacting
GitHub. Checkpoints use `<root>/.cirnet/tasks/<repository-id>/<task-id>`.
A new task with declared related repositories uses
`<root>/.cirnet/tasks/cirnet-shared-repository/<task-id>`.
Use `-Shared` for discovery without a task ID. Resume supplies explicit
`-RelatedRoot` mappings matching the sealed worktrees and revisions. Existing
tasks in their original namespace remain available through their bound
worktree and explicit checkpoint root.

Single-repository build sessions use
`<root>/.cirnet-build-output/<repository-id>/<allocated-session>/`.
Multi-repository sessions use
`<root>/.cirnet-build-output/cirnet-shared-repository/<allocated-session>/`.
Testing and software Benchmark runs use `verification/v1` inside their
session. Keep tool caches, fixtures, logs and scratch inside the session.
An existing `cirnet-rules` checkpoint retains its namespace and seal.
Historical build output remains at its original path.
Append each source change to `.cirnet/tasks/<repository-id>/source-update-history.log`
and `.cirnet/tasks/cirnet-shared-repository/source-update-history.log`. The latter
is the organization-wide AI session history. Include UTC, task ID, repository,
changed files and verification. CLI help startup and native software benchmarks
use one warmup and 20 measured runs.

In **General**, validate the shared root and repository discovery folder
before saving. One confirmed profile configures all eligible repositories.
**Repositories** lists worktrees, health and usage and opens resolved local
folders. **Lifecycle** lists eligible data for Migrate, Archive, Restore or
Cleanup and requires a reviewed preview before confirmation.

Each tab reports the storage operation it is waiting for. The list and preview
areas show a loading indicator when no results are available yet. You can
switch tabs while storage runs. Close cancels outstanding reads and previews.
Once you confirm a lifecycle write, the dialog stays open until it reports the outcome
or times out. Refresh the affected data before retrying a timed-out write.

The same preview is available through `scripts/continuity/storage.ps1`.
Use `-Action List -Operation Migrate|Archive|Restore|Cleanup` to browse candidates
without writing storage. Pass `-Repository` and `-Area checkpoints|shared|artifacts`
to scope the list. If `nextOffset` is present, pass it back as `-Offset`.
Pass the selected `-Item` to the lifecycle operation. Migration requires
`-TargetRoot`. Restore reads the selected root's archive and can target
another root. `Configure` accepts `-DiscoveryRoot` along with `-Root`.
Preview shows resolved paths, size, dependencies and integrity. Apply repeats
the same arguments with `-ConfirmChange -ExpectedPreview <fingerprint>`.
A changed preview, existing destination, unsafe path or held build/run lock
blocks publication of the copy.

Migration and archive retain the original bytes and absolute references.
Archive requires a closed checkpoint. Migration supports a paused checkpoint
with intact seals and protects running operations. The destination is
published after staging and digest verification; root selection is a separate
confirmed operation. Recover copied checkpoints from their original worktree.
Session bindings remain in their original namespace; use the Task ID to
resume a verified copy or create a reviewed binding for the new store.
Cleanup only removes reviewed interrupted staging directories identified by
their transaction IDs. Published checkpoints, builds and historical evidence
remain available for inspection and verified copying.

Under `<CheckpointRoot>/<task-id>/`, `current.json` identifies the published
snapshot. Its `snapshots/<checkpoint-id>/` directory contains `task.md`,
`progress.md`, `state.json` and the checksum manifest `manifest.json`.

#### Dashboard settings

The Dashboard, both launchers and the Storage CLI resolve the same directory,
`<root>/.cirnet/storage-archives/cirnet-devkit/dashboard/`. Qt saves preferences in
`dashboard.ini`. Appearance and language are shared, and filters, connection
details and local tool bindings are scoped to the launch worktree. The
root-local `storage.json` holds the repository discovery preference.
The per-user `CIRNET/storage.json` in local application data only locates the
selected root. An unconfigured Dashboard uses `CIRNET_STORAGE` under local
application data and initializes it on first launch. Set a shared root before
starting a managed build. Task Continuity keeps its checkpoint defaults.

On first use, Dashboard looks for the previous worktree build INI, the
installed `data/dashboard.ini` where applicable, and native Qt preferences.
It verifies an INI before import, retains the sources, and asks which source
to use if legacy values conflict. The installed launcher's explicit
`-Settings` and the executable's `--settings` still support an isolated INI.

When a saved root changes, the configuration preview includes the Dashboard
INI transfer. After confirmation, the Dashboard flushes preferences, closes
its settings session, and reopens after the operation. The transfer verifies
SHA-256 before publishing a copy, and the original remains at the old root.
If the destination already has different settings, choose an empty
destination or review and confirm **Keep Dashboard settings at the
destination**. Close other Dashboard sessions before applying the change.

For roots selected through environment overrides, use the Storage CLI to
preview and confirm the copy before changing the environment variable.

```powershell
$storage = './scripts/continuity/storage.ps1'
$transfer = @{ Action = 'TransferDashboard'; Repository = $checkout; Root = $current; TargetRoot = $next }
$review = & $storage @transfer | ConvertFrom-Json
$review.result.plan
& $storage @transfer -ConfirmChange -ExpectedPreview $review.result.fingerprint
```

Use `-Action Dashboard` to inspect the resolved paths without creating files.
Reopen the Dashboard after access is restored if it starts with temporary
preferences. For a damaged INI, the Dashboard can back up the original and
initialize settings again after confirmation. Use a reviewed **General**
configuration save or the CLI's `Configure` preview and confirmation to
repair readable, malformed Storage JSON while keeping a backup.

### Initialize and record work

Prepare UTF-8 task and progress notes with level-two headings (`##`). Keep only
authorized, redacted task information. The required headings are:

- Task: `Original Task`, `Objectives`, `Acceptance Criteria`, `Architecture & Rules`,
  `Scope & Authorization`, `Plans & Specs`.
- Progress: `Completed Work`, `Pending Work`, `Decisions & Blockers`, `Next Action`,
  `Re-verification`.

The references JSON has `documents` and `relatedRepositories` arrays. Each
document has `kind` (`plan`, `spec`, `architecture`, or `rules`), `repository`
(`primary` for the target worktree) and a repository-relative `path`. Include the
applicable architecture, rules and any relevant durable specifications or
decisions. For a related
repo, record its `id`, full Git `revision` and approved `access` (`read` or `edit`)
and pass `-RelatedRoot` with an ID-to-worktree mapping when using the checkpoint.

List each acceptance criterion on a separate bullet or numbered line under
`## Acceptance Criteria`. A single paragraph can represent a single criterion.
The acceptance JSON is an array in the same order. Each record has a stable `id`
and a `checks` array of required build or test evidence IDs. For example:

```json
[
  {"id": "builds", "checks": ["build"]},
  {"id": "ownership-reviewed", "checks": []}
]
```

An empty `checks` array still requires an authorized review with evidence. Set
the file variables below to the prepared paths. Initialize the checkpoint before
edits. The example wraps a Rust project's authorized build:

```powershell
$manager = './scripts/task-continuity.ps1'
$task = @{ Repository = $repo; TaskId = 'toolkit-fix'; AgentFamily = 'codex' }
& $manager save @task -ConfirmScope -TaskFile $taskFile -ProgressFile $progressFile -ReferencesFile $referencesFile -AcceptanceFile $acceptanceFile
& $manager run @task -ConfirmScope -EvidenceId 'build' -Kind build -Executable cargo -Arguments @('build', '--offline', '--locked')
$recovery = & $manager resume @task -ConfirmScope
```

`run` saves state before and after a controlled edit, build, test or handoff
command. Declare relevant ignored files and dependency inputs in the worktree
with `-InputPath` and nonsecret environment inputs with `-EnvironmentName`.
The manager records hashes for declared environment values. Review undeclared
or external dependencies separately. For edits outside the wrapper, review the
changes and save with `-AcceptGitDrift -ConfirmScope`. These integrations cover
explicit tool calls.

Update progress and decisions with `save -ProgressFile -ConfirmScope` and the
reviewed `-ExpectedCheckpointId`, including before handoff. Append to the
existing completed work, pending work, decisions, blockers and re-verification
sections. The same save can replace `Next Action`. To revise earlier text in
the other sections, add `-ConfirmProgressChange` with
`-ProgressReason`. The confirmed snapshot history retains the previous notes.
For v1, also record that reason in the new Decisions & Blockers section.

### Use Superpowers with Task Continuity

Use the official plugin through the agent's native discovery and load the
skills relevant to the task. Superpowers supplies development methodology.
CIRNET Rules and Skills govern engineering, compatibility, authorization,
security and physical safety. Use the CIRNET authoring Skill with or without
the plugin. Choose detailed planning or subagents when task complexity,
availability, cost and authorization warrant them.

For a new nontrivial task, analyze scope and initialize Task Continuity
before implementation. Put requirements, decisions, ordered steps and
acceptance in `task.md` under its existing headings. Record milestones,
blockers, next action and verification in `progress.md`. Publish state and
evidence using the existing commands. Pin durable specifications and
decisions from their owning repository by revision and hash.

Superpowers 7.0.1 suggests plans and designs under `docs/superpowers/`.
Use the checkpoint for ordinary task records. If a workflow requires a
stable file, derive the smallest necessary input under the existing
`<task-id>/` directory, outside `snapshots/`. Use a stable basename that
identifies the task. Reconcile it after approved checkpoint updates and
keep the same Task ID.

The upstream `sdd-workspace PLAN_FILE` Bash helper uses Git to find the
executing worktree. It creates a per-plan directory under `.superpowers/sdd/`
and records the normalized input path in `plan-path`. Reusing the input path
in that worktree selects the same directory. Distinct inputs with the same
basename use separate directories when markers exist. Review any existing
markerless directory before running the helper because it can adopt it.
Use this local, Git-ignored workspace for the detailed `progress.md` ledger,
briefs and review packages only as required by the workflow.

Resume the existing task through bootstrap or resume and reconcile Git,
authorization, integrity and pinned references. Compare the ledger's
worktree, plan path, Git baseline and completion claims with the checkpoint,
diff and observed verification. A missing ledger leaves the checkpoint
usable. Reconcile stale or conflicting records before relying on their claims.
Report any unresolved discrepancy as an unverified milestone. Reuse
compatible Build Output with the existing Task Key and marker digest.

Reuse the current worktree when suitable. Commit, worktree creation,
subagents and cleanup require applicable authorization. Use a compatible
inline approach when the selected workflow requires an unauthorized step.
Record the limitation and retain the ledger until authorized cleanup.
Keep checkpoint state, build evidence and acceptance in their CIRNET systems.

See the [official workspace helper](https://github.com/obra/superpowers/blob/v7.0.1/skills/subagent-driven-development/scripts/sdd-workspace)
and the [user-attested Codex recovery](https://github.com/cirnetlab/cirnet-testing/blob/a4416ecdd2df1e8fe5f3dd1c430b6ec177744420/reports/task-continuity/native-codex-acceptance.md#2026-11-27-native-acceptance).
The latter covers checkpoint and build-session recovery observed in that task.
Exercise combined native Superpowers recovery separately.

### Resolve a managed toolchain environment

Use the verified `cirnetlab/cirnet-toolchains` checkout from the [Repository Registry](development-management.md#resolve-local-references). From that checkout, install the client through `Setup.ps1` or `bash ./setup.sh --auto`. Dashboard and managed verification reuse the saved client after checking its SHA-256. For a custom state root, set `CIRNET_TOOLCHAINS_ROOT` before starting Dashboard. To select a reviewed executable explicitly, set `CIRNET_TOOLCHAINS_EXE` and pin its lowercase SHA-256 with `CIRNET_TOOLCHAINS_SHA256`. Set `CIRNET_TESTING_MANAGED_TOOLS=1` to use Toolchains for independent verification. The verifier retains owner-approved checks and exact revisions, validates the selected tool binaries and entry points, and records the activated environment in provenance. In **Environments**, open **Requirements** and select **Resolve environment** for the active repository. Use **Inventory** to read installed tools independently. The status chips show counts from the current Toolchains response. Expand **Technical response** to inspect that response. Focus a panel divider and use the arrow keys to resize its panes.

In **Profiles**, choose workspace defaults or isolated paths for this checkout. Use **Rescan** to update discovery and history. Search by name, version or path. A detected runtime may still lack the project's packages. Select a tool to inspect the executable, check its version or review a reset to automatic detection. External workflows follow the repository owner's instructions.

In **Testing → Product Profiles**, select a workload and review **Advanced paths**. Add or update the check in the draft before switching checks, or discard the current edits. Drafts stay in memory by repository and revision. Validate the profile and review individual check availability. Preview the selected command before saving and associating the profile. Editing a check invalidates previous validation. Run workloads in **Testing** or **Benchmark** and inspect results in **Reports & Evidence**.

For a source Dashboard build, provision this checkout through Toolchains and run `./Start-Dashboard.ps1 -Build -ManagedTools`. The launcher uses the resolved Qt MSVC kit, CMake, Cargo, MSVC x64 and Windows SDK. The runtime receipt captures the Toolchains environment and the deployed files. Use `./Start-Dashboard.ps1 -Check` to verify the runtime and `./Start-Dashboard.ps1` to launch it. For Setup, workspace discovery or recovery of retained testing storage after an OS reset, read `docs/en/index.md` in the verified Toolchains checkout.

Set `CIRNET_TESTING_MANAGED_TOOLS=1` to resolve the exact selected Git commit for verification and benchmarks. Testing applies the resolved search paths, SDK settings and scoped tool variables. The reviewed profile still selects its compiler and commands. Testing checks that the selected executable bytes match the resolved identities. A managed run records the Toolchains lock in `provenance.resolvedToolchains`, including manifest digests, the ordered search paths and exact tool identities. Testing filters checkout-relative paths and records its effective environment hash separately. Review a new preview if the fingerprint changes.

### Reuse a task's artifact session

At the start of every new or resumed Agent session, resolve Storage and
validate the artifact owner before building, testing or benchmarking. Use the
owning worktree and every participating worktree. When a checkpoint exists,
recover its original `TaskKey`. Use the Storage CLI from the approved Testing
checkout or its absolute script path from another directory.

```powershell
$cli = Join-Path $testing 'scripts/continuity/storage.ps1'
$allocation = @{ Repository = $checkout; Purpose = 'build' }
# For a checkpointed task, set $allocation.TaskKey to its original Task Key.
# Include every additional worktree for a shared build or verification.
# $allocation.RelatedRepository = @($otherCheckout)
$reply = & $cli -Action AllocateArtifacts @allocation | ConvertFrom-Json -AsHashtable
if ($reply.status -ne 'PASS') { throw $reply.reason }
$workspace = $reply.result
foreach ($entry in $workspace.environment.GetEnumerator()) {
    [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value)
}
```

An allocation with the same owner, worktree set, purpose and Task Key reuses
its directory across processes and agent accounts. Record the returned path,
context, marker SHA-256 and build parameters in progress. On resume, pass
the recorded path with `-Session` to `ResolveArtifacts` and check its
`markerSha256` before calling `AllocateArtifacts` for that session. Verify the
toolchain, generator, profile and dependencies before reusing caches.

Apply the returned environment in the shell running direct tools. Cargo uses
the allocated target, and supported caches and temporary files use the returned
paths. Pass `$workspace.paths.cmakeBuild` explicitly to CMake `-B` and use it
for `cmake --build` and `ctest --test-dir`. Save command output under
`$workspace.paths.logs` and check each native exit code. Keep per-run output
inside the session.

Pass `-RelatedRepository` to `run-verification.ps1` for cross-repository
checks. Task Continuity's managed `run -Kind build` and `run -Kind test`
require the allocator even with `-CheckpointRoot` or `-ClaimOutputPath`.
These milestones use the checkpoint's Task Key and related worktrees.

Choose the existing Storage root before allocating. A stale or foreign session
or a conflicting parent requires a corrected selection. Review historical paths,
checkpoint references, active processes and retained inputs before asking for
separate cleanup or migration approval.

### Find and recover an unfinished task

For a short request such as “Resume unfinished task,” use the approved owning
worktree and checkpoint root. With authorized read access, run this from the
reviewed toolkit checkout:

```powershell
$manager = './scripts/task-continuity.ps1'
$scope = @{ Repository = $repo; AgentFamily = 'codex'; ConfirmScope = $true }
$recovery = & $manager bootstrap @scope -Compact
```

Use `claude-code` for Claude Code. Add `CheckpointRoot` to `$scope` for an
approved nondefault location. A relative root is relative to `Repository`.
Discovery examines direct task directories in that root. It checks the
published snapshot, owning repository and worktree, and agent family.
`discover @scope` returns IDs and selection status without task notes or a
live Git inventory. `bootstrap` selects and recovers the task in one call.
Without a session key, automatic selection requires a complete scan with
exactly one eligible task in the approved worktree and agent family. If a
worktree binding exists, it must match that task. A supplied session key
requires an exact session binding for automatic selection, even with one
candidate. For `AMBIGUOUS`, ask the operator to select from `Candidates` and
call `bootstrap @scope -TaskId <id>`. For `NONE`, verify the worktree, family
and storage location.

Each automatic scan allows up to 128 direct entries and 16 MiB of snapshot
payload. An unreadable or damaged candidate or an exceeded limit gives
`BLOCKED`. A verified explicit Task ID or exact session binding lets the
operator recover one task without scanning unrelated candidates.

For an authorized, durable session binding, add `-SessionKey <local-label>`
to the first `save` or use `bind @scope -TaskId <id> -SessionKey <local-label>`
for an existing task. Use the same nonsecret operator-approved label with
`discover` and `bootstrap`. Omit the key if the session has no reliable
label. `bind @scope -TaskId <id>` records a worktree binding for keyless
recovery. The selected binding must resolve to an open task with the same
stable task key. Resolve stale or damaged bindings with an approved Task ID
and an authorized `bind -ReplaceBinding`. If initialization saves a checkpoint
but binding publication fails, recover by Task ID and bind separately.
Bindings live under `<CheckpointRoot>/.bindings/` as local, access-controlled
data. The workflow requires the baseline and access to the approved toolkit.

Use the recovered `Task`, `Progress`, `References`, `Git.Changes` and check
summaries to read only what's needed for the next action. The Git summary
includes the worktree and the recorded and current branch and HEAD. Review
current local Rules, applicable pinned references and live reconciliation.
`-Compact` retains the original task and progress, references, acceptance
criteria and effective check results. Use ordinary `bootstrap` to inspect full
process and review evidence.
After resolving blockers and independently establishing current authorization,
repeat `bootstrap` with `-ConfirmContinuation -ExpectedCheckpointId
$recovery.CheckpointId`, using the same scope and explicit Task ID if one was
selected. Require `CanContinue` before ordinary edits. Bootstrap rechecks
implicit selection after Git and evidence checks. Changes to the candidate set,
checkpoint or binding require a fresh read. A local session label can be
reused across accounts when its authorized storage is available. The label
identifies a local binding. The agent's runtime identity and permissions still
come from the active session.

### Inspect and resume

`status` reports Git drift, pinned references and evidence. Local
`verify` exits nonzero for `FAIL`, `NOT_RUN` or `BLOCKED`.
`resume -ConfirmScope` returns the sealed notes for read-only recovery even
when verification is stale, a command was interrupted or Git has drifted.
Read `Blockers`, `Git.Changes`, `Checks` and `Acceptance` before taking action.
Reopen the pinned references and verify present implementation authorization.
Then repeat local `resume` with `-ConfirmContinuation` and require
`CanContinue` before ordinary edits. A stale observation can leave
`CanContinue` false while `CanCorrect` permits an authorized repair using
`run -Kind edit -Corrective -ConfirmScope`. Both paths require the original
worktree, reconciled Git state without unmerged paths, and current pinned
references. If a milestone was left running, confirm its process and children
stopped before using `-ConfirmStopped` with `save` or `run`. Its observation
remains `NOT_RUN`.

If the current pointer or its snapshot is damaged, use local
`resume -ConfirmScope -RecoverPrevious`. On each replacement the manager saves
the last confirmed pointer in `previous.json`. Recovery checks its manifest,
payload hashes, worktree and declared agent family. When it returns that older
snapshot, `RecoveredPrevious` is true and verification is `BLOCKED`. The owner
must reconcile the missing interval and restore the current pointer from
trusted evidence before further writes. A first save or an older store may
have no previous pointer. Snapshot directories alone cannot establish publication.

`IntegrityStatus` describes the sealed checkpoint, `Ready` describes technical
readiness, and `Status` describes overall verification, which can be incomplete
even when `Ready` is true.
`CompletionStatus` requires a recorded closure and current evidence.
`AgentFamilyMatched` compares the caller's declaration to the saved family.
The tool does not independently verify Agent runtime identity or account
authorization. Confirm both through the authorized session.

### Inspect local checkpoint storage

Run `& $manager storage @task` to inspect one task on its original worktree.
The command uses the task lock and checks the published pointers. It reports
snapshot counts and logical bytes, including a separate count of directories
missing required payload files. A busy task needs to finish its current
operation before storage can be inspected. Use the normal integrity and
resume checks to validate a snapshot.

For a quiescent task, an owner-approved archive can preserve a copy of the
whole task directory, the current and previous pointers, and any separate
verification or artifact evidence referenced by the task. Keep the original
store in place. Pin the copy with a SHA-256 inventory and try normal and
previous read-only recovery against an isolated copy. Each changed save can
add another snapshot. Storage inspection leaves the history in place.

### Review and close

For an authorized human review, prepare `$reviewFile` as a JSON object with
`criteria` and `completedWork`. Each criterion entry has `id`, `status` and
`evidence`. The completed work entry has `status` and `evidence`, or use
`null` when that review is unchanged. For `PASS` or `FAIL`, include at least
one approved evidence record of the form `{"path":"relative/artifact.txt",
"sha256":"<reviewed SHA-256>"}`. Use a regular worktree file outside the
checkpoint store. An evidence file is separate from the review request.
The manager rechecks the file's hash for identity and freshness, and records
review provenance separately from agent notes and observed process exits.
The authorized reviewer assesses what the file proves.

Changes to source, references or linked results invalidate the corresponding
review. Changes to the completed work section invalidate its review. Close
only after completed work and every criterion have current evidence:

```powershell
& $manager review @task -ConfirmScope -ConfirmHumanReview -ExpectedCheckpointId $checkpointId -ReviewFile $reviewFile
& $manager close @task -ConfirmScope -ConfirmAcceptance
```

Version 1 and 2 checkpoints remain readable. Before closing an open version 1 task,
use `save -ConfirmScope -AcceptanceFile` to map its original criteria and
retain its required checks. This writes a new snapshot, keeping the original
task and snapshots. Writes to open v2 checkpoints adopt v3. Legacy review
statements and v1/v2 closures remain historical evidence and require separate
re-verification before any completion claim.
An ambiguous legacy acceptance section remains readable. Get an owner approved
criterion breakdown before attempting to upgrade or claim acceptance.

### Export and read a handoff

Confirm the recipient's authorization. Review the task and progress sections
and relative document references for secrets, session data and source excerpts.
Use `export -ConfirmScope -ConfirmExport -OutputFile <new-file>` outside the
entire checkpoint directory. The v2 package includes approved context, repository
fingerprints and evidence summaries. It omits source files, raw commands, logs,
local Git paths and changed file names. Filtering rejects recognized sensitive
content. The operator must check the remaining free text.

The same agent family can use `verify -HandoffFile` with the expected
`-AgentFamily` and `-ExpectedSha256` obtained from export through a trusted
channel. For reading context explicitly, use `resume -HandoffFile` with those
options and `-ConfirmScope`. A portable read can report `IntegrityStatus: PASS`
while live verification stays `NOT_RUN`. Live Git, authorization, references
and evidence freshness require the original worktree and its local checkpoint.
For native interruption recovery and handoffs between authorized accounts in
both families, see the [acceptance criteria](task-continuity.md#11-verification--acceptance-criteria).

## Verification evidence

Use the owner's instructions and the approved worktree to identify required
checks. Inspect dependencies, side effects, command identity, working directory
and output allocation before execution. The following tools run from an
approved `cirnet-devkit` checkout and produce local summaries. Owner commands
still run through their own workflow or the existing Task Continuity runner.

Controlled measurement on Windows and Ubuntu supervises the launched
process and its descendants. The execution timeout and output collection
are bounded. Timeout, cancellation or unconfirmed cleanup results in an
interrupted observation. If containment cannot start, the result is
`BLOCKED`. A claim still requires its original verifier output and reviewed
evidence.

### Preview owner checks

```powershell
node scripts/preview-owner-checks.mjs --root $approvedRoot --manifest package.json --select npm:test
```

Pass the absolute owner root and exact relative manifest paths. Supported inputs
are npm scripts in `package.json`, explicit Cargo targets with a literal `name`
in a `Cargo.toml` that uses single-line strings, visible configure, build, test,
package and workflow presets in `CMakePresets.json`, and an owner-nominated
script via `--rtl scripts/check-rtl.ps1`. The preview records source hashes,
candidate IDs, selection and potential effects. It leaves execution `NOT_RUN`,
prerequisites `NOT_CHECKED` and authorization `NOT_GRANTED_BY_PREVIEW`. Review
lifecycle hooks, includes, inherited settings, workflow steps, dependencies and
actual effects with the owner. Use the owner guide to discover implicit Cargo
targets, targets in manifests with multiline strings and workflows outside the
supported formats. Choose tests because they cover changed requirements or
dependencies.

#### From selection to a reviewed claim

1. Record the owner worktree revision, nominated relative source path and
   SHA-256, selected candidate ID, and criterion it covers. Open the owner
   guide and resolve the exact executable, arguments, working directory, and
   input pins. Use the guide directly if preview cannot describe the check.
2. Verify tools, pinned dependencies, fixtures and services. Review lifecycle
   hooks, subprocesses, network and data access, and writes, including where
   logs and artifacts will go. Obtain owner authorization for that exact
   scope before starting the command. Recheck scope when the command or pins
   change.
3. Run via the approved owner workflow or CI. Use the existing Task
   Continuity `run` for a compatible direct command when authorized. Record the
   command or CI job identity, revision, inputs, outer exit and timeout. Use
   the owner's harness for actual stage exits, assertion counts and coverage.
4. Keep raw output in the owner-allocated location. When available and approved
   for the reviewer, record a bounded, redacted reference such as a CI job and
   relative artifact name. Review the owner-produced stage observations against
   that source. Provide only the permitted structured records at relative
   worktree paths to the strict claim verifier below, with their approved pins.
5. Report the scope exercised, the outer process outcome and the strict claim
   status separately. Use `NOT_RUN` for a check that was never run and `BLOCKED`
   for missing prerequisites, authority or required trustworthy evidence.
   Request authorized review of current criterion evidence before closing a
   Task Continuity task.

Use these examples to find the guide within each approved owner checkout.

| Owner | Nomination and owner verification guide |
| --- | --- |
| `cirnet-interface` | In `package.json`, select `npm:test`, `npm:check:boundaries`, or `npm:test:e2e:platform` as required. `docs/en/contributing/verification.md` specifies the CI Node version, reviewed SDK and Remote OpenAPI, and the pinned Chromium lane. Browser verification against the installed native product requires its own pinned host and fixtures. |
| `cirnet-remote` | `Cargo.toml` exposes explicit targets such as `cargo:test:cli` and `cargo:test:db_readonly`. Use `docs/en/contributing/rust-verification.md` for the exact Cargo invocation, pinned toolchain and Contracts, owned external output paths and isolated fixtures. Use that guide for implicit targets and ignored tests as well. |
| `cirnet-nhspice` (target owner) | Apply [Lab-First §7.2](../../../docs/tai-lieu-kien-tuc-he-thong/cirnet-architecture-lab-first-en.md#72-nhspice-migration-compatibility-and-retirement-gates). Select actual build/test commands from the approved NHSPICE checkout's manifests, CI and guides; verify ngspice/XSPICE, licensing, worker/protocol pins, parity, Stop and rollback. If required entrypoints or fixtures are missing, report `BLOCKED`/`NOT_RUN`; never reuse old results as NHSPICE evidence. |
| `cirnet-simulator` (transition/historical) | `CMakeLists.txt` without `CMakePresets.json` is outside preview coverage. Select the C++ worker workflow in `docs/en/contributing/verification.md` and review the matching MSVC tools, allocated output and installed artifact checks there. |
| `cirnet-embedded-hardware` | `scripts/check_rtl.py` uses an extension outside preview coverage. The isolated RTL section in `docs/en/verification.md` defines the required toolchain and inputs and requires both `LAB_FIRST_RTL_PASS` and `PERMIT_MATRIX_RTL_PASS` from simulation. |

UI interaction, performance, exact selected-chain E2E and physical/HIL
results each require their own owner workflow and evidence.

### Assess required stages

Use PowerShell 7.2 or later with an independently pinned expectation and an
owner observation document.
Paths must be relative to the named Git worktree. Both JSON files use schema
version 1. The expectation declares the reviewed revision, relevant input
hashes and required or optional stages with assertion floors. Example shapes
with placeholder hashes follow.

```json
{
  "schemaVersion": 1,
  "revision": "<Git HEAD>",
  "inputs": {"tests/example.test.mjs": "<reviewed SHA-256>"},
  "stages": [{"id": "unit", "required": true, "minAssertions": 2}]
}
```

```json
{
  "schemaVersion": 1,
  "expectationSha256": "<expectation SHA-256>",
  "stages": [
    {"id": "unit", "status": "PASS", "exitCode": 0, "assertions": 2, "failedAssertions": 0, "reason": ""}
  ]
}
```

```powershell
./scripts/verify-claim.ps1 -Repository $approvedRoot `
    -ExpectationPath $plan -ExpectationSha256 $planPin `
    -ObservationPath $observation -ObservationSha256 $observationPin
```

The default `record-consistency` mode checks both pins, current HEAD, declared
input bytes, unique stages, submitted exit codes and assertion counts. Its
`PASS` reports consistency of those records. `executionVerified` is false in
this mode. Both modes emit JSON and exit 0 for `PASS`, 1 for `FAIL`, 2 for
`NOT_RUN` and 3 for `BLOCKED`.
An absent or skipped mandatory stage leaves the claim `NOT_RUN` unless a
required failure or blocker takes precedence. Optional outcomes remain in the
summary. For `BLOCKED`, `NOT_RUN` or `SKIPPED` stage observations, use a null
exit, zero assertion counts and a reason code such as `tool-unavailable`,
`authorization-required`, `owner-policy`, `timeout`, or `not-executed`.

#### Verify reviewed execution

After the owner run, an independent reviewer traces each stage to a finished
Task Continuity build or test for the approved command, worktree, input set
and revision. The reviewer checks the owner output for the actual stage exit
and coverage, including child exits when a wrapper is involved. Keep raw
output in the owner's approved location. Use a distinct bounded, redacted
JSON artifact per reviewed stage at an approved relative worktree path.
It has `schemaVersion: 1`, `stageId`, `exitCode`, `assertions` and
`failedAssertions` fields populated from the owner observation.

The reviewed JSON ties those artifact pins to the two claim records and the
current checkpoint. The reviewer can read the canonical `Seal` from
`Read-ContinuityCheckpoint` in `scripts/continuity/Checkpoint.psm1`.
Use the exact owner check ID for each stage.

```json
{
  "schemaVersion": 1,
  "expectationSha256": "<expectation SHA-256>",
  "observationSha256": "<observation SHA-256>",
  "taskId": "owner-checks",
  "checkpointSeal": "<current reviewed checkpoint seal>",
  "stages": [
    {"id": "unit", "checkId": "owner-unit", "artifactPath": "target/owner-unit.json", "artifactSha256": "<artifact SHA-256>"}
  ]
}
```

```powershell
./scripts/verify-claim.ps1 -Repository $approvedRoot `
    -ExpectationPath $plan -ExpectationSha256 $planPin `
    -ObservationPath $observation -ObservationSha256 $observationPin `
    -Strict -TrustedReviewPath $review -TrustedReviewSha256 $reviewPin
```

Obtain the review pin through the independent reviewer or a trusted owner
execution boundary. The verifier checks the pin, checkpoint seal, current
worktree, finished measurements, input coverage and structured stage values.
A digest establishes byte identity. The independent review establishes
producer provenance, correct check-to-stage linkage and assertion meaning.
When a wrapper exits zero and its reviewed child record reports failure,
the claim reports `FAIL` with both exits. Missing or inconsistent proof
blocks the affected completed stage. Required skips and missing stages
retain their coverage status. A strict `PASS` sets `executionVerified`
to true for the declared required scope. Review that evidence against the
original criteria before closing a task.

For related references, include an optional `relatedRoots` object in the
independently pinned review. Map exactly the declared repository IDs to their
canonical local Git worktree roots. After confirming current read access,
add `-ConfirmRelatedRead` to the verifier arguments. The verifier reconciles
each selected HEAD and document digest through Task Continuity. The review
maps read scope for source or contract checks.

### Report the measured claim

Run `verify-claim.ps1` as a direct Task Continuity build or test check with
`pwsh -NoProfile -NonInteractive -File <absolute-verifier-path>` and the named
verifier parameters. Supply an absolute `-Repository`. Pin the expectation,
observation, their declared inputs and any trusted review in the check's
`-InputPath`. Pin the verifier itself there for a script in the worktree, or as
a reference document in the reviewed toolkit checkout. For a strict run,
keep the reviewed source checkpoint in its owner task and measure the verifier
in a separate reporting task. Publishing the reporting check then leaves the
source checkpoint seal available to the verifier.

Opt in with `-ClaimOutputPath $resultRelativePath` on `task-continuity.ps1 run`.
Choose a new file in an existing owner-approved ignored directory in the
worktree, outside task storage. The runner reads up to 1 MiB of complete
verifier stdout within the process timeout. It admits the verifier's JSON
shape, screens for credentials, writes the exact bytes once and stores their
digest in the process observation. Capture uses a minimal OS environment
and keeps stderr out of the result. The owner controls access and retention.
The checkpoint holds the digest. Keep that checkpoint in the trusted owner
workflow and obtain the reviewed result pin independently.

```powershell
./scripts/report-claim.ps1 -Repository $approvedRoot -TaskId $reportingTask `
    -EvidenceId $verifierCheck -ExpectedCheckpointId $reportedCheckpoint `
    -ResultPath $resultRelativePath -ResultSha256 $reviewedResultPin
```

Supply the same approved `-RelatedRoot` mappings for related references in
the reporting or strict source checkpoint. For the source checkpoint the
mappings must match the pinned review and the measured verifier must include
`-ConfirmRelatedRead`.

The read-only report exposes `process.recordedStatus`, `process.effectiveStatus`
and `process.exitCode` alongside `claim.status`, `claim.stages` and the current
Task Continuity `task.acceptanceReady` and `task.completionStatus`. A validated
pair preserves this mapping.

| Process exit | Recorded process status | Claim status |
| --- | --- | --- |
| 0 | `PASS` | `PASS` in the declared mode and scope |
| 1 | `FAIL` | `FAIL` |
| 2 | `FAIL` | `NOT_RUN` |
| 3 | `FAIL` | `BLOCKED` |

`SKIPPED` remains a stage status. A missing or skipped required stage prevents
a claim `PASS`. A validated report uses the claim's exit code.
`reportStatus: BLOCKED` with a null claim and exit 3 indicates an unavailable,
stale or disagreeing pair. Treat `claim.mode: record-consistency` as the
record-format assessment. Use the independent review and Task Continuity close
gate for overall acceptance.
Reports mark a bound result with `outputOrigin: captured-stdout`. Earlier
runs that lack the observed digest require a fresh opt-in run to establish
output origin. Owner assertion meaning and reviewer authority still come
from independent review.

### Bound correction

Use `assessCorrection` from `scripts/verification/retry-policy.mjs` with an
approved failure cluster, ordered observed attempts and a proposed action.
Each attempt records `id`, `clusterId`, `kind` (`check` or `repair`),
`identity` (a SHA-256 of command, tool, working directory and applicable
inputs), `launched`, `status`, `exitCode` and the hypothesis for a repair.
Set the request's `kind` to `repair` or `retry` and provide the current
`checkDigest`, `approved`, `safe` and `progress` decisions, plus a repair
`hypothesis` or a documented `transientReason` for an unchanged retry.

The advisory allows up to two launched repairs per cluster and one unchanged
retry for a documented transient reason. Stop on missing evidence, uncertain
scope or safety, exhausted budget or lack of progress. Record the reason and
preserve the failed observation. Use distinct attempt identifiers. The policy
module returns a decision and counts without launching commands or granting
authority.

For a correction workflow that spans sessions, use
`readCorrectionHistory({ repository, taskId, clusterId, agentFamily,
confirmScope: true })` and `assessCheckpointCorrection` in the same module.
Use the original local Task Continuity store and reserve consecutive
evidence IDs `<cluster>-a001`, `<cluster>-a002`, and onward. Use a new ID
for each observed check or edit. For a controlled edit, include
`- cirnet-correction <evidence-id> <digest>` under **Decisions & Blockers**
in the confirmed progress update with the edit. Compute the digest using
`correctionHypothesisDigest(hypothesis)`.

An independent owner or reviewer confirms and retains the returned
`anchor` outside the editable checkpoint store, and reviews the current
`checkpointId` as `expectedCheckpointId`. Refresh the retained anchor
after each observed attempt, before further advice or a session handoff.
Give `assessCheckpointCorrection` the same read options, the retained
anchor, the reviewed checkpoint ID, and the request. Set `request.checkDigest`
to the reviewed failing check identity and explicitly confirm
`timeAvailable`, `resourcesAvailable`, and `prerequisitesUnchanged`.
The policy reconciles current and previous snapshots with the retained
history, check definition and live fingerprints. A launched interrupted edit
counts toward the repair budget. The limit of one unchanged retry applies
to the reviewed cluster, including after an input-changing repair.
Guidance stops while a process may still be running. Two sessions can
receive advice against the same checkpoint. For separately authorized
dispatch, pass the reviewed `-ExpectedCheckpointId` to Task Continuity.
The per-task lock and expected-ID check admit at most one competing
dispatch against that checkpoint. Keep using the original independently
reviewed cluster and history when reconciling the losing request.

## Update and restore

Keep the previous reviewed bundle and the receipt returned by apply.
Use the same install command for a new reviewed bundle, preview its destinations,
then apply and verify. Repeating an identical bundle and selection is a no-op.
Install ownership covers managed files. A selection change leaves previously
installed skills in place. An obsolete linked file within an updated skill stays
on disk and is reported for review. Review ownership before manually retiring legacy
`implementation`, `debugging` and `verification` to avoid duplicate workflows.

Use the reported `Backup receipt` path as `$receipt` and match the original agent,
home and Codex home choices. Preview restore before apply.

```powershell
./scripts/restore.ps1 -Backup $receipt -Agent $agent
./scripts/restore.ps1 -Backup $receipt -Agent $agent -Apply
```

A receipt records pre/post bytes by hash for the affected files. Restore checks
the current post-install state before restoring. If a user edited a destination
after apply, review the conflict and recover from the backup manually. Updates and
restores operate across multiple files. A failing write reports any rollback
problem so you can inspect the named files. Receipts and empty directories may
remain after a successful restore.

If installation or restore was interrupted, use the same receipt and original
agent, home and Codex home. Preview recovery, then apply it.

```powershell
./scripts/restore.ps1 -Backup $receipt -Agent $agent -RecoverInterrupted
./scripts/restore.ps1 -Backup $receipt -Agent $agent -RecoverInterrupted -Apply
```

Recovery verifies the receipt and saved bytes, classifies each destination
against its recorded before and after hashes, and restores the pre-install
state. Unexpected destination or transaction artifact bytes stop recovery for
review. Keep the receipt, pending markers and captured files named in the error
so the affected bytes can be inspected. On Linux, the destination and backup
filesystems must support atomic no-replace renames. Replacing an existing
destination also requires atomic exchange. Repeating recovery on the restored
state makes no changes. A pending transaction can block a second
home that shares the same destination. Keep the receipt and resolve that
transaction before applying another one. A single bounded lock serializes
install, restore and recovery applies inside the local runtime namespace,
even across disjoint homes. Set `-LockTimeoutSeconds` to change the default
10-second lock wait. Recovery requires an integrity-checked format 2 receipt.
Ordinary restore still accepts format 1 receipts when all destinations match
the recorded post-install state. Refer a mixed legacy receipt to the owner.

Read the [changelog](../../../CHANGELOG.md) for changes and [setup](setup.md) for Agent
destinations. Select a stable reviewed revision for regular use and retain a
tested previous bundle for recovery.
