# The installer against made-up folder trees, never your own mods folders. installer/install.ps1 runs as a child
# Windows PowerShell 5.1, as install.bat starts it, and each check reads its exit code and a line it printed. The
# stand-ins for other projects' ViceHook.dll come from tests/fakehook.c, built in Release:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\installtest.ps1 build\Release
# Release zips stay out of git, so an older official build is a stand-in too, in a copy of install.ps1's table.
param([Parameter(Mandatory)][string]$Build)
$ErrorActionPreference = 'Stop'
$Build = (Resolve-Path -LiteralPath $Build).Path
$repo = Split-Path $PSScriptRoot
$t = Join-Path ([IO.Path]::GetTempPath()) "vh-installtest-$PID"  # a folder per run: two runs at once don't meet
if (Test-Path -LiteralPath $t) { Remove-Item -LiteralPath $t -Recurse -Force }
$bin = "$t\bin"
New-Item -ItemType Directory -Path $bin | Out-Null
Copy-Item -LiteralPath "$Build\ViceHook.dll", "$Build\ViceMenu.asi" -Destination $bin
$fork, $lean, $newer, $other, $vise = 'fork', 'lean', 'newer', 'other', 'vise' | ForEach-Object { "$Build\fakehook_$_.dll" }
$dummy = "$t\dummy.txt"
[IO.File]::WriteAllText($dummy, 'not a DLL')
$empty = "$t\empty.dll"
[IO.File]::WriteAllBytes($empty, [byte[]]@())
$loader = "$t\loader.dll"  # stands for ACDevkit's xinput1_4.dll, found by the name of its log
[IO.File]::WriteAllBytes($loader, [Text.Encoding]::Unicode.GetBytes('loaded into ViceHookLoader.log'))
$fails = 0
$trees = 0

# Not Get-FileHash, which Windows PowerShell can't find under PowerShell 7's module path
function Get-Hash([string]$path) {
    [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($path)))
}
function Put([string]$from, [string]$to) {
    New-Item -ItemType Directory -Force -Path (Split-Path $to) | Out-Null
    Copy-Item -LiteralPath $from -Destination $to -Force
}
# A new tree with a VIctory mods folder; $put: path in the tree -> the file to copy there
function New-Tree([hashtable]$put = @{}) {
    $script:trees++
    $r = "$t\$script:trees"
    New-Item -ItemType Directory -Force -Path "$r\LocalAppData\victory\mods" | Out-Null
    foreach ($k in $put.Keys) { Put $put[$k] "$r\$k" }
    $r
}
# Everything install.ps1 looks at is inside the tree. A folder that doesn't exist stands for none, not '': Windows
# PowerShell drops an empty argument to a program it starts, so the next option would take its place.
function Invoke-Install([string]$r, [string[]]$more = @(), [string]$ps1 = "$repo\installer\install.ps1", [string]$larpModsDir) {
    if (-not $larpModsDir) { $larpModsDir = "$r\none" }
    $script:out = @(& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $ps1 -From $bin `
        -SearchRoot "$r\Games" -LocalAppData "$r\LocalAppData" -AppData "$r\AppData" -DarnerHome "$r\none" `
        -LarpModsDir $larpModsDir @more)
    $script:code = $LASTEXITCODE
}
# The last run exited with $code and printed a line matching $pattern, and $also holds
function Assert-Run([string]$what, [int]$code, [string]$pattern, [bool]$also = $true) {
    $ok = $script:code -eq $code -and @($script:out -match $pattern).Count -and $also
    Write-Host "$(if ($ok) { 'pass' } else { 'FAIL' }) $what"
    if ($ok) { return }
    $script:fails++
    Write-Host "  exit $($script:code), wanted $code and a line matching: $pattern"
    $script:out | ForEach-Object { Write-Host "    $_" }
}

$mods = 'LocalAppData\victory\mods'
$vh = "$mods\ViceHook.dll"
$vm = "$mods\ViceMenu.asi"
$bak = 'LocalAppData\victory\ViceHook-backup'
$mine = Get-Hash "$bin\ViceHook.dll"

