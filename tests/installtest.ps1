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
$loader = "$t\loader.dll"  # stands for an older ViceHook loader (xinput1_4.dll, Kerosene's), found by the name of its log
[IO.File]::WriteAllBytes($loader, [Text.Encoding]::Unicode.GetBytes('loaded into ViceHookLoader.log'))
$ours = "$t\loader\xinput1_4.dll"  # and for this release's, in the loader folder -LoaderFrom names
New-Item -ItemType Directory -Path (Split-Path $ours) | Out-Null
[IO.File]::WriteAllBytes($ours, [Text.Encoding]::Unicode.GetBytes('this one, ViceHookLoader.log'))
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
function Invoke-Install([string]$r, [string[]]$more = @(), [string]$ps1 = "$repo\installer\install.ps1", [string]$larpModsDir, [string]$victoryHome) {
    if (-not $larpModsDir) { $larpModsDir = "$r\none" }
    if (-not $victoryHome) { $victoryHome = "$r\none" }
    # Kerosene, the default menu, from no release unless a run gives one: never from GitHub, so ViceMenu as its fallback
    if ($more -notcontains '-Menu' -and $more -notcontains '-KeroseneUrl') { $more += '-KeroseneUrl', ([Uri]"$t\no-kerosene.json").AbsoluteUri }
    # -Loader and -RemoveLoader refuse the options that find folders, so those runs give only -LocalAppData
    if ($more -contains '-Loader' -or $more -contains '-RemoveLoader') {
        $script:out = @(& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $ps1 -LocalAppData "$r\LocalAppData" @more)
        $script:code = $LASTEXITCODE
        return
    }
    $script:out = @(& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $ps1 -From $bin `
        -SearchRoot "$r\Games" -LocalAppData "$r\LocalAppData" -AppData "$r\AppData" -DarnerHome "$r\none" `
        -LarpModsDir $larpModsDir -VictoryHome $victoryHome @more)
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

# An older official build, known by its hash: tools/add-official.ps1, as a release adds its own two files, calls the
# lean fork and the dummy the files of 0.3.3 (a version never released) in a copy of install.ps1. Run twice: the
# second changes nothing.
$ps1 = "$t\install.ps1"
Copy-Item -LiteralPath "$repo\installer\install.ps1" -Destination $ps1
$leanHash, $dummyHash = (Get-Hash $lean).Replace('-', ''), (Get-Hash $dummy).Replace('-', '')
foreach ($i in 1, 2) {
    $out = @(& powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$repo\tools\add-official.ps1" $ps1 0.3.3 $leanHash $dummyHash)
    $code = $LASTEXITCODE
}
Assert-Run 'add-official: a second run changes nothing' 0 'already knows 0\.3\.3$' `
    (@(Select-String -LiteralPath $ps1 -SimpleMatch "= 'ViceHook.dll 0.3.3'").Count -eq 1)
$r = New-Tree @{ $vh = $lean; $vm = $dummy }
Invoke-Install $r @() $ps1
Assert-Run 'official: replaced, no backup' 0 '^  ViceHook\.dll +replaced \(was 0\.3\.3\)$' ((Get-Hash "$r\$vh") -eq $mine -and -not (Test-Path "$r\$bak"))
Assert-Run 'official: its ViceMenu.asi too' 0 '^  ViceMenu\.asi +replaced \(was 0\.3\.3\)$' ((Get-Hash "$r\$vm") -eq (Get-Hash "$bin\ViceMenu.asi"))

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

# VISE's own ViceHook.dll is left as it is (surpass.md: "When VISE is already installed"), unless -Replace
$r = New-Tree @{ $vh = $vise }  # 0.6.0, a version ViceHook was released as: VISE's exports come first
Invoke-Install $r
Assert-Run "VISE's ViceHook.dll: kept as it is" 1 "^  Kept as it is: the ViceHook\.dll here is VISE's own" ((Get-Hash "$r\$vh") -eq (Get-Hash $vise))
Invoke-Install $r @('-Replace')
Assert-Run "VISE's ViceHook.dll: -Replace replaces it" 0 "^  ViceHook\.dll +replaced: it was VISE's own ViceHook, left by a mod you removed\?; backup: "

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
Assert-Run 'larp: the ViceHook loader beside it is named' 0 '\\Games\\larp\\bin has the ViceHook loader \(xinput1_4\.dll\)\. .*install\.bat -RemoveLoader'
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
Assert-Run 'VODKA: the loader beside its vodka.exe is named' 0 '\\LocalAppData\\VODKA has the ViceHook loader \(xinput1_4\.dll\)'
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

# The loader (-Loader, -RemoveLoader): one file beside a layer's program, never in a mods folder
$r = New-Tree @{ 'Games\gimzzy\bin\larp.exe' = $dummy; 'Games\a\bin\larp.exe' = $dummy; 'Games\a\bin\xinput1_4.dll' = $loader
                 'Games\b\bin\larp.exe' = $dummy; 'Games\b\bin\xinput1_4.dll' = $dummy; 'Games\none\readme.txt' = $dummy }
$g = "$r\Games\gimzzy\bin"
Invoke-Install $r @('-Loader', $g)
Assert-Run 'loader: none beside install.ps1, which release file has it' 1 "^No ViceHook loader in .*\\loader: it is xinput1_4\.dll in the release's ViceHook-loader-<version>-x64\.zip\." `
    (-not (Test-Path "$g\xinput1_4.dll"))
Invoke-Install $r @('-Loader', "$r\Games\none", '-LoaderFrom', (Split-Path $ours))
Assert-Run 'loader: a folder with no program' 1 '^No program \(\.exe\) in .*\\Games\\none: name the folder'
Invoke-Install $r @('-Loader', $g, '-LoaderFrom', (Split-Path $ours), '-DryRun')
Assert-Run 'loader, dry run: would be added, nothing written' 0 '^.*\\gimzzy\\bin\\xinput1_4\.dll, the ViceHook loader, would be added$' (-not (Test-Path "$g\xinput1_4.dll"))
Invoke-Install $r @('-Loader', $g, '-LoaderFrom', (Split-Path $ours))
Assert-Run 'loader: added beside the program' 0 '^.*\\gimzzy\\bin\\xinput1_4\.dll, the ViceHook loader, added$' `
    ((Get-Hash "$g\xinput1_4.dll") -eq (Get-Hash $ours) -and -not (Test-Path "$r\Games\gimzzy\bin\mods") -and -not (Test-Path "$r\$mods\xinput1_4.dll"))
Assert-Run 'loader: no ViceHook.dll for it yet, where to install one' 0 'there is none beside .*\\gimzzy\\bin yet: install\.bat -ModsFolder'
Invoke-Install $r @('-Loader', $g, '-LoaderFrom', (Split-Path $ours))
Assert-Run 'loader: the same file, said so' 0 '^.*\\gimzzy\\bin\\xinput1_4\.dll is already this ViceHook loader\.$'
Invoke-Install $r @('-Loader', "$r\Games\a\bin", '-LoaderFrom', (Split-Path $ours))
Assert-Run 'loader: an older ViceHook loader replaced, with a backup' 0 "xinput1_4\.dll, the ViceHook loader, replaced: it was an older ViceHook loader; backup: $([regex]::Escape("$r\Games\a\ViceHook-backup\xinput1_4.dll"))$" `
    ((Get-Hash "$r\Games\a\bin\xinput1_4.dll") -eq (Get-Hash $ours) -and (Get-Hash "$r\Games\a\ViceHook-backup\xinput1_4.dll") -eq (Get-Hash $loader))
$x = "$r\Games\b\bin\xinput1_4.dll"
Invoke-Install $r @('-Loader', "$r\Games\b\bin", '-LoaderFrom', (Split-Path $ours))
Assert-Run "loader: another mod's xinput1_4.dll kept" 1 'Kept as it is: .*, and only one xinput1_4\.dll can sit beside the program\. install\.bat -Loader .* -Replace' `
    ((Get-Hash $x) -eq (Get-Hash $dummy))
Invoke-Install $r @('-RemoveLoader', "$r\Games\b\bin")
Assert-Run "-RemoveLoader: another mod's xinput1_4.dll kept" 1 "^Kept as it is: .* is not the ViceHook loader but another mod's file\.$" ((Get-Hash $x) -eq (Get-Hash $dummy))
Invoke-Install $r @('-Loader', "$r\Games\b\bin", '-LoaderFrom', (Split-Path $ours), '-Replace', '-DryRun')
Assert-Run "loader -Replace, dry run: nothing written" 0 "would be replaced: it was another mod's file; backup: " `
    ((Get-Hash $x) -eq (Get-Hash $dummy) -and -not (Test-Path "$r\Games\b\ViceHook-backup"))
Invoke-Install $r @('-Loader', "$r\Games\b\bin", '-LoaderFrom', (Split-Path $ours), '-Replace')
Assert-Run "loader -Replace: another mod's file replaced, with a backup" 0 "replaced: it was another mod's file; backup: " `
    ((Get-Hash $x) -eq (Get-Hash $ours) -and (Get-Hash "$r\Games\b\ViceHook-backup\xinput1_4.dll") -eq (Get-Hash $dummy))
$lock = [IO.File]::Open("$g\xinput1_4.dll", 'Open', 'Read', 'Read')  # as a running larp.exe holds it
try { Invoke-Install $r @('-RemoveLoader', $g) } finally { $lock.Dispose() }
Assert-Run '-RemoveLoader, in use: not removed' 1 'xinput1_4\.dll was NOT removed \(in use\?' (Test-Path "$g\xinput1_4.dll")
Invoke-Install $r @('-RemoveLoader', $g, '-DryRun')
Assert-Run '-RemoveLoader, dry run: nothing removed' 0 'xinput1_4\.dll, the ViceHook loader, would be removed\.$' (Test-Path "$g\xinput1_4.dll")
Invoke-Install $r @('-RemoveLoader', $g)
Assert-Run '-RemoveLoader: the ViceHook loader removed' 0 'xinput1_4\.dll, the ViceHook loader, removed\.$' (-not (Test-Path "$g\xinput1_4.dll"))
Invoke-Install $r @('-RemoveLoader', $g)
Assert-Run '-RemoveLoader again: nothing to remove' 0 '^No xinput1_4\.dll in .*: nothing to remove\.$'

# A loader file that can't be read (held open with no sharing) is said to be unreadable, not another mod's file
$u = "$r\Games\a\bin\xinput1_4.dll"
$lock = [IO.File]::Open($u, 'Open', 'ReadWrite', 'None')
try {
    Invoke-Install $r @('-Loader', "$r\Games\a\bin", '-LoaderFrom', (Split-Path $ours))
    $c1, $o1 = $script:code, $script:out
    Invoke-Install $r @('-Loader', "$r\Games\a\bin", '-LoaderFrom', (Split-Path $ours), '-Replace')
    $c2, $o2 = $script:code, $script:out
    Invoke-Install $r @('-RemoveLoader', "$r\Games\a\bin")
} finally { $lock.Dispose() }
Assert-Run '-RemoveLoader, unreadable: said so, kept' 1 'xinput1_4\.dll could not be read \(in use\? no access\?\), so it was not removed\.$' (Test-Path $u)
$script:code, $script:out = $c1, $o1
Assert-Run '-Loader, unreadable: said so, kept' 1 'xinput1_4\.dll could not be read \(in use\? no access\?\), so it was not replaced\.$' ((Get-Hash $u) -eq (Get-Hash $ours))
$script:code, $script:out = $c2, $o2
Assert-Run '-Loader -Replace, unreadable: said so, kept' 1 'xinput1_4\.dll could not be read \(in use\? no access\?\), so it was not replaced\.$'

# -Loader and -RemoveLoader refuse the options that mean nothing to them, before anything is written
$r = New-Tree @{ 'Games\gimzzy\bin\larp.exe' = $dummy }
$g = "$r\Games\gimzzy\bin"
function Invoke-Raw([string[]]$more) {
    $script:out = @(& powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$repo\installer\install.ps1" -LocalAppData "$r\LocalAppData" @more)
    $script:code = $LASTEXITCODE
}
Invoke-Raw @('-Loader', $g, '-LoaderFrom', (Split-Path $ours), '-ModsFolder', "$g\mods")
Assert-Run '-Loader with -ModsFolder: refused, nothing written' 1 "^-ModsFolder can't be given with -Loader: " `
    (-not (Test-Path "$g\xinput1_4.dll") -and -not (Test-Path "$g\mods"))
Invoke-Raw @('-RemoveLoader', $g, '-Mod', "$t\none.zip", '-Depth', '2')
Assert-Run '-RemoveLoader with -Mod and -Depth: both named' 1 "^-Mod, -Depth can't be given with -RemoveLoader: "
foreach ($o in 'SearchRoot', 'From', 'DarnerHome', 'LarpModsDir', 'AppData') {
    Invoke-Raw @('-Loader', $g, '-LoaderFrom', (Split-Path $ours), "-$o", $g)
    Assert-Run "-Loader with -$o`: refused" 1 "^-$o can't be given with -Loader: " (-not (Test-Path "$g\xinput1_4.dll"))
}
Invoke-Raw @('-Loader', $g, '-LoaderFrom', (Split-Path $ours), '-Replace', '-DryRun')
Assert-Run '-Loader with -Replace, -DryRun and -LoaderFrom: allowed' 0 'would be added$'

# A loader in the release's bin\ (a mistake in packing) is never copied into a mods folder
Copy-Item -LiteralPath $ours -Destination "$bin\xinput1_4.dll"
$r = New-Tree
try { Invoke-Install $r } finally { Remove-Item -LiteralPath "$bin\xinput1_4.dll" }
Assert-Run 'xinput1_4.dll in bin\: not copied into mods' 0 '^  ViceHook\.dll +added$' (-not (Test-Path "$r\$mods\xinput1_4.dll"))


# Mod packages (docs/PACKAGE.md): vicemod.json with asi/, scripts/<id>/ and data/. vicerpf is a stand-in that logs
# what it was asked and exits with FAKE_VICERPF_EXIT; the game folder holds a stand-in game_scarlett_master.exe.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
function New-Zip([string]$path, [hashtable]$entries) {  # entry name -> text; names with / as the zip spec has them
    $z = [IO.Compression.ZipFile]::Open($path, 'Create')
    try {
        foreach ($k in $entries.Keys) {
            $w = New-Object IO.StreamWriter($z.CreateEntry($k).Open())
            try { $w.Write($entries[$k]) } finally { $w.Dispose() }
        }
    } finally { $z.Dispose() }
    $path
}
$fake = "$t\vicerpf\vicerpf.cmd"
New-Item -ItemType Directory -Force -Path (Split-Path $fake) | Out-Null
[IO.File]::WriteAllText($fake, "@echo off`r`necho %* >> `"%~dp0calls.txt`"`r`necho vicerpf stand-in: %1 %2`r`nexit /b %FAKE_VICERPF_EXIT%`r`n")
[IO.File]::WriteAllText("$t\vicerpf\vicerpf_mods.dll", 'the loader stand-in')
$game = "$t\game"
New-Item -ItemType Directory -Force -Path $game | Out-Null
[IO.File]::WriteAllText("$game\game_scarlett_master.exe", 'the game stand-in')
$manifest = '{"id": "demo", "name": "Demo package", "version": "1.0.0", "author": "test", "game_build": "1.0.2.1"}'
$full = New-Zip "$t\demo.zip" @{
    'vicemod.json' = $manifest; 'asi/Demo.asi' = 'the demo plugin'; 'scripts/demo/main.lua' = 'vh.log("demo")'
    'data/vicerpf-mod.json' = '{"name": "demo-data", "version": "1.0.0"}'; 'data/common.rpf/data/version.txt' = 'changed'
}
$pkg = @('-Vicerpf', $fake, '-GameDir', $game, '-NoPrompt', '-GameProcess', 'no-such-game')
$env:FAKE_VICERPF_EXIT = '0'

$r = New-Tree
Invoke-Install $r (@('-Mod', $full, '-MinFreeGB', '0') + $pkg)
$calls = if (Test-Path "$t\vicerpf\calls.txt") { [IO.File]::ReadAllText("$t\vicerpf\calls.txt") } else { '' }
Assert-Run 'package with all three parts: the .asi with its SHA-256, the Lua mod, data through vicerpf' 0 `
    '^  Demo\.asi +added \(not checked by ViceHook; SHA-256 [0-9a-f]{64}\)$' `
    ((Test-Path "$r\$mods\Demo.asi") -and (Test-Path "$r\$mods\scripts\demo\main.lua") -and
     $calls -match "^mod install $([regex]::Escape($game)) .*vicemod-demo-\d+ --mods $([regex]::Escape("$r\$mods"))" -and
     (Test-Path "$r\$mods\vicerpf_mods.dll") -and (Test-Path "$r\$mods\ViceHook-mods\demo.json") -and
     -not (Test-Path "$r\$mods\ViceHook.dll"))
$installed = $r

Remove-Item -LiteralPath "$t\vicerpf\calls.txt" -ErrorAction SilentlyContinue
Invoke-Install $installed (@('-RemoveMod', 'demo') + $pkg)
$calls = if (Test-Path "$t\vicerpf\calls.txt") { [IO.File]::ReadAllText("$t\vicerpf\calls.txt") } else { '' }
Assert-Run 'package removed: its .asi, its Lua folder, its data through vicerpf, its record' 0 '^  Demo\.asi +removed$' `
    (-not (Test-Path "$installed\$mods\Demo.asi") -and -not (Test-Path "$installed\$mods\scripts\demo") -and
     $calls -match '^mod uninstall .* demo-data --mods ' -and -not (Test-Path "$installed\$mods\ViceHook-mods\demo.json"))

$r = New-Tree
$path = $env:PATH
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"  # no vicerpf on it
try { Invoke-Install $r @('-Mod', $full, '-GameDir', $game, '-NoPrompt', '-GameProcess', 'no-such-game') } finally { $env:PATH = $path }
Assert-Run 'package with data\, no vicerpf: refused, nothing written' 1 'needs vicerpf, and none was found: give it with -Vicerpf' `
    (-not (Test-Path "$r\$mods\Demo.asi"))

$r = New-Tree
$wrong = New-Zip "$t\not-vicerpf.zip" @{ 'vicerpf.exe' = 'not the release' }
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"
try { Invoke-Install $r @('-Mod', $full, '-GameDir', $game, '-GetVicerpf', '-VicerpfUrl', ([Uri]$wrong).AbsoluteUri, '-NoPrompt', '-GameProcess', 'no-such-game') }
finally { $env:PATH = $path }
Assert-Run 'a vicerpf download with the wrong SHA-256: not used, nothing written' 1 "^The vicerpf download's SHA-256 is [0-9a-f]{64}, not the " `
    (-not (Test-Path "$r\$mods\Demo.asi") -and -not (Test-Path "$repo\installer\vicerpf"))

$r = New-Tree
Invoke-Install $r (@('-Mod', $full, '-MinFreeGB', '0') + $pkg[0..4] + @('-GameProcess', 'powershell'))
Assert-Run 'a package while the game runs: refused, nothing written' 1 '^The game is running \(powershell\.exe\): close it' `
    (-not (Test-Path "$r\$mods\Demo.asi"))

$r = New-Tree
Invoke-Install $r (@('-Mod', $full, '-MinFreeGB', '1000000') + $pkg)
Assert-Run 'a package with too little disk space for data\: data not installed, the rest is' 1 '^  data +NOT installed: \d+ GB free on .*, and a rebuild can need 1000000 GB' `
    ((Test-Path "$r\$mods\Demo.asi") -and -not (Test-Path "$r\$mods\vicerpf_mods.dll"))

$r = New-Tree
$bad = New-Zip "$t\carries-vicehook.zip" @{ 'vicemod.json' = $manifest; 'asi/ViceHook.dll' = 'a copy' }
Invoke-Install $r (@('-Mod', $bad) + $pkg)
Assert-Run 'a package carrying ViceHook.dll: refused' 1 'a package never carries ViceHook\.dll' (-not (Test-Path "$r\$mods\ViceHook.dll"))

# The same mod with loose data (data/<mount>/<path>, no vicerpf-mod.json): copied to loose\<id>, where vicerpf_mods.dll
# reads it in place of the game's files. No vicerpf, no game folder, nothing rebuilt.
$looseZip = New-Zip "$t\demo-loose.zip" @{
    'vicemod.json' = $manifest; 'asi/Demo.asi' = 'the demo plugin'
    'data/common/data/version.txt' = 'changed'; 'data/g/common.rpf' = 'a whole archive'
}
$r = New-Tree
Remove-Item -LiteralPath "$t\vicerpf\calls.txt" -ErrorAction SilentlyContinue
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:SystemRoot\System32\WindowsPowerShell\v1.0"  # no vicerpf on it
try { Invoke-Install $r @('-Mod', $looseZip, '-NoPrompt', '-GameProcess', 'no-such-game') } finally { $env:PATH = $path }
$rec = if (Test-Path "$r\$mods\ViceHook-mods\demo.json") { [IO.File]::ReadAllText("$r\$mods\ViceHook-mods\demo.json") | ConvertFrom-Json }
Assert-Run 'the same mod with loose data: into loose\demo, no vicerpf asked, each file recorded' 0 '^  loose\\demo +added, 2 files read in place of the game''s$' `
    ([IO.File]::ReadAllText("$r\$mods\loose\demo\common\data\version.txt") -eq 'changed' -and
     [IO.File]::ReadAllText("$r\$mods\loose\demo\g\common.rpf") -eq 'a whole archive' -and (Test-Path "$r\$mods\Demo.asi") -and
     -not (Test-Path "$t\vicerpf\calls.txt") -and @($rec.loose).Count -eq 2 -and @($rec.loose)[0].sha256 -match '^[0-9A-F]{64}$')
Assert-Run 'loose data with no vicerpf_mods.dll there: the installer says the loader is needed' 0 'loose files need vicerpf''s mod loader, 0\.2\.0 or newer' $true

$looseV2 = New-Zip "$t\demo-loose-2.zip" @{
    'vicemod.json' = $manifest.Replace('1.0.0', '2.0.0'); 'data/common/data/version.txt' = 'changed again'
}
Invoke-Install $r @('-Mod', $looseV2, '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run 'loose data updated: the new file in, the one the new version dropped taken out' 0 '^  loose\\demo +updated, 1 files read in place of the game''s$' `
    ([IO.File]::ReadAllText("$r\$mods\loose\demo\common\data\version.txt") -eq 'changed again' -and
     -not (Test-Path "$r\$mods\loose\demo\g"))

[IO.File]::WriteAllText("$r\$mods\loose\demo\common\data\version.txt", 'edited by the player')
Invoke-Install $r @('-RemoveMod', 'demo', '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run 'loose data removed: a file changed since is kept, the record goes' 0 '^  loose\\demo +1 changed since the package put them there: kept$' `
    ((Test-Path "$r\$mods\loose\demo\common\data\version.txt") -and -not (Test-Path "$r\$mods\ViceHook-mods\demo.json"))
Remove-Item -LiteralPath "$r\$mods\loose\demo\common\data\version.txt"
Invoke-Install $r @('-Mod', $looseV2, '-NoPrompt', '-GameProcess', 'no-such-game')
Invoke-Install $r @('-RemoveMod', 'demo', '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run 'loose data removed: its files and empty folders go, the loose folder stays' 0 '^  loose\\demo +1 files removed$' `
    (-not (Test-Path "$r\$mods\loose\demo") -and (Test-Path "$r\$mods\loose"))

$r = New-Tree
$up = New-Zip "$t\loose-up.zip" @{ 'vicemod.json' = $manifest; 'data/common/../../../evil.txt' = 'out of its folder' }
Invoke-Install $r @('-Mod', $up, '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run 'a package with .. in a data/ path: refused, nothing written' 1 'has a path that leaves its folder: refused' `
    (-not (Test-Path "$r\evil.txt") -and -not (Test-Path "$r\$mods\loose"))
$colon = New-Zip "$t\loose-colon.zip" @{ 'vicemod.json' = $manifest; 'data/common/c:x.txt' = 'a drive in the name' }
Invoke-Install $r @('-Mod', $colon, '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run 'a package with a colon in a data/ path: refused' 1 'has a path that leaves its folder: refused' (-not (Test-Path "$r\$mods\loose"))
$noMount = New-Zip "$t\loose-nomount.zip" @{ 'vicemod.json' = $manifest; 'data/version.txt' = 'where to?' }
Invoke-Install $r @('-Mod', $noMount, '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run 'loose data not under a mount, no vicerpf-mod.json: refused' 1 'data/version\.txt is not under data/<mount>/ \(common, platform, update or g\), and data/ has no vicerpf-mod\.json' `
    (-not (Test-Path "$r\$mods\loose"))

# tools\vicemod.ps1 makes a package that install.bat takes
$src = "$t\packsrc"
New-Item -ItemType Directory -Force -Path "$src\lua\lib", "$src\data" | Out-Null
[IO.File]::WriteAllText("$src\vicemod.json", $manifest)
[IO.File]::WriteAllText("$src\Demo.asi", 'the demo plugin')
[IO.File]::WriteAllText("$src\lua\main.lua", 'vh.log("demo")')
[IO.File]::WriteAllText("$src\lua\lib\util.lua", 'return {}')
[IO.File]::WriteAllText("$src\data\vicerpf-mod.json", '{"name": "demo-data", "version": "1.0.0"}')
$packed = "$t\packed.zip"
$null = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$repo\tools\vicemod.ps1" -Manifest "$src\vicemod.json" `
    -Asi "$src\Demo.asi" -Scripts "$src\lua" -Data "$src\data" -Out $packed
$r = New-Tree
Invoke-Install $r (@('-Mod', $packed, '-MinFreeGB', '0') + $pkg)
Assert-Run 'a package made by tools\vicemod.ps1 installs' 0 '^  scripts\\demo +added$' `
    ((Test-Path "$r\$mods\Demo.asi") -and (Test-Path "$r\$mods\scripts\demo\lib\util.lua"))

# VIctory with VICTORY_HOME set keeps its data there, not in %LOCALAPPDATA%\victory
$r = New-Tree
New-Item -ItemType Directory -Force -Path "$r\VictoryData" | Out-Null
Invoke-Install $r -victoryHome "$r\VictoryData"
Assert-Run 'VICTORY_HOME: ViceHook goes to its mods folder, not to %LOCALAPPDATA%\victory' 0 '^  ViceHook\.dll +added$' `
    ((Test-Path "$r\VictoryData\mods\ViceHook.dll") -and -not (Test-Path "$r\$vh"))

$r = New-Tree @{ "$mods\Demo.asi.disabled" = $dummy }
$asiOnly = New-Zip "$t\asi-only.zip" @{ 'vicemod.json' = $manifest; 'asi/Demo.asi' = 'the demo plugin' }
Invoke-Install $r (@('-Mod', $asiOnly) + $pkg)
Assert-Run "a package's .asi turned off in VODKA's launcher stays off" 0 "^  Demo\.asi +kept off \(turned off in VODKA's launcher\)$" `
    (-not (Test-Path "$r\$mods\Demo.asi"))

# D7: other launchers' packages. Keystone's mod.json and VISE's mods.json put their plugin in; what ViceHook can't run
# (a Luau mod, a Keystone script or framework, files beside the plugin) is refused with why.
$ks = '{"spec": 1, "id": "someone.horn", "name": "Horn", "version": "1.0.0", "kind": "plugin", "framework": {"id": "vicehook"}, "entry": "plugins/Horn.asi", "builds": ["*"]}'
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Zip "$t\ks.zip" @{ 'mod.json' = $ks; 'plugins/Horn.asi' = 'the horn plugin'; 'README.md' = 'about' })) + $pkg)
Assert-Run "Keystone mod.json: a ViceHook plugin's entry goes into the mods folder" 0 '^  Horn\.asi +added' `
    ((Test-Path "$r\$mods\Horn.asi") -and (Test-Path "$r\$mods\ViceHook-mods\someone_horn.json"))
$ksShvi = $ks.Replace('"vicehook"', '"scripthook-vi"').Replace('plugins/Horn.asi', 'Horn.asi')
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Zip "$t\ks-folder.zip" @{ 'someone.horn/mod.json' = $ksShvi; 'someone.horn/Horn.asi' = 'the horn plugin' })) + $pkg)
Assert-Run 'Keystone mod.json in a folder of its own: a ScriptHook VI plugin goes in too' 0 '^  Horn\.asi +added' (Test-Path "$r\$mods\Horn.asi")
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Zip "$t\ks-script.zip" @{ 'mod.json' = $ks.Replace('"plugin"', '"script"').Replace('"vicehook"', '"vise"').Replace('plugins/Horn.asi', 'main.luau'); 'main.luau' = 'print(1)' })) + $pkg)
Assert-Run 'Keystone mod.json: a VISE script is refused, with why' 1 'is a script for vise, and ViceHook runs only Lua scripts' (-not (Test-Path "$r\$mods\main.luau"))
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Zip "$t\ks-native.zip" @{ 'mod.json' = $ks.Replace('"vicehook"', '"native"'); 'plugins/Horn.asi' = 'x' })) + $pkg)
Assert-Run "Keystone mod.json: a native plugin (Keystone's loader) is refused" 1 "needs Keystone's own loader" (-not (Test-Path "$r\$mods\Horn.asi"))
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Zip "$t\ks-extra.zip" @{ 'mod.json' = $ks; 'plugins/Horn.asi' = 'x'; 'plugins/Horn/sound.wav' = 'y' })) + $pkg)
Assert-Run 'Keystone mod.json: files beside the plugin are not left behind: refused' 1 'is beside the plugin, and this installer places only the plugin' (-not (Test-Path "$r\$mods\Horn.asi"))
$viseJson = '{"schema": "vise.mod_package.v1", "id": "car-shop", "name": "Car Shop", "version": "2.0.0", "type": "plugin", "files": ["plugins/CarShop.asi"]}'
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Zip "$t\vise.zip" @{ 'mods.json' = $viseJson; 'plugins/CarShop.asi' = 'the shop plugin' })) + $pkg)
Assert-Run "VISE mods.json: a plugin goes into the mods folder" 0 '^  CarShop\.asi +added' (Test-Path "$r\$mods\CarShop.asi")
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Zip "$t\vise-luau.zip" @{ 'mods.json' = $viseJson.Replace('"plugin"', '"luau"').Replace('plugins/CarShop.asi', 'scripts/shop.luau'); 'scripts/shop.luau' = 'x' })) + $pkg)
Assert-Run "VISE mods.json: a Luau mod is refused (it needs VISE's Luau runtime)" 1 "is a Luau mod, which needs VISE's Luau runtime" (-not (Test-Path "$r\$mods\scripts"))

