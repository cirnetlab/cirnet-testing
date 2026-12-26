# Verified development workflow

Use the owner-approved scope for each stage. A workflow stage records state
through the existing DevKit tools.

| Stage | Input and output |
| --- | --- |
| Specify | Capture the user-visible outcome, constraints, and independently testable criteria in the [specification template](../templates/spec.md). Preserve the approved criteria in the Task Continuity declaration. |
| Prepare | Verify the worktree and pinned inputs, then allocate the task's [build session](../docs/distribution.md#reuse-a-tasks-artifact-session). Select the affected checks and record the command and expected result. |
| Execute | Use the reviewed command from [Task Continuity](../docs/task-continuity.md). Save the next action and unresolved blockers at the checkpoint before changing stages or handing off. |
| Verify | For a defect, reproduce the original failure, apply the fix and run the same check again. Review the diff and the complete affected lane. Record evidence with the exit status and effective inputs. Approval belongs to the owner. |

Run only a stage whose inputs and authorization are available. Resume from the
recorded checkpoint after checking its scope, worktree and required evidence.
