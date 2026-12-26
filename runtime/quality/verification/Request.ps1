function New-VerificationResponse([string]$Status, $Result, [string]$Reason) {
    $response = [ordered]@{ schemaVersion = 1; status = $Status; result = $Result }
    if ($Reason) { $response.reason = $Reason }
    $response
}

function Read-VerificationRequest([string]$Action, [string]$Path) {
    if ($Action -cnotin $script:requestKeys.Keys) { throw 'Unknown verification action.' }
    $limit = if ($Action -ceq 'Activity') { 64KB } else { 16KB }
    if ($Path) {
        $bytes = Read-ContinuityBytes (Resolve-CirnetRoot -Path $Path) $limit
    }
    elseif ([Console]::IsInputRedirected) {
        $stream = [Console]::OpenStandardInput()
        $buffer = [byte[]]::new(4096)
        $data = [IO.MemoryStream]::new()
        try {
            while (($read = $stream.Read($buffer, 0, $buffer.Length)) -gt 0) {
                if ($data.Length + $read -gt $limit) { throw "Verification request exceeds its $($limit / 1KB) KiB limit." }
                $data.Write($buffer, 0, $read)
            }
            $bytes = $data.ToArray()
        }
        finally { $data.Dispose() }
    }
    else { $bytes = [byte[]]::new(0) }

    $request = if ($bytes.Length) { ConvertFrom-ContinuityJson $bytes -UniqueProperties } else { @{} }
    if ($request -isnot [Collections.IDictionary] -or
        ($Action -cne 'Activity' -and $request.Count -ne $script:requestKeys[$Action].Count) -or
        @($request.Keys | Where-Object { $_ -cnotin $script:requestKeys[$Action] }).Count) {
        throw 'The verification request has missing or unsupported fields.'
    }
    foreach ($key in @('runId', 'baselineRunId')) {
        if ($request.Contains($key) -and ($request[$key] -isnot [string] -or $request[$key] -cnotmatch '^[a-f0-9]{32}\z')) {
            throw 'A verification run ID must be 32 lowercase hexadecimal digits.'
        }
    }
    if ($request.Contains('checkId') -and ($request.checkId -isnot [string] -or $request.checkId -cnotmatch '^[A-Za-z0-9][A-Za-z0-9_.:-]{0,79}\z')) {
        throw 'Select a supported native software check.'
    }
    $request
}

function Get-VerificationCompiler([string]$Engine) {
    if (!$Engine) { throw 'Select an owner-reviewed Rust compiler. Run rustup which rustc to locate an installed toolchain.' }
    $path = Resolve-CirnetRoot -Path $Engine
    if (![IO.File]::Exists($path) -or [IO.Path]::GetFileName($path) -cne "rustc$script:windowsSuffix") {
        throw 'Select an existing local rustc executable.'
    }
    if ($IsWindows -and $path -match '^[\\/]{2}') { throw 'The Rust compiler must be on local storage.' }
    $compiler = [ordered]@{ path = $path; sha256 = Get-CirnetHash -Path $path; linker = $null; host = $null }
    if ($IsWindows) {
        $arch = switch ([Runtime.InteropServices.RuntimeInformation]::OSArchitecture) {
            'X64' { 'x86_64' }
            'Arm64' { 'aarch64' }
            'X86' { 'i686' }
            default { throw 'The local Windows architecture has no supported Rust toolchain.' }
        }
        $compiler.host = "$arch-pc-windows-msvc"
        $toolchain = [IO.Path]::GetDirectoryName([IO.Path]::GetDirectoryName($path))
        $linker = Resolve-CirnetPath -Root $toolchain -Relative "lib/rustlib/$($compiler.host)/bin/rust-lld.exe"
        if (![IO.File]::Exists($linker)) {
            throw 'Select the Rust MSVC compiler executable from an installed toolchain with bundled rust-lld. Run rustup which rustc to locate it.'
        }
        $compiler.linker = [ordered]@{ path = $linker; sha256 = Get-CirnetHash -Path $linker }
    }
    elseif ($IsMacOS) { $compiler.host = 'aarch64-apple-darwin' }
    elseif ($IsLinux) { $compiler.host = 'x86_64-unknown-linux-gnu' }
    $compiler
}
