#requires -Version 7.2
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Checkpoint.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot '../continuity/Artifacts.psm1')
Import-Module (Join-Path $PSScriptRoot 'Adapters.psm1')
Import-Module (Join-Path $PSScriptRoot 'Product.psm1')
Import-Module (Join-Path $PSScriptRoot 'Toolchains.psm1')

$script:encoding = [Text.UTF8Encoding]::new($false, $true)
$script:sourcePaths = @(
    'core/knowledge/architecture.rs', 'core/knowledge/changelog.rs', 'core/knowledge/check_docs.rs',
    'core/knowledge/checker.rs', 'core/knowledge/context.rs', 'core/knowledge/document_hygiene.rs',
    'core/knowledge/markdown.rs', 'core/knowledge/mod.rs', 'core/knowledge/profile.rs', 'core/shared/integrity/mod.rs', 'core/shared/integrity/sha256.rs', 'tests/check_docs.rs'
)
$script:checks = [ordered]@{
    'rust-test' = @{ label = 'Rust documentation checker regression suite'; kind = 'test' }
    'rust-benchmark' = @{ label = 'Rust documentation checker read-only scan'; kind = 'software-benchmark' }
}
$script:prerequisites = @(
    'Exact local Git commit with the documentation checker Rust sources and regression suite'
    'Owner-reviewed local Rust compiler and host linker (MSVC toolchain on Windows)'
    'Writable verification storage outside Git worktrees'
)
$script:environmentNames = @('SystemRoot', 'SystemDrive', 'ComSpec', 'WINDIR', 'PATH', 'LIB', 'LIBPATH', 'INCLUDE',
    'WindowsSdkDir', 'WindowsSDKVersion', 'VCINSTALLDIR', 'VCToolsInstallDir')
$script:requestKeys = @{
    Discover = @(); ConfigurationChoices = @('profilePaths'); ProfileChoices = @('profilePaths'); GenerateProfile = @(); Preview = @('checkId'); Run = @('checkId', 'fingerprint', 'authorized', 'runId')
    Status = @('runId'); Cancel = @('runId'); History = @(); Export = @('runId')
    Compare = @('runId', 'baselineRunId')
    Activity = @('limit', 'offset', 'kind', 'status', 'state', 'lifecycle', 'from', 'to', 'search', 'repositories', 'workingRevisions', 'sort', 'descending', 'baselineFor', 'workload')
}
$script:logLimit = 256KB
$script:reportLimit = 256KB
$script:sampleCount = 20
$script:workload = 'valid_tree_is_read_only'
$script:windowsSuffix = if ($IsWindows) { '.exe' } else { '' }

$script:verificationEntry = $PSCommandPath
$script:verificationRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$script:verificationModules = @(
    'runtime/quality/verification/Request.ps1'
    'runtime/quality/verification/Snapshot.ps1'
    'runtime/quality/evidence/Stores.ps1'
    'runtime/quality/evidence/Activity.ps1'
    'runtime/quality/verification/Execution.ps1'
    'runtime/quality/benchmark/Measurement.ps1'
    'runtime/quality/evidence/Publication.ps1'
    'runtime/quality/verification/Run.ps1'
    'runtime/quality/testing/Results.ps1'
)
foreach ($file in $script:verificationModules) { . (Join-Path $script:verificationRoot $file) }

