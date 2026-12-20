# Builds, tests and packs a ViceHook release. The files that ship are built by GitHub Actions from the tag
# (.github/workflows/release.yml runs this script there, plain, and attests every file); on a PC a plain run is a dry
# run whose files are never shipped.
#
#   pwsh tools/release.ps1 0.6.0             build, test, stage\ and ViceHook-0.6.0-windows-x64.zip (+ .sha256), the
#                                            Garage zip and the loader zip (+ .sha256), and build\release-page.md:
#                                            docs/release-notes/0.6.0.md, the SHA-256 of bin\'s two files and footer.md
#   pwsh tools/release.ps1 0.6.0 -Publish    on main, equal to origin/main, with build.yml passed on it: tag v0.6.0
#                                            and push the tag, wait for the release workflow's draft, download its
#                                            files to build\release-v0.6.0 and check each one's attestation and
#                                            .sha256. A tag already made (here or on origin) must be on HEAD. Test
#                                            those files in the game, then:
#   pwsh tools/release.ps1 0.6.0 -Finish     publish the draft (only if it still holds exactly those files), mark the
#                                            release before as older, add bin's two SHA-256 to installer/install.ps1's
#                                            table on main and push, and push template/ and template-lua/ to their
#                                            template repos (made on first use)
#
# A dry run of the release workflow itself, from main, with no tag: gh workflow run release.yml -f version=0.6.0. It
# makes the draft dryrun-v0.6.0, titled DRY RUN, to delete after a look.
#
# Needs: Visual Studio 2022 (C++), CMake, Python, git, and gh signed in (a plain run reads the published releases). The
# site mirror is not done here: the steps for projects.ethanaldrich.net are printed at the end.
param([Parameter(Mandatory)][string]$Version, [switch]$Publish, [switch]$Finish)
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)

# No param block: a named parameter takes any flag that starts its name (-w was read as -what), and CmdletBinding's
# common parameters would take others (-e). A list with commas goes in quotes: unquoted, it is split into arguments.
function Run {
    $what = $args[0]
    $rest = @($args | Select-Object -Skip 1)  # an array even for one argument, which @ would not pass whole
    Write-Host "> $args"
    & $what @rest
    if ($LASTEXITCODE) { throw "$what failed ($LASTEXITCODE)" }
}

if ($Publish -and $Finish) { throw "-Publish, test the files in the game, then -Finish: one at a time" }
if ($Version -notmatch '^(\d+)\.(\d+)\.(\d+)$') { throw "the version is X.Y.Z, such as 0.6.0" }
$hex = '0x{0:X2}{1:X2}{2:X2}' -f [int]$Matches[1], [int]$Matches[2], [int]$Matches[3]
if (-not (Select-String -Path src/core.cpp -SimpleMatch -Quiet "kHookVersion = $hex;")) {
    throw "src/core.cpp: kHookVersion is not $hex ($Version)"
}
if (git status --porcelain --untracked-files=no) { throw "commit or stash the changes first: a release is built from a commit" }
$notes = "docs/release-notes/$Version.md"
if ($Publish -and -not (Test-Path $notes)) { throw "write $notes first (the GitHub release text)" }
$zip = "ViceHook-$Version-windows-x64.zip"
$draft = "build\release-v$Version"  # -Publish downloads the draft's files here; -Finish publishes only these

function Write-Sha256([string]$file) {
    $hash = (Get-FileHash $file -Algorithm SHA256).Hash.ToLower()
    $name = Split-Path $file -Leaf
    [IO.File]::WriteAllText("$((Resolve-Path $file).Path).sha256", "$hash *$name`n")
    Write-Host "$name  sha256 $hash"
}
# bin's two files in a release zip, by SHA-256
function Get-BinHash([string]$zipFile) {
    $archive = [IO.Compression.ZipFile]::OpenRead((Resolve-Path $zipFile).Path)
    try {
        $h = [ordered]@{}
        foreach ($f in 'ViceHook.dll', 'ViceMenu.asi') {
            $h[$f] = (Get-FileHash -InputStream $archive.GetEntry("bin/$f").Open() -Algorithm SHA256).Hash.ToLower()
        }
        $h
    } finally { $archive.Dispose() }
}

