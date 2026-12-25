#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Overview','WorkingPlans','Repositories','Roadmap','Tasks','Task','TaskHandoff','TaskVerification','Agents',
        'Continuity','Quality','Benchmark','Evidence','Rules','Archive','Document','SearchDocuments')][string]$Query,
    [Parameter(Mandatory)][string]$Repository,
    [Parameter(Mandatory)][ValidatePattern('^[a-f0-9]{40}\z')][string]$Revision,
    [Parameter(Mandatory)][string]$Engine,
    [string]$Profile,
    [string]$Record = '',
    [switch]$FixtureMode,
    [switch]$SkipWorkingPlans
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$WarningPreference = 'SilentlyContinue'
$Repository = [IO.Path]::GetFullPath($Repository)
$rules = Split-Path -Parent $PSScriptRoot
$scripts = Join-Path $rules 'scripts'
Import-Module (Join-Path $scripts 'continuity/Repository.psm1')
Import-Module (Join-Path $scripts 'continuity/Checkpoint.psm1')
Import-Module (Join-Path $scripts 'shared/ControlledProcess.psm1')
$encoding = [Text.UTF8Encoding]::new($false, $true)
$options = @{}
$mode = if ($FixtureMode) { 'fixture' } else { 'actual' }
$engineRevision = $Revision
$contextRevision = ''

function Read-LocalPath([string]$Path) {
    if (![IO.Path]::IsPathFullyQualified($Path) -or $Path -match '^[\\/]{2}|[\x00-\x1f]') {
        throw 'Select a fully qualified local path.'
    }
    [IO.Path]::GetFullPath($Path)
}

function Read-Engine([string[]]$Arguments, [switch]$AllowUnsupported) {
    $executable = Read-LocalPath $Engine
    if ([IO.Path]::GetFileName($executable) -cnotin @('cirnet-task','cirnet-task.exe') -or
        ![IO.File]::Exists($executable)) { throw 'Trusted cirnet-task executable unavailable.' }
    $start = [Diagnostics.ProcessStartInfo]::new($executable)
    $start.WorkingDirectory = $rules
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.UseShellExecute = $false
    $source = if ($FixtureMode) { @('--fixture',(Read-LocalPath $options['fixture'])) }
              else { @('--repo',$Repository,'--rev',$engineRevision) }
    foreach ($arg in (@('--json') + $source + $Arguments)) { $start.ArgumentList.Add($arg) }
    $process = Invoke-CirnetControlledProcess -Info $start -TimeoutSeconds 12 -StdoutLimit 1MB -StderrLimit 8192
    if ($process.State -cne 'Finished' -or $process.StdoutOverflow -or $process.StderrOverflow) {
        throw "Task Engine capture unavailable ($($process.State))."
    }
    if ($process.ExitCode -ne 0) {
        if ($AllowUnsupported -and $process.ExitCode -eq 2) {
            $failure = try { ConvertFrom-ContinuityJson $process.Stderr -UniqueProperties } catch { $null }
            if ($failure -and $failure['schemaVersion'] -eq 1 -and
                $failure['error'] -ceq 'unknown command or arguments (see --help)') { return }
        }
        throw "Task Engine rejected the selected query (exit $($process.ExitCode))."
    }
    $value = ConvertFrom-ContinuityJson $process.Stdout -UniqueProperties
    $authority = if ($FixtureMode) { 'synthetic-fixture-only' } else { 'staged-read-only' }
    if ($value.schemaVersion -ne 1 -or $value.authority -cne $authority -or
        $value.revision -cnotmatch '^[a-f0-9]{40,64}\z' -or (!$FixtureMode -and $value.revision -cne $engineRevision)) {
        throw 'Unsupported Task Engine schema, authority or revision.'
    }
    $value
}

function Read-Blob([string]$Path, [string]$Sha256 = '', [string]$SourceRevision = $Revision) {
    $blob = "${SourceRevision}:$Path"
    $size = (Invoke-ContinuityGit -Root $Repository -GitArgs @('cat-file','-s',$blob)).Text.Trim()
    if ($size -cnotmatch '^\d{1,6}\z' -or [int]$size -gt 256KB) { throw 'Committed document exceeds the display limit.' }
    $bytes = (Invoke-ContinuityGit -Root $Repository -GitArgs @('cat-file','blob',$blob) -RawOutput).Bytes
    $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
    if ($Sha256 -and $digest -cne $Sha256) { throw 'The record and its pinned document disagree.' }
    @{ path=$Path; sha256=$digest; text=$encoding.GetString($bytes); revision=$SourceRevision }
}

