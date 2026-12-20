# vh: make, test, package and deploy a ViceHook mod from the command line.
#   vh new lua|cpp|rust|js|cs NAME [-Dir FOLDER]   a new mod in FOLDER\NAME (default: here), from ViceHook's templates
#   vh test [MOD]                                  its tests (Lua), or a build (C++, Rust), or a syntax check (JS)
#   vh package [MOD]                               MOD\dist\<id>-<version>.zip, a package install.bat -Mod installs
#   vh deploy [MOD|ZIP] -Mods FOLDER               into that mods folder (beside ViceHook.dll): nowhere else
#   vh doctor [-Mods FOLDER]                       install.ps1 -Doctor: what's wrong in each mods folder it finds (and FOLDER)
# MOD is the mod's folder (default: here). -Lua names a Lua 5.4 for the Lua tests (default: lua5.4 or lua on PATH).
# From the release zip, run vh.bat (it runs this with PowerShell). Windows PowerShell 5.1 or PowerShell 7.
[CmdletBinding()]
param(
    [Parameter(Position = 0)][ValidateSet('new', 'test', 'package', 'deploy', 'doctor', 'help')][string]$Command = 'help',
    [Parameter(Position = 1)][string]$Arg1,
    [Parameter(Position = 2)][string]$Arg2,
    [string]$Dir = '.',
    [string]$Mods,
    [string]$Lua
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem

# The templates: templates\ beside this file in the release zip, else the repository's own folders
function Template([string]$kind) {
    $zip = Join-Path $PSScriptRoot "templates/$kind"
    if (Test-Path $zip) { return $(if ($kind -in 'js', 'cs') { (Get-ChildItem $zip -File | Select-Object -First 1).FullName } else { $zip }) }
    $repo = Split-Path $PSScriptRoot
    $p = @{ lua = 'template-lua'; cpp = 'template'; rust = 'template-rust'; js = 'examples/js/spawn-car.js'; cs = 'examples/csharp/SpawnCar.cs' }[$kind]
    $at = Join-Path $repo $p
    if (-not (Test-Path $at)) { throw "no $kind template beside vh.ps1 (templates/$kind) or in the repository ($p)" }
    $at
}

function IdOf([string]$name) {
    $id = ($name.Trim().ToLower() -replace '[^a-z0-9]+', '-').Trim('-')
    if (-not $id) { throw "a mod name needs a letter or a digit" }
    $id
}

function Edit([string]$file, [string]$pattern, [string]$with) {  # every match
    $text = [IO.File]::ReadAllText($file)
    [IO.File]::WriteAllText($file, ([regex]$pattern).Replace($text, $with.Replace('$', '$$')))
}

# What kind of mod the folder holds
function KindOf([string]$dir) {
    if (Test-Path (Join-Path $dir 'mod/manifest.ini')) { return 'lua' }
    if (Test-Path (Join-Path $dir 'Cargo.toml')) { return 'rust' }
    if (Test-Path (Join-Path $dir 'CMakeLists.txt')) { return 'cpp' }
    if (Get-ChildItem $dir -Filter *.cs -File -ErrorAction SilentlyContinue) { return 'cs' }
    if (Get-ChildItem $dir -Filter *.js -File -ErrorAction SilentlyContinue) { return 'js' }
    throw "$dir is not a mod vh knows: no mod\manifest.ini (Lua), Cargo.toml (Rust), CMakeLists.txt (C++), .js or .cs"
}

function Run([string]$exe) {
    & $exe @args
    if ($LASTEXITCODE) { throw "$exe $($args -join ' ') failed ($LASTEXITCODE)" }
}

function New-Mod([string]$kind, [string]$name) {
    if ($kind -notin 'lua', 'cpp', 'rust', 'js', 'cs') { throw "vh new lua|cpp|rust|js|cs NAME" }
    if (-not $name) { throw "vh new $kind NAME: the mod's name" }
    $id = IdOf $name
    $to = Join-Path $Dir $id
    if (Test-Path $to) { throw "$to is already there" }
    $from = Template $kind
    if ($kind -in 'js', 'cs') {
        New-Item -ItemType Directory -Force $to | Out-Null
        $file = if ($kind -eq 'js') { "$id.js" } else { (Get-Culture).TextInfo.ToTitleCase($id) -replace '-', '' }
        if ($kind -eq 'cs') { $file += '.cs' }
        Copy-Item $from (Join-Path $to $file)
    } else {
        Copy-Item $from $to -Recurse
        foreach ($gone in 'build', 'dist', 'target') { Remove-Item (Join-Path $to $gone) -Recurse -Force -ErrorAction SilentlyContinue }
        switch ($kind) {
            'lua' {
                $ini = Join-Path $to 'mod/manifest.ini'
                Edit $ini '(?m)^id\s*=.*$' "id = $id"
                Edit $ini '(?m)^name\s*=.*$' "name = $($name.Trim())"
                # the template's tests name it too
                foreach ($t in Get-ChildItem (Join-Path $to 'tests') -Filter *.lua -File) { Edit $t.FullName '\bMy mod\b' $name.Trim() }
            }
            'rust' {
                Edit (Join-Path $to 'Cargo.toml') '(?m)^name\s*=\s*"my-plugin"' "name = `"$id`""
                $crate = $id -replace '-', '_'
                Edit (Join-Path $to 'build.ps1') 'my_plugin\.dll' "$crate.dll"
                Edit (Join-Path $to 'build.ps1') 'my-plugin\.asi' "$id.asi"
            }
            'cpp' {
                $target = ((Get-Culture).TextInfo.ToTitleCase($id) -replace '-', '')
                Edit (Join-Path $to 'CMakeLists.txt') '\bMyPlugin\b' $target
            }
        }
    }
    Write-Host "made $to ($kind)"
    $to
}

function Test-Mod([string]$dir) {
    $kind = KindOf $dir
    # a Lua given as a path from here: resolved before the tests run in the mod's folder
    if ($Lua -and (Test-Path -LiteralPath $Lua -PathType Leaf)) { $script:Lua = (Resolve-Path -LiteralPath $Lua).Path }
    Push-Location $dir
    try {
        switch ($kind) {
            'lua' {
                $exe = if ($Lua) { $Lua } else { @('lua5.4', 'lua') | Where-Object { Get-Command $_ -ErrorAction SilentlyContinue } | Select-Object -First 1 }
                if (-not $exe) { throw "no Lua 5.4 on PATH: give -Lua path\to\lua.exe" }
                Run $exe tools/test.lua
            }
            'cpp' { Run cmake -S . -B build -A x64; Run cmake --build build --config Release }
            'rust' { Run cargo build --release }
            'js' { foreach ($f in Get-ChildItem -Filter *.js -File) { Run node --check $f.FullName } }
            'cs' { Write-Host "C# scripts are compiled by ViceHook.NET when the game starts: nothing to check offline" }
        }
    } finally { Pop-Location }
    Write-Host "tests passed ($kind)"
}

# id, name and version: from the Lua mod's manifest, else the folder's name and 1.0.0
function MetaOf([string]$dir, [string]$kind) {
    $m = @{ id = IdOf (Split-Path (Resolve-Path $dir) -Leaf); version = '1.0.0' }
    $m.name = $m.id
    if ($kind -eq 'lua') {
        foreach ($line in Get-Content (Join-Path $dir 'mod/manifest.ini')) {
            if ($line -match '^\s*(id|name|version)\s*=\s*(.*?)\s*$') { $m[$Matches[1]] = $Matches[2] }
        }
    }
    $m
}

function Package-Mod([string]$dir) {
    $kind = KindOf $dir
    if ($kind -in 'js', 'cs') { throw "a $kind script isn't packaged: vh deploy copies it into the mods folder" }
    $m = MetaOf $dir $kind
    $files = @{}  # path in the zip -> file
    switch ($kind) {
        'lua' { foreach ($f in Get-ChildItem (Join-Path $dir 'mod') -Recurse -File) { $files["scripts/$($m.id)/" + $f.FullName.Substring((Resolve-Path (Join-Path $dir 'mod')).Path.Length + 1).Replace('\', '/')] = $f.FullName } }
        'cpp' {
            $asi = @(Get-ChildItem (Join-Path $dir 'build/Release') -Filter *.asi -File -ErrorAction SilentlyContinue)
            if ($asi.Count -ne 1) { throw "build\Release has $($asi.Count) .asi files, not one: run vh test first" }
            $files["asi/$($asi[0].Name)"] = $asi[0].FullName
        }
        'rust' {
            $crate = ((Select-String -Path (Join-Path $dir 'Cargo.toml') -Pattern '^name\s*=\s*"([^"]+)"').Matches[0].Groups[1].Value) -replace '-', '_'
            $dll = Join-Path $dir "target/release/$crate.dll"
            if (-not (Test-Path $dll)) { throw "no target\release\$crate.dll: run vh test first" }
            $files["asi/$($m.id).asi"] = $dll
        }
    }
    $dist = Join-Path $dir 'dist'
    New-Item -ItemType Directory -Force $dist | Out-Null
    $zip = Join-Path $dist "$($m.id)-$($m.version).zip"
    if (Test-Path $zip) { Remove-Item $zip }
    $z = [IO.Compression.ZipFile]::Open($zip, 'Create')
    try {
        $e = $z.CreateEntry('vicemod.json')
        $w = New-Object IO.StreamWriter($e.Open())
        $w.Write((@{ id = $m.id; name = $m.name; version = $m.version } | ConvertTo-Json -Compress))
        $w.Dispose()
        foreach ($k in $files.Keys | Sort-Object) { [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $files[$k], $k) }
    } finally { $z.Dispose() }
    Write-Host "packaged $zip ($($files.Count) file(s))"
    $zip
}

# Into one mods folder: a package's asi\ beside ViceHook.dll and its scripts\ID\; a JS or C# script where its host reads it
function Deploy-Mod([string]$what) {
    if (-not $Mods) { throw "vh deploy needs -Mods FOLDER: the mods folder with ViceHook.dll" }
    if (-not (Test-Path (Join-Path $Mods 'ViceHook.dll'))) { throw "$Mods has no ViceHook.dll: is it a mods folder?" }
    if (Test-Path $what -PathType Container) {
        $kind = KindOf $what
        if ($kind -in 'js', 'cs') {
            $to = if ($kind -eq 'js') { Join-Path $Mods 'js' } else { Join-Path $Mods 'dotnet/scripts' }
            New-Item -ItemType Directory -Force $to | Out-Null
            foreach ($f in Get-ChildItem $what -Filter "*.$kind" -File) { Copy-Item $f.FullName $to; Write-Host "deployed $($f.Name) to $to" }
            return
        }
        $what = Package-Mod $what
    }
    $z = [IO.Compression.ZipFile]::OpenRead((Resolve-Path $what).Path)
    try {
        $m = $null
        $e = $z.GetEntry('vicemod.json')
        if ($e) { $r = New-Object IO.StreamReader($e.Open()); $m = $r.ReadToEnd() | ConvertFrom-Json; $r.Dispose() }
        if (-not $m -or $m.id -notmatch '^[A-Za-z0-9_-]{1,64}$') { throw "$what has no vicemod.json with an id: not a mod package" }
        foreach ($e in $z.Entries) {
            if (-not $e.Name -or $e.FullName -eq 'vicemod.json') { continue }
            if ($e.FullName -like 'data/*') { throw "$what has data\ files: install it with install.bat -Mod, which has vicerpf rebuild them" }
            $rel = if ($e.FullName -match '^asi/([^/]+)$') { $Matches[1] }
                   elseif ($e.FullName -like "scripts/$($m.id)/*") { $e.FullName.Replace('/', [IO.Path]::DirectorySeparatorChar) }
                   else { throw "$what has $($e.FullName), outside asi\ and scripts\$($m.id)\" }
            $out = Join-Path $Mods $rel
            New-Item -ItemType Directory -Force (Split-Path $out) | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $out, $true)
        }
    } finally { $z.Dispose() }
    Write-Host "deployed $($m.id) $($m.version) to $Mods"
}

switch ($Command) {
    'new' { [void](New-Mod $Arg1 $Arg2) }
    'test' { Test-Mod $(if ($Arg1) { $Arg1 } else { '.' }) }
    'package' { [void](Package-Mod $(if ($Arg1) { $Arg1 } else { '.' })) }
    'deploy' { Deploy-Mod $(if ($Arg1) { $Arg1 } else { '.' }) }
    'doctor' {
        $inst = @((Join-Path $PSScriptRoot 'install.ps1'), (Join-Path (Split-Path $PSScriptRoot) 'installer/install.ps1')) | Where-Object { Test-Path $_ } | Select-Object -First 1
        if (-not $inst) { throw 'no install.ps1 beside vh.ps1 or in the repository' }
        $more = if ($Mods) { @('-ModsFolder', $Mods) } else { @() }
        & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $inst -Doctor @more
        exit $LASTEXITCODE
    }
    default { Get-Content $PSCommandPath -TotalCount 8 | ForEach-Object { $_ -replace '^# ?', '' } }
}
