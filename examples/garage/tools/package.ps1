# Makes dist\<id>-<version>.zip from mod\ (and README.md, CHANGELOG.md, LICENSE): every file under scripts/<id>/, the layout ViceHook's installer puts
# beside ViceMenu.asi (install.bat -Mod <zip>). id and version come from mod\manifest.ini. Runs the tests first when
# a lua (5.4) is on PATH or given with -Lua; -SkipTests skips them.
#   powershell -ExecutionPolicy Bypass -File tools\package.ps1 [-Lua path\to\lua.exe] [-SkipTests]
[CmdletBinding()]
param([string]$Lua = 'lua', [switch]$SkipTests)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $Lua -PathType Leaf) { $Lua = (Resolve-Path -LiteralPath $Lua).Path }  # a path given from another folder
$root = Split-Path $PSScriptRoot
$mod = Join-Path $root 'mod'
$manifest = @{}
foreach ($line in Get-Content -LiteralPath (Join-Path $mod 'manifest.ini')) {
    if ($line -match '^\s*([\w]+)\s*=\s*(.*?)\s*$') { $manifest[$Matches[1]] = $Matches[2] }
}
$id, $version = $manifest['id'], $manifest['version']
if ($id -notmatch '^[A-Za-z0-9_-]+$') { throw "manifest.ini: id must be letters, digits, - and _ (it is '$id')" }
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw "manifest.ini: version must be like 1.0.0 (it is '$version')" }
if (-not (Test-Path -LiteralPath (Join-Path $mod 'main.lua'))) { throw 'mod\main.lua is missing' }

if (-not $SkipTests) {
    if (Get-Command $Lua -ErrorAction SilentlyContinue) {
        Push-Location $root
        try { & $Lua tools/test.lua; if ($LASTEXITCODE) { throw 'the tests failed: no zip made' } } finally { Pop-Location }
    } else { Write-Host "No '$Lua' found: tests not run (give -Lua, or -SkipTests)"; exit 1 }
}

Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force -Path $dist | Out-Null
$zipPath = Join-Path $dist "$id-$version.zip"
if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath }
$zip = [IO.Compression.ZipFile]::Open($zipPath, 'Create')
try {
    $base = (Resolve-Path -LiteralPath $mod).Path.TrimEnd('\') + '\'
    foreach ($f in Get-ChildItem -LiteralPath $mod -Recurse -File | Sort-Object FullName) {
        if ($f.Extension -eq '.tmp') { continue }
        $name = "scripts/$id/" + $f.FullName.Substring($base.Length).Replace('\', '/')  # '/' in zips, always
        [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $f.FullName, $name, 'Optimal') | Out-Null
    }
    foreach ($doc in 'README.md', 'CHANGELOG.md', 'LICENSE') {  # beside the mod, for whoever opens its folder
        $f = Join-Path $root $doc
        if (Test-Path -LiteralPath $f) {
            [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $f, "scripts/$id/$doc", 'Optimal') | Out-Null
        }
    }
} finally { $zip.Dispose() }
Write-Host "Made $zipPath"
$check = [IO.Compression.ZipFile]::OpenRead($zipPath)
try { $check.Entries | ForEach-Object { Write-Host ("  {0,7}  {1}" -f $_.Length, $_.FullName) } } finally { $check.Dispose() }
