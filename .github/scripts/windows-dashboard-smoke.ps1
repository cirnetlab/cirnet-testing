#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Dashboard,
    [Parameter(Mandatory)][string]$Core,
    [Parameter(Mandatory)][string]$Repository,
    [Parameter(Mandatory)][ValidatePattern('^[a-f0-9]{40}$')][string]$Revision,
    [Parameter(Mandatory)][string]$Rustc,
    [Parameter(Mandatory)][string]$Shell,
    [Parameter(Mandatory)][string]$Output
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes

function Wait-For([string]$Description, [int]$Seconds, [scriptblock]$Probe) {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    while ($watch.Elapsed.TotalSeconds -lt $Seconds) {
        $app.Refresh()
        if ($app.HasExited) { throw "Dashboard exited with code $($app.ExitCode) while waiting for $Description." }
        try {
            $found = & $Probe
            if ($found) { return $found }
        } catch [Windows.Automation.ElementNotAvailableException] {
            # Qt can replace controls when their backing model changes.
        }
        Start-Sleep -Milliseconds 200
    }
    throw "Timed out waiting for $Description. See dashboard-controls.txt."
}

function Find-Control([string]$Name, [Windows.Automation.ControlType]$Type) {
    $conditions = @(
        [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::NameProperty, $Name)
        [Windows.Automation.PropertyCondition]::new([Windows.Automation.AutomationElement]::ControlTypeProperty, $Type)
    )
    $match = [Windows.Automation.AndCondition]::new([Windows.Automation.Condition[]]$conditions)
    $control = $window.FindFirst([Windows.Automation.TreeScope]::Descendants, $match)
    if ($control -and $control.Current.IsEnabled -and !$control.Current.IsOffscreen) { $control }
}

function Save-WindowEvidence {
    $controls = $window.FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition)
    @(
        "Window: $($window.Current.Name)"
        for ($index = 0; $index -lt [Math]::Min(400, $controls.Count); $index++) {
            try {
                $control = $controls.Item($index).Current
                if ($control.Name -and !$control.IsOffscreen) {
                    "$($control.ControlType.ProgrammaticName) | $($control.Name) | enabled=$($control.IsEnabled)"
                }
            } catch [Windows.Automation.ElementNotAvailableException] { continue }
        }
    ) | Set-Content -Encoding UTF8 (Join-Path $Output 'dashboard-controls.txt')
}

Start-Transcript -Path (Join-Path $Output 'dashboard-smoke.log')
$app = $null
$window = $null
try {
    $settings = Join-Path $Output 'dashboard-smoke.ini'
    @('[General]', 'vietnamese=false', 'autoRefresh=false', "verificationRustc=$($Rustc.Replace('\', '/'))") |
        Set-Content -Encoding UTF8 -LiteralPath $settings
    foreach ($name in 'QT_PLUGIN_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QT_QPA_PLATFORM') {
        [Environment]::SetEnvironmentVariable($name, $null)
    }
    $env:QT_LOGGING_TO_CONSOLE = '1'
    $arguments = @('--repository', $Repository, '--revision', $Revision, '--engine', $Core,
        '--pwsh', $Shell, '--settings', $settings)
    if (@($arguments | Where-Object { !$_ -or $_.Contains('"') }).Count) { throw 'Invalid Dashboard launch argument.' }
    $commandLine = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
    $app = Start-Process -FilePath $Dashboard -WorkingDirectory (Split-Path -Parent $Dashboard) -ArgumentList $commandLine `
        -RedirectStandardOutput (Join-Path $Output 'dashboard.stdout.log') `
        -RedirectStandardError (Join-Path $Output 'dashboard.stderr.log') -PassThru

    $window = Wait-For 'the CIRNET Dashboard window' 45 {
        if ($app.MainWindowHandle -ne [IntPtr]::Zero) {
            $element = [Windows.Automation.AutomationElement]::FromHandle($app.MainWindowHandle)
            if ($element -and $element.Current.Name -eq 'CIRNET Dashboard') { $element }
        }
    }
    Write-Output 'CIRNET Dashboard window opened.'
    $testing = Wait-For 'the Testing navigation item' 20 { Find-Control 'Testing' ([Windows.Automation.ControlType]::ListItem) }
    $testing.GetCurrentPattern([Windows.Automation.SelectionItemPattern]::Pattern).Select()
    $button = Wait-For 'the Find checks button' 20 { Find-Control 'Find checks' ([Windows.Automation.ControlType]::Button) }
    $button.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
    Write-Output 'Invoked Find checks.'

    $expected = Wait-For 'the Rust documentation checker' 120 {
        $condition = [Windows.Automation.PropertyCondition]::new(
            [Windows.Automation.AutomationElement]::ControlTypeProperty, [Windows.Automation.ControlType]::ListItem)
        $items = $window.FindAll([Windows.Automation.TreeScope]::Descendants, $condition)
        foreach ($item in $items) {
            $name = $item.Current.Name
            if (!$item.Current.IsOffscreen -and $name -like 'Rust documentation checker regression suite*') { return $item }
        }
    }
    $expected.GetCurrentPattern([Windows.Automation.SelectionItemPattern]::Pattern).Select()
    $null = Wait-For 'Preview to be enabled for the discovered check' 15 { Find-Control 'Preview' ([Windows.Automation.ControlType]::Button) }
    Write-Output "Find checks found an available check: $($expected.Current.Name)"
} finally {
    if ($window) {
        try { Save-WindowEvidence } catch { Write-Warning "Could not save window evidence: $_" }
    }
    if ($app) {
        try {
            $app.Refresh()
            if (!$app.HasExited -and (!$app.CloseMainWindow() -or !$app.WaitForExit(5000))) { $app.Kill() }
        } finally { $app.Dispose() }
    }
    Stop-Transcript
}
