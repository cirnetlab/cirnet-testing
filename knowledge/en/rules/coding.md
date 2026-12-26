# Choosing the smallest coherent implementation

Use this supplement for design or refactoring decisions after reading the affected
code and [baseline](../AGENTS.md).

- Trace inputs through the existing boundary to outputs. Read direct callers,
  contracts and tests to resolve ambiguity. State assumptions that affect
  compatibility, data or safety. If materially different outcomes remain
  plausible, summarize their tradeoffs and ask about the unresolved decision.
  Proceed on stated, reversible assumptions for routine details.
- Extend an established path before adding a second source of truth. Prefer a
  small helper when it solves the requirement. Ground new dependencies,
  configuration or extension points in a current need and weigh maintenance
  costs. Optimize against an observed problem or defined target. Favor readable
  code over a lower line count.
- Preserve validation of untrusted inputs, authorization, timeout, cancellation,
  cleanup, integrity and safety interlocks where required. Keep caller-visible
  errors and other observable behavior stable unless the task calls for a change.
- Tie each group in the diff to the requirement, the observed defect, or checks
  and docs needed for the change. Follow existing style. Leave unrelated naming,
  formatting, architecture and pre-existing dead code alone. Before removing an
  import, variable or helper made unused by your change, check callers, generation
  and dynamic use where applicable.
- Generate derived files from the owner-defined source and command. If the producer
  or generator is unavailable, report the gap instead of editing generated output
  as though it were canonical.
- Update the existing canonical documentation with behavior changes. Search by
  purpose and owner before adding Markdown. Follow the [documentation policy](../policies/documentation.md)
  and local rules for translation, plan/spec placement, dependencies and architecture.
  Keep language and tool version choices within the authorized repository scope.

## Code commenting convention

Apply this convention to source changes and review of those changes.

- **CC-01 — English only.** Use English for new or materially affected
  CIRNET-authored source comments and documentation comments. Preserve protected
  content, intentional test or localization text, and approved owner exceptions.
  Report genuine conflicts. Bilingual Markdown and localized runtime text may
  use their intended languages.
- **CC-02 — Self-documenting code.** Prefer clear names and coherent structure.
  Add comments where they convey information the code cannot express clearly.
- **CC-03 — Concise and clear.** Keep the shortest accurate explanation that
  retains consequential context. Avoid obvious narration, repetition,
  decorative banners, speculation and quotas.
- **CC-04 — Explain why.** Capture non-obvious rationale, constraints, decisions,
  trade-offs and failure handling. Explain what or how when contracts,
  algorithms, protocols or hardware sequencing need that context.
- **CC-05 — Document contracts.** Use native documentation forms where
  appropriate for public APIs and important boundaries. Cover applicable
  inputs, preconditions, units, outputs, errors, side effects, ownership,
  compatibility and safety conditions. Avoid restating signatures or adding
  boilerplate to every function.
- **CC-06 — Keep comments in sync.** Update or remove affected stale comments
  when behavior changes. Preserve accurate rationale and meaningful directives.
  Keep accurate comments in their existing form when only a tag would change.
- **CC-07 — Annotate consistently.** Use the optional uppercase tags below
  when helpful. Follow native syntax, compatible local conventions and
  established formatters. Untagged comments are valid.
- **CC-08 — Protect sensitive information.** Keep actual credentials, passwords,
  access or recovery tokens, API or private keys, private personal data and
  other sensitive values out of comments and examples. Use synthetic or
  redacted values. Follow [Security Rules](security.md) for exposure and
  report locations without echoing secrets. Rotation and history cleanup need
  separate authorization. Historical exposure can persist after removal from
  the current text.
- **CC-09 — Make rationale traceable.** Cite existing issues, decisions,
  upstream sources or clear removal conditions for relevant debt, workarounds,
  compatibility exceptions and non-obvious decisions. Use genuine references
  that may be disclosed. Keep durable engineering history with its canonical
  owner.
- **CC-10 — Keep changes in scope.** Apply the convention incrementally to new
  code and comments materially affected by authorized changes. Preserve
  unrelated source and leave external or generated content to its owning workflow.

### Optional annotations

| Tag | Meaning |
| --- | --- |
| `NOTE:` | Useful non-obvious technical context. |
| `WARNING:` | Consequential risk, limitation or consequence. |
| `TODO:` | Pending work. Approval must be established separately. |
| `FIXME:` | Known defect or incorrect behavior. |
| `SAFETY:` | Safety assumptions, preconditions or invariants. |
| `SECURITY:` | Security or trust-boundary rationale or requirement. |
| `INVARIANT:` | Condition that must remain true. |
| `COMPAT:` | Compatibility constraint or retained legacy behavior. |
| `PERF:` | Evidence-based performance rationale or trade-off. |
| `WORKAROUND:` | Temporary adaptation to a known limitation. Include a removal condition or reference where useful. |

Inside native comment syntax, use either optional form. Keep compatible local
formats, native documentation headings and machine-readable directives.

```text
TAG: Concise explanation.
TAG(reference): Concise explanation.
```

These fictional examples illustrate the distinction between narration and
rationale. An invariant or performance claim requires verified facts.

```cpp
// Redundant: Check if expired.

// Useful when this is the verified rationale:
// Reject expired leases to prevent unauthorized device access.

// INVARIANT: Acquire locks in device-to-session order to prevent circular wait.

// PERF: Reuse the compiled runner to avoid repeated compilation.

// TODO(#123): Remove this fallback after the migration is verified.
```

### Engineering rationale and contracts

Record accurate rationale or applicable contracts when constraints are
non-obvious or critical to safety or compatibility. Check relevant concerns.

- Concurrency and lock ordering.
- Security, trust and authorization boundaries.
- Hardware electrical limits, interlocks and safe states.
- Simulation assumptions, units and numerical tolerances.
- Memory and FFI ownership, lifetime and alignment, including Rust unsafe safety justifications.
- Protocol framing, timeout, retry and idempotency.
- Compatibility, recovery, rollback and data preservation.
- Measured performance trade-offs.

Report uncertainty or a defect when a required assumption or precondition
cannot be established. Safety checks, permits, interlocks, authorization,
tests and verified runtime protection remain required wherever applicable.

Use implementation comments for local rationale and documentation comments
for API behavior and contracts. Keep architecture, decisions, operations and
evidence in engineering documentation maintained by the
[canonical owner](../policies/documentation.md#documentation-ownership).

### Native forms and protected content

| Language | Forms |
| --- | --- |
| Rust | `//`, `///`, `//!` and rustdoc `# Safety` and `# Errors` where applicable. |
| C/C++ | `//`, `/* */` and Doxygen where already used. |
| TypeScript/JavaScript | `//` and JSDoc/TSDoc where applicable. |
| Vue | Native syntax for template, script and style blocks. |
| Python | `#` and docstrings. |
| PowerShell | `#` and comment-based help. |
| C# | `//` and XML documentation. |
| Verilog/SystemVerilog | `//` and `/* */`, with meaningful signal, timing or contract context. |
| SQL | `--` or `/* */` where supported. |

Preserve SPDX and license headers, shebangs, compiler, lint and type
directives, TypeScript suppressions, synthesis pragmas and generated-file
notices. Preserve legal, third-party, generated and historical content and
intentional test and localization text. Treat tool-consumed comments as
potentially functional. Preserve build, test and synthesis behavior during
comment edits and report any intentional, authorized changes to it.