$r = New-Tree @{ $vh = "$bin\ViceHook.dll"; $vm = "$bin\ViceMenu.asi"; "$mods\ViceHook - Copy.dll" = $newer }
Invoke-Install $r
Assert-Run 'this version: already this version' 0 '^  ViceHook\.dll +already this version$'
Assert-Run 'this version: nothing changed' 0 '^Nothing changed: every folder already has this version\.$'
Assert-Run 'a second ViceHook in the folder is named' 0 '^  ViceHook - Copy\.dll +a second ViceHook'

# An older official build, known by its hash: a copy of install.ps1 whose table also calls the lean fork and the dummy
# the files of 0.3.2
$ps1 = "$t\install.ps1"
$table = "`$official = @{ '$((Get-Hash $lean).Replace('-', ''))' = 'ViceHook.dll 0.3.2'; '$((Get-Hash $dummy).Replace('-', ''))' = 'ViceMenu.asi 0.3.2'"
[IO.File]::WriteAllText($ps1, [IO.File]::ReadAllText("$repo\installer\install.ps1").Replace('$official = @{', $table))
$r = New-Tree @{ $vh = $lean; $vm = $dummy }
Invoke-Install $r @() $ps1
Assert-Run 'official: replaced, no backup' 0 '^  ViceHook\.dll +replaced \(was 0\.3\.2\)$' ((Get-Hash "$r\$vh") -eq $mine -and -not (Test-Path "$r\$bak"))
Assert-Run 'official: its ViceMenu.asi too' 0 '^  ViceMenu\.asi +replaced \(was 0\.3\.2\)$' ((Get-Hash "$r\$vm") -eq (Get-Hash "$bin\ViceMenu.asi"))

$r = New-Tree @{ $vh = $empty }
Invoke-Install $r
Assert-Run 'damaged: replaced, with a backup' 0 '^  ViceHook\.dll +replaced: it was damaged \(empty, or not a DLL\); backup: ' `
    ((Get-Hash "$r\$vh") -eq $mine -and (Get-Item "$r\$bak\ViceHook.dll").Length -eq 0)

$r = New-Tree @{ $vh = $other }
Invoke-Install $r '-DryRun'
Assert-Run 'not ViceHook, dry run: kept as it is, exit 1' 1 '^  Kept as it is: the ViceHook\.dll here is not ViceHook'
Invoke-Install $r
Assert-Run 'not ViceHook: kept as it is, ViceMenu.asi not added' 1 '^  Kept as it is: the ViceHook\.dll here is not ViceHook' `
    ((Get-Hash "$r\$vh") -eq (Get-Hash $other) -and -not (Test-Path "$r\$vm"))
Assert-Run 'not ViceHook: two files not installed, and not "Nothing changed"' 1 '^2 file\(s\) not installed: see above\.$' `
    (-not ($out -match '^Nothing changed'))
Invoke-Install $r '-Replace'
Assert-Run 'not ViceHook, -Replace: replaced, with a backup' 0 "^  ViceHook\.dll +replaced: it was not ViceHook but another mod's file of the same name; backup: " `
    ((Get-Hash "$r\$vh") -eq $mine -and (Get-Hash "$r\$bak\ViceHook.dll") -eq (Get-Hash $other))

$r = New-Tree @{ $vh = $newer; $vm = $dummy }
Invoke-Install $r
Assert-Run 'newer: kept, with its ViceMenu.asi' 0 '^  ViceHook 127\.0\.0 is already there, newer than this \d+\.\d+\.\d+: kept \(install\.bat -Replace replaces it\)$' `
    ((Get-Hash "$r\$vh") -eq (Get-Hash $newer) -and (Get-Hash "$r\$vm") -eq (Get-Hash $dummy))
Assert-Run 'newer: nothing changed' 0 '^Nothing changed: every folder already has this version or a newer one\.$'

$r = New-Tree @{ $vh = $fork; $vm = $dummy; "$mods\Kerosene.asi" = $dummy }
Invoke-Install $r '-DryRun'
Assert-Run 'fork, dry run: would be replaced, nothing changed' 0 "^  ViceHook\.dll +would be replaced: it was a build of ACDevkit's fork \(ViceHook 0\.3\.4\), probably Kerosene's; backup: " `
    ((Get-Hash "$r\$vh") -eq (Get-Hash $fork) -and -not (Test-Path "$r\$bak"))
