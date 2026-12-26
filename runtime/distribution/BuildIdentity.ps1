function Get-CirnetOperationalBuildIdentity {
    param([Parameter(Mandatory)][string]$Source)
    $root = Resolve-CirnetRoot -Path $Source
    $coreRoot = Resolve-CirnetPath -Root $root -Relative 'core'
    $corePaths = @('Cargo.toml', 'Cargo.lock') +
        @(Get-ChildItem -LiteralPath $coreRoot -Recurse -File -Filter '*.rs' | ForEach-Object {
            [IO.Path]::GetRelativePath($root, $_.FullName).Replace('\', '/')
        })
    $fixture = 'profiles/schema/conformance.tsv'
    if ([IO.File]::Exists((Resolve-CirnetPath $root $fixture))) { $corePaths += $fixture }
    $desktop = Resolve-CirnetPath $root 'desktop'
    # The production CMake targets use files under desktop. Test fixtures and
    # the PowerShell runtime are packaged independently of the native build.
    $dashboardPaths = @(Get-ChildItem -LiteralPath $desktop -Recurse -File | ForEach-Object {
        $path = [IO.Path]::GetRelativePath($root, $_.FullName).Replace('\', '/')
        if ($path -cnotmatch '^desktop/tests/' -and
            ($_.Name -ceq 'CMakeLists.txt' -or $_.Extension -cin @('.cmake','.cpp','.cc','.cxx','.h','.hpp','.ui','.qrc','.svg','.png','.ico','.rc'))) {
            $path
        }
    })
    $environmentProfile = 'profiles/default/environment-tools.json'
    if ([IO.File]::Exists((Resolve-CirnetPath $root $environmentProfile))) { $dashboardPaths += $environmentProfile }
    $groups = [ordered]@{ core = $corePaths; dashboard = $dashboardPaths }
    foreach ($name in @('core', 'dashboard')) {
        $paths = [string[]]$groups[$name]
        [Array]::Sort($paths, [StringComparer]::Ordinal)
        $rows = foreach ($path in $paths) {
            "$path`t$(Get-CirnetHash -Path (Resolve-CirnetPath -Root $root -Relative $path))"
        }
        $groups[$name] = Get-CirnetPayloadHash -Bytes ($script:Utf8.GetBytes(($rows -join "`n") + "`n"))
    }
    [pscustomobject]$groups
}
