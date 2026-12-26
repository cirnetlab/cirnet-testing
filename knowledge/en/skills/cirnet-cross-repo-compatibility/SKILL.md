---
name: cirnet-cross-repo-compatibility
description: Use when checking a producer revision or artifact against what a separate consumer repository selects.
---

# Cross-repository compatibility

Use to compare a producer and direct consumers. Use contract change when editing owned canonical formats.

For internal prerelease retirement, apply `knowledge/en/docs/compatibility.md` from the approved `cirnet-devkit` checkout and record the exact replacement selections, remaining historical references, dependency closure and actual consumer rejection of retired inputs.

Minimum inputs: Owner and consumer, selected revisions/artifact hashes, affected boundary and permitted repositories.

1. For a CIRNET boundary, use `knowledge/en/policies/architecture.md` and its routing table
   to select the authority, producer and direct consumers. Use the verified
   Repository Registry binding and each repository-relative path to read the
   owning manifest and the consumer's actual dependency selector. Keep local
   source, candidate and system selection distinct.
2. Verify each required direction and direct consumer under its documented test lane. Record exact inputs and limits.
3. Describe necessary owner changes and coordinate permissions before editing any other repository.

Report producer artifact, consumer pin, direction, result, migration and unknowns for each checked pair.

Example: A UI pins an older SDK while a newer producer candidate exists. Check the pinned SDK and selected server separately from the candidate.
