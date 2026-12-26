#requires -Version 7.0
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Import-Module (Join-Path $PSScriptRoot '../shared/Bundle.psm1')
Import-Module (Join-Path $PSScriptRoot '../shared/ControlledProcess.psm1')

# Registration is source-owned. Task data cannot supply a provider executable,
# model command, launch arguments, or a permission profile.
$script:providerProfiles = [ordered]@{
    codex = @{
        command = 'codex'
        versionPattern = '\Acodex-cli (?<version>[0-9]+\.[0-9]+\.[0-9]+(?:[-+][0-9A-Za-z.-]+)*)\z'
        probes = [ordered]@{ version = @('--version'); help = @('--help'); execHelp = @('exec', '--help') }
        flags = @('--cd', '--sandbox', '--permission-profile', '--ask-for-approval', '--json', '--ephemeral',
            '--ignore-user-config', '--ignore-rules')
        resumePattern = '(?m)^\s+resume\s'
    }
    'claude-code' = @{
        command = 'claude'
        versionPattern = '\A(?<version>[0-9]+\.[0-9]+\.[0-9]+(?:[-+][0-9A-Za-z.-]+)*) \(Claude Code\)\z'
        probes = [ordered]@{ version = @('--version'); help = @('--help') }
        flags = @('--add-dir', '--permission-mode', '--allowedTools', '--disallowedTools', '--output-format',
            '--resume', '--continue', '--print')
        resumePattern = '(?<![\w-])--resume(?![\w-])'
    }
}

function Find-CirnetProviderApplication([string]$Name) {
    foreach ($application in (Get-Command $Name -CommandType Application -All -ErrorAction SilentlyContinue)) {
        $path = $application.Path
        if ($IsWindows -and [IO.Path]::GetExtension($path) -ine '.exe') { continue }
        if ([IO.Path]::IsPathFullyQualified($path) -and [IO.File]::Exists($path)) { return $path }
    }
}

function New-CirnetProviderProcess([string]$Executable, [string[]]$Arguments, [string]$Directory, [string]$Profile) {
    $info = [Diagnostics.ProcessStartInfo]::new($Executable)
    $info.WorkingDirectory = $Directory
    $info.UseShellExecute = $false
    $info.RedirectStandardInput = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    foreach ($argument in $Arguments) { $info.ArgumentList.Add($argument) }

    $info.Environment.Clear()
    foreach ($name in @('SystemRoot', 'SystemDrive', 'WINDIR')) {
        $value = [Environment]::GetEnvironmentVariable($name)
        if ($value) { $info.Environment[$name] = $value }
    }
    $info.Environment['LC_ALL'] = 'C'
    $info.Environment['NO_COLOR'] = '1'
    foreach ($name in @('HOME', 'USERPROFILE', 'CODEX_HOME', 'CLAUDE_CONFIG_DIR', 'APPDATA', 'LOCALAPPDATA',
            'XDG_CONFIG_HOME', 'XDG_DATA_HOME', 'XDG_CACHE_HOME')) {
        $info.Environment[$name] = $Profile
    }
    $temp = [IO.Directory]::CreateDirectory((Join-Path $Profile 'temp')).FullName
    foreach ($name in @('TMP', 'TEMP', 'TMPDIR')) { $info.Environment[$name] = $temp }
    if ($IsLinux -or $IsMacOS) {
        $searchPaths = @('/usr/bin', '/bin', [IO.Path]::GetDirectoryName($Executable))
        $node = Find-CirnetProviderApplication node
        if ($node) { $searchPaths += [IO.Path]::GetDirectoryName($node) }
        $info.Environment['PATH'] = $searchPaths -join [IO.Path]::PathSeparator
    }
    return $info
}

function Get-CirnetProbeTempRoot {
    $base = Get-Item -LiteralPath ([IO.Path]::GetTempPath())
    return Resolve-CirnetRoot -Path $base.FullName
}

function New-CirnetProbeProfile {
    $base = Get-CirnetProbeTempRoot
    return New-Item -ItemType Directory -Path $base -Name ('cirnet-provider-' + [guid]::NewGuid().ToString('N'))
}

function Remove-CirnetProbeProfile([IO.DirectoryInfo]$Profile) {
    $base = Get-CirnetProbeTempRoot
    $item = [IO.DirectoryInfo]::new($Profile.FullName)
    $pathComparison = if ($IsWindows) { [StringComparison]::OrdinalIgnoreCase } else { [StringComparison]::Ordinal }
    if (-not $item.Exists) { return }
    if ($item.Name -cnotmatch '\Acirnet-provider-[0-9a-f]{32}\z' -or
        -not [string]::Equals($item.Parent.FullName, $base, $pathComparison)) {
        throw 'The probe profile is outside its allocated temporary location.'
    }
    $validated = Resolve-CirnetRoot -Path $item.FullName
    [IO.Directory]::Delete($validated, $true)
}

