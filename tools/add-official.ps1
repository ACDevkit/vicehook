# Writes a release's two SHA-256 (bin\ViceHook.dll, bin\ViceMenu.asi) into an install.ps1's table of official files,
# so that installer replaces them as an older official build. tools/release.ps1 runs it on the staged copy (the zip's
# installer knows its own files) and, with -Finish, on installer/install.ps1. A second run changes nothing.
#   pwsh tools/add-official.ps1 <install.ps1> <version> <ViceHook.dll sha256> <ViceMenu.asi sha256>
# Runs under Windows PowerShell 5.1 too (tests/installtest.ps1).
param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$Dll, [Parameter(Mandatory)][string]$Asi)
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "the version is X.Y.Z, such as 0.6.0" }
$Path = (Resolve-Path -LiteralPath $Path).Path
$text = [IO.File]::ReadAllText($Path)
$nl = if ($text.Contains("`r`n")) { "`r`n" } else { "`n" }  # the file's own line ends: the zip ships it as it is
$start = $text.IndexOf('$official = @{')
$end = if ($start -ge 0) { $text.IndexOf("$nl}", $start) } else { -1 }
if ($end -lt 0) { throw "${Path}: no `$official = @{ ... } table" }
$table = $text.Substring($start, $end - $start)
$add = ''
$hashes = [ordered]@{ 'ViceHook.dll' = $Dll; 'ViceMenu.asi' = $Asi }
foreach ($f in $hashes.GetEnumerator()) {
    if ($f.Value -notmatch '^[0-9a-fA-F]{64}$') { throw "$($f.Key): '$($f.Value)' is not a SHA-256" }
    $line = "'$($f.Value.ToLower())' = '$($f.Key) $Version'"
    if ($table.Contains($line)) { continue }
    # One build per version: another hash under this name means the release was built again, and only one is official
    if ($table.Contains("= '$($f.Key) $Version'")) { throw "${Path} has another $($f.Key) ${Version}: only one build is official" }
    $add += "$nl    $line"
}
if (-not $add) { Write-Host "$Path already knows $Version"; return }
$text = $text.Insert($end, $add)  # last in the table, after the release before
[IO.File]::WriteAllText($Path, $text, (New-Object Text.UTF8Encoding $false))  # ASCII: 5.1 reads it in the ANSI code page
$errors = $null
[Management.Automation.Language.Parser]::ParseFile($Path, [ref]$null, [ref]$errors) | Out-Null
if ($errors) { throw "${Path} no longer parses: $($errors[0])" }
Write-Host "$Path knows $Version now"