# VISE's .vmod (vise.vmod.v1): a made-up package. Its plugins/ goes in once every file's SHA-256 is the listed one; a
# Luau script, a wrong hash, and Nerr's .vmod (same name, no vmod.json of VISE's) are refused
function Get-TextSha([string]$text) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($text))).Replace('-', '').ToLower() }
function New-Vmod([string]$path, [hashtable]$payload, [hashtable]$hashes = @{}) {
    $files = [ordered]@{}
    foreach ($k in $payload.Keys) { $files[$k] = if ($hashes[$k]) { $hashes[$k] } else { Get-TextSha $payload[$k] } }
    $doc = [ordered]@{ schema = 'vise.vmod.v1'; id = 'night-taxi'; name = 'Night Taxi'; version = '1.2.0'; author = 'someone'; min_vise_version = '0.8.0'; depends = @(); files = $files }
    $entries = @{ 'vmod.json' = ($doc | ConvertTo-Json -Depth 3) }
    foreach ($k in $payload.Keys) { $entries[$k] = $payload[$k] }
    New-Zip $path $entries
}
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Vmod "$t\taxi.vmod" @{ 'plugins/NightTaxi.asi' = 'the taxi plugin' })) + $pkg)
Assert-Run "VISE .vmod: its plugin goes into the mods folder" 0 '^  NightTaxi\.asi +added' `
    ((Test-Path "$r\$mods\NightTaxi.asi") -and (Test-Path "$r\$mods\ViceHook-mods\night-taxi.json"))
Invoke-Install $r @('-RemoveMod', 'night-taxi', '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run "VISE .vmod: -RemoveMod takes it out" 0 '^  NightTaxi\.asi +removed' (-not (Test-Path "$r\$mods\NightTaxi.asi"))
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Vmod "$t\taxi-hash.vmod" @{ 'plugins/NightTaxi.asi' = 'the taxi plugin' } @{ 'plugins/NightTaxi.asi' = '0' * 64 })) + $pkg)
Assert-Run "VISE .vmod: a file whose SHA-256 isn't the listed one is refused" 1 "NightTaxi\.asi's SHA-256 is not the one vmod\.json gives" (-not (Test-Path "$r\$mods\NightTaxi.asi"))
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Vmod "$t\taxi-luau.vmod" @{ 'plugins/NightTaxi.asi' = 'x'; 'scripts/night-taxi/main.luau' = 'print(1)' })) + $pkg)
Assert-Run "VISE .vmod: a Luau script is refused, with why" 1 "is a Luau script, which needs VISE's Luau runtime" (-not (Test-Path "$r\$mods\NightTaxi.asi"))
$r = New-Tree
Invoke-Install $r (@('-Mod', (New-Zip "$t\nerr.vmod" @{ 'manifest.json' = '{"name": "Nerr mod"}'; 'mod.asi' = 'x' })) + $pkg)
Assert-Run "Nerr's .vmod (no VISE vmod.json): refused" 1 "is a \.vmod that isn't VISE's" (-not (Test-Path "$r\$mods\mod.asi"))
[IO.File]::WriteAllText("$t\nerr2.vmod", 'not a zip at all')
Invoke-Install $r (@('-Mod', "$t\nerr2.vmod") + $pkg)
Assert-Run "Nerr's .vmod that isn't a zip: refused" 1 "is a \.vmod that isn't VISE's"

# G1: what an install placed is recorded; -Doctor, -Toggle, -Uninstall read it; a failed step puts the others back;
# -Update checks the download's SHA-256 first.
$rec = "$mods\ViceHook-installed.json"
$r = New-Tree
Invoke-Install $r
$list = if (Test-Path "$r\$rec") { [IO.File]::ReadAllText("$r\$rec") | ConvertFrom-Json }
Assert-Run 'record: ViceHook-installed.json lists both files with their SHA-256' 0 '^  ViceHook\.dll +added$' `
    ($list -and @($list.files).Count -eq 2 -and @($list.files | Where-Object { $_.file -eq 'ViceHook.dll' })[0].sha256 -eq $mine.Replace('-', ''))
