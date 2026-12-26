#requires -Version 7.0
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$module = Join-Path $repo 'scripts/shared/Bundle.psm1'
$package = Join-Path $repo 'scripts/package.ps1'
if (-not (Test-Path -LiteralPath $module -PathType Leaf)) {
    throw 'Cannot verify a standalone bundle because scripts/shared/Bundle.psm1 is missing.'
}
Import-Module $module -Force
Import-Module (Join-Path $repo 'scripts/distribution/OperationalPackage.psm1')
$script:passed = 0
$script:skipped = 0

function Assert-BundleTest($Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
    $script:passed++
}

function Assert-BundleRejected([scriptblock]$Action, [string]$Expected) {
    try { & $Action | Out-Null }
    catch {
        if ($_.Exception.Message -match $Expected) {
            $script:passed++
            return
        }
        throw
    }
    throw "Expected rejection matching '$Expected'."
}

function Write-TestManifest {
    $manifest | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $fixture 'bundle.json') -Encoding utf8NoBOM
}

$target = Resolve-CirnetRoot -Path ([IO.Path]::TrimEndingDirectorySeparator([IO.Path]::GetFullPath([IO.Path]::GetTempPath())))
$session = Resolve-CirnetPath -Root $target -Relative ('package-test-' + [guid]::NewGuid().ToString('N'))
$fixture = Join-Path $session 'fixture Việt Nam'
$resource = 'skills/cirnet-verification/references/chi tiết.md'
$linkDoc = 'skills/cirnet-verification/SKILL.md'

