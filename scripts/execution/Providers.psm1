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

function Get-CirnetProbeShim {
    $rules = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
    return Resolve-CirnetPath -Root $rules -Relative 'tests/execution/fixtures/provider-probe.ps1'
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
    established. The source-owned synthetic shim exercises only the fixture protocol.
    #>
    param(
        [Parameter(Mandatory)][string]$AgentFamily,
        [Parameter(Mandatory)][string]$WorkingDirectory,
        [switch]$Synthetic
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
    if ($Synthetic) {
        $provider.mode = 'synthetic'
        $provider.reason = 'The fixed synthetic probe and controlled runner require a Rules source checkout on Windows, Linux or macOS.'
        if (($IsWindows -or $IsLinux -or $IsMacOS) -and [IO.File]::Exists((Get-CirnetProbeShim))) {
            $provider.version = 'fixture-v1'
            $provider.availability = 'available'
            $provider.capabilities.controlledExecution = $true
            $provider.capabilities.processTermination = $true
            $provider.reason = 'The fixed synthetic probe is available for local fixture execution.'
        }
        return $provider
    }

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

function Test-CirnetProviderResponse([byte[]]$Bytes, [string]$ContextSha256) {
    try {
        $text = ([Text.UTF8Encoding]::new($false, $true)).GetString($Bytes)
        $response = [Text.Json.JsonDocument]::Parse($text)
    }
    catch { return $false }
    try {
        $object = $response.RootElement
        if ($object.ValueKind -ne [Text.Json.JsonValueKind]::Object) { return $false }
        $properties = @($object.EnumerateObject())
        return ($properties.Count -eq 2 -and $properties[0].Name -cne $properties[1].Name -and
            $object.GetProperty('schemaVersion').GetInt32() -eq 1 -and
            $object.GetProperty('contextSha256').GetString() -ceq $ContextSha256)
    }
    catch { return $false }
    finally { $response.Dispose() }
}

function Set-CirnetProviderObservation($Result, $Process) {
    $Result.evidence = Get-CirnetProviderEvidence $Process
    switch -CaseSensitive ($Result.evidence.processState) {
        TimedOut { $Result.status = 'timed-out'; $Result.reason = 'The process exceeded the execution deadline.'; return }
        Cancelled { $Result.status = 'cancelled'; $Result.reason = 'The controlled runner stopped the process.'; return }
        { $_ -cin @('InputIncomplete', 'OutputIncomplete') } {
            $Result.status = 'invalid-output'; $Result.reason = 'The process input or output stream was incomplete.'; return
        }
        Finished { $Result.exitCode = $Process.ExitCode }
        default { $Result.status = 'containment-failed'; $Result.reason = 'Owned process start or cleanup could not be confirmed.'; return }
    }
    if ($Process.StdoutOverflow -or $Process.StderrOverflow) {
        $Result.status = 'output-limit'
        $Result.reason = 'Process output exceeded its capture limit.'
    }
    elseif ($Process.ExitCode -eq 75) {
        # Exit 75 is reserved by this fixture protocol. Model text is never used
        # to infer quota or approve progress.
        $Result.status = 'quota-exhausted'
        $Result.reason = 'The synthetic fixture returned the reserved quota exit code.'
    }
    elseif ($Process.ExitCode -ne 0) {
        $Result.status = 'process-failed'
        $Result.reason = 'The synthetic fixture returned a nonzero exit code.'
    }
    elseif (-not (Test-CirnetProviderResponse $Process.Stdout $Result.contextSha256)) {
        $Result.status = 'invalid-output'
        $Result.reason = 'The synthetic result did not match the versioned context receipt protocol.'
    }
    else {
        $Result.status = 'process-exited'
        $Result.reason = 'The process exited and returned a valid context receipt.'
    }
}

function Invoke-CirnetAgentProvider {
    <#
    .SYNOPSIS
    Delivers digest-verified bytes to the fixed fixture or resolves a native same-family handoff.
    .DESCRIPTION
    The caller establishes authorization, exact repository identity and live Git
    state before dispatch. The result records process observation, independent of
    task verification or acceptance. Native handoff uses Task Continuity. Context
    bytes are never passed to a native model command or included in the result.
    #>
    param(
        [Parameter(Mandatory)][string]$AgentFamily,
        [Parameter(Mandatory)][string]$WorkingDirectory,
        [Parameter(Mandatory)][AllowEmptyCollection()][byte[]]$ContextBytes,
        [Parameter(Mandatory)][AllowEmptyString()][string]$ContextSha256,
        [string]$CheckpointAgentFamily,
        [ValidateRange(1, 30)][int]$TimeoutSeconds = 10,
        [Threading.CancellationToken]$CancellationToken = [Threading.CancellationToken]::None,
        [switch]$Synthetic
    )

    $result = [pscustomobject][ordered]@{
        schemaVersion = 1
        agentFamily = $AgentFamily
        version = $null
        mode = 'unsupported'
        status = 'unsupported-provider'
        reason = 'The agent family is not registered.'
        workingDirectory = $null
        contextSha256 = $null
        exitCode = $null
        evidence = $null
    }
    if ($AgentFamily -cnotin @($script:providerProfiles.Keys)) { return $result }
    $result.mode = if ($Synthetic) { 'synthetic' } else { 'handoff-only' }
    if ($CheckpointAgentFamily -and $CheckpointAgentFamily -cne $AgentFamily) {
        $result.status = 'incompatible-handoff'
        $result.reason = 'Task Continuity requires the original agent family.'
        return $result
    }
    if ($ContextBytes.Length -eq 0 -or $ContextBytes.Length -gt 262144 -or
        $ContextSha256 -cnotmatch '\A[0-9a-f]{64}\z' -or
        (Get-CirnetPayloadHash -Bytes $ContextBytes) -cne $ContextSha256) {
        $result.status = 'context-mismatch'
        $result.reason = 'The execution context exceeded its size limit or did not match its expected digest.'
        return $result
    }

    $result.contextSha256 = $ContextSha256
    $result.workingDirectory = Resolve-CirnetRoot -Path $WorkingDirectory
    if (-not [IO.Directory]::Exists($result.workingDirectory)) { throw 'The bound provider working directory must exist.' }
    if ($CancellationToken.IsCancellationRequested) {
        $result.status = 'cancelled'
        $result.reason = 'Cancellation was requested before provider dispatch.'
        return $result
    }
    $provider = Get-CirnetAgentProvider -AgentFamily $AgentFamily -WorkingDirectory $result.workingDirectory -Synthetic:$Synthetic
    $result.version = $provider.version
    $result.reason = $provider.reason
    if ($provider.availability -cne 'available') {
        $result.status = 'provider-unavailable'
        return $result
    }
    if (-not $provider.capabilities.controlledExecution) {
        $result.status = 'handoff-required'
        return $result
    }

    try {
        $scratch = New-CirnetProbeProfile
        try {
            $shell = Join-Path $PSHOME ($IsWindows ? 'pwsh.exe' : 'pwsh')
            $arguments = @('-NoLogo', '-NoProfile', '-NonInteractive', '-File', (Get-CirnetProbeShim))
            $info = New-CirnetProviderProcess $shell $arguments $result.workingDirectory $scratch.FullName
            $process = Invoke-CirnetControlledProcess -Info $info -InputBytes $ContextBytes -TimeoutSeconds $TimeoutSeconds `
                -StdoutLimit 8192 -StderrLimit 8192 -CancellationToken $CancellationToken
            Set-CirnetProviderObservation $result $process
        }
        finally { Remove-CirnetProbeProfile $scratch }
    }
    catch {
        $result.status = 'containment-failed'
        $result.reason = 'The fixture process setup or cleanup could not be confirmed.'
    }
    return $result
}

function Get-CirnetFixtureDispatch {
    param(
        [Parameter(Mandatory)][string]$AgentFamily,
        [Parameter(Mandatory)][string]$WorkingDirectory,
        [Parameter(Mandatory)][ValidateSet('Implement','Verify')][string]$Action,
        [Parameter(Mandatory)][byte[]]$ContextBytes,
        [Parameter(Mandatory)][string]$ContextSha256
    )
    $provider = Get-CirnetAgentProvider -AgentFamily $AgentFamily -WorkingDirectory $WorkingDirectory -Synthetic
    if ($provider.availability -cne 'available' -or !$provider.capabilities.controlledExecution -or
        $ContextBytes.Length -gt 10000 -or (Get-CirnetPayloadHash $ContextBytes) -cne $ContextSha256) {
        throw 'The controlled fixture adapter rejected the provider or exact execution context.'
    }
    # Task Continuity owns the subprocess and observation. This boundary
    # selects only the shipped deterministic handler and its fixed operations.
    @{
        agentFamily=$provider.agentFamily; version=$provider.version; mode=$provider.mode
        executable=Join-Path $PSHOME ($IsWindows ? 'pwsh.exe' : 'pwsh')
        timeoutSeconds=20
        arguments=@('-NoProfile','-NonInteractive','-File',(Join-Path $PSScriptRoot 'FixtureStep.ps1'),
            '-Action',$Action,'-ContextBase64',[Convert]::ToBase64String($ContextBytes),
            '-ContextSha256',$ContextSha256)
    }
}

Export-ModuleMember -Function Get-CirnetAgentProvider, Invoke-CirnetAgentProvider, Get-CirnetFixtureDispatch