if (-not ($Publish -or $Finish)) {
    # installer/install.ps1 tells an older official ViceHook from another project's build by SHA-256, so it must know
    # both files of every published release before this one (-Finish adds them). The pages since 0.9.1 give the two
    # hashes, which must be the ones in the table; for older pages the version must be there.
    $releases = Run gh api "repos/0x000NULL/vicehook/releases?per_page=100" | ConvertFrom-Json
    foreach ($r in $releases | Where-Object { -not $_.draft -and $_.tag_name -ne "v$Version" }) {
        $v = $r.tag_name.TrimStart('v')
        foreach ($f in 'ViceHook.dll', 'ViceMenu.asi') {
            $want = if ($r.body -match "- bin/$([regex]::Escape($f)): ``([0-9a-f]{64})``") { "'$($Matches[1])' = '$f $v'" } else { "= '$f $v'" }
            if (-not (Select-String -Path installer/install.ps1 -SimpleMatch -Quiet $want)) {
                throw "installer/install.ps1 lacks $($r.tag_name)'s $f ($want): add it with tools/add-official.ps1"
            }
        }
    }

    # -DVICEHOOK_RELEASE=ON defines VH_RELEASE: this build calls itself a release. The Visual Studio projects keep the
    # define until the next configure, so the finally configures again with it OFF: later dev builds must not claim to
    # be releases.
    try {
        Run cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVICEHOOK_RELEASE=ON
        Run cmake --build build --config Release
        Run build\Release\selftest.exe
        Run build\Release\settingstest.exe
        Run build\Release\luatest.exe
        Run build\Release\reloadtest.exe build\Release\testplugin.asi
        Run build\Release\overlaytest.exe assets\social-preview.png build\overlaytest.png
        Run build\Release\dirtytest.exe
        Run build\Release\rpfmodtest.exe build\Release\fakevicerpf.exe
        Run build\Release\crashtest.exe build\Release\testplugin.asi
        Run build\Release\oldhost.exe
        Run build\Release\oldpluginhost.exe
        Run build\Release\nettest.exe
        Run build\Release\jstest.exe
        Run build\Release\loadertest.exe build\loader\Release\xinput1_4.dll build\Release\fakehook_lean.dll
        Run pwsh -NoProfile -File tests\releasetest.ps1
        Run powershell -NoProfile -ExecutionPolicy Bypass -File tests\installtest.ps1 build\Release
        Run python tools/langcheck.py
        if (Select-String -Path sdk/abi/exports.txt -Pattern '^\w+  next  ' -Quiet) {
            throw "sdk/abi/exports.txt has exports whose first release is 'next': set them to $Version"
        }
        Run python tools/abi.py selftest
        Run python tools/abi.py check build\Release\ViceHook.dll

        # The two templates, which -Finish also pushes to their own repos: they build and pass their tests, and the
        # ViceHook files they carry copies of are current.
        function Same([string]$original, [string]$copy) {
            if ((git hash-object $original) -ne (git hash-object $copy)) { throw "${copy} is not the same as ${original}: copy it in" }
        }
        foreach ($h in Get-ChildItem sdk/inc/*.h) { Same $h.FullName "template/SDK/inc/$($h.Name)" }
        foreach ($f in Get-ChildItem sdk/sim -File) { Same $f.FullName "template/SDK/sim/$($f.Name)" }
        Same tools/natives.lua template-lua/tools/natives.lua
        Same tools/natives.lua examples/garage/tools/natives.lua
        Same tools/vh.d.lua template-lua/tools/vh.d.lua
        Same tools/vh.d.lua examples/garage/tools/vh.d.lua
        Same template-lua/tools/fake-game.lua examples/garage/tools/fake-game.lua
        Same menu/vh.lua template-lua/tools/vh.lua
        Same menu/vh.lua examples/garage/tools/vh.lua
        Same data/LICENSE-nativedb template/SDK/LICENSE-nativedb
        if (-not (Select-String -Path template/NOTICE.md -SimpleMatch -Quiet "ViceHook $Version release")) {
            throw "template/NOTICE.md does not name the ViceHook $Version release: change it with the SDK copy"
        }
        $lib = [IO.File]::ReadAllText("$PWD\template\SDK\lib\ViceHook.lib", [Text.Encoding]::Latin1)
        $exports = Get-Content sdk/abi/exports.txt | Where-Object { $_ -and -not $_.StartsWith('#') } | ForEach-Object { ($_ -split '\s+')[0] }
        $missing = $exports | Where-Object { -not $lib.Contains("__imp_$_`0") }
        if ($missing) { throw "template/SDK/lib/ViceHook.lib lacks $($missing -join ', '): copy in build\Release\ViceHook.lib" }
        Run cmake -S template -B template/build -G "Visual Studio 17 2022" -A x64
        Run cmake --build template/build --config Release
        $lua = "$PWD\build\Release\lua.exe"
        foreach ($mod in 'template-lua', 'examples/garage') {
            Push-Location $mod
            try { Run $lua tools/test.lua } finally { Pop-Location }
        }
        # Garage goes on the release page too, as the zip install.bat -Mod takes (its tests ran just above).
        & examples/garage/tools/package.ps1 -Lua $lua -SkipTests
        $garageZip = (Get-ChildItem examples/garage/dist/*.zip | Sort-Object LastWriteTime | Select-Object -Last 1).FullName
        Write-Sha256 $garageZip

        if (Test-Path stage) { Remove-Item stage -Recurse -Force }
        Run cmake --install build --config Release --prefix stage
        # The loader ships in a zip of its own, for the layers that need it: never in the main one.
        if (Get-ChildItem stage -Recurse -Filter xinput1_4.dll) { throw "stage\ holds an xinput1_4.dll: it must not be in $zip" }
        # vicerpf.exe and its loader go in vicerpf\, beside install.ps1, which copies them to %LOCALAPPDATA%\ViceHook\vicerpf
        # for rpfModInstall and uses them for a package's data\. They are the releases installer/install.ps1 pins (one
        # place for the versions and SHA-256), downloaded and checked here: a mismatch stops the release.
        $installer = Get-Content installer/install.ps1 -Raw
        function Get-Pin([string]$name) {
            if ($installer -notmatch "\`$$name = @\{ Version = '([\d.]+)'; Sha256 = '([0-9a-f]{64})' \}") { throw "installer/install.ps1 has no `$$name line" }
            @{ Version = $Matches[1]; Sha256 = $Matches[2] }
        }
        function Get-Url([string]$name) {
            if ($installer -notmatch "\[string\]\`$$name = '(https://github\.com/0x000NULL/[^']+)'") { throw "installer/install.ps1 has no -$name default" }
            $Matches[1]
        }
        $rpf = Get-Pin 'vicerpfPin'; $ldr = Get-Pin 'loaderPin'
        $tmp = Join-Path ([IO.Path]::GetTempPath()) "vicehook-release-vicerpf-$PID"
        if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
        New-Item -ItemType Directory -Path $tmp | Out-Null
        try {
            Invoke-WebRequest -Uri (Get-Url 'VicerpfUrl') -OutFile "$tmp\vicerpf.zip" -UseBasicParsing
            Invoke-WebRequest -Uri (Get-Url 'VicerpfLoaderUrl') -OutFile "$tmp\vicerpf_mods.dll" -UseBasicParsing
            foreach ($p in @(@{ File = "$tmp\vicerpf.zip"; Pin = $rpf }, @{ File = "$tmp\vicerpf_mods.dll"; Pin = $ldr })) {
                $h = (Get-FileHash $p.File -Algorithm SHA256).Hash.ToLower()
                if ($h -ne $p.Pin.Sha256) { throw "$(Split-Path $p.File -Leaf) is $h, not the pinned $($p.Pin.Sha256)" }
            }
            Expand-Archive "$tmp\vicerpf.zip" "$tmp\x"
            $exe = Get-ChildItem "$tmp\x" -Recurse -Filter vicerpf.exe | Select-Object -First 1
            New-Item -ItemType Directory -Path stage\vicerpf | Out-Null
            foreach ($f in 'vicerpf.exe', 'LICENSE', 'README.md', 'THIRD_PARTY_NOTICES.md') { Copy-Item (Join-Path $exe.DirectoryName $f) stage\vicerpf }
            Copy-Item "$tmp\vicerpf_mods.dll" stage\vicerpf
            Write-Host "stage\vicerpf: vicerpf $($rpf.Version) and vicerpf_mods.dll $($ldr.Version) (SHA-256 checked)"
        } finally { Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue }
        # bin's two files, on the release page before the shared footer, so a ViceHook.dll shipped with another mod
        # can be checked, not only the zip. Builds differ byte for byte: only the release workflow's are shipped.
        $binHash = [ordered]@{}
        foreach ($f in 'ViceHook.dll', 'ViceMenu.asi') { $binHash[$f] = (Get-FileHash "stage\bin\$f" -Algorithm SHA256).Hash.ToLower() }
        # The zip's installer knows its own two files as official, as installer/install.ps1 will once -Finish adds them.
        & tools/add-official.ps1 stage/install.ps1 $Version $binHash['ViceHook.dll'] $binHash['ViceMenu.asi']
        Compress-Archive -Path stage\* -DestinationPath $zip -Force
        Write-Sha256 $zip
        # What a launcher needs (docs/LAUNCHERS.md), written from the zip, then checked against it
        Run python tools/bundle.py write $Version $zip vicehook-bundle.json
        Run python tools/bundle.py check vicehook-bundle.json $zip
        Write-Sha256 vicehook-bundle.json
        $files = "**Files** (SHA-256), to check a ViceHook.dll that another mod ships:"
        foreach ($f in $binHash.Keys) { $files += "`n- bin/${f}: ``$($binHash[$f])``" }
        Write-Host "This build's lines on the release page:`n$files"

        # Not named windows-x64: the site's fetch-release.sh labels files by that word, and the main zip has it.
        $loaderFiles = 'build\loader\Release\xinput1_4.dll', 'loader\LOADER.md'
        $loaderHave = @($loaderFiles | Where-Object { Test-Path $_ })
        if (-not $loaderHave) {
            Write-Host "No loader zip: $($loaderFiles -join ' and ') don't exist"
        } elseif ($loaderHave.Count -lt $loaderFiles.Count) {
            throw "the loader zip needs $($loaderFiles -join ' and '); only $loaderHave exists"
        } else {
            $loaderZip = "ViceHook-loader-$Version-x64.zip"
            # The proxy loaders under other names go in other-names\: a player takes one, not all five
            $stage = 'build\loader-stage'
            if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
            New-Item -ItemType Directory -Force "$stage\other-names" | Out-Null
            Copy-Item $loaderFiles $stage
            Copy-Item (Get-ChildItem build\loader\Release\*.dll | Where-Object Name -ne 'xinput1_4.dll').FullName "$stage\other-names"
            # Kelvaroq's adapter (loader\kelvaroq.cpp): Kelvaroq takes a script hook, not a proxy DLL (loader\LOADER.md)
            if (-not (Test-Path build\Release\ViceHookKelvaroq.dll)) { throw 'the loader zip needs build\Release\ViceHookKelvaroq.dll' }
            New-Item -ItemType Directory -Force "$stage\kelvaroq" | Out-Null
            Copy-Item build\Release\ViceHookKelvaroq.dll "$stage\kelvaroq"
            Compress-Archive -Path "$stage\*" -DestinationPath $loaderZip -Force
            Write-Sha256 $loaderZip
        }

        # The conformance plugin, for other builds of ViceHook to run: also not windows-x64, for the same reason.
        $confZip = "ViceHook-conformance-$Version-x64.zip"
        Compress-Archive -Path build\Release\ViceHookConformance.asi, sdk\conformance\README.md -DestinationPath $confZip -Force
        Write-Sha256 $confZip

        # C# scripts: ViceHook.NET.asi and its managed half (dotnet\), for players with the .NET 8 runtime. A zip of its
        # own, as the installer copies only bin's top-level files and most players have no .NET 8.
        $netZip = "ViceHook-dotnet-$Version-x64.zip"
        $stage = 'build\dotnet-stage'
        if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
        New-Item -ItemType Directory -Force "$stage\dotnet\scripts", "$stage\examples" | Out-Null
        Copy-Item build\Release\ViceHook.NET.asi, docs\csharp.md $stage
        Copy-Item build\Release\dotnet\* "$stage\dotnet" -Exclude *.pdb
        Copy-Item examples\csharp\*.cs "$stage\examples"
        Compress-Archive -Path "$stage\*" -DestinationPath $netZip -Force
        Write-Sha256 $netZip

        # The VS Code extension (vscode/), for "Extensions: Install from VSIX...": its natives current, its tests, then packed
        $vsix = "vicehook-$Version.vsix"
        Run python tools/vscodenatives.py check
        Run node vscode/test/test.js
        Run python tools/vsix.py $vsix $Version
        Write-Sha256 $vsix

        # Every release page ends with the same links, kept once in footer.md: change them there, not in each
        # release's notes. The release workflow posts this page.
        if (Test-Path $notes) {
            [IO.File]::WriteAllText("$PWD\build\release-page.md", (Get-Content $notes -Raw).TrimEnd() + "`n`n$files`n`n---`n`n" + (Get-Content docs/release-notes/footer.md -Raw))
            Write-Host "The release page: build\release-page.md"
        }
    } finally {
        # Directly, not through Run, and a failure only warns: an error above stays the one reported
        Write-Host '> cmake -S . -B build -DVICEHOOK_RELEASE=OFF'
        try { cmake -S . -B build -DVICEHOOK_RELEASE=OFF; $failed = $LASTEXITCODE } catch { $failed = $_ }
        if ($failed) { Write-Warning "cmake -S . -B build -DVICEHOOK_RELEASE=OFF failed ($failed): run it before the next dev build" }
    }
}

$recover = @"
Nothing is public yet. A failure that may pass on a second try (the runner, the network, lua.org): gh run rerun <id>
--failed. A fault in the code or the workflow: delete the tag (git push origin :refs/tags/v$Version; git tag -d
v$Version), fix it on main, and run -Publish again.
"@

if ($Publish) {
    # Checked before any tag is made or pushed: the tag goes on main as origin has it, with build.yml green there.
    if ((git rev-parse --abbrev-ref HEAD) -ne 'main') { throw "check out main: a release is tagged on main" }
    Run git fetch origin main
    $sha = git rev-parse HEAD
    if ($sha -ne (git rev-parse origin/main)) { throw "HEAD is not origin/main: push main, or pull it, and wait for build.yml" }
    $ci = Run gh run list --workflow build.yml --commit $sha --limit 1 --json 'status,conclusion' | ConvertFrom-Json | Select-Object -First 1
    if (-not $ci) { throw "build.yml has no run on ${sha}: wait for it to start and pass" }
    if ($ci.status -ne 'completed') { throw "build.yml is still running on ${sha}: wait for it to pass" }
    if ($ci.conclusion -ne 'success') { throw "build.yml ended in $($ci.conclusion) on ${sha}: fix main first" }
    # On origin already only if an earlier -Publish of this same commit stopped while waiting
    $remote = (Run git ls-remote --tags origin "refs/tags/v$Version" "refs/tags/v$Version^{}" | Select-Object -Last 1) -replace '\s.*'
    if ($remote -and $remote -ne $sha) { throw "origin has v$Version on $remote, not on HEAD ($sha)" }
    if (git tag -l "v$Version") {
        $local = git rev-parse "refs/tags/v$Version^{commit}"
        if ($local -ne $sha) { throw "the tag v$Version here is on $local, not on HEAD (${sha}): delete it (git tag -d v$Version)" }
    } else {
        Run git tag -a "v$Version" -m "ViceHook $Version"
    }
    # A new push starts a new run: not one of an earlier tag of this name
    $since = if ($remote) { [datetimeoffset]::MinValue } else { [datetimeoffset]::UtcNow.AddMinutes(-2) }
    Run git push origin "refs/tags/v$Version"  # a branch of the same name made a bare "v0.6.1" ambiguous
    Write-Host "Waiting for the release workflow on v$Version ($sha)"
    for ($i = 0; ; $i++) {
        $run = Run gh run list --workflow release.yml -e push -c $sha --json 'databaseId,headBranch,createdAt' | ConvertFrom-Json |
            Where-Object { $_.headBranch -eq "v$Version" -and [datetimeoffset]$_.createdAt -ge $since } | Select-Object -First 1
        if ($run) { break }
        if ($i -ge 30) { throw "no release workflow run for v$Version after 5 minutes: see https://github.com/0x000NULL/vicehook/actions" }
        Start-Sleep 10
    }
    gh run watch $run.databaseId --exit-status
    if ($LASTEXITCODE) { throw "the release workflow failed: gh run view $($run.databaseId) --log-failed`n$recover" }

    # A new folder of what the draft holds: these exact files are what -Finish publishes.
    if (Test-Path $draft) { Remove-Item $draft -Recurse -Force }
    Run gh release download "v$Version" -D $draft
    if (-not (Test-Path "$draft\$zip")) { throw "the draft has no $zip" }
    if (-not (Test-Path "$draft\vicehook-$Version.vsix")) { throw "the draft has no vicehook-$Version.vsix" }
    foreach ($z in Get-ChildItem "$draft\*.zip", "$draft\*.vsix") {
        Run gh attestation verify $z.FullName -R 0x000NULL/vicehook
        if (-not (Test-Path "$($z.FullName).sha256")) { throw "the draft has no $($z.Name).sha256" }
        $want = (Get-Content "$($z.FullName).sha256" -Raw).Split(' ')[0]
        if ((Get-FileHash $z.FullName -Algorithm SHA256).Hash.ToLower() -ne $want) { throw "$($z.Name) does not match its .sha256" }
        Write-Host "$($z.Name): attested, matches its .sha256"
    }
    # The launchers' bundle: attested, and it matches the zip the draft holds
    if (-not (Test-Path "$draft\vicehook-bundle.json")) { throw "the draft has no vicehook-bundle.json" }
    Run gh attestation verify "$draft\vicehook-bundle.json" -R 0x000NULL/vicehook
    Run python tools/bundle.py check "$draft\vicehook-bundle.json" "$draft\$zip"
    Write-Host "`n$((Resolve-Path $draft).Path)`ntest these files in the game, then run: tools/release.ps1 $Version -Finish"
    return
}

if ($Finish) {
    if ((git rev-parse --abbrev-ref HEAD) -ne 'main') { throw "check out main: -Finish commits bin's two SHA-256 there" }
    # -Finish commits here and in the template repos as this clone's user: the one who made the tagged commit, not a
    # global address a fresh clone falls back to
    if ((git config user.email) -ne (git log -1 --format=%ae "v$Version")) {
        throw "git config user.email here is not the tagged commit's author ($(git log -1 --format=%ae "v$Version")): set it in this clone first"
    }
    if (-not (Test-Path "$draft\$zip")) { throw "no $draft\${zip}: run tools/release.ps1 $Version -Publish first" }
    # Only what was tested goes out: a re-run of the workflow puts new bytes in the draft.
    $id = Run gh release view "v$Version" --json databaseId -q .databaseId
    $assets = Run gh api "repos/0x000NULL/vicehook/releases/$id/assets" | ConvertFrom-Json
    $tested = Get-ChildItem $draft -File
    if ((($assets.name | Sort-Object) -join ', ') -ne (($tested.Name | Sort-Object) -join ', ')) {
        throw "the draft's files are not the ones in ${draft}: run -Publish again and test those"
    }
    $got = @{}
    foreach ($a in $assets) { $got[$a.name] = $a.digest }
    if ($assets | Where-Object { -not $_.digest }) {
        # The API gave no digest for a file: hash a new download of the draft instead
        $check = Join-Path ([IO.Path]::GetTempPath()) "vicehook-draft-v$Version"
        if (Test-Path $check) { Remove-Item $check -Recurse -Force }
        try {
            Run gh release download "v$Version" -D $check
            foreach ($f in Get-ChildItem $check -File) { $got[$f.Name] = "sha256:$((Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLower())" }
        } finally { if (Test-Path $check) { Remove-Item $check -Recurse -Force } }
    }
    foreach ($f in $tested) {
        if ("sha256:$((Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLower())" -ne $got[$f.Name]) {
            throw "the draft's $($f.Name) is not the one in ${draft}: run -Publish again and test that"
        }
    }
    $prev = Run gh release list --exclude-drafts --limit 100 --json tagName -q '.[].tagName' | Where-Object { $_ -ne "v$Version" } | Select-Object -First 1
    Run gh release edit "v$Version" --draft=false

    # The release before points to the latest, in the words every older page starts with.
    $older = '**Older release.** The latest ViceHook is at https://github.com/0x000NULL/vicehook/releases/latest.'
    $encoding = [Console]::OutputEncoding
    [Console]::OutputEncoding = New-Object Text.UTF8Encoding $false  # gh writes UTF-8; read in the code page, the page's non-ASCII text would come back changed
    try { $body = [string](Run gh api "repos/0x000NULL/vicehook/releases/tags/$prev" | ConvertFrom-Json).body } finally { [Console]::OutputEncoding = $encoding }
    if (-not $body.StartsWith('**Older release.**')) {
        $pageNotes = Join-Path ([IO.Path]::GetTempPath()) "vicehook-notes-$prev.md"
        [IO.File]::WriteAllText($pageNotes, "$older`n`n$body")
        Run gh release edit $prev --notes-file $pageNotes
        Remove-Item $pageNotes
    }

    # The installer on main knows this release's files as official, for the next release's installer and its check.
    $binHash = Get-BinHash "$draft\$zip"
    & tools/add-official.ps1 installer/install.ps1 $Version $binHash['ViceHook.dll'] $binHash['ViceMenu.asi']
    git diff --quiet installer/install.ps1
    if ($LASTEXITCODE) { Run git commit -q -m "Installer: $Version's files are official builds" installer/install.ps1 }
    Run git push origin HEAD:main

    # Each template goes to its own GitHub template repo as one commit per release. ViceHook keeps the originals:
    # change them here, never in those repos.
    $email = git config user.email
    function Publish-Template([string]$dir, [string]$repo, [string]$about) {
        $full = "0x000NULL/$repo"
        gh repo view $full --json name *> $null
        if ($LASTEXITCODE) {
            Run gh repo create $full --public --description $about
            Run gh api -X PATCH "repos/$full" -F is_template=true
        }
        $tmp = Join-Path ([IO.Path]::GetTempPath()) "vicehook-$repo"
        if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }
        Run git clone "https://github.com/$full.git" $tmp
        git -C $tmp rev-parse -q --verify refs/remotes/origin/main *> $null
        if (-not $LASTEXITCODE) { Run git -C $tmp checkout -q -B main origin/main }  # whatever the default branch is
        Get-ChildItem $tmp -Force | Where-Object Name -ne '.git' | Remove-Item -Recurse -Force
        Run git archive -o "$tmp.tar" "HEAD:$dir"  # tracked files only: no build/ or dist/
        # Windows' own tar: from a Git Bash prompt, PATH finds GNU tar first, which takes C: for a host name.
        Run "$env:SystemRoot\System32\tar.exe" -xf "$tmp.tar" -C $tmp
        Remove-Item "$tmp.tar"
        Run git -C $tmp add -A
        git -C $tmp diff --cached --quiet
        if ($LASTEXITCODE) {
            Run git -C $tmp -c "user.email=$email" commit -q -m "From ViceHook $Version"
            Run git -C $tmp push origin HEAD:main
        }
        Remove-Item $tmp -Recurse -Force
    }
    Publish-Template template vicehook-plugin-template 'Start a C++ plugin (.asi) for ViceHook, the GTA VI script hook: builds as it is, with a one-item menu.'
    Publish-Template template-lua vicehook-lua-template 'Start a Lua mod for ViceMenu (ViceHook 0.9.0 or newer, GTA VI), with offline tests against a stand-in game.'
    Publish-Template template-rust vicehook-rust-template 'Start a Rust plugin (.asi) for ViceHook, the GTA VI script hook: builds as it is, F7 puts a car in front of you.'
}

Write-Host @"

Site mirror (projects.ethanaldrich.net, from that repo; see its README). Only vicehook/ and the root pages go up, with
no feedgen and no minisign: the signed Fruit Basket feeds stay as they are.
  PYTHON=python ./fetch-release.sh vicehook 0x000NULL/vicehook v$Version
  edit site/vicehook/CHANGELOG.txt (the new line's summary) and site/vicehook/README (status, download)
  copy build\natives.html (any build of this commit makes it) to site/vicehook/natives.html, and update the "Latest"
  line in site/DESCRIPTIONS and the vicehook line in site/README
  python indexgen.py site https://projects.ethanaldrich.net ; python -m pytest -q tests ; commit and push
  tar -C site -cf - vicehook README README.html DESCRIPTIONS index.html sitemap.xml robots.txt llms.txt, to the
  deploy target in that repo's README
  PYTHON=python ./indexnow.sh, then compare the live sha256 of the new zip and of each edited page
"@
