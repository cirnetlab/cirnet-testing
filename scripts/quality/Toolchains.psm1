#requires -Version 7.2
Set-StrictMode -Version Latest

function ConvertFrom-ToolchainsLocalPath([string]$Path) {
    if ($IsWindows -and $Path -match '^\\\\\?\\[A-Za-z]:[\\/]') { $Path = $Path.Substring(4) }
    if (![IO.Path]::IsPathFullyQualified($Path) -or ($IsWindows -and $Path -match '^[\\/]{2}')) {
        throw 'Toolchains returned a non-local or relative path.'
    }
    [IO.Path]::GetFullPath($Path)
}

function Assert-ToolchainsTool($Environment, [string]$Name, [string]$Digest) {
    $selected = @($Environment['tools'] | Where-Object { $_['tool'] -ceq $Name })
    if ($selected.Count -ne 1 -or $selected[0]['sha256'] -cne $Digest) {
        throw "The reviewed $Name executable differs from the resolved Toolchains selection."
    }
}

function Get-ToolchainsExecutable($Environment, [string]$Name) {
    $tools = @($Environment['tools'] | Where-Object { $_['tool'] -ceq $Name })
    if ($tools.Count -ne 1) { throw "Toolchains did not resolve a unique $Name executable." }
    ConvertFrom-ToolchainsLocalPath $tools[0]['executable']
}

