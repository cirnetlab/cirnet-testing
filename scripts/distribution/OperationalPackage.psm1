Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')

$script:Utf8 = [Text.UTF8Encoding]::new($false, $true)
$script:Platform = 'windows-x64-mingw'
$script:Components = @(
    'bin/cirnet-task.exe', 'bin/cirnet-dashboard.exe',
    'bin/Qt6Core.dll', 'bin/Qt6Gui.dll', 'bin/Qt6Widgets.dll',
    'bin/libgcc_s_seh-1.dll', 'bin/libstdc++-6.dll', 'bin/libwinpthread-1.dll',
    'bin/platforms/qwindows.dll', 'bin/styles/qmodernwindowsstyle.dll',
    'notices/Qt-LICENSE.txt', 'notices/QtBase.spdx.json',
    'notices/MinGW-runtime.txt', 'notices/GCC-GPL-3.0.txt', 'notices/GCC-Runtime-Exception.txt',
    'notices/Winpthreads.txt', 'notices/Rust-COPYRIGHT-library.html',
    'notices/Rust-MIT.txt', 'notices/Rust-Apache-2.0.txt'
)
$script:EntryPoints = @(
    'desktop/read-core.ps1', 'scripts/task-continuity.ps1', 'scripts/task-execution.ps1',
    'scripts/task-quality.ps1', 'scripts/report-claim.ps1', 'scripts/verify-claim.ps1',
    'scripts/preview-owner-checks.mjs', 'scripts/eval-codex.ps1', 'scripts/eval-codex-model-smoke.ps1',
    'scripts/distribution/OperationalPackage.psm1',
    'AGENTS.md', 'LICENSE', 'LICENSING.md', 'THIRD_PARTY_NOTICES.md', 'VERSION'
)
$script:BacklogPaths = @('LICENSE-BACKLOG', 'PROVENANCE.md' | ForEach-Object { "third_party/backlog-md/$_" })
$script:BacklogV1Paths = @('LICENSE-BACKLOG', 'PROVENANCE.md' | ForEach-Object { "management/task-engine-poc/$_" })
# Format 1 packages produced before the workflow can omit the entire group.
$script:WorkflowPaths = @(
    'scripts/development-plan.ps1', 'scripts/management/DevelopmentPlan.psm1',
    'scripts/run-verification.ps1', 'scripts/quality/Independent.psm1'
)
# Frozen format 3 minimum. Additional runtime modules come from the pinned Git tree.
$script:Format3RuntimeMinimum = @(
    'runtime/continuity/Queries.ps1'
    'runtime/continuity/Workflow.ps1'
    'runtime/distribution/BuildIdentity.ps1'
    'runtime/environments/Toolchains.ps1'
    'runtime/execution/Queries.ps1'
    'runtime/knowledge/References.ps1'
    'runtime/knowledge/Search.ps1'
    'runtime/planning/Commands.ps1'
    'runtime/planning/Evidence.ps1'
    'runtime/planning/Lifecycle.ps1'
    'runtime/planning/Persistence.ps1'
    'runtime/planning/Projection.ps1'
    'runtime/planning/Publication.ps1'
    'runtime/planning/Queries.ps1'
    'runtime/planning/Validation.ps1'
    'runtime/quality/Queries.ps1'
    'runtime/quality/benchmark/Measurement.ps1'
    'runtime/quality/evidence/Activity.ps1'
    'runtime/quality/evidence/Publication.ps1'
    'runtime/quality/evidence/Stores.ps1'
    'runtime/quality/impact/Changes.ps1'
    'runtime/quality/impact/Selection.ps1'
    'runtime/quality/testing/Results.ps1'
    'runtime/quality/verification/Execution.ps1'
    'runtime/quality/verification/Request.ps1'
    'runtime/quality/verification/Run.ps1'
    'runtime/quality/verification/Snapshot.ps1'
    'runtime/repositories/Queries.ps1'
    'runtime/shared/DashboardQuery.ps1'
    'runtime/shared/Reader.ps1'
    'runtime/storage/Dashboard.ps1'
    'runtime/storage/Inventory.ps1'
    'runtime/storage/Transfer.ps1'
)
$script:SourceGroups = @(
    'runtime/(?:[a-z][a-z0-9-]*/)+[A-Za-z][A-Za-z0-9_-]*\.(?:ps1|psm1|mjs)',
    'knowledge/(?:[a-zA-Z0-9_-]+/)+[^/\\]+\.md',
    'scripts/(?:benchmark|continuity|execution|quality|shared|verification)/.+',
    'tests/(?:benchmark|quality/fixtures)/.+',
    'en/(?:AGENTS\.md|docs/.+|policies/.+|references/.+|rules/.+|skills/.+)',
    '(?:en|vi)/(?:hooks|templates|workflows)/.+\.md',
    'docs/(?:architecture-sources\.tsv|cirnetlab-FPGA-architecture-(?:en|vi)\.md|tai-lieu-kien-tuc-he-thong/.+-(?:en|vi)\.md)',
    'profiles/.+', 'knowledge/(?:en|vi|schema|workflows|hooks)/.+', 'third_party/(?:README\.md|manifest\.json)',
    'LICENSES/.+'
)
$script:SourcePattern = '^(?:' + ($script:SourceGroups -join '|') + ')\z'
$script:RequiredReferences = @(
    'scripts/shared/Bundle.psm1', 'scripts/shared/ControlledProcess.psm1', 'scripts/shared/ControlledProcess.cs',
    'scripts/continuity/Repository.psm1', 'scripts/continuity/Checkpoint.psm1', 'scripts/continuity/Verification.psm1',
    'scripts/continuity/Handoff.psm1', 'scripts/continuity/Discovery.psm1',
    'scripts/execution/Binding.psm1', 'scripts/execution/Providers.psm1',
    'scripts/quality/Evidence.psm1', 'scripts/quality/Impact.psm1',
    'scripts/quality/Adapters.psm1', 'scripts/quality/Benchmarks.psm1', 'scripts/quality/Fixture.psm1',
    'scripts/benchmark/run.ps1', 'scripts/benchmark/role.ps1', 'scripts/benchmark/Scenarios.psm1',
    'scripts/benchmark/report.mjs', 'scripts/benchmark/inspect-source.mjs', 'scripts/benchmark/rtl-observer.mjs',
    'tests/benchmark/cases.json', 'tests/benchmark/checks.mjs', 'tests/benchmark/fixtures/E01/accounts.mjs',
    'en/docs/context.md', 'en/docs/distribution.md', 'en/docs/development-management.md',
    'en/docs/behavioral-evaluation.md', 'en/docs/task-continuity.md', 'en/policies/architecture.md',
    'en/references/architecture-routing.md', 'docs/architecture-sources.tsv',
    'docs/cirnetlab-FPGA-architecture-en.md', 'docs/cirnetlab-FPGA-architecture-vi.md',
    'docs/tai-lieu-kien-tuc-he-thong/cirnetlab-architecture-en.md',
    'docs/tai-lieu-kien-tuc-he-thong/cirnetlab-architecture-vi.md',
    'docs/tai-lieu-kien-tuc-he-thong/cirnet-architecture-lab-first-en.md',
    'docs/tai-lieu-kien-tuc-he-thong/cirnet-architecture-lab-first-vi.md',
    'LICENSES/Apache-2.0.txt', 'LICENSES/GPL-3.0.txt'
)

