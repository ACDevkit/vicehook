# Installs or updates ViceHook in the mods folder of every layer on this PC: VIctory (and its forks), darner, larp
# and VODKA. Double-click install.bat, or run: powershell -ExecutionPolicy Bypass -File install.ps1
#
# It copies the .dll and .asi files from the bin folder beside it (ViceHook.dll, ViceMenu.asi) into each mods folder.
# Nothing else in the folder is touched: ViceMenu.ini (your settings) and other mods stay. A layer that isn't
# installed is skipped. At the end it lists the folders it changed.
#
# The ViceHook.dll already in a folder is read (never loaded) and known by its SHA-256 or by its exports:
#   an older official ViceHook   replaced
#   another project's build      replaced (ACDevkit's fork, which Kerosene and others ship; VISE's shim; a rebuild),
#                                naming the mod that probably put it there
#   a newer ViceHook             kept, and the ViceMenu.asi beside it too
#   not ViceHook at all          the folder is left as it is (another mod with the same file name)
#   another project's build,     the folder is left as it is: Leonida Undead needs that ViceHook.dll
#   beside ZombieMode.asi
# -Replace replaces those last three too. A replaced file that isn't an official build (an unknown ViceMenu.asi too)
# is first copied to the ViceHook-backup folder beside the mods folder, and left as it is when that copy can't be
# made. A file turned off in VODKA's launcher (<file>.disabled or <file>.off beside it) is not added again.
#
# Where it looks:
#   VIctory  %LOCALAPPDATA%\victory\mods (once the game has run under VIctory)
#   darner   %DARNER_HOME%\mods, else %LOCALAPPDATA%\darner\mods
#   larp     %LOCALAPPDATA%\larp\mods, %LARP_MODS_DIR%, and the mods folders beside each larp.exe it finds and
#            beside its bin folder
#   VODKA    %LARP_MODS_DIR%, %LOCALAPPDATA%\VODKA\mods, the launcher's extra mods folder (in
#            %APPDATA%\app.skuza.vodka\launcher-config.json), and the mods folder beside each vodka.exe it finds
# larp and VODKA run the first ViceHook.dll in those folders, so of one larp's or VODKA's folders only those that
# already hold ViceHook (or a ViceMenu.ini) are updated; with none, a new install goes to the first larp loads, or to
# the one beside vodka.exe.
# larp.exe and vodka.exe are looked for on every fixed drive and in your user folder, up to -Depth folders deep (it
# can take a minute); a copy with no mods folder beside it (or beside its bin folder) is skipped, and named.
#
# Lua mods: install.bat -Mod <mod.zip> [-Mod <other.zip>] puts each mod (a zip made by a mod's tools\package.ps1:
# every file under scripts/<id>/) into scripts\<id>\ of every mods folder, and nothing else. Files the mod saved
# there (its settings, a garage) stay; the mod's own files are replaced.
#
# Options:
#   -Mod <zips>              install these Lua mods instead of ViceHook
#   -DryRun                  only say what it would do: the same lines and exit code as a real run, unless a copy
#                            fails there for a reason it can't see without writing (no access, a full disk, a
#                            read-only file in use)
#   -Replace                 also replace a newer ViceHook, a ViceHook.dll that isn't ViceHook, and Leonida Undead's
#   -ModsFolder <folders>    also install into these folders
#   -SearchRoot <folders>    look for larp.exe and vodka.exe here instead
#   -Depth <n>               how deep to look (default 5)
#   -LocalAppData, -AppData, -DarnerHome, -LarpModsDir   in place of those variables
[CmdletBinding()]
param(
    [string[]]$Mod = @(),
    [switch]$DryRun,
    [switch]$Replace,
    [string[]]$ModsFolder = @(),
    [string[]]$SearchRoot,
    [int]$Depth = 5,
    [string]$LocalAppData = $env:LOCALAPPDATA,
    [string]$AppData = $env:APPDATA,
    [string]$DarnerHome = $env:DARNER_HOME,
    [string]$LarpModsDir = $env:LARP_MODS_DIR,
    [string]$From  # the release's bin folder; default: the one beside this script
)
$ErrorActionPreference = 'Stop'
if (-not $From) { $From = Join-Path $PSScriptRoot 'bin' }  # Windows PowerShell 5.1 has no $PSScriptRoot in param defaults