function Get-Section([string]$Id, [scriptblock]$Read) {
    try {
        $data = & $Read
        @{ id=$Id; status=if ($null -eq $data) { 'NOT_RUN' } else { 'PASS' }; data=$data }
    } catch {
        @{ id=$Id; status='BLOCKED'; reason=$_.Exception.Message }
    }
}

function Get-EngineSection([string]$Id,[string[]]$Arguments) {
    Get-Section $Id { Read-Engine $Arguments }
}

function Get-EngineSections([string]$Batch, [Collections.IDictionary]$Sections) {
    try {
        $response = Read-Engine @($Batch) -AllowUnsupported
        if ($response -and ($response.result -isnot [Collections.IDictionary] -or
            @($Sections.Values | Where-Object { !$response.result.Contains($_) }).Count)) {
            throw 'Task Engine omitted a Dashboard query result.'
        }
    } catch {
        foreach ($name in $Sections.Keys) { @{ id=$name; status='BLOCKED'; reason=$_.Exception.Message } }
        return
    }
    foreach ($name in $Sections.Keys) {
        $queryName = $Sections[$name]
        if ($response) {
            $section = @{} + $response
            $section.result = $response.result[$queryName]
            @{ id=$name; status='PASS'; data=$section }
        } else {
            Get-EngineSection $name @($queryName)
        }
    }
}

function Get-RecordSource([string]$Identifier) {
    if ($Identifier -cnotmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,79}\z') { throw 'Invalid managed record identity.' }
    $response = Read-Engine @('record',$Identifier)
    $item = $response.result
    if ($item.id -cne $Identifier -or $item.source.sha256 -cnotmatch '^[a-f0-9]{64}\z' -or
        $item.source.path -cnotmatch '^[a-zA-Z0-9._-]+(?:/[a-zA-Z0-9._-]+)*\z' -or
        $item.source.path -match '(?:^|/)\.\.?(?:/|$)') { throw 'Invalid source identity.' }
    if ($FixtureMode) { return $response }
    Read-Blob "management/context/$($item.source.path)" $item.source.sha256 $engineRevision
}

function Resolve-ContextRevision {
    if ($script:contextRevision) { return $script:contextRevision }
    $archive = Get-ContinuityContextArchive
    # A pin before the removal remains exact. Only descendants of the removal
    # can use the archived import, and a failed Git query never triggers fallback.
    $ancestry = Invoke-ContinuityGit $Repository @('merge-base','--is-ancestor',$archive.removal,$Revision) @(0,1,128)
    $script:contextRevision = if ($ancestry.Code -eq 0) { $archive.revision } else { $Revision }
    $script:contextRevision
}

function Read-Import {
    $archive = Get-ContinuityContextArchive
    $source = Read-Blob $archive.manifest $archive.sha256 (Resolve-ContextRevision)
    ConvertFrom-ContinuityJson ($encoding.GetBytes($source.text)) -UniqueProperties
}

function Read-WorkingPlans($Checkout) {
    $planner = Join-Path $scripts 'management/DevelopmentPlan.psm1'
    if (![IO.File]::Exists($planner)) { return }
    Import-Module $planner
    $snapshot = Invoke-PlanAction $Checkout 'List' $null $false $false
    $plans = @($snapshot.records | Where-Object kind -CEQ 'plan')
    $metrics = $snapshot.planningState
    $metrics['authority'] = $snapshot.authority
    $metrics['basis'] = $snapshot.basis
    $metrics['recordCount'] = @($snapshot.records).Count
    $metrics['approvedPlans'] = @($plans | Where-Object status -CEQ 'approved').Count
    $recentProgress = @($snapshot.progress | Select-Object -First 6)
    $metrics['progressTruncated'] = @($snapshot.progress).Count -gt 6 -or
        @($recentProgress | Where-Object { @($_.evidence).Count -gt 8 }).Count -gt 0
    $metrics['progress'] = @($recentProgress | ForEach-Object {
        @{
            planId = $_.planId
            progressId = $_.entry.id
            planRevision = $_.revisionNumber
            recordedAt = $_.recordedAt
            summary = $_.entry.summary
            status = $_.entry.status
            blockers = @($_.entry.blockers | Select-Object -First 4)
            evidence = @($_.evidence | Select-Object -First 8)
        }
    })
    $metrics
}