function Read-OperationalJson([string]$Path, [string]$ExpectedHash, [string]$Label, [int[]]$Formats = @(1)) {
    if (![IO.File]::Exists($Path)) { throw "$Label is missing: '$Path'." }
    if ([IO.FileInfo]::new($Path).Length -gt 1MB) { throw "$Label exceeds the metadata size limit." }
    $bytes = [IO.File]::ReadAllBytes($Path)
    $hash = Get-CirnetPayloadHash -Bytes $bytes
    if ($ExpectedHash -cnotmatch '^[0-9a-fA-F]{64}\z' -or $hash -ne $ExpectedHash) {
        throw "$Label SHA-256 does not match the expected identity."
    }
    try { $value = $script:Utf8.GetString($bytes) | ConvertFrom-Json -AsHashtable -Depth 8 }
    catch { throw "$Label contains invalid JSON." }
    if ($value -isnot [Collections.IDictionary] -or $value['format'] -isnot [long] -or $value['format'] -notin $Formats) {
        throw "$Label has an unsupported format."
    }
    [pscustomobject]@{ Data = $value; Bytes = $bytes; Sha256 = $hash }
}

function Test-CirnetOperationalPath([string]$Relative) {
    return $Relative -cin ($script:EntryPoints + $script:Format3RuntimeMinimum + $script:WorkflowPaths + $script:Components + $script:BacklogPaths + $script:BacklogV1Paths + @(
        'operational.json', 'components.json', 'bin/qt.conf', 'Start-Dashboard.ps1'
    )) -or $Relative -cmatch $script:SourcePattern -or $Relative -cmatch '^toolkit/.+\z'
}

