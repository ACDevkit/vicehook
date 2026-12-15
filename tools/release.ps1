# Builds, tests and packs a ViceHook release; with -Publish also tags, pushes and makes the GitHub release.
#
#   pwsh tools/release.ps1 0.6.0             build, test, stage\ and ViceHook-0.6.0-windows-x64.zip (+ .sha256)
#   pwsh tools/release.ps1 0.6.0 -Publish    then tag v0.6.0, push, and gh release create with
#                                            docs/release-notes/0.6.0.md, the SHA-256 of bin\'s two files and
#                                            footer.md as the notes, and push template/ and template-lua/ to their
#                                            template repos (made on first use)
#
# Needs: Visual Studio 2022 (C++), CMake, Python, git, and gh signed in for -Publish. The site mirror is not done
# here: the steps for projects.ethanaldrich.net are printed at the end, and after -Publish the two lines that add
# this release to installer/install.ps1's table.
param([Parameter(Mandatory)][string]$Version, [switch]$Publish)
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)

function Run([string]$what) {
    Write-Host "> $what $args"
    & $what @args
    if ($LASTEXITCODE) { throw "$what failed ($LASTEXITCODE)" }
}

if ($Version -notmatch '^(\d+)\.(\d+)\.(\d+)$') { throw "the version is X.Y.Z, such as 0.6.0" }
$hex = '0x{0:X2}{1:X2}{2:X2}' -f [int]$Matches[1], [int]$Matches[2], [int]$Matches[3]
if (-not (Select-String -Path src/core.cpp -SimpleMatch -Quiet "kHookVersion = $hex;")) {
    throw "src/core.cpp: kHookVersion is not $hex ($Version)"
}
if (git status --porcelain --untracked-files=no) { throw "commit or stash the changes first: a release is built from a commit" }
$notes = "docs/release-notes/$Version.md"
if ($Publish -and -not (Test-Path $notes)) { throw "write $notes first (the GitHub release text)" }

# installer/install.ps1 tells an older official ViceHook from another project's build by SHA-256, so it must know both
# files of every release before this one. Release zips are gitignored: only those on this PC are checked. This
# version's own zip (a dry run leaves one) goes in once it is published, from the lines -Publish prints at the end.
foreach ($z in Get-ChildItem ViceHook-*.zip | Where-Object Name -notlike "ViceHook-$Version-*") {
    $archive = [IO.Compression.ZipFile]::OpenRead($z.FullName)
    try {
        foreach ($f in 'ViceHook.dll', 'ViceMenu.asi') {
            $h = (Get-FileHash -InputStream $archive.GetEntry("bin/$f").Open() -Algorithm SHA256).Hash.ToLower()
            if (-not (Select-String -Path installer/install.ps1 -SimpleMatch -Quiet "'$h' = '$f ")) {
                throw "installer/install.ps1 lacks $($z.Name) $f ${h}: add it"
            }
        }
    } finally { $archive.Dispose() }
}