Invoke-Install $r @('-Doctor')
Assert-Run '-Doctor: a fresh install has no problems' 0 '^No problems found\.$'
Put $newer "$r\$mods\ViceHook - Copy.dll"
Put $dummy "$r\$mods\xinput1_4.dll"
Invoke-Install $r @('-Doctor')
Assert-Run '-Doctor: a second ViceHook and the loader in mods are problems' 1 '^2 problem\(s\) found: see above\.$' `
    (@($script:out -match '^  PROBLEM ViceHook - Copy\.dll').Count -eq 1)
Remove-Item -LiteralPath "$r\$mods\ViceHook - Copy.dll", "$r\$mods\xinput1_4.dll"
Invoke-Install $r @('-Toggle', 'ViceMenu.asi')
Assert-Run '-Toggle: ViceMenu.asi turned off' 0 '^  ViceMenu\.asi +turned off \(ViceMenu\.asi\.off\)$' `
    ((Test-Path "$r\$vm.off") -and -not (Test-Path "$r\$vm"))
Invoke-Install $r @('-Doctor')
Assert-Run '-Doctor: a turned-off ViceMenu.asi is said, not a problem' 0 '^  ok +ViceMenu\.asi +turned off$'
# B33: a plugin's manifest. One asks for an export ViceHook hasn't, a newer ViceHook and a tool that isn't there; one
# asks only for what is there; a manifest with no .asi beside it is skipped.
Put $dummy "$r\$mods\Needs.asi"
[IO.File]::WriteAllText("$r\$mods\Needs.manifest.ini", "[plugin]`r`nmin_vicehook = 99.0.0`r`nexports = scriptRegister, noSuchExport`r`ntools = no-such-tool.exe`r`n")
Put $dummy "$r\$mods\Fine.asi"
[IO.File]::WriteAllText("$r\$mods\Fine.manifest.ini", "[plugin]`r`nmin_vicehook = 0.1.0`r`nexports = scriptRegister`r`n")
[IO.File]::WriteAllText("$r\$mods\Alone.manifest.ini", "[plugin]`r`nexports = noSuchExport`r`n")
Invoke-Install $r @('-Doctor')
Assert-Run '-Doctor: a plugin whose manifest needs a missing export, a newer ViceHook and a missing tool is a problem, with each reason' 1 `
    "^  PROBLEM Needs\.asi +won't load: it needs ViceHook 99\.0\.0 or newer \(this is [0-9.]+\); it needs the export noSuchExport, which this ViceHook doesn't have; it needs no-such-tool\.exe, which isn't here" `
    ((@($script:out -match '^  ok +Fine\.asi +has what its manifest needs$').Count -eq 1) -and -not ($script:out -match 'Alone'))
