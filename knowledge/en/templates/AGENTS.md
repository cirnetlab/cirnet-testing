# Repository-local instructions template

Template only: review and adapt these prompts before use. Merge useful entries
into existing instructions; never replace a repository's `AGENTS.md` blindly.
Remove prompts that do not apply. Keep common behavior in the shared baseline.

## Identity and ownership

State this repository's identity, purpose, owner, owned interfaces and canonical upstream sources.
Name protected or generated paths and their owning generation commands.
Use the [repository map](repository-map.md) for details needed outside startup.

## Architecture, layout and commands

Link applicable shared architecture, the repository organization standard and
any nested instructions. Record how a fresh agent session can locate the
approved shared checkout. Identify the accepted source, tests, configuration and
documentation locations with their owners. Supply actual native setup, build
and test commands, working directories and prerequisites for each lane.
Identify generated inputs and outputs, their owners and the allocated test
output location. Preserve prior evidence.

## Local workflow

State when plans/specs are required and their exact repository-local locations.
Describe documentation/translation conventions and required verification checks.
For bilingual documentation, name the English source and matching Vietnamese paths,
the synchronization check, and required updates before reporting completion.
Keep release, deployment and physical operation authorization separate from coding.

## Evidence limits

Identify candidate versus selected release inputs and unavailable capabilities.
Point to owner-maintained facts; avoid copying facts from consumers or history.
