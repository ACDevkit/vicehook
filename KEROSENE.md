# Kerosene's ViceHook build

This branch (`larp-support` on ACDevkit/vicehook; the name is from when it began as larp support) is the ViceHook that
Kerosene ships. It is upstream
[0x000NULL/vicehook](https://github.com/0x000NULL/vicehook) `main` with:

- the four pull requests sent upstream, until they are merged there:
  [#54](https://github.com/0x000NULL/vicehook/pull/54) overlay with no owner,
  [#53](https://github.com/0x000NULL/vicehook/pull/53) overlay in view / DPI / scalers / part repaints,
  [#51](https://github.com/0x000NULL/vicehook/pull/51) XInput slot retries,
  [#52](https://github.com/0x000NULL/vicehook/pull/52) version info;
- `loader/` (target `ViceHookLoader`, `xinput1_4.dll`): the loader for larp, Nerr and VODKA, which upstream doesn't
  ship. It is Kerosene's only change of its own.

Kerosene builds the `ViceHook` and `ViceHookLoader` targets only (`build_vicehook_only.cmd` in Kerosene, and
`build_and_publish_vicehook.cmd` here). ViceMenu
(`menu/`) stays in the tree because it is upstream's, but it is never built for or shipped with Kerosene.

To follow upstream: fetch upstream, merge `upstream/main` into this branch, build, test, ship. Once a
pull request above is merged upstream, its commits come in with `upstream/main` and nothing else changes.

Until 2026-12-15 this branch was Kerosene's own ViceHook 0.3.5 (tag `kerosene-vicehook-0.3.5`); its work went into the
pull requests above, and the branch was moved onto upstream with a merge that keeps that history.