function Invoke-CirnetIndependentVerification {
    param([string]$Action, [string]$Repository, [string]$Revision, [string]$Engine, [string]$RequestFile,
        [string]$StorageRoot, [string]$ProductProfile, [string[]]$RelatedRepository)

    $request = Read-VerificationRequest $Action $RequestFile
    $selected = Get-ContinuityRepository $Repository
    if ($Action -cin @('ConfigurationChoices', 'ProfileChoices')) {
        return New-VerificationResponse 'PASS' (Get-VerificationConfigurationChoices $selected $StorageRoot $request.profilePaths ($Action -ceq 'ProfileChoices'))
    }
    if ($Action -ceq 'GenerateProfile') {
        return New-VerificationResponse 'PASS' (New-CirnetSoftwareProfile $selected $Revision)
    }
    if ($ProductProfile -and $Action -cin @('Discover', 'Preview', 'Run')) {
        $profile = Read-CirnetProductProfile $selected $Revision $ProductProfile
        $reviewedRelated = @($profile.companions | ForEach-Object { $_.repository })
        if ($reviewedRelated.Count) {
            if ($RelatedRepository -and (@($RelatedRepository | Sort-Object) -join '|') -cne (@($reviewedRelated | Sort-Object) -join '|')) {
                throw 'The related repository selection does not match the reviewed profile.'
            }
            $RelatedRepository = $reviewedRelated
        }
        $storage = Get-VerificationStorage $StorageRoot $selected $RelatedRepository -Build
        if ($Action -ceq 'Discover') {
            $toolchains = Get-CirnetToolchainsEnvironment $selected.root $Revision
            $capabilities = @(Get-CirnetProductCapabilities $profile $storage {
                param($root) Get-VerificationEnvironment $root $toolchains
            } $toolchains)
            return New-VerificationResponse 'PASS' @{ repository = $selected.root; revision = $Revision; capabilities = $capabilities }
        }
        if (!$profile.checks.Contains($request.checkId) -or $request.checkId -cnotin $profile.checks.Keys) {
            throw 'Select a product check from the reviewed profile.'
        }
        if ($Action -ceq 'Run' -and ($request.authorized -isnot [bool] -or !$request.authorized -or
            $request.fingerprint -isnot [string] -or $request.fingerprint -cnotmatch '^[a-f0-9]{64}\z')) {
            throw 'Execution requires explicit owner authorization and the preview fingerprint.'
        }
        $toolchains = Get-CirnetToolchainsEnvironment $selected.root $Revision (Get-CirnetProductTool $profile.checks[$request.checkId])
        $environment = Get-VerificationEnvironment $selected.root $toolchains
        $product = New-CirnetProductPlan $profile $profile.checks[$request.checkId] $environment $storage $toolchains
        $plan = $product.plan
        if ($Action -ceq 'Preview') { return New-VerificationResponse 'PASS' $plan }
        if ($request.fingerprint -cne $plan.fingerprint) { throw 'The authorized product fingerprint changed. Preview the check again.' }
        $allocated = Get-VerificationStorage $StorageRoot $selected $RelatedRepository -Build -Create
        if ($allocated -cne $storage) { throw 'The authorized artifact workspace changed. Preview the check again.' }
        return Invoke-VerificationPlan $plan $null $product.environment $allocated $request.runId $product
    }
    if ($Action -ceq 'Discover') {
        $reason = 'The sources and reviewed compiler are available. The host linker is checked during execution.'
        $availability = 'AVAILABLE'
        try {
            $null = Get-VerificationSnapshot $selected $Revision
            $compiler = Get-VerificationCompiler $Engine
            $toolchains = Get-CirnetToolchainsEnvironment $selected.root $Revision
            if ($toolchains) { Assert-ToolchainsTool $toolchains 'rustc' $compiler.sha256 }
        }
        catch { $availability = 'BLOCKED'; $reason = $_.Exception.Message }
        $capabilities = @(
            foreach ($id in $script:checks.Keys) {
                [ordered]@{
                    id = $id; label = $script:checks[$id].label; kind = $script:checks[$id].kind
                    integration = 'native'; availability = $availability; reason = $reason; prerequisites = $script:prerequisites
                }
            }
            foreach ($entry in (Get-CirnetQualityTools -Repository $selected.root -CatalogOnly)) {
                [ordered]@{
                    id = $entry.id; label = $entry.id; kind = 'analysis'; integration = $entry.integration
                    availability = $entry.availability; reason = $entry.reason
                    capabilities = $entry.capabilities; prerequisites = $entry.prerequisites
                }
            }
            [ordered]@{
                id = 'agent-benchmark'; label = 'AI Agent benchmark'; kind = 'agent-benchmark'
                integration = 'separate'; availability = 'NOT_RUN'
                reason = 'Existing Agent evaluation entrypoint requires separate authorization.'
                prerequisites = @('Separately authorized and configured Agent evaluation')
            }
        )
        return New-VerificationResponse 'PASS' @{ repository = $selected.root; revision = $Revision; capabilities = $capabilities }
    }
    if ($Action -cin @('Preview', 'Run')) {
        if ($Action -ceq 'Run' -and ($request.authorized -isnot [bool] -or !$request.authorized -or
            $request.fingerprint -isnot [string] -or $request.fingerprint -cnotmatch '^[a-f0-9]{64}\z')) {
            throw 'Execution requires explicit owner authorization and the preview fingerprint.'
        }
        if ($request.checkId -cnotin $script:checks.Keys) { throw 'Select a supported native software check or choose a reviewed product profile.' }
        $compiler = Get-VerificationCompiler $Engine
        $sources = Get-VerificationSnapshot $selected $Revision
        $toolchains = Get-CirnetToolchainsEnvironment $selected.root $Revision
        $environment = Get-VerificationEnvironment $selected.root $toolchains
        $storage = Get-VerificationStorage $StorageRoot $selected $RelatedRepository -Build
        if ($toolchains) {
            Assert-ToolchainsTool $toolchains 'rustc' $compiler.sha256
            $managedCompiler = Get-VerificationCompiler (Get-ToolchainsExecutable $toolchains 'rustc')
            if ($IsWindows -and $managedCompiler.linker.sha256 -cne $compiler.linker.sha256) {
                throw 'The reviewed Rust linker differs from the managed compiler kit.'
            }
            $compiler = $managedCompiler
            $environment.RUSTC = $compiler.path
        }
        $plan = New-VerificationPlan $selected $Revision $compiler $sources $request.checkId $environment $storage $toolchains
        if ($Action -ceq 'Preview') { return New-VerificationResponse 'PASS' $plan }
        if ($request.fingerprint -cne $plan.fingerprint) { throw 'The authorized command and source fingerprint changed. Preview the check again.' }
        $allocated = Get-VerificationStorage $StorageRoot $selected $RelatedRepository -Build -Create
        if ($allocated -cne $storage) { throw 'The authorized artifact workspace changed. Preview the check again.' }
        return Invoke-VerificationPlan $plan $sources $environment $allocated $request.runId
    }

    $storage = Get-VerificationStorage $StorageRoot $selected
    $config = try { Get-CirnetStorageConfiguration $selected }
        catch { if (!$StorageRoot) { throw } }
    $central = $config -and (!$StorageRoot -or (Test-ContinuityInside $config.root $storage))
    $stores = @($storage; if ($central -and $Action -cne 'Activity') { Get-VerificationReadStores $selected }) | Select-Object -Unique
    $stores = @($stores)
    switch -CaseSensitive ($Action) {
        'Activity' { New-VerificationResponse 'PASS' (Get-VerificationActivity $storage $selected.root $request -DiscoverStorage:$central -Revision $Revision) }
        'History' {
            $runs = @(foreach ($store in $stores) { Get-VerificationHistory $store $selected.root })
            $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
            $history = @($runs | Where-Object { $seen.Add($_.runId) } | Sort-Object completedAt -Descending | Select-Object -First 30)
            New-VerificationResponse 'PASS' @{ runs = $history }
        }
        { $_ -cin @('Status', 'Cancel') } {
            $runStore = Select-VerificationRunStore $stores $request.runId
            Get-VerificationRunState $runStore $request.runId $selected.root -Cancel:($Action -ceq 'Cancel')
        }
        'Export' {
            $report = Read-VerificationRecord (Select-VerificationRunStore $stores $request.runId) $request.runId 'report.json' $selected.root
            if (!$report) { throw 'The selected verification run has no completed report.' }
            New-VerificationResponse 'PASS' @{ report = $report }
        }
        'Compare' {
            $baseline = Read-VerificationRecord (Select-VerificationRunStore $stores $request.baselineRunId) $request.baselineRunId 'report.json' $selected.root
            $candidate = Read-VerificationRecord (Select-VerificationRunStore $stores $request.runId) $request.runId 'report.json' $selected.root
            New-VerificationResponse 'PASS' (Get-VerificationComparison $baseline $candidate)
        }
    }
}

Export-ModuleMember -Function Invoke-CirnetIndependentVerification
