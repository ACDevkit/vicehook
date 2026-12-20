#!/usr/bin/env python3
"""Checks a plugin in a game that is already running, through ViceHook's control pipe. No reboot between checks.

    python tools/live.py pipe LINE
    python tools/live.py run MODS PART [--plugin ViceHookTest] [--asi FILE ...] [--out DIR] [--minutes 10] [--pid PID]
                             [--specs DIR]
    python tools/live.py selftest

The game runs with ViceHook.ini [pipe] on = 1 and a test plugin (ViceHookTest.asi, or ViceMenu.asi) whose word file
says "hold": it waits in the world and checks nothing. `run` copies each --asi into MODS (plugins load from copies,
so the files are free to overwrite), writes PART to the plugin's word file (MODS/<plugin>.selftest), sends "reload"
through the pipe, and reads the part's lines from MODS/ViceHook.log until "selftest: done". On the way it answers what
the part asks of a run script, as the boot-per-run script does:

    selftest: picture NAME overlay|frame   "overlayshot" or "frameshot" through the pipe, the PNG moved to OUT/shots
    selftest: picture NAME window          PrintWindow of the game's window (--pid, or the larp or victory process)
    selftest: press NAME KEYS              "key KEYS" through the pipe
    selftest: pipeask NAME LINE            LINE through the pipe, the answer in MODS/shots/NAME.txt
    selftest: fixedpic NAME [KIND] [S]     a picture (KIND window, the default, or frame or overlay) from one fixed
                                           camera: the part's first fixedpic makes a scripted camera 3 m behind the
                                           player and 8 m up, looking at where the player stood, and the part's end
                                           takes it away, so "before" and "after" show the same view. Before each
                                           picture a pad press (LB) keeps the HUD up, then it waits S seconds (2
                                           unless given) for the change to show: exposure eases in over 1 to 2 s
    selftest: pausepic NAME                the pause menu opened with the pad (START through the pipe, up to 5 tries,
                                           told open by its list's panel), a window picture, then closed again: the
                                           pause menu holds the scripts, so a part can't do these steps itself
    selftest: fixture NAME [PLACE]         a ready state set up through the pipe and checked before the part goes on:
                                           onfoot (let go of any seat, stool or scenario and out of any vehicle;
                                           at PLACE when given), penthouse and keys (onfoot at those places), car
                                           (onfoot, then in a spawned car's driver seat), pausemap (the pause map
                                           open: the part's own script waits until it closes at the part's end),
                                           checking (the save has a checking account: the console's money line;
                                           boot with live.ps1 start -Backup on a save that has one).
                                           PLACE is a name in PLACES or x,y,z. Writes MODS/shots/NAME.done, or
                                           NAME.none with what didn't take
    selftest: pausemappic NAME             the map's index (its filter list) opened with the pad: BACK opens the map
                                           (picture NAME-map), LEFT then RIGHT open the index on its first tab
                                           (NAME-01), DOWN goes through the other tabs (NAME-02, ...) until the first
                                           comes round again, then B and B back to the game. Each step is told by
                                           the picture (map_screen) and tried up to 3 times. No picture: the reason
                                           in MODS/shots/NAME.none instead of NAME.done
    selftest: legendpic NAME [tab=K]       the map's index lists, to read (not checked): with no tab, each tab's own
                                           list opened (RIGHT) and pictured, NAME-tab1 on, then LEFT, DOWN, RIGHT to
                                           the next, up to 8 or until the first comes round. With tab=K, tab K's list
                                           a page at a time: NAME-tabK-p1, DOWN x10, p2, ... up to 4 pages or until a
                                           page doesn't change. Then B back to the game. NAME.done, or NAME.none why
    selftest: legendpic NAME walk          each tab's list walked past its end: DOWN x15 with a picture after every
                                           3rd press, then LEFT, DOWN, RIGHT to the next tab, until the first comes
                                           round (up to 8). Then B to the map and LB, RB, LT, RT one at a time with a
                                           picture after each, and B back to the game. NAME-walk-01 on, in that order

and then writes MODS/shots/NAME.done. Once the part is done, tools/shotcheck.py compares the pictures with their
specs (--specs, default tests/shots) and each "shot PASS|FAIL" line counts as a check of the part: a picture that
fails its spec, never came or has no spec fails the part. With --pid it stops when the game ends ("GAME ENDED"). The part "crash" ends
the game on purpose: it passes when the game ended and a new MODS/ViceHook-crash.txt names vh-crash.asi. Afterwards the word file says "hold" again, so a later reload runs nothing. It
prints the PASS and FAIL lines and one summary line, and exits 0 only when the part said done with no FAIL.

`pipe` sends one console line and prints the JSON answer, {"ok":true,"lines":[...]}.

`selftest` runs `run` against a stand-in for the game (a pipe server and a log written by this script).
"""
import argparse
import contextlib
import ctypes
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
import zlib

PIPE = "ViceHook"
ASK_PICTURE = re.compile(r"selftest: picture (\S+) (overlay|window|frame)\s*$")
ASK_PRESS = re.compile(r"selftest: press (\S+) (.+?)\s*$")
ASK_PIPE = re.compile(r"selftest: pipeask (\S+) (.+?)\s*$")
ASK_PAUSE = re.compile(r"selftest: pausepic (\S+)\s*$")
ASK_PAUSEMAP = re.compile(r"selftest: pausemappic (\S+)\s*$")
# ViceHook's line when the game gets covered: 0.26.0's wording and the one after it
COVERED = re.compile(r"pads wait until it's in view|own pad waits until the game is in view")
ASK_LEGEND = re.compile(r"selftest: legendpic (\S+)(?: tab=(\d+)| (walk))?\s*$")
ASK_FIXTURE = re.compile(r"selftest: fixture (\S+)(?: (\S+))?\s*$")
# Named places for fixtures: x, y, z of the ground. penthouse is where the test save starts (on a stool); keys is the
# Keys billboard's old spot, W10's road.
PLACES = {"penthouse": (-5.9, -937.3, 194.0), "keys": (-2328.35, -5819.51, 1.24)}
CAR = "0x4892BE1F9E76DE37"  # banshee
CHECKING_SAVE = r"H:\GTA6\save-backups\b18-recal-20261218"  # a test copy of a save with BuckMe checking open
ASK_FIXED = re.compile(r"selftest: fixedpic (\S+)(?: (window|frame|overlay))?(?: (\d+(?:\.\d+)?))?\s*$")
CHECK = re.compile(r"(?:selftest|live|shot) (PASS|FAIL)\b")
DONE = re.compile(r"selftest: done")
HOLD = re.compile(r"selftest: hold: in the world")
RELOADED = re.compile(r"plugins unloaded|Plugins reloaded")
SPECS = os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir, "tests", "shots")