function Get-OperationalFiles($Rows, [string]$Root) {
    if ($Rows -isnot [array] -or !$Rows.Count -or $Rows.Count -gt 2048) { throw 'Invalid operational file manifest.' }
    $files = [Collections.Generic.Dictionary[string,string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($row in $Rows) {
        if ($row -isnot [Collections.IDictionary] -or $row['path'] -isnot [string] -or
            $row['sha256'] -isnot [string] -or $row['sha256'] -cnotmatch '^[0-9a-f]{64}\z' -or
            !(Test-CirnetOperationalPath $row['path']) -or $row['path'] -ceq 'operational.json' -or
            !$files.TryAdd($row['path'], $row['sha256'])) { throw "Invalid or duplicate operational file manifest entry. Check '$($row.path)'." }
        $path = Resolve-CirnetPath -Root $Root -Relative $row['path']
        if (![IO.File]::Exists($path) -or (Get-CirnetHash -Path $path) -cne $row['sha256']) {
            throw "Operational file is missing or its SHA-256 changed: '$($row['path'])'."
        }
    }
    return $files
}

function Read-OperationalComponents([string]$Root, [string]$ExpectedHash) {
    $path = Resolve-CirnetPath -Root $Root -Relative 'components.json'
    $manifest = Read-OperationalJson $path $ExpectedHash 'Operational component manifest'
    $data = $manifest.Data
    if ($data['platform'] -cne $script:Platform -or $data['revision'] -cnotmatch '^[0-9a-f]{40}\z' -or
        $data['qtVersion'] -cnotmatch '^6\.\d+\.\d+\z' -or $data['mingwVersion'] -cnotmatch '^\d+\.\d+\.\d+\z') {
        throw 'Unsupported operational component platform or provenance.'
    }
    foreach ($name in @('core', 'dashboard')) {
        $build = $data[$name]
        if ($build -isnot [Collections.IDictionary] -or $build['sourceSha256'] -cnotmatch '^[0-9a-f]{64}\z' -or
            $build['evidenceSha256'] -cnotmatch '^[0-9a-f]{64}\z' -or $build['toolchain'] -isnot [string] -or
            $build['toolchain'] -cnotmatch '^[a-zA-Z0-9 ._+()/-]{1,100}\z') {
            throw "Operational $name build provenance is absent or invalid."
        }
    }
    $files = Get-OperationalFiles $data['files'] $Root
    if ($files.Count -ne $script:Components.Count -or @($files.Keys | Where-Object { $_ -cnotin $script:Components }).Count) {
        throw 'Operational components differ from the reviewed Windows x64 runtime selection.'
    }
    $manifest | Add-Member -NotePropertyName Files -NotePropertyValue $files -PassThru
}

. (Join-Path $PSScriptRoot '../../runtime/distribution/BuildIdentity.ps1')

function Get-CirnetOperationalSourcePaths {
    param([string[]]$TrackedPaths)
    $required = $script:EntryPoints + $script:Format3RuntimeMinimum + $script:BacklogPaths + $script:WorkflowPaths +
        @('scripts/quality/Product.psm1','scripts/shared/KnowledgeProfile.psm1','profiles/default/knowledge.tsv')
    $paths = [Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($path in $required + $TrackedPaths) {
        if ($path -cnotin $required -and $path -cnotmatch $script:SourcePattern) { continue }
        if ($path -match '(^|/)\.{1,2}(/|$)|//|[\\\x00-\x1f]') { throw "Unsafe operational path '$path'." }
        if ($paths.Add($path) -and !$seen.Add($path)) { throw "Operational path collision '$path'." }
    }
    $paths
}

function Get-CirnetOperationalPayload {
    param([string]$Root, [string]$Components, [string]$ComponentsSha256, [string[]]$SourcePaths,
        $ToolkitPayload, $ToolkitManifest)

    $componentRoot = Resolve-CirnetRoot -Path $Components
    $component = Read-OperationalComponents $componentRoot $ComponentsSha256
    $identity = Get-CirnetOperationalBuildIdentity -Source $Root
    if ($component.Data['revision'] -cne $ToolkitManifest.revision -or
        $component.Data['core']['sourceSha256'] -cne $identity.core -or
        $component.Data['dashboard']['sourceSha256'] -cne $identity.dashboard) {
        throw 'Operational component build provenance does not match the selected source revision and bytes.'
    }
    $files = [ordered]@{ 'components.json' = $component.Bytes }
    $files['bin/qt.conf'] = $script:Utf8.GetBytes("[Paths]`nPrefix=.`nPlugins=.`n")
    $files['Start-Dashboard.ps1'] = [IO.File]::ReadAllBytes((Resolve-CirnetPath -Root $Root -Relative 'scripts/distribution/Start-Dashboard.ps1'))
    foreach ($path in $SourcePaths) {
        $files[$path] = [IO.File]::ReadAllBytes((Resolve-CirnetPath -Root $Root -Relative $path))
    }
    foreach ($path in $script:Components) {
        $bytes = [IO.File]::ReadAllBytes((Resolve-CirnetPath -Root $componentRoot -Relative $path))
        if ((Get-CirnetPayloadHash -Bytes $bytes) -cne $component.Files[$path]) {
            throw "Operational component changed during collection: '$path'."
        }
        $files[$path] = $bytes
    }
    foreach ($path in $ToolkitPayload.Keys) { $files["toolkit/$path"] = $ToolkitPayload[$path] }
    $files['toolkit/bundle.json'] = $script:Utf8.GetBytes(($ToolkitManifest | ConvertTo-Json -Depth 5) + "`n")
    $paths = [string[]]@($files.Keys)
    [Array]::Sort($paths, [StringComparer]::Ordinal)
    $records = @(foreach ($path in $paths) { [ordered]@{ path = $path; sha256 = Get-CirnetPayloadHash -Bytes $files[$path] } })
    $manifest = [ordered]@{
        format = 3; profile = $ToolkitManifest.profile; profileSha256 = $ToolkitManifest.profileSha256
        platform = $script:Platform; version = $ToolkitManifest.version; revision = $ToolkitManifest.revision
        dirty = $ToolkitManifest.dirty; componentsSha256 = $component.Sha256; distribution = 'local-qualification-only'
        files = $records
    }
    $files['operational.json'] = $script:Utf8.GetBytes(($manifest | ConvertTo-Json -Depth 5) + "`n")
    return $files
}

function Read-CirnetOperationalPackage {
    param([string]$Source, [string]$ManifestSha256)
    $root = Resolve-CirnetRoot -Path $Source
    $metadata = Read-OperationalJson (Resolve-CirnetPath -Root $root -Relative 'operational.json') $ManifestSha256 'Operational manifest' @(1,2,3)
    $data = $metadata.Data
    if ($data['platform'] -cne $script:Platform -or $data['distribution'] -cne 'local-qualification-only' -or
        $data['version'] -isnot [string] -or !(Test-CirnetVersion $data['version']) -or
        $data['revision'] -cnotmatch '^[0-9a-f]{40}\z' -or $data['dirty'] -isnot [bool]) {
        throw 'Operational manifest has invalid version, platform, revision or distribution metadata.'
    }
    $files = Get-OperationalFiles $data['files'] $root
    $components = Read-OperationalComponents $root $data['componentsSha256']
    if ($components.Data['revision'] -cne $data['revision']) { throw 'Operational component revision mismatch.' }
    foreach ($path in $components.Files.Keys) {
        if ($components.Files[$path] -cne $files[$path]) { throw "Operational component manifest mismatch: '$path'." }
    }
    $references = if ($data.format -eq 3) {
        @($script:RequiredReferences | ForEach-Object { $_ -creplace '^en/', 'knowledge/en/' })
    } else { $script:RequiredReferences }
    if ($data.format -eq 3) { $references += $script:Format3RuntimeMinimum }
    foreach ($path in ($script:EntryPoints + $references + @('components.json', 'bin/qt.conf', 'Start-Dashboard.ps1', 'toolkit/bundle.json'))) {
        if (!$files.ContainsKey($path)) { throw "Operational package is missing required file '$path'." }
    }
    $currentBacklog = @($script:BacklogPaths | Where-Object { $files.ContainsKey($_) }).Count
    $oldBacklog = @($script:BacklogV1Paths | Where-Object { $files.ContainsKey($_) }).Count
    $currentLayout = $currentBacklog -eq $script:BacklogPaths.Count -and $oldBacklog -eq 0
    $oldLayout = $data.format -eq 1 -and $oldBacklog -eq $script:BacklogV1Paths.Count -and $currentBacklog -eq 0
    if (!$currentLayout -and !$oldLayout) { throw 'Operational package contains an incomplete or mixed Backlog notice layout.' }
    if ($data.format -ge 2 -and (!$files.ContainsKey('scripts/shared/KnowledgeProfile.psm1') -or
        !$files.ContainsKey('profiles/default/knowledge.tsv'))) { throw 'Operational package is missing its knowledge profile.' }
    $workflowCount = @($script:WorkflowPaths | Where-Object { $files.ContainsKey($_) }).Count
    if (($data.format -ge 2 -or $workflowCount -gt 0) -and $workflowCount -ne $script:WorkflowPaths.Count) {
        throw 'Operational package contains an incomplete planning or independent verification workflow.'
    }
    $toolkit = Read-CirnetBundle -Source (Resolve-CirnetPath -Root $root -Relative 'toolkit')
    if ($toolkit.Manifest.version -cne $data['version'] -or $toolkit.Manifest.revision -cne $data['revision'] -or
        $toolkit.Manifest.dirty -ne $data['dirty']) { throw 'Operational and Toolkit manifest provenance differ.' }
    if ($data.format -eq 3 -or $toolkit.Manifest.format -eq 3) {
        if ($data.format -ne 3 -or $toolkit.Manifest.format -ne 3 -or
            $data['profile'] -cne $toolkit.Manifest.profile -or $data['profileSha256'] -cne $toolkit.Manifest.profileSha256 -or
            $files["profiles/$($toolkit.Manifest.profile)/knowledge.tsv"] -cne $toolkit.Manifest.profileSha256) {
            throw 'Operational profile identity or digest mismatch.'
        }
    }
    foreach ($row in $toolkit.Manifest.files) {
        if ($files["toolkit/$($row.path)"] -cne $row.sha256) {
            throw "Operational manifest does not cover Toolkit payload '$($row.path)'."
        }
    }
    $files.Add('operational.json', $metadata.Sha256)
    $directoryCount = 0
    foreach ($item in Get-ChildItem -LiteralPath $root -Force -Recurse) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Operational package contains a reparse point.' }
        if ($item.PSIsContainer) { if (++$directoryCount -gt 2048) { throw 'Operational package contains too many directories.' }; continue }
        $relative = [IO.Path]::GetRelativePath($root, $item.FullName).Replace('\', '/')
        if (!$files.ContainsKey($relative)) { throw "Unexpected operational package file '$relative'." }
    }
    [pscustomobject]@{ Root = $root; Manifest = $data; ManifestSha256 = $metadata.Sha256; Files = $files }
}

Export-ModuleMember -Function Get-CirnetOperationalBuildIdentity, Get-CirnetOperationalPayload,
    Get-CirnetOperationalSourcePaths, Read-CirnetOperationalPackage, Test-CirnetOperationalPath