Remove-Item -LiteralPath "$r\$mods\Needs.asi", "$r\$mods\Needs.manifest.ini", "$r\$mods\Fine.asi", "$r\$mods\Fine.manifest.ini", "$r\$mods\Alone.manifest.ini"
Invoke-Install $r @('-Toggle', 'ViceMenu.asi')
Assert-Run '-Toggle: and back on' 0 '^  ViceMenu\.asi +turned on$' ((Test-Path "$r\$vm") -and -not (Test-Path "$r\$vm.off"))
Invoke-Install $r @('-Toggle', '..\x.asi')
Assert-Run '-Toggle: a path is refused' 1 'is not a \.asi or \.dll file name$'
[IO.File]::WriteAllText("$r\$mods\ViceMenu.ini", "[menu]`r`ngod=1`r`n")
[IO.File]::AppendAllText("$r\$vm", 'changed')
Invoke-Install $r @('-Uninstall')
Assert-Run '-Uninstall: the recorded ViceHook.dll removed' 0 '^  ViceHook\.dll +removed$' (-not (Test-Path "$r\$vh"))
Assert-Run '-Uninstall: a file changed since is kept, so are the settings' 0 '^  ViceMenu\.asi +kept: it changed since' `
    ((Test-Path "$r\$vm") -and (Test-Path "$r\$mods\ViceMenu.ini") -and -not (Test-Path "$r\$rec"))

# A way back: ViceMenu.asi held by the game (readable, not writable) after ViceHook.dll was replaced puts the old
# ViceHook.dll back, so the folder keeps a pair that runs together
$r = New-Tree @{ $vh = $fork; $vm = $dummy }
$lock = [IO.File]::Open("$r\$vm", 'Open', 'Read', 'Read')
try { Invoke-Install $r } finally { $lock.Dispose() }
Assert-Run 'way back: ViceMenu.asi in use, so ViceHook.dll is put back as it was' 1 '^  ViceHook\.dll +put back as it was, since a file after it failed$' `
    ((Get-Hash "$r\$vh") -eq (Get-Hash $fork) -and -not (Test-Path "$r\$rec"))

