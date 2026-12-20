# tools/vh.ps1 from new to an installed mod, for each kind, in a temp folder with a stand-in mods folder (it never
# touches a real one). -Lua names a Lua 5.4 (CI: build\Release\lua.exe); -Kinds picks which (default: all of them).
#   pwsh tests/vhcli.ps1 -Lua build\Release\lua.exe [-Kinds lua,js]
param([string]$Lua = 'lua', [string[]]$Kinds = @('lua', 'js', 'cs', 'cpp', 'rust'))
$ErrorActionPreference = 'Stop'
$Kinds = $Kinds -split ','  # pwsh -File passes lua,js as one string
$vh = Join-Path (Split-Path $PSScriptRoot) 'tools\vh.ps1'
$failed = 0
function Check([string]$what, [bool]$ok, [string]$detail = '') {
    if ($ok) { Write-Host "pass $what" } else { Write-Host "FAIL $what $detail"; $script:failed++ }
}
function Vh {
    $ok = $true
    $out = try { & $vh @args *>&1 | Out-String } catch { $ok = $false; $_ | Out-String }
    [pscustomobject]@{ ok = $ok; out = $out }
}
$t = Join-Path ([IO.Path]::GetTempPath()) "vh-cli-$PID"
$mods = Join-Path $t 'mods'
New-Item -ItemType Directory -Force $mods | Out-Null
Set-Content (Join-Path $mods 'ViceHook.dll') 'stand-in'
try {
    if ('lua' -in $Kinds) {
        $r = Vh new lua 'CI Lua Mod' -Dir $t
        $m = Join-Path $t 'ci-lua-mod'
        Check 'lua: vh new makes the mod with its id and name' ($r.ok -and (Select-String -Path "$m\mod\manifest.ini" -Pattern '^id = ci-lua-mod$' -Quiet) -and (Select-String -Path "$m\mod\manifest.ini" -Pattern '^name = CI Lua Mod$' -Quiet)) $r.out
        $r = Vh test $m -Lua $Lua
        Check 'lua: vh test runs the template''s tests and they pass' ($r.ok -and $r.out -match 'tests passed \(lua\)') $r.out
        $r = Vh package $m
        $zip = Join-Path $m 'dist\ci-lua-mod-0.1.0.zip'
        Check 'lua: vh package makes dist\ci-lua-mod-0.1.0.zip' ($r.ok -and (Test-Path $zip)) $r.out
        $r = Vh deploy $zip -Mods $mods
        Check 'lua: vh deploy puts it in the mods folder''s scripts\ci-lua-mod' ($r.ok -and (Test-Path "$mods\scripts\ci-lua-mod\main.lua") -and (Test-Path "$mods\scripts\ci-lua-mod\manifest.ini")) $r.out
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $names = ([IO.Compression.ZipFile]::OpenRead($zip)).Entries.FullName
        Check 'lua: the zip is a package install.bat takes (vicemod.json, scripts\ci-lua-mod\)' ('vicemod.json' -in $names -and ($names -contains 'scripts/ci-lua-mod/main.lua') -and -not ($names | Where-Object { $_ -notmatch '^(vicemod.json|scripts/ci-lua-mod/.+)$' })) ($names -join ', ')
        $r = Vh deploy $zip -Mods $t
        Check 'deploy refuses a folder with no ViceHook.dll' (-not $r.ok -and $r.out -match 'no ViceHook.dll') $r.out
    }
    if ('js' -in $Kinds) {
        $r = Vh new js 'Spawn Thing' -Dir $t
        Check 'js: vh new makes spawn-thing\spawn-thing.js' ($r.ok -and (Test-Path "$t\spawn-thing\spawn-thing.js")) $r.out
        $r = Vh test "$t\spawn-thing"
        Check 'js: vh test checks its syntax' ($r.ok -and $r.out -match 'tests passed \(js\)') $r.out
        Add-Content "$t\spawn-thing\spawn-thing.js" 'function ('
        $r = Vh test "$t\spawn-thing"
        Check 'js: a syntax error fails vh test' (-not $r.ok) $r.out
        Set-Content "$t\spawn-thing\spawn-thing.js" (Get-Content (Join-Path (Split-Path $PSScriptRoot) 'examples\js\spawn-car.js') -Raw)
        $r = Vh package "$t\spawn-thing"
        Check 'js: a script is not packaged' (-not $r.ok -and $r.out -match "isn't packaged") $r.out
        $r = Vh deploy "$t\spawn-thing" -Mods $mods
        Check 'js: vh deploy copies it into mods\js' ($r.ok -and (Test-Path "$mods\js\spawn-thing.js")) $r.out
    }
    if ('cs' -in $Kinds) {
        $r = Vh new cs 'Heal Me' -Dir $t
        $r2 = Vh deploy "$t\heal-me" -Mods $mods
        Check 'cs: vh new makes HealMe.cs, and vh deploy copies it into mods\dotnet\scripts' ($r.ok -and $r2.ok -and (Test-Path "$mods\dotnet\scripts\HealMe.cs")) ($r.out + $r2.out)
    }
    if ('cpp' -in $Kinds) {
        $r = Vh new cpp 'Cpp Thing' -Dir $t
        Check 'cpp: vh new names the CMake target CppThing' ($r.ok -and -not (Select-String -Path "$t\cpp-thing\CMakeLists.txt" -Pattern 'MyPlugin' -Quiet) -and (Select-String -Path "$t\cpp-thing\CMakeLists.txt" -Pattern 'CppThing' -Quiet)) $r.out
        $r = Vh test "$t\cpp-thing"
        Check 'cpp: vh test builds it' ($r.ok -and (Test-Path "$t\cpp-thing\build\Release\CppThing.asi")) $r.out
        $r = Vh deploy "$t\cpp-thing" -Mods $mods
        Check 'cpp: vh deploy packages it and puts CppThing.asi beside ViceHook.dll' ($r.ok -and (Test-Path "$mods\CppThing.asi") -and (Test-Path "$t\cpp-thing\dist\cpp-thing-1.0.0.zip")) $r.out
    }
    if ('rust' -in $Kinds) {
        $r = Vh new rust 'Rust Thing' -Dir $t
        Check 'rust: vh new names the crate rust-thing' ($r.ok -and (Select-String -Path "$t\rust-thing\Cargo.toml" -Pattern '^name = "rust-thing"' -Quiet)) $r.out
        $env:CARGO_TARGET_DIR = $null
        $r = Vh test "$t\rust-thing"
        Check 'rust: vh test builds it' ($r.ok -and (Test-Path "$t\rust-thing\target\release\rust_thing.dll")) $r.out
        $r = Vh deploy "$t\rust-thing" -Mods $mods
        Check 'rust: vh deploy puts rust-thing.asi beside ViceHook.dll' ($r.ok -and (Test-Path "$mods\rust-thing.asi")) $r.out
    }
    $r = Vh new lua 'CI Lua Mod' -Dir $t
    if ('lua' -in $Kinds) { Check 'new refuses a folder that is there' (-not $r.ok -and $r.out -match 'already there') $r.out }
} finally {
    Remove-Item $t -Recurse -Force -ErrorAction SilentlyContinue
}
if ($failed) { Write-Host "FAIL: $failed failed"; exit 1 }
Write-Host 'PASS'