$path = $env:PSModulePath
$env:PSModulePath = "C:\Program Files\PowerShell\7\Modules;$path"  # as when install.bat is started from a pwsh 7 prompt
try { Invoke-Install $r } finally { $env:PSModulePath = $path }
Assert-Run "fork, under PowerShell 7's module path: replaced, with a backup" 0 "^  ViceHook\.dll +replaced: it was a build of ACDevkit's fork \(ViceHook 0\.3\.4\), probably Kerosene's; backup: $([regex]::Escape("$r\$bak\ViceHook.dll"))$" `
    ((Get-Hash "$r\$vh") -eq $mine -and (Get-Hash "$r\$bak\ViceHook.dll") -eq (Get-Hash $fork))
Assert-Run 'fork: its mod may put it back' 0 "^ +If Kerosene's installer or updater puts its own copy back, ViceMenu says so in game: run install\.bat again\.$"
Assert-Run 'fork: the unknown ViceMenu.asi beside it is backed up too' 0 '^  ViceMenu\.asi +replaced: it was not an official build; backup: ' `
    ((Get-Hash "$r\$bak\ViceMenu.asi") -eq (Get-Hash $dummy))
Put $fork "$r\$vh"
Invoke-Install $r
Assert-Run 'the same fork again: no second backup' 0 "backup: $([regex]::Escape("$r\$bak\ViceHook.dll"))$" (@(Get-ChildItem "$r\$bak").Count -eq 2)
Put $lean "$r\$vh"
Invoke-Install $r
Assert-Run "the fork's 0.3.2: a backup with the time in its name" 0 "fork \(ViceHook 0\.3\.2\), probably Kerosene's; backup: .*\\ViceHook-\d{8}-\d{6}\.dll$" `
    (@(Get-ChildItem "$r\$bak").Count -eq 3)

# Mods folders with the same parent share a backup folder: no backup writes over another
$r = New-Tree @{ $vh = $fork; 'LocalAppData\victory\more\ViceHook.dll' = $lean; "$bak\ViceHook.dll" = $dummy }
Invoke-Install $r @('-ModsFolder', "$r\LocalAppData\victory\more")
$copies = @(Get-ChildItem "$r\$bak" | ForEach-Object { Get-Hash $_.FullName } | Sort-Object) -join ','
Assert-Run 'two mods folders, one backup folder: every backup kept' 0 "fork \(ViceHook 0\.3\.2\), left by a mod you removed\?; backup: " `
    ($copies -eq ((@($dummy, $fork, $lean | ForEach-Object { Get-Hash $_ }) | Sort-Object) -join ','))

$r = New-Tree @{ $vh = $fork; $bak = $dummy }  # a file where the backup folder goes
$why = "^  ViceHook\.dll +NOT replaced: it could not be backed up to $([regex]::Escape("$r\$bak"))$"
Invoke-Install $r '-DryRun'
Assert-Run "no backup possible, dry run: not replaced, exit 1" 1 $why
Invoke-Install $r
Assert-Run 'no backup possible: not replaced, nor ViceMenu.asi added' 1 $why ((Get-Hash "$r\$vh") -eq (Get-Hash $fork) -and -not (Test-Path "$r\$vm"))

Copy-Item -LiteralPath "$bin\ViceHook.dll" -Destination "$t\rebuild.dll"
[IO.File]::AppendAllText("$t\rebuild.dll", ' ')  # the same version, another hash
$r = New-Tree @{ $vh = "$t\rebuild.dll" }
Invoke-Install $r
Assert-Run 'a rebuild: replaced' 0 '^  ViceHook\.dll +replaced: it was a rebuild of ViceHook \d+\.\d+\.\d+, left by a mod you removed\?; backup: '