# -Update: a release zip and its .sha256, as GitHub serves them (here as files)
$rel = "$t\release"
New-Item -ItemType Directory -Force -Path "$rel\src\bin" | Out-Null
Copy-Item -LiteralPath "$bin\ViceHook.dll", "$bin\ViceMenu.asi" -Destination "$rel\src\bin"
$relZip = "$rel\ViceHook-9.9.9-windows-x64.zip"
Compress-Archive -Path "$rel\src\*" -DestinationPath $relZip
$sum = (Get-Hash $relZip).Replace('-', '').ToLower()
[IO.File]::WriteAllText("$relZip.sha256", "0000000000000000000000000000000000000000000000000000000000000000 *ViceHook-9.9.9-windows-x64.zip`n")
$r = New-Tree @{ $vh = $fork }
Invoke-Install $r @('-UpdateUrl', ([Uri]$relZip).AbsoluteUri)
Assert-Run '-Update: a download whose SHA-256 is not its .sha256 is not installed' 1 'not installed\. Nothing was changed\.$' `
    ((Get-Hash "$r\$vh") -eq (Get-Hash $fork))
[IO.File]::WriteAllText("$relZip.sha256", "$sum *ViceHook-9.9.9-windows-x64.zip`n")
Invoke-Install $r @('-UpdateUrl', ([Uri]$relZip).AbsoluteUri)
Assert-Run '-Update: checked, then installed' 0 '^Downloaded .*\(SHA-256 checked\): installing it$' `
    ((Get-Hash "$r\$vh") -eq $mine -and (Test-Path "$r\$vm"))
Invoke-Install $r @('-Update', '-Uninstall')
Assert-Run '-Update with -Uninstall: one at a time' 1 '^Give one of '

# vicerpf\ beside bin\ (as in the release zip): copied to %LOCALAPPDATA%\ViceHook\vicerpf for rpfModInstall, and
# taken out by -Uninstall once no mods folder has ViceHook.dll
Put $dummy "$t\vicerpf\vicerpf.exe"
Put $dummy "$t\vicerpf\vicerpf_mods.dll"
$r = New-Tree
$home2 = "$r\LocalAppData\ViceHook\vicerpf"
Invoke-Install $r @('-DryRun')
Assert-Run 'vicerpf, dry run: would be copied' 0 '^vicerpf would be copied to ' (-not (Test-Path $home2))
Invoke-Install $r
Assert-Run 'vicerpf: copied for the game' 0 '^vicerpf copied to .*\(for vicerpf mods installed from in game\)$' `
    ((Test-Path "$home2\vicerpf.exe") -and (Test-Path "$home2\vicerpf_mods.dll") -and -not (Test-Path "$r\$mods\vicerpf_mods.dll"))
