function Set-VerificationResult($Report, [string]$Status, [string]$State, [string]$Reason) {
    $Report.status = $Status
    $Report.state = $State
    $Report.reason = $Reason
}

function Publish-VerificationOwnerArtifacts([string]$ExecutionDirectory, [string]$EvidenceDirectory,
    [Threading.CancellationToken]$CancellationToken) {
    # Owner deliverables stay in the verification record; dependency caches,
    # native build intermediates and other execution scratch are not copied.
    $summary = [ordered]@{ fileCount = 0L; bytes = 0L; groups = [ordered]@{} }
    foreach ($name in @('artifacts', 'playwright-results')) {
        $sourceRoot = Resolve-CirnetPath $ExecutionDirectory $name
        if (![IO.Directory]::Exists($sourceRoot)) { continue }
        $targetRoot = Resolve-CirnetPath $EvidenceDirectory $name
        if ([IO.Directory]::Exists($targetRoot)) { throw 'Owner artifact publication would overwrite existing evidence.' }
        [void][IO.Directory]::CreateDirectory($targetRoot)
        $group = [ordered]@{ fileCount = 0L; bytes = 0L }
        $pending = [Collections.Generic.Stack[string]]::new()
        $pending.Push($sourceRoot)
        while ($pending.Count) {
            $CancellationToken.ThrowIfCancellationRequested()
            foreach ($entry in [IO.DirectoryInfo]::new($pending.Pop()).EnumerateFileSystemInfos()) {
                $CancellationToken.ThrowIfCancellationRequested()
                if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint -or $entry.Attributes -band [IO.FileAttributes]::Device) {
                    throw 'Owner artifact publication encountered a symbolic, reparse or device path.'
                }
                $relative = [IO.Path]::GetRelativePath($sourceRoot, $entry.FullName).Replace('\', '/')
                $target = Resolve-CirnetPath $targetRoot $relative
                if ($entry -is [IO.DirectoryInfo]) {
                    [void][IO.Directory]::CreateDirectory($target)
                    $pending.Push($entry.FullName)
                } else {
                    if (!$IsWindows) {
                        $observed = Get-Item -LiteralPath $entry.FullName -Force
                        $unixMode = $observed.PSObject.Properties['UnixMode']
                        if ($unixMode -and $unixMode.Value -and [string]$unixMode.Value -notmatch '^-') {
                            throw 'Owner artifact publication encountered a non-regular Unix file.'
                        }
                    }
                    Copy-CirnetVerificationFile $entry.FullName $target $CancellationToken
                    if ((Get-CirnetHash $target) -cne (Get-CirnetHash $entry.FullName)) {
                        throw 'Owner artifact publication failed its SHA-256 verification.'
                    }
                    $group.fileCount++
                    $group.bytes += $entry.Length
                }
            }
        }
        $summary.groups[$name] = $group
        $summary.fileCount += $group.fileCount
        $summary.bytes += $group.bytes
    }
    $summary
}