# bin\ViceHook.dll and bin\ViceMenu.asi of every official release zip, by SHA-256
$official = @{
    '9b435f17e553fa431327961f1673b3838f9caf12c49714b34029a0fd33cd3ee2' = 'ViceHook.dll 0.1.0'
    'fc8b3e9a375aa49236413c5a85a8488235b365f9908f0713873936ffcdf027b1' = 'ViceMenu.asi 0.1.0'
    'ba0123aa4eeb9c6dc11f0a5864d8af26f2da8e8da6649bec1eae2dd69b02ec80' = 'ViceHook.dll 0.2.0'
    'f5f500cc64ac0322c7205643188ea15aa93c76a62dcaa310742c4356727ac2cd' = 'ViceMenu.asi 0.2.0'
    '068737807e3f01cc96bb34fc6aaede4d74f26557ef607dcc5355ce078e39aab8' = 'ViceHook.dll 0.3.0'
    '9e52f76ec8842bfad2e73bed20b36011ca909554e0db19803b4b505c3d894205' = 'ViceMenu.asi 0.3.0'
    '2e711999c30252f9b89c1d08c594db6b117650cb01f24e6a6bda2b07908edfc9' = 'ViceHook.dll 0.3.1'
    'b74c134420d2214f0e2d90fa9bb057aa7ba90d399a028d4e0dcea40799ac7246' = 'ViceMenu.asi 0.3.1'
    'a3baf57ebe495979ee49126096110a0f1bd1db4a056108f329834700ab0981c3' = 'ViceHook.dll 0.3.2'
    '71e12e224199881fa0dd58a142f7ac21f846f71077acde598cf4995b1c917ebe' = 'ViceMenu.asi 0.3.2'
    'c6e9af5eed1462cee1ee4cd086648869287497785a5ddd7ceb9e34a8d808770e' = 'ViceHook.dll 0.4.0'
    'ea6ef1aa0879337c329e9fa2e2e4ae07ad7f7f12feb2e89dae9cf5928063ad68' = 'ViceMenu.asi 0.4.0'
    'd6ac27e0499e0d890aaaa472f610ef471f5fbc3597494dbae69de6dba922e868' = 'ViceHook.dll 0.5.0'
    '0bc6e7d77250ef271e96346ba71739b916635ed8e7039ca6a33136667c8dea52' = 'ViceMenu.asi 0.5.0'
    '6b2a1ce4b299d6d0c012e007afc63cbc9e0bde237807f15c5b7e0c86d772c8f0' = 'ViceHook.dll 0.5.1'
    'e7235e86a3f2018db7eaff2f883f46c1f36a8a548168e54cdd4feab9c3451739' = 'ViceMenu.asi 0.5.1'
    'd571aabb9c8a4484b10b4f12c00e023dba1fb975e47dbe9b6ac34bfc93e2c284' = 'ViceHook.dll 0.6.0'
    'f8f5d88bf899ed2e661047bb20d49787efb8695ca543e9d066da4fa7761ac7bb' = 'ViceMenu.asi 0.6.0'
    '81adb1532212907b597b9acc150198626749b0fdee0d7ed48809e774a687f86c' = 'ViceHook.dll 0.6.1'
    'f89b8c04c1fa81b3ed71c918becbfe9962d768bb1b6d5c6a065e4e4a6119d5dc' = 'ViceMenu.asi 0.6.1'
    '09a195f4ca558cf93ac284f2efb161a5bd6958c11a4fde89c2e689f049151541' = 'ViceHook.dll 0.9.0'
    '79bcddb8c42eddfab84b9ce0a6b821bde4d10cd8086d9486314fc03469899492' = 'ViceMenu.asi 0.9.0'
    'c9ae4e5ced8bfedee8fc0d67368f4afb9c897617d7a53eb7aa0c94e45fbcf7ea' = 'ViceHook.dll 0.9.1'
    '426dd66b044658fd442bd3ede30814c69459650349499201bbd20327bbdf79de' = 'ViceMenu.asi 0.9.1'
    'cff9d6d2a8a3e9999db6e93fe8c7d5f8e27f4dbb9f1ccacd666eaac42fa960bf' = 'ViceHook.dll 0.10.0'
    'a3ba4a9fc2ba8653cb9dd162f6d7d61c78aabeb86baa28b32fe8c7b4d1ff9552' = 'ViceMenu.asi 0.10.0'
    '12ac223233cce38eee97a0dc7c6c48bf5e71544c02b370b1b7abf786e55c2e32' = 'ViceHook.dll 0.10.1'
    '659bb6c4c77180221fc17cf387d4f323c910ef39299521c6c76aab950f0f8ee7' = 'ViceMenu.asi 0.10.1'
}

