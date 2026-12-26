function Read-SearchBlobBatch($Entries) {
    $unresolved = @($Entries | Where-Object { !$_.ContainsKey('oid') })
    $records = @()
    if ($unresolved.Count) {
        $names = @($unresolved | ForEach-Object { "$($_.revision):$($_.path)" })
        $header = (Invoke-ContinuityGit $Repository @('cat-file','--batch-check') -StandardInput (($names -join "`n") + "`n")).Text
        $records = $header.TrimEnd("`n").Split("`n")
        if ($records.Count -ne $names.Count) { throw 'Invalid Git blob inventory.' }
    }
    $objects = [Collections.Generic.List[string]]::new()
    $selected = [Collections.Generic.List[object]]::new()
    $nextUnresolved = 0
    foreach ($entry in $Entries) {
        $record = if ($entry.ContainsKey('oid')) { "$($entry.oid) blob $($entry.size)" } else { $records[$nextUnresolved++] }
        if ($record -cmatch '^([a-f0-9]{40,64}) blob (\d{1,6})\z' -and [int]$Matches[2] -le 256KB) {
            $objects.Add($Matches[1])
            $selected.Add(@{ entry=$entry; header=$record; length=[int]$Matches[2] })
        }
    }
    if (!$objects.Count) { return @{ partial=$true; documents=@() } }
    $bytes = (Invoke-ContinuityGit $Repository @('cat-file','--batch') -StandardInput (($objects -join "`n") + "`n") -RawOutput).Bytes
    $documents = [Collections.Generic.List[object]]::new()
    $offset = 0
    foreach ($blob in $selected) {
        $lineEnd = [Array]::IndexOf($bytes, [byte]10, $offset)
        $end = $lineEnd + 1 + $blob.length
        if ($lineEnd -lt $offset -or $end -ge $bytes.Length -or $bytes[$end] -ne 10 -or
            $encoding.GetString($bytes, $offset, $lineEnd - $offset) -cne $blob.header) {
            throw 'Invalid Git blob data.'
        }
        $entry = $blob.entry
        $offset = $end + 1
        if ($entry['digest']) {
            $data = [byte[]]::new($blob.length)
            [Array]::Copy($bytes, $lineEnd + 1, $data, 0, $data.Length)
            $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data)).ToLowerInvariant()
            if ($digest -cne $entry.digest) { continue }
        }
        try { $decoded = $encoding.GetString($bytes, $lineEnd + 1, $blob.length) }
        catch [Text.DecoderFallbackException] { continue }
        $documents.Add(@{ route=$entry.route; id=$entry.id; title=$entry.title; path=$entry.path; text=$decoded })
    }
    if ($offset -ne $bytes.Length) { throw 'Unexpected Git blob data.' }
    @{ partial=$documents.Count -ne $Entries.Count; documents=$documents.ToArray() }
}

function Read-SearchDocuments {
    $catalog = @()
    $incomplete = $false
    try {
        $import = Read-Import
        $archiveRevision = Resolve-ContextRevision
        foreach ($item in $import.files.Values) {
            if ($item['destination'] -cmatch '^(?:archive/)?tasks/(nv-[0-9]{3})\.md\z') {
                $id = $Matches[1].ToUpperInvariant()
                $catalog += @{ route='Tasks'; id=$id; path="management/context/$($item.destination)"; title=$id; digest=$item.sha256; revision=$archiveRevision }
            }
        }
        foreach ($item in @(Get-ArchiveDocuments $import | Sort-Object -Property destination)) {
            if ($item.destination -cmatch '^archive/tasks/nv-[0-9]{3}\.md\z') { continue }
            $catalog += @{ route='Archive'; id=$item.destination; path="management/context/$($item.destination)"
                           title=$item.destination; digest=$item.sha256; revision=$archiveRevision }
        }
    } catch { $incomplete = $true }
    $references = @()
    $referenceCatalogAvailable = $true
    try { $references = @(Read-TechnicalReferences | ForEach-Object { $_ + @{ route = 'Rules' } }) }
    catch { $referenceCatalogAvailable = $false }
    # Search references first. Each batch stays below the 64 MiB Git capture limit (160 × 256 KiB).
    $catalog = $references + $catalog
    $maxDocuments = 160
    $remaining = 1792KB
    $documents = [Collections.Generic.List[object]]::new()
    if ($catalog.Count) {
        $count = [Math]::Min($maxDocuments, $catalog.Count)
        $incomplete = $incomplete -or $count -ne $catalog.Count
        try {
            $batch = Read-SearchBlobBatch $catalog[0..($count - 1)]
            $incomplete = $incomplete -or $batch.partial
            $batchJson = ConvertTo-Json -InputObject $batch.documents -Depth 4 -Compress
            if ($encoding.GetByteCount($batchJson) -le $remaining) {
                $documents.AddRange([object[]]$batch.documents)
            } else {
                foreach ($projected in $batch.documents) {
                    $size = 1 + $encoding.GetByteCount((ConvertTo-Json -InputObject $projected -Depth 4 -Compress))
                    if ($size -gt $remaining) { $incomplete = $true; continue }
                    $remaining -= $size
                    $documents.Add($projected)
                }
            }
        } catch { $incomplete = $true }
    }
    $indexedReferences = @($documents | Where-Object route -CEQ 'Rules').Count
    @{ documents=$documents.ToArray(); incomplete=($incomplete -or !$referenceCatalogAvailable);
       referenceTotal=$references.Count; indexedReferences=$indexedReferences; referenceCatalogAvailable=$referenceCatalogAvailable }
}

function Read-Document {
    $reference = Resolve-ReferenceDocument $Record
    if ($reference) { return Read-Blob $reference }
    if ($Record -cmatch '^(?:NV|DEC|ISSUE)-[0-9]{3}\z' -or $Record -cin @('project-state.md','roadmap.md')) {
        $script:engineRevision = Resolve-ContextRevision
        return Get-RecordSource $Record
    }
    $path = (Read-Import).files.Values | Where-Object { $_['destination'] -ceq $Record } | Select-Object -First 1
    if (!$path -or $Record -cnotmatch '^(archive/|decisions/|known-issues/|reports/)[a-z0-9_./-]+\.md\z' -or
        $Record -match '(?:^|/)\.\.?(?:/|$)') { throw 'Document is outside the approved reference and archive lists.' }
    Read-Blob "management/context/$Record" $path.sha256 (Resolve-ContextRevision)
}
