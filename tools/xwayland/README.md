# ViceHook on KDE Wayland with Vodka

If ViceHook reports a visible overlay but its menus are hidden behind the
borderless game, run the following in a terminal in the same XWayland
session. Install Python 3 and python-xlib first. Use one Vodka instance.

```sh
python3 tools/xwayland/vice_overlay.py
```

Press Ctrl+C to stop monitoring. For launcher integration, start it in
the background with `--parent "$$"` before launching the game. The helper
exits when that process disappears. Close the game to discard window hints.

Both windows can report fullscreen and share a window class. The helper
looks for a same-process, same-size overlay using its class or 32-bit
depth. Depth is a heuristic. Avoid using this with other same-size layered
windows. Ambiguous matches are skipped. The helper sets WM_TRANSIENT_FOR
only if there is no other non-root owner. If the overlay is still below
the game it requests a relative restack without activating the overlay.

This does not change Win32 ownership, game resolution or Wine desktop
settings. It requires XWayland and has only been tried with KWin.

Run tests from this directory with `python3 -m unittest -v test_overlay`.
