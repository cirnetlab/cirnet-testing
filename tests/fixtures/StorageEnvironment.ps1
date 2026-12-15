function Enter-TestStorageEnvironment([string]$Root) {
    $previous = @{}
    $names = @('CIRNET_STORAGE', 'CIRNET_LOCAL_STORAGE_ROOT') + @(
        [Environment]::GetEnvironmentVariables().Keys | Where-Object { $_ -match '^(CIRNET|NETCIRCUIT)_ARTIFACTS_' }
    )
    foreach ($name in $names) {
        $previous[$name] = [Environment]::GetEnvironmentVariable($name)
        [Environment]::SetEnvironmentVariable($name, [NullString]::Value)
    }
    $env:CIRNET_STORAGE = $Root
    $previous
}

function Exit-TestStorageEnvironment([hashtable]$Previous) {
    foreach ($name in $Previous.Keys) {
        [Environment]::SetEnvironmentVariable($name, $Previous[$name] ?? [NullString]::Value)
    }
}
