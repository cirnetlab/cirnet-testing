# Compatibility evidence

Choose the domain before proposing a version. Toolkit, package/library, public
API, schema, protocol, generated SDK, firmware/board profile and system release
selection each have their own owner and version. Read the real selector in the
consumer and the source of truth in the producer. Some compatibility checks need
both writer/reader or sender/receiver directions.

| Boundary | Read this skill | Inspect |
| --- | --- | --- |
| Client-visible HTTP or public SDK | [API compatibility](../skills/cirnet-api-compatibility/SKILL.md) | Requests, responses, defaults, errors, auth and SDK behavior |
| Canonical data or wire format or ABI | [Contract change](../skills/cirnet-contract-change/SKILL.md) | Encoding, identity, lengths, old readers, generated bindings |
| Producer artifact and consumer pin | [Cross-repo compatibility](../skills/cirnet-cross-repo-compatibility/SKILL.md) | Exact revisions, selected input and required test lanes |
| Version proposal and user migration | [Release and changelog](../skills/cirnet-release-changelog/SKILL.md) | Owner version policy, breaking effects and recovery limits |

Classify source, wire, persisted data and behavior independently. Record evidence
in the [matrix](../templates/compatibility-matrix.md) at the owner-approved
location. A new optional field can still fail strict validation. Document any
data migration or irreversible step before recommending rollback. Release status
comes from the system owner and its selected artifacts.

## Internal prerelease retirement

**Single Canonical Version – No Legacy Runtime Support** applies when the
owner approves replacing a CIRNET-owned contract in internal prerelease
development. Record the exact canonical producer and consumer selections.
Keep each independently versioned contract in its own domain.

- Inventory active readers, writers, codecs, adapters, migrations, API
  operations, generated artifacts, packaging, direct callers and stored
  data before retiring support. Map each retained capability to the
  canonical implementation and keep unchanged wire semantics within the
  selected version.
- Remove obsolete registrations, selectors and compatibility paths.
  Verify retired input rejection before edit, execution or publication,
  including mixed versions and attempts to pass known retired documents
  through opaque handling. Exercise the retained behavior with the actual
  selected producer and consumer artifacts. Keep legitimate opaque content,
  unknown future formats and independent version domains.
- Preserve original data and tested recovery references. Any required
  conversion needs separate approval and an offline workflow using pinned
  historical tooling. Record blocked data, release and independent safety
  gates. Historical snapshots and negative test fixtures can retain their
  original identities.

Published external releases follow their existing compatibility policy.
Changes to that policy require a separate owner decision.
