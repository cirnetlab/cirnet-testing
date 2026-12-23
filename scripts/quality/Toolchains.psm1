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

function Get-CirnetToolchainsEnvironment([string]$Repository, [string]$Revision) {
    if ($env:CIRNET_TESTING_MANAGED_TOOLS -cne '1') { return }
    $client = $env:CIRNET_TOOLCHAINS_EXE
    if (!$client -or ![IO.Path]::IsPathFullyQualified($client) -or ![IO.File]::Exists($client)) {
        throw 'Set CIRNET_TOOLCHAINS_EXE to the installed, reviewed Toolchains client.'
    }
    $info = [Diagnostics.ProcessStartInfo]::new($client)
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardInput = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.StandardInputEncoding = [Text.UTF8Encoding]::new($false)
    $info.StandardOutputEncoding = [Text.UTF8Encoding]::new($false)
    $info.ArgumentList.Add('request')
    $info.ArgumentList.Add('--start')
    if ($Revision -cnotmatch '^[a-f0-9]{40}\z') { throw 'Select an exact commit for managed verification.' }
    $request = @{ version = 1; request = @{
        action = 'resolve'; repository = $Repository; revision = $Revision; verification = $true
    } }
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
    if ($environment['revision'] -cne $Revision -or ![string]::Equals(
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
    return $environment
}

Export-ModuleMember -Function Get-CirnetToolchainsEnvironment, Assert-ToolchainsTool, ConvertFrom-ToolchainsLocalPath
