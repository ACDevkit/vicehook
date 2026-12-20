# Kerosene's ViceHook build

This branch (`larp-support` on ACDevkit/vicehook; the name is from when it began as larp support) is the ViceHook that
Kerosene ships: upstream [0x000NULL/vicehook](https://github.com/0x000NULL/vicehook) at a release tag, with nothing
of Kerosene's own in the code. What Kerosene needed went upstream and is in ViceHook 0.15.0:

- `createTextureFromPixels` / `setTexturePixels` (Kerosene 0.13.0's Vehicle Pictures),
  [#79](https://github.com/0x000NULL/vicehook/pull/79).
- `createFont`, `getTextWidthFont`, animated GIFs, `getImageInfo` and `drawImageFrame` (Kerosene 0.13.5's theme fonts
  and GIFs), [#82](https://github.com/0x000NULL/vicehook/pull/82).

The loader (`loader/`, target `ViceHookLoader`, `xinput1_4.dll` for larp, Nerr and VODKA) is upstream's since ViceHook
0.11.0, which took it from this branch; it builds to `build\loader\Release\xinput1_4.dll`, not `build\Release`.

Kerosene's earlier ViceHook work went upstream as pull requests
[#51](https://github.com/0x000NULL/vicehook/pull/51), [#52](https://github.com/0x000NULL/vicehook/pull/52),
[#53](https://github.com/0x000NULL/vicehook/pull/53) and [#54](https://github.com/0x000NULL/vicehook/pull/54), all
merged on 2026-12-15.

Kerosene builds the `ViceHook` and `ViceHookLoader` targets only (`build_vicehook_only.cmd` in Kerosene, and
`build_and_publish_vicehook.cmd` here). ViceMenu (`menu/`) stays in the tree because it is upstream's, but it is never
built for or shipped with Kerosene.

To follow upstream: `git fetch upstream`, `git merge upstream/main` into this branch, build, test, ship.

Last merged: upstream `v0.27.0` (ViceHook 0.27.0, the release tag, not `main`), on 2026-12-20, with one commit of
upstream's `main` picked on top: 8459188, "Fixed startup crash under larp on Wine" (upstream #87). Without it,
ViceHook 0.25.0 to 0.27.0 crash at start under Vodka and other layers whose own exe is the main module: the natives
scan kept that exe's file and read the game's offsets in it. Kerosene 0.14.1 ships this. Drop the pick at the next
upstream release that has it. (Before: `v0.20.0` on 2026-12-19, shipped with Kerosene 0.14.0.)

Until 2026-12-15 this branch was Kerosene's own ViceHook 0.3.5 (tag `kerosene-vicehook-0.3.5`), forked from upstream
0.3.2; it was then moved onto upstream with a merge that keeps that history.