function Read-Repository([string]$Path) {
    $binding = Get-ContinuityRepository (Read-LocalPath $Path)
    $head = Get-ContinuityHead $binding
    $origin = @(Get-ContinuityLocalOrigin $binding | ForEach-Object {
        if ($_ -cmatch '^(?:https://github\.com/|git@github\.com:)[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+\z') { $_ }
    })
    @{ path=$binding.root; head=$head; origin=$origin }
}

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
    if ($Action -eq 'Progress') {
        $arguments.Engine = $Engine
        $arguments.Fixture = Read-LocalPath $options['fixture']
        $arguments.BindingsFile = Read-LocalPath $options['fixtureBindings']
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

function Read-Quality([string]$Action,$Task = $null) {
    $binding = if ($options['qualityRepository']) { Read-LocalPath $options['qualityRepository'] } else { $Repository }
    $arguments = @{Action=$Action;Engine=(Read-LocalPath $Engine);Repository=$binding}
    if ($Action -ne 'Tools') {
        if (!$options['qualityBaseline']) { throw 'Select an exact quality baseline in the local profile.' }
        if ($options['RequirementsPath']) { $arguments.RequirementsPath = Read-LocalPath $options['RequirementsPath'] }
        if ($options['RequirementsSha256']) { $arguments.RequirementsSha256 = $options['RequirementsSha256'] }
        $arguments.Baseline = $options['qualityBaseline']
        $arguments.Candidate = if ($options['qualityCandidate']) { $options['qualityCandidate'] } else { $Revision }
        if ($arguments.Baseline -cnotmatch '^[a-f0-9]{40}\z' -or $arguments.Candidate -cnotmatch '^[a-f0-9]{40}\z') {
            throw 'Quality baseline and candidate must be exact commits.'
        }
    }
    if ($Action -eq 'Report') {
        foreach ($key in 'SoftwareReportPath','AgentSessionPath','ArtifactPath','ClaimCheckpointRoot') {
            if ($options[$key]) { $arguments[$key] = Read-LocalPath $options[$key] }
        }
        if ($options['ClaimResultPath']) {
            $null = Resolve-ContinuityFile $binding $options['ClaimResultPath']
            $arguments.ClaimResultPath = $options['ClaimResultPath']
        }
        foreach ($key in 'SoftwareReportSha256','AgentManifestSha256','AgentSummarySha256',
            'AgentEvidenceIndexSha256','AgentQualityReportSha256','ArtifactSha256','Tool',
            'ClaimResultSha256','ClaimCheckpointId','ClaimEvidenceId','ClaimCheckId','TaskId','ManagementRevision') {
            if ($options[$key]) { $arguments[$key] = $options[$key] }
        }
    }
    if ($Task) {
        if ($arguments['ClaimResultPath'] -and $arguments['TaskId'] -cne $Task.id) {
            throw 'The selected evidence profile binds a claim to another task.'
        }
        $arguments.TaskId = $Task.id
        $arguments.ManagementRevision = $Revision
        $arguments.ManagementRepository = $Repository
        $arguments.ExpectedExecutionSha256 = $Task.executionSha256
    }
    $response = & (Join-Path $scripts 'task-quality.ps1') @arguments | ConvertFrom-Json -AsHashtable -Depth 48
    if ($response.schemaVersion -ne 1 -or $response.authority -cne 'quality-read-model') {
        throw 'Unsupported quality read-model schema or authority.'
    }
    if ($response['status'] -eq 'BLOCKED') { throw $response.reason }
    if ($Action -ne 'Tools' -and
        ($response.result.baseline -cne $arguments.Baseline -or $response.result.candidate -cne $arguments.Candidate -or ($Action -eq 'Report' -and $response.result.repository -cne $binding))) {
        throw 'Quality result disagrees with the requested revisions.'
    }
    $response
}

function Read-CurrentTaskPreview([scriptblock]$Preview) {
    if ($Record -cnotmatch '^(NV-[0-9]{3})@([a-f0-9]{64})\z') {
        throw 'Select a task from an exact committed observation.'
    }
    $identity = @{id=$Matches[1];executionSha256=$Matches[2]}
    if ((Get-ContinuityHead $worktree) -cne $Revision) {
        throw 'The Rules worktree HEAD differs from the selected management revision.'
    }
    if ((Resolve-ContextRevision) -cne $Revision) {
        throw 'Archived Context tasks are read-only at the current revision.'
    }
    $result = & $Preview $identity
    if ((Get-ContinuityHead $worktree) -cne $Revision) {
        throw 'The Rules worktree changed while the preview was loading.'
    }
    $result
}

function Find-DashboardCheckpointRoot {
    if ($options['checkpointRoot']) {
        return Get-ContinuityStorageRoot $worktree (Read-LocalPath $options['checkpointRoot'])
    }
    $root = Get-ContinuityStorageRoot $worktree ''
    if ([IO.Directory]::Exists($root) -or (Get-CirnetStorageConfiguration $worktree)) {
        return $root
    }
    $origin = @(Get-ContinuityLocalOrigin $worktree)
    if ($origin.Count -eq 1 -and
        $origin[0] -match '^(?:https://github\.com/|git@github\.com:|ssh://git@github\.com/)cirnetlab/cirnet-testing(?:\.git)?\z') {
        # Match the repository launcher convention. Discovery still verifies each checkpoint against this worktree.
        $parent = [IO.Path]::GetDirectoryName($worktree.root)
        if ($parent) {
            $central = Get-ContinuityStorageRoot $worktree (Join-Path $parent 'Branch/.cirnet/tasks/cirnet-rules')
            if ([IO.Directory]::Exists($central)) { return $central }
        }
    }
    $root
}

function Read-Continuity {
    $root = Find-DashboardCheckpointRoot
    $entrypoint = Join-Path $scripts 'task-continuity.ps1'
    Import-Module (Join-Path $scripts 'continuity/Discovery.psm1')
    $family = 'codex'
    $task = ''
    $checkpointId = ''
    if ($Record) {
        if ($Record -cmatch '^(?:(codex|claude-code)@)?([a-z0-9][a-z0-9-]{0,79})@([a-f0-9]{32})\z') {
            if ($Matches[1]) { $family = $Matches[1] }
            $task = $Matches[2]
            $checkpointId = $Matches[3]
        } else { throw 'Invalid checkpoint family, task ID or checkpoint ID.' }
    }
    if ($task -and $task -cnotmatch '^[a-z0-9][a-z0-9-]{0,79}\z') { throw 'Invalid checkpoint task identity.' }
    $roots = @($root)
    if (!$options['checkpointRoot']) {
        $shared = Get-ContinuityLocalStorage $worktree shared
        if ($shared -and $shared -cne $root) { $roots += $shared }
    }
    $selections = @(
        foreach ($storage in $roots) {
            if ($IsWindows -and $storage -match '^[\\/]{2}') { throw 'Discovery requires local checkpoint paths.' }
            $storage = Get-ContinuityStorageRoot $worktree $storage
            if ([IO.File]::Exists($storage)) { throw 'CheckpointRoot must be a directory.' }
            $selection = Get-ContinuitySelection $worktree $storage -ReadCatalog
            @{ Result=$selection.Result; Root=$storage }
        }
    )
    $located = @(foreach ($selection in $selections) {
        foreach ($entry in $selection.Result.Candidates) {
            @{ TaskId=$entry.TaskId; CheckpointId=$entry.CheckpointId; AgentFamily=$entry.AgentFamily
                SavedAtUnixMs=$entry.SavedAtUnixMs; Root=$selection.Root }
        }
    })
    $identities = [ordered]@{}
    foreach ($entry in $located) {
        $id = "$($entry.AgentFamily)@$($entry.TaskId)@$($entry.CheckpointId)"
        if ($identities.Contains($id)) { $identities[$id].Ambiguous = $true; continue }
        $identities[$id] = @{TaskId=$entry.TaskId; CheckpointId=$entry.CheckpointId; AgentFamily=$entry.AgentFamily
            SavedAtUnixMs=$entry.SavedAtUnixMs; Ambiguous=$false}
    }
    $candidates = @($identities.psbase.Values)
    $blockers = @(foreach ($selection in $selections) {
        if ($selection.Result.Status -ceq 'BLOCKED') {
            $selection.Result.Blockers
        }
    })
    $status = if ($blockers.Count) { 'BLOCKED' }
        elseif ($located.Count -gt 1) { 'AMBIGUOUS' }
        elseif ($candidates.Count -eq 1) { 'SELECTED' } else { 'NONE' }
    $verification = if ($task) {
        $matching = @($located | Where-Object {
            $_.TaskId -ceq $task -and $_.AgentFamily -ceq $family -and (!$checkpointId -or $_.CheckpointId -ceq $checkpointId)
        })
        if ($matching.Count -ne 1 -or $blockers.Count) {
            throw 'The selected checkpoint is unavailable, ambiguous or the catalog is incomplete. Refresh and select its exact identity.'
        }
        $candidate = $matching[0]
        $binding = @{ Repository=$Repository; CheckpointRoot=$candidate.Root; AgentFamily=$family
            TaskId=$task; ConfirmScope=$true; Compact=$true; ExpectedCheckpointId=$candidate.CheckpointId }
        $verified = & $entrypoint bootstrap @binding
        if ($verified.TaskId -cne $task -or $verified.AgentFamily -cne $family -or $verified.CheckpointId -cne $candidate.CheckpointId) {
            throw 'The checkpoint changed during inspection. Refresh discovery and select it again.'
        }
        $verified | Select-Object TaskId,CheckpointId,AgentFamily,Lifecycle,SavedAtUnixMs,IntegrityStatus,Status,EvidenceStatus,
            CompletionStatus,Ready,AcceptanceReady,CorrectiveReady,CanContinue,RecoveryOnly,Blockers,Checks,Acceptance,
            CompletedWork,Progress,ProgressReconciliation,References,ReferenceProblems,Git,
            @{Name='CheckpointRoot'; Expression={$candidate.Root}}
    }
    @{
        discovery=@{Status=$status; Candidates=$candidates; Blockers=$blockers}
        verification=$verification; checkpointRoot=$root; repository=$worktree.root
    }
}

# These aliases preserve existing navigation IDs. Discovery supplies membership and metadata.
$referenceAliases = @{
    'policies/architecture.md' = 'architecture'
    'rules/coding.md' = 'coding'
    'docs/task-continuity.md' = 'continuity'
    'docs/development-management.md' = 'management'
    'docs/distribution.md' = 'distribution'
    'skills/cirnet-task-continuity/SKILL.md' = 'continuity-skill'
    'skills/cirnet-verification/SKILL.md' = 'verification-skill'
    'skills/cirnet-repository-structure/SKILL.md' = 'structure-skill'
    'skills/cirnet-documentation-sync/SKILL.md' = 'documentation-skill'
}
$referenceNavigationIndexes = @('en/skills/README.md', 'vi/skills/README.md')
$referenceRoots = @('AGENTS.md', 'vi/AGENTS.md', 'en/policies', 'vi/policies',
    'en/rules', 'vi/rules', 'en/skills', 'vi/skills', 'en/docs', 'vi/docs')

function Get-ReferenceTitle([string]$Name) {
    $words = (($Name -creplace '^cirnet-', '') -replace '[-_]+', ' ').Trim()
    $title = [Globalization.CultureInfo]::InvariantCulture.TextInfo.ToTitleCase($words)
    [regex]::Replace($title, '\b(?:Api|Cad|Ci|Cli|Ui|Ux|Git|Readme)\b', {
        param($match)
        if ($match.Value -ceq 'Git') { 'Git' } else { $match.Value.ToUpperInvariant() }
    })
}

function Test-ReferencePath([string]$Path) {
    return $Path -cin @('AGENTS.md','vi/AGENTS.md') -or
        ($Path -cmatch '^(?:en|vi)/(?:policies|rules|skills|docs)/(?:[^/\\:\p{C}]+/)*[^/\\:\p{C}]+\.[mM][dD]\z' -and
         $Path -cnotmatch '(?:^|/)\.\.?(?:/|$)')
}

function Read-TechnicalReferences([string[]]$Paths = $referenceRoots) {
    $tree = Invoke-ContinuityGit $Repository (@('ls-tree','-r','-l','-z',$Revision,'--') + $Paths)
    foreach ($record in (Get-GitRecords $tree)) {
        if ($record -cnotmatch '(?s)^100(?:644|755) blob ([a-f0-9]{40,64}) +(\d+)\t(.+)\z') { continue }
        $oid, $size, $path = $Matches[1], [long]$Matches[2], $Matches[3]
        if (!(Test-ReferencePath $path)) { continue }
        $language = if ($path.StartsWith('vi/', [StringComparison]::Ordinal)) { 'vi' } else { 'en' }
        $key = if ($path -ceq 'AGENTS.md') { $path } else { $path.Substring(3) }
        $category = if ($key -ceq 'AGENTS.md') { 'instructions' } else { $key.Split('/')[0] }
        $legacy = if ($key -ceq 'AGENTS.md') { 'AGENTS.md' } elseif ($key -cin $referenceAliases.Keys) { $referenceAliases[$key] }
        $id = if ($legacy) { if ($language -ceq 'vi') { "vi-$legacy" } else { $legacy } } else { "reference:$path" }
        $parts = $key.Split('/')
        $groups = @()
        if ($parts.Length -gt 2) {
            for ($i = 1; $i -lt $parts.Length - 1; $i++) { $groups += Get-ReferenceTitle $parts[$i] }
        }
        $title = if ($key -ceq 'AGENTS.md') {
            if ($language -ceq 'vi') { 'Quy tắc chung cho Agent CIRNET' } else { 'CIRNET Common Agent Rules' }
        } elseif ($category -ceq 'skills' -and $parts[-1] -ceq 'SKILL.md' -and $groups.Count) {
            $groups[-1]
        } else { Get-ReferenceTitle ([IO.Path]::GetFileNameWithoutExtension($path)) }
        @{ id=$id; key=$key; title=$title; path=$path; category=$category; language=$language;
           available=$true; groups=$groups; oid=$oid; size=$size; navigationIndex=($path -cin $referenceNavigationIndexes) }
    }
}

function Resolve-ReferenceDocument([string]$Id) {
    if ($Id.StartsWith('reference:', [StringComparison]::Ordinal)) {
        $path = $Id.Substring(10)
    } elseif ($Id -cin @('AGENTS.md', 'vi-AGENTS.md')) {
        $path = if ($Id -ceq 'AGENTS.md') { 'AGENTS.md' } else { 'vi/AGENTS.md' }
    } else {
        $lang = if ($Id.StartsWith('vi-', [StringComparison]::Ordinal)) { 'vi' } else { 'en' }
        $alias = if ($lang -ceq 'vi') { $Id.Substring(3) } else { $Id }
        $path = $null
        foreach ($key in $referenceAliases.Keys) {
            if ($alias -ceq $referenceAliases[$key]) { $path = "$lang/$key"; break }
        }
        if (!$path) { return }
    }
    if (!(Test-ReferencePath $path)) { throw 'Reference is outside the approved documentation scope.' }
    $row = Read-TechnicalReferences @($path) | Where-Object { $_.path -ceq $path -and $_.id -ceq $Id } | Select-Object -First 1
    if (!$row) { throw 'Reference is unavailable at the selected revision.' }
    $row.path
}

function Get-ArchiveDocuments($Import) {
    foreach ($item in $Import.files.Values) {
        $path = $item['destination']
        if ($path -cmatch '^(archive/|decisions/|known-issues/|reports/)[a-z0-9_./-]+\.md\z' -and
            $path -cnotmatch '(?:^|/)\.\.?(?:/|$)') { $item }
    }
}

function Read-SearchBlobBatch($Entries) {
    $unresolved = @($Entries | Where-Object { !$_.ContainsKey('oid') })
    $records = @()
    if ($unresolved.Count) {
        $names = @($unresolved | ForEach-Object { "$($_.revision):$($_.path)" })
        $header = (Invoke-ContinuityGit $Repository @('cat-file','--batch-check') -StandardInput (($names -join "`n") + "`n")).Text
        $records = $header.TrimEnd("`n").Split("`n")
        if ($records.Count -ne $names.Count) { throw 'Invalid Git blob inventory.' }
    }
    $objects = [Collections.Generic.List[string]]::new()
    $selected = [Collections.Generic.List[object]]::new()
    $nextUnresolved = 0
    foreach ($entry in $Entries) {
        $record = if ($entry.ContainsKey('oid')) { "$($entry.oid) blob $($entry.size)" } else { $records[$nextUnresolved++] }
        if ($record -cmatch '^([a-f0-9]{40,64}) blob (\d{1,6})\z' -and [int]$Matches[2] -le 256KB) {
            $objects.Add($Matches[1])
            $selected.Add(@{ entry=$entry; header=$record; length=[int]$Matches[2] })
        }
    }
    if (!$objects.Count) { return @{ partial=$true; documents=@() } }
    $bytes = (Invoke-ContinuityGit $Repository @('cat-file','--batch') -StandardInput (($objects -join "`n") + "`n") -RawOutput).Bytes
    $documents = [Collections.Generic.List[object]]::new()
    $offset = 0
    foreach ($blob in $selected) {
        $lineEnd = [Array]::IndexOf($bytes, [byte]10, $offset)
        $end = $lineEnd + 1 + $blob.length
        if ($lineEnd -lt $offset -or $end -ge $bytes.Length -or $bytes[$end] -ne 10 -or
            $encoding.GetString($bytes, $offset, $lineEnd - $offset) -cne $blob.header) {
            throw 'Invalid Git blob data.'
        }
        $entry = $blob.entry
        $offset = $end + 1
        if ($entry['digest']) {
            $data = [byte[]]::new($blob.length)
            [Array]::Copy($bytes, $lineEnd + 1, $data, 0, $data.Length)
            $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data)).ToLowerInvariant()
            if ($digest -cne $entry.digest) { continue }
        }
        try { $decoded = $encoding.GetString($bytes, $lineEnd + 1, $blob.length) }
        catch [Text.DecoderFallbackException] { continue }
        $documents.Add(@{ route=$entry.route; id=$entry.id; title=$entry.title; path=$entry.path; text=$decoded })
    }
    if ($offset -ne $bytes.Length) { throw 'Unexpected Git blob data.' }
    @{ partial=$documents.Count -ne $Entries.Count; documents=$documents.ToArray() }
}

