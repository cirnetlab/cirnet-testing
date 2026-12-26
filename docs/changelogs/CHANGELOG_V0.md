# CIRNET DevKit version 0 changelog

## Unreleased

### Changed

- Testing owns Product Profile drafts and validation. Environments publishes tool observations and receives readiness updates.
- Inspect project guidance and pinned module dependencies during packaging. Check links in module documentation and third-party provenance.
- Capture Git index and untracked entries together while preserving checkpoint fingerprints.

- Separate planning, verification and presentation modules while retaining the command entry points and Protocol V1.
- Discover local guidance under the configured knowledge roots. Bundle format 3 records the profile ID and SHA-256. Earlier formats remain readable.

- Separate requirements, Toolchains inventory and checkout-specific overrides in Environments. Edit Product Profiles in Testing. Existing workspace paths remain the default.
- Select a pinned workflow and discover inactive hook identities using the Workspace query. Product documentation supports one language. DevKit still checks EN/VI parity.
- Share the documentation checker module graph between Cargo and direct Rust verification.

- Discover Dashboard knowledge categories from revision-pinned profiles. Package default Skills from the profile and retain format 1 readers.
- Keep same-name storage archives distinct across repository namespaces, recover prior Dashboard settings and include production Dashboard inputs in build fingerprints.
- Rename the repository identity from `cirnet-testing` to `cirnet-devkit`, reusing existing Storage namespaces and reading historical archives without creating parallel data.
- Consolidate the Rust core into cohesive `core/knowledge`, `core/management` and `core/shared` modules behind one package and one `cirnet-task` entry point.
- Adopt the Node.js changelog model: the root `CHANGELOG.md` indexes `docs/changelogs/CHANGELOG_V<major>.md` directly.

- Rename the Rust packages and native Task Engine source directory. Share executable and package entry-point definitions for product adapters, and remove Graphify and SolidCraft from current tool discovery.

- Add native Windows x64, Ubuntu 26.04 x64 and macOS 26 ARM64 checks with pinned Toolchains and CLI, verified release files and bounded runner allocation retries. Support Darwin process groups, atomic exchange and platform-specific client paths.

- Build and package the Dashboard through the resolved Qt MSVC, CMake and Rust environment and retain its executable identities in the runtime receipt.

### Fixed

- Retire the synthetic Context management and execution runtime. Current planning reads the Development Management ledger; native historical reads and independent quality checks remain available.

- Read historical Dashboard records and checkpoint references from the sealed Context commit after removal of the working-tree copies.
- Reuse complete Rules search results without a second catalog request. Remove the unused Python Context reader and its tests.

- Reuse the verified Toolchains client selection in the Dashboard and independent verifier, check tool entry-point hashes, and record scoped managed execution in verification provenance.

- Resolve managed verification environments from the selected commit and validate reviewed executable identities before execution.

### Added

- Show resolved Toolchains environments in Dashboard and record the Toolchains lock in opt-in verification provenance.

### Changed

- Share a searchable local revision picker across Dashboard configuration.
  Validate exact repository pins before saving and keep HEAD tracking explicit.

- Discover and reconcile local repositories at startup and on refresh. Show
  Git state and verification bindings in a list and detail workspace with
  explicit activation of the shared verification context.

- Open a blocked verification workload from Dashboard after scoped discovery.
  Distinguish checkpoint scope limits from partial reads and keep verified
  plans out of Needs Attention unless they have actionable issues.

- Discover prerequisites across validated Dashboard repositories, clarify
  verification coverage and stale criteria, and require a distinct benchmark
  baseline revision. Show owner acceptance when the scoped report records it.

- Correct Development Overview evidence applicability and owner acceptance.
  Show segmented progress, scoped source coverage, grouped workload warnings,
  and reproducible benchmark regressions separately from slower readings.

- Refine Development Overview with source timestamps and scope, separate
  criterion evidence states, compatible benchmark comparisons, expandable
  attention rows, and links to verification workspaces and reports.

- Unify Development Overview with outline-icon navigation and status cards.
  Project prioritized working issues from validated repository revisions and
  applicable plan evidence. Open historical tasks and committed reports from
  History, and retain monitoring in Reports & Evidence.
- Prioritize Dashboard content, share compatible read requests, and bound
  background work and conflicting writes. Batch committed catalog and document
  reads, and refresh views without discarding their current observations.
- Give the retry-policy regression a disposable managed Storage root.

- Require an owned Storage artifact session for managed builds, checks and
  benchmarks. Publish shared tool paths from the allocator, reuse checkpoint
  Task Keys, and exercise allocation and entrypoint rejection in CI.

- Share Dashboard column resizing from headers and table bodies, with
  content fitting and width reset. Reduce table updates and retain visible
  data during refresh.

- Show task-specific loading states in Storage Management and keep unrelated
  controls responsive while storage commands run.

- Use a consistent Dashboard color picker for accent, background and text
  colors, with a color plane, hue slider, suggested colors and a HEX field.
  The shared dialog opens with focus on the color plane. Apply updates the
  Dashboard and saves the selected color.

- Define owner-approved canonical contract retirement for internal prerelease development in the compatibility guide and existing Skills.

