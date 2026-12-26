try {
    if ($SkipWorkingPlans -and ($Query -cnotin @('Overview','Evidence'))) {
        throw 'Only actual Overview or Evidence queries can reuse a working plan observation.'
    }
    $worktree = Get-ContinuityRepository (Read-LocalPath $Repository)
    $commit = Invoke-ContinuityGit $Repository @('rev-parse','--verify','--quiet',"$Revision^{commit}") @(0,1)
    if ($commit.Code -ne 0 -or $commit.Text.Trim() -cne $Revision) {
        throw "Exact commit '$Revision' is unavailable in the selected local checkout."
    }
    if ($Profile) {
        $options = ConvertFrom-ContinuityJson (Read-ContinuityBytes (Read-LocalPath $Profile) 32KB) -UniqueProperties
        if ($options['schemaVersion'] -ne 1) { throw 'Unsupported Dashboard profile schema.' }
    }
    # A profile may narrow the selected worktree, never grant access to another one.
    $workspaceIdentity = $null
    if ($options.Contains('workspaceIdentity')) {
        $identity = $options['workspaceIdentity']
        $workspaceIdentity = Get-CirnetRepositoryId $worktree
        if ($identity -isnot [Collections.IDictionary] -or $identity.Count -ne 3) {
            throw 'Expected repository, managementOwner and storageNamespace in workspaceIdentity.'
        }
        foreach ($field in 'repository','managementOwner','storageNamespace') {
            if ($identity[$field] -isnot [string] -or $identity[$field] -cne $workspaceIdentity) {
                throw "Workspace binding mismatch for '$field'."
            }
        }
    }
    if ($Query -cin @('Tasks','Task')) {
        $engineRevision = Resolve-ContextRevision
    }
    $sections = @(switch ($Query) {
        'WorkingPlans' {
            Get-Section 'Working plans' { Read-WorkingPlans $worktree }
        }
        'Overview' {
            Get-Section 'Quality verdict' { (Read-Quality Report).result | Select-Object -Property technical,acceptance,candidate }
            if (!$SkipWorkingPlans) { Get-Section 'Working plans' { Read-WorkingPlans $worktree } }
        }
        'Repositories' {
            Get-Section 'Selected Rules worktree' {
                $local = Read-Repository $Repository
                $local.requestedRevision = $Revision
                $local.pinnedAtHead = $local.head -ceq $Revision
                $local
            }
        }
        'Roadmap' { Get-Section 'Working plans' { Read-WorkingPlans $worktree } }
        'Tasks' { Get-EngineSection 'Tasks' @('tasks') }
        'Task' {
            $taskId = $Record
            Get-Section 'Task context' {
                if ($taskId -cnotmatch '^NV-[0-9]{3}\z') { throw 'Invalid task identity.' }
                $response = Read-Engine @('context',$taskId)
                if ($response.result.task.id -cne $taskId) { throw 'Task response disagrees with selection.' }
                $response
            }
            Get-Section 'Task source' { Get-RecordSource $taskId }
        }
        'TaskHandoff' {
            Get-Section 'Selected task handoff' {
                Read-CurrentTaskPreview { param($task) Read-Execution Handoff 'codex' $task }
            }
        }
        'TaskVerification' {
            Get-Section 'Selected task verification' {
                Read-CurrentTaskPreview { param($task) Read-Quality Report $task }
            }
        }
        'Agents' {
            Get-Section 'Codex' { Read-Execution Providers 'codex' }
            Get-Section 'Claude Code' { Read-Execution Providers 'claude-code' }
        }
        'Continuity' { Get-Section 'Task Continuity' { Read-Continuity } }
        'Quality' {
            Get-Section 'Tools' { Read-Quality Tools }
            Get-Section 'Impact plan' { Read-Quality Plan }
            Get-Section 'Quality report' { Read-Quality Report }
        }
        'Benchmark' {
            Get-Section 'Benchmark evidence' {
                $report = (Read-Quality Report).result
                @{ baseline=$report.baseline; candidate=$report.candidate; software=$report.domains.softwarePerformance;
                   agent=$report.domains.agentBenchmark }
            }
        }
        'Evidence' {
            if (!$SkipWorkingPlans) { Get-Section 'Working plans' { Read-WorkingPlans $worktree } }
            if (!$options['qualityBaseline']) {
                @{ id='Evidence report'; status='NOT_RUN'; availability='not-configured' }
            } else {
                Get-Section 'Evidence report' { Read-Quality Report }
            }
        }
        'Workspace' {
            Get-Section 'Workspace profile' {
                $definition = Get-KnowledgeProfile
                $hooks = @(if ($definition.kinds.Contains('hooks')) {
                    $root = "$($definition.languages.en)/$($definition.kinds.hooks)"
                    $tree = Invoke-ContinuityGit $Repository @('ls-tree','-r','-z',$Revision,'--',$root)
                    foreach ($hookEntry in (Get-GitRecords $tree)) {
                        if ($hookEntry -cmatch '^100(?:644|755) blob ([a-f0-9]{40,64})\t([^\p{C}\\:]+\.(?:ps1|sh|py|mjs|js))\z') {
                            @{ path=$Matches[2]; oid=$Matches[1]; activated=$false; permissions=@() }
                        }
                    }
                })
                $binding = $definition['workspace']
                if ($binding) {
                    $workflow = @(Read-TechnicalReferences @($binding.path) | Where-Object path -CEQ $binding.path)
                    if ($workflow.Count -ne 1) { throw "Missing workflow '$($binding.path)' at '$Revision'." }
                    $binding.oid = $workflow[0].oid
                    $binding.managementRoot = $Repository
                    if ($workspaceIdentity) { $binding.identity = $options['workspaceIdentity'] }
                    if ($Record) {
                        $index = [Array]::IndexOf($binding.stages, $Record)
                        if ($index -lt 0) { throw "Unknown workflow stage '$Record'." }
                        $binding.current = $Record
                        $binding.next = if ($index + 1 -lt $binding.stages.Length) { $binding.stages[$index + 1] }
                    }
                } elseif ($Record) { throw 'This profile has no configured workflow.' }
                @{ schemaVersion=1; repository=$Repository; revision=$Revision; binding=$binding
                   profile=if ($options.Contains('knowledgeProfile')) { $options.knowledgeProfile } else { 'default' }
                   languages=$definition.languages; categories=$definition.kinds; hooks=$hooks }
            }
        }
        'Rules' {
            Get-Section 'Technical references' {
                $catalog = @(Read-TechnicalReferences)
                if ($encoding.GetByteCount((ConvertTo-Json -InputObject $catalog -Depth 5 -Compress)) -gt 1MB) {
                    throw 'The reference catalog exceeds the display limit at this revision.'
                }
                $catalog
            }
        }
        'Archive' {
            Get-Section 'Imported records' {
                $archiveRevision = Resolve-ContextRevision
                foreach ($item in (Get-ArchiveDocuments (Read-Import))) {
                    @{ path=$item.destination; sha256=$item.sha256; revision=$archiveRevision }
                }
            }
        }
        'Document' { Get-Section 'Committed document' { Read-Document } }
        'SearchDocuments' { Get-Section 'Searchable documents' { Read-SearchDocuments } }
    })
} catch {
    $sections = @(@{id=$Query;status='BLOCKED';reason=$_.Exception.Message})
}
$result = @{ schemaVersion=1; repository=$Repository; revision=$Revision; mode='actual'; query=$Query;
    record=$Record; observedUtc=[DateTime]::UtcNow.ToString('o'); sections=$sections }
[Console]::OutputEncoding = $encoding
$json = ConvertTo-Json -InputObject $result -Depth 48 -Compress
if ($encoding.GetByteCount($json) -gt 2MB) { throw 'Dashboard response exceeds the display limit.' }
[Console]::WriteLine($json)