Invoke-Install $r @('-Uninstall')
Assert-Run 'vicerpf: -Uninstall removes the copy' 0 '^Removed .*ViceHook\\vicerpf$' (-not (Test-Path $home2))
Remove-Item -LiteralPath "$t\vicerpf" -Recurse -Force

# Other projects in the same layer (D10): VISE and Menyoo DX12 beside the program, GrandTheftMenu and a ScriptHook VI
# fork in mods\. Installing, checking and uninstalling ViceHook leaves every one of their files as it was.
$theirs = 'LocalAppData\victory\xinput1_4.dll', 'LocalAppData\victory\vise_core.dll', 'LocalAppData\victory\vise.ini',
    'LocalAppData\victory\plugins\a.dll', 'LocalAppData\victory\dxgi.dll', 'LocalAppData\victory\MenyooDX12.dll',
    'LocalAppData\victory\menyooStuff\x.xml', "$mods\GTM_Host.dll", "$mods\GTM\plugins\GTM_PC.asi",
    "$mods\shvi\shvi_core.dll", "$mods\shvi\plugins\b.asi"
$put = @{}
foreach ($f in $theirs) { $put[$f] = $vise }
$r = New-Tree $put
$same = { -not @($theirs | Where-Object { -not (Test-Path "$r\$_") -or (Get-Hash "$r\$_") -ne (Get-Hash $vise) }).Count }
Invoke-Install $r
Assert-Run 'other projects beside it: ViceHook added' 0 '^  ViceHook\.dll +added$' ((& $same) -and (Test-Path "$r\$vh"))
Assert-Run 'other projects beside it: VISE is named and left as it is' 0 '^VISE is installed in .*: left as it is\.'
Invoke-Install $r @('-Doctor')
Assert-Run 'other projects beside it: -Doctor changes none of their files' $script:code '.' (& $same)
Invoke-Install $r @('-Uninstall')
Assert-Run 'other projects beside it: -Uninstall removes only ViceHook' 0 '^  ViceHook\.dll +removed$' ((& $same) -and -not (Test-Path "$r\$vh"))

