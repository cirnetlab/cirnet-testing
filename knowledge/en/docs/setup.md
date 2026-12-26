# Set up an Agent

**Agent** is the common term in CIRNET documentation for Codex, Claude Code
and Antigravity. Install the reviewed local bundle for the Agent you use.
Keep the product repository's applicable local instructions. The English
baseline is portable and each
[Skill](../skills/README.md) is individually installable. Vietnamese copies are for
translation and review. See [context loading](context.md) for what to read on a task.

## Install from an extracted local bundle

Use PowerShell 7 and the scripts from the reviewed toolkit checkout. Set
`$bundle` to the extracted directory containing `bundle.json` and set
`$agent` to the installer value for your Agent (`Codex`, `Claude` or `Antigravity`). The first
command previews the exact paths. Review them before applying the installation.

```powershell
./scripts/install.ps1 -Source $bundle -Agent $agent
./scripts/install.ps1 -Source $bundle -Agent $agent -Apply
./scripts/verify-install.ps1 -Source $bundle -Agent $agent
```

The verified bundle supplies `defaultSkills`. Format 1 uses its historical defaults.
Use the same selection for preview, installation and verification. Preview and
`-Apply -WhatIf` leave destinations untouched. Use `-HomeRoot` and, where needed,
`-CodexHome` for isolated layouts. Pass `-Skills @()` for baseline and adapter only.

`-Skills` sets the full selection. To keep the defaults and add Task Continuity,
Plan/Spec authoring and Single Candidate evaluation, preview, install and verify
with the same list.

```powershell
$manifest = (./scripts/package.ps1 -Verify -Source $bundle).Manifest
$skills = @(
    $manifest.defaultSkills
    'cirnet-task-continuity', 'cirnet-plan-spec-authoring', 'cirnet-candidate-evaluation'
) | Sort-Object -Unique
./scripts/install.ps1 -Source $bundle -Agent $agent -Skills $skills
./scripts/install.ps1 -Source $bundle -Agent $agent -Skills $skills -Apply
./scripts/verify-install.ps1 -Source $bundle -Agent $agent -Skills $skills
```

For repository initialization, significant structure changes or documentation
work, keep the profile defaults and add the required
`cirnet-repository-structure` and `cirnet-documentation-sync` names to
`$skills` when you want Agent discovery. Use the same array for preview,
apply and verification. If a triggered Skill is not installed, read its
English definition under `knowledge/en/skills/` in the approved checkout. Give the
session read access to that checkout for the canonical Rules and policies
even when the Skill bodies are installed.

To install the Engineering Workspace UI Skill alongside the defaults, put
the profile default names and `cirnet-engineering-workspace-ui` in `$skills`
and use the same commands. Give the Agent session the path and read access
to an approved `cirnet-devkit` checkout. The bundle supplies the Skill body.
The [canonical UI Rule](../rules/engineering-workspace-ui.md) stays in the
checkout, so applying the Skill requires access to that source.

### Configure knowledge discovery

Edit `profiles/default/knowledge.tsv` to change the default profile. Use a
different profile by adding `profiles/<id>/knowledge.tsv` and selecting
`--profile <id>` in `check-docs`, `-KnowledgeProfile <id>` in packaging, or
`knowledgeProfile` in the Dashboard's existing JSON profile. Dashboard
discovery reads the selected commit. Commit new documentation to make it
appear in that revision's reference library.

The tab-separated profile starts with `version` and `1`, followed by a
`languages` row with primary and optional translation roots. DevKit requires both.
Products can use one root with `--product --profile <id>`.
Each `kind` row declares a category ID and directory relative to those roots.
A `default-skill` row selects a Skill by its `SKILL.md` name. Format 3 can
package project Skills with portable names. The managed installer retains
the `cirnet-` write boundary. For other names, read them from the approved
checkout and select only managed Skills for installation.
Use `default` for the selected checkout or `cirnetlab` for registry metadata
and extra repository and documentation Skills. The optional `workspace` row
declares repository selection, Toolchains, pinned resolution and a workflow
in the configured workflows directory. Add at least two unique `stage` rows
in order. With the usual repository, revision and engine arguments, run
`desktop/read-core.ps1 -Query Workspace -Record prepare` to see the workflow
blob ID and next stage. The query cannot change management state. It lists
hook paths and Git object IDs without granting permissions. Run checks only
via the authorized runner with reviewed inputs, scope and timeout.

To use managed Storage in a non-CIRNET checkout, the repository owner can set
`git config --local cirnet.storageIdentity origin-v1` in that checkout.
DevKit derives its namespace from the exact locally configured HTTPS origin.
Use a credential-free origin and retain its exact spelling when relocating
a worktree. Changing the origin changes the namespace. The local setting
does not grant access to other worktrees or change existing CIRNET IDs.

