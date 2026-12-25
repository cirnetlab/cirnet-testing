#requires -Version 7.4
$ErrorActionPreference = 'Stop'
if ($env:INTEGRATION_RESULT -cne 'success') { throw 'Native integration did not pass.' }
$destination = Join-Path $env:RUNNER_TEMP 'testing-release'
New-Item -ItemType Directory -Path $destination | Out-Null
$logs = Join-Path $env:RUNNER_TEMP 'cirnet-ci-logs'
$hostInfo = Get-Content "$logs/environment.json" -Raw | ConvertFrom-Json
if ($hostInfo.target -cne $env:CI_TARGET -or (git rev-parse HEAD) -cne $env:TESTING_REVISION) {
    throw 'Release source or platform changed.'
}
$consumers = [ordered]@{}
foreach ($item in @(@('toolchains','cirnet-toolchains'), @('cli','cnl'))) {
    $id, $binary = $item
    if ($IsWindows) { $binary += '.exe' }
    $digest = (Get-Content "$logs/verified-$id-binary.sha256" -Raw).Trim()
    $path = Join-Path $env:CIRNET_CI_SCRATCH "integration/release/$binary"
    if ($digest -cnotmatch '^[a-f0-9]{64}$' -or (Get-FileHash -LiteralPath $path).Hash -ine $digest) {
        throw "Verified consumer changed. $id"
    }
    $consumers[$id] = $digest
}
$files = [ordered]@{}
foreach ($name in 'check-docs','cirnet-task') {
    $file = if ($IsWindows) { "$name.exe" } else { $name }
    $source = Join-Path $env:CARGO_TARGET_DIR "release/$file"
    $files[$file] = (Get-FileHash -LiteralPath $source).Hash.ToLowerInvariant()
    Copy-Item -LiteralPath $source -Destination $destination
}
New-Item -ItemType Directory -Path "$destination/LICENSES" | Out-Null
foreach ($file in 'LICENSE','THIRD_PARTY_NOTICES.md','LICENSES/GPL-3.0.txt','LICENSES/Apache-2.0.txt','LICENSES/BSD-3-Clause.txt') {
    $files[$file] = (Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant()
    Copy-Item -LiteralPath $file -Destination (Join-Path $destination $file)
}
if ($env:GITHUB_ACTIONS -cne 'true') { throw 'Release staging requires the native workflow.' }
$metadata = [ordered]@{
    revision=$env:TESTING_REVISION; toolchains=$env:CIRNET_TOOLCHAINS_BUILD_REVISION
    cli=$env:CLI_REVISION; target=$env:CI_TARGET; rustc=$hostInfo.rustc
    run=$env:GITHUB_RUN_ID; attempt=$env:GITHUB_RUN_ATTEMPT; protocol=1
    integration=$env:INTEGRATION_RESULT; consumer_sha256=$consumers; files=$files
}
$metadata | ConvertTo-Json -Depth 6 | Set-Content "$destination/verification.json"
$files['verification.json'] = (Get-FileHash "$destination/verification.json").Hash.ToLowerInvariant()
$files.GetEnumerator() | ForEach-Object {
    if ((Get-FileHash -LiteralPath (Join-Path $destination $_.Key)).Hash -ine $_.Value) {
        throw "Release file changed during staging. $($_.Key)"
    }
    "$($_.Value)  $($_.Key)"
} | Set-Content "$destination/SHA256SUMS"
