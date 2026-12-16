# Kerosene's ViceHook build

This branch (`larp-support` on ACDevkit/vicehook; the name is from when it began as larp support) is the ViceHook that
Kerosene ships: upstream [0x000NULL/vicehook](https://github.com/0x000NULL/vicehook) `main`, plus two things of
Kerosene's own:

- `loader/` (target `ViceHookLoader`, `xinput1_4.dll`): the loader for larp, Nerr and VODKA (under `vodka.exe`, only
  the `mods` folder beside it), which upstream doesn't ship.
- `createTextureFromPixels` / `setTexturePixels` (src/overlay.cpp, sdk/inc/main.h; Kerosene 0.13.0's Vehicle
  Pictures): a picture drawn from pixels in memory, no file, on both the Direct2D and the software path. To be offered
  upstream as a pull request.

Everything else is upstream's. Kerosene's own ViceHook work went upstream as pull requests
[#51](https://github.com/0x000NULL/vicehook/pull/51), [#52](https://github.com/0x000NULL/vicehook/pull/52),
[#53](https://github.com/0x000NULL/vicehook/pull/53) and [#54](https://github.com/0x000NULL/vicehook/pull/54), all
merged on 2026-12-15.

Kerosene builds the `ViceHook` and `ViceHookLoader` targets only (`build_vicehook_only.cmd` in Kerosene, and
`build_and_publish_vicehook.cmd` here). ViceMenu (`menu/`) stays in the tree because it is upstream's, but it is never
built for or shipped with Kerosene.

To follow upstream: `git fetch upstream`, `git merge upstream/main` into this branch, build, test, ship.

Last merged: upstream `main` at `83ab00a` (ViceHook 0.10.1), on 2026-12-16.

Until 2026-12-15 this branch was Kerosene's own ViceHook 0.3.5 (tag `kerosene-vicehook-0.3.5`), forked from upstream
0.3.2; it was then moved onto upstream with a merge that keeps that history.
