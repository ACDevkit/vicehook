#!/bin/sh
# Installs or updates ViceHook on Linux, in the Wine and Proton prefixes the layers run in: VIctory (and its forks),
# darner, larp and VODKA; and on a Mac, beside WinMac's winmac.exe. Run it from the unzipped release:
#   sh install.sh             install into every mods folder it finds
#   sh install.sh --dry-run   only say what it would do
#
# It copies bin/ViceHook.dll, bin/ViceMenu.asi, bin/ViceLua.asi and bin/ViceLuau.asi into each mods folder. Nothing else there is touched: ViceMenu.ini
# (your settings), scripts/ and other mods stay. A file there that isn't one of these two releases' is copied to
# ViceHook-backup beside the mods folder first.
#
# Where it looks, in each prefix (drive_c/users/<user>/):
#   VIctory  AppData/Local/victory/mods (once the game ran under VIctory), or $VICTORY_HOME/mods
#   darner   AppData/Local/darner/mods
#   larp     AppData/Local/larp/mods, and the mods folder beside each larp.exe or vodka.exe in the prefix
# and these prefixes:
#   $WINEPREFIX, ~/.wine
#   Steam (Proton)  <steam>/steamapps/compatdata/*/pfx, for ~/.steam/steam, ~/.local/share/Steam and the Flatpak
#   Lutris          ~/Games/*, and each game's prefix in ~/.config/lutris/games/*.yml
#   Heroic          ~/Games/Heroic/Prefixes/*/*, and the Flatpak's
#   Bottles         ~/.local/share/bottles/bottles/*, and the Flatpak's
#   umu             ~/Games/umu/*, ~/.local/share/umu/*
# and on a Mac, WinMac's folder ($WINMAC_DIR, ~/WinMac*, ~/Downloads/WinMac*, ~/Desktop/WinMac*, ~/Applications/WinMac*):
# mods beside each winmac.exe under its target folder, which WinMac loads with WINMAC_MODS=1.
# Options: --dry-run; --prefix <dir> to add a prefix; --mods-folder <dir> to add a mods folder; --winmac <dir> to add
# a WinMac folder; --home <dir> in place of $HOME (for tests).
set -eu

here=$(cd "$(dirname "$0")" && pwd)
bin="$here/bin"
dry=0
home=${HOME:-}
extra_prefixes=""
extra_mods=""
extra_winmac=""
while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run) dry=1 ;;
        --prefix) shift; extra_prefixes="$extra_prefixes
$1" ;;
        --mods-folder) shift; extra_mods="$extra_mods
$1" ;;
        --winmac) shift; extra_winmac="$extra_winmac
$1" ;;
        --home) shift; home=$1 ;;
        --bin) shift; bin=$1 ;;
        *) echo "Unknown option $1 (see the top of install.sh)"; exit 1 ;;
    esac
    shift
done
for f in ViceHook.dll ViceMenu.asi ViceLua.asi ViceLuau.asi; do
    [ -f "$bin/$f" ] || { echo "No $f in $bin: run this from the unzipped ViceHook release."; exit 1; }
done

