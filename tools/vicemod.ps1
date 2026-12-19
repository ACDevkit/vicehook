# Makes a mod package (docs/PACKAGE.md): one zip with vicemod.json on top and up to three folders.
#   powershell -ExecutionPolicy Bypass -File tools\vicemod.ps1 -Manifest vicemod.json [-Asi a.asi, b.asi]
#       [-Scripts <Lua mod folder>] [-Data <vicerpf mod folder, or loose files>] -Out <id>-<version>.zip
# -Scripts is a Lua mod's folder (main.lua and the rest): it goes to scripts/<id>/. -Data is a folder vicerpf mod init
# made (vicerpf-mod.json and the files it lists), or loose files in <mount>\<path> folders (common, platform, update,
# g): it goes to data/. The zip is checked as install.bat checks it.
param(
    [Parameter(Mandatory)][string]$Manifest,
    [string[]]$Asi = @(),
    [string]$Scripts,
    [string]$Data,
    [Parameter(Mandatory)][string]$Out
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem

$m = [IO.File]::ReadAllText((Resolve-Path -LiteralPath $Manifest).Path) | ConvertFrom-Json
if (-not ($m.id -match '^[A-Za-z0-9_-]{1,64}$') -or -not $m.name -or -not $m.version) {
    throw "$Manifest needs an id (letters, digits, - and _), a name and a version"
}
foreach ($a in $Asi) {
    $n = Split-Path $a -Leaf
    if ([IO.Path]::GetExtension($n) -notin '.asi', '.dll') { throw "$a is not an .asi or .dll" }
    if ($n -in 'ViceHook.dll', 'ViceMenu.asi', 'xinput1_4.dll', 'vicerpf_mods.dll') { throw "a package never carries $n" }
}
if ($Scripts -and -not (Test-Path -LiteralPath (Join-Path $Scripts 'main.lua'))) { throw "$Scripts has no main.lua" }
if ($Data -and -not (Test-Path -LiteralPath (Join-Path $Data 'vicerpf-mod.json')) -and @(Get-ChildItem -LiteralPath $Data -File).Count) {
    throw "$Data has no vicerpf-mod.json (vicerpf mod init writes it), and loose files go in <mount>\<path> folders, not at its top"
}
if (-not ($Asi -or $Scripts -or $Data)) { throw 'give at least one of -Asi, -Scripts and -Data' }

# Every file of FOLDER under PREFIX in the zip, with / between names as zips have them
function Add-Folder($zip, [string]$folder, [string]$prefix) {
    $root = (Resolve-Path -LiteralPath $folder).Path.TrimEnd('\')
    foreach ($f in Get-ChildItem -LiteralPath $root -Recurse -File) {
        $rel = $f.FullName.Substring($root.Length + 1).Replace('\', '/')
        [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $f.FullName, "$prefix$rel")
    }
}
$Out = [IO.Path]::GetFullPath($Out)
if (Test-Path -LiteralPath $Out) { Remove-Item -LiteralPath $Out }
$zip = [IO.Compression.ZipFile]::Open($Out, 'Create')
try {
    [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Resolve-Path -LiteralPath $Manifest).Path, 'vicemod.json')
    foreach ($a in $Asi) { [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, (Resolve-Path -LiteralPath $a).Path, "asi/$(Split-Path $a -Leaf)") }
    if ($Scripts) { Add-Folder $zip $Scripts "scripts/$($m.id)/" }
    if ($Data) { Add-Folder $zip $Data 'data/' }
} finally { $zip.Dispose() }
Write-Host "$Out`: $($m.name) $($m.version) ($($m.id))"
