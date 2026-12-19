# Compatibility

ViceHook works with every Xbox compatibility layer that runs GTA VI's Xbox Series build 1.0.2.1 on a PC. That build
is `game_scarlett_master.exe`, PE timestamp 1794606036. The layers are VIctory and its forks (VIctory-NVIDIA,
foxhound), darner, and larp and its forks (LarpCity, VODKA, GIMZZY's, Nerr). ViceHook finds the game by the game's
own PDB name. It doesn't matter what the layer calls the module. `ViceHook.log` says what it found. vicerpf's mod
loader (`vicerpf_mods.dll`) works under the same layers. For a later build (an Xbox update or a PC release), see
[NEW-BUILD.md](NEW-BUILD.md).

GIMZZY's build has no mods loader of its own, so ViceHook only starts there with the optional ViceHook loader
(`xinput1_4.dll`) beside `larp.exe`; [INSTALL.md](INSTALL.md) says where it goes. Nerr loads mods only while its
**Load local DLL and ASI mods** option is on, and the loader is not needed there.

## Supported builds

Each game build ViceHook knows, from `selftest.exe --report` (`tools/newbuild.ps1`). A build not in this table may
still work: natives bind by id and engine functions are found by pattern. The features tied to one build's layout
stay off there and say so in `ViceHook.log`.

| Build | PE timestamp | Natives bound | Engine patterns | Story tools, spawning, phone tiles | Status |
|---|---|---|---|---|---|
| Xbox Series 1.0.2.1 | 1794606036 | 6,820 of the 6,829 in its table | 29 of 29, one match each | on | supported since 0.1.0 |

## Runs

| Date | Layer | ViceHook | Result | Evidence |
|---|---|---|---|---|
| 2026-12-17 | VIctory-NVIDIA c71899d and larp 3384f9f | dev build 34a0868, self-test part lua2, two fresh boots each | sound (A11, B17): a Lua mod played a WAV through audioPlay and the sound device took samples; play_at at 5, 15 and 40 m of a 20 m range gave 0.075, 0.025 (once 0.031, the camera moved) and 0 of a 0.1 volume; stop and a missing file as they should. VIctory 25 PASS, 0 FAIL in both runs; larp 24 PASS, 1 FAIL in both (A5: no mission start or wanted level in those boots) | [VIctory](compat/victory-nvidia-20261217-a11-b17.txt), [larp](compat/larp-20261217-a11-b17.txt) |
| 2026-12-17 | VIctory-NVIDIA c71899d and larp 3384f9f | dev build 2989e21, the full self-test, two fresh boots each | 85 PASS, 0 FAIL in all four runs. Every picture compared by tools/shotcheck.py; ViceMenu driven by keys through the control pipe, page and row read back after each press. Over both runs per layer: 134 checks strict, 3 accepted with their reason (Garage's window pictures show a scene, not which car), none failed, none flaky | [VIctory](compat/victory-nvidia-20261217-t1.txt), [larp](compat/larp-20261217-t1.txt) |
| 2026-12-17 | VIctory-NVIDIA c71899d and larp 3384f9f | dev build 460a662, self-test part lua2, two fresh boots each | the Lua and plugin checks with pictures of what a player sees (the HUD, the slow-mod notice, a settings page, a plugin's page) compared by tools/shotcheck.py: 21 PASS, 0 FAIL in both VIctory runs; under larp 21 PASS in one run and 20 PASS, 1 FAIL in the other (A5: that boot's game started a mission and did no save, so other events came) | [VIctory](compat/victory-nvidia-20261217-t1-lua2.txt), [larp](compat/larp-20261217-t1-lua2.txt) |
| 2026-12-16 | VIctory-NVIDIA c71899d and larp 3384f9f | dev build dc8bbfd and the lock test after it; vicerpf-modloader v0.1.1 | a native that faulted holding the natives' lock gave it back and the game kept running: 2 PASS, 0 FAIL under both. Under larp the loader as dxgi.dll beside larp.exe carried the game's DXGI calls and loaded ViceHook | [VIctory](compat/victory-nvidia-20261216-lock.txt), [larp](compat/larp-20261216-lock.txt) |
| 2026-12-16 | VIctory-NVIDIA c71899d and larp 3384f9f | dev build 1d1bea0, ViceHook.ini [debug] pretend_build = 1 | the unknown-build drill: 4 PASS, 0 FAIL under both. Spawning, giving a weapon, phone tiles and the story tools were off, and ViceHook.log said why; natives and the menu still worked | [VIctory](compat/victory-nvidia-20261216-drill.txt), [larp](compat/larp-20261216-drill.txt) |
| 2026-12-16 | VIctory-NVIDIA c71899d and larp 3384f9f | 0.12.0 release (the published files, 3a92580) | lua2 part 16 PASS, 0 FAIL and guard part 3 PASS, 0 FAIL under both | [VIctory](compat/release-0.12.0-victory-nvidia.txt), [larp](compat/release-0.12.0-larp.txt) |
| 2026-12-16 | VIctory-NVIDIA c71899d and larp 3384f9f | dev build a7fed4f, the phone-app example as one mod package | install.ps1 -Mod put in all three parts; PhoneApp.asi loaded, the Lua part ran, the game read the rebuilt data.rpf under both. The phone part's tile check passed under larp; under VIctory this save opens the phone into a story chat, so the tile list never showed. The focus check fails under larp with or without the package | [VIctory](compat/package-phone-app-victory-nvidia-20261216.txt), [larp](compat/package-phone-app-larp-20261216.txt) |
| 2026-12-16 | VIctory-NVIDIA c71899d, built from source | dev build c012ea1 (the 1.0 audit: thread rules, C header, getHookFeature) | self-test 59 PASS, 0 FAIL; conformance plugin 73 of 73 exports, RESULT PASS | [compat/victory-nvidia-20261216-audit.txt](compat/victory-nvidia-20261216-audit.txt) |
| 2026-12-16 | larp (LarpCity) 3384f9f, built from its source | dev build c012ea1 | self-test 59 PASS, 0 FAIL; conformance plugin 73 of 73 exports, RESULT PASS | [compat/larp-20261216-audit.txt](compat/larp-20261216-audit.txt) |
| 2026-12-15 | VIctory-NVIDIA c71899d, built from source | 0.10.0's code (dev build 4629b1b, main before the version bump) | self-test 59 PASS, 0 FAIL (with ACDevkit's overlay: hidden while another program covered the game); earlier the same day on 622af07, the `phone` part 6 PASS and the `marker` part 6 PASS | [compat/victory-nvidia-20261215.txt](compat/victory-nvidia-20261215.txt), [phone](compat/victory-nvidia-20261215-phone.txt), [marker](compat/victory-nvidia-20261215-marker.txt) |
| 2026-12-15 | larp (LarpCity) 3384f9f, built from its source | 0.10.0's code (dev build 4629b1b) | self-test 59 PASS, 0 FAIL; vicerpf: the rebuilt `common.rpf` opened; on 622af07 the `marker` part 6 PASS (the `phone` part was run under larp by its author, #46) | [compat/larp-20261215.txt](compat/larp-20261215.txt), [marker](compat/larp-20261215-marker.txt) |
| 2026-12-13 | VIctory-NVIDIA c71899d, built from source | 0.9.1 (release build 7455499; the published v0.9.1 adds only comments, tests and docs) | self-test 55 PASS, 0 FAIL | [compat/victory-nvidia-20261213.txt](compat/victory-nvidia-20261213.txt) |
| 2026-12-13 | larp (LarpCity) 3384f9f, built from its source | 0.9.1 (release build a9b78a4, before toasts waited until they could be seen) | self-test 55 PASS, 0 FAIL; vicerpf: the rebuilt `common.rpf` opened and the game went on to the world | [compat/larp-20261213-0.9.1.txt](compat/larp-20261213-0.9.1.txt) |
| 2026-12-13 | VODKA 1891845, built from [its source](https://github.com/skuza-oss/vodka) | 0.9.1 (release build a9b78a4) | two runs: every check that ran passed (55, then 54) and the rebuilt `common.rpf` opened, but VODKA lost the GPU device (device removed) at a different step each time, before the self-test's last line | [compat/vodka-20261213.txt](compat/vodka-20261213.txt) |
| 2026-12-13 | larp (LarpCity) 3384f9f, built from its source | v0.9.1 branch (an early build, which still reported 0.9.0) | self-test 55 PASS, 0 FAIL; vicerpf: the rebuilt `common.rpf` opened and the game went on to the world | [compat/larp-20261213.txt](compat/larp-20261213.txt) |
| 2026-12-12 | VIctory-NVIDIA, larp | 0.9.0 | full self-test, every check PASS but the known ones | [TEST-LOG.md](TEST-LOG.md) |
| 2026-12-11 | VODKA v0.5.5 (8c65543) | 0.6.0 | self-test passed in full, waypoint teleport included | [INSTALL.md](INSTALL.md#other-layers) |
| 2026-12-10 and 11 | VIctory-NVIDIA, larp dd35cab | 0.6.0 to 0.8.0 | self-test passed in full (0.8.0 under larp: all but the cash cheat) | [TEST-LOG.md](TEST-LOG.md) |

## How the 2026-12-13 runs were made

Each layer was built from its own source repository, at the commit in its row. It was started on a copy of story
saves, never the real ones, in a normal window. Its mods folder had:

- the ViceHook build named in the row
- an empty `ViceMenu.selftest`
- the Garage Lua mod in `scripts\garage`
- under larp and VODKA, vicerpf's mod loader with one rebuilt archive, `rpf\common.rpf`. Its `data\version.txt` has
  a changed `VERSION_NUMBER` (`930.048.020-VICERPF-LAYER-TEST`, built with `vicerpf mod pack`).

What was checked:

- **ViceHook**: ViceMenu's full self-test, which runs once the player is in the world (README, Building). It covers
  reads and writes, spawning, teleports, the garage, the story flow, the menu and its keys. Its last line is the
  result: `selftest: done: N PASS, M FAIL; ViceHook x.y.z release <commit>; game build ...; layer ...` (`dev` in
  place of `release` for a build of your own; before 0.9.1, `ViceHook x.y.z` alone).
- **vicerpf**: `vicerpf_mods.log` shows the game's `G:\common.rpf` opened as the rebuilt copy. The game then mounts
  its other archives and reaches the world. A rebuilt archive the game refused would stop it in System Init.

larp starts in its Safe Mode, without mods, after a run that was force-closed. The 0.9.1 larp run set
`LARP_SAFE_MODE=0` to keep its mods.

Each evidence file holds every self-test line. It also holds what the logs say about the game image, the natives,
the engine patterns, the hooks and each open of `common.rpf`, with local paths replaced. VODKA's also holds the lines
where it reports the GPU device removed.

## Other projects' mods on ViceHook

Each plugin was run alone beside ViceHook dev build d8b093a on 2026-12-17, under VIctory-NVIDIA c71899d and larp
3384f9f, with the self-test part others: it checks the plugin loaded on ViceHook's VISE or ScriptHook VI host, runs
20 s of play with no fault, then presses the plugin's own key and takes a picture of ViceHook's overlay. Each is its
author's own release, put in by hand. "Ten most starred" is from GitHub's search for VISE mods for GTA VI on that day.

| Mod | Kind | Stars | Runs | What worked |
|---|---|---|---|---|
| Modmee Character Editor 0.4.3 | VISE plugin | 174 | 2 per layer | loads on the VISE host (its ABI 1.1), "core loaded", 20 s with no fault in all four. Its F5 menu reads the real keyboard only (GetAsyncKeyState), so the test's key press doesn't open it |
| nofilter | VISE Luau script | 63 | 1 (larp, ViceLuau) | loads and runs on ViceLuau, then stops by itself: it needs VISE's timecycle override natives (`VISE::_GET_TIMECYCLE_VAR` and the two others), which ViceLuau doesn't have, and says so in the log |
| Leonida Patrol | VISE Luau script with a small native helper | 17 | 1 (larp, ViceLuau) | its scripts from the repository (not the installer) run on ViceLuau with VISE's game_ui module: the police station's marker goes on the map, its UI kit draws on ViceHook's overlay with its own font, keyboard hints, 0.4 to 0.6 ms a tick. Map symbols and the game's own UI look aren't in ViceLuau yet, and its dispatch voice skips the character check (`PLAYER::_GET_PLAYER_CHARACTER_HASH` missing) |
| GTA VI Rich Presence | VISE Luau script with a Discord program | 15 | 1 (larp, ViceLuau) | the script runs on ViceLuau: its settings window draws on ViceHook's overlay and it keeps `scripts\.data\discord_rpc.json` up to date (place, activity, radio). Its Discord program wasn't run, so nothing reached Discord |
| ai-npcs | VISE Luau script with a Python helper | 14 | 1 (larp, ViceLuau) | the script loads on ViceLuau ("v3 loaded"), but its scan of nearby people is off: `ITEMSETS::CREATE_ITEMSET` isn't there. Its Python voice service wasn't run, so no one talks |
| VI-Stance 0.8.5-alpha.1 | VISE plugin | 5 | 1 per layer | loads on the VISE host, its Mod Shop backend "verified", 20 s with no fault under both. Its F6 page doesn't draw on ViceHook's overlay |
| vice-hud-meters | ViceHook plugin (no VISE or ScriptHook VI entry) | 5 | 1 per layer | loads as a ViceHook plugin, 20 s with no fault, and F12 shows its meters on the overlay under both (the part's host check fails: it is not on either host) |
| Bank Heist Mod 0.9.9 | VISE plugin (bhm-alarm-guard) with a Luau script | 5 | 1 per layer | the plugin loads on the VISE host, "vault alarm hook active", 20 s with no fault; the heist itself is the Luau script, not run |
| lightbar | VISE Luau script | 4 | 1 (larp, ViceLuau) | loads on ViceLuau and waits for an emergency vehicle; no police car was near the start, so its lights and siren weren't tried |
| Palmshift | VISE Luau phone app | 4 | none | not run: its script is made by its own Python packager (package.py), and running another project's build program is out for these runs |
| Chiev VI trainer 0.7.6 | ScriptHook VI plugin | | 2 per layer | loads on the ScriptHook VI host, 20 s with no fault in all four. Its F4 menu doesn't draw on ViceHook's overlay |
| vi-menu | ScriptHook VI plugin | | 2 per layer | loads on the ScriptHook VI host, 20 s with no fault in all four. Its F4 menu doesn't draw on ViceHook's overlay |
| gta6-spotify-radio | ScriptHook VI plugin | 9 | 1 per layer | loads on the ScriptHook VI host, 20 s with no fault under both. No Spotify was running, so it played nothing |
| OpenVault 0.2.0 | VISE plugin | | 2 per layer | loads on the VISE host, reads its ini and waits for the world, 20 s with no fault; one larp boot ended in a GPU reset of larp's own ("host GPU device removed") before the part finished |
| prone-firing 0.1.0 | VISE plugin | | 2 per layer | loads on the VISE host, 20 s with no fault in all four |

Evidence: [VIctory](compat/victory-nvidia-20261217-others.txt), [larp](compat/larp-20261217-others.txt). The Luau mods ran
later, on 2026-12-18, on ViceLuau under larp, with VISE v0.8.0's Luau modules beside them: [larp](compat/larp-20261218-d9.txt).

### Other mod platforms

What each one needs to run on ViceHook, as of 2026-12-18:

| Platform | Licence | On ViceHook |
|---|---|---|
| [gta6-mod-sdk](https://github.com/KillianG/gta6-mod-sdk) mods | MIT (its C ABI 1) | They run unchanged on `ViceModSdk.asi`, from `mods\gta6-mod-sdk\`. The SDK's own example and a check mod ran under larp: the F5 panel, god mode, the clock, the wallet and a weapon, 13 checks passed ([larp](compat/larp-20261218-d8.txt)). The weapon list, vehicles and jam guns aren't there yet: [from-gta6-mod-sdk.md](porting/from-gta6-mod-sdk.md) |
| Menyoo DX12 plugins and `.ms` macros | MIT | A port: [from-menyoo.md](porting/from-menyoo.md), with a worked port of a plugin and a table for the macros. Its Lua is for its multiplayer server, so nothing moves there |
| gta6master Lua scripts | MIT | A port: most of a script drives gta6master's own trainer by name. [from-gta6master.md](porting/from-gta6master.md), with its quick-actions example ported and tested |
| VIper mods | GPL-3.0 | A port, written from what the mod does: [from-viper.md](porting/from-viper.md) |

## Beside other projects

Each pair was started once under VIctory-NVIDIA c71899d and once under larp 3384f9f on 2026-12-17, with ViceHook dev
build 34a0868 in the mods folder and the self-test part keys, which opens ViceMenu with F4 and drives it by keys.
The other project's files were put in by hand, never by its installer.

| Beside | How it was put in | ViceMenu | The other project |
|---|---|---|---|
| VISE (from vicesouls 1.7.0) | its loader (xinput1_4.dll), vise_core.dll, vise.ini and profiles beside the layer's program | opens, 19 PASS 0 FAIL under both | started under both: its log matched the game image and loaded its native map |
| Chiev VI's ScriptHook VI fork 0.7.6 | shvi_core.dll in the mods folder, its shvi folder in the game folder | opens, 19 PASS 0 FAIL under both | started under both: its overlay hooked the swap chain |
| Menyoo DX12 4.3.1, trainer build | MenyooDX12.dll and menyooStuff in the mods folder | opens, 19 PASS 0 FAIL under both | started under both: "overlay ready" in its log |
| GrandTheftMenu 0.8.6 | GTM_Host.dll and GTM\plugins in the mods folder | opens, 19 PASS 0 FAIL under both | turns itself off beside ViceHook: "Conflicting host or duplicate plugin. GTM disabled." (larp; under VIctory it wrote no log). Its installer also stops when ViceHook.dll is there |

ViceHook's installer never removes or replaces another project's file without asking: tests/installtest.ps1 checks
it with all of these files in place. Evidence: [VIctory](compat/victory-nvidia-20261217-d10.txt),
[larp](compat/larp-20261217-d10.txt).

## The conformance plugin

`ViceHookConformance.asi` checks a ViceHook.dll against [sdk/abi/exports.txt](../sdk/abi/exports.txt), the list of
every export ViceHook has promised. Any build of the interface can run it: see
[sdk/conformance/README.md](../sdk/conformance/README.md).

| Date | ViceHook.dll | Layer | Exports | Behaviour checks | Evidence |
|---|---|---|---|---|---|
| 2026-12-16 | official 0.11.0 (release zip, attested) | VIctory-NVIDIA c71899d | 72 of 72 | 8 of 8 | [compat/conformance-0.11.0-victory-20261216.txt](compat/conformance-0.11.0-victory-20261216.txt) |
| 2026-12-16 | official 0.11.0 (release zip, attested) | larp (LarpCity) 3384f9f | 72 of 72 | 8 of 8 | [compat/conformance-0.11.0-larp-20261216.txt](compat/conformance-0.11.0-larp-20261216.txt) |

To add another build, run the plugin under it and open a **Compatibility report** issue with
`ViceHook-conformance.txt`.

## Add a run

Run the self-test on a copy of your save. It needs an empty `ViceMenu.selftest` next to `ViceMenu.asi`. Then open a
**Compatibility report** issue with its last line and `ViceHook.log`.