$b = [IO.File]::ReadAllBytes($newer)
$i = [BitConverter]::ToString($b).IndexOf('B8-00-00-7F-00-C3', [StringComparison]::Ordinal)  # mov eax, 0x7F0000; ret
if ($i -lt 0) { throw "$newer has no mov eax, 0x7F0000; ret: build it in Release" }
$b[$i / 3 + 1] = 7; $b[$i / 3 + 2] = 3; $b[$i / 3 + 3] = 0  # 0.3.7: no release, neither official nor the fork's
[IO.File]::WriteAllBytes("$t\unofficial.dll", $b)
$r = New-Tree @{ $vh = "$t\unofficial.dll"; "$mods\Other.asi" = $dummy }
Invoke-Install $r
Assert-Run 'an unofficial 0.3.7: replaced, the plugin beside it named' 0 '^  ViceHook\.dll +replaced: it was an unofficial ViceHook 0\.3\.7, probably from the mod with Other\.asi; backup: '
$b[$i / 3 + 1] = 5  # 0.3.5: Kerosene 0.12's build of ACDevkit's fork
[IO.File]::WriteAllBytes("$t\fork035.dll", $b)
$r = New-Tree @{ $vh = "$t\fork035.dll" }
Invoke-Install $r
Assert-Run "the fork's 0.3.5: named as the fork" 0 "^  ViceHook\.dll +replaced: it was a build of ACDevkit's fork \(ViceHook 0\.3\.5\)"

$r = New-Tree @{ $vh = $vise }  # 0.6.0, a version ViceHook was released as: VISE's exports come first
Invoke-Install $r
Assert-Run "VISE's shim: replaced" 0 "^  ViceHook\.dll +replaced: it was VISE's compatibility shim, left by a mod you removed\?; backup: "

$r = New-Tree @{ $vh = $lean; "$mods\ZombieMode.asi" = $dummy }
Invoke-Install $r
Assert-Run 'ZombieMode.asi: kept as it is' 1 '^  Kept as it is: ZombieMode\.asi \(Leonida Undead\) needs its own ViceHook\.dll' `
    ((Get-Hash "$r\$vh") -eq (Get-Hash $lean) -and -not (Test-Path "$r\$vm"))

$r = New-Tree @{ "$vh.disabled" = $fork }
New-Item -ItemType Directory -Path "$r\LocalAppData\larp" | Out-Null
Invoke-Install $r
Assert-Run "turned off in VODKA's launcher: not added" 1 "^  ViceHook\.dll +is turned off here \(in VODKA's launcher\), not installed$" `
    (-not (Test-Path "$r\$vh") -and -not (Test-Path "$r\$vm"))