- Align FPGA integration guidance with DEC-007 (NHSPICE, Lab and authorized MCP); retain FPGA technical requirements and historical evidence. Clarify distinct Project ownership/local Project Manager lifecycle, registered CAD documents in Format 1.1, legacy assets and simulation transition routing. Update bilingual source provenance and hashes without changing the four approved Ecosystem/Lab-First documents.

- Align architecture verification provenance and owner-check selection with DEC-007: NHSPICE is the target simulation owner, while the historical Simulator worker, fixtures and evidence remain available for transition and rollback. Keep toolkit and product verification separate.

- Document canonical architecture ownership and the English-only changelog policy.
- Verify major-version changelog structure and stale Remote architecture references offline.
- Approve the repository organization standard and route consequential changes
  to the applicable structure, documentation and verification workflows.
- Provide product documentation defaults and improve fresh-session Skill discovery.
- Qualify repository initialization with an explicitly selected behavioral scenario.
- Correct the external ChatGPT Project Work Prompt authoring reference.

## v0.2.0 — Candidate

### Changed

- Resolve local continuity and verification storage from the canonical repository identity.
- Retire internal Work Prompt authoring and run Candidate engineering scenarios directly. Work Prompt authoring now uses the ChatGPT Project’s `SKILL-en.md`.
- Add [owner-check preview, pinned stage evidence and bounded correction](../../knowledge/en/docs/distribution.md#verification-evidence)
  for the existing verification workflow.

- Add the [proposed repository and module organization standard](../../knowledge/en/rules/repository-organization.md)
  and reference it from the existing repository structure Skill.

- Add an [engineering workspace UI Rule](../../knowledge/en/rules/engineering-workspace-ui.md)
  and [opt-in Skill](../../knowledge/en/skills/cirnet-engineering-workspace-ui/SKILL.md) for
  artifact-centered editors and workbenches.

- Add three opt-in Skills for Task Continuity, Plan/Spec authoring and Single
  Candidate evaluation. Document how to install them alongside the defaults.

- Use one current Candidate session and one catalog for JavaScript, TypeScript,
  Python, Rust and SystemVerilog. Seal role evidence for independent quality
  review and keep previous A/B tooling at its recorded revisions.

- Center the toolkit on scoped Work Prompts, Lab-First ownership and verified
  code changes. Freeze checkpoint and large A/B tooling for manual use.
  Keep role diagnostics and retire benchmark performance scoring.

- Preserve safe verification stage protocols in filtered output; accept historical
  marker lines with numeric child statuses and reject error/signal false PASS.
  Cover both newline formats and keep old grading evidence immutable.

- Recover supplied original tasks inside authoring requests before declaring a
  missing goal; retain failed frozen candidates as separate benchmark evidence.
- Preserve explicit handoff operations and per-role context reuse. Prefer bounded
  structural inspection and retain privacy limits in blocked handoffs.
- Separate repaired candidate identities from historical B2 evidence. Extend
  escaped-value audit coverage and tie native acceptance to reviewed evidence.
- Add the opt-in Work Prompt authoring Skill and a bilingual template for
  handing scoped tasks to another agent.
- Add Lab-First architecture selection, repository ownership routing and an
  evidence gate for parallel development. Verify pinned EN/VI snapshots and
  routing with the existing offline checker and CI.
- Search for the owning document before creating Markdown. Review additions
  and fail unprotected confirmed duplicates through `check-docs` and the
  CI Git diff bridge.
- Clarify export authorization and safe source inspection for E01.
- Fix RTL subprocess scratch paths and standard I/O in MXC. Record actual
  compile and simulation exits and explicit physical status for E08.
- Support isolated native Codex authentication and portable tool paths. Add
  focused harness checks and consolidate [E01–E08 acceptance](https://github.com/cirnetlab/cirnet-testing/blob/a4416ecdd2df1e8fe5f3dd1c430b6ec177744420/en/docs/e01-e08-followup.md).
- Integrate four engineering behavior principles into the baseline and existing
  skills. Include on-demand Before/After examples and a synthetic Codex
  evaluation suite with offline harness checks.
- Shorten the standalone baseline and load skill bodies and references by task.
- Add 12 namespaced skills for implementation, review, compatibility and maintenance.
- Rename `implementation`, `debugging` and `verification` to their `cirnet-` names.
- Add local bundle packaging, managed installation, verification and backup restore.
- Discover skills dynamically in the Rust checker and validate portable resources,
  translation freshness and toolkit version agreement. Add toolkit CI.

Existing installations need a reviewed migration because the default skill directory
names have changed. See [distribution and upgrade](../../knowledge/en/docs/distribution.md).

## v0.1.0 — Historical baseline

### Added

- The repository provided a bilingual baseline, three portable skills and a local documentation checker. The checker and tests moved from Python to Rust.

**Historical sources**

- [Earlier English candidate history](https://github.com/cirnetlab/cirnet-rules/blob/49e54ad0c392bfe01fb5a2c8a0aa6f1505c020ef/en/docs/changelog.md)
- [Earlier translation](https://github.com/cirnetlab/cirnet-rules/blob/49e54ad0c392bfe01fb5a2c8a0aa6f1505c020ef/vi/docs/changelog.md)