# Mods that ship their own ViceHook.dll, by the plugin they put beside it
$owners = @{
    'Kerosene.asi' = 'Kerosene'; 'Riptide.asi' = 'Riptide'; 'CookieTrainer.asi' = 'Cookie Trainer'
    'LeonidaTools.asi' = 'LeonidaTools'; 'MangoMenu.asi' = 'MangoMenu'; 'SunBurn.asi' = 'SunBurn'
    'ZombieMode.asi' = 'Leonida Undead'; 'vimp.asi' = 'VI-MP'; 'WorkshopTrainer.asi' = 'WorkshopVI Trainer'
    'DopeMod.asi' = 'DopeMOD'; 'radio-subtitles.asi' = 'radio-subtitles'; 'ViceHA.asi' = 'ViceHA'
}

# Uppercase hex, as Get-FileHash gives it. Not Get-FileHash itself: Windows PowerShell started from a PowerShell 7
# prompt inherits 7's module path, and then has no Get-FileHash.
function Get-Sha256([byte[]]$bytes) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-', '') } finally { $sha.Dispose() }
}

# A file's bytes; $null when it isn't there or can't be read
function Read-Bytes([string]$path) { try { , [IO.File]::ReadAllBytes($path) } catch { $null } }

# The export names of a 64-bit DLL, and the version its getHookVersion returns when that is mov eax, imm32; ret, as in
# every ViceHook build (else 'unknown'). Read from the bytes, since loading a ViceHook.dll starts it. $null when the
# bytes aren't such a DLL; never throws.
function Get-PeInfo([byte[]]$b) {
    function U32($at) { [BitConverter]::ToUInt32($b, $at) }
    function Off($rva) {  # where an RVA is in the file, through the section table
        for ($s = $sections; $s -lt $sections + 40 * [BitConverter]::ToUInt16($b, $pe + 6); $s += 40) {
            $va = U32 ($s + 12)
            if ($rva -ge $va -and $rva -lt $va + [Math]::Max((U32 ($s + 8)), (U32 ($s + 16)))) { return $rva - $va + (U32 ($s + 20)) }
        }
        throw "RVA $rva is in no section"
    }
    try {
        $pe = U32 0x3C
        if ([BitConverter]::ToUInt16($b, 0) -ne 0x5A4D -or (U32 $pe) -ne 0x4550 -or [BitConverter]::ToUInt16($b, $pe + 24) -ne 0x20B) { return $null }
        $sections = $pe + 24 + [BitConverter]::ToUInt16($b, $pe + 20)
        $info = [pscustomobject]@{ Names = @(); Version = 'unknown' }
        if (-not (U32 ($pe + 136))) { return $info }  # no export table
        $dir = Off (U32 ($pe + 136))
        $funcs = Off (U32 ($dir + 28)); $names = Off (U32 ($dir + 32)); $ords = Off (U32 ($dir + 36))
        for ($i = 0; $i -lt (U32 ($dir + 24)); $i++) {
            $at = Off (U32 ($names + 4 * $i))
            $info.Names += [Text.Encoding]::ASCII.GetString($b, $at, [Array]::IndexOf($b, [byte]0, $at) - $at)
            if ($info.Names[-1] -ne 'getHookVersion') { continue }
            $code = Off (U32 ($funcs + 4 * [BitConverter]::ToUInt16($b, $ords + 2 * $i)))
            if ($b[$code] -eq 0xB8 -and $b[$code + 5] -eq 0xC3) {
                $v = U32 ($code + 1)
                $info.Version = '{0}.{1}.{2}' -f ($v -shr 16), (($v -shr 8) -band 255), ($v -band 255)
            }
        }
        $info
    } catch { $null }
}