function Get-ToolchainsClient {
    $expected = $env:CIRNET_TOOLCHAINS_SHA256
    if ($env:CIRNET_TOOLCHAINS_EXE) {
        $client = ConvertFrom-ToolchainsLocalPath $env:CIRNET_TOOLCHAINS_EXE
    } else {
        $root = if ($env:CIRNET_TOOLCHAINS_ROOT) { $env:CIRNET_TOOLCHAINS_ROOT }
            elseif ($IsMacOS) { Join-Path $HOME 'Library/Application Support/CIRNETLAB/Toolchains/macos-arm64' }
            elseif ($IsLinux) {
                $data = if ($env:XDG_DATA_HOME -and [IO.Path]::IsPathFullyQualified($env:XDG_DATA_HOME)) { $env:XDG_DATA_HOME }
                    else { Join-Path $HOME '.local/share' }
                Join-Path $data 'cirnetlab/toolchains/linux-x64'
            }
            elseif ($env:LOCALAPPDATA) { Join-Path $env:LOCALAPPDATA 'CIRNETLAB/Toolchains' }
        if (!$root) { throw 'Initialize Toolchains with Setup.ps1 or setup.sh, or set CIRNET_TOOLCHAINS_EXE.' }
        $record = Join-Path (ConvertFrom-ToolchainsLocalPath $root) 'client.json'
        if (![IO.File]::Exists($record)) { throw 'Initialize Toolchains with Setup.ps1 or setup.sh, or set CIRNET_TOOLCHAINS_EXE.' }
        $selection = Get-Content -LiteralPath $record -Raw | ConvertFrom-Json -AsHashtable
        if ($selection['schema'] -ne 1 -or $selection['sha256'] -cnotmatch '^[a-f0-9]{64}\z') {
            throw 'Invalid installed Toolchains client selection.'
        }
        $expected = $selection['sha256']
        $name = $IsWindows ? 'cirnet-toolchains.exe' : 'cirnet-toolchains'
        $client = Join-Path $root "clients/$expected/$name"
    }
    if (![IO.File]::Exists($client)) { throw 'The selected Toolchains client is missing.' }
    $actual = (Get-FileHash -LiteralPath $client -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($expected -and $actual -cne $expected) { throw 'The selected Toolchains client checksum changed.' }
    @{ path = $client; sha256 = $actual }
}

function Get-CirnetToolchainsEnvironment([string]$Repository, [string]$Revision, [string[]]$AdditionalTool, [switch]$Build) {
    $managed = $env:CIRNET_DEVKIT_MANAGED_TOOLS
    if (!$managed) { $managed = $env:CIRNET_TESTING_MANAGED_TOOLS }
    if (!$Build -and $managed -cne '1') { return }
    $client = Get-ToolchainsClient
    $info = [Diagnostics.ProcessStartInfo]::new($client.path)
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardInput = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.StandardInputEncoding = [Text.UTF8Encoding]::new($false)
    $info.StandardOutputEncoding = [Text.UTF8Encoding]::new($false)
    $info.ArgumentList.Add('request')
    $info.ArgumentList.Add('--start')
    if (!$Build -and $Revision -cnotmatch '^[a-f0-9]{40}\z') { throw 'Select an exact commit for managed verification.' }
    $request = @{ version = 1; request = @{ action = 'resolve'; repository = $Repository } }
    if (!$Build) {
        $request.request.revision = $Revision
        $request.request.verification = $true
    }
    if ($AdditionalTool) { $request.request.additional_tools = $AdditionalTool }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $info
    try {
        if (!$process.Start()) { throw 'Could not start the Toolchains client.' }
        $output = $process.StandardOutput.ReadToEndAsync()
        $diagnostics = $process.StandardError.ReadToEndAsync()
        $process.StandardInput.WriteLine((ConvertTo-Json $request -Compress))
        $process.StandardInput.Close()
        if (!$process.WaitForExit(85000)) {
            $process.Kill()
            throw 'Toolchains environment resolution timed out.'
        }
        if ($process.ExitCode -ne 0) { throw "Toolchains client failed. $($diagnostics.GetAwaiter().GetResult())" }
        $reply = $output.GetAwaiter().GetResult() | ConvertFrom-Json -AsHashtable -Depth 15
    } finally { $process.Dispose() }
    if ($reply['version'] -ne 1 -or !$reply['ok']) {
        $detail = if ($reply['error']) { $reply['error']['message'] }
        throw "Toolchains could not resolve this environment. $detail"
    }
    $environment = $reply['result']
    if ($environment['schema'] -ne 1 -or $environment['fingerprint'] -cnotmatch '^[a-f0-9]{64}$') {
        throw 'Unsupported Toolchains environment response.'
    }
    $comparison = if ($IsWindows) { [StringComparison]::OrdinalIgnoreCase } else { [StringComparison]::Ordinal }
    if ((!$Build -and $environment['revision'] -cne $Revision) -or ![string]::Equals(
        (ConvertFrom-ToolchainsLocalPath $environment['repository']), [IO.Path]::GetFullPath($Repository), $comparison)) {
        throw 'Toolchains returned an environment for a different checkout or revision.'
    }
    if ($environment['missing'].Count) {
        throw ('Toolchains requirements are unresolved: ' + ($environment['missing'].Keys -join ', '))
    }
    foreach ($tool in $environment['tools']) {
        $path = ConvertFrom-ToolchainsLocalPath $tool['executable']
        if (!$tool['version'] -or ![IO.File]::Exists($path) -or
            (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -cne $tool['sha256']) {
            throw "The resolved $($tool['tool']) identity changed. Refresh the Toolchains environment."
        }
    }
    foreach ($tool in $environment['tools']) {
        if (!$tool['entrypoints']) { continue }
        foreach ($entry in $tool['entrypoints'].GetEnumerator()) {
            $path = ConvertFrom-ToolchainsLocalPath $entry.Key
            if (![IO.File]::Exists($path) -or (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -cne $entry.Value) {
                throw "The resolved $($tool['tool']) entry point changed. Refresh the Toolchains environment."
            }
        }
    }
    foreach ($name in $AdditionalTool) { $null = Get-ToolchainsExecutable $environment $name }
    $environment['client'] = $client
    return $environment
}

Export-ModuleMember -Function Get-CirnetToolchainsEnvironment, Assert-ToolchainsTool, ConvertFrom-ToolchainsLocalPath, Get-ToolchainsExecutable