| Agent | User baseline destination | User skill directory |
| --- | --- | --- |
| Codex | `$CODEX_HOME/AGENTS.md` or `~/.codex/AGENTS.md` | `~/.agents/skills/` |
| Claude Code | `~/.claude/CLAUDE.md` imports `@cirnet/AGENTS.md` | `~/.claude/skills/` |
| Antigravity | `~/.gemini/AGENTS.md` | `~/.gemini/config/skills/` |

For Codex, explicit `-CodexHome` wins. A supplied `-HomeRoot` uses its
`.codex` by default and isolates the test or custom home from the ambient
`CODEX_HOME`. With neither option, the script uses the environment override
or the default. Codex's nonempty `AGENTS.override.md` takes precedence.
See [Codex instructions](https://developers.openai.com/codex/guides/agents-md)
and [Codex skills](https://developers.openai.com/codex/skills).

Claude resolves the managed import relative to the importing file. Check the
Agent's discovery behavior for your version and surface. See
[Claude imports](https://code.claude.com/docs/en/memory) and
[Claude skills](https://code.claude.com/docs/en/skills).

For Antigravity, check the App, CLI or IDE discovery and precedence. The cited
documentation describes the user destinations above and the workspace discovery
boundary. Read an FPGA nested instruction explicitly when the chosen surface
does not load it. See [Antigravity rules](https://antigravity.google/docs/rules/)
and [Antigravity skills](https://antigravity.google/docs/skills?app=antigravity).

Resolve home in the environment where the Agent runs, including WSL, container
and remote sessions. For project scope, adapt the
[local instructions template](../templates/AGENTS.md) with the repository owner
and use that Agent version's project skill conventions.

## Bootstrap a planning project

In ChatGPT Project instructions, identify the owner-approved management source
and applicable roadmap or plan, then add the relevant approved reference files.
Use Chat to discuss requirements and draft plans. The owner approves and saves
the selected revision using the Dashboard or CLI.

Open the Agent separately on the approved implementation worktree.
Give it the management checkout path and plan ID, the authorized scope and any
existing checkpoint. See the [development workflow](development-management.md)
for the CLI and evidence records.

## Read an authorized local checkout

Ask the Agent to read the local checkout's root `AGENTS.md` followed by the
target repository's applicable instructions. Supply the path and grant read
access as needed. Select an English skill explicitly if useful. Repeat in new
sessions that lack a configured baseline.

For supported Agents using Task Continuity, give the session the
approved toolkit checkout, owning worktree, Task ID and checkpoint location.
Use [Task Continuity setup and commands](distribution.md#task-continuity) to
check supported Agent families, select an ignored local store and recover a task
after interruption.

## Check actual discovery

File verification checks selected destinations, managed content, references and
known user-scope conflicts. Other sources such as plugins and project overrides
need review in the actual Agent. Native discovery and task behavior have
separate results. Start a fresh session
in the Agent's actual surface, confirm baseline and skill discovery, then
try the read-only portion of a scoped task.

| Agent | Manual observation |
| --- | --- |
| Codex | Check instruction chain and skill metadata in the actual CLI/App/IDE. Test override and nested scope in a fixture. |
| Claude Code | Confirm the single import resolves and the chosen skill is available in the intended project. |
| Antigravity | Confirm user rules and Skills in the chosen surface and request relevant nested context explicitly if needed. |

For each Agent, choose a relevant skill, check local and nested rules, and
record file verification, native discovery and task behavior with the surface
and Agent version tested. Mark an unexercised check as NOT_RUN. For update
and restore, see [distribution](distribution.md).

Use the official [Superpowers plugin](https://github.com/obra/superpowers) through native Agent discovery when appropriate. Follow the [integration guidance](distribution.md#use-superpowers-with-task-continuity) for optional workflow use, checkpoint ownership and compatible local execution.

## Workflow checkpoints and local tools

To record a stage with an authorized Task Continuity save, add
`-WorkflowProfile default -WorkflowRevision <starting-HEAD> -WorkflowStage specify`.
Supply the reviewed `-ExpectedCheckpointId` on updates. Repeat the current stage
or advance one step. Resume reads the marker in Progress. A changed profile
or revision cannot replace the pinned workflow. A stage grants no execution rights.

To add discovery-only tools, create `.cirnet/environment-tools.json` at the
selected checkout root and choose **Rescan** in Environments. For example,

    {"schemaVersion":1,"tools":[{"id":"demo","program":"demo","name":"Demo","path":"bin/demo","minimumVersion":"1.2","dependencies":["cargo"]}]}

Use unique lowercase IDs. Optional dependencies must refer to earlier IDs.
Paths stay inside the checkout. Check versions externally. Invalid projects
show a warning and the built-in catalog. Configuration cannot declare a command
or a Testing adapter.

The optional Dashboard JSON property `workspaceIdentity` binds `repository`,
`managementOwner` and `storageNamespace` to the same selected local identity.
Use the canonical repository ID or the opted-in `repo-` plus the lowercase
SHA-256 of the exact HTTPS origin. A mismatch blocks the query. This does not
grant ledger editing or publication rights.