# Every prefix: a folder with drive_c in it
prefixes() {
    {
        [ -n "${WINEPREFIX:-}" ] && echo "$WINEPREFIX"
        echo "$home/.wine"
        for steam in "$home/.steam/steam" "$home/.local/share/Steam" "$home/.var/app/com.valvesoftware.Steam/.local/share/Steam"; do
            for p in "$steam"/steamapps/compatdata/*/pfx; do echo "$p"; done
        done
        for p in "$home"/Games/*; do echo "$p"; done
        for f in "$home"/.config/lutris/games/*.yml; do
            [ -f "$f" ] && sed -n 's/^[[:space:]]*prefix:[[:space:]]*//p' "$f" | sed "s|^~|$home|; s/^['\"]//; s/['\"]$//"
        done
        for p in "$home"/Games/Heroic/Prefixes/*/* "$home"/.var/app/com.heroicgameslauncher.hgl/Games/Heroic/Prefixes/*/*; do echo "$p"; done
        for p in "$home"/.local/share/bottles/bottles/* "$home"/.var/app/com.usebottles.bottles/data/bottles/bottles/*; do echo "$p"; done
        for p in "$home"/Games/umu/* "$home"/.local/share/umu/*; do echo "$p"; done
        printf '%s\n' "$extra_prefixes"
    } | while IFS= read -r p; do [ -n "$p" ] && [ -d "$p/drive_c" ] && echo "$p"; done | sort -u
}

# The mods folders of one prefix, each as "layer<TAB>folder"
mods_of() {
    for u in "$1"/drive_c/users/*; do
        [ -d "$u" ] || continue
        local_app="$u/AppData/Local"
        [ -d "$local_app" ] || local_app="$u/Local Settings/Application Data"
        [ -d "$local_app/victory" ] && printf 'VIctory\t%s\n' "$local_app/victory/mods"
        [ -d "$local_app/darner" ] && printf 'darner\t%s\n' "$local_app/darner/mods"
        [ -d "$local_app/larp/mods" ] && printf 'larp\t%s\n' "$local_app/larp/mods"
    done
    find "$1/drive_c" -maxdepth 6 \( -iname larp.exe -o -iname vodka.exe \) -type f 2>/dev/null | while IFS= read -r exe; do
        d=$(dirname "$exe")
        name=$(basename "$exe" .exe)
        [ -d "$d/mods" ] && printf '%s\t%s\n' "$name" "$d/mods"
    done
}

# macOS has shasum, not sha256sum
sha() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }

# WinMac (a layer for Macs) loads mods from the mods folder beside winmac.exe, which it builds under its own folder
winmac_mods() {
    {
        [ -n "${WINMAC_DIR:-}" ] && echo "$WINMAC_DIR"
        for d in "$home"/WinMac* "$home"/Downloads/WinMac* "$home"/Desktop/WinMac* "$home"/Applications/WinMac*; do echo "$d"; done
        printf '%s\n' "$extra_winmac"
    } | while IFS= read -r d; do [ -n "$d" ] && [ -d "$d/target" ] && echo "$d"; done | sort -u | while IFS= read -r d; do
        find "$d/target" -maxdepth 4 -iname winmac.exe -type f 2>/dev/null | while IFS= read -r exe; do
            printf 'WinMac\t%s\n' "$(dirname "$exe")/mods"
        done
    done
}

{
    prefixes | while IFS= read -r p; do mods_of "$p"; done
    winmac_mods
    [ -n "${VICTORY_HOME:-}" ] && printf 'VIctory\t%s\n' "$VICTORY_HOME/mods"
    printf '%s\n' "$extra_mods" | while IFS= read -r m; do [ -n "$m" ] && printf 'added\t%s\n' "$m"; done
} | sort -u -t "$(printf '\t')" -k2,2 > "${TMPDIR:-/tmp}/vicehook-targets.$$"

found=0
failed=0
winmac=0
while IFS="$(printf '\t')" read -r layer dir; do
    found=$((found + 1))
    echo ""
    echo "$layer: $dir"
    [ "$layer" = WinMac ] && winmac=1
    [ $dry -eq 1 ] || mkdir -p "$dir"
    for f in ViceHook.dll ViceMenu.asi ViceLua.asi ViceLuau.asi; do
        to="$dir/$f"
        want=$(sha "$bin/$f")
        if [ -e "$to.off" ] || [ -e "$to.disabled" ]; then
            printf '  %-16s %s\n' "$f" "is turned off here, not installed"
            continue
        fi
        if [ -f "$to" ] && [ "$(sha "$to")" = "$want" ]; then
            printf '  %-16s %s\n' "$f" "already this version"
            continue
        fi
        state=added
        if [ -f "$to" ]; then
            bak="$(dirname "$dir")/ViceHook-backup"
            state="replaced; backup: $bak/$f.$(date +%Y%m%d-%H%M%S)"
            [ $dry -eq 1 ] || { mkdir -p "$bak" && cp "$to" "$bak/$f.$(date +%Y%m%d-%H%M%S)"; } || { printf '  %-16s %s\n' "$f" "NOT replaced: no backup"; failed=$((failed + 1)); continue; }
        fi
        if [ $dry -eq 1 ]; then state="would be $state"
        elif ! cp "$bin/$f" "$to"; then state="NOT copied"; failed=$((failed + 1)); fi
        printf '  %-16s %s\n' "$f" "$state"
    done
    [ -f "$dir/ViceMenu.ini" ] && printf '  %-16s %s\n' "ViceMenu.ini" "kept (your settings)"
done < "${TMPDIR:-/tmp}/vicehook-targets.$$"
rm -f "${TMPDIR:-/tmp}/vicehook-targets.$$"

echo ""
if [ $found -eq 0 ]; then
    echo "No mods folder found. Run the game once under its layer, or give --mods-folder <dir> or --prefix <dir>."
    exit 1
fi
[ $winmac -eq 1 ] && echo "WinMac loads the mods folder only with WINMAC_MODS=1: start it with WINMAC_MODS=1 in front, as the README says."
[ $dry -eq 1 ] && echo "Dry run: nothing was changed."
if [ $failed -gt 0 ]; then echo "$failed file(s) not installed: see above."; exit 1; fi
exit 0
