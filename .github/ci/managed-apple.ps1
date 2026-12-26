# The pinned Toolchains smoke verifies Apple Clang and CLI but defers DevKit verification on Darwin.
# Exercise the real DevKit entry point against this checkout in a fresh user store.
#requires -Version 7.4
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
if (!$IsMacOS -or $env:CI_TARGET -cne 'aarch64-apple-darwin') { throw 'Native Apple Silicon required.' }
$repo = $env:GITHUB_WORKSPACE
Set-Location -LiteralPath $repo
$env:CIRNET_STORAGE = $env:CIRNET_CI_STORAGE
$env:CIRNET_TOOLCHAINS_ROOT = Join-Path $env:CIRNET_CI_SCRATCH 'apple-state'
$env:CIRNET_TOOLCHAINS_EXE = Join-Path $env:CARGO_TARGET_DIR 'release/cirnet-toolchains'
$env:CIRNET_TOOLCHAINS_SHA256 = (Get-Content "$env:RUNNER_TEMP/cirnet-ci-logs/verified-toolchains-binary.sha256" -Raw).Trim()
$env:CIRNET_DEVKIT_MANAGED_TOOLS = '1'
$env:CIRNET_TOOLCHAINS_IDLE_SECONDS = '60'
Import-Module ./scripts/quality/Toolchains.psm1
try {
    $resolved = Get-CirnetToolchainsEnvironment $repo $env:DEVKIT_REVISION
    $compiler = Get-ToolchainsExecutable $resolved rustc
    $allocation = ./scripts/continuity/storage.ps1 -Action AllocateArtifacts -Repository $repo -Purpose verification |
        ConvertFrom-Json -AsHashtable
    if ($allocation.status -cne 'PASS') { throw $allocation.reason }
    foreach ($entry in $allocation.result.environment.GetEnumerator()) {
        [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value)
    }
    $arguments = @('-NoProfile','-NonInteractive','-File','./scripts/run-verification.ps1',
        '-Repository',$repo,'-Revision',$env:DEVKIT_REVISION,'-Engine',$compiler,
        '-StorageRoot',(Join-Path $allocation.result.directory 'verification/v1'))
    $preview = '{"checkId":"rust-test"}' | pwsh @arguments -Action Preview | ConvertFrom-Json -AsHashtable -Depth 80
    if ($preview.status -cne 'PASS') { throw 'Managed Rust preview failed.' }
    $request = @{checkId='rust-test'; authorized=$true; fingerprint=$preview.result.fingerprint; runId=[guid]::NewGuid().ToString('N')}
    $result = $request | ConvertTo-Json -Compress | pwsh @arguments -Action Run | ConvertFrom-Json -AsHashtable -Depth 80
    if ($result.status -cne 'PASS') { throw "Managed verification failed. $($result.reason)" }
} finally {
    '{"version":1,"request":{"action":"stop"}}' | & $env:CIRNET_TOOLCHAINS_EXE request | Out-Null
}