function Get-CirnetProviderEvidence($Process) {
    $evidence = [pscustomobject][ordered]@{
        processState = [string]$Process.State
        stdoutBytes = $null
        stdoutSha256 = $null
        stderrBytes = $null
        stderrSha256 = $null
    }
    if ($Process.State -ceq 'Finished') {
        if (-not $Process.StdoutOverflow -and $null -ne $Process.Stdout) {
            $evidence.stdoutBytes = $Process.Stdout.Length
            $evidence.stdoutSha256 = Get-CirnetPayloadHash -Bytes $Process.Stdout
        }
        if (-not $Process.StderrOverflow -and $null -ne $Process.Stderr) {
            $evidence.stderrBytes = $Process.Stderr.Length
            $evidence.stderrSha256 = Get-CirnetPayloadHash -Bytes $Process.Stderr
        }
    }
    return $evidence
}

function Get-CirnetNativeProviderProbe($Profile, [string]$Executable, $Provider) {
    # The local CLI probes run outside the target checkout with a fresh profile
    # and no inherited credentials. Help is capability discovery only.
    $probeRoot = New-CirnetProbeProfile
    $help = [Text.StringBuilder]::new()
    try {
        foreach ($name in $Profile.probes.Keys) {
            $info = New-CirnetProviderProcess $Executable $Profile.probes[$name] $probeRoot.FullName $probeRoot.FullName
            $process = Invoke-CirnetControlledProcess -Info $info -InputBytes @() -TimeoutSeconds 5 -StdoutLimit 65536 -StderrLimit 8192
            $exit = if ($process.State -ceq 'Finished') { $process.ExitCode } else { $null }
            $Provider.probeEvidence += [pscustomobject][ordered]@{ probe = $name; exitCode = $exit; evidence = Get-CirnetProviderEvidence $process }
            if ($process.State -cne 'Finished' -or $exit -ne 0 -or $process.StdoutOverflow -or $process.StderrOverflow) {
                return "The local $name probe failed or exceeded its bounds."
            }
            try { $lines = ([Text.UTF8Encoding]::new($false, $true)).GetString($process.Stdout).Trim() }
            catch { return "The local $name probe returned invalid output." }
            if ($name -ceq 'version') {
                if ($lines -cnotmatch $Profile.versionPattern) { return 'The local CLI did not return the expected family/version identity.' }
                $Provider.version = $Matches['version']
            }
            else { $null = $help.AppendLine($lines) }
        }
        $helpText = $help.ToString()
        $Provider.capabilities.advertisedFlags = @($Profile.flags | Where-Object {
            $helpText -cmatch ('(?<![\w-])' + [regex]::Escape($_) + '(?![\w-])')
        })
        $Provider.capabilities.resumeCliAdvertised = $helpText -cmatch $Profile.resumePattern
    }
    finally { Remove-CirnetProbeProfile $probeRoot }
}

function Get-CirnetAgentProvider {
    <#
    .SYNOPSIS
    Describes the execution boundary for a family bound to an existing work directory.
    .DESCRIPTION
    Native discovery runs local version and help probes. Native model execution
    stays handoff-only until exact repository and write-scope containment is
    established.
    #>
    param(
        [Parameter(Mandatory)][string]$AgentFamily,
        [Parameter(Mandatory)][string]$WorkingDirectory
    )

    $root = Resolve-CirnetRoot -Path $WorkingDirectory
    if (-not [IO.Directory]::Exists($root)) { throw 'The bound provider working directory must exist.' }
    $known = $AgentFamily -cin @($script:providerProfiles.Keys)
    $provider = [pscustomobject][ordered]@{
        schemaVersion = 1
        agentFamily = $AgentFamily
        version = $null
        availability = 'unsupported'
        mode = 'unsupported'
        workingDirectory = $root
        capabilities = [pscustomobject][ordered]@{
            sameFamilyHandoff = $known
            controlledExecution = $false
            processTermination = $false
            nativeModelExecution = $false
            advertisedFlags = @()
            resumeCliAdvertised = $false
        }
        probeEvidence = @()
        reason = 'The agent family is not registered.'
    }
    if (-not $known) { return $provider }

    $provider.availability = 'unavailable'
    $provider.mode = 'handoff-only'
    $profile = $script:providerProfiles[$AgentFamily]
    $executable = Find-CirnetProviderApplication $profile.command
    $provider.reason = 'No supported direct CLI executable was found on PATH.'
    if (-not $executable) { return $provider }
    try { $failure = Get-CirnetNativeProviderProbe $profile $executable $provider }
    catch { $failure = 'The local probe setup or cleanup could not be confirmed.' }
    if ($failure) {
        $provider.availability = 'probe-failed'
        $provider.reason = $failure
    }
    else {
        $provider.availability = 'available'
        $provider.reason = 'Exact repository and approved write-scope containment has not been established for this client. Use Task Continuity for same-family handoff.'
    }
    return $provider
}

Export-ModuleMember -Function Get-CirnetAgentProvider
