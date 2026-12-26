---
name: cirnet-documentation-sync
description: Use when creating or changing documentation, including instructions, examples, navigation, or translations.
---

# Documentation synchronization

Use the repository's documentation policy for the affected scope.

1. Identify the purpose. Search the authorized repository by filename, title,
   heading, topic, issue ID, related text and incoming links. Update the
   canonical document in place. Follow ownership across repositories and link
   to the owning source. Create only for a distinct purpose or required
   evidence, and record why it belongs there.
2. For overlap, propose the canonical file, material to retain and links to
   update. Consolidate within scope and preserve separate plans and specs,
   dated results, compatibility versions, EN/VI pairs, fixtures and templates.
3. Update English first and review the paired Vietnamese for meaning, commands,
   parameters, versions, test outcomes, compatibility, provenance and safety
   limits before refreshing its source hash.
4. Review ownership and placement of each new page, its navigation, matching
   EN/VI paths, and consistency with current architecture and implementation.
   Check that commands, capabilities and verification limits match the evidence.
   Inspect these properties manually where automated checks cannot establish them.
   Run the applicable checker and `git diff --check`. Add `--new-file PATH`
   to `check-docs` for each new Markdown path it supports. When no suitable
   checker covers a path, review purpose, overlap, links and translation
   freshness manually within scope. Review duplicate suggestions and report
   changed pairs, decisions and verification limits.

Follow the local-first reference policy in `knowledge/en/policies/documentation.md` from
the approved `cirnet-devkit` checkout. Verify local targets and cross-repository
bindings. Preserve historical commit, path and digest pins. Maintain changelogs
and their indexes as shared English documents. Review existing translations for
unique release facts and keep those facts in English.

For architecture snapshots, follow `knowledge/en/policies/architecture.md`. Preserve the
supplied source text and confirm the EN/VI paths and digests in
`docs/architecture-sources.tsv`. Review divergent copies and retain their history
when recommending replacement links.