def shot_lines(shots, specs):
    """tools/shotcheck.py's lines for the pictures in SHOTS, one "shot PASS|FAIL" line per region."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    try:
        import shotcheck
    except ImportError:
        return ["live FAIL [strict]: shot check: tools/shotcheck.py is not beside live.py"]
    if not os.path.isdir(specs):
        return ["live FAIL [strict]: shot check: no specs folder %s" % specs]
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        shotcheck.run(shots, specs)
    return buf.getvalue().splitlines()


def pipe_send(line, timeout=120.0, name=PIPE):
    """One line out, one line back. Waits up to 10 s for the pipe while another client has it."""
    path = r"\\.\pipe" + "\\" + name
    t0 = time.time()
    while True:
        try:
            f = open(path, "r+b", buffering=0)
            break
        except OSError as e:
            if time.time() - t0 > 10:
                return "pipe: %s" % e
            time.sleep(0.1)
    got = {}

    def read():
        buf = b""
        try:
            while not buf.endswith(b"\n"):
                c = f.read(4096)
                if not c:
                    break
                buf += c
        except OSError as e:
            got["err"] = str(e)
        got["line"] = buf.decode("utf-8", "replace").strip()

    try:
        f.write((line + "\n").encode("utf-8"))
        th = threading.Thread(target=read, daemon=True)
        th.start()
        th.join(timeout)
        if th.is_alive():
            return "pipe: no answer within %d s" % timeout
        return got.get("line") or "pipe: %s" % got.get("err", "closed with no answer")
    finally:
        try:
            f.close()
        except OSError:
            pass


class LogTail:
    """Whole new lines of a growing file, from its end at the time this was made."""

    def __init__(self, path):
        self.path = path
        self.pos = os.path.getsize(path) if os.path.exists(path) else 0

    def lines(self):
        if not os.path.exists(self.path):
            return []
        with open(self.path, "rb") as f:
            f.seek(0, 2)
            if f.tell() < self.pos:
                self.pos = 0
            f.seek(self.pos)
            data = f.read()
        cut = data.rfind(b"\n")
        if cut < 0:
            return []
        self.pos += cut + 1
        return data[:cut].decode("utf-8", "replace").splitlines()


def alive(pid):
    """False once process PID has ended (or never was); True when it runs or PID is 0 (not watched)."""
    if not pid:
        return True
    k = ctypes.windll.kernel32
    k.OpenProcess.restype = ctypes.c_void_p
    h = k.OpenProcess(0x00100000, False, pid)  # SYNCHRONIZE
    if not h:
        return False
    # Signalled once it ended. Not GetExitCodeProcess: a process can end with code 259, which reads as STILL_ACTIVE
    ended = k.WaitForSingleObject(ctypes.c_void_p(h), 0) == 0
    k.CloseHandle(ctypes.c_void_p(h))
    return not ended


# ---- window pictures (PrintWindow; never a screen capture)
def write_png(path, w, h, rows):
    """rows: bytes of h rows, each w RGBA pixels."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + rows[y * w * 4:(y + 1) * w * 4] for y in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def pause_open(path):
    """Whether a window picture shows the pause menu: its list's panel, #20202D, fills the left of the picture below
    the rows (larp, 1.0.2.1)."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from shotcheck import read_png
    w, h, rows = read_png(path)
    n = near = 0
    for y in range(int(0.70 * h), int(0.93 * h), 4):
        for x in range(int(0.05 * w), int(0.25 * w), 4):
            r, g, b = rows[y][x][:3]
            n += 1
            near += abs(r - 0x20) <= 20 and abs(g - 0x20) <= 20 and abs(b - 0x2D) <= 20
    return n > 0 and near / n >= 0.8


def pause_picture(pid, png, pipe=PIPE):
    """The pause menu open, PNG a window picture of it, then closed. Says how it went."""
    probe = png + ".probe.png"
    pipe_send("pad CONNECT", name=pipe)
    for tries in range(1, 6):
        pipe_send("pad START 500", name=pipe)
        time.sleep(3)
        if window_picture(pid, probe) and pause_open(probe):
            time.sleep(1.5)  # the list fades in
            window_picture(pid, png)
            os.remove(probe)
            pipe_send("pad START 500", name=pipe)
            time.sleep(2)
            return "open after %d presses, picture taken, closed" % tries
    if os.path.exists(probe):
        os.remove(probe)
    return "not open after 5 presses"


def map_screen(path):
    """What a window picture of the game shows: "index" (the map's index list on the left), "map", "pause" (the pause
    menu's own list) or "game" (larp, 1.0.2.1, the colours read off pictures at 1264x681)."""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from shotcheck import read_png
    w, h, rows = read_png(path)

    def share(x0, x1, y0, y1, col, tol):
        n = near = 0
        for y in range(int(y0 * h), int(y1 * h), 2):
            for x in range(int(x0 * w), int(x1 * w), 4):
                n += 1
                near += all(abs(rows[y][x][i] - col[i]) <= tol for i in range(3))
        return near / max(n, 1)
    if share(.04, .26, .45, .95, (0x1C, 0x20, 0x2C), 6) > .9:  # the index list's panel
        return "index"
    if share(.70, .95, .005, .07, (0x1C, 0x1C, 0x2C), 10) > .9:  # the map's bar of tabs along the top
        return "map"
    return "pause" if share(.05, .25, .70, .93, (0x20, 0x20, 0x2D), 20) > .8 else "game"


PAD_SETTLE = 1.0  # times each wait for a screen after a pad press (the selftest makes it short)


def pausemap_pictures(pid, shots, name, pipe=PIPE, shoot=None):
    """The map's index opened by pad, a picture of the map and of each of its tabs, then back to the game. Says how
    it went; the pictures are SHOTS/NAME-map.png and NAME-01.png on."""
    shoot = shoot or window_picture
    wait = lambda s: time.sleep(s * PAD_SETTLE)  # noqa: E731
    probe = os.path.join(shots, name + ".probe.png")

    def press(button, want, tries=3):
        for _ in range(tries):
            pipe_send("pad %s 200" % button, name=pipe)
            wait(2.5)
            if shoot(pid, probe) and map_screen(probe) == want:
                return True
        return False
    said = []
    try:
        pipe_send("pad CONNECT", name=pipe)
        if not press("BACK", "map"):
            return "the map didn't open after 3 BACK presses"
        os.replace(probe, os.path.join(shots, name + "-map.png"))
        pipe_send("pad LEFT 200", name=pipe)  # the index's column of tabs
        wait(1)
        if not press("RIGHT", "index"):
            return "the map's index didn't open after 3 RIGHT presses"
        os.replace(probe, os.path.join(shots, name + "-01.png"))
        # The index opens in its first tab's list: LEFT goes to the column of tabs, where DOWN goes to the next tab
        pipe_send("pad LEFT 200", name=pipe)
        wait(1.5)
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        from shotcheck import read_png, region
        panel = [0, 0, .3, 1]
        start = region(read_png(probe), panel) if shoot(pid, probe) else []
        n = 1
        for n in range(2, 16):  # a tab of each kind of marker: DOWN until the first tab comes round again
            pipe_send("pad DOWN 200", name=pipe)
            wait(1.5)
            png = os.path.join(shots, "%s-%02d.png" % (name, n))
            if not shoot(pid, png):
                break
            now = region(read_png(png), panel)
            if sum(1 for a, b in zip(start, now) if max(abs(a[i] - b[i]) for i in range(3)) > 30) / len(now) < .01:
                os.remove(png)  # round again
                n -= 1
                break
        said.append("map and %d index tab%s pictured" % (n, "" if n == 1 else "s"))
    finally:
        for _ in range(4):  # B closes the index, B the map
            if shoot(pid, probe) and map_screen(probe) not in ("index", "map", "pause"):
                break
            pipe_send("pad B 200", name=pipe)
            wait(2)
        else:
            said.append("still not back in the game after 4 B presses")
        if os.path.exists(probe):
            os.remove(probe)
    return "; ".join(said) + ("" if said[-1:] and "still" in said[-1] else ", back in the game")


def legend_pictures(pid, shots, name, tab=0, pipe=PIPE, shoot=None, walk=False):
    """The map's index lists, pictured to be read: every tab's list (NAME-tab1.png on), tab TAB's list a page at a
    time (NAME-tabK-p1.png on), or with WALK each tab's list past its end and then the map's shoulder buttons
    (NAME-walk-01.png on). Then back to the game. Says how it went."""
    shoot = shoot or window_picture
    wait = lambda s: time.sleep(s * PAD_SETTLE)  # noqa: E731
    probe = os.path.join(shots, name + ".probe.png")
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from shotcheck import read_png, region
    panel = [0, 0, .3, 1]

    def pad(button, settle=1.5):
        pipe_send("pad %s 200" % button, name=pipe)
        wait(settle)

    def press(button, want, tries=3):
        for _ in range(tries):
            pad(button, 2.5)
            if shoot(pid, probe) and map_screen(probe) == want:
                return True
        return False

    def same(a, b):  # the index panel within 1% of its pixels
        return sum(1 for x, y in zip(a, b) if max(abs(x[i] - y[i]) for i in range(3)) > 30) / max(len(b), 1) < .01

    def picture(png):
        return region(read_png(png), panel) if shoot(pid, png) else None
    said = []
    try:
        pipe_send("pad CONNECT", name=pipe)
        if not press("BACK", "map"):
            return "the map didn't open after 3 BACK presses"
        pad("LEFT", 1)  # the index's column of tabs
        if not press("RIGHT", "index"):
            return "the map's index didn't open after 3 RIGHT presses"
        if walk:  # each list past its end, then the shoulder buttons on the map: what's further down or behind them
            pics = []

            def snap():
                pics.append(os.path.join(shots, "%s-walk-%02d.png" % (name, len(pics) + 1)))
                return shoot(pid, pics[-1])
            first, n = None, 0
            for k in range(1, 9):
                top = picture(probe)  # the list as it opens, to tell when the first tab comes round
                if top is None or (first is not None and same(first, top)):
                    break
                first, n = first or top, k
                for d in range(1, 16):
                    pad("DOWN", 1 if d % 3 == 0 else .3)
                    if d % 3 == 0:
                        snap()
                pad("LEFT"), pad("DOWN"), pad("RIGHT")
            said.append("%d tab%s walked" % (n, "" if n == 1 else "s"))
            pad("B", 2)  # out of the index, onto the map
            if not (shoot(pid, probe) and map_screen(probe) == "map"):
                said.append("not on the map after B")
            for b in ("LB", "RB", "LT", "RT"):
                a = pipe_send("pad %s 200" % b, name=pipe)
                if "what is" in a:
                    said.append("%s: this ViceHook has no such pad button" % b)
                    continue
                wait(2)
                snap()
            said[0] += ", %d pictures" % len(pics)
        elif not tab:  # each tab's list: LEFT to the tabs, DOWN to the next, RIGHT into its list
            first, n = None, 0
            for k in range(1, 9):
                png = os.path.join(shots, "%s-tab%d.png" % (name, k))
                now = picture(png)
                if now is None:
                    break
                if first is not None and same(first, now):
                    os.remove(png)  # round again
                    break
                first, n = first or now, k
                if k < 8:
                    pad("LEFT"), pad("DOWN"), pad("RIGHT")
            said.append("%d index tab%s pictured" % (n, "" if n == 1 else "s"))
        else:
            pad("LEFT")
            for _ in range(tab - 1):
                pad("DOWN")
            pad("RIGHT")
            last, n = None, 0
            for page in range(1, 5):
                png = os.path.join(shots, "%s-tab%d-p%d.png" % (name, tab, page))
                now = picture(png)
                if now is None:
                    break
                if last is not None and same(last, now):
                    os.remove(png)  # the list's end
                    break
                last, n = now, page
                if page < 4:
                    for _ in range(10):
                        pad("DOWN", .3)
                    wait(1)
            said.append("tab %d: %d page%s pictured" % (tab, n, "" if n == 1 else "s"))
    finally:
        for _ in range(6):  # B out of the list, the index and the map
            if shoot(pid, probe) and map_screen(probe) not in ("index", "map", "pause"):
                break
            pad("B", 2)
        else:
            said.append("still not back in the game after 6 B presses")
        if os.path.exists(probe):
            os.remove(probe)
    return "; ".join(said) + ("" if said[-1:] and "still" in said[-1] else ", back in the game")


def game_pid():
    for exe in ("larp.exe", "victory.exe"):
        out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq " + exe, "/FO", "CSV", "/NH"], capture_output=True,
                             text=True).stdout
        m = re.search(r'^"[^"]+","(\d+)"', out, re.M)
        if m:
            return int(m.group(1))
    return 0