# Two Lua mods in one run, as install.bat hands them over (-File: a.zip,b.zip is one string)
$r = New-Tree @{ $vh = "$bin\ViceHook.dll"; $vm = "$bin\ViceMenu.asi" }
$one = New-Zip "$t\one.zip" @{ 'scripts/one/main.lua' = 'vh.log("one")' }
$two = New-Zip "$t\two.zip" @{ 'scripts/two/main.lua' = 'vh.log("two")' }
Invoke-Install $r @('-Mod', "$one,$two", '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run 'two Lua mods in one run (-Mod a.zip,b.zip through install.bat): both installed' 0 '.' `
    ((Test-Path "$r\$mods\scripts\one\main.lua") -and (Test-Path "$r\$mods\scripts\two\main.lua"))

# K3: Kerosene, the default menu. Fake releases as GitHub's API gives them (here as files): the larp and
# victory-darner zips with Ashton's ViceHook.dll, loader and SDL3 beside Kerosene's files, and a SHA256SUMS file.
function New-KeroRelease([string]$name, [hashtable]$extra = @{}, [string]$zipName = 'Kerosene-9.9.9-victory-darner.zip', [switch]$BadHash) {
    $d = "$t\kero-$name"
    New-Item -ItemType Directory -Force -Path $d | Out-Null
    $entries = @{ 'mods/Kerosene.asi' = 'kerosene plugin'; 'mods/Kerosene/items.txt' = 'items'; 'mods/Kerosene/themes/a.ini' = 'theme'
                  'mods/ViceHook.dll' = "Ashton's ViceHook"; 'bin/xinput1_4.dll' = 'his loader'; 'sdl3/SDL3.dll' = 'sdl'; 'install.bat' = 'x' }
    foreach ($k in $extra.Keys) { $entries[$k] = $extra[$k] }
    $zip = New-Zip "$d\$zipName" $entries
    $sum = if ($BadHash) { '0' * 64 } else { (Get-Hash $zip).Replace('-', '').ToLower() }
    [IO.File]::WriteAllText("$d\Kerosene-9.9.9-SHA256SUMS.txt", "$sum  $zipName`n")
    $rel = @{ tag_name = 'v9.9.9'; prerelease = $false; draft = $false; assets = @(
        @{ name = $zipName; browser_download_url = ([Uri]$zip).AbsoluteUri },
        @{ name = 'Kerosene-9.9.9-SHA256SUMS.txt'; browser_download_url = ([Uri]"$d\Kerosene-9.9.9-SHA256SUMS.txt").AbsoluteUri }) }
    [IO.File]::WriteAllText("$d\release.json", ($rel | ConvertTo-Json -Depth 4))
    ([Uri]"$d\release.json").AbsoluteUri
}
$kOnly = { param($r) (Test-Path "$r\$mods\Kerosene.asi") -and (Test-Path "$r\$mods\Kerosene\themes\a.ini") -and (Get-Hash "$r\$vh") -eq $mine -and
    -not (Test-Path "$r\$vm") -and -not (Test-Path "$r\$mods\xinput1_4.dll") -and -not (Test-Path "$r\$mods\SDL3.dll") -and -not (Test-Path "$r\$mods\sdl3") }
$noK = { param($r) (Test-Path "$r\$vm") -and -not (Test-Path "$r\$mods\Kerosene.asi") -and -not (Test-Path "$r\$mods\Kerosene") }
$good = New-KeroRelease 'good'
$r = New-Tree
Invoke-Install $r @('-KeroseneUrl', $good, '-NoPrompt')
Assert-Run 'Kerosene: the default, checked, only Kerosene.asi and its folder copied' 0 '^Kerosene v9\.9\.9 from github\.com/ACDevkit/Kerosene \(Kerosene-9\.9\.9-victory-darner\.zip, SHA-256 checked\)$' (& $kOnly $r)
Assert-Run 'Kerosene: recorded for -Uninstall' 0 '.' ((Get-Content -Raw "$r\$mods\ViceHook-installed.json") -match '"kerosene":\s+"9\.9\.9"')
Invoke-Install $r @('-KeroseneUrl', $good, '-Doctor')
Assert-Run 'Kerosene: -Doctor names it' 0 '^  ok +Kerosene\.asi +Kerosene v9\.9\.9 \(install\.bat put it here\)$'
Invoke-Install $r @('-Uninstall')
Assert-Run 'Kerosene: -Uninstall removes it and its folder' 0 '^  Kerosene\.asi +removed$' (-not (Test-Path "$r\$mods\Kerosene.asi") -and -not (Test-Path "$r\$mods\Kerosene"))
$fallbacks = [ordered]@{
    'bad hash' = New-KeroRelease 'bad' -BadHash
    'wrong name' = New-KeroRelease 'name' -zipName 'Kerosene-9.9.9-windows.zip'
    'a path that leaves its folder' = New-KeroRelease 'trav' @{ 'mods/Kerosene/../../evil.asi' = 'evil' }
    'offline' = ([Uri]"$t\kero-none\release.json").AbsoluteUri
}
foreach ($c in $fallbacks.Keys) {
    $r = New-Tree
    Invoke-Install $r @('-KeroseneUrl', $fallbacks[$c], '-NoPrompt')
    Assert-Run "Kerosene, $c`: ViceMenu installed instead" 0 '^Kerosene was not installed: .*\. ViceMenu is installed instead\.$' `
        ((& $noK $r) -and -not @(Get-ChildItem -Recurse -LiteralPath $r -Filter evil.asi).Count)
}
# A plain update keeps ViceMenu (and Lua mods); -Menu Kerosene turns it off, -Menu ViceMenu back on
$r = New-Tree @{ $vh = "$bin\ViceHook.dll"; $vm = "$bin\ViceMenu.asi"; "$mods\ViceMenu.ini" = $dummy }
Invoke-Install $r @('-KeroseneUrl', $good, '-NoPrompt')
Assert-Run 'Kerosene: an update of a folder with ViceMenu keeps ViceMenu' 0 '^  ViceMenu\.asi +already this version$' (& $noK $r)
Invoke-Install $r @('-KeroseneUrl', $good, '-Menu', 'Kerosene')
Assert-Run 'Kerosene: -Menu Kerosene turns ViceMenu off, settings kept' 0 '^  ViceMenu\.asi +turned off \(ViceMenu\.asi\.off\)$' `
    ((& $kOnly $r) -and (Test-Path "$r\$vm.off") -and (Test-Path "$r\$mods\ViceMenu.ini"))
Invoke-Install $r @('-KeroseneUrl', $good, '-NoPrompt')
Assert-Run 'Kerosene: an update of a folder with Kerosene keeps Kerosene' 0 '^  Kerosene +v9\.9\.9, already this version$' (& $kOnly $r)
Invoke-Install $r @('-Menu', 'ViceMenu')
Assert-Run 'Kerosene: -Menu ViceMenu turns ViceMenu back on' 0 '^  ViceMenu\.asi +turned on$' ((Test-Path "$r\$vm") -and -not (Test-Path "$r\$vm.off"))

# The mod list (-ListMods, -FromList): a made-up list on this PC naming zips beside it. A Lua mod zip goes in as -Mod
# would; a plain .asi zip by its entry's copy rules, recorded so -RemoveMod takes it out. A wrong size or SHA-256, a
# download that isn't a GitHub release file, a copy rule onto ViceHook.dll and an unknown id change nothing.
$ld = "$t\list"
New-Item -ItemType Directory -Force -Path $ld | Out-Null
function Get-FileSha([string]$p) { (Get-Hash $p).Replace('-', '').ToLower() }
$luaZip = New-Zip "$ld\clock.zip" @{ 'scripts/clock/main.lua' = 'vh.log("clock")' }
$wheelZip = New-Zip "$ld\wheel.zip" @{ 'README.md' = 'read me'; 'mods/Wheel.asi' = 'the wheel plugin'; 'mods/Wheel/config.ini' = 'size=1'; 'mods/Wheel/art/a.png' = 'png' }
$badZip = New-Zip "$ld\hook.zip" @{ 'mods/Hook.asi' = 'a plugin'; 'mods/ViceHook.dll' = 'a ViceHook of its own' }
$slashZip = New-Zip "$ld\morph.zip" @{ 'mods\Morph.asi' = 'a plugin zipped with \ between folders'; 'mods\Morph.png' = 'png' }
function New-ListEntry([string]$id, [string]$file, $copy = $null, [string]$url = '', [string]$sha = '', [long]$size = 0) {
    $e = [ordered]@{ id = $id; name = "The $id mod"; author = 'someone'; repo = "someone/$id"; version = '1.0.0'; summary = "what $id does"
                     url = $(if ($url) { $url } else { Split-Path $file -Leaf }); size = $(if ($size) { $size } else { (Get-Item $file).Length })
                     sha256 = $(if ($sha) { $sha } else { Get-FileSha $file }) }
    if ($copy) { $e.copy = $copy }
    $e
}
$listDoc = [ordered]@{ schema = 1; updated = '2026-12-18'; mods = @(
    (New-ListEntry 'clock' $luaZip),
    (New-ListEntry 'wheel' $wheelZip @(@{ from = 'mods/Wheel.asi'; to = 'Wheel.asi' }, @{ from = 'mods/Wheel/'; to = 'Wheel/' })),
    (New-ListEntry 'badhash' $luaZip -sha ('0' * 64)),
    (New-ListEntry 'faraway' $luaZip -url 'https://example.com/clock.zip'),
    (New-ListEntry 'hook' $badZip @(@{ from = 'mods/'; to = '' })),
    (New-ListEntry 'morph' $slashZip @(@{ from = 'mods/Morph.asi'; to = 'Morph.asi' }, @{ from = 'mods/Morph.png'; to = 'Morph.png' }))) }
$listFile = "$ld\list.json"
[IO.File]::WriteAllText($listFile, ($listDoc | ConvertTo-Json -Depth 5))
$lst = @('-ListUrl', $listFile, '-NoPrompt', '-GameProcess', 'no-such-game')

$r = New-Tree
Invoke-Install $r (@('-ListMods') + $lst)
Assert-Run 'mod list: -ListMods shows every entry and changes nothing' 0 '^  wheel +The wheel mod 1\.0\.0 by someone: what wheel does$' `
    (@($script:out -match '^  (clock|wheel|badhash|faraway|hook|morph) ').Count -eq 6 -and -not (Test-Path "$r\$vh"))
Invoke-Install $r (@('-FromList', 'clock') + $lst)
Assert-Run 'mod list: a Lua mod zip from the list goes in as -Mod would, size and SHA-256 checked' 0 '^The clock mod 1\.0\.0 by someone, from the mod list: clock\.zip \(size and SHA-256 checked' `
    ((Test-Path "$r\$mods\scripts\clock\main.lua") -and -not (Test-Path "$r\$vh"))
Invoke-Install $r (@('-FromList', 'wheel') + $lst)
Assert-Run 'mod list: a plain .asi zip by its copy rules, the config folder beside it, a record' 0 '^  Wheel\.asi +added \(not checked by ViceHook' `
    ((Test-Path "$r\$mods\Wheel.asi") -and (Test-Path "$r\$mods\Wheel\config.ini") -and (Test-Path "$r\$mods\Wheel\art\a.png") -and
     -not (Test-Path "$r\$mods\README.md") -and ([IO.File]::ReadAllText("$r\$mods\ViceHook-mods\wheel.json") -match 'config\.ini'))
[IO.File]::WriteAllText("$r\$mods\Wheel\config.ini", 'size=2')  # the player's own change: kept
Invoke-Install $r @('-RemoveMod', 'wheel', '-NoPrompt', '-GameProcess', 'no-such-game')
Assert-Run 'mod list: -RemoveMod takes the .asi and its files out, keeps a changed file' 0 '^  Wheel +1 file removed, 1 kept \(changed since\)$' `
    (-not (Test-Path "$r\$mods\Wheel.asi") -and -not (Test-Path "$r\$mods\Wheel\art") -and (Test-Path "$r\$mods\Wheel\config.ini"))
$r = New-Tree
Invoke-Install $r (@('-FromList', 'morph') + $lst)
Assert-Run 'mod list: a zip that has \ between folders (made on Windows) matches its copy rules' 0 '^  Morph\.asi +added' `
    ((Test-Path "$r\$mods\Morph.asi") -and (Test-Path "$r\$mods\Morph.png"))
foreach ($c in @(
    @{ id = 'badhash'; what = 'a download that is not the approved file'; pat = '^badhash: the download is not the file the list approved' },
    @{ id = 'faraway'; what = 'a download that is not a GitHub release file'; pat = '^faraway: its download is not a GitHub release file' },
    @{ id = 'hook'; what = 'a copy rule that would put ViceHook.dll in the mods folder'; pat = '^hook: it would put ViceHook\.dll in the mods folder' },
    @{ id = 'nothere'; what = 'an id the list does not have'; pat = '^nothere is not in the mod list' })) {
    $r = New-Tree
    Invoke-Install $r (@('-FromList', $c.id) + $lst)
    Assert-Run "mod list: $($c.what) is refused, nothing changed" 1 $c.pat (-not (Test-Path "$r\$mods\ViceHook-mods") -and -not (Test-Path "$r\$vh"))
}

if ($fails) { Write-Host "FAIL: $fails (the trees are in $t)"; exit 1 }
Remove-Item -LiteralPath $t -Recurse -Force
Write-Host 'PASS'