# Keeps a copy of a file about to be replaced in the backup folder $bak. A file kept there before is not copied again;
# another file of the same name gets the time in its name, then -2, -3... It never writes over a file there (mods
# folders can share a backup folder), and throws when it can't make the copy, which a dry run checks as far as it can
# without writing. Returns where the copy is.
function Backup-File([string]$bak, [string]$name, [byte[]]$bytes) {
    $hash = Get-Sha256 $bytes
    if (Test-Dir $bak) {
        foreach ($k in @(Get-ChildItem -LiteralPath $bak -File)) {
            $kb = Read-Bytes $k.FullName
            if ($null -ne $kb -and (Get-Sha256 $kb) -eq $hash) { return $k.FullName }
        }
    }
    elseif (Test-Path -LiteralPath $bak) { throw "$bak is a file" }
    $to = Join-Path $bak $name
    $stem = '{0}-{1:yyyyMMdd-HHmmss}' -f [IO.Path]::GetFileNameWithoutExtension($name), [DateTime]::Now
    for ($n = 1; Test-Path -LiteralPath $to; $n++) {
        $to = Join-Path $bak ('{0}{1}{2}' -f $stem, $(if ($n -gt 1) { "-$n" }), [IO.Path]::GetExtension($name))
    }
    if (-not $DryRun) {
        if (-not (Test-Dir $bak)) { New-Item -ItemType Directory -Path $bak | Out-Null }
        $s = [IO.File]::Open($to, 'CreateNew', 'Write')  # throws, rather than write over a file made since
        try { $s.Write($bytes, 0, $bytes.Length) } finally { $s.Dispose() }
    }
    $to
}

Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$mods = @()
foreach ($z in $Mod) {
    if (-not (Test-Path -LiteralPath $z -PathType Leaf)) { Write-Host "No file $z"; exit 1 }
    $full = (Resolve-Path -LiteralPath $z).Path
    $zip = [IO.Compression.ZipFile]::OpenRead($full)
    try { $names = @($zip.Entries | Where-Object { $_.Name } | ForEach-Object { $_.FullName }) } finally { $zip.Dispose() }
    $ids = @($names | ForEach-Object { if ($_ -match '^scripts/([A-Za-z0-9_-]+)/[^:\\]+$') { $Matches[1] } else { '' } } | Sort-Object -Unique)
    $bad = $ids.Count -ne 1 -or -not $ids[0] -or ($names -notcontains "scripts/$($ids[0])/main.lua") -or
           @($names | Where-Object { $_ -match '(^|/)\.\.(/|$)' }).Count
    if ($bad) { Write-Host "$z is not a Lua mod zip (every file under scripts/<id>/, with scripts/<id>/main.lua)"; exit 1 }
    $mods += [pscustomobject]@{ Path = $full; Id = $ids[0]; Count = $names.Count }
}

$files = @()
$new = @{}         # file name -> SHA-256 of the file in bin\
$mine = 'unknown'  # the version of bin\ViceHook.dll
if (-not $mods) {
    # ViceHook.dll first: the files built for it wait when it can't be replaced
    $files = @(Get-ChildItem -LiteralPath $From -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -in '.dll', '.asi' } |
               Sort-Object { $_.Name -ne 'ViceHook.dll' })
    if (-not ($files | Where-Object { $_.Name -eq 'ViceHook.dll' })) {
        Write-Host "No ViceHook.dll in $From`: run this from the unzipped ViceHook release."
        exit 1
    }
    foreach ($f in $files) {
        $b = [IO.File]::ReadAllBytes($f.FullName)
        $new[$f.Name] = Get-Sha256 $b
        if ($f.Name -eq 'ViceHook.dll' -and ($pe = Get-PeInfo $b)) { $mine = $pe.Version }
    }
}
# The versions ViceHook was released as, and this one: a build reporting one of them with another hash is a rebuild
$versions = @($official.Values | ForEach-Object { ($_ -split ' ')[1] }) + $mine

