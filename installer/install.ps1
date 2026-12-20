# Installs or updates ViceHook in the mods folder of every layer on this PC: VIctory (and its forks), darner, larp
# and VODKA. Double-click install.bat, or run: powershell -ExecutionPolicy Bypass -File install.ps1
#
# It copies the .dll and .asi files from the bin folder beside it (ViceHook.dll, ViceMenu.asi) into each mods folder.
# Nothing else in the folder is touched: ViceMenu.ini (your settings) and other mods stay. A layer that isn't
# installed is skipped. At the end it lists the folders it changed.
#
# The ViceHook.dll already in a folder is read (never loaded) and known by its SHA-256 or by its exports:
#   an older official ViceHook   replaced
#   another project's build      replaced (ACDevkit's fork, which Kerosene and others ship; a rebuild), naming the
#                                mod that probably put it there
#   a newer ViceHook             kept, and the ViceMenu.asi beside it too
#   not ViceHook at all          the folder is left as it is (another mod with the same file name)
#   another project's build,     the folder is left as it is: Leonida Undead needs that ViceHook.dll
#   beside ZombieMode.asi
#   VISE's own ViceHook.dll      the folder is left as it is: VISE runs its plugins (and its Kerosene) on it
# -Replace replaces those last four too. VISE installed beside a layer's program (vise_core.dll) is named and left as
# it is. A replaced file that isn't an official build (an unknown ViceMenu.asi too)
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
# The menu: Kerosene (github.com/ACDevkit/Kerosene) by default, or ViceMenu, or none. A new install asks once (Enter
# picks Kerosene; -NoPrompt picks it without asking); -Menu Kerosene|ViceMenu|None picks for every folder. Without
# -Menu a folder that has ViceMenu.asi keeps ViceMenu (Lua mods' pages show only there), and one with Kerosene.asi gets
# the latest Kerosene. Kerosene is the latest full release on GitHub: its zip is checked against the release's
# SHA256SUMS file, and only Kerosene.asi and the Kerosene folder are copied (never its ViceHook.dll or xinput1_4.dll).
# Kerosene put in a folder that has ViceMenu.asi turns that off (ViceMenu.asi.off; -Menu ViceMenu turns it back on).
# When Kerosene can't be downloaded or checked, ViceMenu is installed instead.
#
# Lua mods: install.bat -Mod <mod.zip>[,<other.zip>] puts each mod (a zip made by a mod's tools\package.ps1:
# every file under scripts/<id>/) into scripts\<id>\ of every mods folder, and nothing else. Files the mod saved
# there (its settings, a garage) stay; the mod's own files are replaced.
#
# Mod packages (docs/PACKAGE.md): a zip with vicemod.json on top and up to three folders. -Mod installs it into every
# mods folder: asi\ files beside ViceHook (not checked by ViceHook: their SHA-256 is shown; a file turned off in
# VODKA's launcher stays off; a different file of the same name is backed up first), scripts\<id>\ as for a Lua mod,
# and data\ through vicerpf (vicerpf mod install, with vicerpf_mods.dll put beside it when missing). For data\ it needs
# vicerpf (-Vicerpf, else on PATH, else beside this script; else it offers to download the release pinned below and
# checks its SHA-256), the game folder (-GameDir, asked once and remembered), and free space on the mods folder's drive
# (-MinFreeGB, 40 by default: a rebuild can write tens of GB). A package is refused while the game runs. What a
# package put in a folder is listed in ViceHook-mods\<id>.json there; -RemoveMod <id> takes it out again.
#
# What an install put in a folder is listed in ViceHook-installed.json there, with each file's SHA-256. When a file
# can't be copied after another of the same folder was (the game holds it), the ones already copied are put back as
# they were, so the folder keeps a pair that runs together.
#
# Options:
#   -Update                  download the latest release from GitHub, check its SHA-256 against the release's
#                            .sha256 file, and install that (-UpdateUrl <zip> for another zip, with <zip>.sha256)
#   -Uninstall               remove what this installer put in each folder (ViceHook-installed.json; before 0.12.0,
#                            the official builds there). A file changed since is kept, so are ViceMenu.ini and scripts\
#   -Doctor                  check each folder and say what is wrong: a missing or unknown ViceHook.dll, a ViceMenu.asi
#                            from another release, a second ViceHook, the loader in a mods folder, files turned off,
#                            and a plugin whose manifest (<name>.manifest.ini) asks for an export, a newer ViceHook or
#                            a tool that isn't here
#   -Toggle <files>          turn these files off in each folder (<file>.off, as VODKA's launcher does), or back on
#   -Menu <name>             Kerosene, ViceMenu or None, for every folder (see above)
#   -Mod <zips>              install these Lua mods or mod packages instead of ViceHook (VISE's .vmod too)
#   -RemoveMod <ids>         remove these mod packages instead (a mod from the list too)
#   -ListMods                show the mod list (projects.ethanaldrich.net/vicehook/mods/): links to each author's own
#                            release, each entry approved, not checked by ViceHook
#   -FromList <ids>          install these mods from the list: each author's release is downloaded and must have the
#                            size and SHA-256 the list approved, then it goes in as -Mod would, or by the entry's copy
#                            rules; -RemoveMod <id> takes it out again
#   -ListUrl <list>          another list (a web address, a path or file://; a list on this PC may name files beside it)
#   -Vicerpf <exe>, -GameDir <folder>, -MinFreeGB <n>   for a package's data\ (see above)
#   -GetVicerpf              download the pinned vicerpf without asking; -NoPrompt never asks (refuses instead)
#   -DryRun                  only say what it would do: the same lines and exit code as a real run, unless a copy
#                            fails there for a reason it can't see without writing (no access, a full disk, a
#                            read-only file in use)
#   -Replace                 also replace a newer ViceHook, a ViceHook.dll that isn't ViceHook, and Leonida Undead's
#   -ModsFolder <folders>    also install into these folders
#   -SearchRoot <folders>    look for larp.exe and vodka.exe here instead
#   -Depth <n>               how deep to look (default 5)
#   -LocalAppData, -AppData, -DarnerHome, -LarpModsDir, -VictoryHome   in place of those variables
#
# The ViceHook loader (xinput1_4.dll, loader\LOADER.md), only for a layer with no mods loader of its own (GIMZZY's
# larp build). It is never copied into a mods folder, and these do nothing else:
#   -Loader <folder>         put it beside the layer's program in that folder (from the loader folder beside this
#                            script). An older ViceHook loader there is replaced after a backup; another mod's
#                            xinput1_4.dll is kept, unless -Replace is given too (then it is backed up first)
#   -LoaderFrom <folder>     take the loader from this folder instead
#   -RemoveLoader <folder>   remove it from that folder, only if it is the ViceHook loader
[CmdletBinding()]
param(
    [string[]]$Mod = @(),
    [string[]]$FromList = @(),
    [switch]$ListMods,
    [string]$ListUrl = 'https://projects.ethanaldrich.net/vicehook/mods/list.json',
    [switch]$DryRun,
    [switch]$Update,
    [string]$UpdateUrl,
    [ValidateSet('Kerosene', 'ViceMenu', 'None')][string]$Menu,
    [string]$KeroseneUrl = 'https://api.github.com/repos/ACDevkit/Kerosene/releases/latest',  # a release, as GitHub's API gives it
    [switch]$Uninstall,
    [switch]$Doctor,
    [string[]]$Toggle = @(),
    [switch]$Replace,
    [string[]]$ModsFolder = @(),
    [string[]]$SearchRoot,
    [int]$Depth = 5,
    [string]$LocalAppData = $env:LOCALAPPDATA,
    [string]$AppData = $env:APPDATA,
    [string]$DarnerHome = $env:DARNER_HOME,
    [string]$LarpModsDir = $env:LARP_MODS_DIR,
    [string]$Loader,
    [string]$LoaderFrom,
    [string]$RemoveLoader,
    [string]$From,  # the release's bin folder; default: the one beside this script
    [string[]]$RemoveMod = @(),
    [string]$Vicerpf,
    [string]$GameDir,
    [int]$MinFreeGB = 40,
    [switch]$GetVicerpf,
    [switch]$NoPrompt,
    [string]$VictoryHome = $env:VICTORY_HOME,
    [string]$VicerpfUrl = 'https://github.com/0x000NULL/vicerpf/releases/download/v0.8.0/vicerpf-v0.8.0-windows-x64.zip',
    [string]$VicerpfLoaderUrl = 'https://github.com/0x000NULL/vicerpf-modloader/releases/download/v0.2.2/vicerpf_mods.dll',
    [string[]]$GameProcess = @('game_scarlett_master', 'victory', 'larp', 'vodka', 'darner')  # a package waits for these to close
)
$ErrorActionPreference = 'Stop'
# The vicerpf release a package's data\ is installed with when none is on this PC, and its zip's SHA-256. Since 0.4.0
# its zip has no loader: vicerpf_mods.dll comes from vicerpf-modloader, the release vicerpf 0.8.0 names (0.2.2).
$vicerpfPin = @{ Version = '0.8.0'; Sha256 = '01832a8eaa9ac4c40dca39d818ddb1c5ecaaa3ff6e1aca72c7783b735d853a5e' }
$loaderPin = @{ Version = '0.2.2'; Sha256 = '2726fcc232bed54659b34a2b39702d8ca5a6cbfeb3ddfaee63c2ecf7b0229473' }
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
    'c586a3315f80a2dfc5789ca1ea329fdd1f96e6852af6744dad48ea8e5dee64a1' = 'ViceHook.dll 0.11.0'
    '859e7da16dbd94d1afd0d1c416a25d9ce6ee848e4b17b250b7b453801c160359' = 'ViceMenu.asi 0.11.0'
    '16746888a07ffd1794960957131b22395408c18358c8df1c7836c319b00e7f7d' = 'ViceHook.dll 0.12.0'
    '978ea1b82a0913e2cb4f5b82e510857f282563873fe0129f0e2ccf3d197d623d' = 'ViceMenu.asi 0.12.0'
    # 0.13.0 was built twice from the same source: the first build was on the release page for an hour on
    # 2026-12-17, so both are official
    '0b316c85b3cd36aca827510235d914546a1233a048107ab2984a365e3b28b0c3' = 'ViceHook.dll 0.13.0'
    '1372e4b93107c5b777c9a3487138db979b9ed206b645b4c93629211f5aae9a91' = 'ViceMenu.asi 0.13.0'
    '4bfb5c67614bfe3fec5e1b5da1c352cfd3c5c7eded48dd2e4204508f92c68402' = 'ViceHook.dll 0.13.0'
    '16badea83e360f43e26145fd1cc6352df958c4a32f386ba8c74852adcce494eb' = 'ViceMenu.asi 0.13.0'
    'db1dd0e7248a0ffa6cf22029a7b07bd73363ca6309f4d92b6ab5569efecaf8bc' = 'ViceHook.dll 0.14.0'
    'e627abaf4e553a9cfe54137c98b36c74e31efe78e32aad26a40fc3b53aa02a21' = 'ViceMenu.asi 0.14.0'
    '48f5215d116c32734857488be31939f8078da29715a8c74aead255017aeb018b' = 'ViceHook.dll 0.14.2'
    '6117da2c748f8b54a7ff1621b74d3d54a522243587fd71f9d61e1e58fc31ffba' = 'ViceMenu.asi 0.14.2'
    '99c7584c4381bf463f88f0ce6383a20e886876a850101d4ae8f1b9108a49a8ef' = 'ViceHook.dll 0.15.0'
    '696515500c8caf64f6768a4aa1e544e73565aa9ff064b941abfa22aa9e7878a3' = 'ViceMenu.asi 0.15.0'
    'ea74e546445708fda0ff6e2e033a631b95e57891275e1d9d680488c04504acde' = 'ViceHook.dll 0.16.0'
    '90be3ed5f1af560953f3a7a39920c6b580384e4e004500a3e8cf9f8bc1301984' = 'ViceMenu.asi 0.16.0'
    '8d80252a8afabdb74e67cd1a5cebd384278a1b4f42485e7d0d3d976c1b71f404' = 'ViceHook.dll 0.17.0'
    '5f234b64faa80f009cf1da25aa61e920b8283fc9dec2b2aa3a6207ceeec3c1f6' = 'ViceMenu.asi 0.17.0'
    '70a7f0c6e589ae377051515c7a808461e6fd84297f98fac8ba2aca4f19060629' = 'ViceHook.dll 0.18.0'
    'd273893bd0c229dca991299a7cc8a32e2259a0c02d15f4f0fdadd2985845cc15' = 'ViceMenu.asi 0.18.0'
    '94ca6b73cba2758458484b5ae694b5912fc593fcf9daee14d278188276925c95' = 'ViceHook.dll 0.19.0'
    'cead51835f0a6145f8a903b8f0990af1637ce55f1ae8cf2fd893d2ac776ebb1e' = 'ViceMenu.asi 0.19.0'
    'f16a03e7bd13735acb4af59456485b8a8000900180034a5053b4ad982c46e681' = 'ViceHook.dll 0.20.0'
    '776124cf4debfac84401d4dd68f134149568a7a5a08ceba1e670c29d945bb406' = 'ViceMenu.asi 0.20.0'
    '5dd41587d97260af4be7daf5b0b491b25cae72ca09d2dda0dfa56dc504cd2b17' = 'ViceHook.dll 0.21.0'
    '417f0fef523fd481452a6fd26dc19bad5b96911f1b47838c9822487c5922257a' = 'ViceMenu.asi 0.21.0'
    'cd519c078012dac337229508ae917533e37f1762e4fa85199edf04ef9b22cf90' = 'ViceHook.dll 0.21.1'
    '49c0d365bef3c60ab57b6ee93a8dc041a7eb937156a20608461d8013788dbe03' = 'ViceMenu.asi 0.21.1'
    '89ef936661d8b86cdb10eff9716e91d8ad9b599ad12d68fa0cccf08dfc2536e9' = 'ViceHook.dll 0.22.0'
    'e915dcfc40d1e54d52c92103146424277350d242b05cbb10e1084d789e9bbcb5' = 'ViceMenu.asi 0.22.0'
    '30ff39265c84a909d1c6bac1f4067eb90e9ae11631fd5b9db6d762da1514224b' = 'ViceHook.dll 0.23.0'
    '91afaf6641c64432444cca5ef5966146f980751783753843e07b6664e08a9bcc' = 'ViceMenu.asi 0.23.0'
    'bd273938460b5717cbfe666119913b0a3a0713dc3504029b7fa80a3f3e9ef16c' = 'ViceHook.dll 0.24.0'
    '4b735d3e5d8354b87d520e6448312b0b60c6958cbf4910633edf47623162ff80' = 'ViceMenu.asi 0.24.0'
    '522cc3fda58973da3fcd277a20b66008f09cb92fcc9fe3f63b3e99c3539626e7' = 'ViceHook.dll 0.25.0'
    'ba003d9bc6fa8ddcfabb3df7a0f1f509da91b28916cec577c45687faf4d877e2' = 'ViceMenu.asi 0.25.0'
    '7fa334ed8c5074491f20e02967de9ca5b97489c12d2c0473b1195c2a40698596' = 'ViceHook.dll 0.26.0'
    '797ef733bedb4e4574fe4882c2a0f8b90517c31849cd9aaf9803ff854102a250' = 'ViceMenu.asi 0.26.0'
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

