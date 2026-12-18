#!/usr/bin/env python3
"""Checks a plugin in a game that is already running, through ViceHook's control pipe. No reboot between checks.

    python tools/live.py pipe LINE
    python tools/live.py run MODS PART [--plugin ViceHookTest] [--asi FILE ...] [--out DIR] [--minutes 10] [--pid PID]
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

and then writes MODS/shots/NAME.done. Afterwards the word file says "hold" again, so a later reload runs nothing. It
prints the PASS and FAIL lines and one summary line, and exits 0 only when the part said done with no FAIL.

`pipe` sends one console line and prints the JSON answer, {"ok":true,"lines":[...]}.

`selftest` runs `run` against a stand-in for the game (a pipe server and a log written by this script).
"""
import argparse
import ctypes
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
CHECK = re.compile(r"selftest (PASS|FAIL)\b")
DONE = re.compile(r"selftest: done")
HOLD = re.compile(r"selftest: hold: in the world")
RELOADED = re.compile(r"plugins unloaded|Plugins reloaded")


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


# ---- window pictures (PrintWindow; never a screen capture)
def write_png(path, w, h, rows):
    """rows: bytes of h rows, each w RGBA pixels."""
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + rows[y * w * 4:(y + 1) * w * 4] for y in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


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
        px = bytearray(buf.raw)
        px[0::4], px[2::4] = px[2::4], px[0::4]  # BGRA to RGBA
        px[3::4] = b"\xff" * (w * ht)
        write_png(path, w, ht, bytes(px))
        samples = [px[((y * ht // 27) * w + x * w // 48) * 4:][:3] for y in range(27) for x in range(48)]
        if sum(1 for s in samples if sum(s) < 20) / len(samples) < 0.9:
            break
        time.sleep(0.5)
    return True


# ---- run a part
def run_part(mods, part, plugin="ViceHookTest", asi=(), out=None, minutes=10.0, pid=0, pipe=PIPE, say=print):
    """Reloads the plugins with PART in the plugin's word file and answers its asks. Returns a dict: verdict (PASS,
    FAIL, NO DONE LINE or RELOAD FAILED), passes, fails, lines, asks, seconds, out."""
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
    with open(word, "w") as f:
        f.write(part)
    try:
        ans = pipe_send("reload", name=pipe)
        if '"ok":true' not in ans:
            res["verdict"] = "RELOAD FAILED"
            res["asks"].append("reload -> " + ans)
            return res
        loaded = done = False
        log = open(os.path.join(out, "log.txt"), "w", encoding="utf-8")
        while not done and time.time() - t0 < minutes * 60:
            time.sleep(0.1)
            for line in tail.lines():
                log.write(line + "\n")
                if RELOADED.search(line):
                    loaded = True
                if not loaded:  # the last part's unload handler check comes before the reload
                    continue
                if "selftest" in line:
                    res["lines"].append(line)
                m = ASK_PICTURE.search(line)
                if m:
                    name, kind = m.groups()
                    png = os.path.join(shots, name + ".png")
                    if kind == "window":
                        ok = window_picture(pid or game_pid(), png)
                        res["asks"].append("picture %s window -> %s" % (name, "taken" if ok else "no window"))
                    else:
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
                        res["asks"].append("picture %s %s -> %s" % (name, kind, a))
                    if os.path.exists(png):  # only a picture that came is answered: the check then fails by itself
                        open(os.path.join(asks_dir, name + ".done"), "w").close()
                    else:
                        open(os.path.join(shots, name + ".missing"), "w").close()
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
        res["passes"] = sum(1 for l in res["lines"] if CHECK.search(l) and "PASS" in CHECK.search(l).group(0))
        res["fails"] = sum(1 for l in res["lines"] if CHECK.search(l) and "FAIL" in CHECK.search(l).group(0))
        res["verdict"] = "NO DONE LINE" if not done else "FAIL" if res["fails"] else "PASS"
        return res
    finally:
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
    return "live: %s part %s: %d PASS, %d FAIL, %d asks answered; %.1f s from reload to done; results %s" % (
        res["verdict"], part, res["passes"], res["fails"], len(res["asks"]), res["seconds"], res["out"])


# ---- the stand-in for the game, for selftest
class FakeGame:
    """A pipe server and a ViceHook.log. On "reload" it plays SCRIPT: log lines, and "ask" steps that wait for the
    answer (the .done file, and for pictures the shot command first). Records every pipe line it got."""
    GENERIC_READ_WRITE = 3

    def __init__(self, mods, name, script):
        self.mods, self.name, self.script, self.got = mods, name, script, []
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
                if os.path.exists(done):
                    os.remove(done)
                    break
                time.sleep(0.05)

    def answer(self, line):
        self.got.append(line)
        if line == "reload":
            threading.Thread(target=self.play, daemon=True).start()
        elif line == "overlayshot":
            write_png(os.path.join(self.mods, "ViceOverlay.png"), 2, 2, b"\xff\x00\x00\xff" * 4)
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
        mods = os.path.join(tmp, "mods")
        os.makedirs(os.path.join(mods, "shots"))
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
                       pipe=name)
        expect("a part runs to its done line", res["verdict"] == "PASS", summary(res, "box"))
        expect("only the part's own checks count", res["passes"] == 2 and res["fails"] == 0)
        expect("the pipe got reload, overlayshot, the key and the asked line",
               game.got == ["reload", "overlayshot", "key F4", "GET_ENTITY_COORDS me false"], repr(game.got))
        expect("the overlay picture is in the results", os.path.exists(os.path.join(tmp, "r1", "shots", "box.png")))
        with open(os.path.join(mods, "shots", "coords.txt")) as f:
            expect("the pipe ask's answer is written for the part", "GET_ENTITY_COORDS" in f.read())
        expect("the plugin under test was copied in", open(os.path.join(mods, "MyTest.asi"), "rb").read() == b"new build")
        expect("the word file says hold afterwards", open(os.path.join(mods, "MyTest.selftest")).read() == "hold")

        game.script = ["selftest FAIL [strict]: three (it broke)", "selftest: done (part): 0 PASS, 1 FAIL"]
        game.got = []
        res = run_part(mods, "three", plugin="MyTest", out=os.path.join(tmp, "r2"), minutes=0.5, pipe=name)
        expect("a failing check fails the part", res["verdict"] == "FAIL" and res["fails"] == 1, summary(res, "three"))

        game.script = ["selftest PASS [strict]: four"]
        res = run_part(mods, "four", plugin="MyTest", out=os.path.join(tmp, "r3"), minutes=0.05, pipe=name)
        expect("a part with no done line is not a pass", res["verdict"] == "NO DONE LINE", summary(res, "four"))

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
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "selftest":
        return selftest()
    if a.cmd == "pipe":
        print(pipe_send(" ".join(a.line)))
        return 0
    res = run_part(a.mods, a.part, a.plugin, a.asi, a.out, a.minutes, a.pid)
    for line in res["lines"]:
        m = re.search(r"selftest (PASS|FAIL).*|selftest: done.*", line)
        if m and (CHECK.search(line) or "done" in m.group(0)):
            print(m.group(0))
    print(summary(res, a.part))
    return 0 if res["verdict"] == "PASS" else 1


if __name__ == "__main__":
    sys.exit(main())
