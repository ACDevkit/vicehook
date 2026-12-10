# ViceHook under Wine on macOS

This branch (`mac-wine`, on top of `larp-support`) makes ViceHook run under
Wine on macOS (CrossOver's Wine with Apple's D3DMetal, Rosetta 2), where the
game runs through the larp compatibility layer. Two things did not work there:

1. **The game stayed black after the first script started.** ViceHook read the
   current fiber the way MSVC's inline `GetCurrentFiber()` does, from
   `gs:[0x20]`. Wine on macOS keeps only `gs:[0x30]` (the thread block's own
   address), `gs:[0x58]` and `gs:[0x60]` where Windows has them; `gs:[0x20]`
   holds something else. The first script then never gave the game's script
   thread back. `src/core.cpp` now takes the fiber from the thread block by its
   address (`NtCurrentTeb()`), which is right on Windows and under Wine alike.

2. **The overlay (a plugin's menu) drew nothing.** It paints a layered window
   through a Direct2D DC render target, and that Wine has none for it
   (`CreateDCRenderTarget` fails). `src/overlay.cpp` falls back to a painter
   without Direct2D: rectangles and images blended into the window's DIB by
   hand, text drawn by GDI into a grey picture that is used as coverage. The
   log says which painter is in use ("painting without Direct2D").
   `tests/softtest.cpp` renders a sample menu with it to a BMP.

There is also a little more logging of input (`input:` lines: whether the
game's window is in front, and the first key and pad presses that arrive), to
tell "the key never arrived" from "the menu did nothing with it".

## Building on a Mac

The released `ViceHook.dll` is built with MSVC. On a Mac this branch builds
with the cross compilers larp's macOS route already uses (Homebrew clang and
mingw-w64):

```sh
LARP=/path/to/larp MINHOOK=/path/to/minhook sh build-mac.sh
```

`build-mac/ViceHook.dll` then takes the place of the released file in `mods/`.
MinHook is https://github.com/TsudaKageyu/minhook (v1.3.3 was used).

## Keys under larp

larp itself uses F5 to F10, so a plugin's menu key is better put elsewhere
(F1 to F3 are free). CJK text shows only if Wine has a font for it.

Tested with Kerosene 0.10.0-alpha and 0.10.1-alpha on a MacBook Pro M4 Max,
macOS 27.2.1, CrossOver Wine 11: scripts tick, teleports and native calls
work, the menu opens and can be used.
