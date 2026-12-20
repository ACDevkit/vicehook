#!/usr/bin/env python3
"""A status page for the test PCs: each one's queue, the running job and its step, the last ten results, game.lock
and free memory. A local HTML file that reloads itself, written again every few seconds from the shared folders.

    python tools/status.py --here GTA6 [--home \\\\SECOND-PC\\GTA6] --out status.html [--every 15]
    python tools/status.py selftest

GTA6 is this PC's folder with layers\\ (game.lock, results\\); the second PC's share also has runner\\jobs and
runner\\results, and runner\\status.txt when it writes its free memory there. With --every 0 the page is written once.
Open the file in a browser; it reloads itself as often.
"""
import argparse
import datetime
import html
import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from results import run_line  # noqa: E402

MARKERS = (".done", ".failed", ".cancelled")


def read(path, default=""):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return default


def mtime(path):
    try:
        return os.path.getmtime(path)
    except OSError:
        return 0


def free_memory_here():
    import ctypes

    class Status(ctypes.Structure):
        _fields_ = [("len", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [
            (n, ctypes.c_ulonglong) for n in ("total", "avail", "pagetotal", "pageavail", "vtotal", "vavail", "ext")]
    s = Status()
    s.len = ctypes.sizeof(s)
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s)):
        return "unknown"
    return "free commit %.0f GB, free RAM %.0f GB" % (s.pageavail / 2**30, s.avail / 2**30)


def aged(status, now=None):
    """The second PC's status line with how old it is: it writes the line between steps, so during a long game step
    it is old, and past 30 minutes it is marked stale."""
    m = re.match(r"(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d)\s+(.*)", status)
    if not m:
        return status or "not published"
    age = ((now or datetime.datetime.now()) - datetime.datetime.fromisoformat(m.group(1))).total_seconds() / 60
    return "%s (%d min old%s)" % (m.group(2), max(age, 0), ", stale" if age > 30 else "")


def step_of(folder):
    """A started job's step: the command running now and its last console line, or that it is building."""
    timing = read(os.path.join(folder, "timing.txt")).splitlines()
    started = [int(m.group(1)) for m in (re.match(r"cmd(\d+) start", l) for l in timing) if m]
    started += [int(m.group(1)) for m in (re.match(r"cmd(\d+)\.console\.txt$", f) for f in os.listdir(folder)) if m]
    if not started:
        return "building" if os.path.exists(os.path.join(folder, "build.log")) else "starting"
    n = max(started)
    if any(l.startswith("cmd%d exit" % n) for l in timing):
        return "between steps (after step %d)" % n
    cmds = read(os.path.join(folder, "commands.txt")).splitlines()
    cmd = cmds[n - 1] if n <= len(cmds) else "step %d" % n
    cmd = re.sub(r"^& '[^']*\\([^'\\]+)' ", r"\1 ", cmd)  # & 'E:\...\live.ps1' run -> live.ps1 run
    last = [l for l in read(os.path.join(folder, "cmd%d.console.txt" % n)).splitlines() if l.strip()][-1:]
    return "step %d of %d: %s%s" % (n, len(cmds), cmd[:120], " | " + last[0][:160] if last else "")


def second_pc(home):
    """(queue, running, last ten) of a PC that takes job files."""
    jobs, results = os.path.join(home, "runner", "jobs"), os.path.join(home, "runner", "results")
    names = os.listdir(jobs) if os.path.isdir(jobs) else []
    files = set(names)
    queue, running, ended = [], [], []
    for n in names:
        job, ext = os.path.splitext(n)
        if ext in MARKERS:  # the job file renamed when it ended
            ended.append((mtime(os.path.join(jobs, n)), job, ext[1:]))
            continue
        if ext != ".json" or any(job + m in files for m in MARKERS):
            continue
        if os.path.isdir(os.path.join(results, job)):
            running.append((job, step_of(os.path.join(results, job))))
        else:
            queue.append((mtime(os.path.join(jobs, n)), job))
    # A renamed job file keeps the time it was queued: of the 20 queued last, the 10 whose summary came last
    ended = sorted(ended, reverse=True)[:20]
    ended = [(mtime(os.path.join(results, job, "summary.txt")) or t, job, mark) for t, job, mark in ended]
    last = []
    for t, job, mark in sorted(ended, reverse=True)[:10]:
        line = read(os.path.join(results, job, "summary.txt")).split("\n", 1)[0]
        last.append((t, job, line.split(":", 1)[0] if ":" in line else mark.upper(), line[:200]))
    return [j for _, j in sorted(queue)], running, last