function Test-Dir([string]$path) { $path -and (Test-Path -LiteralPath $path -PathType Container) }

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

# The ViceHook loader, by the name of the log it writes (UTF-16): ours, an older one, and the one Kerosene ships
function Test-Loader([byte[]]$b) { $null -ne $b -and [Text.Encoding]::Unicode.GetString($b).Contains('ViceHookLoader.log') }

# -Loader and -RemoveLoader: one file beside a layer's program, and nothing else
if ($Loader -and $RemoveLoader) { Write-Host 'Give -Loader or -RemoveLoader, not both.'; exit 1 }
if ($Loader -or $RemoveLoader) {
    # Of the other options only -Replace, -DryRun, -LoaderFrom and -LocalAppData (where a backup goes with no folder above
    # the program) mean something here; a refused one would otherwise be dropped with a success line
    $refused = @('Mod', 'RemoveMod', 'ModsFolder', 'SearchRoot', 'Depth', 'From', 'DarnerHome', 'LarpModsDir', 'AppData') | Where-Object { $PSBoundParameters.ContainsKey($_) }
    if ($refused) {
        Write-Host "-$($refused -join ', -') can't be given with -$(if ($Loader) { 'Loader' } else { 'RemoveLoader' }): it only $(if ($Loader) { 'puts the loader beside' } else { 'removes the loader from' }) the program. Run install.bat again without -$(if ($Loader) { 'Loader' } else { 'RemoveLoader' }) for the rest."
        exit 1
    }
    $dir = if ($Loader) { $Loader } else { $RemoveLoader }
    if (-not (Test-Dir $dir) -or -not (Get-ChildItem -LiteralPath $dir -Filter *.exe -File)) {
        Write-Host "No program (.exe) in $dir`: name the folder the layer's program (larp.exe) is in."; exit 1
    }
    $dir = (Resolve-Path -LiteralPath $dir).ProviderPath.TrimEnd('\')
    $parent = [IO.Path]::GetDirectoryName($dir)  # larp's package folder, for a program in bin\
    $to = Join-Path $dir 'xinput1_4.dll'
    $have = Read-Bytes $to
    $would = if ($DryRun) { 'would be ' } else { '' }
    # The game maps the DLLs it runs: they can be read, not written. Probed in a dry run too; not a read-only file,
    # which -Force replaces or removes.
    $inUse = [IO.File]::Exists($to) -and -not ([IO.File]::GetAttributes($to) -band [IO.FileAttributes]::ReadOnly) -and $(try { [IO.File]::Open($to, 'Open', 'ReadWrite', 'None').Dispose(); $false } catch { $true })
    if ($RemoveLoader) {
        if (-not [IO.File]::Exists($to)) { Write-Host "No xinput1_4.dll in $dir`: nothing to remove."; exit 0 }
        if ($null -eq $have) { Write-Host "Kept as it is: $to could not be read (in use? no access?), so it was not removed."; exit 1 }
        if (-not (Test-Loader $have)) { Write-Host "Kept as it is: $to is not the ViceHook loader but another mod's file."; exit 1 }
        if ($inUse) { Write-Host "$to was NOT removed (in use? close the game and run this again)"; exit 1 }
        if (-not $DryRun) {
            try { Remove-Item -LiteralPath $to -Force } catch { Write-Host "$to was NOT removed: $_"; exit 1 }
        }
        Write-Host "$to, the ViceHook loader, ${would}removed."
        exit 0
    }
    $from = if ($LoaderFrom) { $LoaderFrom } else { Join-Path $PSScriptRoot 'loader' }
    $ours = Read-Bytes (Join-Path $from 'xinput1_4.dll')
    if (-not (Test-Loader $ours)) {
        Write-Host "No ViceHook loader in $from`: it is xinput1_4.dll in the release's ViceHook-loader-<version>-x64.zip. Unzip that into a folder named loader beside install.bat, or name its folder with -LoaderFrom."
        exit 1
    }
    $state = 'added'
    if ([IO.File]::Exists($to)) {
        if ($null -eq $have) { Write-Host "Kept as it is: $to could not be read (in use? no access?), so it was not replaced."; exit 1 }
        if ((Get-Sha256 $have) -eq (Get-Sha256 $ours)) { Write-Host "$to is already this ViceHook loader."; exit 0 }
        $older = Test-Loader $have
        if (-not $older -and -not $Replace) {
            Write-Host "Kept as it is: $to is another mod's file, and only one xinput1_4.dll can sit beside the program. install.bat -Loader `"$dir`" -Replace puts the ViceHook loader there anyway, after a backup."
            exit 1
        }
        if ($inUse) { Write-Host "$to was NOT replaced (in use? close the game and run this again)"; exit 1 }
        # Beside the program's folder, as for a mods folder
        $bak = if ($parent) { Join-Path $parent 'ViceHook-backup' } else { Join-Path $LocalAppData 'ViceHook-backup' }
        try { $state = "replaced: it was $(if ($older) { 'an older ViceHook loader' } else { "another mod's file" }); backup: $(Backup-File $bak 'xinput1_4.dll' $have)" }
        catch { Write-Host "$to was NOT replaced: it could not be backed up to $bak"; exit 1 }
    }
    if (-not $DryRun) {
        try { Copy-Item -LiteralPath (Join-Path $from 'xinput1_4.dll') -Destination $to -Force }
        catch { Write-Host "$to was NOT copied: $_"; exit 1 }
    }
    Write-Host "$to, the ViceHook loader, $would$state"
    if (-not ([IO.File]::Exists("$dir\mods\ViceHook.dll") -or ($parent -and [IO.File]::Exists("$parent\mods\ViceHook.dll")))) {
        Write-Host "It loads mods\ViceHook.dll, and there is none beside $dir yet: install.bat -ModsFolder `"$dir\mods`" puts it there."
    }
    exit 0
}

Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
function Read-ZipText([string]$zipPath, [string]$entry) {
    $zip = [IO.Compression.ZipFile]::OpenRead($zipPath)
    try {
        $e = $zip.GetEntry($entry)
        $r = New-Object IO.StreamReader($e.Open())
        try { $r.ReadToEnd() } finally { $r.Dispose() }
    } finally { $zip.Dispose() }
}
# A file's SHA-256 read as a stream (a loose file can be a whole archive of gigabytes); $null when it can't be read
function Get-FileSha256([string]$path) {
    try {
        $sha = [Security.Cryptography.SHA256]::Create(); $st = [IO.File]::OpenRead($path)
        try { [BitConverter]::ToString($sha.ComputeHash($st)).Replace('-', '') } finally { $st.Dispose(); $sha.Dispose() }
    } catch { $null }
}
# The loose files a record lists under DIR\loose\ID, removed when they are still the ones put there (SKIP: paths kept
# for the update that follows), and the folders left empty. The loose folder itself stays: vicerpf_mods.dll watches it
# while the game runs. Returns $false when one could not be removed.
function Remove-LooseFiles([string]$dir, [string]$id, $files, [string[]]$skip = @()) {
    $root = Join-Path $dir "loose\$id"
    $ok = $true; $kept = 0; $gone = 0
    foreach ($f in @($files)) {
        if ($skip -contains $f.file) { continue }
        $to = Join-Path $root ($f.file.Replace('/', '\'))
        if (-not [IO.File]::Exists($to)) { continue }
        if ((Get-FileSha256 $to) -ne $f.sha256) { $kept++; continue }
        try { if (-not $DryRun) { Remove-Item -LiteralPath $to -Force }; $gone++ } catch { $ok = $false }
    }
    if (-not $DryRun -and (Test-Dir $root)) {
        foreach ($d in @(Get-ChildItem -LiteralPath $root -Recurse -Directory | Sort-Object { $_.FullName.Length } -Descending) + @(Get-Item -LiteralPath $root)) {
            if (-not @(Get-ChildItem -LiteralPath $d.FullName -Force)) { Remove-Item -LiteralPath $d.FullName -Force }
        }
    }
    if ($kept) { Write-Host ("  loose\{0,-18} {1} changed since the package put them there: kept" -f $id, $kept) }
    [pscustomobject]@{ Ok = $ok; Removed = $gone }
}
function Get-EntryBytes($zip, [string]$name) {
    $ms = New-Object IO.MemoryStream
    $st = $zip.GetEntry($name).Open()
    try { $st.CopyTo($ms) } finally { $st.Dispose() }
    , $ms.ToArray()
}
# A mod package (docs/PACKAGE.md): vicemod.json, then asi/, scripts/<id>/ and data/, each optional. Exits on a bad one.
function Read-Package([string]$path, [string[]]$names) {
    try { $m = Read-ZipText $path 'vicemod.json' | ConvertFrom-Json } catch { Write-Host "$path`: vicemod.json is not valid JSON"; exit 1 }
    if (-not ($m.id -match '^[A-Za-z0-9_-]{1,64}$') -or -not $m.name -or -not $m.version) {
        Write-Host "$path`: vicemod.json needs an id (letters, digits, - and _), a name and a version"; exit 1
    }
    $id = $m.id
    $other = @($names | Where-Object { $_ -ne 'vicemod.json' -and $_ -notmatch "^(asi/[^/]+|scripts/$id/.+|data/.+)$" })
    if ($other) { Write-Host "$path`: $($other[0]) is outside asi/, scripts/$id/ and data/"; exit 1 }
    $asi = @($names | Where-Object { $_ -like 'asi/*' } | ForEach-Object { $_.Substring(4) })
    $notAsi = @($asi | Where-Object { [IO.Path]::GetExtension($_) -notin '.asi', '.dll' })
    if ($notAsi) { Write-Host "$path`: asi/$($notAsi[0]) is not an .asi or .dll"; exit 1 }
    $ours = @($asi | Where-Object { $_ -in 'ViceHook.dll', 'ViceMenu.asi', 'ViceLua.asi', 'ViceLuau.asi', 'ViceModSdk.asi', 'ViceJS.asi', 'xinput1_4.dll', 'vicerpf_mods.dll' })
    if ($ours) { Write-Host "$path`: a package never carries $($ours[0]) (ViceHook and the loaders come from their own releases)"; exit 1 }
    $scripts = [bool]@($names | Where-Object { $_ -like "scripts/$id/*" })
    if ($scripts -and $names -notcontains "scripts/$id/main.lua") { Write-Host "$path`: scripts/$id/ has no main.lua"; exit 1 }
    $data = $null; $loose = @()
    $dataNames = @($names | Where-Object { $_ -like 'data/*' })
    if ($dataNames -and $names -contains 'data/vicerpf-mod.json') {  # a vicerpf mod folder: rebuilt by vicerpf
        try { $data = (Read-ZipText $path 'data/vicerpf-mod.json' | ConvertFrom-Json).name } catch { }
        if (-not $data) { Write-Host "$path`: data/vicerpf-mod.json has no name"; exit 1 }
    } elseif ($dataNames) {  # loose files, data/<mount>/<path>: read in place of the game's by vicerpf_mods.dll
        $notMount = @($dataNames | Where-Object { $_ -notmatch '^data/[A-Za-z][A-Za-z0-9_]{0,14}/.' })
        if ($notMount) {
            Write-Host "$path`: $($notMount[0]) is not under data/<mount>/ (common, platform, update or g), and data/ has no vicerpf-mod.json"
            exit 1
        }
        $loose = @($dataNames | ForEach-Object { $_.Substring(5) })
    }
    if (-not ($asi -or $scripts -or $data -or $loose)) { Write-Host "$path`: the package has nothing in asi/, scripts/$id/ or data/"; exit 1 }
    [pscustomobject]@{ Path = $path; Id = $id; Name = $m.name; Version = $m.version; Count = $names.Count; Package = $true
                       Scripts = $scripts; Asi = $asi; Data = $data; Loose = $loose }
}
# Other launchers' packages (docs/PACKAGE.md, "Other formats"): Keystone's mod.json and VISE's mods.json. Each becomes
# a package of .asi files only, read from where they are in the zip. What ViceHook can't run is refused, with why.
function Read-OtherPackage([string]$path, [string[]]$names) {
    $ks = @($names | Where-Object { $_ -match '^([^/]+/)?mod\.json$' })
    $vise = @($names | Where-Object { $_ -match '^([^/]+/)?mods\.json$' })
    $file = if ($ks.Count -eq 1) { $ks[0] } elseif ($vise.Count -eq 1) { $vise[0] } else { return $null }
    $top = $file.Substring(0, $file.Length - $file.Split('/')[-1].Length)  # '' or '<folder>/'
    if ($top -and @($names | Where-Object { -not $_.StartsWith($top) })) { return $null }
    $what = $file.Substring($top.Length)
    try { $m = Read-ZipText $path $file | ConvertFrom-Json } catch { Write-Host "$path`: $what is not valid JSON"; exit 1 }
    $plain = @($names | Where-Object { $_ -ne $file -and $_.Substring($top.Length) -notmatch '^(README|LICENSE|CHANGELOG)[^/]*$|\.(md|txt)$' })
    if ($what -eq 'mod.json') {  # Keystone (dazacode/keystone, docs/spec/mod-json.md)
        if ($m.spec -ne 1 -or $m.id -notmatch '^[a-z0-9-]+\.[a-z0-9-]+$' -or -not $m.name -or -not $m.version) {
            Write-Host "$path`: mod.json needs spec 1, an id (author.name), a name and a version"; exit 1
        }
        $fw = "$($m.framework.id)"
        $why = switch ("$($m.kind)") {
            'plugin' { if ($fw -notin 'vicehook', 'scripthook-vi', 'vise') { "a plugin for $(if ($fw) { $fw } else { 'no framework' }), which needs Keystone's own loader" } }
            'script' { "a script for $fw, and ViceHook runs only Lua scripts (as its own mods)" }
            'framework' { 'a mod framework itself, and ViceHook is one already' }
            default { "a $($m.kind) mod, for a framework that serves files" }
        }
        if ($why) { Write-Host "$path`: $($m.id) is $why. Not installed."; exit 1 }
        $entries = @("$top$($m.entry)")
        $id = $m.id.Replace('.', '_')
    } else {  # VISE (letilav0/VISE, docs/luau-cookbook.md: mods.json)
        if ($m.schema -ne 'vise.mod_package.v1' -or $m.id -notmatch '^[A-Za-z0-9_-]{1,64}$' -or -not $m.name -or -not $m.version) {
            Write-Host "$path`: mods.json needs schema vise.mod_package.v1, an id, a name and a version"; exit 1
        }
        $luau = @($names | Where-Object { $_ -like '*.luau' })
        if ($luau -or "$($m.type)" -eq 'luau') { Write-Host "$path`: $($m.id) is a Luau mod, which needs VISE's Luau runtime. Not installed."; exit 1 }
        $entries = @($m.files | ForEach-Object { "$top$_" })
        $id = $m.id
    }
    $bad = @($entries | Where-Object { [IO.Path]::GetExtension($_) -notin '.asi', '.dll' -or $names -notcontains $_ })
    if (-not $entries -or $bad) { Write-Host "$path`: $(if ($bad) { "$($bad[0]) is not an .asi or .dll in the zip" } else { 'no plugin file is named' })"; exit 1 }
    $rest = @($plain | Where-Object { $_ -notin $entries })
    if ($rest) { Write-Host "$path`: $($rest[0]) is beside the plugin, and this installer places only the plugin. Not installed."; exit 1 }
    $from = @{}
    foreach ($e in $entries) { $from[$e.Split('/')[-1]] = $e }
    $ours = @($from.Keys | Where-Object { $_ -in 'ViceHook.dll', 'ViceMenu.asi', 'ViceLua.asi', 'ViceLuau.asi', 'ViceModSdk.asi', 'ViceJS.asi', 'xinput1_4.dll', 'vicerpf_mods.dll' })
    if ($ours) { Write-Host "$path`: a package never carries $($ours[0]) (ViceHook and the loaders come from their own releases)"; exit 1 }
    [pscustomobject]@{ Path = $path; Id = $id; Name = $m.name; Version = $m.version; Count = $names.Count; Package = $true
                       Scripts = $false; Asi = @($from.Keys); AsiFrom = $from; Data = $null }
}
# VISE's .vmod (schema vise.vmod.v1, letilav0/VISE scripts/vise-manage.py): a zip with vmod.json on top, whose files
# list gives every other file's SHA-256. Only plugins\<file>.asi or .dll become a package here; the rest needs VISE.
function Read-Vmod([string]$path, [string[]]$names) {
    try { $m = Read-ZipText $path 'vmod.json' | ConvertFrom-Json } catch { Write-Host "$path`: vmod.json is not valid JSON"; exit 1 }
    if ($m.schema -ne 'vise.vmod.v1') { return $null }
    if ($m.id -notmatch '^[a-z0-9]+(-[a-z0-9]+)*$' -or $m.id.Length -gt 64 -or -not $m.name -or -not $m.version -or -not $m.files) {
        Write-Host "$path`: vmod.json needs an id (lowercase letters, digits and -), a name, a version and its files"; exit 1
    }
    $payload = @($names | Where-Object { $_ -ne 'vmod.json' })
    $listed = @($m.files.PSObject.Properties | ForEach-Object Name)
    $odd = @($payload | Where-Object { $_ -notin $listed }) + @($listed | Where-Object { $_ -notin $payload })
    if ($odd) { Write-Host "$path`: $($odd[0]) is in the zip or in vmod.json's files, not both. Not installed."; exit 1 }
    $zip = [IO.Compression.ZipFile]::OpenRead($path)
    try { $bad = @($payload | Where-Object { (Get-Sha256 (Get-EntryBytes $zip $_)) -ne $m.files.$_ }) } finally { $zip.Dispose() }
    if ($bad) { Write-Host "$path`: $($bad[0])'s SHA-256 is not the one vmod.json gives. Not installed."; exit 1 }
    $deps = @($m.depends | Where-Object { $_ })
    if ($deps) { Write-Host "$path`: $($m.id) needs $($deps -join ', ') first, which this installer can't check. Not installed."; exit 1 }
    foreach ($p in $payload) {
        $why = if ($p -like 'scripts/*') { "a Luau script, which needs VISE's Luau runtime" }
               elseif ($p -like 'mods/stream/*') { "a file for VISE's file overlay (vise-vfs)" }
               elseif ($p -like 'plugins/locales/*') { "a VISE menu translation" }
               elseif ($p -notmatch '^plugins/[^/]+\.(asi|dll)$') { 'not a plugin' }
        if ($why) { Write-Host "$path`: $p is $why. Not installed."; exit 1 }
    }
    $from = @{}
    foreach ($p in $payload) { $from[$p.Split('/')[-1]] = $p }
    $ours = @($from.Keys | Where-Object { $_ -in 'ViceHook.dll', 'ViceMenu.asi', 'ViceLua.asi', 'ViceLuau.asi', 'ViceModSdk.asi', 'ViceJS.asi', 'xinput1_4.dll', 'vicerpf_mods.dll', 'vise_core.dll' })
    if ($ours) { Write-Host "$path`: a package never carries $($ours[0]) (ViceHook and the loaders come from their own releases)"; exit 1 }
    [pscustomobject]@{ Path = $path; Id = $m.id; Name = $m.name; Version = $m.version; Count = $names.Count; Package = $true
                       Scripts = $false; Asi = @($from.Keys); AsiFrom = $from; Data = $null }
}
# install.bat starts this script with -File, which hands -Mod a.zip,b.zip over as one string
$Mod = @($Mod | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$FromList = @($FromList | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$RemoveMod = @($RemoveMod | ForEach-Object { $_ -split ',' } | Where-Object { $_ })

# The mod list (docs/PACKAGE.md, "From the mod list"): link-only entries, each its author's own release with the size
# and SHA-256 approved. -ListMods shows it; -FromList <ids> downloads each entry, checks it and installs it as -Mod
# would. A list on this PC (a path or file:// address) may name files on this PC too; one from the web, only GitHub
# release downloads.
$listEntries = @()
if ($ListMods -or $FromList) {
    $local = $ListUrl -notmatch '^https?://'
    try {
        if ($local) {
            $listPath = if ($ListUrl -match '^file:') { ([Uri]$ListUrl).LocalPath } else { (Resolve-Path -LiteralPath $ListUrl).Path }
            $listText = [IO.File]::ReadAllText($listPath)
        } else {
            $wc = New-Object Net.WebClient; $wc.Headers['User-Agent'] = 'ViceHook'; $wc.Encoding = [Text.Encoding]::UTF8
            $listText = $wc.DownloadString($ListUrl)
        }
        $list = $listText | ConvertFrom-Json
    } catch { Write-Host "The mod list could not be read from $ListUrl ($($_.Exception.Message)). Nothing was changed."; exit 1 }
    if ($list.schema -ne 1 -or $null -eq $list.mods) { Write-Host "$ListUrl is not a mod list (schema 1). Nothing was changed."; exit 1 }
    $listDir = if ($local) { Split-Path $listPath } else { $null }
    if ($ListMods) {
        Write-Host "Mod list ($ListUrl): links to each author's own release, not checked by ViceHook."
        foreach ($e in @($list.mods)) { Write-Host ("  {0,-24} {1} {2} by {3}: {4}" -f $e.id, $e.name, $e.version, $e.author, $e.summary) }
        if (-not $FromList) { exit 0 }
    }
    $never = 'ViceHook.dll', 'ViceMenu.asi', 'ViceLua.asi', 'xinput1_4.dll', 'vicerpf_mods.dll', 'Kerosene.asi'
    foreach ($id in $FromList) {
        $e = @($list.mods | Where-Object { $_.id -eq $id })[0]
        if (-not $e) { Write-Host "$id is not in the mod list. Nothing was changed. (-ListMods shows it.)"; exit 1 }
        $url = "$($e.url)"
        $okUrl = $url -match '^https://github\.com/[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+/releases/download/[^/?#]+/[^/?#]+$'
        if (-not $okUrl -and $local -and $url -notmatch '^[a-z]+://' -and $url -notmatch '\.\.') { $okUrl = $true; $url = Join-Path $listDir $url }
        if (-not $okUrl) { Write-Host "$id`: its download is not a GitHub release file ($($e.url)). Nothing was changed."; exit 1 }
        if ("$($e.sha256)" -notmatch '^[0-9a-f]{64}$' -or [long]$e.size -lt 1) { Write-Host "$id`: the list gives no size and SHA-256 for it. Nothing was changed."; exit 1 }
        try {
            $bytes = if ($url -match '^https://') { $wc = New-Object Net.WebClient; $wc.Headers['User-Agent'] = 'ViceHook'; $wc.DownloadData($url) } else { [IO.File]::ReadAllBytes($url) }
        } catch { Write-Host "$id`: $($e.url) could not be downloaded ($($_.Exception.Message)). Nothing was changed."; exit 1 }
        $got = (Get-Sha256 $bytes).ToLower()
        if ($bytes.Length -ne [long]$e.size -or $got -ne $e.sha256) {
            Write-Host "$id`: the download is not the file the list approved ($($bytes.Length) bytes, SHA-256 $got; the list has $($e.size) and $($e.sha256)). Nothing was changed."; exit 1
        }
        $tmpDir = Join-Path ([IO.Path]::GetTempPath()) "ViceHook-list-$PID"
        New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null
        $zipPath = Join-Path $tmpDir "$id.zip"
        [IO.File]::WriteAllBytes($zipPath, $bytes)
        Write-Host "$($e.name) $($e.version) by $($e.author), from the mod list: $($e.url) (size and SHA-256 checked; not checked by ViceHook)"
        if (-not @($e.copy)) { $Mod += $zipPath; continue }  # a Lua mod zip or a mod package: -Mod reads it
        # Copy rules, as the list gives them: a file to a name, or a folder (from ending in /) to a folder
        if ($id -notmatch '^[A-Za-z0-9_-]{1,64}$') { Write-Host "$id is not a package id. Nothing was changed."; exit 1 }
        $zip = [IO.Compression.ZipFile]::OpenRead($zipPath)
        # some zips made on Windows store \ between folders: matched as /, read by their own name
        $byName = [ordered]@{}
        try { foreach ($x in @($zip.Entries | Where-Object { $_.Name })) { $byName[$x.FullName.Replace('\', '/')] = $x.FullName } } finally { $zip.Dispose() }
        $names = @($byName.Keys)
        if (@($names | Where-Object { $_ -match '(^|/)\.\.(/|$)|:|^/' }).Count) { Write-Host "$id`: its zip has a path that leaves its folder. Nothing was changed."; exit 1 }
        $files = [ordered]@{}  # path in the mods folder -> entry
        foreach ($c in @($e.copy)) {
            $from, $to = "$($c.from)", "$($c.to)"
            $hits = if ($from.EndsWith('/')) { @($names | Where-Object { $_.StartsWith($from) } | ForEach-Object { @{ e = $_; t = $to + $_.Substring($from.Length) } }) }
                    elseif ($names -contains $from) { @(@{ e = $from; t = $to }) } else { @() }
            if (-not $hits) { Write-Host "$id`: $from is not in its zip. Nothing was changed."; exit 1 }
            foreach ($h in $hits) {
                $t2 = $h.t.Replace('/', '\')
                if (-not $t2 -or $t2 -match '(^|\\)\.\.(\\|$)|:|^\\' -or $t2.EndsWith('\')) { Write-Host "$id`: $($h.t) leaves the mods folder. Nothing was changed."; exit 1 }
                if ($t2.Split('\')[-1] -in $never) { Write-Host "$id`: it would put $($t2.Split('\')[-1]) in the mods folder, which comes from its own release. Nothing was changed."; exit 1 }
                $files[$t2] = $byName[$h.e]
            }
        }
        $asi = [ordered]@{}; $other = [ordered]@{}
        foreach ($k in $files.Keys) { if ($k -notmatch '\\' -and $k -match '\.(asi|dll)$') { $asi[$k] = $files[$k] } else { $other[$k] = $files[$k] } }
        $listEntries += [pscustomobject]@{ Path = $zipPath; Id = $id; Name = "$($e.name)"; Version = "$($e.version)"; Count = $names.Count; Package = $true
                                        Scripts = $false; Asi = @($asi.Keys); AsiFrom = $asi; Files = $other; Data = $null }
    }
}
$mods = @($listEntries)
foreach ($z in $Mod) {
    if (-not (Test-Path -LiteralPath $z -PathType Leaf)) { Write-Host "No file $z"; exit 1 }
    $full = (Resolve-Path -LiteralPath $z).Path
    # Nerr's .vmod has the same name as VISE's but no published format: only VISE's is read
    $nerr = "$z is a .vmod that isn't VISE's (no vmod.json with schema vise.vmod.v1), as Nerr's are. Those can't be installed yet."
    try {
        $zip = [IO.Compression.ZipFile]::OpenRead($full)
        try { $names = @($zip.Entries | Where-Object { $_.Name } | ForEach-Object { $_.FullName }) } finally { $zip.Dispose() }
    } catch { Write-Host $(if ($z -like '*.vmod') { $nerr } else { "$z is not a zip" }); exit 1 }
    if (@($names | Where-Object { $_ -match '(^|/)\.\.(/|$)|\\|:' }).Count) { Write-Host "$z has a path that leaves its folder: refused"; exit 1 }
    if ($names -contains 'vicemod.json') { $mods += Read-Package $full $names; continue }
    if ($names -contains 'vmod.json' -and ($o = Read-Vmod $full $names)) { $mods += $o; continue }
    if ($z -like '*.vmod') { Write-Host $nerr; exit 1 }
    if ($o = Read-OtherPackage $full $names) { $mods += $o; continue }
    $ids = @($names | ForEach-Object { if ($_ -match '^scripts/([A-Za-z0-9_-]+)/[^:\\]+$') { $Matches[1] } else { '' } } | Sort-Object -Unique)
    $bad = $ids.Count -ne 1 -or -not $ids[0] -or ($names -notcontains "scripts/$($ids[0])/main.lua")
    if ($bad) { Write-Host "$z is not a Lua mod zip (every file under scripts/<id>/, with scripts/<id>/main.lua) nor a mod package (vicemod.json, Keystone's mod.json or VISE's mods.json on top)"; exit 1 }
    $mods += [pscustomobject]@{ Path = $full; Id = $ids[0]; Count = $names.Count; Package = $false; Scripts = $true; Asi = @(); Data = $null }
}

if (($Mod -or $FromList) -and $RemoveMod) { Write-Host 'Give -Mod or -RemoveMod, not both.'; exit 1 }
$modes = @(@{ Mod = [bool]($Mod -or $FromList); RemoveMod = [bool]$RemoveMod; Update = [bool]($Update -or $UpdateUrl); Uninstall = [bool]$Uninstall
              Doctor = [bool]$Doctor; Toggle = [bool]$Toggle }.GetEnumerator() | Where-Object { $_.Value } | ForEach-Object { "-$($_.Key)" })
if ($modes.Count -gt 1) { Write-Host "Give one of $($modes -join ', '), not more."; exit 1 }
foreach ($n in $Toggle) {
    if ($n -notmatch '^[^\\/:*?"<>|]+\.(asi|dll)$') { Write-Host "$n is not a .asi or .dll file name"; exit 1 }
}
foreach ($r in $RemoveMod) { if ($r -notmatch '^[A-Za-z0-9_-]{1,64}$') { Write-Host "$r is not a package id"; exit 1 } }
$packages = @($mods | Where-Object { $_.Package })
if ($packages -or $RemoveMod) {
    $running = @(Get-Process -Name $GameProcess -ErrorAction SilentlyContinue | ForEach-Object { "$($_.ProcessName).exe" } | Sort-Object -Unique)
    if ($running) { Write-Host "The game is running ($($running -join ', ')): close it, then run this again. Nothing was changed."; exit 1 }
}
$ask = -not $NoPrompt -and -not $DryRun -and [Environment]::UserInteractive -and -not [Console]::IsInputRedirected
$settingsFile = Join-Path $LocalAppData 'ViceHook\installer.json'  # the game folder, once given
$vicerpfExe = $null
# vicerpf and the game folder, for a package's data\ (installing it, or removing a package that has one)
function Get-Vicerpf {
    if ($script:vicerpfExe) { return $script:vicerpfExe }
    $found = if ($Vicerpf) { $Vicerpf }
             elseif ($c = Get-Command vicerpf -CommandType Application -ErrorAction SilentlyContinue) { $c[0].Source }
             elseif ([IO.File]::Exists((Join-Path $PSScriptRoot 'vicerpf\vicerpf.exe'))) { Join-Path $PSScriptRoot 'vicerpf\vicerpf.exe' }
             elseif ([IO.File]::Exists((Join-Path $PSScriptRoot 'vicerpf.exe'))) { Join-Path $PSScriptRoot 'vicerpf.exe' }
    if ($found -and [IO.File]::Exists($found)) { return ($script:vicerpfExe = $found) }
    if ($Vicerpf) { Write-Host "No vicerpf at $Vicerpf"; exit 1 }
    if ($DryRun -and $GetVicerpf) { Write-Host "vicerpf $($vicerpfPin.Version) would be downloaded"; return ($script:vicerpfExe = 'vicerpf.exe') }
    $get = $GetVicerpf -or ($ask -and (Read-Host "A package's data\ needs vicerpf, which isn't on this PC. Download vicerpf $($vicerpfPin.Version) from GitHub? (y/n)") -match '^y')
    if (-not $get) {
        Write-Host "A package's data\ needs vicerpf, and none was found: give it with -Vicerpf <vicerpf.exe>, or add -GetVicerpf to download vicerpf $($vicerpfPin.Version). Nothing was changed."
        exit 1
    }
    $zip = Join-Path ([IO.Path]::GetTempPath()) "vicerpf-$($vicerpfPin.Version)-$PID.zip"
    try { (New-Object Net.WebClient).DownloadFile($VicerpfUrl, $zip) } catch { Write-Host "vicerpf could not be downloaded from $VicerpfUrl`: $_"; exit 1 }
    $h = Get-Sha256 ([IO.File]::ReadAllBytes($zip))
    if ($h -ne $vicerpfPin.Sha256) {
        Remove-Item -LiteralPath $zip -Force
        Write-Host "The vicerpf download's SHA-256 is $h, not the $($vicerpfPin.Sha256) of vicerpf $($vicerpfPin.Version): not used. Nothing was changed."
        exit 1
    }
    $to = Join-Path $PSScriptRoot 'vicerpf'
    if (Test-Dir "$to.new") { Remove-Item -LiteralPath "$to.new" -Recurse -Force }
    [IO.Compression.ZipFile]::ExtractToDirectory($zip, "$to.new")  # not Expand-Archive (see -Update)
    Remove-Item -LiteralPath $zip -Force
    $exe = Get-ChildItem -LiteralPath "$to.new" -Recurse -Filter vicerpf.exe | Select-Object -First 1
    # The loader goes in beside vicerpf.exe before the folder takes its place, so a failed download changes nothing
    $dll = Join-Path $exe.DirectoryName 'vicerpf_mods.dll'
    if (-not [IO.File]::Exists($dll)) {
        $bad = $null
        try { (New-Object Net.WebClient).DownloadFile($VicerpfLoaderUrl, $dll) } catch { $bad = "vicerpf_mods.dll could not be downloaded from ${VicerpfLoaderUrl}: $_" }
        if (-not $bad) {
            $h = Get-Sha256 ([IO.File]::ReadAllBytes($dll))
            if ($h -ne $loaderPin.Sha256) { $bad = "The vicerpf_mods.dll download's SHA-256 is $h, not the $($loaderPin.Sha256) of vicerpf-modloader $($loaderPin.Version): not used" }
        }
        if ($bad) {
            Remove-Item -LiteralPath "$to.new" -Recurse -Force -ErrorAction SilentlyContinue
            Write-Host "$bad. Nothing was changed."
            exit 1
        }
    }
    if (Test-Dir $to) { Remove-Item -LiteralPath $to -Recurse -Force }
    Move-Item -LiteralPath $exe.DirectoryName -Destination $to
    Remove-Item -LiteralPath "$to.new" -Recurse -Force -ErrorAction SilentlyContinue
    Write-Host "vicerpf $($vicerpfPin.Version) and its loader downloaded to $to (SHA-256 checked)"
    return ($script:vicerpfExe = Join-Path $to 'vicerpf.exe')
}
function Get-GameDir {
    $dir = $GameDir
    if (-not $dir -and [IO.File]::Exists($settingsFile)) { try { $dir = ([IO.File]::ReadAllText($settingsFile) | ConvertFrom-Json).gameDir } catch { } }
    if (-not $dir -and $ask) { $dir = Read-Host 'The game folder (the one with game_scarlett_master.exe)' }
    if (-not $dir) { Write-Host "A package's data\ needs the game folder: give it with -GameDir <folder>. Nothing was changed."; exit 1 }
    if (-not [IO.File]::Exists((Join-Path $dir 'game_scarlett_master.exe'))) { Write-Host "No game_scarlett_master.exe in $dir`: that is not the game folder. Nothing was changed."; exit 1 }
    if (-not $DryRun) {
        New-Item -ItemType Directory -Force -Path (Split-Path $settingsFile) | Out-Null
        [IO.File]::WriteAllText($settingsFile, (@{ gameDir = $dir } | ConvertTo-Json))
    }
    $dir
}
if (@($packages | Where-Object { $_.Data })) { $null = Get-Vicerpf; $GameDir = Get-GameDir }

# -Update: the release zip, checked against its .sha256 before anything is changed; then installed as from bin\
if ($Update -or $UpdateUrl) {
    $url = $UpdateUrl
    if (-not $url) {
        try {
            $rel = Invoke-RestMethod -Uri 'https://api.github.com/repos/0x000NULL/vicehook/releases/latest' -Headers @{ 'User-Agent' = 'ViceHook' }
            $url = @($rel.assets | Where-Object { $_.name -match '^ViceHook-[\d.]+-windows-x64\.zip$' } | ForEach-Object browser_download_url)[0]
        } catch { }
        if (-not $url) { Write-Host 'GitHub did not answer with the latest release. Nothing was changed.'; exit 1 }
    }
    $tmp = Join-Path ([IO.Path]::GetTempPath()) "vicehook-update-$PID"
    if (Test-Dir $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force }
    New-Item -ItemType Directory -Path $tmp | Out-Null
    $zipFile = Join-Path $tmp 'release.zip'
    try {
        $wc = New-Object Net.WebClient
        $wc.DownloadFile($url, $zipFile)
        $sumText = $wc.DownloadString("$url.sha256")
    } catch { Write-Host "The release could not be downloaded from $url`: $_. Nothing was changed."; exit 1 }
    $want = if ($sumText -match '([0-9A-Fa-f]{64})') { $Matches[1].ToUpper() }
    $got = Get-Sha256 ([IO.File]::ReadAllBytes($zipFile))
    if (-not $want -or $got -ne $want) {
        Write-Host "The download's SHA-256 is $got, not the $want its .sha256 file gives: not installed. Nothing was changed."
        Remove-Item -LiteralPath $tmp -Recurse -Force
        exit 1
    }
    # Not Expand-Archive: Windows PowerShell started from PowerShell 7 gets 7's Archive module, which fails here
    [IO.Compression.ZipFile]::ExtractToDirectory($zipFile, "$tmp\release")
    $From = Join-Path "$tmp\release" 'bin'
    Write-Host "Downloaded $url (SHA-256 checked): installing it"
}

$files = @()
$new = @{}         # file name -> SHA-256 of the file in bin\
$mine = 'unknown'  # the version of bin\ViceHook.dll
if (-not $mods -and -not $RemoveMod -and -not $Uninstall -and -not $Toggle -and -not ($Doctor -and -not (Test-Dir $From))) {
    # ViceHook.dll first: the files built for it wait when it can't be replaced
    # Never the loader (xinput1_4.dll): it goes beside a layer's program, and only with -Loader
    $files = @(Get-ChildItem -LiteralPath $From -File -ErrorAction SilentlyContinue |
               Where-Object { $_.Extension -in '.dll', '.asi' -and $_.Name -ne 'xinput1_4.dll' } |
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
function Write-LoaderNote([string]$dir) {
    if ([IO.File]::Exists((Join-Path $dir 'vise_core.dll'))) {
        Write-Host "VISE is installed in $dir, with its own ViceHook.dll: left as it is. Only one ViceHook can run in a layer, and VISE says a ViceHook.dll in mods\ can load before its own: if VISE's plugins or ViceHook's stop loading, keep one of the two."
    }
    if (Test-Loader (Read-Bytes (Join-Path $dir 'xinput1_4.dll'))) {
        Write-Host "$dir has the ViceHook loader (xinput1_4.dll). It loads mods\ViceHook.dll, so it starts this ViceHook as well; a layer that loads its own mods doesn't need it (install.bat -RemoveLoader `"$dir`")."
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
    # VIctory keeps its data in VICTORY_HOME when that is set
    if (-not (Test-Dir $VictoryHome) -and (Test-Dir (Join-Path $LocalAppData 'victory'))) {
        Add-Target 'VIctory' (Join-Path $LocalAppData 'victory\mods')
        Write-LoaderNote (Join-Path $LocalAppData 'victory')
    }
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
if (Test-Dir $VictoryHome) { Add-Target 'VIctory' (Join-Path $VictoryHome 'mods') }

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
            if ([IO.File]::Exists((Join-Path $dir 'ViceHook.dll')) -and -not [IO.File]::Exists((Join-Path $dir 'vise_core.dll'))) {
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
# The latest full release of Kerosene: its zip, checked against the release's SHA256SUMS, read into memory once.
# Returns the version and the files a mods folder gets (Kerosene.asi and Kerosene\...), or $null after saying why.
$kerosene = $null
function Get-Kerosene {
    if ($script:kerosene) { return $script:kerosene }
    if ($script:kerosene -eq $false) { return $null }
    $why = $null
    try {
        $wc = New-Object Net.WebClient
        $wc.Headers['User-Agent'] = 'ViceHook'
        $rel = $wc.DownloadString($KeroseneUrl) | ConvertFrom-Json
        # Two zips per release (larp, victory-darner) whose Kerosene files are the same; they differ in Ashton's installers
        $asset = @($rel.assets | Where-Object { $_.name -match '^Kerosene-(.+)-(victory-darner|larp)\.zip$' } | Sort-Object { $_.name -notlike '*-victory-darner.zip' })[0]
        $sums = @($rel.assets | Where-Object { $_.name -match '^Kerosene-.+-SHA256SUMS\.txt$' })[0]
        if ($rel.prerelease -or $rel.draft) { $why = "release $($rel.tag_name) is not a full release" }
        elseif (-not $asset -or -not $sums) { $why = "release $($rel.tag_name) has no Kerosene zip and SHA256SUMS file by the names this installer knows" }
        else {
            $ver = $asset.name -replace '^Kerosene-(.+)-(victory-darner|larp)\.zip$', '$1'
            $bytes = $wc.DownloadData($asset.browser_download_url)
            $want = @($wc.DownloadString($sums.browser_download_url) -split "`n" | ForEach-Object {
                if ($_.Trim() -match '^([0-9A-Fa-f]{64}) +\*?(.+)$' -and $Matches[2] -eq $asset.name) { $Matches[1].ToUpper() } })[0]
            $got = Get-Sha256 $bytes
            if ($got -ne $want) { $why = "$($asset.name)'s SHA-256 is $got, not the $want of its SHA256SUMS file" }
            else {
                $zip = New-Object IO.Compression.ZipArchive (New-Object IO.MemoryStream (, $bytes))
                try {
                    $names = @($zip.Entries | ForEach-Object FullName)
                    $files = [ordered]@{}  # path in the mods folder -> bytes
                    if (@($names | Where-Object { $_ -match '(^|/)\.\.(/|$)|\\|:|^/' }).Count) { $why = "$($asset.name) has a path that leaves its folder" }
                    else {
                        foreach ($e in @($zip.Entries | Where-Object { $_.Name -and ($_.FullName -eq 'mods/Kerosene.asi' -or $_.FullName -like 'mods/Kerosene/*') })) {
                            $files[$e.FullName.Substring(5).Replace('/', '\')] = Get-EntryBytes $zip $e.FullName
                        }
                        if (-not $files.Contains('Kerosene.asi')) { $why = "$($asset.name) has no mods/Kerosene.asi" }
                    }
                } finally { $zip.Dispose() }
            }
        }
    } catch { $why = "it could not be downloaded from $KeroseneUrl ($($_.Exception.Message))" }
    if ($why) {
        Write-Host "Kerosene was not installed: $why. ViceMenu is installed instead."
        $script:kerosene = $false
        return $null
    }
    Write-Host "Kerosene v$ver from github.com/ACDevkit/Kerosene ($($asset.name), SHA-256 checked)"
    $script:kerosene = [pscustomobject]@{ Version = $ver; Files = $files }
    $script:kerosene
}
# Kerosene's files into the mods folder DIR. Returns the ones placed (file, sha256) for ViceHook-installed.json, or
# $null when one was not.
function Install-Kerosene([string]$dir, $k) {
    $would = if ($DryRun) { 'would be ' } else { '' }
    $to = Join-Path $dir 'Kerosene.asi'
    if ([IO.File]::Exists("$to.disabled") -or [IO.File]::Exists("$to.off")) { Write-Host ($row -f 'Kerosene.asi', "kept off (turned off here), Kerosene not updated"); return , @() }
    $placed = @(); $count = 0
    try {
        foreach ($n in $k.Files.Keys) {
            $b = $k.Files[$n]
            $h = Get-Sha256 $b
            $out = Join-Path $dir $n
            $old = Read-Bytes $out
            if ($null -eq $old -or (Get-Sha256 $old) -ne $h) {
                if (-not $DryRun) {
                    New-Item -ItemType Directory -Force -Path (Split-Path $out) | Out-Null
                    [IO.File]::WriteAllBytes($out, $b)
                }
                $count++
            }
            $placed += [ordered]@{ file = $n; sha256 = $h }
        }
    } catch { Write-Host ($row -f 'Kerosene', "NOT installed (in use? close the game and run this again): $_"); return $null }
    Write-Host ($row -f 'Kerosene', $(if ($count) { "v$($k.Version): $count of its $($k.Files.Count) files ${would}copied" } else { "v$($k.Version), already this version" }))
    , $placed
}

# A package's three parts into the mods folder DIR, and its record ViceHook-mods\<id>.json there. Returns $false when a
# part was not installed.
function Install-Package([string]$dir, $m) {
    $would = if ($DryRun) { 'would be ' } else { '' }
    $ok = $true
    $parent = [IO.Path]::GetDirectoryName($dir)
    $bak = if ($parent) { Join-Path $parent 'ViceHook-backup' } else { Join-Path $LocalAppData 'ViceHook-backup' }
    Write-Host "  $($m.Name) $($m.Version) ($($m.Id)):"
    $record = [ordered]@{ id = $m.Id; name = $m.Name; version = $m.Version; asi = @(); scripts = $m.Scripts; data = $m.Data; loose = @() }
    $zip = [IO.Compression.ZipFile]::OpenRead($m.Path)
    try {
        foreach ($a in $m.Asi) {
            $to = Join-Path $dir $a
            if ([IO.File]::Exists("$to.disabled") -or [IO.File]::Exists("$to.off")) { Write-Host ($row -f $a, "kept off (turned off in VODKA's launcher)"); continue }
            $b = Get-EntryBytes $zip $(if ($m.AsiFrom) { $m.AsiFrom[$a] } else { "asi/$a" })
            $h = Get-Sha256 $b
            $old = Read-Bytes $to
            $state = 'added'
            try {
                if ($null -ne $old -and (Get-Sha256 $old) -eq $h) { $state = 'already this file' }
                else {
                    if ($null -ne $old) { $state = "replaced; backup: $(Backup-File $bak $a $old)" }
                    if (-not $DryRun) { [IO.File]::WriteAllBytes($to, $b) }
                    $state = "$would$state"
                }
                $record.asi += [ordered]@{ file = $a; sha256 = $h }
            } catch { $state = 'NOT installed (in use? no access?)'; $ok = $false }
            Write-Host ($row -f $a, "$state (not checked by ViceHook; SHA-256 $h)")
        }
        if ($m.Files -and $m.Files.Count) {
            # a mod-list entry's other files (its config folder beside the plugin), each recorded so -RemoveMod takes it out
            $record.files = @()
            $n = 0; $changedFiles = 0
            foreach ($f in $m.Files.Keys) {
                $to = Join-Path $dir $f
                $b = Get-EntryBytes $zip $m.Files[$f]
                $h = Get-Sha256 $b
                $old = Read-Bytes $to
                try {
                    if ($null -eq $old -or (Get-Sha256 $old) -ne $h) {
                        if ($null -ne $old) { $null = Backup-File $bak $f.Replace('\', '_') $old }
                        if (-not $DryRun) { New-Item -ItemType Directory -Force -Path (Split-Path $to) | Out-Null; [IO.File]::WriteAllBytes($to, $b) }
                        $changedFiles++
                    }
                    $record.files += [ordered]@{ file = $f; sha256 = $h }
                    $n++
                } catch { Write-Host ($row -f $f, 'NOT installed (in use? no access?)'); $ok = $false }
            }
            $top = @($m.Files.Keys | ForEach-Object { $_.Split('\')[0] } | Sort-Object -Unique) -join ', '
            Write-Host ($row -f $top, "$would$changedFiles of $n $(if ($n -eq 1) { 'file' } else { 'files' }) written$(if ($changedFiles -lt $n) { ' (the rest already these files)' })")
        }
        if ($m.Scripts) {
            $to = Join-Path $dir "scripts\$($m.Id)"
            $state = if (Test-Dir $to) { 'updated (its saved files kept)' } else { 'added' }
            if (-not $DryRun) {
                try {
                    foreach ($e in @($zip.Entries | Where-Object { $_.Name -and $_.FullName -like "scripts/$($m.Id)/*" })) {
                        $out = Join-Path $dir ($e.FullName.Replace('/', '\'))
                        New-Item -ItemType Directory -Force -Path (Split-Path $out) | Out-Null
                        [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $out, $true)
                    }
                } catch { $state = 'NOT installed (a file in use?)'; $ok = $false }
            }
            Write-Host ("  scripts\{0,-18} {1}" -f $m.Id, $(if ($state -like "NOT*") { $state } else { "$would$state" }))
            if (-not (Test-Path -LiteralPath (Join-Path $dir 'ViceMenu.asi')) -and -not (Test-Path -LiteralPath (Join-Path $dir 'ViceLua.asi'))) { Write-Host "  No ViceMenu.asi or ViceLua.asi here: install ViceHook too, or the Lua part won't run" }
        }
        if ($m.Loose) {
            # loose files: copied to loose\<id>\<mount>\<path>; vicerpf_mods.dll reads them in place of the game's, nothing
            # rebuilt. An update first takes out the last version's files it no longer has.
            $to = Join-Path $dir "loose\$($m.Id)"
            $state = if (Test-Dir $to) { 'updated' } else { 'added' }
            $old = Join-Path $dir "ViceHook-mods\$($m.Id).json"
            if ([IO.File]::Exists($old)) {
                try { $prev = @(([IO.File]::ReadAllText($old) | ConvertFrom-Json).loose) } catch { $prev = @() }
                if ($prev) { $null = Remove-LooseFiles $dir $m.Id $prev $m.Loose }
            }
            try {
                foreach ($f in $m.Loose) {
                    $out = Join-Path $to ($f.Replace('/', '\'))
                    if (-not $DryRun) {
                        New-Item -ItemType Directory -Force -Path (Split-Path $out) | Out-Null
                        [IO.Compression.ZipFileExtensions]::ExtractToFile($zip.GetEntry("data/$f"), $out, $true)
                        $record.loose += [ordered]@{ file = $f; sha256 = (Get-FileSha256 $out) }
                    }
                }
            } catch { $state = 'NOT installed (a file in use?)'; $ok = $false }
            $what = if ($state -like 'NOT*') { $state } else { "$would$state, $($m.Loose.Count) files read in place of the game's" }
            Write-Host ("  loose\{0,-18} {1}" -f $m.Id, $what)
            if (-not [IO.File]::Exists((Join-Path $dir 'vicerpf_mods.dll'))) {
                Write-Host "  No vicerpf_mods.dll here: loose files need vicerpf's mod loader, 0.2.0 or newer (github.com/0x000NULL/vicerpf-modloader)"
            }
        }
        if ($m.Data) {
            $root = [IO.Path]::GetPathRoot([IO.Path]::GetFullPath($dir))
            $free = [math]::Floor((New-Object IO.DriveInfo $root).AvailableFreeSpace / 1GB)
            if ($free -lt $MinFreeGB) {
                Write-Host ($row -f 'data', "NOT installed: $free GB free on $root, and a rebuild can need $MinFreeGB GB (-MinFreeGB)")
                $record.data = $null
                $ok = $false
            } elseif ($DryRun) { Write-Host ($row -f 'data', "would be installed by vicerpf mod install ($($m.Data))") }
            else {
                $tmp = Join-Path ([IO.Path]::GetTempPath()) "vicemod-$($m.Id)-$PID"
                if (Test-Dir $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force }
                foreach ($e in @($zip.Entries | Where-Object { $_.Name -and $_.FullName -like 'data/*' })) {
                    $out = Join-Path $tmp ($e.FullName.Substring(5).Replace('/', '\'))
                    New-Item -ItemType Directory -Force -Path (Split-Path $out) | Out-Null
                    [IO.Compression.ZipFileExtensions]::ExtractToFile($e, $out, $true)
                }
                $loader = Join-Path (Split-Path (Get-Vicerpf)) 'vicerpf_mods.dll'
                if (-not [IO.File]::Exists((Join-Path $dir 'vicerpf_mods.dll')) -and [IO.File]::Exists($loader)) {
                    Copy-Item -LiteralPath $loader -Destination $dir
                    Write-Host ($row -f 'vicerpf_mods.dll', "added (vicerpf's mod loader, from $(Split-Path $loader))")
                }
                $out = & (Get-Vicerpf) mod install $GameDir $tmp --mods $dir 2>&1
                $code = $LASTEXITCODE
                foreach ($l in $out) { Write-Host "    $l" }
                Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue
                if ($code -ne 0) { Write-Host ($row -f 'data', "NOT installed: vicerpf mod install failed (exit $code)"); $record.data = $null; $ok = $false }
                else { Write-Host ($row -f 'data', "installed by vicerpf ($($m.Data))") }
            }
        }
    } finally { $zip.Dispose() }
    if (-not $DryRun) {
        $rec = Join-Path $dir 'ViceHook-mods'
        New-Item -ItemType Directory -Force -Path $rec | Out-Null
        [IO.File]::WriteAllText((Join-Path $rec "$($m.Id).json"), ($record | ConvertTo-Json -Depth 4))
    }
    $ok
}
# What package ID put in the mods folder DIR, taken out again. Returns $false when a part was not removed.
function Remove-Package([string]$dir, [string]$id) {
    $would = if ($DryRun) { 'would be ' } else { '' }
    $file = Join-Path $dir "ViceHook-mods\$id.json"
    if (-not [IO.File]::Exists($file)) { Write-Host "  $id`: not installed here"; return $true }
    $r = [IO.File]::ReadAllText($file) | ConvertFrom-Json
    $ok = $true
    if ($r.data) { $null = Get-Vicerpf; $script:GameDir = Get-GameDir }  # before anything is removed
    Write-Host "  $($r.name) $($r.version) ($id):"
    foreach ($a in @($r.asi)) {
        $to = Join-Path $dir $a.file
        $b = Read-Bytes $to
        if ($null -eq $b) { Write-Host ($row -f $a.file, 'already gone'); continue }
        if ((Get-Sha256 $b) -ne $a.sha256) { Write-Host ($row -f $a.file, 'kept: it changed since the package put it there'); continue }
        try { if (-not $DryRun) { Remove-Item -LiteralPath $to -Force }; Write-Host ($row -f $a.file, "${would}removed") }
        catch { Write-Host ($row -f $a.file, 'NOT removed (in use?)'); $ok = $false }
    }
    if (@($r.files)) {
        $gone = 0; $kept = 0
        foreach ($f in @($r.files)) {
            $to = Join-Path $dir $f.file
            $b = Read-Bytes $to
            if ($null -eq $b) { continue }
            if ((Get-Sha256 $b) -ne $f.sha256) { $kept++; continue }  # changed since: the player's own edit
            try { if (-not $DryRun) { Remove-Item -LiteralPath $to -Force }; $gone++ } catch { $ok = $false }
        }
        if (-not $DryRun) {  # folders the files left empty
            foreach ($d in @($r.files | ForEach-Object { Split-Path (Join-Path $dir $_.file) } | Sort-Object -Unique -Descending { $_.Length })) {
                while ($d.Length -gt $dir.Length -and (Test-Dir $d) -and -not (Get-ChildItem -LiteralPath $d -Force)) { Remove-Item -LiteralPath $d -Force; $d = Split-Path $d }
            }
        }
        $top = @($r.files | ForEach-Object { $_.file.Split('\')[0] } | Sort-Object -Unique) -join ', '
        Write-Host ($row -f $top, "$would$gone $(if ($gone -eq 1) { 'file' } else { 'files' }) removed$(if ($kept) { ", $kept kept (changed since)" })")
    }
    if ($r.scripts -and (Test-Dir (Join-Path $dir "scripts\$id"))) {
        try { if (-not $DryRun) { Remove-Item -LiteralPath (Join-Path $dir "scripts\$id") -Recurse -Force }; Write-Host ("  scripts\{0,-18} {1}" -f $id, "${would}removed, with what the mod saved there") }
        catch { Write-Host ("  scripts\{0,-18} NOT removed (a file in use?)" -f $id); $ok = $false }
    }
    if (@($r.loose)) {
        $res = Remove-LooseFiles $dir $id $r.loose
        if (-not $res.Ok) { Write-Host ("  loose\{0,-18} NOT all removed (a file in use?)" -f $id); $ok = $false }
        else { Write-Host ("  loose\{0,-18} {1}{2} files removed" -f $id, $would, $res.Removed) }
    }
    if ($r.data) {
        if ($DryRun) { Write-Host ($row -f 'data', "would be removed by vicerpf mod uninstall ($($r.data))") }
        else {
            $out = & (Get-Vicerpf) mod uninstall $GameDir $r.data --mods $dir 2>&1
            $code = $LASTEXITCODE
            foreach ($l in $out) { Write-Host "    $l" }
            if ($code -ne 0) { Write-Host ($row -f 'data', "NOT removed: vicerpf mod uninstall failed (exit $code)"); $ok = $false }
            else { Write-Host ($row -f 'data', "removed by vicerpf ($($r.data))") }
        }
    }
    if ($ok -and -not $DryRun) { Remove-Item -LiteralPath $file -Force }
    $ok
}
# What this installer put in the mods folder DIR, taken out again: the files listed in its ViceHook-installed.json whose
# SHA-256 still matches; for a folder installed before 0.12.0 (no list), the official builds there. Settings stay.
function Uninstall-Here([string]$dir) {
    $would = if ($DryRun) { 'would be ' } else { '' }
    $recFile = Join-Path $dir 'ViceHook-installed.json'
    $list = @()
    if ([IO.File]::Exists($recFile)) {
        try { $list = @(([IO.File]::ReadAllText($recFile) | ConvertFrom-Json).files) }
        catch { Write-Host "  ViceHook-installed.json can't be read: nothing removed"; return $false }
    } else {
        foreach ($n in 'ViceHook.dll', 'ViceMenu.asi') {
            $b = Read-Bytes (Join-Path $dir $n)
            if ($null -ne $b -and $official[($h = Get-Sha256 $b)]) { $list += [pscustomobject]@{ file = $n; sha256 = $h } }
        }
        if (-not $list) { Write-Host '  Nothing of ViceHook here (no ViceHook-installed.json, and no official build)'; return $true }
    }
    $ok = $true
    foreach ($f in $list) {
        $to = Join-Path $dir $f.file
        $b = Read-Bytes $to
        if ($null -eq $b) { Write-Host ($row -f $f.file, 'already gone'); continue }
        if ((Get-Sha256 $b) -ne $f.sha256) { Write-Host ($row -f $f.file, 'kept: it changed since this installer put it there'); continue }
        try { if (-not $DryRun) { Remove-Item -LiteralPath $to -Force }; Write-Host ($row -f $f.file, "${would}removed") }
        catch { Write-Host ($row -f $f.file, 'NOT removed (in use? close the game and run this again)'); $ok = $false }
    }
    if ($ok -and -not $DryRun -and [IO.File]::Exists($recFile)) { Remove-Item -LiteralPath $recFile -Force }
    if (-not $DryRun -and (Test-Dir "$dir\Kerosene")) {  # its folders, once empty (Kerosene's own settings stay)
        @(Get-ChildItem -LiteralPath "$dir\Kerosene" -Recurse -Directory | Sort-Object { $_.FullName.Length } -Descending) + @(Get-Item -LiteralPath "$dir\Kerosene") |
            Where-Object { -not @(Get-ChildItem -LiteralPath $_.FullName -Force).Count } | ForEach-Object { Remove-Item -LiteralPath $_.FullName }
    }
    if (Test-Path -LiteralPath (Join-Path $dir 'ViceMenu.ini')) { Write-Host ($row -f 'ViceMenu.ini', 'kept (your settings), and scripts\: delete them by hand to start over') }
    $ok
}

# Files NAMES turned off (<file>.off) in DIR, or back on from .off or VODKA's .disabled. Returns $false when a rename failed.
function Toggle-Here([string]$dir, [string[]]$names) {
    $would = if ($DryRun) { 'would be ' } else { '' }
    $ok = $true
    foreach ($n in $names) {
        $to = Join-Path $dir $n
        $off = @("$to.off", "$to.disabled") | Where-Object { [IO.File]::Exists($_) } | Select-Object -First 1
        try {
            if ([IO.File]::Exists($to)) {
                if ([IO.File]::Exists("$to.off")) { Write-Host ($row -f $n, "NOT turned off: $n.off is there too"); $ok = $false; continue }
                if (-not $DryRun) { Move-Item -LiteralPath $to -Destination "$to.off" }
                Write-Host ($row -f $n, "${would}turned off ($n.off)")
            } elseif ($off) {
                if (-not $DryRun) { Move-Item -LiteralPath $off -Destination $to }
                Write-Host ($row -f $n, "${would}turned on")
            } else { Write-Host ($row -f $n, 'not here') }
        } catch { Write-Host ($row -f $n, 'NOT renamed (in use? close the game and run this again)'); $ok = $false }
    }
    $ok
}

# What is wrong in the mods folder DIR, one line each; returns how many problems.
function Doctor-Here([string]$dir) {
    $problems = 0
    function Say([string]$what, [string]$text, [bool]$problem = $false) {
        Write-Host ('  {0,-7} {1,-16} {2}' -f $(if ($problem) { 'PROBLEM' } else { 'ok' }), $what, $text)
        if ($problem) { $script:doctorProblems++ }
    }
    $script:doctorProblems = 0
    $ver = @{}
    foreach ($n in 'ViceHook.dll', 'ViceMenu.asi') {
        $b = Read-Bytes (Join-Path $dir $n)
        if ($null -eq $b) {
            if ([IO.File]::Exists((Join-Path $dir "$n.off")) -or [IO.File]::Exists((Join-Path $dir "$n.disabled"))) { Say $n 'turned off' ($n -eq 'ViceHook.dll'); continue }
            Say $n 'missing' ($n -eq 'ViceHook.dll')
            continue
        }
        $h = Get-Sha256 $b
        if ($official[$h]) { $ver[$n] = ($official[$h] -split ' ')[1]; Say $n "official $($ver[$n])" }
        elseif ($new.Count -and $new[$n] -eq $h) { $ver[$n] = $mine; Say $n "this release ($mine)" }
        elseif ($n -eq 'ViceHook.dll') {
            $pe = Get-PeInfo $b
            if (-not $pe -or $pe.Names -notcontains 'getHookVersion') { Say $n "not ViceHook (another mod's file of the same name)" $true }
            else { Say $n "another build (it says $($pe.Version)): install.bat puts the official one back" }
        } else { Say $n 'another build: install.bat puts the official one back' }
    }
    if ($ver['ViceHook.dll'] -and $ver['ViceMenu.asi'] -and $ver['ViceHook.dll'] -ne $ver['ViceMenu.asi']) {
        Say 'the pair' "ViceHook.dll $($ver['ViceHook.dll']) and ViceMenu.asi $($ver['ViceMenu.asi']) are from different releases: run install.bat" $true
    }
    foreach ($d in @(Get-ChildItem -LiteralPath $dir -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -eq '.dll' -and $_.Name -ne 'ViceHook.dll' })) {
        $names = (Get-PeInfo (Read-Bytes $d.FullName)).Names
        if ($names -contains 'scriptRegister' -and $names -contains 'getHookVersion') { Say $d.Name 'a second ViceHook: the layer loads every .dll here. Move it out of this folder.' $true }
        if ($d.Name -eq 'xinput1_4.dll') { Say $d.Name 'the loader goes beside the layer''s program, not in a mods folder' $true }
    }
    $recFile = Join-Path $dir 'ViceHook-installed.json'
    if ([IO.File]::Exists((Join-Path $dir 'Kerosene.asi'))) {
        $kv = $(try { ([IO.File]::ReadAllText($recFile) | ConvertFrom-Json).kerosene } catch { $null })
        Say 'Kerosene.asi' $(if ($kv) { "Kerosene v$kv (install.bat put it here)" } else { 'Kerosene (not from install.bat)' })
    }
    if ([IO.File]::Exists($recFile)) {
        try {
            foreach ($f in @(([IO.File]::ReadAllText($recFile) | ConvertFrom-Json).files)) {
                $b = Read-Bytes (Join-Path $dir $f.file)
                if ($null -ne $b -and (Get-Sha256 $b) -ne $f.sha256) { Say $f.file 'changed since install.bat put it there' }
            }
        } catch { Say 'ViceHook-installed.json' "can't be read" $true }
    }
    foreach ($o in @(Get-ChildItem -LiteralPath $dir -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '\.(asi|dll)\.(off|disabled)$' })) {
        Say $o.Name 'turned off'
    }
    # A plugin's manifest (<name>.manifest.ini beside <name>.asi): what it needs, as ViceHook checks it before it loads one
    $hookPe = $(if (($hb = Read-Bytes (Join-Path $dir 'ViceHook.dll'))) { Get-PeInfo $hb })
    foreach ($m in @(Get-ChildItem -LiteralPath $dir -File -Filter '*.manifest.ini' -ErrorAction SilentlyContinue)) {
        $asi = $m.Name -replace '\.manifest\.ini$', '.asi'
        if (-not [IO.File]::Exists((Join-Path $dir $asi))) { continue }
        $vals = @{}
        $inPlugin = $false
        foreach ($line in [IO.File]::ReadAllLines($m.FullName)) {
            if ($line -match '^\s*\[(.+)\]\s*$') { $inPlugin = $Matches[1].Trim() -eq 'plugin'; continue }
            if ($inPlugin -and $line -match '^\s*([A-Za-z_]+)\s*=\s*(.*?)\s*$') { $vals[$Matches[1].ToLower()] = $Matches[2] }
        }
        $why = @()
        if ($vals.min_vicehook -and $hookPe -and $hookPe.Version -ne 'unknown') {
            if ([version]($vals.min_vicehook) -gt [version]($hookPe.Version)) { $why += "needs ViceHook $($vals.min_vicehook) or newer (this is $($hookPe.Version))" }
        }
        $missing = @(@($vals.exports -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ }) | Where-Object { $hookPe -and $hookPe.Names -notcontains $_ })
        if ($missing) { $why += "needs $(if ($missing.Count -gt 1) { 'exports' } else { 'the export' }) $($missing -join ', '), which this ViceHook doesn't have" }
        foreach ($t in @($vals.tools -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })) {
            $at = @((Join-Path $dir $t))
            if ($t -eq 'vicerpf.exe') { $at += @((Join-Path $env:LOCALAPPDATA 'ViceHook\vicerpf\vicerpf.exe'), (Join-Path $dir 'vicerpf\vicerpf.exe')) }
            if (-not (@($at | Where-Object { [IO.File]::Exists($_) }) -or (Get-Command $t -CommandType Application -ErrorAction SilentlyContinue))) {
                $why += "needs $t, which isn't here (the mods folder, beside ViceHook.dll or on PATH)"
            }
        }
        if ($why) { Say $asi "won't load: it $($why -join '; it ')" $true } else { Say $asi 'has what its manifest needs' }
    }
    $script:doctorProblems
}

# The menu of a folder that has none yet: asked once, Kerosene by default
$default = if ($Menu) { $Menu } else { 'Kerosene' }
if (-not $Menu -and $files -and $ask -and @($targets.Keys | Where-Object { -not ([IO.File]::Exists("$_\ViceMenu.asi") -or [IO.File]::Exists("$_\Kerosene.asi")) })) {
    $default = switch -Regex (Read-Host 'Menu: Kerosene (default) / ViceMenu / none') { '^\s*v' { 'ViceMenu' } '^\s*n' { 'None' } default { 'Kerosene' } }
}

$changed = @()
$failed = 0
$problems = 0
$newer = $false  # a folder keeps a newer ViceHook
$kept = @()      # folders kept as they are, with a ViceHook.dll the new ViceMenu.asi can't run on
foreach ($dir in @($targets.Keys)) {
    Write-Host ""
    Write-Host "$($targets[$dir] -join ', '): $dir"
    $did = $false
    if ($Uninstall -or $Toggle -or $Doctor) {
        if (-not (Test-Dir $dir)) { Write-Host '  no such folder yet'; continue }
        if ($Doctor) { $problems += Doctor-Here $dir; continue }
        $ok = if ($Uninstall) { Uninstall-Here $dir } else { Toggle-Here $dir $Toggle }
        if (-not $ok) { $failed++ } elseif (-not $DryRun) { $changed += $dir }
        continue
    }
    if (-not (Test-Dir $dir) -and -not $DryRun) { New-Item -ItemType Directory -Path $dir | Out-Null }
    foreach ($id in $RemoveMod) {
        if (-not (Remove-Package $dir $id)) { $failed++ }
        elseif (-not $DryRun) { $did = $true }
    }
    foreach ($m in $mods) {
        if ($m.Package) {
            if (-not (Install-Package $dir $m)) { $failed++ }
            if (-not $DryRun) { $did = $true }
            continue
        }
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
        if (-not (Test-Path -LiteralPath (Join-Path $dir 'ViceMenu.asi')) -and -not (Test-Path -LiteralPath (Join-Path $dir 'ViceLua.asi'))) { Write-Host "  No ViceMenu.asi or ViceLua.asi here: install ViceHook too, or the mod won't run" }
    }

    # This folder's menu (-Menu; else the one it has, ViceMenu first, so an update keeps Lua mods running; else the
    # default) and the files of bin\ it gets
    $menuHere = if ($Menu) { $Menu } elseif ([IO.File]::Exists("$dir\ViceMenu.asi")) { 'ViceMenu' } elseif ([IO.File]::Exists("$dir\Kerosene.asi")) { 'Kerosene' } else { $default }
    $k = if ($files -and $menuHere -eq 'Kerosene') { Get-Kerosene }
    if ($menuHere -eq 'Kerosene' -and -not $k) { $menuHere = 'ViceMenu' }
    # shortcut: a dry run doesn't rename, so it still says ViceMenu.asi is turned off; fine for a preview
    if ($files -and $Menu -eq 'ViceMenu' -and -not [IO.File]::Exists("$dir\ViceMenu.asi") -and [IO.File]::Exists("$dir\ViceMenu.asi.off")) {
        if (-not (Toggle-Here $dir 'ViceMenu.asi')) { $failed++ }
    }
    $here = @($files | Where-Object { $menuHere -eq 'ViceMenu' -or $_.Name -ne 'ViceMenu.asi' })

    # What the ViceHook.dll here is, when it is neither this one nor an official build: $kind names it, $guess says
    # whose it probably is, and $hold, when set, keeps the folder as it is (its $held files count as not installed)
    $have = @{}  # file name -> the bytes of the file of that name here
    foreach ($f in $here) { $have[$f.Name] = Read-Bytes (Join-Path $dir $f.Name) }
    $old = $have['ViceHook.dll']
    $kind = $guess = $who = $hold = $null
    if ($null -ne $old -and ($h = Get-Sha256 $old) -ne $new['ViceHook.dll'] -and -not $official[$h]) {
        $pe = Get-PeInfo $old
        $v = if ($pe) { $pe.Version }
        if (-not $pe) { $kind = 'damaged (empty, or not a DLL)' }
        elseif ($pe.Names -notcontains 'getHookVersion') {  # mimilopa's VIceHook.dll, for one: on NTFS the same name
            $kind = "not ViceHook but another mod's file of the same name"
            $hold = "Kept as it is: the ViceHook.dll here is not ViceHook but another mod's file of the same name. install.bat -Replace installs ViceHook here anyway."
            $held = $here.Count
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
                    elseif ($pe.Names -like 'vise_compat*') { "VISE's own ViceHook" }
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
                $held = $here.Count
            }
            elseif ($pe.Names -like 'vise_compat*') {
                $hold = "Kept as it is: the ViceHook.dll here is VISE's own, which VISE runs its plugins on. install.bat -Replace installs ViceHook here anyway, after a backup."
                $held = $here.Count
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
    $placed = @()        # files copied here this run, with what was there before ($null: nothing): put back if a later one fails
    $broke = $false      # a file of this folder could not be copied
    foreach ($f in $here) {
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
            catch { Write-Host ($row -f $f.Name, 'NOT copied (in use? close the game and run this again)'); $failed++; $noHook = $isHook; $broke = $true; continue }
            if ($official[$h]) { $state = "replaced (was $(($official[$h] -split ' ')[1]))" }
            else {
                $state = 'replaced: it was not an official build'
                if ($f.Name -eq 'ViceHook.dll') {
                    $state = "replaced: it was $kind$(if ($guess) { ", $guess" })"
                    if ($guess) { $note = "If $who installer or updater puts its own copy back, ViceMenu says so in game: run install.bat again." }
                }
                try { $state += "; backup: $(Backup-File $bak $f.Name $bytes)" }
                catch { Write-Host ($row -f $f.Name, "NOT replaced: it could not be backed up to $bak"); $failed++; $noHook = $isHook; $broke = $true; continue }
            }
        }
        if ($DryRun) { $state = "would be $state" }
        else {
            try { Copy-Item -LiteralPath $f.FullName -Destination $to -Force; $did = $true; $placed += , @($to, $bytes) }
            catch { $state = 'NOT copied (in use? close the game and run this again)'; $note = $null; $failed++; $noHook = $isHook; $broke = $true }
        }
        Write-Host ($row -f $f.Name, $state)
        if ($note) { Write-Host ($row -f '', $note) }
    }
    # A way back: a file that couldn't be copied after others were puts those back as they were, so this folder keeps
    # the pair it had (a new ViceHook.dll with the old ViceMenu.asi would not run together)
    if ($broke -and $placed) {
        foreach ($p in $placed) {
            try {
                if ($null -eq $p[1]) { Remove-Item -LiteralPath $p[0] -Force } else { [IO.File]::WriteAllBytes($p[0], $p[1]) }
                Write-Host ($row -f (Split-Path $p[0] -Leaf), 'put back as it was, since a file after it failed')
            } catch { Write-Host ($row -f (Split-Path $p[0] -Leaf), 'NOT put back: it is the new one now') }
        }
    }
    # Kerosene, once ViceHook.dll is in place; then ViceMenu.asi, if here, is turned off: two menus would both open
    $kfiles = @()
    if ($k -and -not $broke -and -not $noHook) {
        $kfiles = Install-Kerosene $dir $k
        if ($null -eq $kfiles) { $failed++; $broke = $true }
        else {
            if ($kfiles -and -not $DryRun) { $did = $true }
            if ([IO.File]::Exists("$dir\ViceMenu.asi") -and -not (Toggle-Here $dir 'ViceMenu.asi')) { $failed++ }
        }
    }
    # What is here now, for -Uninstall: every file of bin\ (and Kerosene's), when each one is this release's
    if ($here -and -not $DryRun -and -not $broke -and (Test-Dir $dir) -and
        -not @($here | Where-Object { $null -eq ($b = Read-Bytes (Join-Path $dir $_.Name)) -or (Get-Sha256 $b) -ne $new[$_.Name] }).Count) {
        $rec = [ordered]@{ version = $mine; menu = $menuHere; files = @($here | ForEach-Object { [ordered]@{ file = $_.Name; sha256 = $new[$_.Name] } }) + $kfiles }
        if ($kfiles) { $rec.kerosene = $k.Version }
        [IO.File]::WriteAllText((Join-Path $dir 'ViceHook-installed.json'), ($rec | ConvertTo-Json -Depth 3))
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
    if (-not $mods -and -not $RemoveMod -and (Test-Path -LiteralPath (Join-Path $dir 'ViceMenu.ini'))) { Write-Host ($row -f 'ViceMenu.ini', 'kept (your settings)') }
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

# vicerpf.exe and its loader, which the release zip carries in vicerpf\: a copy goes to %LOCALAPPDATA%\ViceHook\vicerpf,
# where ViceHook finds them for the plugins that install vicerpf mods from in game (rpfModInstall). With -Update the
# zip's vicerpf\ is the downloaded one's. -Uninstall takes the copy out once no mods folder has ViceHook.dll.
$vicerpfHome = Join-Path $LocalAppData 'ViceHook\vicerpf'
$bundled = @((Join-Path (Split-Path $From) 'vicerpf'), (Join-Path $PSScriptRoot 'vicerpf')) |
    Where-Object { [IO.File]::Exists((Join-Path $_ 'vicerpf.exe')) } | Select-Object -First 1
if ($bundled -and $files -and -not $failed -and -not ($mods -or $RemoveMod -or $Uninstall -or $Toggle -or $Doctor)) {
    if ($DryRun) { Write-Host "vicerpf would be copied to $vicerpfHome" }
    else {
        try {
            New-Item -ItemType Directory -Force -Path (Split-Path $vicerpfHome) | Out-Null
            if (Test-Dir "$vicerpfHome.new") { Remove-Item -LiteralPath "$vicerpfHome.new" -Recurse -Force }
            Copy-Item -LiteralPath $bundled -Destination "$vicerpfHome.new" -Recurse
            if (Test-Dir $vicerpfHome) { Remove-Item -LiteralPath $vicerpfHome -Recurse -Force }
            Move-Item -LiteralPath "$vicerpfHome.new" -Destination $vicerpfHome
            Write-Host "vicerpf copied to $vicerpfHome (for vicerpf mods installed from in game)"
        } catch { Write-Host "vicerpf could not be copied to ${vicerpfHome}: $_ (plugins can't install vicerpf mods until it is; close the game and run this again)" }
    }
}
$stillUsed = @($targets.Keys | Where-Object { [IO.File]::Exists((Join-Path $_ 'ViceHook.dll')) })
if ($Uninstall -and -not $DryRun -and -not $failed -and -not $stillUsed -and [IO.File]::Exists((Join-Path $vicerpfHome 'vicerpf.exe'))) {
    try { Remove-Item -LiteralPath $vicerpfHome -Recurse -Force; Write-Host "Removed $vicerpfHome" }
    catch { Write-Host "${vicerpfHome} could not be removed: $_" }
}

Write-Host ""
if ($Doctor) {
    if ($problems) { Write-Host "$problems problem(s) found: see above."; exit 1 }
    Write-Host 'No problems found.'
    exit 0
}
if ($Uninstall -or $Toggle) {
    if ($DryRun) { Write-Host 'Dry run: nothing was changed.' }
    elseif ($changed) { Write-Host 'Changed:'; $changed | ForEach-Object { Write-Host "  $_" } }
    if ($failed) { Write-Host "$failed folder(s) not done: see above."; exit 1 }
    exit 0
}
if ($DryRun) { Write-Host "Dry run: nothing was changed." }
elseif ($changed) { Write-Host "Changed:"; $changed | ForEach-Object { Write-Host "  $_" } }
if ($changed -and -not $DryRun -and -not $failed) {
    Write-Host "`nLike ViceHook? A star on GitHub helps other players find it: https://github.com/0x000NULL/vicehook"
}
elseif (-not $failed -and $RemoveMod) { Write-Host "Nothing changed: no folder has $($RemoveMod -join ', ')." }
elseif (-not $failed -and -not $DryRun) { Write-Host "Nothing changed: every folder already has this version$(if ($newer) { ' or a newer one' })." }
if ($failed) { Write-Host "$failed file(s) not installed: see above."; exit 1 }
