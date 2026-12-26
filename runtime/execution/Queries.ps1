function Read-Execution([string]$Action,[string]$Family,$Task = $null) {
    $arguments = @{Action=$Action;AgentFamily=$Family}
    if ($Action -eq 'Handoff') {
        $arguments.Engine = $Engine
        $arguments.Repository = $Repository
        $arguments.Revision = $Revision
        if ($Task) {
            $arguments.TaskId = $Task.id
            $arguments.ExpectedExecutionSha256 = $Task.executionSha256
        }
    }
    $response = & (Join-Path $scripts 'task-execution.ps1') @arguments | ConvertFrom-Json -AsHashtable -Depth 42
    if ($response.schemaVersion -ne 1 -or $response.agentFamily -cne $Family -or
        ($Action -eq 'Handoff' -and ($response.managementRevision -cne $Revision -or
            $response.result.managementAuthority -cne 'staged-read-only'))) {
        throw 'Unsupported execution schema, family or revision.'
    }
    if ($Task -and ($response.result.state -cne 'handoff-only' -or $response.result.taskId -cne $Task.id -or
        $response.result.context.task.executionSha256 -cne $Task.executionSha256)) {
        throw 'Execution handoff disagrees with the selected staged task.'
    }
    $response
}