Assert-Run 'turned off: ViceMenu.asi waits for it' 1 '^  ViceMenu\.asi +NOT copied: it needs the new ViceHook\.dll, which was not copied$'
Assert-Run 'larp but no larp.exe: where else to look' 1 '^No larp\.exe found\. larp loads the mods folders beside its program first'
$r = New-Tree @{ "$vm.off" = $dummy }
Invoke-Install $r
Assert-Run "turned off as .off: not added" 1 "^  ViceMenu\.asi +is turned off here \(in VODKA's launcher\), not installed$" `
    ((Get-Hash "$r\$vh") -eq $mine -and -not (Test-Path "$r\$vm"))

$r = New-Tree @{ $vh = $fork }
$lock = [IO.File]::Open("$r\$vh", 'Open', 'Read', 'Read')  # as the game holds a DLL it runs: readable, not writable
try {
    Invoke-Install $r '-DryRun'
    Assert-Run 'in use, dry run: not copied, exit 1' 1 '^  ViceHook\.dll +NOT copied \(in use\? close the game and run this again\)$'
    Assert-Run 'in use, dry run: ViceMenu.asi waits for it' 1 '^  ViceMenu\.asi +NOT copied: it needs the new ViceHook\.dll, which was not copied$'
    Invoke-Install $r
    Assert-Run 'in use: not copied, no backup' 1 '^  ViceHook\.dll +NOT copied \(in use\? close the game and run this again\)$' (-not (Test-Path "$r\$bak"))
    Assert-Run 'in use: ViceMenu.asi waits for it, not added' 1 '^  ViceMenu\.asi +NOT copied: it needs the new ViceHook\.dll' (-not (Test-Path "$r\$vm"))
    Assert-Run 'in use: both files not installed' 1 '^2 file\(s\) not installed: see above\.$'
} finally { $lock.Dispose() }

$r = New-Tree @{ $vh = $fork }
Set-ItemProperty -LiteralPath "$r\$vh" -Name IsReadOnly -Value $true  # as some archive tools leave it: not in use
Invoke-Install $r
Assert-Run 'read-only: replaced' 0 "^  ViceHook\.dll +replaced: it was a build of ACDevkit's fork \(ViceHook 0\.3\.4\)" ((Get-Hash "$r\$vh") -eq $mine)

$r = New-Tree @{
    'Games\larp\bin\larp.exe' = $dummy; 'Games\larp\bin\xinput1_4.dll' = $loader; 'Games\larp\bin\ViceHook.dll' = $fork
    'LocalAppData\larp\readme.txt' = $dummy  # larp's own folder, last in its order: no new copy there either
    'Games\larp\mods\readme.txt' = $dummy; 'Games\larp\bin\mods\readme.txt' = $dummy
    'Games\other\app\larp.exe' = $dummy; 'Games\other\app\mods\readme.txt' = $dummy; 'Games\other\mods\ViceHook.dll' = $fork
}
Invoke-Install $r
Assert-Run 'larp: the loader Kerosene ships is named' 0 '\\Games\\larp\\bin\\xinput1_4\.dll is the ViceHook loader that Kerosene and other mods ship'
Assert-Run 'larp: a ViceHook.dll beside larp.exe is named' 0 '^Warning: .*\\Games\\larp\\bin\\ViceHook\.dll, beside larp\.exe'
Assert-Run 'larp in bin: a new install goes to the mods folder beside bin only' 0 '^larp: .*\\Games\\larp\\mods$' `
    ((Get-Hash "$r\Games\larp\mods\ViceHook.dll") -eq $mine -and -not (Test-Path "$r\Games\larp\bin\mods\ViceHook.dll") -and
     -not (Test-Path "$r\LocalAppData\larp\mods\ViceHook.dll"))
Assert-Run 'larp: a folder it loads first holds another ViceHook, left as it is' 0 "^Warning: larp loads $([regex]::Escape("$r\Games\other\mods")) first" `
    ((Get-Hash "$r\Games\other\mods\ViceHook.dll") -eq (Get-Hash $fork))

$r = New-Tree @{
    'Games\larp\bin\larp.exe' = $dummy; 'Games\larp\bin\mods\ViceMenu.ini' = $dummy
    'Games\larp\mods\ViceHook.dll' = $lean; 'Games\larp\mods\ZombieMode.asi' = $dummy
}
Invoke-Install $r
Assert-Run 'larp: the folder it loads first was kept as it is' 1 "^Warning: larp loads $([regex]::Escape("$r\Games\larp\mods")) first, where ViceHook\.dll was kept as it is: ViceMenu\.asi in $([regex]::Escape("$r\Games\larp\bin\mods")) can't run on it\.$"

# An install larp already runs is updated where it is: a new copy in a folder larp loads earlier would run instead
$r = New-Tree @{ 'Games\larp\bin\larp.exe' = $dummy; 'Games\larp\mods\readme.txt' = $dummy; 'Games\larp\bin\mods\ViceMenu.ini' = $dummy }
Invoke-Install $r
Assert-Run 'larp: an install in bin\mods is updated there, with no copy ahead of it' 0 '^larp: .*\\Games\\larp\\bin\\mods$' `
    ((Get-Hash "$r\Games\larp\bin\mods\ViceHook.dll") -eq $mine -and -not (Test-Path "$r\Games\larp\mods\ViceHook.dll"))
