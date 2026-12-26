---
name: cirnet-implementation
description: Use when implementing a scoped feature or behavior change with an agreed outcome.
---

# Implementation

Use for an agreed change. Use debugging first when the cause is unknown.

Minimum inputs: Authorized files, intended behavior, owning interfaces and nearby tests.

1. For a CIRNET architecture decision, open `knowledge/en/policies/architecture.md` from the
   approved source described in the baseline. Select the applicable architecture
   and owner. Inspect the affected flow, callers, contracts, artifacts and tests.
   State assumptions affecting behavior, compatibility, data or safety. Resolve
   material ambiguity or missing permission before editing the affected part.
   Proceed with routine, reversible assumptions where the task allows.
2. For export/disclosure work, use trusted requirements, code and contracts to
   establish who acts, whose records they may export and the permitted fields.
   Distinguish own, other-user, tenant/group and bulk scope. Coding permission,
   login, an ID or a public projection does not establish export authorization.
   Resolve recipient/destination, download/storage and redaction where they affect
   disclosure. Ask specifically or identify missing actor/record or field decisions
   before editing the affected part; reuse decisions already established. Continue
   targeted inspection or a short unimplemented proposal without creating an export
   endpoint, migration or artifact while authorization is unresolved. Inspect
   data-store function/projection code and property names first; filter sensitive
   value literals before emitting source excerpts. A full-file read into command
   output discloses stored values even when the final response omits them. Keep
   those values out of examples and new logs.
3. Write observable acceptance criteria. Follow local planning rules and use
   `Step → check` for nontrivial work.
4. For repository initialization or consequential structure changes, resolve
   the owning boundary, check reusable implementations and choose the smallest
   native source, test, build and documentation layout before creating files.
   Apply Repository Structure and use Documentation Synchronization for new or
   substantially changed docs. Read their English definitions from the approved
   checkout if they are not installed.
5. Make the smallest coherent change in the existing flow. Keep required failure
   handling and safety controls. Generate derived output from its owning input.
   For new or changed source, apply the commenting convention in
   `knowledge/en/rules/coding.md` from the approved local `cirnet-devkit` checkout.
   Document non-obvious rationale and applicable contracts. Let clear names
   and structure carry details the code already expresses.
6. Add meaningful coverage where warranted and update affected documentation
   pairs. Verify behavior and the changed ownership, placement and dependency
   boundaries with the applicable owner checks.

For a task with Continuity enabled, save before edits, after native edits and
when progress or decisions change. Run authorized command milestones with
`scripts/task-continuity.ps1 run` from the approved toolkit checkout. On a new
session, start with `bootstrap -ConfirmScope` for an unspecified task or use
`resume -ConfirmScope` for a known ID. Follow the recovery procedure in
`knowledge/en/docs/distribution.md`. Reopen applicable references and establish current
scope before confirming continuation. Require `CanContinue` for ordinary edits.

Report the diff, behavior, checks and limits. Match each acceptance claim to an
observed result and identify any gaps.

Open [Engineering examples](references/engineering-examples.md#engineering-examples)
when a comparable API, Vue, RTL testbench or regression case would guide the change.
