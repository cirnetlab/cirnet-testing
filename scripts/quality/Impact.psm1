#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot '../continuity/Repository.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')

$dependencyPattern = '(?:^|/)(?:Cargo\.(?:toml|lock)|rust-toolchain(?:\.toml)?|package(?:-lock)?\.json|(?:pnpm-lock|pnpm-workspace)\.yaml|yarn\.lock|bun\.lockb?|CMakeLists\.txt|CMake(?:User)?Presets\.json|requirements[^/]*\.(?:lock|txt)|pyproject\.toml|vcpkg(?:-configuration)?\.json|conanfile\.(?:txt|py)|\.gitattributes|\.gitmodules|\.npmrc|(?:\.cargo|\.github/workflows)/.+|(?:vite|vitest|eslint|playwright)\.config\.[^/]+|tsconfig(?:\.[^/]+)?\.json)\z'
$documentationPattern = '\.(?:md|rst|adoc)\z'
$requirementPattern = '(?:^|/)(?:requirements|acceptance|criteria|coverage-mapping|specs?|plans?|verification)(?:[./-]|\z)|(?:^|/)(?:AGENTS|SKILL)\.md\z|^management/context/'
$contractPattern = '(?:^|/)(?:contracts?|schemas?|generated|bindings|sdk|openapi)(?:/|[-.])|(?:^|/)(?:release-set|contracts-version|public-sdk)[^/]*\.(?:json|toml)\z|\.(?:proto|fbs)\z'
$fixtureUnitPattern = '^src/.+\.mjs\z|^tests/(?!docs\.test\.mjs\z).+\.mjs\z'
$fixtureDocsPattern = '^docs/.+\.md\z|^tests/docs\.test\.mjs\z'
$reviewedNativePattern = '^(?:core/|runtime/|scripts/(?:quality|continuity|shared|execution|verification|benchmark|management)/|tests/(?:core|quality|continuity|execution|verification|benchmark|management)/)|^scripts/(?:task-quality|task-continuity|task-execution|verify-claim|report-claim|development-plan|run-verification)\.ps1\z'
$ownerGuides = @{
    'cirnet-rules' = @('knowledge/en/docs/development-management.md', 'knowledge/en/docs/distribution.md', 'knowledge/en/rules/testing.md',
        'en/docs/development-management.md', 'en/docs/distribution.md', 'en/rules/testing.md')
    'cirnet-contracts' = @('docs/en/verification.md', 'docs/en/api/compatibility.md')
    'cirnet-interface' = @('docs/en/contributing/verification.md')
    'cirnet-remote' = @('docs/en/contributing/rust-verification.md')
    'cirnet-simulator' = @('docs/en/contributing/verification.md')
    'cirnet-embedded-hardware' = @('docs/en/verification.md')
}
$contractConsumers = @{
    'cirnet-contracts' = @('cirnet-hardware', 'cirnet-interface', 'cirnet-remote')
    'cirnet-remote' = @('cirnet-hardware', 'cirnet-interface')
    'cirnet-hardware' = @('cirnet-remote')
    'cirnet-format-project' = @('cirnet-project-manager')
}

. (Join-Path $PSScriptRoot '../../runtime/quality/impact/Changes.ps1')

function Get-ImpactDiscovery($Repository, $Owner, $Files, [string[]]$ChangedPaths, [switch]$IncludeWorktree) {
    $manifestNames = @('Cargo.toml', 'package.json', 'CMakePresets.json')
    $manifests = [Collections.Generic.SortedSet[string]]::new([StringComparer]::Ordinal)
    foreach ($name in $manifestNames) { [void]$manifests.Add($name) }
    foreach ($path in $ChangedPaths) {
        for ($slash = $path.LastIndexOf('/'); $slash -ge 0; $slash = $path.LastIndexOf('/', $slash - 1)) {
            foreach ($name in $manifestNames) { [void]$manifests.Add($path.Substring(0, $slash + 1) + $name) }
            if ($slash -eq 0) { break }
        }
    }
    $present = @($manifests | Where-Object { $Files.ContainsKey($_) -and $Files[$_].mode -in @('100644', '100755') })
    $result = [ordered]@{
        status = 'UNAVAILABLE'; provenance = 'scripts/preview-owner-checks.mjs'
        ownerGuides = @($ownerGuides[$Owner] | Where-Object { $_ -and $Files.ContainsKey($_) })
        sources = @(); commands = @(); executionStatus = 'NOT_RUN'; authorization = 'NOT_GRANTED_BY_PREVIEW'
        inputKind = if ($IncludeWorktree) { 'worktree' } else { 'candidate-tree' }
        reason = 'No supported manifest was identified in the selected scope.'
    }
    if (-not $present.Count) { return $result }
    $node = Get-Command node -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $node -or $present.Count -gt 16) {
        $result.reason = 'Node is unavailable or the supported manifest preview limit was exceeded.'
        return $result
    }
    $scriptPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'preview-owner-checks.mjs'
    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = $node.Path
    $info.WorkingDirectory = [IO.Path]::GetDirectoryName($scriptPath)
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $info.RedirectStandardError = $true
    foreach ($name in @('NODE_OPTIONS', 'NODE_PATH', 'NODE_V8_COVERAGE', 'NODE_COMPILE_CACHE')) {
        [void]$info.Environment.Remove($name)
    }
    $info.Environment['NODE_DISABLE_COMPILE_CACHE'] = '1'
    foreach ($value in @($scriptPath, '--root', $Repository.root)) { $info.ArgumentList.Add($value) }
    foreach ($manifest in $present) { $info.ArgumentList.Add('--manifest'); $info.ArgumentList.Add($manifest) }
    $process = Invoke-CirnetControlledProcess -Info $info -TimeoutSeconds 20 -StdoutLimit 512KB -StderrLimit 32KB
    if ($process.State -ne 'Finished' -or $process.ExitCode -ne 0 -or $process.StdoutOverflow) {
        $result.status = 'BLOCKED'
        $result.reason = 'The bounded owner manifest preview could not be read safely.'
        return $result
    }
    $parsed = [Text.Encoding]::UTF8.GetString($process.Stdout) | ConvertFrom-Json -AsHashtable
    foreach ($source in $parsed.sources) {
        if (-not $IncludeWorktree) {
            $oid = $Files[$source.path].objectId
            $size = (Invoke-ContinuityGit $Repository.root @('cat-file', '-s', $oid)).Text.TrimEnd()
            if ($size -cnotmatch '\A[0-9]{1,6}\z' -or [int]$size -gt 128KB) { continue }
            $bytes = (Invoke-ContinuityGit $Repository.root @('cat-file', 'blob', $oid) -RawOutput).Bytes
            $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([byte[]]$bytes)).ToLowerInvariant()
            if ($digest -cne $source.sha256) { continue }
        }
        $result.sources += $source
        $result.commands += @($parsed.checks | Where-Object source -CEQ $source.path)
    }
    if ($result.commands.Count) {
        $result.status = 'DISCOVERED'
        $result.reason = 'Previewed owner-declared checks. Coverage and execution authorization still require owner evidence.'
    } else {
        $result.reason = 'No owner-declared check was available from manifests matching the selected inputs.'
    }
    $result
}

. (Join-Path $PSScriptRoot '../../runtime/quality/impact/Selection.ps1')

Export-ModuleMember -Function Get-CirnetQualityImpact