$r = New-Tree @{
    'Games\larp\bin\larp.exe' = $dummy; 'Games\larp\mods\readme.txt' = $dummy; 'Games\larp\bin\mods\readme.txt' = $dummy
    'LocalAppData\larp\mods\ViceMenu.ini' = $dummy
}
Invoke-Install $r
Assert-Run "larp: an install in larp's own folder is updated there only" 0 '^larp: .*\\LocalAppData\\larp\\mods$' `
    ((Get-Hash "$r\LocalAppData\larp\mods\ViceHook.dll") -eq $mine -and -not (Test-Path "$r\Games\larp\mods\ViceHook.dll") -and
     -not (Test-Path "$r\Games\larp\bin\mods\ViceHook.dll"))

$r = New-Tree @{ 'LocalAppData\VODKA\vodka.exe' = $dummy; 'LocalAppData\VODKA\xinput1_4.dll' = $loader; 'Extra\readme.txt' = $dummy }
$config = "$r\AppData\app.skuza.vodka\launcher-config.json"
New-Item -ItemType Directory -Path (Split-Path $config) | Out-Null
[IO.File]::WriteAllText($config, (@{ paths = @{ larpExe = "$r\LocalAppData\VODKA\vodka.exe"; modsDir = "$r\Extra" } } | ConvertTo-Json))
Invoke-Install $r
Assert-Run 'VODKA in LocalAppData' 0 '^VODKA: .*\\LocalAppData\\VODKA\\mods$' ((Get-Hash "$r\LocalAppData\VODKA\mods\ViceHook.dll") -eq $mine)
Assert-Run "VODKA: a new install leaves the launcher's extra mods folder out" 0 '^VODKA: ' (-not (Test-Path "$r\Extra\ViceHook.dll"))
Assert-Run 'VODKA: the loader beside its vodka.exe is named' 0 '\\LocalAppData\\VODKA\\xinput1_4\.dll is the ViceHook loader'
Remove-Item -LiteralPath "$r\LocalAppData\VODKA\mods\ViceHook.dll", "$r\LocalAppData\VODKA\mods\ViceMenu.asi"
Put $dummy "$r\Extra\ViceMenu.ini"
Invoke-Install $r
Assert-Run "VODKA: the launcher's extra mods folder, where ViceMenu ran" 0 "^VODKA \(launcher's extra mods folder\): .*\\Extra$" `
    ((Get-Hash "$r\Extra\ViceHook.dll") -eq $mine -and -not (Test-Path "$r\LocalAppData\VODKA\mods\ViceHook.dll"))
[IO.File]::WriteAllText($config, '{ not json')
Invoke-Install $r
Assert-Run "VODKA: a launcher-config.json it can't read" 0 '^Could not read .*launcher-config\.json'

# LARP_MODS_DIR, which VODKA loads first: no new copy there ahead of the install beside vodka.exe
$r = New-Tree @{ 'LocalAppData\VODKA\vodka.exe' = $dummy; 'LocalAppData\VODKA\mods\ViceMenu.ini' = $dummy; 'LarpMods\readme.txt' = $dummy }
Invoke-Install $r -larpModsDir "$r\LarpMods"
Assert-Run 'LARP_MODS_DIR: no new copy ahead of the install beside vodka.exe' 0 '^VODKA: .*\\LocalAppData\\VODKA\\mods$' `
    ((Get-Hash "$r\LocalAppData\VODKA\mods\ViceHook.dll") -eq $mine -and -not (Test-Path "$r\LarpMods\ViceHook.dll"))
Remove-Item -LiteralPath "$r\LocalAppData\VODKA\mods" -Recurse
Put $dummy "$r\LarpMods\ViceMenu.ini"
Invoke-Install $r -larpModsDir "$r\LarpMods"
Assert-Run 'LARP_MODS_DIR: an install there is updated there' 0 '^larp / VODKA \(LARP_MODS_DIR\): .*\\LarpMods$' `
    ((Get-Hash "$r\LarpMods\ViceHook.dll") -eq $mine -and -not (Test-Path "$r\LocalAppData\VODKA\mods\ViceHook.dll"))

if ($fails) { Write-Host "FAIL: $fails (the trees are in $t)"; exit 1 }
Remove-Item -LiteralPath $t -Recurse -Force
Write-Host 'PASS'