try {
    New-Item -ItemType Directory -Path (Join-Path $fixture 'skills/cirnet-verification/references') -Force | Out-Null
    New-Item -ItemType Directory -Path (Join-Path $fixture 'LICENSES') -Force | Out-Null
    $payload = [ordered]@{
        'AGENTS.md' = "# Test baseline`n"
        'LICENSE' = "Test notice`n"
        'LICENSING.md' = "Test licensing scope`n"
        'LICENSES/GPL-3.0.txt' = "Test GPL notice`n"
        'LICENSES/Apache-2.0.txt' = "Test Apache notice`n"
        'THIRD_PARTY_NOTICES.md' = "[License](LICENSE)`n"
        $linkDoc = @'
---
name: cirnet-verification
description: Fixture skill.
---

Read [Checklist][check].

[check]: <references/chi tiết.md#checklist>

```markdown
[Example](../../example.md)
```
'@
        $resource = "# Checklist`n`n[Skill](../SKILL.md)`n"
    }
    $manifest = [ordered]@{
        format = 1
        version = '0.2.0'
        revision = 'a' * 40
        dirty = $false
        files = @()
    }
    foreach ($path in $payload.Keys) {
        $file = Join-Path $fixture $path
        [IO.File]::WriteAllText($file, $payload[$path])
        $manifest.files += @{ path = $path; sha256 = (Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant() }
    }
    Write-TestManifest
    $before = (Get-Item -LiteralPath (Join-Path $fixture 'bundle.json')).LastWriteTimeUtc
    $bundle = Read-CirnetBundle -Source $fixture
    Assert-BundleTest ($bundle.Root -ceq $fixture -and $bundle.Manifest.version -eq '0.2.0') 'Valid standalone fixture should load.'
    Assert-BundleTest ((Get-Item -LiteralPath (Join-Path $fixture 'bundle.json')).LastWriteTimeUtc -eq $before) 'Validation touched the manifest.'

    $relativePath = 'skills/cirnet-verification/unknown.json'
    Assert-BundleTest ((Resolve-CirnetPath -Root $fixture -Relative $relativePath) -ceq (Join-Path $fixture $relativePath).Replace('/', [IO.Path]::DirectorySeparatorChar)) 'Safe missing file should resolve.'
    foreach ($badPath in @('../neighbor', '/rooted', 'C:/rooted', 'x\y', 'x//y', 'x/y:stream', 'x/Con.txt', 'x/COM¹.txt', 'x/trailing.', 'x/trailing ', 'SKILLS/cirnet-verification/SKILL.md')) {
        Assert-BundleRejected { Resolve-CirnetPath -Root $fixture -Relative $badPath } 'path|case'
    }

    $manifest.files[0].sha256 = '0' * 64
    Write-TestManifest
    Assert-BundleRejected { Read-CirnetBundle -Source $fixture } 'hash'
    $manifest.files[0].sha256 = (Get-FileHash -LiteralPath (Join-Path $fixture 'AGENTS.md')).Hash.ToLowerInvariant()

    $manifest.files[0].path = '../AGENTS.md'
    Write-TestManifest
    Assert-BundleRejected { Read-CirnetBundle -Source $fixture } 'path'
    $manifest.files[0].path = 'AGENTS.md'

    $files = $manifest.files
    $manifest.files += @{ path = 'skills/cirnet-verification/References/ignored.md'; sha256 = '0' * 64 }
    Write-TestManifest
    Assert-BundleRejected { Read-CirnetBundle -Source $fixture } 'case|path'
    $manifest.files = $files
    Write-TestManifest

    $extra = Join-Path $fixture 'local-secret.txt'
    Set-Content -LiteralPath $extra -Value 'fixture only'
    Assert-BundleRejected { Read-CirnetBundle -Source $fixture } 'unexpected|allowlist'
    Remove-Item -LiteralPath $extra

    Remove-Item -LiteralPath (Join-Path $fixture $resource)
    $manifest.files = $files | Where-Object path -ne $resource
    Write-TestManifest
    Assert-BundleRejected { Read-CirnetBundle -Source $fixture } 'reference|missing'
    [IO.File]::WriteAllText((Join-Path $fixture $resource), $payload[$resource])
    $manifest.files = $files
    $entry = $manifest.files | Where-Object path -eq $linkDoc
    $linkFixture = "---`nname: cirnet-verification`ndescription: Fixture skill.`n---`n"
    foreach ($badLink in @(
        '[unsafe](../../AGENTS.md)',
        '[unsafe](%2e%2e/%2e%2e/AGENTS.md)',
        '[invalid fragment](references/chi%20ti%E1%BA%BFt.md#missing)',
        '[ADS](asset.md:stream)',
        "[Read][detail]`n`n[detail]: ../../AGENTS.md`n[DETAIL]: $($resource.Substring($resource.IndexOf('/references/') + 1).Replace(' ', '%20'))"
    )) {
        [IO.File]::WriteAllText((Join-Path $fixture $linkDoc), $linkFixture + $badLink)
        $entry.sha256 = (Get-FileHash -LiteralPath (Join-Path $fixture $linkDoc)).Hash.ToLowerInvariant()
        Write-TestManifest
        Assert-BundleRejected { Read-CirnetBundle -Source $fixture } 'reference|fragment|path'
    }
    foreach ($invalidMetadata in @(
        ($payload[$linkDoc] -replace 'name: cirnet-verification', 'name: cirnet-debugging'),
        ($payload[$linkDoc] -replace 'description: Fixture skill\.', 'description: []'),
        ($payload[$linkDoc] -replace 'description: Fixture skill\.', "description: Fixture skill.`nname: cirnet-verification")
    )) {
        [IO.File]::WriteAllText((Join-Path $fixture $linkDoc), $invalidMetadata)
        $entry.sha256 = (Get-FileHash -LiteralPath (Join-Path $fixture $linkDoc)).Hash.ToLowerInvariant()
        Write-TestManifest
        Assert-BundleRejected { Read-CirnetBundle -Source $fixture } 'frontmatter|metadata'
    }
    [IO.File]::WriteAllText((Join-Path $fixture $linkDoc), $payload[$linkDoc])
    $entry.sha256 = (Get-FileHash -LiteralPath (Join-Path $fixture $linkDoc)).Hash.ToLowerInvariant()
    Write-TestManifest

    $outside = Join-Path $session 'neighbor'
    New-Item -ItemType Directory -Path $outside | Out-Null
    $link = Join-Path $fixture 'skills/cirnet-verification/escape'
    try {
        if ($IsWindows) { New-Item -ItemType Junction -Path $link -Target $outside | Out-Null }
        else { New-Item -ItemType SymbolicLink -Path $link -Target $outside | Out-Null }
    }
    catch {
        $script:skipped++
        Write-Host "NOT_RUN: reparse fixture unavailable ($($_.Exception.Message))"
    }
    if (Test-Path -LiteralPath $link) {
        try {
            Assert-BundleRejected { Resolve-CirnetPath -Root $fixture -Relative 'skills/cirnet-verification/escape/new.md' } 'reparse|symbolic'
            Assert-BundleRejected { Read-CirnetBundle -Source $fixture } 'reparse|symbolic'
        }
        finally { [IO.Directory]::Delete($link) }
    }

    $buildFixture = Join-Path $session 'source provenance'
    foreach ($relative in @('Cargo.toml','Cargo.lock','core/lib.rs','desktop/CMakeLists.txt',
        'desktop/features/repositories/dashboard_registry.cpp','desktop/features/environments/dashboard_environment.cpp','desktop/resources/icons/check.svg','desktop/tests/fixture.cpp')) {
        $path = Join-Path $buildFixture $relative
        [void][IO.Directory]::CreateDirectory((Split-Path $path -Parent))
        [IO.File]::WriteAllText($path,$relative)
    }
    $beforeIdentity = Get-CirnetOperationalBuildIdentity -Source $buildFixture
    foreach ($relative in @('desktop/features/repositories/dashboard_registry.cpp','desktop/features/environments/dashboard_environment.cpp','desktop/resources/icons/check.svg')) {
        $path = Join-Path $buildFixture $relative
        [IO.File]::AppendAllText($path,'changed')
        $afterIdentity = Get-CirnetOperationalBuildIdentity -Source $buildFixture
        Assert-BundleTest ($afterIdentity.dashboard -cne $beforeIdentity.dashboard -and
            $afterIdentity.core -ceq $beforeIdentity.core) "Fingerprint omitted '$relative'."
        [IO.File]::WriteAllText($path,$relative)
    }
    [IO.File]::AppendAllText((Join-Path $buildFixture 'desktop/tests/fixture.cpp'),'changed')
    Assert-BundleTest ((Get-CirnetOperationalBuildIdentity -Source $buildFixture).dashboard -ceq $beforeIdentity.dashboard) 'Test fixture entered the production fingerprint.'
    foreach ($notice in @('LICENSE-BACKLOG','PROVENANCE.md')) {
        Assert-BundleTest (Test-CirnetOperationalPath "management/task-engine-poc/$notice") 'The reader dropped an original package path.'
        Assert-BundleTest (Test-CirnetOperationalPath "third_party/backlog-md/$notice") 'The reader dropped the current package path.'
    }

    $dynamic = @('runtime/quality/testing/ProjectChecks.ps1', 'runtime/knowledge/Lookup.psm1', 'knowledge/fr/notes/help.md')
    $inventory = @(Get-CirnetOperationalSourcePaths -TrackedPaths ($dynamic + $dynamic + @('runtime/a.cmd','runtime/tmp/hidden.exe')))
    foreach ($path in $dynamic) {
        Assert-BundleTest (@($inventory | Where-Object { $_ -ceq $path }).Count -eq 1 -and
            (Test-CirnetOperationalPath $path)) "Missing dynamic dependency '$path'."
    }
    Assert-BundleTest ('runtime/a.cmd' -cnotin $inventory -and 'runtime/tmp/hidden.exe' -cnotin $inventory) 'Unexpected binary in source selection.'
    Assert-BundleRejected { Get-CirnetOperationalSourcePaths @('runtime/testing/Foo.ps1','runtime/testing/foo.ps1') } 'collision'
    Assert-BundleRejected { Get-CirnetOperationalSourcePaths @('profiles/../secret.json') } 'unsafe'

    $workflowSources = @('scripts/development-plan.ps1', 'scripts/management/DevelopmentPlan.psm1',
        'scripts/run-verification.ps1', 'scripts/quality/Independent.psm1', 'scripts/quality/Product.psm1')
    $operationalPaths = @(Get-CirnetOperationalSourcePaths -TrackedPaths @(
        'scripts/quality/Independent.psm1', 'scripts/quality/Adapters.psm1', 'scripts/quality/Product.psm1', 'scripts/unreviewed.ps1'
    ))
    foreach ($path in $workflowSources) {
        Assert-BundleTest (@($operationalPaths | Where-Object { $_ -ceq $path }).Count -eq 1) "Operational composition must select '$path' once."
        Assert-BundleTest (Test-CirnetOperationalPath $path) "Operational verifier rejects '$path'."
    }
    Assert-BundleTest ($operationalPaths -ccontains 'scripts/task-quality.ps1' -and
        $operationalPaths -ccontains 'scripts/quality/Adapters.psm1' -and
        $operationalPaths -cnotcontains 'scripts/unreviewed.ps1') 'Operational composition lost an existing entry point or accepted an unreviewed one.'

    # Exercise a clean, unrelated source tree and a profile added without changing DevKit.
    $project = Join-Path $session 'acme'
    $custom = Join-Path $project 'profiles/review'
    $skill = Join-Path $project 'manual/abilities/acme-review'
    [void][IO.Directory]::CreateDirectory($custom)
    [void][IO.Directory]::CreateDirectory($skill)
    foreach ($path in 'AGENTS.md','LICENSE','LICENSING.md','LICENSES/GPL-3.0.txt','LICENSES/Apache-2.0.txt','THIRD_PARTY_NOTICES.md') {
        $file = Join-Path $project $path
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file))
        [IO.File]::WriteAllText($file, "Fixture $path`n")
    }
    [IO.File]::WriteAllText("$project/VERSION", "1.0.0`n")
    [IO.File]::WriteAllText("$custom/knowledge.tsv", "version`t1`nlanguages`tmanual`nkind`tskills`tabilities`ndefault-skill`tacme-review`n")
    [IO.File]::WriteAllText("$skill/SKILL.md", "---`nname: acme-review`ndescription: Verify project changes.`n---`n# Review`n")
    & git -C $project init --quiet --template= -b main
    if ($LASTEXITCODE) { throw 'Could not initialize project fixture.' }
    & git -C $project -c core.autocrlf=false add -- .
    if ($LASTEXITCODE) { throw 'Could not stage project fixture.' }
    & git -C $project -c core.autocrlf=false -c user.name=Fixture -c user.email=fixture@example.invalid -c commit.gpgsign=false -c core.hooksPath=absent-hooks commit -qm project
    if ($LASTEXITCODE) { throw 'Could not commit project fixture.' }
    $commit = git -C $project rev-parse HEAD
    $release = & $package -Source $project -KnowledgeProfile review -Output "$session/acme-output" -Revision $commit -Apply
    [IO.Compression.ZipFile]::ExtractToDirectory($release.Archive, "$session/acme-read")
    $acme = (& $package -Verify -Source "$session/acme-read").Manifest
    Assert-BundleTest ($acme.revision -ceq $commit -and $acme.profile -ceq 'review' -and
        !$acme.dirty -and $acme.defaultSkills[0] -ceq 'acme-review' -and
        $acme.files.path -ccontains 'skills/acme-review/SKILL.md') 'Independent profile selection or Git identity lost.'

    $output = Join-Path $session 'output'
    $revision = git --no-optional-locks -C $repo rev-parse HEAD
    if ($LASTEXITCODE) { throw 'Cannot determine test worktree revision.' }
    $status = git --no-optional-locks -C $repo status --porcelain=v1 --untracked-files=all
    if ($LASTEXITCODE) { throw 'Cannot determine test worktree status.' }
    Assert-BundleRejected { & $package -Output $output } 'revision'
    Assert-BundleRejected { & $package -Output $output -Revision ('0' * 40) } 'revision'
    Assert-BundleRejected { & $package -Output $output -Revision HEAD -AllowDirty } 'revision'
    $selection = @{ Revision = $revision }
    if ($status) {
        Assert-BundleRejected { & $package -Output $output -Revision $revision } 'dirty|clean'
        $selection.AllowDirty = $true
    }
    & $package -Output $output @selection | Out-Null
    & $package -Output $output @selection -Apply -WhatIf | Out-Null
    Assert-BundleTest (-not (Test-Path -LiteralPath $output)) 'Preview or WhatIf created package output.'

    $report = & $package -Output $output @selection -Apply
    $other = & $package -Output $output @selection -KnowledgeProfile cirnetlab
    Assert-BundleTest ($report.Archive -cne $other.Archive -and $other.Archive -clike '*-cirnetlab-*') 'Profile archives collide.'
    Assert-BundleTest (Test-Path -LiteralPath $report.Archive -PathType Leaf) 'ZIP was not created.'
    Assert-BundleTest ([IO.Path]::GetFileName($report.Archive).StartsWith('cirnet-devkit-', [StringComparison]::Ordinal)) 'Archive did not use the current repository name.'
    $extracted = Join-Path $session 'extracted Việt Nam'
    [IO.Compression.ZipFile]::ExtractToDirectory($report.Archive, $extracted)
    $extractedBundle = & $package -Verify -Source $extracted
    $paths = @($extractedBundle.Manifest.files | ForEach-Object path)
    foreach ($required in @('AGENTS.md', 'LICENSE', 'LICENSING.md', 'LICENSES/GPL-3.0.txt', 'LICENSES/Apache-2.0.txt')) {
        Assert-BundleTest ($paths -ccontains $required) "Missing packaged licensing or runtime file: $required"
    }
    Assert-BundleTest (-not ($paths | Where-Object { $_ -cnotmatch '^(?:AGENTS\.md|LICENSE|THIRD_PARTY_NOTICES\.md|LICENSING\.md|LICENSES/(?:GPL-3\.0|Apache-2\.0)\.txt|skills/cirnet-.+)$' })) 'Payload escaped the allowlist.'
    Assert-BundleTest ($extractedBundle.Manifest.revision -ceq $revision -and $extractedBundle.Manifest.dirty -eq [bool]$status) 'Invalid bundle provenance.'
    $examples = 'skills/cirnet-implementation/references/engineering-examples.md'
    Assert-BundleTest ($paths -ccontains $examples) 'Implementation examples are missing from the extracted bundle.'
    $sourceExample = Join-Path $repo ('knowledge/en/' + $examples)
    Assert-BundleTest ((Get-CirnetHash (Join-Path $extracted $examples)) -ceq (Get-CirnetHash $sourceExample)) 'Packaged examples differ from the reviewed source.'
    Assert-BundleTest (-not ($paths | Where-Object { $_ -match '^vi/|^tests/|^scripts/|(?i)cases\.json|\.jsonl$' })) 'Evaluator or translation material escaped the bundle boundary.'
    $uiRule = 'knowledge/en/rules/engineering-workspace-ui.md'
    $uiSkill = 'skills/cirnet-engineering-workspace-ui/SKILL.md'
    Assert-BundleTest (Test-Path -LiteralPath (Resolve-CirnetPath -Root $repo -Relative $uiRule) -PathType Leaf) 'The canonical UI Rule is missing from the toolkit checkout.'
    Assert-BundleTest (-not ($paths | Where-Object { $_ -clike '*/engineering-workspace-ui.md' })) 'The checkout-only UI Rule entered the bundle.'

    $componentRoot = Join-Path $session 'operational components'
    $componentNames = & (Get-Module OperationalPackage) { $script:Components }
    $identity = Get-CirnetOperationalBuildIdentity -Source $repo
    $componentManifest = [ordered]@{
        format = 1; platform = 'windows-x64-mingw'; revision = $revision; qtVersion = '6.11.2'; mingwVersion = '13.1.0'
        core = @{ sourceSha256=$identity.core; evidenceSha256=('a'*64); toolchain='fixture' }
        dashboard = @{ sourceSha256=$identity.dashboard; evidenceSha256=('b'*64); toolchain='fixture' }
        files = @(foreach ($relative in $componentNames) {
            $file = Join-Path $componentRoot $relative
            [void][IO.Directory]::CreateDirectory((Split-Path $file -Parent))
            [IO.File]::WriteAllText($file,"Synthetic component $relative")
            @{ path=$relative; sha256=(Get-CirnetHash $file) }
        })
    }
    $componentFile = Join-Path $componentRoot 'components.json'
    $componentManifest | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $componentFile
    $operational = Get-CirnetOperationalPayload -Root $repo -Components $componentRoot -ComponentsSha256 (Get-CirnetHash $componentFile) `
        -SourcePaths (Get-CirnetOperationalSourcePaths -TrackedPaths @(git -C $repo ls-files)) `
        -ToolkitPayload (Get-CirnetPayload -Root $extracted -SkillRoot skills) -ToolkitManifest $extractedBundle.Manifest
    function Write-OperationalFixture([string]$Directory, $Files, $Manifest) {
        foreach ($relative in $Files.Keys) {
            if ($relative -ceq 'operational.json') { continue }
            $file = Join-Path $Directory $relative
            [void][IO.Directory]::CreateDirectory((Split-Path $file -Parent))
            [IO.File]::WriteAllBytes($file,$Files[$relative])
        }
        $manifestFile = Join-Path $Directory 'operational.json'
        $Manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $manifestFile
        Get-CirnetHash $manifestFile
    }
    $newManifest = [Text.Encoding]::UTF8.GetString($operational['operational.json']) | ConvertFrom-Json -AsHashtable
    $newDirectory = Join-Path $session 'current operational'
    $newHash = Write-OperationalFixture $newDirectory $operational $newManifest
    Assert-BundleTest ((Read-CirnetOperationalPackage $newDirectory $newHash).Manifest.format -eq 3) 'Current operational package did not validate.'
    $oldDirectory = Join-Path $session 'historical operational'
    $newManifest.Remove('profile')
    $newManifest.Remove('profileSha256')
    foreach ($entry in $newManifest.files) {
        if ($entry.path -cnotlike 'knowledge/en/*' -or $entry.path -ceq 'knowledge/en/README.md') { continue }
        $oldPath = $entry.path.Substring('knowledge/'.Length)
        $operational[$oldPath] = $operational[$entry.path]
        $operational.Remove($entry.path)
        $entry.path = $oldPath
    }
    $newManifest.format = 1
    $modernPaths = @('scripts/shared/KnowledgeProfile.psm1', 'profiles/default/knowledge.tsv', 'profiles/default/environment-tools.json')
    foreach ($path in $modernPaths) { $operational.Remove($path) }
    $newManifest.files = @($newManifest.files | Where-Object path -CNotIn $modernPaths)
    $oldToolkit = [Text.Encoding]::UTF8.GetString($operational['toolkit/bundle.json']) | ConvertFrom-Json -AsHashtable
    $oldToolkit.format = 1
    $oldToolkit.Remove('profile')
    $oldToolkit.Remove('profileSha256')
    $oldToolkit.Remove('defaultSkills')
    $operational['toolkit/bundle.json'] = [Text.Encoding]::UTF8.GetBytes(($oldToolkit | ConvertTo-Json -Depth 6))
    ($newManifest.files | Where-Object path -CEQ 'toolkit/bundle.json').sha256 = Get-CirnetPayloadHash -Bytes $operational['toolkit/bundle.json']
    foreach ($entry in $newManifest.files) {
        if ($entry.path -cnotlike 'third_party/backlog-md/*') { continue }
        $oldPath = $entry.path.Replace('third_party/backlog-md/','management/task-engine-poc/')
        $operational[$oldPath] = $operational[$entry.path]
        $operational.Remove($entry.path)
        $entry.path = $oldPath
    }
    $oldHash = Write-OperationalFixture $oldDirectory $operational $newManifest
    Assert-BundleTest ((Read-CirnetOperationalPackage $oldDirectory $oldHash).Manifest.format -eq 1) 'Historical operational package did not validate.'
    $newManifest.format = 2
    $mismatchHash = Write-OperationalFixture $oldDirectory $operational $newManifest
    Assert-BundleRejected { Read-CirnetOperationalPackage $oldDirectory $mismatchHash } 'Backlog notice layout'
    $fakeClientHome = Join-Path $session 'fake client home'
    $install = Join-Path $repo 'scripts/install.ps1'
    $verify = Join-Path $repo 'scripts/verify-install.ps1'
    $restore = Join-Path $repo 'scripts/restore.ps1'
    $destination = @{ Agent = 'Codex'; HomeRoot = $fakeClientHome }
    $optionalSkills = @(
        'cirnet-task-continuity'
        'cirnet-plan-spec-authoring'
        'cirnet-candidate-evaluation'
        'cirnet-cad-engineering'
        'cirnet-engineering-workspace-ui'
        'cirnet-repository-structure'
        'cirnet-documentation-sync'
    )
    & $install -Source $extracted @destination -Apply -WhatIf | Out-Null
    Assert-BundleTest (-not (Test-Path -LiteralPath $fakeClientHome)) 'WhatIf wrote into the fake home.'

    $defaultHome = Join-Path $session 'default client home'
    & $install -Source $extracted -Agent Codex -HomeRoot $defaultHome -Apply | Out-Null
    & $verify -Source $extracted -Agent Codex -HomeRoot $defaultHome | Out-Null
    $defaults = @(Get-ChildItem -LiteralPath (Join-Path $defaultHome '.agents/skills') -Directory | Sort-Object Name | ForEach-Object Name)
    Assert-BundleTest (($defaults -join ',') -ceq 'cirnet-debugging,cirnet-implementation,cirnet-verification') 'Unexpected default Skill selection.'

    foreach ($skill in $optionalSkills) {
        Assert-BundleTest ($paths -ccontains "skills/$skill/SKILL.md") "Opt-in Skill '$skill' is missing from the bundle."
    }
    # Fresh default clients can follow checkout-relative guidance without installing either optional Skill.
    $engineeringSkills = @('cirnet-repository-structure', 'cirnet-documentation-sync')
    $installedBaseline = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $defaultHome '.codex/AGENTS.md')
    $checkoutReferences = @('knowledge/en/rules/repository-organization.md', 'knowledge/en/policies/documentation.md')
    Import-Module (Join-Path $repo 'scripts/shared/KnowledgeProfile.psm1')
    $profileText = Get-Content -Raw (Join-Path $repo 'profiles/default/knowledge.tsv')
    $profile = ConvertFrom-CirnetKnowledgeProfile $profileText
    $template = "$($profile.languages.en)/$($profile.kinds.skills)/<name>/SKILL.md"
    Assert-BundleTest ($installedBaseline.Contains($template)) 'Missing checkout Skill template.'
    foreach ($skill in $engineeringSkills) {
        Assert-BundleTest ($installedBaseline.Contains($skill)) "Bootstrap omitted $skill."
        $relative = $template.Replace('<name>', $skill)
        $source = Resolve-CirnetPath $repo $relative
        Assert-BundleTest ((Get-CirnetHash $source) -ceq (Get-CirnetHash (Join-Path $extracted "skills/$skill/SKILL.md"))) "Fallback differs for $skill."
    }
    foreach ($relative in $checkoutReferences) {
        Assert-BundleTest ($installedBaseline.Contains($relative, [StringComparison]::Ordinal)) "The installed baseline lost the fallback reference '$relative'."
        Assert-BundleTest (Test-Path -LiteralPath (Resolve-CirnetPath -Root $repo -Relative $relative) -PathType Leaf) "The approved checkout cannot resolve '$relative'."
        Assert-BundleTest ($paths -cnotcontains $relative) "Checkout guidance '$relative' entered the bundle at its source path."
    }

    # Explicit selection adds only the two requested workflows alongside the defaults.
    $engineeringSelection = $defaults + $engineeringSkills
    & $install -Source $extracted -Agent Codex -HomeRoot $defaultHome -Skills $engineeringSelection | Out-Null
    foreach ($skill in $engineeringSkills) {
        Assert-BundleTest (-not (Test-Path -LiteralPath (Join-Path $defaultHome ".agents/skills/$skill"))) "Preview installed optional '$skill'."
    }
    & $install -Source $extracted -Agent Codex -HomeRoot $defaultHome -Skills $engineeringSelection -Apply | Out-Null
    & $verify -Source $extracted -Agent Codex -HomeRoot $defaultHome -Skills $engineeringSelection | Out-Null
    $installedSkills = @(Get-ChildItem -LiteralPath (Join-Path $defaultHome '.agents/skills') -Directory | Sort-Object Name | ForEach-Object Name)
    Assert-BundleTest (($installedSkills -join ',') -ceq (($engineeringSelection | Sort-Object) -join ',')) 'Explicit engineering Skill selection changed unrelated Skill destinations.'
    foreach ($skill in $engineeringSkills) {
        $relative = "skills/$skill/SKILL.md"
        $sourceHash = Get-CirnetHash (Join-Path $repo "knowledge/en/$relative")
        Assert-BundleTest ((Get-CirnetHash (Join-Path $defaultHome ".agents/$relative")) -ceq $sourceHash) "Installed engineering Skill '$skill' differs from the approved source."
    }
    Write-Host 'PASS: default checkout fallback and explicit engineering Skill selection'

    $cadRule = 'knowledge/en/rules/cad-engineering.md'
    Assert-BundleTest (Test-Path -LiteralPath (Resolve-CirnetPath -Root $repo -Relative $cadRule) -PathType Leaf) 'The canonical CAD Rule is missing from the toolkit checkout.'
    Assert-BundleTest (-not ($paths | Where-Object { $_ -clike '*/cad-engineering.md' -or $_ -clike '*/verify-cad-asset.mjs' })) 'Checkout-only CAD resources entered the bundle.'
    $selectedSkills = @(Get-ChildItem -LiteralPath (Join-Path $repo 'knowledge/en/skills') -Directory |
        Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'SKILL.md') -PathType Leaf } |
        Sort-Object Name | ForEach-Object Name)
    Assert-BundleTest ($selectedSkills.Count -eq 17) 'Expected all 17 retained Skill definitions.'
    $packagedSkills = @($paths | Where-Object { $_ -cmatch '^skills/[^/]+/SKILL\.md$' })
    Assert-BundleTest ($packagedSkills.Count -eq $selectedSkills.Count) 'Unexpected Skill inventory in the bundle.'
    & $install -Source $extracted @destination -Skills $selectedSkills -Apply | Out-Null
    & $verify -Source $extracted @destination -Skills $selectedSkills | Out-Null
    $installedUiSkill = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $fakeClientHome ".agents/$uiSkill")
    Assert-BundleTest ($installedUiSkill.Contains($uiRule, [StringComparison]::Ordinal)) 'The installed UI Skill lost its canonical checkout Rule reference.'
    $installedCadSkill = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $fakeClientHome '.agents/skills/cirnet-cad-engineering/SKILL.md')
    Assert-BundleTest ($installedCadSkill.Contains($cadRule, [StringComparison]::Ordinal)) 'The installed CAD Skill lost its canonical checkout Rule reference.'
    foreach ($skill in $selectedSkills) {
        $relative = "skills/$skill/SKILL.md"
        $sourceHash = Get-CirnetHash (Join-Path $repo "knowledge/en/$relative")
        $installedHash = Get-CirnetHash (Join-Path $fakeClientHome ".agents/$relative")
        Assert-BundleTest ($installedHash -ceq $sourceHash) "Installed opt-in Skill '$skill' differs from its canonical source."
    }
    $installed = Join-Path $fakeClientHome ('.agents/' + $examples)
    $exampleBytes = [IO.File]::ReadAllBytes($installed)
    [IO.File]::AppendAllText($installed, 'Unexpected bytes.')
    Assert-BundleRejected { & $verify -Source $extracted @destination -Skills $selectedSkills } 'validation|differ|conflict|verify|drift'
    [IO.File]::WriteAllBytes($installed, $exampleBytes)
    Assert-BundleTest ((Get-CirnetHash $installed) -ceq (Get-CirnetHash $sourceExample)) 'Installed examples differ from the reviewed source.'
    $receipts = @(Get-ChildItem -LiteralPath (Join-Path $fakeClientHome '.cirnet-toolkit/codex/backups') -Filter receipt.json -File -Recurse)
    Assert-BundleTest ($receipts.Count -eq 1) 'Expected a single fake-home receipt.'
    & $restore -Backup $receipts[0].FullName @destination -Apply | Out-Null
    Assert-BundleTest (-not (Test-Path -LiteralPath $installed)) 'Restore left the packaged examples installed.'

    $adapters = @(
        @{ Agent = 'Claude'; Baseline = '.claude/CLAUDE.md'; Skills = '.claude/skills'; Common = '.claude/cirnet/AGENTS.md' }
        @{ Agent = 'Antigravity'; Baseline = '.gemini/AGENTS.md'; Skills = '.gemini/config/skills'; Common = $null }
    )
    foreach ($adapter in $adapters) {
        $adapterHome = Join-Path $session ("fake " + $adapter.Agent + ' home')
        $baseline = Join-Path $adapterHome $adapter.Baseline
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($baseline))
        $personal = [Text.UTF8Encoding]::new($true).GetPreamble() +
            [Text.Encoding]::UTF8.GetBytes("# Personal rule`r`n")
        [IO.File]::WriteAllBytes($baseline, $personal)
        $baselineHash = Get-CirnetHash $baseline
        $params = @{ Agent = $adapter.Agent; HomeRoot = $adapterHome }
        $skill = 'cirnet-implementation'
        $installedReference = Join-Path $adapterHome (Join-Path $adapter.Skills "$skill/references/engineering-examples.md")
        & $install -Source $extracted @params -Skills $skill -Apply | Out-Null
        & $verify -Source $extracted @params -Skills $skill | Out-Null
        Assert-BundleTest ((Get-CirnetHash $installedReference) -ceq (Get-CirnetHash $sourceExample)) "Installed $($adapter.Agent) resource differs from the bundle."
        if ($adapter.Common) {
            Assert-BundleTest ((Get-CirnetHash (Join-Path $adapterHome $adapter.Common)) -ceq
                (Get-CirnetHash (Join-Path $extracted 'AGENTS.md'))) 'Claude import target differs from the extracted baseline.'
        }
        $backupRoot = Join-Path $adapterHome ".cirnet-toolkit/$($adapter.Agent.ToLowerInvariant())/backups"
        $receipt = @(Get-ChildItem -LiteralPath $backupRoot -Filter receipt.json -File -Recurse)
        Assert-BundleTest ($receipt.Count -eq 1) "Expected one $($adapter.Agent) receipt."
        & $restore -Backup $receipt[0].FullName @params -Apply | Out-Null
        Assert-BundleTest ((Get-CirnetHash $baseline) -ceq $baselineHash) "Restore changed $($adapter.Agent) personal bytes."
        Assert-BundleTest (-not (Test-Path -LiteralPath $installedReference)) "Restore left a packaged $($adapter.Agent) skill resource installed."
    }

    Assert-BundleRejected { & $package -Output $output @selection -Apply } 'exists'
    Write-Host "PASS: $script:passed package assertions; $script:skipped fixture skips. Installed layout verified for Codex, Claude and Antigravity. Client loading was not tested."
}
finally {
    $fullSession = Resolve-CirnetRoot -Path $session
    if ([IO.Path]::GetDirectoryName($fullSession) -cne $target -or [IO.Path]::GetFileName($fullSession) -cnotmatch '^package-test-[0-9a-f]{32}$') {
        throw 'Unexpected test cleanup path.'
    }
    if (Test-Path -LiteralPath $fullSession) { Remove-Item -LiteralPath $fullSession -Recurse -Force }
}