def window_picture(pid, path):
    """The process's largest visible window that is not ViceHook's overlay or a console, by PrintWindow. False when
    there is none. Up to 6 tries when the picture comes back nearly all black (PrintWindow got no frame)."""
    from ctypes import wintypes
    u, g = ctypes.windll.user32, ctypes.windll.gdi32
    u.SetProcessDPIAware()
    best = [0, 0]
    proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

    def each(h, _):
        p = wintypes.DWORD()
        u.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value != pid or not u.IsWindowVisible(h):
            return True
        cls = ctypes.create_unicode_buffer(256)
        u.GetClassNameW(h, cls, 256)
        if cls.value in ("ViceHookOverlay", "ConsoleWindowClass"):
            return True
        r = wintypes.RECT()
        u.GetClientRect(h, ctypes.byref(r))
        area = (r.right - r.left) * (r.bottom - r.top)
        if area > best[1]:
            best[:] = [h, area]
        return True

    u.EnumWindows(proc(each), 0)
    h = best[0]
    if not h:
        return False
    r = wintypes.RECT()
    u.GetClientRect(h, ctypes.byref(r))
    w, ht = r.right - r.left, r.bottom - r.top
    # A window that isn't DPI aware (the game under larp) draws at its own size into the top left of the bitmap of a
    # DPI-aware caller: with Windows at 125 %, 1264x681 of 1580x851, the rest black. Only its part is kept.
    cw, ch = w, ht
    try:
        u.GetWindowDpiAwarenessContext.restype = ctypes.c_void_p
        u.GetAwarenessFromDpiAwarenessContext.argtypes = [ctypes.c_void_p]
        dpi = u.GetDpiForSystem()
        if u.GetAwarenessFromDpiAwarenessContext(u.GetWindowDpiAwarenessContext(h)) == 0 and dpi > 96:
            cw, ch = round(w * 96 / dpi), round(ht * 96 / dpi)
    except AttributeError:  # before Windows 10 1607
        pass
    for _ in range(6):
        wdc = u.GetDC(h)
        dc = g.CreateCompatibleDC(wdc)
        bmp = g.CreateCompatibleBitmap(wdc, w, ht)
        old = g.SelectObject(dc, bmp)
        u.PrintWindow(h, dc, 3)
        bi = struct.pack("<IiiHHIIiiII", 40, w, -ht, 1, 32, 0, 0, 0, 0, 0, 0)
        buf = ctypes.create_string_buffer(w * ht * 4)
        g.GetDIBits(dc, bmp, 0, ht, buf, ctypes.c_char_p(bi), 0)
        g.SelectObject(dc, old)
        g.DeleteObject(bmp)
        g.DeleteDC(dc)
        u.ReleaseDC(h, wdc)
        px = bytearray(b"".join(buf.raw[y * w * 4:(y * w + cw) * 4] for y in range(ch)))
        px[0::4], px[2::4] = px[2::4], px[0::4]  # BGRA to RGBA
        px[3::4] = b"\xff" * (cw * ch)
        write_png(path, cw, ch, bytes(px))
        samples = [px[((y * ch // 27) * cw + x * cw // 48) * 4:][:3] for y in range(27) for x in range(48)]
        if sum(1 for s in samples if sum(s) < 20) / len(samples) < 0.9:
            break
        time.sleep(0.5)
    return True


# ---- run a part
class Game:
    """Console lines to the game through the pipe, with their answers read."""
    def __init__(self, pipe):
        self.pipe = pipe

    def line(self, text):
        a = pipe_send(text, name=self.pipe)
        if '"ok":true' not in a:
            raise RuntimeError("%s -> %s" % (text, a))
        m = re.search(r'"\$\d+ = ([^"]*)"', a)
        return m.group(1) if m else ""

    def vector(self, text):
        v = [float(x) for x in re.findall(r"-?\d+(?:\.\d+)?", self.line(text))]
        if len(v) != 3:
            raise RuntimeError("%s gave no vector" % text)
        return v

    def truth(self, text):
        return self.line(text).strip().lower() in ("true", "1")

    def ref(self, text):
        """The $n the console gave the line's result, for a later line to use (an entity prints as two cells)."""
        a = pipe_send(text, name=self.pipe)
        m = re.search(r'"(\$\d+) = ', a)
        if '"ok":true' not in a or not m:
            raise RuntimeError("%s -> %s" % (text, a))
        return m.group(1)


class FixedCamera(Game):
    """The one scripted camera of a part's fixedpic pictures, through console lines on the pipe."""
    FIRST_WAIT = 4.0  # the session's first scripted camera still showed black after 1.5 s (T1, 2026-12-17)

    def __init__(self, pipe):
        Game.__init__(self, pipe)
        self.cam = None

    def up(self):
        """Makes the camera at the part's first fixedpic; later ones keep it. Says what it did."""
        if self.cam:
            return "the camera kept"
        self.line("pad CONNECT")
        at, fw = self.vector("GET_ENTITY_COORDS me false"), self.vector("GET_ENTITY_FORWARD_VECTOR me")
        # 3 m behind, as ViceMenu's pictures, and above roofs and trees: in a wall or a trunk it shows black or bark
        pos = (at[0] - fw[0] * 3, at[1] - fw[1] * 3, at[2] + 8.2)
        cam = self.line('CREATE_CAMERA_WITH_PARAMS "DEFAULT_SCRIPTED_CAMERA" %.2f %.2f %.2f 0 0 0 50 true 2' % pos)
        if not re.fullmatch(r"\d+|0x[0-9A-Fa-f]+", cam) or cam in ("0", "-1"):
            raise RuntimeError("no camera: CREATE_CAMERA_WITH_PARAMS gave %r" % cam)
        self.cam = cam
        self.line("POINT_CAM_AT_COORD %s %.2f %.2f %.2f" % (cam, at[0], at[1], at[2]))
        self.line("RENDER_SCRIPT_CAMS true false 0 true false 0")
        time.sleep(self.FIRST_WAIT)
        return "camera %s made at %.1f %.1f %.1f" % ((cam,) + pos)

    def down(self):
        if self.cam:
            cam, self.cam = self.cam, None
            self.line("RENDER_SCRIPT_CAMS false false 0 true false 0")
            self.line("DESTROY_CAM %s false" % cam)


FIXTURE_WAIT = 1.0  # times each wait in a fixture (the selftest makes it short)


def fixture(name, place=None, pipe=PIPE, pid=0, shots=None):
    """Sets up a named ready state through the pipe and checks it took. Returns (ok, what it did or what failed)."""
    g, did = Game(pipe), []
    wait = lambda s: time.sleep(s * FIXTURE_WAIT)  # noqa: E731
    if name == "pausemap":
        shots = shots or tempfile.gettempdir()
        probe = os.path.join(shots, "fixture-pausemap.png")
        for _ in range(3):
            pipe_send("pad CONNECT", name=pipe)
            pipe_send("pad BACK 200", name=pipe)
            wait(2.5)
            if window_picture(pid or game_pid(), probe) and map_screen(probe) in ("map", "index"):
                return True, "the pause map is open"
        return False, "the pause map didn't open after 3 BACK presses"
    if name == "checking":  # set at boot (the save), so only checked here: ViceHook's console line money
        a = pipe_send("money", name=pipe)
        said = ", ".join(json.loads(a).get("lines", [])) if a.startswith("{") else a
        if '"ok":true' in a and re.search(r"checking \$-?\d", said):
            return True, said
        if "not open" in said:
            return False, "%s: this save has no checking account; boot with live.ps1 start -Backup %s" % (said, CHECKING_SAVE)
        return False, "money -> %s (a ViceHook.dll from 64a37d6 on has the money line)" % said
    if name not in ("onfoot", "penthouse", "keys", "car"):
        return False, "no fixture %r (onfoot, penthouse, keys, car, pausemap, checking)" % name
    spot = place or (name if name in PLACES else None)
    if spot:
        try:
            spot = PLACES[spot] if spot in PLACES else tuple(float(v) for v in spot.split(","))[:3]
        except ValueError:
            return False, "the place %r is neither a name (%s) nor x,y,z" % (place, ", ".join(PLACES))
    def let_go():  # each line is tried, a missing one noted once
        for ln in ("CLEAR_PED_TASKS_IMMEDIATELY me false false", "DETACH_ENTITY me true true", "NEW_LOAD_SCENE_STOP",
                   "CLEAR_FOCUS", "CLEAR_ROOM_FOR_ENTITY me", "FREEZE_ENTITY_POSITION me false"):
            try:
                g.line(ln)
            except RuntimeError as e:
                if "(%s)" % e not in did:
                    did.append("(%s)" % e)
    # Out of a vehicle the game's own way before any clear-tasks: clearing a seated driver's tasks was followed once by a
    # GPU wait that never ended and the title's 30 s watchdog (2026-12-19 09:44). Get out, else warp out (flag 16).
    if g.truth("IS_PED_IN_ANY_VEHICLE me false false false"):
        for flags in (0, 16):
            g.line("TASK_LEAVE_ANY_VEHICLE me 0 %d" % flags)
            for _ in range(12):
                wait(0.5)
                if not g.truth("IS_PED_IN_ANY_VEHICLE me false false false"):
                    break
            else:
                continue
            did.append("out of the vehicle" + (" (warped)" if flags else ""))
            break
    let_go()
    if not spot and g.truth("IS_PED_IN_ANY_VEHICLE me false false false"):
        spot = tuple(g.vector("GET_ENTITY_COORDS me false"))  # a teleport takes the player out of a vehicle
    if spot:
        # Let go and move, up to 5 times: right after a load the penthouse stool can hold the player through the first
        # move or two (G14 on the second PC: "5409 m from the place" after one; its own code needed 2 of 5)
        x, y, z = spot
        for n in range(1, 6):
            if n > 1:
                wait(1.5)
                let_go()
            g.line("SET_ENTITY_COORDS me %.2f %.2f %.2f false false false false -1.0" % (x, y, z + 1.5))
            for _ in range(20):  # the world around the spot loaded, up to 10 s
                g.line("REQUEST_COLLISION_AT_COORD %.2f %.2f %.2f" % (x, y, z))
                if g.truth("HAS_COLLISION_LOADED_AROUND_ENTITY me"):
                    break
                wait(0.5)
            else:
                did.append("collision not loaded after 10 s")
            at = g.vector("GET_ENTITY_COORDS me false")
            if sum((a - b) ** 2 for a, b in zip(at, spot)) ** 0.5 <= 50:
                break
        if n > 1:
            did.append("there on move %d" % n)
    wait(1)
    if name == "car":
        g.line("SET_PED_INTO_VEHICLE me %s -1" % g.ref("spawn vehicle " + CAR))
        wait(1)
    fails = []
    inside = g.truth("IS_PED_IN_ANY_VEHICLE me false false false")
    if inside != (name == "car"):
        fails.append("in a vehicle" if inside else "not in the car")
    if name != "car" and g.truth("IS_PED_USING_ANY_SCENARIO me false"):
        fails.append("still in a scenario")
    at = g.vector("GET_ENTITY_COORDS me false")
    if spot:
        far = ((at[0] - spot[0]) ** 2 + (at[1] - spot[1]) ** 2 + (at[2] - spot[2]) ** 2) ** 0.5
        if far > 50:
            fails.append("%.0f m from the place" % far)
    did.append("at %.1f %.1f %.1f" % tuple(at))
    return not fails, "; ".join(fails + did)


IDLE_WAIT = 1.5  # seconds for the HUD to come back after the pad press (the selftest makes it short)


def hud_up(pipe):
    """The game's idle camera hides the HUD, minimap and all, once the player has stood still a while, and
    IS_CINEMATIC_IDLE_CAM_RENDERING says false while it does (seen 2026-12-19, letterboxed and not): a pad press through
    the pipe ends it before every window or frame picture, as fixedpic does. ViceMenu has no use for LB. Says so."""
    pipe_send("pad LB 100", timeout=5, name=pipe)
    time.sleep(IDLE_WAIT)
    return "LB pressed; "


def take_picture(kind, png, mods, pid, pipe):
    """A window picture (PrintWindow) or ViceHook's frame or overlay picture moved to PNG. Says how it went."""
    if kind == "window":
        return "taken" if window_picture(pid or game_pid(), png) else "no window"
    src = os.path.join(mods, "ViceFrame.png" if kind == "frame" else "ViceOverlay.png")
    if os.path.exists(src):
        os.remove(src)
    a = pipe_send("frameshot" if kind == "frame" else "overlayshot", name=pipe)
    for _ in range(50):
        if os.path.exists(src):
            break
        time.sleep(0.1)
    time.sleep(0.3)  # written in full
    if os.path.exists(src):
        shutil.move(src, png)
    return a


def run_part(mods, part, plugin="ViceHookTest", asi=(), out=None, minutes=10.0, pid=0, pipe=PIPE, say=print,
             specs=SPECS):
    """Reloads the plugins with PART in the plugin's word file and answers its asks, then checks the pictures against
    SPECS. Returns a dict: verdict (PASS, FAIL, NO DONE LINE or RELOAD FAILED), passes, fails, lines, asks, seconds,
    out, view."""
    t0 = time.time()
    out = out or os.path.join(mods, "live-results", time.strftime("%Y%m%d-%H%M%S-") + re.sub(r"[^\w-]", "_", part))
    shots = os.path.join(out, "shots")
    os.makedirs(shots, exist_ok=True)
    asks_dir = os.path.join(mods, "shots")
    os.makedirs(asks_dir, exist_ok=True)
    for f in os.listdir(asks_dir):
        if f.endswith(".done") or f.endswith(".txt"):
            os.remove(os.path.join(asks_dir, f))
    for a in asi:
        shutil.copy2(a, mods)
    tail = LogTail(os.path.join(mods, "ViceHook.log"))
    word = os.path.join(mods, plugin + ".selftest")
    res = {"verdict": "", "passes": 0, "fails": 0, "lines": [], "asks": [], "seconds": 0.0, "out": out}
    camera, paused = FixedCamera(pipe), False
    with open(word, "w") as f:
        f.write(part)
    try:
        # Whether a player's pad reaches the game, said at each part's start (and if it changes during the part). Only
        # said: the pad presses of this script reach the game whatever covers it (2026-12-19: a terminal in front of the
        # game failed a whole release pass when this was a fail). A ViceHook older than the view line: "not known".
        m = re.search(r'"lines":\["([^"]*)"', pipe_send("view", name=pipe))
        res["view"] = m.group(1) if m else ""
        say("part %s: %s" % (part, res["view"] or "view: not known (a ViceHook without the view line)"))
        # Slot 0 a connected pad before the part's first press: larp polls an empty slot only now and then, so a part's
        # first short press could go unread (b13b-24d6187, 2026-12-19: the first A read 0 times, the next 15 times)
        pipe_send("pad CONNECT", name=pipe)
        ans = pipe_send("reload", name=pipe)
        if '"ok":true' not in ans:
            res["verdict"] = "RELOAD FAILED"
            res["asks"].append("reload -> " + ans)
            return res
        loaded = done = ended = False
        log = open(os.path.join(out, "log.txt"), "w", encoding="utf-8")
        while not done and not ended and time.time() - t0 < minutes * 60:
            time.sleep(0.1)
            if not alive(pid):
                ended = True  # the lines it wrote last are still read below
            for line in tail.lines():
                log.write(line + "\n")
                if RELOADED.search(line):
                    loaded = True
                if not loaded:  # the last part's unload handler check comes before the reload
                    continue
                if "the layer read XInput slot 0 0 times and SDL buttons 0 times" in line:  # a press the game never read
                    res["unread"] = res.get("unread", 0) + 1
                if COVERED.search(line):  # covered during the part: what by, said and kept
                    m = re.search(r'"lines":\["([^"]*)"', pipe_send("view", name=pipe))
                    res["view"] = m.group(1) if m else "view: held"
                    res["asks"].append("during the part: " + res["view"])
                    say("part %s: during the part: %s" % (part, res["view"]))
                if "selftest" in line:
                    res["lines"].append(line)
                m = ASK_PICTURE.search(line)
                if m:
                    name, kind = m.groups()
                    png = os.path.join(shots, name + ".png")
                    first = hud_up(pipe) if kind != "overlay" else ""
                    res["asks"].append("picture %s %s -> %s%s" % (name, kind, first, take_picture(kind, png, mods, pid, pipe)))
                    if os.path.exists(png):  # only a picture that came is answered: the check then fails by itself
                        open(os.path.join(asks_dir, name + ".done"), "w").close()
                    else:
                        open(os.path.join(shots, name + ".missing"), "w").close()
                    continue
                m = ASK_FIXED.search(line)
                if m:
                    name, kind, wait = m.group(1), m.group(2) or "window", float(m.group(3) or 2)
                    png = os.path.join(shots, name + ".png")
                    try:
                        how = camera.up()
                        camera.line("pad LB 100")  # the game's idle camera hides the HUD once the player stands still
                        time.sleep(wait)
                        how += "; " + take_picture(kind, png, mods, pid, pipe)
                    except (RuntimeError, OSError) as e:
                        how = "failed: %s" % e
                    res["asks"].append("fixedpic %s %s -> %s" % (name, kind, how))
                    if os.path.exists(png):
                        open(os.path.join(asks_dir, name + ".done"), "w").close()
                    else:
                        open(os.path.join(shots, name + ".missing"), "w").close()
                    continue
                m = ASK_PAUSE.search(line)
                if m:
                    png = os.path.join(shots, m.group(1) + ".png")
                    a = pause_picture(pid or game_pid(), png, pipe)
                    res["asks"].append("pausepic %s -> %s" % (m.group(1), a))
                    if os.path.exists(png):
                        open(os.path.join(asks_dir, m.group(1) + ".done"), "w").close()
                    else:
                        open(os.path.join(shots, m.group(1) + ".missing"), "w").close()
                    continue
                m = ASK_FIXTURE.search(line)
                if m:
                    try:
                        ok, how = fixture(m.group(1), m.group(2), pipe, pid, shots)
                    except (RuntimeError, OSError) as e:
                        ok, how = False, "failed: %s" % e
                    paused = paused or (ok and m.group(1) == "pausemap")
                    res["asks"].append("fixture %s%s -> %s" % (m.group(1), " " + m.group(2) if m.group(2) else "", how))
                    if ok:
                        open(os.path.join(asks_dir, m.group(1) + ".done"), "w").close()
                    else:
                        with open(os.path.join(asks_dir, m.group(1) + ".none"), "w") as f:
                            f.write(how)
                    continue
                m = ASK_PAUSEMAP.search(line)
                if m:
                    name = m.group(1)
                    try:
                        a = pausemap_pictures(pid or game_pid(), shots, name, pipe)
                    except (RuntimeError, OSError) as e:
                        a = "failed: %s" % e
                    res["asks"].append("pausemappic %s -> %s" % (name, a))
                    if os.path.exists(os.path.join(shots, name + "-01.png")):
                        open(os.path.join(asks_dir, name + ".done"), "w").close()
                    else:  # the part reads why, as from a picture the run script couldn't take
                        with open(os.path.join(asks_dir, name + ".none"), "w") as f:
                            f.write(a)
                    continue
                m = ASK_LEGEND.search(line)
                if m:
                    name, tab, walk = m.group(1), int(m.group(2) or 0), bool(m.group(3))
                    try:
                        a = legend_pictures(pid or game_pid(), shots, name, tab, pipe, walk=walk)
                    except (RuntimeError, OSError) as e:
                        a = "failed: %s" % e
                    res["asks"].append("legendpic %s%s -> %s" % (name, " tab=%d" % tab if tab else " walk" if walk else "", a))
                    first = name + "-walk-01.png" if walk else "%s-tab%d%s.png" % (name, tab or 1, "-p1" if tab else "")
                    if os.path.exists(os.path.join(shots, first)):
                        open(os.path.join(asks_dir, name + ".done"), "w").close()
                    else:
                        with open(os.path.join(asks_dir, name + ".none"), "w") as f:
                            f.write(a)
                    continue
                m = ASK_PRESS.search(line)
                if m:
                    a = pipe_send("key " + m.group(2), name=pipe)
                    res["asks"].append("press %s key %s -> %s" % (m.group(1), m.group(2), a))
                    open(os.path.join(asks_dir, m.group(1) + ".done"), "w").close()
                    continue
                m = ASK_PIPE.search(line)
                if m:
                    a = pipe_send(m.group(2), name=pipe)
                    with open(os.path.join(asks_dir, m.group(1) + ".txt"), "w") as f:
                        f.write(a)
                    res["asks"].append("pipeask %s %s -> %s" % (m.group(1), m.group(2), a))
                    open(os.path.join(asks_dir, m.group(1) + ".done"), "w").close()
                    continue
                # "hold" ends only a run of the part hold: with two test plugins, the other one says it too
                if DONE.search(line) or (part == "hold" and HOLD.search(line)):
                    done = True
        log.close()
        if part.split()[0:1] == ["crash"]:
            # The crash part ends the game on purpose (vh-crash.asi): the check is the crash report it leaves
            report = os.path.join(mods, "ViceHook-crash.txt")
            fresh = os.path.exists(report) and os.path.getmtime(report) >= t0 - 1
            text = open(report, encoding="utf-8", errors="replace").read() if fresh else ""
            ok = ended and "vh-crash.asi" in text
            res["lines"].append("live %s [strict]: crash: the game ended and ViceHook-crash.txt names vh-crash.asi (%s)" % (
                "PASS" if ok else "FAIL", "game ended, report written" if ok else
                "game %s, report %s" % ("ended" if ended else "still running", "written" if fresh else "missing")))
            if fresh:
                shutil.copy2(report, out)
            done = True
        if os.listdir(shots):  # the pictures count as checks: a part whose pictures fail is not a pass
            shot = shot_lines(shots, specs)
            res["lines"] += shot
            with open(os.path.join(out, "shotcheck.txt"), "w", encoding="utf-8") as f:
                f.write("\n".join(shot + [""]))
        res["passes"] = sum(1 for l in res["lines"] if CHECK.search(l) and "PASS" in CHECK.search(l).group(0))
        res["fails"] = sum(1 for l in res["lines"] if CHECK.search(l) and "FAIL" in CHECK.search(l).group(0))
        res["verdict"] = ("GAME ENDED" if ended and not done else "NO DONE LINE" if not done else
                          "FAIL" if res["fails"] else "PASS")
        res["ended"] = ended
        return res
    finally:
        try:
            camera.down()  # the player's own camera back, whatever happened
        except (RuntimeError, OSError) as e:
            res["asks"].append("fixedpic camera not taken away: %s" % e)
        if paused:  # a pausemap fixture: B closes the index and the map
            for _ in range(2):
                pipe_send("pad B 200", name=pipe)
                time.sleep(2 * FIXTURE_WAIT)
        with open(word, "w") as f:  # a later reload runs nothing
            f.write("hold")
        res["seconds"] = time.time() - t0
        with open(os.path.join(out, "lines.txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(res["lines"] + [""]))
        with open(os.path.join(out, "asks.txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(res["asks"] + [""]))
        with open(os.path.join(out, "result.json"), "w", encoding="utf-8") as f:
            json.dump(dict(res, part=part, plugin=plugin), f, indent=1)


def summary(res, part):
    """The part's one line. When it didn't pass, the likely causes ViceHook logged: pad presses the layer never read
    (larp polls an empty pad slot only now and then: a ViceHook older than pad CONNECT, 2026-12-17), and the game
    covered during the part (a player's pad waits then; the script's own presses don't)."""
    why = []
    if res["verdict"] != "PASS":
        if res.get("unread"):
            why.append("%d pad press%s the game never read" % (res["unread"], "" if res["unread"] == 1 else "es"))
        covered = [a[len("during the part: "):] for a in res["asks"] if a.startswith("during the part: ")]
        if covered:
            why.append("covered during the part (%s)" % covered[-1])
    return "live: %s part %s: %d PASS, %d FAIL, %d asks answered; %.1f s from reload to done; results %s%s" % (
        res["verdict"], part, res["passes"], res["fails"], len(res["asks"]), res["seconds"], res["out"],
        "; likely: " + ", ".join(why) if why else "")


# ---- the stand-in for the game, for selftest
class FakeGame:
    """A pipe server and a ViceHook.log. On "reload" it plays SCRIPT: log lines, and "ask" steps that wait for the
    answer (the .done file, and for pictures the shot command first). Records every pipe line it got."""
    GENERIC_READ_WRITE = 3

    def __init__(self, mods, name, script):
        self.mods, self.name, self.script, self.got = mods, name, script, []
        self.view = "view: the game is in front (pads reach it)"
        self.at, self.seated, self.stubborn, self.driving = (100.0, -200.0, 10.0), False, False, False
        self.checking, self.sticky, self.stuck_in = "not open", 0, False
        self.log = os.path.join(mods, "ViceHook.log")
        with open(self.log, "a") as f:
            f.write("ViceHook started\nselftest: hold: in the world, no checks\n")
        self.stop = False
        self.ready = threading.Event()
        threading.Thread(target=self.serve, daemon=True).start()
        self.ready.wait(5)

    def write(self, line):
        with open(self.log, "a") as f:
            f.write(line + "\n")

    def play(self):
        self.write("selftest PASS [strict]: the last part's unload check (before the reload: not counted)")
        self.write("plugins unloaded (1), loading them again")
        for step in self.script:
            if isinstance(step, str):
                self.write(step)
                continue
            kind, name = step
            self.write("selftest: %s %s" % (kind, name))
            done = os.path.join(self.mods, "shots", name.split()[0] + ".done")
            for _ in range(100):
                try:  # as the plugins do (DeleteFileW until it works): the run script may still hold it open
                    os.remove(done)
                    break
                except OSError:
                    time.sleep(0.05)

    def answer(self, line):
        if line == "view":  # asked at every part's start: kept out of got, which tests compare whole
            v = self.view if isinstance(self.view, str) else self.view.pop(0) if len(self.view) > 1 else self.view[0]
            return '{"ok":true,"lines":["%s"]}' % v
        self.got.append(line)
        if line == "reload":
            threading.Thread(target=self.play, daemon=True).start()
        elif line == "overlayshot":
            write_png(os.path.join(self.mods, "ViceOverlay.png"), 2, 2, b"\xff\x00\x00\xff" * 4)
        elif line == "GET_ENTITY_COORDS me false":
            return '{"ok":true,"lines":["$1 = (%.2f, %.2f, %.2f)"]}' % self.at
        elif line.startswith("SET_ENTITY_COORDS me "):
            if self.sticky:  # the stool holds the player through a move
                self.sticky -= 1
            else:
                self.at, self.driving = tuple(float(v) for v in line.split()[2:5]), False
        elif line == "CLEAR_PED_TASKS_IMMEDIATELY me false false" and not self.stubborn:
            self.seated = False
        elif line == "IS_PED_USING_ANY_SCENARIO me false":
            return '{"ok":true,"lines":["$4 = %s"]}' % ("true" if self.seated else "false")
        elif line == "IS_PED_IN_ANY_VEHICLE me false false false":
            return '{"ok":true,"lines":["$5 = %s"]}' % ("true" if self.driving else "false")
        elif line == "money":
            return '{"ok":true,"lines":["wallet $50, stash $0, checking %s, savings $0"]}' % self.checking
        elif line.startswith("TASK_LEAVE_ANY_VEHICLE me 0 ") and (line.endswith(" 16") or not self.stuck_in):
            self.driving = False  # a warp (16) always takes the player out
        elif line == "HAS_COLLISION_LOADED_AROUND_ENTITY me":
            return '{"ok":true,"lines":["$6 = true"]}'
        elif line.startswith("spawn vehicle "):
            return '{"ok":true,"lines":["$7 = entity 4242:1"]}'
        elif line == "SET_PED_INTO_VEHICLE me $7 -1":
            self.driving = True
        elif line == "GET_ENTITY_FORWARD_VECTOR me":
            return '{"ok":true,"lines":["$2 = (0.00, 1.00, 0.00)"]}'
        elif line.startswith("CREATE_CAMERA_WITH_PARAMS"):
            return '{"ok":true,"lines":["$3 = 77"]}'
        return '{"ok":true,"lines":["%s"]}' % line

    def serve(self):
        k = ctypes.windll.kernel32
        k.CreateNamedPipeW.restype = ctypes.c_void_p
        while not self.stop:
            h = k.CreateNamedPipeW(r"\\.\pipe" + "\\" + self.name, 3, 0, 1, 65536, 65536, 0, None)
            self.ready.set()
            if not h or h == ctypes.c_void_p(-1).value:
                return
            k.ConnectNamedPipe(ctypes.c_void_p(h), None)
            buf = b""
            chunk = ctypes.create_string_buffer(4096)
            n = ctypes.c_ulong()
            while k.ReadFile(ctypes.c_void_p(h), chunk, 4096, ctypes.byref(n), None) and n.value:
                buf += chunk.raw[:n.value]
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    reply = (self.answer(line.decode().strip()) + "\n").encode()
                    w = ctypes.c_ulong()
                    k.WriteFile(ctypes.c_void_p(h), reply, len(reply), ctypes.byref(w), None)
            k.DisconnectNamedPipe(ctypes.c_void_p(h))
            k.CloseHandle(ctypes.c_void_p(h))


def selftest():
    if os.name != "nt":
        print("live selftest: skipped (Windows named pipes)")
        return 0
    fails = []

    def expect(what, ok, detail=""):
        print("%s: %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        if not ok:
            fails.append(what)

    with tempfile.TemporaryDirectory() as tmp:
        # pausepic tells the pause menu by its list's panel: a picture with it, and a scene without it
        w, h = 64, 36
        panel = bytes([0x21, 0x21, 0x2E, 255]) * (w * h)
        scene = bytes([150, 120, 90, 255]) * (w * h)
        write_png(os.path.join(tmp, "panel.png"), w, h, panel)
        write_png(os.path.join(tmp, "scene.png"), w, h, scene)
        expect("pausepic: the pause list's panel is told open, a scene is not",
               pause_open(os.path.join(tmp, "panel.png")) and not pause_open(os.path.join(tmp, "scene.png")))
        mods = os.path.join(tmp, "mods")
        os.makedirs(os.path.join(mods, "shots"))
        specs = os.path.join(tmp, "specs")
        os.makedirs(specs)
        for shot, expect_ in (("box", "drawn"), ("dark", "empty"), ("cam-before", "drawn"), ("cam-after", "drawn")):
            with open(os.path.join(specs, shot + ".json"), "w") as f:
                json.dump({"kind": "overlay", "regions": [{"box": [0, 0, 1, 1], "expect": expect_}]}, f)
        name = "ViceHookLiveTest%d" % os.getpid()
        script = [
            "selftest: player ped found, checking in 15 s",
            "selftest: hold: in the world, no checks (another test plugin)",
            ("picture", "box overlay"),
            ("press", "menu F4"),
            ("pipeask", "coords GET_ENTITY_COORDS me false"),
            "selftest PASS [strict]: one",
            "selftest PASS [accepted: a reason]: two",
            "selftest: done (part): 2 PASS (1 accepted), 0 FAIL",
        ]
        game = FakeGame(mods, name, script)
        plugin_file = os.path.join(tmp, "MyTest.asi")
        with open(plugin_file, "wb") as f:
            f.write(b"new build")
        res = run_part(mods, "box", plugin="MyTest", asi=[plugin_file], out=os.path.join(tmp, "r1"), minutes=0.5,
                       pipe=name, specs=specs)
        expect("a part runs to its done line", res["verdict"] == "PASS", summary(res, "box"))
        expect("only the part's own checks count, and its picture's", res["passes"] == 3 and res["fails"] == 0,
               summary(res, "box"))
        expect("the pipe got reload, overlayshot, the key and the asked line",
               game.got == ["pad CONNECT", "reload", "overlayshot", "key F4", "GET_ENTITY_COORDS me false"], repr(game.got))
        expect("the overlay picture is in the results", os.path.exists(os.path.join(tmp, "r1", "shots", "box.png")))
        with open(os.path.join(mods, "shots", "coords.txt")) as f:
            expect("the pipe ask's answer is written for the part", "$1 = (100.00, -200.00, 10.00)" in f.read())
        expect("the plugin under test was copied in", open(os.path.join(mods, "MyTest.asi"), "rb").read() == b"new build")
        expect("the word file says hold afterwards", open(os.path.join(mods, "MyTest.selftest")).read() == "hold")

        # the part's own checks pass but its picture fails the spec (drawn where it should be empty): not a pass
        game.script = [("picture", "dark overlay"), "selftest PASS [strict]: dark",
                       "selftest: done (part): 1 PASS (0 accepted), 0 FAIL"]
        res = run_part(mods, "dark", plugin="MyTest", out=os.path.join(tmp, "r7"), minutes=0.5, pipe=name, specs=specs)
        expect("a picture that fails its spec fails the part", res["verdict"] == "FAIL" and res["fails"] == 1 and
               os.path.exists(os.path.join(tmp, "r7", "shotcheck.txt")), summary(res, "dark"))

        # a window or frame picture: a pad press first, as the game's idle camera may be hiding the HUD
        globals()["IDLE_WAIT"] = 0
        game.script = [("picture", "idle1 frame"), "selftest: done (part): 0 PASS, 0 FAIL"]
        game.got = []
        res = run_part(mods, "idle", plugin="MyTest", out=os.path.join(tmp, "r7b"), minutes=0.2, pipe=name, specs="")
        expect("picture: a pad press before a frame picture (the idle camera), none before an overlay one",
               game.got == ["pad CONNECT", "reload", "pad LB 100", "frameshot"], repr(game.got))

        # fixedpic: one camera for before and after, a pad press before each, the camera gone at the end
        FixedCamera.FIRST_WAIT = 0
        game.script = [("fixedpic", "cam-before overlay 0.1"), "selftest PASS [strict]: changed",
                       ("fixedpic", "cam-after overlay 0"), "selftest: done (part): 1 PASS (0 accepted), 0 FAIL"]
        game.got = []
        res = run_part(mods, "cam", plugin="MyTest", out=os.path.join(tmp, "r8"), minutes=0.5, pipe=name, specs=specs)
        want = ["pad CONNECT", "reload", "pad CONNECT", "GET_ENTITY_COORDS me false", "GET_ENTITY_FORWARD_VECTOR me",
                'CREATE_CAMERA_WITH_PARAMS "DEFAULT_SCRIPTED_CAMERA" 100.00 -203.00 18.20 0 0 0 50 true 2',
                "POINT_CAM_AT_COORD 77 100.00 -200.00 10.00", "RENDER_SCRIPT_CAMS true false 0 true false 0",
                "pad LB 100", "overlayshot", "pad LB 100", "overlayshot",
                "RENDER_SCRIPT_CAMS false false 0 true false 0", "DESTROY_CAM 77 false"]
        expect("fixedpic: one camera behind and above the player for both pictures, a pad press before each, taken away "
               "at the end", game.got == want, repr(game.got))
        expect("fixedpic: both pictures checked, the part passes", res["verdict"] == "PASS" and res["passes"] == 3,
               summary(res, "cam"))

        # pausemappic: a stand-in screen that follows the pad presses the pipe got (game, map, the index on tab 0 or 1,
        # in the column of tabs or in the tab's list, which is 3 pages of 10 rows and scrolls with DOWN)
        def screen_now(got, scrolled=False):
            st, tab, column, row = "game", 0, False, 0
            for l in got:
                b = l.split()[1] if l.startswith("pad ") else ""
                if st == "game" and b == "BACK":
                    st = "map"
                elif st == "map" and b == "RIGHT":
                    st, tab, column, row = "index", 0, False, 0
                elif st == "index" and b == "LEFT":
                    column = True
                elif st == "index" and b == "RIGHT" and column:
                    column = False
                elif st == "index" and b == "DOWN" and column:
                    tab, row = (tab + 1) % 2, 0
                elif st == "index" and b == "DOWN":
                    row = min(row + 1, 29)
                elif b == "B":
                    st = {"index": "map", "map": "game"}.get(st, st)
            return (st, tab, row // 10) if scrolled else (st, tab)

        def fake_shoot(pid, png):
            st, tab, page = screen_now(game.got, True)
            w, h = 64, 36
            px = bytearray()
            for y in range(h):
                for x in range(w):
                    c = (120, 120, 120)
                    if st in ("map", "index"):
                        c = (0x14, 0x1C, 0x34)
                        if y < 3 and st == "map":
                            c = (0x1C, 0x1C, 0x2C)
                        if st == "index" and x < 20:
                            c = (0x1C, 0x20, 0x2C) if not (y < 10 and x < 8 + 8 * tab) else (250, 250, 250)
                            if 12 + 4 * page <= y < 14 + 4 * page:
                                c = (250, 250, 250)
                    px += bytes(c) + b"\xff"
            write_png(png, w, h, bytes(px))
            return True
        was_shoot = window_picture
        globals()["PAD_SETTLE"], globals()["window_picture"] = 0.01, fake_shoot
        try:
            game.script = [("pausemappic", "pm"), "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
            game.got = []
            res = run_part(mods, "pm", plugin="MyTest", out=os.path.join(tmp, "r9"), minutes=0.5, pipe=name, specs="")
            pics = sorted(f for f in os.listdir(os.path.join(tmp, "r9", "shots")) if f.endswith(".png"))
            expect("pausemappic: the map and each tab of its index pictured, then back in the game, and the part told",
                   pics == ["pm-01.png", "pm-02.png", "pm-map.png"] and screen_now(game.got)[0] == "game" and
                   any(a.startswith("pausemappic pm -> map and 2 index tabs pictured, back in the game") for a in res["asks"]),
                   "%s; %s; %r" % (pics, res["asks"], game.got))
            game.script = [("legendpic", "lg"), "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
            game.got = []
            res = run_part(mods, "lg", plugin="MyTest", out=os.path.join(tmp, "r9b"), minutes=0.5, pipe=name, specs="")
            pics = sorted(f for f in os.listdir(os.path.join(tmp, "r9b", "shots")) if f.endswith(".png"))
            expect("legendpic: each tab's list pictured until the first comes round, then back in the game",
                   pics == ["lg-tab1.png", "lg-tab2.png"] and screen_now(game.got)[0] == "game" and
                   any(a.startswith("legendpic lg -> 2 index tabs pictured, back in the game") for a in res["asks"]),
                   "%s; %s" % (pics, res["asks"]))
            game.script = [("legendpic", "lg tab=2"), "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
            game.got = []
            res = run_part(mods, "lgt", plugin="MyTest", out=os.path.join(tmp, "r9c"), minutes=0.5, pipe=name, specs="")
            pics = sorted(f for f in os.listdir(os.path.join(tmp, "r9c", "shots")) if f.endswith(".png"))
            expect("legendpic tab=2: tab 2's list a page at a time until it stops changing, then back in the game",
                   pics == ["lg-tab2-p1.png", "lg-tab2-p2.png", "lg-tab2-p3.png"] and screen_now(game.got)[0] == "game" and
                   any(a.startswith("legendpic lg tab=2 -> tab 2: 3 pages pictured, back in the game") for a in res["asks"]),
                   "%s; %s" % (pics, res["asks"]))
            game.script = [("legendpic", "lw walk"), "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
            game.got = []
            res = run_part(mods, "lw", plugin="MyTest", out=os.path.join(tmp, "r9d"), minutes=0.5, pipe=name, specs="")
            pics = sorted(f for f in os.listdir(os.path.join(tmp, "r9d", "shots")) if f.endswith(".png"))
            shoulders = [l.split()[1] for l in game.got if l.split()[1:2] in (["LB"], ["RB"], ["LT"], ["RT"])]
            expect("legendpic walk: 5 pictures down each of 2 tabs, then LB, RB, LT, RT on the map, then back in the game",
                   pics == ["lw-walk-%02d.png" % i for i in range(1, 15)] and shoulders == ["LB", "RB", "LT", "RT"] and
                   screen_now(game.got)[0] == "game" and
                   any(a.startswith("legendpic lw walk -> 2 tabs walked, 14 pictures, back in the game") for a in res["asks"]),
                   "%s; %s; %s" % (pics, shoulders, res["asks"]))
            game.script = [("pausemappic", "stuck"), "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
            game.got = []
            globals()["window_picture"] = lambda pid, png: False  # no window to picture
            res = run_part(mods, "stuck", plugin="MyTest", out=os.path.join(tmp, "r10"), minutes=0.5, pipe=name, specs="")
            none = os.path.join(mods, "shots", "stuck.none")
            expect("pausemappic: no map, the reason in NAME.none for the part",
                   os.path.exists(none) and "didn't open" in open(none).read(), "; ".join(res["asks"]))
        finally:
            globals()["PAD_SETTLE"], globals()["window_picture"] = 1.0, was_shoot

        # fixtures: a player seated on a stool lets go and stands at the place; a car; a scenario that won't let go
        globals()["FIXTURE_WAIT"] = 0.0
        try:
            game.seated, game.got, game.sticky = True, [], 2
            game.script = [("fixture", "onfoot keys"), ("fixture", "car"), "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
            res = run_part(mods, "fx", plugin="MyTest", out=os.path.join(tmp, "r11"), minutes=0.5, pipe=name, specs="")
            first = [l for l in game.got if l.startswith(("CLEAR_PED_TASKS_IMMEDIATELY", "SET_ENTITY_COORDS"))]
            expect("fixture onfoot keys: let go of the stool first, then stood 1.5 m over the keys spot, checked",
                   first[:2] == ["CLEAR_PED_TASKS_IMMEDIATELY me false false", "SET_ENTITY_COORDS me -2328.35 -5819.51 2.74 false false false false -1.0"]
                   and any(a.startswith("fixture onfoot keys -> there on move 3; at -2328.") for a in res["asks"]),
                   "%r; %s" % (first, res["asks"]))
            expect("fixture car: a spawned car's driver seat, checked",
                   "SET_PED_INTO_VEHICLE me $7 -1" in game.got and any(a.startswith("fixture car -> at") for a in res["asks"]),
                   "; ".join(res["asks"]))
            game.script = [("fixture", "onfoot"), "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]  # out of that car
            game.got = []
            res = run_part(mods, "fx3", plugin="MyTest", out=os.path.join(tmp, "r13"), minutes=0.5, pipe=name, specs="")
            order = [l for l in game.got if l.startswith(("TASK_LEAVE_ANY_VEHICLE", "CLEAR_PED_TASKS_IMMEDIATELY"))]
            expect("fixture onfoot after car: out of the car the game's way first, before any clear-tasks",
                   not game.driving and order[:2] == ["TASK_LEAVE_ANY_VEHICLE me 0 0", "CLEAR_PED_TASKS_IMMEDIATELY me false false"]
                   and any("out of the vehicle" in a for a in res["asks"]), "%r; %s" % (order[:3], res["asks"]))
            game.driving, game.stuck_in, game.got = True, True, []
            res = run_part(mods, "fx4", plugin="MyTest", out=os.path.join(tmp, "r14"), minutes=0.5, pipe=name, specs="")
            expect("fixture onfoot from a car that won't let the player out: warped out (flag 16)", not game.driving and
                   "TASK_LEAVE_ANY_VEHICLE me 0 16" in game.got and any("(warped)" in a for a in res["asks"]),
                   "; ".join(res["asks"]))
            game.stuck_in = False
            ok1, said1 = fixture("checking", pipe=name)
            game.checking = "$2300"
            ok2, said2 = fixture("checking", pipe=name)
            expect("fixture checking: not open says which save to boot, open passes with the balance",
                   not ok1 and "-Backup" in said1 and ok2 and "checking $2300" in said2, "%s | %s" % (said1, said2))
            game.seated, game.stubborn, game.driving = True, True, False
            game.script = [("fixture", "onfoot"), ("fixture", "onfoot nowhere"), "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
            res = run_part(mods, "fx2", plugin="MyTest", out=os.path.join(tmp, "r12"), minutes=0.5, pipe=name, specs="")
            none = os.path.join(mods, "shots", "onfoot.none")
            expect("fixture onfoot: a scenario that won't let go, and a place that isn't one, go to NAME.none",
                   os.path.exists(none) and "neither a name" in open(none).read() and
                   any("still in a scenario" in a for a in res["asks"]), "; ".join(res["asks"]))
        finally:
            globals()["FIXTURE_WAIT"], game.stubborn, game.seated, game.at = 1.0, False, False, (100.0, -200.0, 10.0)

        game.script = ["selftest FAIL [strict]: three (it broke)", "selftest: done (part): 0 PASS, 1 FAIL"]
        game.got = []
        res = run_part(mods, "three", plugin="MyTest", out=os.path.join(tmp, "r2"), minutes=0.5, pipe=name)
        expect("a failing check fails the part", res["verdict"] == "FAIL" and res["fails"] == 1, summary(res, "three"))

        game.script = ["selftest PASS [strict]: four"]
        res = run_part(mods, "four", plugin="MyTest", out=os.path.join(tmp, "r3"), minutes=0.05, pipe=name)
        expect("a part with no done line is not a pass", res["verdict"] == "NO DONE LINE", summary(res, "four"))

        # crash: the game (a child process here) ends and leaves a report naming vh-crash.asi
        import subprocess as sp
        child = sp.Popen([sys.executable, "-c", "import time; time.sleep(1.5)"])
        game.script = ["selftest: crash: asking vh-crash.asi to crash the game"]

        def crash_later():
            time.sleep(1)
            with open(os.path.join(mods, "ViceHook-crash.txt"), "w") as f:
                f.write("ViceHook crash report\nfault in vh-crash.asi+0x1000\n")
        threading.Thread(target=crash_later, daemon=True).start()
        res = run_part(mods, "crash", plugin="MyTest", out=os.path.join(tmp, "r5"), minutes=0.5, pid=child.pid, pipe=name)
        expect("crash passes when the game ends and its report names vh-crash.asi",
               res["verdict"] == "PASS" and res["ended"] and res["passes"] == 1, summary(res, "crash"))
        # it ends with 259, the value of STILL_ACTIVE, as a crashed game can: still an end (Popen keeps its handle open)
        child2 = sp.Popen([sys.executable, "-c", "import sys; sys.exit(259)"])
        child2.wait()
        game.script = ["selftest PASS [strict]: five"]
        res = run_part(mods, "five", plugin="MyTest", out=os.path.join(tmp, "r6"), minutes=0.5, pid=child2.pid, pipe=name)
        expect("a game that ends before the done line says so", res["verdict"] == "GAME ENDED", summary(res, "five"))
        child.wait()

        game.view, game.got = "view: held: WindowsTerminal.exe covers the game (pads wait until it's in view)", []
        game.script = ["selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
        res = run_part(mods, "held", plugin="MyTest", out=os.path.join(tmp, "r11"), minutes=0.5, pipe=name)
        expect("covered at the start: said with what covers the game, and the part runs as usual",
               res["verdict"] == "PASS" and "WindowsTerminal.exe" in res["view"] and "reload" in game.got,
               summary(res, "held") + "; " + res["view"])
        game.view = "view: the game is in front (pads reach it)"
        game.script = ["focus: another program covers the game or it's minimized: pads wait until it's in view",
                       "selftest: done (part): 0 PASS (0 accepted), 0 FAIL"]
        game.got = []
        game.view = ["view: the game is in front (pads reach it)",
                     "view: held: Teams.exe covers the game (pads wait until it's in view)"]
        res = run_part(mods, "midway", plugin="MyTest", out=os.path.join(tmp, "r12"), minutes=0.5, pipe=name)
        expect("ViceHook's covered line is known in both wordings (0.26.0's and the one after)",
               all(COVERED.search(t) for t in ("focus: another program covers the game or it's minimized: pads wait until it's in view",
                                                "focus: another program covers the game or it's minimized: a player's own pad waits until "
                                                "the game is in view; pipe presses still pass")), "")
        expect("covered during a part: said with what covers the game, and the part still ends on its done line",
               res["verdict"] == "PASS" and any("during the part: view: held: Teams.exe" in a for a in res["asks"]),
               summary(res, "midway") + "; " + "; ".join(res["asks"]))
        game.view = "view: the game is in front (pads reach it)"
        game.script = ["pad press over: the layer read XInput slot 0 0 times and SDL buttons 0 times while it was down",
                       "selftest FAIL [strict]: the pause menu opened", "selftest: done (part): 0 PASS (0 accepted), 1 FAIL"]
        res = run_part(mods, "unread", plugin="MyTest", out=os.path.join(tmp, "r13"), minutes=0.5, pipe=name)
        expect("a failed part names pad presses the game never read as the likely cause",
               res["verdict"] == "FAIL" and "likely: 1 pad press the game never read" in summary(res, "unread"),
               summary(res, "unread"))
        res = run_part(mods, "x", plugin="MyTest", out=os.path.join(tmp, "r4"), minutes=0.05, pipe=name + "none")
        expect("no game on the pipe says so", res["verdict"] == "RELOAD FAILED", "; ".join(res["asks"]))
        game.stop = True
        pipe_send("", timeout=1, name=name)  # lets the server's loop see stop
    print("live selftest: %s" % ("PASS" if not fails else "FAIL: " + ", ".join(fails)))
    return 1 if fails else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pipe")
    p.add_argument("line", nargs="+")
    r = sub.add_parser("run")
    r.add_argument("mods")
    r.add_argument("part")
    r.add_argument("--plugin", default="ViceHookTest")
    r.add_argument("--asi", nargs="*", default=[])
    r.add_argument("--out")
    r.add_argument("--minutes", type=float, default=10)
    r.add_argument("--pid", type=int, default=0)
    r.add_argument("--specs", default=SPECS)
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "selftest":
        return selftest()
    if a.cmd == "pipe":
        print(pipe_send(" ".join(a.line)))
        return 0
    res = run_part(a.mods, a.part, a.plugin, a.asi, a.out, a.minutes, a.pid, specs=a.specs)
    for line in res["lines"]:
        m = re.search(r"(?:selftest|live|shot) (PASS|FAIL).*|selftest: done.*", line)
        if m and (CHECK.search(line) or "done" in m.group(0)):
            print(m.group(0))
    print(summary(res, a.part))
    return 0 if res["verdict"] == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
