#!/bin/sh
# installer/install.sh against made-up Wine and Proton prefixes and a WinMac folder in a temporary home, never your
# own. Run on Linux, macOS (CI runs both) or WSL from the repo's root:  sh tests/installtest.sh
set -u
repo=$(cd "$(dirname "$0")/.." && pwd)
t=$(mktemp -d)
fails=0
bin="$t/bin"
mkdir -p "$bin"
printf 'stand-in ViceHook.dll 1' > "$bin/ViceHook.dll"
printf 'stand-in ViceMenu.asi 1' > "$bin/ViceMenu.asi"
printf 'stand-in ViceLua.asi 1' > "$bin/ViceLua.asi"
printf 'stand-in ViceLuau.asi 1' > "$bin/ViceLuau.asi"
H="$t/home"

check() {  # check <what> <condition as a shell test string>
    if eval "$2"; then echo "pass $1"; else echo "FAIL $1"; fails=$((fails + 1)); echo "$out" | sed 's/^/    /'; fi
}
run() { out=$(env -u WINEPREFIX -u VICTORY_HOME -u WINMAC_DIR sh "$repo/installer/install.sh" --bin "$bin" --home "$H" "$@" 2>&1); code=$?; }

steam="$H/.steam/steam/steamapps/compatdata/3240220/pfx/drive_c/users/steamuser/AppData/Local"
mkdir -p "$steam/victory"                                                     # VIctory ran here once
lutris="$H/Games/gta-vi/drive_c/users/me/AppData/Local/darner/mods"
mkdir -p "$lutris"                                                            # darner, in a Lutris prefix
heroic="$H/Games/Heroic/Prefixes/default/GTA6/drive_c/Games/larp"
mkdir -p "$heroic/mods" && : > "$heroic/larp.exe"                             # larp beside its exe, in Heroic
bottles="$H/.local/share/bottles/bottles/GTA/drive_c/vodka"
mkdir -p "$bottles/mods" && : > "$bottles/vodka.exe"                          # VODKA, in Bottles
umu="$H/Games/umu/umu-default/drive_c/users/steamuser/AppData/Local/victory"
mkdir -p "$umu"                                                               # VIctory under umu
mkdir -p "$H/Games/empty/drive_c/users/me/AppData/Local"                      # a prefix with no layer
winmac="$H/Downloads/WinMac-v0.1.11/target/x86_64-pc-windows-gnu/release"
mkdir -p "$winmac" && : > "$winmac/winmac.exe"                                 # WinMac on a Mac, unzipped in Downloads
other="$t/elsewhere/pfx"
mkdir -p "$other/drive_c/users/me/AppData/Local/victory" "$H/.config/lutris/games"
printf 'game:\n  exe: x.exe\n  prefix: %s\n' "$other" > "$H/.config/lutris/games/gta.yml"  # a Lutris prefix outside ~/Games

run --dry-run
check 'dry run: says it, changes nothing' '[ $code -eq 0 ] && echo "$out" | grep -q "Dry run: nothing was changed" && [ ! -e "$steam/victory/mods/ViceHook.dll" ]'
run
check 'Steam (Proton): VIctory mods folder made and filled' '[ -f "$steam/victory/mods/ViceHook.dll" ] && [ -f "$steam/victory/mods/ViceMenu.asi" ] && [ -f "$steam/victory/mods/ViceLua.asi" ]'
check 'Lutris: darner mods folder' '[ -f "$lutris/ViceHook.dll" ]'
check 'Heroic: larp mods folder beside larp.exe' '[ -f "$heroic/mods/ViceMenu.asi" ]'
check 'Bottles: VODKA mods folder beside vodka.exe' '[ -f "$bottles/mods/ViceHook.dll" ]'
check 'umu: VIctory mods folder' '[ -f "$umu/mods/ViceHook.dll" ]'
check 'a Lutris prefix named in its game file' '[ -f "$other/drive_c/users/me/AppData/Local/victory/mods/ViceHook.dll" ]'
check 'WinMac: mods folder made beside winmac.exe, with the WINMAC_MODS=1 note' '[ -f "$winmac/mods/ViceHook.dll" ] && echo "$out" | grep -q "WINMAC_MODS=1"'
check 'a prefix with no layer is left alone' '[ -z "$(find "$H/Games/empty" -name "*.dll")" ]'
check 'exit 0' '[ $code -eq 0 ]'
run
check 'again: already this version' '[ $code -eq 0 ] && echo "$out" | grep -q "already this version" && ! echo "$out" | grep -q "added"'
printf 'another mod s ViceHook.dll' > "$lutris/ViceHook.dll"
: > "$heroic/mods/ViceMenu.asi.off" && rm "$heroic/mods/ViceMenu.asi"
printf '[menu]\ngod=1\n' > "$lutris/ViceMenu.ini"
run
check 'a different ViceHook.dll is backed up, then replaced' '[ "$(cat "$lutris/ViceHook.dll")" = "stand-in ViceHook.dll 1" ] && ls "$(dirname "$lutris")/ViceHook-backup"/ViceHook.dll.* >/dev/null 2>&1'
check 'a file turned off stays off' '[ ! -e "$heroic/mods/ViceMenu.asi" ] && echo "$out" | grep -q "turned off here"'
check 'ViceMenu.ini is kept' 'grep -q god=1 "$lutris/ViceMenu.ini" && echo "$out" | grep -q "kept (your settings)"'
out=$(sh "$repo/installer/install.sh" --bin "$bin" --home "$t/nobody" 2>&1); code=$?
check 'no mods folder anywhere: says how to add one, exit 1' '[ $code -eq 1 ] && echo "$out" | grep -q "No mods folder found"'
out=$(WINEPREFIX="$other" sh "$repo/installer/install.sh" --bin "$bin" --home "$t/nobody" 2>&1); code=$?
check 'WINEPREFIX is looked at' '[ $code -eq 0 ] && echo "$out" | grep -q "already this version"'

rm -rf "$t"
if [ $fails -gt 0 ]; then echo "FAIL: $fails"; exit 1; fi
echo PASS
