# Bilingual documentation policy

English under `knowledge/en/` is canonical. The same relative path under `knowledge/vi/` is the
Vietnamese human translation. Agents read English by default; Vietnamese does not
add requirements or override English. Translation work necessarily reads both.

## Documentation ownership

Keep engineering policy and canonical architecture snapshots in CIRNET Rules.
Use the [architecture routing table](../references/architecture-routing.md)
to find each product owner. Keep current implementation, operations and
release history with the owning repository. Organization and website indexes
link to those sources. Record the source revision, digest and purpose when
offline use or compatibility requires a retained copy.

Use [Task Continuity](../docs/distribution.md#task-continuity) for ordinary
execution plans, task-specific specs, progress and acceptance. Keep a derived
workflow input outside sealed snapshots when a selected tool needs a file. Keep independently useful
design specifications and existing durable plans with their owners and
pin them from the checkpoint. The owned artifact session holds build and
test outputs.

## Product repository defaults

Use these defaults when an implementing product repository has no approved
local convention. Preserve established owner exceptions and sound layouts.

| Location | Responsibility |
| --- | --- |
| Root `README.md` | State purpose, available capabilities, prerequisites, essential usage and documentation navigation. |
| Root `AGENTS.md` | Record ownership, local constraints, build and test commands and links to applicable shared guidance. |
| `LICENSE` | Retain the owner's licensing decision. |
| `docs/en/` and `docs/vi/` | Keep paired canonical product guidance where bilingual documentation applies. Keep durable architecture and design decisions with their owner. |
| `CHANGELOG.md` and `docs/changelogs/` | Use root navigation and the shared English major-version history. |
| Native source, tests and manifests | Place these with the build and test entrypoints for the selected language. |
| Task and verification records | Use Task Continuity for execution plans and progress, allocated output for build and test logs, and retained evidence where independently useful. |

Choose only paths justified by maturity, licensing and approved scope. A
placeholder can remain minimal. Search existing documents before adding a
design, plan, spec or report and reuse its canonical owner or task record
when it meets the same purpose.

## Documentation lifecycle

1. **Search before creating.** Identify the purpose and owner. Search within
   the authorized repository by filename, title, heading, topic, issue ID and
   relevant text. Trace incoming links and indexes to the owner. Distinguish
   current guides, plans, specs, changelogs, verification, dated evidence,
   examples and fixtures.
2. **Update the canonical document.** Reuse the document that serves the same
   purpose and link to it from other pages. For fixes, record current behavior,
   reproduction steps, observed results and limits in the existing guide or
   report. Link dated evidence and preserve its original results. Create a file
   only for a distinct purpose, audience or feature, a repository requirement,
   or an independent evidence record. Report the reason and incoming link.
3. **Propose consolidation.** Name the candidates, overlap and unique material.
   Explain which source should own the topic. Preserve requirements, decisions,
   examples, commands, parameters, versions, compatibility, schemas,
   measurements, test results, safety limits and provenance. Keep plans and
   specs with distinct purposes, dated evidence, compatibility versions, EN/VI
   pairs, fixtures, templates and other protected material. Update links and
   indexes and keep history accessible. Merge within the task's write scope
   when the contents can be preserved. Review similarity warnings against each
   document's purpose.
4. **Verify.** Review affected guides, API examples and plan/spec progress.
   Update English from observed results, then update the Vietnamese counterpart
   in the same change. Compare meaning, especially negation, permissions,
   unavailable capabilities, paths, numbers and
   PASS/FAIL/NOT_RUN/BLOCKED. Keep code identifiers and commands exact and refresh
   source hashes after review. Mirror any baseline edit at the root. Run the
   [local documentation check](../hooks/README.md), with `--new-file PATH` for
   each added Markdown file it supports, and `git diff --check`. If a suitable
   checker is unavailable, manually review the affected paths for purpose,
   duplicates, links, fragments and translation freshness as applicable.
   Resolve errors, review warnings and report changed paths, decisions, unchecked
   items and limits.

Write from purpose through inputs, steps, verification and limits as needed.
Use links where another document owns the detail. Cut repeated prose while
keeping commands, acceptance criteria, edge cases and safety constraints.

If a build changes no documented meaning, record that assessment and the actual
test result in the task report; do not manufacture edits merely to touch two files.
A translation-only typo may change just Vietnamese when English meaning remains
correct. Review the pair and retain its matching English source hash.

Missing required English/Vietnamese content is unfinished work. If access or scope
prevents synchronization, label the affected step BLOCKED, identify the missing
counterpart and continue independent authorized work. A passing build cannot
substitute for required documentation updates.

## Links and changelogs

- **Local-First.** Read source and guidance from the approved local checkout.
  Report a missing checkout, file, Git object or incompatible revision.
- **Relative-Path-First.** Use relative Markdown links within a repository.
  Use repository-relative paths for source selectors and guidance outside a
  packaged Skill. Check spelling, case and heading fragments.
- **Registry-Based Resolution.** Identify another repository by its canonical
  identity and the file's repository-relative path. Select and verify its
  checkout in the [Repository Registry](../docs/development-management.md#resolve-local-references).
  Resolve checkpoints, logs, reports, evidence and build outputs with
  [CIRNET Storage](../docs/distribution.md#reuse-a-tasks-artifact-session).
- **Revision-Pinned Evidence.** Preserve the exact commit SHA, original path,
  provenance and any recorded digest. Read the object locally with Git
  transports disabled. A missing pin remains unavailable until the authorized
  checkout or verified artifact can supply it.
- **GitHub-Minimal.** Keep public documentation and release links, upstream
  identities, license citations, dependency pins, CI/CD references and
  historical permalinks where they serve those purposes. For development,
  resolve a historical permalink using its recorded owner, commit and path.

Maintain one English changelog per major version under `docs/changelogs/`.
Use the root `CHANGELOG.md` and the directory index for navigation. Keep
Unreleased first in the newest major file, then full Semantic Versioning
entries in newest-first order. Record a verified publication date for published
versions and an explicit status for development milestones, pre-releases and
candidates. Keep unique facts when translating older entries. Changelogs and
their indexes are shared English documents with no Vietnamese counterpart.

## Pair metadata

End every Markdown document under `knowledge/vi/` with these two comments. Use the path
and digest of the corresponding current English file:

```text
<!-- source: knowledge/en/policies/documentation.md -->
<!-- source-sha256: <64 lowercase hexadecimal characters> -->
```

Compute SHA-256 over the exact UTF-8/LF English bytes. For example, from repo root:

```powershell
(Get-FileHash -Algorithm SHA256 -LiteralPath .\en\policies\documentation.md).Hash.ToLowerInvariant()
```

The hook checks freshness, not translation quality. Never refresh a hash merely
to silence a stale-translation failure. There is no automatic stamping/translation
mode; edit the translation, review it, then update its metadata.

## Sources and exceptions

- `knowledge/en/AGENTS.md` is the editable baseline; root `AGENTS.md` is an identical,
  self-contained distribution copy. Root `CLAUDE.md` contains `@AGENTS.md`.
- Root README is a bilingual navigation page. LICENSE and root third-party notices
  retain their legal/attribution role; do not duplicate or translate legal terms
  as though the translation replaced them. Git files and checker code are shared.
- All Markdown under knowledge/en and knowledge/vi, including skill docs and task records, is paired.
  Install only `knowledge/en/skills/` definitions; `knowledge/vi/skills/` is for humans.
- Keep the supplied [architecture snapshots](architecture.md) intact under
  `docs/`. Their EN/VI paths and digests belong in
  `docs/architecture-sources.tsv`.
- Move or retire a pair together and update its incoming links. Preserve historical
  evidence; clearly separate its original scope/date from current verification.
- Product repositories keep their own language and output policies. Common guidance
  grants no permission to create a bilingual tree or alter another repo.