function Read-SearchDocuments {
    $catalog = @()
    $incomplete = $false
    try {
        $import = Read-Import
        $archiveRevision = Resolve-ContextRevision
        foreach ($item in $import.files.Values) {
            if ($item['destination'] -cmatch '^(?:archive/)?tasks/(nv-[0-9]{3})\.md\z') {
                $id = $Matches[1].ToUpperInvariant()
                $catalog += @{ route='Tasks'; id=$id; path="management/context/$($item.destination)"; title=$id; digest=$item.sha256; revision=$archiveRevision }
            }
        }
        foreach ($item in @(Get-ArchiveDocuments $import | Sort-Object -Property destination)) {
            if ($item.destination -cmatch '^archive/tasks/nv-[0-9]{3}\.md\z') { continue }
            $catalog += @{ route='Archive'; id=$item.destination; path="management/context/$($item.destination)"
                           title=$item.destination; digest=$item.sha256; revision=$archiveRevision }
        }
    } catch { $incomplete = $true }
    $references = @()
    $referenceCatalogAvailable = $true
    try { $references = @(Read-TechnicalReferences | ForEach-Object { $_ + @{ route = 'Rules' } }) }
    catch { $referenceCatalogAvailable = $false }
    # Search references first. Each batch stays below the 64 MiB Git capture limit (160 × 256 KiB).
    $catalog = $references + $catalog
    $maxDocuments = 160
    $remaining = 1792KB
    $documents = [Collections.Generic.List[object]]::new()
    if ($catalog.Count) {
        $count = [Math]::Min($maxDocuments, $catalog.Count)
        $incomplete = $incomplete -or $count -ne $catalog.Count
        try {
            $batch = Read-SearchBlobBatch $catalog[0..($count - 1)]
            $incomplete = $incomplete -or $batch.partial
            $batchJson = ConvertTo-Json -InputObject $batch.documents -Depth 4 -Compress
            if ($encoding.GetByteCount($batchJson) -le $remaining) {
                $documents.AddRange([object[]]$batch.documents)
            } else {
                foreach ($projected in $batch.documents) {
                    $size = 1 + $encoding.GetByteCount((ConvertTo-Json -InputObject $projected -Depth 4 -Compress))
                    if ($size -gt $remaining) { $incomplete = $true; continue }
                    $remaining -= $size
                    $documents.Add($projected)
                }
            }
        } catch { $incomplete = $true }
    }
    $indexedReferences = @($documents | Where-Object route -CEQ 'Rules').Count
    @{ documents=$documents.ToArray(); incomplete=($incomplete -or !$referenceCatalogAvailable);
       referenceTotal=$references.Count; indexedReferences=$indexedReferences; referenceCatalogAvailable=$referenceCatalogAvailable }
}

