function Get-ProductStepResult($Plan, $Outcome, $Report) {
    $step = $Outcome.logs
    $parsed = $null
    if ($Plan.parser -cnotin @('native-exit', 'interface-palette') -and $Outcome.stdout.Length) {
        try { $parsed = ConvertFrom-CirnetQualityResult -Tool $Plan.parser -Bytes $Outcome.stdout }
        catch { $Report['normalizationReason'] = 'The native command did not provide recognized structured output.' }
        if ($parsed) {
            $Report.counts = $parsed.counts
            if ($parsed.details['suiteMetrics']) { $Report.suiteMetrics = @($parsed.details.suiteMetrics | Select-Object -First 100) }
            if ($Plan.parser -ceq 'playwright' -and $parsed.details['tests']) {
                $Report.caseMetrics = @(foreach ($case in ($parsed.details.tests | Select-Object -First 100)) {
                    $name = [string]$case.name
                    [ordered]@{ name = $name.Substring(0, [Math]::Min(200, $name.Length)); outcome = $case.outcome
                        durationMs = if ($case.attempts.Count) { ($case.attempts | ForEach-Object { $_['durationMs'] } | Measure-Object -Sum).Sum }
                        attempts = $case.attempts.Count; retries = [Math]::Max(0, $case.attempts.Count - 1) }
                })
            }
            $diagnostics = @(foreach ($item in ($parsed.diagnostics | Select-Object -First 20)) {
                $text = ConvertTo-Json $item -Depth 8 -Compress
                if ($text.Length -le 4096) { $item }
            })
            $Report['diagnostics'] = $diagnostics
            $failures = $parsed.details['failures']
            if ($failures) {
                $Report['failures'] = @(foreach ($failure in ($failures | Select-Object -First 20)) {
                    $text = ConvertTo-Json $failure -Depth 8 -Compress
                    if ($text.Length -le 4096) { $failure }
                })
            }
        }
    }
    if (($Plan.parser -cin @('cargo-test', 'clippy') -or $Plan.commands[0].id -ceq 'cli-startup') -and
        $step.stderr.excerpt -match 'no matching package named|failed to download|offline mode|linker .+ not found|could not execute process|rustc .+ is not supported|requires rustc') {
        return @{ status = 'BLOCKED'; state = 'Unavailable'; reason = 'A locked local Cargo, compiler, or linker prerequisite is unavailable. See captured diagnostics.' }
    }
    if ($Plan.parser -cnotin @('cargo-test', 'clippy') -and
        ($step.stderr.excerpt -match 'ERR_MODULE_NOT_FOUND|MODULE_NOT_FOUND|Executable doesn.t exist' -or
            $step.stdout.excerpt -match 'ERR_MODULE_NOT_FOUND|MODULE_NOT_FOUND|Executable doesn.t exist')) {
        return @{ status = 'BLOCKED'; state = 'Unavailable'; reason = 'A reviewed local Node dependency or browser prerequisite is unavailable. See captured diagnostics.' }
    }
    if ($step.exitCode -ne 0 -or ($parsed -and $parsed.technicalVerdict -eq 'FAIL')) {
        return @{ status = 'FAIL'; state = 'Finished'; reason = 'The product command reported a failure. See captured diagnostics.' }
    }
    if ($Plan.parser -cnotin @('native-exit', 'interface-palette') -and (!$parsed -or $parsed.technicalVerdict -ne 'PASS')) {
        return @{ status = 'NOT_RUN'; state = 'Finished'; reason = 'The product command did not report a completed passing verification.' }
    }
    @{ status = 'PASS'; state = 'Finished'; reason = '' }
}