def this_pc(gta):
    """(running, last ten) of a PC whose runs are live.ps1 and rt.ps1 folders: the lock's holder, the newest runs."""
    res = os.path.join(gta, "layers", "results")
    runs = sorted(((mtime(os.path.join(res, n)), n) for n in os.listdir(res) if not n.startswith("live-boot-")),
                  reverse=True) if os.path.isdir(res) else []
    last = []
    for t, n in runs:
        e = run_line("", os.path.join(res, n))
        if e["verdict"] == "NO RESULT" and not e["checks"] and not os.path.exists(os.path.join(res, n, "result.json")):
            continue  # not a test run (a boot's logs, a picture folder)
        c = e["counts"]
        last.append((t, n, e["verdict"], "%d PASS, %d FAIL%s" % (c["pass"], c["fail"],
                                                                  ", " + e["commit"] if e["commit"] else "")))
        if len(last) == 10:
            break
    return last


def page(here, home, every):
    def esc(s):
        return html.escape(str(s))

    def when(t):
        return datetime.datetime.fromtimestamp(t).strftime("%m-%d %H:%M") if t else ""

    def table(rows):
        return "<table>" + "".join(
            "<tr><td>%s</td><td>%s</td><td class=%s>%s</td><td>%s</td></tr>" % (
                when(t), esc(n), esc(v.split()[0].lower()), esc(v), esc(d)) for t, n, v, d in rows) + "</table>"
    out = ["<!DOCTYPE html><html><head><meta charset=utf-8>",
           "<meta http-equiv=refresh content=%d>" % max(every, 5) if every else "",
           "<title>Test PCs</title><style>body{font:14px system-ui;margin:20px}td{padding:2px 10px 2px 0;"
           "vertical-align:top}.pass{color:#080}.fail,.no{color:#c00}.cancelled{color:#888}h2{margin-top:24px}"
           "</style></head><body>",
           "<p>Written %s</p>" % datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")]
    lock = read(os.path.join(here, "layers", "game.lock")).strip()
    out += ["<h2>This PC</h2>", "<p>game.lock: %s<br>memory: %s</p>" % (esc(lock or "free"), esc(free_memory_here())),
            "<h3>Last ten runs</h3>", table(this_pc(here))]
    if home:
        queue, running, last = second_pc(home)
        lock = read(os.path.join(home, "layers", "game.lock")).strip()
        status = aged(read(os.path.join(home, "runner", "status.txt")).strip().split("\n")[0])
        out += ["<h2>Second PC</h2>",
                "<p>game.lock: %s<br>memory: %s</p>" % (esc(lock or "free"), esc(status)),
                "<h3>Running</h3>",
                "<p>%s</p>" % ("<br>".join("%s: %s" % (esc(j), esc(s)) for j, s in running) or "nothing"),
                "<h3>Queue (%d)</h3>" % len(queue), "<p>%s</p>" % (esc(", ".join(queue)) or "empty"),
                "<h3>Last ten jobs</h3>", table(last)]
    return "\n".join(out + ["</body></html>"])


def write(path, text):
    with open(path + ".part", "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(path + ".part", path)


def selftest():
    import tempfile
    ok_all = True

    def check(ok, what, detail=""):
        nonlocal ok_all
        ok_all &= bool(ok)
        print(("pass " if ok else "FAIL ") + what + (" (%s)" % detail if detail and not ok else ""))

    with tempfile.TemporaryDirectory() as d:
        here, home = os.path.join(d, "here"), os.path.join(d, "home")
        jobs, results = os.path.join(home, "runner", "jobs"), os.path.join(home, "runner", "results")
        for p in (os.path.join(here, "layers", "results"), jobs, results, os.path.join(home, "layers")):
            os.makedirs(p)
        run = os.path.join(here, "layers", "results", "live-20261219-070000-pipe")
        os.makedirs(run)
        open(os.path.join(run, "lines.txt"), "w").write("[t] selftest PASS [strict]: K1 (x)\n"
                                                        "[t] selftest: done (part): 1 PASS; ViceHook 0.20.0 dev b6b2535\n")
        json.dump({"verdict": "PASS"}, open(os.path.join(run, "result.json"), "w"))
        os.makedirs(os.path.join(here, "layers", "results", "live-boot-20261219-065900"))
        open(os.path.join(here, "layers", "game.lock"), "w").write("vh-test (live.ps1) since 07:00")
        for i in range(12):  # twelve ended jobs, the newest last
            n = "j%02d" % i
            os.makedirs(os.path.join(results, n))
            open(os.path.join(results, n, "summary.txt"), "w").write(("PASS" if i % 3 else "FAIL") + ": part x\n")
            open(os.path.join(jobs, n + (".done" if i % 3 else ".failed")), "w").close()
            os.utime(os.path.join(jobs, n + (".done" if i % 3 else ".failed")), (1000 + i, 1000 + i))
        open(os.path.join(jobs, "run1.json"), "w").write("{}")
        r1 = os.path.join(results, "run1")
        os.makedirs(r1)
        open(os.path.join(r1, "commands.txt"), "w").write("& 'E:\\GTA6\\layers\\live.ps1' stop\n"
                                                          "& 'E:\\GTA6\\layers\\live.ps1' run -Part pipe\n")
        open(os.path.join(r1, "cmd1.console.txt"), "w").write("stopped\n")  # timing.txt comes at the end
        open(os.path.join(r1, "cmd2.console.txt"), "w").write("live: waiting\npart pipe: checking in 1 s\n")
        for n in ("q2", "q1"):
            open(os.path.join(jobs, n + ".json"), "w").write("{}")
        os.utime(os.path.join(jobs, "q1.json"), (500, 500))
        queue, running, last = second_pc(home)
        check(queue == ["q1", "q2"], "the queue: job files not started, oldest first", repr(queue))
        check(running == [("run1", "step 2 of 2: live.ps1 run -Part pipe | part pipe: checking in 1 s")],
              "the running job's step: its command and its last console line", repr(running))
        check([j for _, j, _, _ in last] == ["j%02d" % i for i in range(11, 1, -1)] and last[1][2] == "PASS"
              and last[2][2] == "FAIL", "the last ten jobs, newest first, with their verdicts", repr(last[:3]))
        mine = this_pc(here)
        check(len(mine) == 1 and mine[0][1] == "live-20261219-070000-pipe" and mine[0][2] == "PASS" and
              "b6b2535" in mine[0][3], "this PC's runs, boots left out", repr(mine))
        text = page(here, home, 15)
        check("vh-test (live.ps1)" in text and "memory: not published" in text and "refresh content=15" in text
              and "Queue (2)" in text, "the page: both PCs, the lock, the memory, the queue, reloading itself")
        t = (datetime.datetime.now() - datetime.timedelta(minutes=5)).strftime("%Y-%m-%dT%H:%M:%S")
        open(os.path.join(home, "runner", "status.txt"), "w").write(t + " free commit 52 GB, free RAM 18 GB\n")
        check("free commit 52 GB, free RAM 18 GB (5 min old)" in page(here, home, 15),
              "the second PC's memory from its status.txt, with its age")
        now = datetime.datetime(2026, 12, 19, 8, 15)
        check(aged("2026-12-19T07:30:24 free commit 77 GB", now) == "free commit 77 GB (44 min old, stale)",
              "a status line over 30 minutes old is marked stale")
    return 0 if ok_all else 1


def main():
    if sys.argv[1:] == ["selftest"]:
        return selftest()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--here", required=True)
    ap.add_argument("--home", default="")
    ap.add_argument("--out", required=True)
    ap.add_argument("--every", type=float, default=15)
    a = ap.parse_args()
    while True:
        write(a.out, page(a.here, a.home, int(a.every)))
        if not a.every:
            return 0
        time.sleep(a.every)


if __name__ == "__main__":
    sys.exit(main())
