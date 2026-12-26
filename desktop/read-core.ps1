#requires -Version 7.2
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Overview','WorkingPlans','Repositories','Roadmap','Tasks','Task','TaskHandoff','TaskVerification','Agents',
        'Continuity','Quality','Benchmark','Evidence','Rules','Workspace','Archive','Document','SearchDocuments')][string]$Query,
    [Parameter(Mandatory)][string]$Repository,
    [Parameter(Mandatory)][ValidatePattern('^[a-f0-9]{40}\z')][string]$Revision,
    [Parameter(Mandatory)][string]$Engine,
    [string]$Profile,
    [string]$Record = '',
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
Import-Module (Join-Path $scripts 'shared/KnowledgeProfile.psm1')
$encoding = [Text.UTF8Encoding]::new($false, $true)
$options = @{}
$engineRevision = $Revision
$contextRevision = ''

. (Join-Path $rules 'runtime/shared/Reader.ps1')
. (Join-Path $rules 'runtime/planning/Queries.ps1')
. (Join-Path $rules 'runtime/repositories/Queries.ps1')
. (Join-Path $rules 'runtime/execution/Queries.ps1')
. (Join-Path $rules 'runtime/quality/Queries.ps1')
. (Join-Path $rules 'runtime/continuity/Queries.ps1')
. (Join-Path $rules 'runtime/knowledge/References.ps1')
. (Join-Path $rules 'runtime/knowledge/Search.ps1')
. (Join-Path $rules 'runtime/shared/DashboardQuery.ps1')