$targets = [ordered]@{}  # mods folder -> the layers that use it
function Add-Target([string]$layer, [string]$mods) {
    $full = [IO.Path]::GetFullPath($mods).TrimEnd('\')
    if (-not $targets.Contains($full)) { $targets[$full] = @() }
    if ($targets[$full] -notcontains $layer) { $targets[$full] += $layer }
}

function Test-Dir([string]$path) { $path -and (Test-Path -LiteralPath $path -PathType Container) }

# One larp's or VODKA's mods folders, the one a new install goes to first. It runs the first ViceHook.dll it meets, so
# only the folders that already hold ViceHook are updated: a new copy in a folder it loads earlier would run instead,
# without the ViceMenu.ini, scripts\ and ViceHook.ini beside the user's.
function Add-Order([string]$layer, [string[]]$order) {
    $order = @($order | Where-Object { $_ })
    if (-not $order) { return }
    $has = @($order | Where-Object { [IO.File]::Exists("$_\ViceHook.dll") -or [IO.File]::Exists("$_\ViceMenu.ini") })
    foreach ($m in @(if ($has) { $has } else { $order[0] })) {
        $label = if ($m -eq $extra) { "VODKA (launcher's extra mods folder)" } elseif ($m -eq $lmd) { 'larp / VODKA (LARP_MODS_DIR)' } else { $layer }
        Add-Target $label $m
    }
}
# ACDevkit's xinput1_4.dll, which logs to ViceHookLoader.log
function Write-LoaderNote([string]$dir) {
    $loader = Read-Bytes (Join-Path $dir 'xinput1_4.dll')
    if ($null -ne $loader -and [Text.Encoding]::Unicode.GetString($loader).Contains('ViceHookLoader.log')) {
        Write-Host "$dir\xinput1_4.dll is the ViceHook loader that Kerosene and other mods ship. It loads mods\ViceHook.dll, so it starts this ViceHook as well."
    }
}

# VODKA's launcher gives the vodka.exe it starts an extra mods folder (as LARP_MODS_DIR), which VODKA loads first
$extra = $null
$config = if (Test-Dir $AppData) { Join-Path $AppData 'app.skuza.vodka\launcher-config.json' }
if ($config -and [IO.File]::Exists($config)) {
    try {
        $extra = ([IO.File]::ReadAllText($config) | ConvertFrom-Json).paths.modsDir
        if (-not ($extra -and [IO.Path]::IsPathRooted($extra) -and (Test-Dir $extra))) { $extra = $null }
    } catch { $extra = $null; Write-Host "Could not read $config, so VODKA's extra mods folder (if it has one) is left out." }
}
$lmd = if (Test-Dir $LarpModsDir) { $LarpModsDir }  # larp and VODKA load it too
$larpHome = $null  # larp's own mods folder, the last in every larp.exe's order
$vodkas = 0
if (Test-Dir $LocalAppData) {
    if (Test-Dir (Join-Path $LocalAppData 'victory')) { Add-Target 'VIctory' (Join-Path $LocalAppData 'victory\mods') }
    if (-not (Test-Dir $DarnerHome) -and (Test-Dir (Join-Path $LocalAppData 'darner'))) {
        Add-Target 'darner' (Join-Path $LocalAppData 'darner\mods')
    }
    if (Test-Dir (Join-Path $LocalAppData 'larp')) { $larpHome = Join-Path $LocalAppData 'larp\mods' }
    # VODKA's setup installs it here, where the search below doesn't look (it skips AppData). VODKA loads the extra
    # folder first; a new install goes beside vodka.exe, where Kerosene's loader looks too.
    if ([IO.File]::Exists((Join-Path $LocalAppData 'VODKA\vodka.exe'))) {
        Add-Order 'VODKA' (Join-Path $LocalAppData 'VODKA\mods'), $extra, $lmd
        Write-LoaderNote (Join-Path $LocalAppData 'VODKA')
        $vodkas++
    }
}
if (Test-Dir $DarnerHome) { Add-Target 'darner' (Join-Path $DarnerHome 'mods') }

# larp.exe and vodka.exe: a breadth-first walk, skipping system folders and links.
if (-not $SearchRoot) {
    $SearchRoot = @([IO.DriveInfo]::GetDrives() | Where-Object { $_.DriveType -eq 'Fixed' -and $_.IsReady } |
                    ForEach-Object { $_.RootDirectory.FullName }) + @($env:USERPROFILE)
}
$skip = @('Windows', '$Recycle.Bin', 'System Volume Information', 'ProgramData', 'AppData', 'node_modules', '.git')
Write-Host "Looking for larp.exe and vodka.exe in $($SearchRoot -join ', ') (up to $Depth folders deep; this can take a minute)..."
$skipped = @()
$larps = @()  # the folders a larp.exe is in
$seen = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
$queue = New-Object 'System.Collections.Generic.Queue[object]'
foreach ($r in $SearchRoot) { if (Test-Dir $r) { $queue.Enqueue(@([IO.Path]::GetFullPath($r), 0)) } }
while ($queue.Count) {
    $dir, $d = $queue.Dequeue()
    if (-not $seen.Add($dir)) { continue }
    foreach ($name in 'larp.exe', 'vodka.exe') {
        $exe = Join-Path $dir $name
        if (-not [IO.File]::Exists($exe)) { continue }
        $layer = if ($name -eq 'vodka.exe') { 'VODKA' } else { 'larp' }
        # The mods folder beside the exe and, for an exe in bin\ (larp's layout), the one beside bin\, which larp loads
        # first. Only where that mods folder exists: copies of the exe (backups, build folders) have none.
        $beside = @(Join-Path $dir 'mods')
        if ((Split-Path $dir -Leaf) -eq 'bin') { $beside = @(Join-Path (Split-Path $dir) 'mods') + $beside }
        $beside = @($beside | Where-Object { Test-Dir $_ })
        if ($layer -eq 'VODKA') { Add-Order $layer ($beside + $extra + $lmd); $vodkas++ } else { Add-Order $layer ($beside + $larpHome + $lmd) }
        if (-not $beside) { $skipped += "$layer at $exe (no mods folder beside it)" }
        Write-LoaderNote $dir
        if ($layer -eq 'larp') {
            $larps += $dir
            if ([IO.File]::Exists((Join-Path $dir 'ViceHook.dll'))) {
                Write-Host "Warning: $dir\ViceHook.dll, beside larp.exe (where Riptide puts it), can load instead of the one in mods: move it out of that folder."
            }
        }
    }
    if ($d -ge $Depth) { continue }
    try {
        foreach ($sub in [IO.Directory]::EnumerateDirectories($dir)) {
            $leaf = Split-Path $sub -Leaf
            if ($skip -contains $leaf -or ([IO.File]::GetAttributes($sub) -band [IO.FileAttributes]::ReparsePoint)) { continue }
            $queue.Enqueue(@($sub, ($d + 1)))
        }
    } catch { }  # a folder this user can't read
}
if ($larpHome -and -not $larps) { Add-Order 'larp' $larpHome, $lmd }
if ($extra -and -not $vodkas) { Add-Order 'VODKA' $extra, $lmd }
if ($lmd -and -not ($larpHome -or $larps -or $extra -or $vodkas)) { Add-Target 'larp / VODKA (LARP_MODS_DIR)' $lmd }
foreach ($m in $ModsFolder) { Add-Target 'given' $m }
foreach ($s in $skipped) { Write-Host "Skipped ${s}: make that folder, or name it with -ModsFolder" }
if ($files -and -not $larps -and (Test-Dir $LocalAppData) -and (Test-Dir (Join-Path $LocalAppData 'larp'))) {
    Write-Host "No larp.exe found. larp loads the mods folders beside its program first: if a mod put a ViceHook.dll there, run install.bat -ModsFolder <that folder>."
}

if (-not $targets.Count) {
    Write-Host ""
    Write-Host "No layer found. Run the game once under your layer, or name the mods folder: install.bat -ModsFolder <folder>"
    exit 1
}

$row = '  {0,-16} {1}'
$changed = @()
$failed = 0
$newer = $false  # a folder keeps a newer ViceHook
$kept = @()      # folders kept as they are, with a ViceHook.dll the new ViceMenu.asi can't run on
foreach ($dir in @($targets.Keys)) {
    Write-Host ""
    Write-Host "$($targets[$dir] -join ', '): $dir"
    $did = $false
    if (-not (Test-Dir $dir) -and -not $DryRun) { New-Item -ItemType Directory -Path $dir | Out-Null }
    foreach ($m in $mods) {
        $to = Join-Path $dir "scripts\$($m.Id)"
        $state = if (Test-Dir $to) { 'updated (its saved files kept)' } else { 'added' }
        if ($DryRun) { $state = "would be $state" }
        else {
            $zip = [IO.Compression.ZipFile]::OpenRead($m.Path)
            try {
                foreach ($e in $zip.Entries) {
                    if (-not $e.Name) { continue }
                    $out = Join-Path $dir ($e.FullName.Replace('/', '\'))
                    New-Item -ItemType Directory -Force -Path (Split-Path $out) | Out-Null
                    [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $out, $true)
                }
                $did = $true
            } catch { $state = 'NOT installed (a file in use?)'; $failed++ } finally { $zip.Dispose() }
        }
        Write-Host ("  scripts\{0,-18} {1} ({2} files)" -f $m.Id, $state, $m.Count)
        if (-not (Test-Path -LiteralPath (Join-Path $dir 'ViceMenu.asi'))) { Write-Host "  No ViceMenu.asi here: install ViceHook too, or the mod won't run" }
    }

    # What the ViceHook.dll here is, when it is neither this one nor an official build: $kind names it, $guess says
    # whose it probably is, and $hold, when set, keeps the folder as it is (its $held files count as not installed)
    $have = @{}  # file name -> the bytes of the file of that name here
    foreach ($f in $files) { $have[$f.Name] = Read-Bytes (Join-Path $dir $f.Name) }
    $old = $have['ViceHook.dll']
    $kind = $guess = $who = $hold = $null
    if ($null -ne $old -and ($h = Get-Sha256 $old) -ne $new['ViceHook.dll'] -and -not $official[$h]) {
        $pe = Get-PeInfo $old
        $v = if ($pe) { $pe.Version }
        if (-not $pe) { $kind = 'damaged (empty, or not a DLL)' }
        elseif ($pe.Names -notcontains 'getHookVersion') {  # mimilopa's VIceHook.dll, for one: on NTFS the same name
            $kind = "not ViceHook but another mod's file of the same name"
            $hold = "Kept as it is: the ViceHook.dll here is not ViceHook but another mod's file of the same name. install.bat -Replace installs ViceHook here anyway."
            $held = $files.Count
        }
        # shortcut: trusts the version a build reports, so a build claiming a higher one is kept until -Replace
        elseif ($v -ne 'unknown' -and $mine -ne 'unknown' -and [version]$v -gt [version]$mine) {
            $kind = "ViceHook $v, newer than this $mine"
            $hold = "ViceHook $v is already there, newer than this ${mine}: kept (install.bat -Replace replaces it)"
            $held = 0
            $newer = $true
        }
        else {
            # Official 0.3.2 has no getPadState; the fork's 0.3.2 builds do. Official never had 0.3.3 to 0.3.5 (Kerosene 0.12's is 0.3.5)
            $kind = if ($v -in '0.3.3', '0.3.4', '0.3.5' -or ($v -eq '0.3.2' -and $pe.Names -contains 'getPadState')) { "a build of ACDevkit's fork (ViceHook $v)" }
                    elseif ($pe.Names -like 'vise_compat*') { "VISE's compatibility shim" }
                    elseif ($v -ne 'unknown' -and $versions -contains $v) { "a rebuild of ViceHook $v" }
                    elseif ($v -ne 'unknown') { "an unofficial ViceHook $v" }
                    else { 'an unofficial ViceHook (version unknown)' }
            $asi = @(Get-ChildItem -LiteralPath $dir -File | Where-Object { $_.Extension -eq '.asi' -and -not $new.Contains($_.Name) } | ForEach-Object Name)
            $who = @($asi | Where-Object { $owners[$_] } | ForEach-Object { "$($owners[$_])'s" }) -join ' or '
            if ($who) { $guess = "probably $who" }
            elseif ($asi) { $guess = "probably from the mod with $($asi -join ', ')"; $who = "that mod's" }
            else { $guess = 'left by a mod you removed?'; $who = "a mod's" }
            if ($asi -contains 'ZombieMode.asi') {
                $hold = "Kept as it is: ZombieMode.asi (Leonida Undead) needs its own ViceHook.dll, which ViceMenu can't run on. install.bat -Replace installs ViceHook here anyway, and ZombieMode then stops loading."
                $held = $files.Count
            }
        }
    }
    if ($hold -and -not $Replace) { Write-Host "  $hold"; $failed += $held; if ($held) { $kept += $dir }; continue }

    # Backups go to ViceHook-backup beside the mods folder (in $LocalAppData for one at a drive root), never inside it:
    # the layers load every .dll there
    $parent = [IO.Path]::GetDirectoryName($dir)
    $bak = if ($parent) { Join-Path $parent 'ViceHook-backup' } else { Join-Path $LocalAppData 'ViceHook-backup' }
    # Set when this folder's ViceHook.dll can't be replaced (the game may be running it): the new ViceMenu.asi can't
    # run on the one left here, so the files after it wait too
    $noHook = $false
    foreach ($f in $files) {
        $to = Join-Path $dir $f.Name
        $bytes = $have[$f.Name]
        $note = $null
        $isHook = $f.Name -eq 'ViceHook.dll'
        if ($null -ne $bytes -and ($h = Get-Sha256 $bytes) -eq $new[$f.Name]) { Write-Host ($row -f $f.Name, 'already this version'); continue }
        if ($noHook) { Write-Host ($row -f $f.Name, 'NOT copied: it needs the new ViceHook.dll, which was not copied'); $failed++; continue }
        if (-not [IO.File]::Exists($to)) {
            # VODKA's launcher turns a mod off by renaming it: adding the file again would turn it back on
            if ([IO.File]::Exists("$to.disabled") -or [IO.File]::Exists("$to.off")) {
                Write-Host ($row -f $f.Name, "is turned off here (in VODKA's launcher), not installed"); $failed++; $noHook = $isHook; continue
            }
            $state = 'added'
        }
        else {
            # The game maps the DLLs it runs: they can be read, not written. Probed in a dry run too, for its exit code.
            # Not a read-only file, which refuses it either way: Copy-Item -Force clears that and replaces it.
            # shortcut: a read-only file in use is found only by the copy, after its backup (a dry run misses it);
            # fine while read-only copies stay rare.
            try {
                if ($null -eq $bytes) { throw 'unreadable' }
                if (-not ([IO.File]::GetAttributes($to) -band [IO.FileAttributes]::ReadOnly)) { [IO.File]::Open($to, 'Open', 'ReadWrite', 'None').Dispose() }
            }
            catch { Write-Host ($row -f $f.Name, 'NOT copied (in use? close the game and run this again)'); $failed++; $noHook = $isHook; continue }
            if ($official[$h]) { $state = "replaced (was $(($official[$h] -split ' ')[1]))" }
            else {
                $state = 'replaced: it was not an official build'
                if ($f.Name -eq 'ViceHook.dll') {
                    $state = "replaced: it was $kind$(if ($guess) { ", $guess" })"
                    if ($guess) { $note = "If $who installer or updater puts its own copy back, ViceMenu says so in game: run install.bat again." }
                }
                try { $state += "; backup: $(Backup-File $bak $f.Name $bytes)" }
                catch { Write-Host ($row -f $f.Name, "NOT replaced: it could not be backed up to $bak"); $failed++; $noHook = $isHook; continue }
            }
        }
        if ($DryRun) { $state = "would be $state" }
        else {
            try { Copy-Item -LiteralPath $f.FullName -Destination $to -Force; $did = $true }
            catch { $state = 'NOT copied (in use? close the game and run this again)'; $note = $null; $failed++; $noHook = $isHook }
        }
        Write-Host ($row -f $f.Name, $state)
        if ($note) { Write-Host ($row -f '', $note) }
    }
    # The layers load every .dll in a mods folder, a second ViceHook too
    if ($files -and (Test-Dir $dir)) {
        foreach ($d in @(Get-ChildItem -LiteralPath $dir -File | Where-Object { $_.Extension -eq '.dll' -and -not $new.Contains($_.Name) })) {
            $names = (Get-PeInfo (Read-Bytes $d.FullName)).Names
            if ($names -contains 'scriptRegister' -and $names -contains 'getHookVersion') {
                Write-Host ($row -f $d.Name, 'a second ViceHook: the layer loads every .dll here. Move it out of this folder.')
            }
        }
    }
    if (-not $mods -and (Test-Path -LiteralPath (Join-Path $dir 'ViceMenu.ini'))) { Write-Host ($row -f 'ViceMenu.ini', 'kept (your settings)') }
    if ($did) { $changed += $dir }
}

# larp loads <exe folder>\..\mods, then <exe folder>\mods, then %LOCALAPPDATA%\larp\mods, runs the first ViceHook.dll
# it meets and skips later files of that name: one in a folder before the first that got this one runs instead. That
# includes a folder kept as it is above, and then larp loads the ViceMenu.asi of a later folder on its ViceHook.dll.
if ($files) {
    foreach ($l in $larps) {
        $first = $null  # the first folder kept as it is in this larp's order
        foreach ($m in "$l\..\mods", "$l\mods", "$LocalAppData\larp\mods") {
            $m = [IO.Path]::GetFullPath($m).TrimEnd('\')
            if ($kept -contains $m) { if (-not $first) { $first = $m } }
            elseif ($targets.Contains($m)) {
                if ($first) { Write-Host "`nWarning: larp loads $first first, where ViceHook.dll was kept as it is: ViceMenu.asi in $m can't run on it." }
                break
            }
            else {
                $other = Read-Bytes (Join-Path $m 'ViceHook.dll')
                if ($null -ne $other -and (Get-Sha256 $other) -ne $new['ViceHook.dll']) {
                    Write-Host "`nWarning: larp loads $m first, and the ViceHook.dll there, another one, runs instead of this one. install.bat -ModsFolder $m installs there too."
                }
            }
        }
    }
}

Write-Host ""
if ($DryRun) { Write-Host "Dry run: nothing was changed." }
elseif ($changed) { Write-Host "Changed:"; $changed | ForEach-Object { Write-Host "  $_" } }
if ($changed -and -not $DryRun -and -not $failed) {
    Write-Host "`nLike ViceHook? A star on GitHub helps other players find it: https://github.com/0x000NULL/vicehook"
}
elseif (-not $failed) { Write-Host "Nothing changed: every folder already has this version$(if ($newer) { ' or a newer one' })." }
if ($failed) { Write-Host "$failed file(s) not installed: see above."; exit 1 }