function Read-Document {
    $reference = Resolve-ReferenceDocument $Record
    if ($reference) { return Read-Blob $reference }
    if ($Record -cmatch '^(?:NV|DEC|ISSUE)-[0-9]{3}\z' -or $Record -cin @('project-state.md','roadmap.md')) {
        $script:engineRevision = Resolve-ContextRevision
        return Get-RecordSource $Record
    }
    $path = (Read-Import).files.Values | Where-Object { $_['destination'] -ceq $Record } | Select-Object -First 1
    if (!$path -or $Record -cnotmatch '^(archive/|decisions/|known-issues/|reports/)[a-z0-9_./-]+\.md\z' -or
        $Record -match '(?:^|/)\.\.?(?:/|$)') { throw 'Document is outside the approved reference and archive lists.' }
    Read-Blob "management/context/$Record" $path.sha256 (Resolve-ContextRevision)
}

try {
    if ($SkipWorkingPlans -and ($FixtureMode -or $Query -cnotin @('Overview','Evidence'))) {
        throw 'Only actual Overview or Evidence queries can reuse a working plan observation.'
    }
    $worktree = Get-ContinuityRepository (Read-LocalPath $Repository)
    $commit = (Invoke-ContinuityGit -Root $Repository -GitArgs @('rev-parse','--verify',"$Revision^{commit}")).Text.Trim()
    if ($commit -cne $Revision) { throw 'Select the exact commit object for the Rules snapshot.' }
    $expectedGeneration = ''
    if ($Profile) {
        $options = ConvertFrom-ContinuityJson (Read-ContinuityBytes (Read-LocalPath $Profile) 32KB) -UniqueProperties
        if ($options['schemaVersion'] -ne 1) { throw 'Unsupported Dashboard profile schema.' }
    }
    if ($FixtureMode -and (!$options['fixture'] -or
        $Query -cnotin @('Overview','Repositories','Roadmap','Tasks','Task','Continuity'))) {
        throw 'This operation is unavailable in the explicitly selected isolated fixture.'
    }
    if (!$FixtureMode -and $Query -cin @('Overview','Tasks','Task','Roadmap')) {
        $engineRevision = Resolve-ContextRevision
    }
    $sections = @(switch ($Query) {
        'WorkingPlans' {
            Get-Section 'Working plans' { Read-WorkingPlans $worktree }
        }
        'Overview' {
            $overview = @(Get-EngineSections 'dashboard-overview' ([ordered]@{
                Validation='validate'; Project='project'; Execution='execution'
            }))
            $overview[0..1]
            if (!$FixtureMode) { Get-Section 'Quality verdict' { (Read-Quality Report).result | Select-Object -Property technical,acceptance,candidate } }
            $overview[2]
            if (!$FixtureMode -and !$SkipWorkingPlans) { Get-Section 'Working plans' { Read-WorkingPlans $worktree } }
        }
        'Repositories' {
            if ($FixtureMode) { Get-EngineSection 'Bindings' @('bindings') }
            else {
                Get-Section 'Selected Rules worktree' {
                    $local = Read-Repository $Repository
                    $local.requestedRevision = $Revision
                    $local.pinnedAtHead = $local.head -ceq $Revision
                    $local
                }
            }
        }
        'Roadmap' {
            Get-EngineSections 'dashboard-roadmap' ([ordered]@{
                Roadmap='roadmap'; Milestones='milestones'; Specifications='specs'; Plans='plans'
            })
        }
        'Tasks' { Get-EngineSection 'Tasks' @('tasks') }
        'Task' {
            $taskId = $Record
            if ($FixtureMode) {
                if ($Record -cnotmatch '^(FIX-[A-Z0-9-]+)@([a-f0-9]{64})\z') {
                    throw 'Select the task from an exact fixture observation.'
                }
                $taskId = $Matches[1]
                $expectedGeneration = $Matches[2]
            }
            Get-Section 'Task context' {
                if ($taskId -cnotmatch '^(NV-[0-9]{3}|FIX-[A-Z0-9-]+)\z') { throw 'Invalid task identity.' }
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
            Get-Section 'Handoff' {
                if ((Resolve-ContextRevision) -ceq $Revision) { Read-Execution Handoff 'codex' }
            }
        }
        'Continuity' {
            if ($FixtureMode) { Get-Section 'Fixture progress' { Read-Execution Progress 'codex' } }
            else { Get-Section 'Task Continuity' { Read-Continuity } }
        }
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
    if ($FixtureMode) {
        $generations = @($sections | Where-Object status -CEQ 'PASS' | ForEach-Object {
            $data = $_.data
            if ($data['revision']) { $data['revision'] }
            elseif ($data['managementRevision']) { $data['managementRevision'] }
        } | Sort-Object -Unique)
        if ($generations.Count -gt 1 -or ($expectedGeneration -and $generations.Count -and $generations[0] -cne $expectedGeneration)) {
            throw 'The fixture generation changed. Refresh the selected view.'
        }
    }
} catch {
    $sections = @(@{id=$Query;status='BLOCKED';reason=$_.Exception.Message})
}
$result = @{ schemaVersion=1; repository=$Repository; revision=$Revision; mode=$mode; query=$Query;
    record=$Record; observedUtc=[DateTime]::UtcNow.ToString('o'); sections=$sections }
[Console]::OutputEncoding = $encoding
$json = ConvertTo-Json -InputObject $result -Depth 48 -Compress
if ($encoding.GetByteCount($json) -gt 2MB) { throw 'Dashboard response exceeds the display limit.' }
[Console]::WriteLine($json)
