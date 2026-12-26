#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')

$ledgerPath = 'management/development-plans.json'
$masterRef = 'refs/heads/master'
$upstreamRef = 'refs/remotes/origin/master'
$utf8 = [Text.UTF8Encoding]::new($false, $true)
$recordFields = @('id', 'kind', 'title', 'parentId', 'scope', 'repository', 'revision', 'paths', 'status',
    'priority', 'order', 'description', 'dependencies', 'requirements', 'acceptanceCriteria',
    'specification', 'specificationPath', 'references', 'checkpointKey')
$lifecycleTargets = @{ Archive = 'archived'; Delete = 'deleted'; Restore = 'active' }
$progressFields = @('id', 'summary', 'status', 'changes', 'decisions', 'blockers', 'checkpointKey', 'repositoryRevision', 'evidence')

. (Join-Path $PSScriptRoot '../../runtime/planning/Validation.ps1')
. (Join-Path $PSScriptRoot '../../runtime/planning/Persistence.ps1')
. (Join-Path $PSScriptRoot '../../runtime/planning/Evidence.ps1')
. (Join-Path $PSScriptRoot '../../runtime/planning/Projection.ps1')
. (Join-Path $PSScriptRoot '../../runtime/planning/Lifecycle.ps1')
. (Join-Path $PSScriptRoot '../../runtime/planning/Publication.ps1')
. (Join-Path $PSScriptRoot '../../runtime/planning/Commands.ps1')

Export-ModuleMember -Function Stop-PlanOperation, ConvertFrom-PlanJson, Read-PlanText, Invoke-PlanAction
