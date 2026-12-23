#requires -Version 7.2
Set-StrictMode -Version Latest

function Get-CirnetToolchainsEnvironment([string]$Repository) {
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
    $request = @{ version = 1; request = @{ action = 'resolve'; repository = $Repository } }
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
    if ($reply['version'] -ne 1 -or !$reply['ok']) { throw "Toolchains could not resolve this environment. $($reply['error']['message'])" }
    $environment = $reply['result']
    if ($environment['schema'] -ne 1 -or $environment['fingerprint'] -cnotmatch '^[a-f0-9]{64}$') {
        throw 'Unsupported Toolchains environment response.'
    }
    if ($environment['missing'].Count) {
        throw ('Toolchains requirements are unresolved: ' + ($environment['missing'].Keys -join ', '))
    }
    return $environment
}

Export-ModuleMember -Function Get-CirnetToolchainsEnvironment
