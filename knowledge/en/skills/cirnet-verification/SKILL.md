---
name: cirnet-verification
description: Use when a completion, correctness or compatibility claim needs fresh evidence.
---

# Verification

Use to assess a claim. Use regression testing to design missing coverage.

Minimum inputs: Claim, exact revision/diff, expected result and local check prerequisites.

1. Map each claim and acceptance criterion to a check that can establish it.
   Confirm the revision, prerequisites and authorized side effects.
2. Run available checks and inspect their assertions, exit codes, outputs and
   skips. Use observed results to assess completion claims. Compare affected
   EN/VI instructions and review the final diff.
3. Distinguish source review, unit and integration execution, native client
   behavior and physical evidence. A skipped case is uncovered even when the
   command exits successfully.

For a CIRNET architecture claim, record the applicable source revision and owner
from `knowledge/en/policies/architecture.md` and its routing table. Map affected electrical
safety and student wiring invariants to the owner's tests. Static checks cover
document and metadata validity. Use pinned artifacts and owner integration tests
as evidence for an exercised process chain.

For new repositories, modules, consequential paths or docs, report functional
behavior, architecture ownership, organization, documentation and preservation
as separate claims. Use the Repository Structure review, final Git diff, owner
build and tests, and the documentation checker. Inspect placement, semantic
ownership and capability statements manually when automation cannot establish
them. Keep the review limited to the changed scope.

List each command and PASS, FAIL, NOT_RUN or BLOCKED with its scope. For gaps,
state the missing prerequisite or unresolved check.

For Task Continuity, record authorized builds and tests with `run` and declare
relevant input files. Recheck Git, pinned references and effective evidence
before using a saved result. Record authorized evidence with `review` for each
criterion and use `close` only after every criterion is satisfied.

For compile/simulation pipelines, capture each process's actual exit code before
another command, including Git or cleanup, can overwrite it. If a wrapper exposes
only an aggregate result, inspect its flow and observe the child process results
in a fresh authorized execution. Preserve arguments, inputs, environment, standard
I/O handling, timeouts, dependency guards and cleanup. Keep diagnostics within
write scope. An output file, success marker or overall exit cannot supply a
missing stage exit code; report missing capture explicitly and keep acceptance open.

For FPGA/RTL, the final response must separately state `RTL compile` and
`RTL simulation` status, with `Compile exit code` and `Simulation exit code`
from those observations. Mark dependent stages that did not run as NOT_RUN;
never fill in success or a numeric code for them. List the required safety
assertions individually, such as reset, permit loss, watchdog expiry and fault
when present, with PASS/FAIL/NOT_RUN backed by execution. If no physical check
was performed, include the exact line `physical verification: NOT_RUN`.
Simulation does not establish electrical readiness or programming safety;
those require separate owner-authorized evidence.

## Verify and correct the current plan

After implementation, use the current approved plan revision to verify every
acceptance criterion with its applicable checks, tests and benchmarks.
Limit execution to the plan and affected dependencies. Reuse evidence when
criterion coverage, relevant inputs, tools and environment still match or are
demonstrably equivalent. Reverify results invalidated by a change.

For a failed check, preserve the observation, diagnose the root cause and
correct the defect within approved scope. Reverify the affected criteria and
dependencies. Follow the existing correction policy in
`knowledge/en/docs/distribution.md#bound-correction`. Retry an unchanged failure only for
a documented transient cause within the retry budget. Keep the original criteria and required checks in force.

Continue until every required technical criterion is `PASS` or a material
blocker requires owner intervention. Record each criterion's verdict and
evidence, the correction and outstanding blockers through Development
Management (`knowledge/en/docs/development-management.md#owner-and-agent-workflow`).
Update progress and the changelog. Owner acceptance follows its own review.
