# What a new game build changed for ViceHook, as one markdown report, and the files made from the game regenerated for it.
#
#   pwsh tools/newbuild.ps1 <game folder>                       the report only: build\newbuild-<stamp>\report.md
#   pwsh tools/newbuild.ps1 <game folder> -Regenerate           also the native table and the files made from it
#   pwsh tools/newbuild.ps1 <game folder> -Regenerate -VehParts <vehparts.json> [-LookNames <looknames.tsv>]
#                                                               also vicerpf's names and index, the spawn lists and
#                                                               the performance parts
#
# The report: selftest.exe --report (build stamp, natives against build 1.0.2.1, the engine patterns, the fixed offsets,
# anti-cheat files), vicerpf verify and vicerpf names stats. -Regenerate writes data\natives-<stamp>.json
# (tools/restamp.py), then sdk/inc/natives.h, src/native_table.inc and the Lua lists from it, and the natives page into
# build\. Nothing is committed: git status at the end of the report lists what changed. docs/NEW-BUILD.md says what to
# do with it. Run on build 1.0.2.1 it changes nothing, which is its test.
#
# Needs: a Release build (selftest.exe), Python, and vicerpf (on PATH, or -Vicerpf).
param([Parameter(Mandatory)][string]$Game, [switch]$Regenerate, [string]$VehParts, [string]$LookNames, [string]$Vicerpf,
      [string]$Out)
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path $PSScriptRoot)

$exe = Join-Path $Game 'game_scarlett_master.exe'
if (-not (Test-Path $exe)) { throw "no game_scarlett_master.exe in $Game" }
$selftest = 'build\Release\selftest.exe'
if (-not (Test-Path $selftest)) { throw "no ${selftest}: build ViceHook first (docs/BUILDING.md)" }
if (-not $Vicerpf) { $Vicerpf = (Get-Command vicerpf -ErrorAction SilentlyContinue).Source }
if (-not $Out) { $Out = 'build\newbuild-{0:yyyyMMdd-HHmmss}' -f (Get-Date) }
New-Item -ItemType Directory -Force $Out | Out-Null
$md = [System.Collections.Generic.List[string]]::new()

# One step: its command, its exit code and its output (the first LINES lines) in the report, the whole output in Out.
function Step([string]$title, [string]$file, [int]$lines, [scriptblock]$run) {
    Write-Host "> $title"
    $text = & $run 2>&1 | Out-String
    $code = $LASTEXITCODE
    Set-Content (Join-Path $Out $file) $text -Encoding utf8
    $md.Add("## $title`n")
    $md.Add("Exit code $code. All of it: ``$file``.`n")
    $all = $text -split "`r?`n"
    $md.Add('```')
    $md.AddRange([string[]]($all | Select-Object -First $lines))
    if ($all.Count -gt $lines) { $md.Add("... ($($all.Count - $lines) more lines)") }
    $md.Add("```````n")
    return $text
}

$version = if (Test-Path "$Game\appxmanifest.xml") {
    ([xml](Get-Content "$Game\appxmanifest.xml" -Raw)).Package.Identity.Version
} else { 'unknown (no appxmanifest.xml)' }
$md.Add("# New build report`n")
$md.Add("Game folder: ``$Game``  ")
$md.Add("Version (appxmanifest.xml): $version  ")
$md.Add("ViceHook: $(git describe --always --dirty), $(Get-Date -Format 'yyyy-MM-dd HH:mm')`n")

$report = Step 'selftest --report' 'report.txt' 400 { & $selftest --report $exe data\natives-1794606036.json "$Out\ids.tsv" }
$build = if ($report -match 'build stamp: (\d+)') { [uint32]$Matches[1] } else { 0 }
if ($Vicerpf) {
    Step 'vicerpf verify' 'verify.txt' 40 { & $Vicerpf verify $Game } | Out-Null
    Step 'vicerpf names stats' 'names-stats.txt' 40 { & $Vicerpf names stats $Game } | Out-Null
} else {
    $md.Add("vicerpf not found (PATH or -Vicerpf): no archive checks.`n")
}

if ($Regenerate) {
    if (-not $build) { throw "no build stamp in the report: not regenerating" }
    $table = "data\natives-$build.json"
    Step 'restamp the native table' 'restamp.txt' 10 { python tools/restamp.py data\natives-1794606036.json "$Out\ids.tsv" $build $version $table } | Out-Null
    $env:VICEHOOK_NATIVES = (Resolve-Path $table).Path
    try {
        Step 'natives.h and the native table' 'gen-natives.txt' 20 { python tools/gen_natives.py } | Out-Null
        Step 'Lua native lists' 'lua-natives.txt' 20 { python tools/luanatives.py } | Out-Null
        Step 'natives page' 'natives-page.txt' 10 { python tools/nativedb_page.py "$Out\natives.html" } | Out-Null
    } finally { Remove-Item Env:VICEHOOK_NATIVES }
    if ($VehParts) {
        if (-not $Vicerpf) { throw "-VehParts needs vicerpf: the spawn lists come from its names and index" }
        Step 'vicerpf names build' 'names-build.txt' 20 { & $Vicerpf names build $Game } | Out-Null
        Step 'vicerpf index' 'index.txt' 20 { & $Vicerpf index $Game } | Out-Null
        $data = Join-Path $env:LOCALAPPDATA 'vicerpf'
        $index = Get-ChildItem "$data\index\*.tsv" | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        $spawn = @($index.FullName, "$data\names.txt", $VehParts) + @($LookNames | Where-Object { $_ })
        Step 'spawn lists' 'spawnlist.txt' 10 { python tools/spawnlist.py @spawn } | Out-Null
        Step 'performance parts' 'perflist.txt' 10 { python tools/perflist.py $VehParts } | Out-Null
    }
}

$md.Add("## What changed in the repo`n")
$changed = @(git diff --name-only) + @(git ls-files --others --exclude-standard | ForEach-Object { "$_ (new)" })  # not status: it lists files only rewritten with other line ends
$md.Add('```')
$md.AddRange([string[]]$(if ($changed) { $changed } else { 'nothing' }))
$md.Add("```````n")
$md.Add('Next: docs/NEW-BUILD.md, from "Read the report".')
Set-Content "$Out\report.md" ($md -join "`n") -Encoding utf8
Write-Host "`n$((Resolve-Path "$Out\report.md").Path)"
