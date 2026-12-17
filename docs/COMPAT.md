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
| Xbox Series 1.0.2.1 | 1794606036 | 6,820 of the 6,829 in its table | 7 of 7, one match each | on | supported since 0.1.0 |

## Runs

| Date | Layer | ViceHook | Result | Evidence |
|---|---|---|---|---|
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
