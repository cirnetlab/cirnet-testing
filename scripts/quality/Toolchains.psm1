#requires -Version 7.2
Set-StrictMode -Version Latest

. (Join-Path $PSScriptRoot '../../runtime/environments/Toolchains.ps1')

Export-ModuleMember -Function Get-CirnetToolchainsEnvironment, Assert-ToolchainsTool, ConvertFrom-ToolchainsLocalPath, Get-ToolchainsExecutable
