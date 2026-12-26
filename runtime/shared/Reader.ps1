function Read-LocalPath([string]$Path) {
    if (![IO.Path]::IsPathFullyQualified($Path) -or $Path -match '^[\\/]{2}|[\x00-\x1f]') {
        throw 'Select a fully qualified local path.'
    }
    [IO.Path]::GetFullPath($Path)
}

function Read-Engine([string[]]$Arguments) {
    $executable = Read-LocalPath $Engine
    if ([IO.Path]::GetFileName($executable) -cnotin @('cirnet-task','cirnet-task.exe') -or
        ![IO.File]::Exists($executable)) { throw 'Trusted cirnet-task executable unavailable.' }
    $start = [Diagnostics.ProcessStartInfo]::new($executable)
    $start.WorkingDirectory = $rules
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.UseShellExecute = $false
    $source = @('--repo',$Repository,'--rev',$engineRevision)
    foreach ($arg in (@('--json') + $source + $Arguments)) { $start.ArgumentList.Add($arg) }
    $process = Invoke-CirnetControlledProcess -Info $start -TimeoutSeconds 12 -StdoutLimit 1MB -StderrLimit 8192
    if ($process.State -cne 'Finished' -or $process.StdoutOverflow -or $process.StderrOverflow) {
        throw "Task Engine capture unavailable ($($process.State))."
    }
    if ($process.ExitCode -ne 0) {
        throw "Task Engine rejected the selected query (exit $($process.ExitCode))."
    }
    $value = ConvertFrom-ContinuityJson $process.Stdout -UniqueProperties
    $authority = 'staged-read-only'
    if ($value.schemaVersion -ne 1 -or $value.authority -cne $authority -or
        $value.revision -cnotmatch '^[a-f0-9]{40,64}\z' -or $value.revision -cne $engineRevision) {
        throw 'Unsupported Task Engine schema, authority or revision.'
    }
    $value
}

function Read-Blob([string]$Path, [string]$Sha256 = '', [string]$SourceRevision = $Revision) {
    $blob = "${SourceRevision}:$Path"
    $size = (Invoke-ContinuityGit -Root $Repository -GitArgs @('cat-file','-s',$blob)).Text.Trim()
    if ($size -cnotmatch '^\d{1,6}\z' -or [int]$size -gt 256KB) { throw 'Committed document exceeds the display limit.' }
    $bytes = (Invoke-ContinuityGit -Root $Repository -GitArgs @('cat-file','blob',$blob) -RawOutput).Bytes
    $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
    if ($Sha256 -and $digest -cne $Sha256) { throw 'The record and its pinned document disagree.' }
    @{ path=$Path; sha256=$digest; text=$encoding.GetString($bytes); revision=$SourceRevision }
}

function Get-Section([string]$Id, [scriptblock]$Read) {
    try {
        $data = & $Read
        @{ id=$Id; status=if ($null -eq $data) { 'NOT_RUN' } else { 'PASS' }; data=$data }
    } catch {
        @{ id=$Id; status='BLOCKED'; reason=$_.Exception.Message }
    }
}

function Get-EngineSection([string]$Id,[string[]]$Arguments) {
    Get-Section $Id { Read-Engine $Arguments }
}

function Get-RecordSource([string]$Identifier) {
    if ($Identifier -cnotmatch '^[A-Za-z0-9][A-Za-z0-9._-]{0,79}\z') { throw 'Invalid managed record identity.' }
    $response = Read-Engine @('record',$Identifier)
    $item = $response.result
    if ($item.id -cne $Identifier -or $item.source.sha256 -cnotmatch '^[a-f0-9]{64}\z' -or
        $item.source.path -cnotmatch '^[a-zA-Z0-9._-]+(?:/[a-zA-Z0-9._-]+)*\z' -or
        $item.source.path -match '(?:^|/)\.\.?(?:/|$)') { throw 'Invalid source identity.' }
    Read-Blob "management/context/$($item.source.path)" $item.source.sha256 $engineRevision
}