# -DVICEHOOK_RELEASE=ON defines VH_RELEASE: this build calls itself a release. The Visual Studio projects keep the
# define until the next configure, so the finally configures again with it OFF: later dev builds must not claim to be
# releases.
try {
    Run cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DVICEHOOK_RELEASE=ON
    Run cmake --build build --config Release
    Run build\Release\selftest.exe
    Run build\Release\settingstest.exe
    Run build\Release\luatest.exe
    Run build\Release\reloadtest.exe build\Release\testplugin.asi
    Run build\Release\overlaytest.exe assets\social-preview.png build\overlaytest.png
    Run build\Release\dirtytest.exe
    Run build\Release\oldhost.exe
    Run powershell -NoProfile -ExecutionPolicy Bypass -File tests\installtest.ps1 build\Release
    Run python tools/langcheck.py

    # The two templates, which -Publish also pushes to their own repos: they build and pass their tests, and the
    # ViceHook files they carry copies of are current.
    function Same([string]$original, [string]$copy) {
        if ((git hash-object $original) -ne (git hash-object $copy)) { throw "${copy} is not the same as ${original}: copy it in" }
    }
    foreach ($h in Get-ChildItem sdk/inc/*.h) { Same $h.FullName "template/SDK/inc/$($h.Name)" }
    Same tools/natives.lua template-lua/tools/natives.lua
    Same tools/natives.lua examples/garage/tools/natives.lua
    Same template-lua/tools/fake-game.lua examples/garage/tools/fake-game.lua
    Same data/LICENSE-nativedb template/SDK/LICENSE-nativedb
    if (-not (Select-String -Path template/NOTICE.md -SimpleMatch -Quiet "ViceHook $Version release")) {
        throw "template/NOTICE.md does not name the ViceHook $Version release: change it with the SDK copy"
    }
    $lib = [IO.File]::ReadAllText("$PWD\template\SDK\lib\ViceHook.lib", [Text.Encoding]::Latin1)
    $exports = Select-String -Path sdk/inc/main.h -Pattern '^VH_API\s.*?(\w+)\(' | ForEach-Object { $_.Matches[0].Groups[1].Value }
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

    if (Test-Path stage) { Remove-Item stage -Recurse -Force }
    Run cmake --install build --config Release --prefix stage
    $zip = "ViceHook-$Version-windows-x64.zip"
    Compress-Archive -Path stage\* -DestinationPath $zip -Force
    $hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
    [IO.File]::WriteAllText("$PWD\$zip.sha256", "$hash *$zip`n")
    Write-Host "$zip  sha256 $hash"
    # bin's two files too, on the release page before the shared footer, so a ViceHook.dll shipped with another mod
    # can be checked, not only the zip. Printed in every run: a dry run shows the lines -Publish would put there, as
    # long as nothing is rebuilt in between. -Publish also prints them for installer/install.ps1.
    $binHash = [ordered]@{}
    foreach ($f in 'ViceHook.dll', 'ViceMenu.asi') { $binHash[$f] = (Get-FileHash "stage\bin\$f" -Algorithm SHA256).Hash.ToLower() }
    $files = "**Files** (SHA-256), to check a ViceHook.dll that another mod ships:"
    foreach ($f in $binHash.Keys) { $files += "`n- bin/${f}: ``$($binHash[$f])``" }
    Write-Host "This build's lines on the release page:`n$files"
} finally {
    # Directly, not through Run, and a failure only warns: an error above stays the one reported
    Write-Host '> cmake -S . -B build -DVICEHOOK_RELEASE=OFF'
    try { cmake -S . -B build -DVICEHOOK_RELEASE=OFF; $failed = $LASTEXITCODE } catch { $failed = $_ }
    if ($failed) { Write-Warning "cmake -S . -B build -DVICEHOOK_RELEASE=OFF failed ($failed): run it before the next dev build" }
}

if ($Publish) {
    Run git tag -a "v$Version" -m "ViceHook $Version"
    Run git push origin HEAD
    Run git push origin "refs/tags/v$Version"  # a branch of the same name made a bare "v0.6.1" ambiguous
    # Every release page ends with the same links, kept once in footer.md: change them there, not in each release's notes.
    # Before them, bin's two SHA-256 ($files, above).
    $pageNotes = Join-Path ([IO.Path]::GetTempPath()) "vicehook-notes-$Version.md"
    [IO.File]::WriteAllText($pageNotes, (Get-Content $notes -Raw).TrimEnd() + "`n`n$files`n`n---`n`n" + (Get-Content docs/release-notes/footer.md -Raw))
    Run gh release create "v$Version" $zip "$zip.sha256" $garageZip --title "ViceHook $Version" --notes-file $pageNotes
    Remove-Item $pageNotes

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
}

Write-Host @"

Site mirror (projects.ethanaldrich.net, from that repo; see its README). Only vicehook/ and the root pages go up, with
no feedgen and no minisign: the signed Fruit Basket feeds stay as they are.
  PYTHON=python ./fetch-release.sh vicehook 0x000NULL/vicehook v$Version
  edit site/vicehook/CHANGELOG.txt (the new line's summary) and site/vicehook/README (status, download)
  copy build\natives.html to site/vicehook/natives.html, and update the "Latest" line in site/DESCRIPTIONS and the
  vicehook line in site/README
  python indexgen.py site https://projects.ethanaldrich.net ; python -m pytest -q tests ; commit and push
  tar -C site -cf - vicehook README README.html DESCRIPTIONS index.html sitemap.xml robots.txt llms.txt, to the
  deploy target in that repo's README
  PYTHON=python ./indexnow.sh, then compare the live sha256 of the new zip and of each edited page
"@
if ($Publish) {
    # For the next release's zip check. Only after -Publish: each build has its own hashes, and only the published belong.
    Write-Host "`nAdd to `$official in installer/install.ps1, for the next version:"
    foreach ($f in $binHash.Keys) { Write-Host "    '$($binHash[$f])' = '$f $Version'" }
}
