#!/usr/bin/env python3
"""An index of in-game test runs on a PC, and a report of checks that passed and failed on the same commit.

    python tools/results.py index RESULTS [RESULTS ...] --pc NAME --out results.json [--jobs JOBS]
    python tools/results.py list INDEX [INDEX ...] [--day 2026-12-19]
    python tools/results.py flaky INDEX [INDEX ...]
    python tools/results.py selftest

index reads every run folder in each RESULTS folder (a live.ps1 run with result.json and lines.txt, or an rt.ps1 run
with ViceHook.log) and every job folder (a second PC's runner\\results\\NAME with summary.txt, and the run folders
inside it), and writes one JSON line per run to --out: pc, run, job, commit, verdict, counts, parts, time, and each
check's PASS or FAIL. A job folder with no run in it (its build failed) is one line too. --jobs is the second PC's
runner\\jobs folder, where a job's commit is read. Folders already in --out and not changed since are not read again.

list prints the runs (of one day with --day), oldest first. flaky names each check seen to pass in one run and fail
in another on the same commit, with the runs, across every index given (both PCs' at once).
"""
import argparse
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from runsummary import LINE, OLD, SHOT, name_of  # noqa: E402

STAMP = re.compile(r"(\d{4})(\d\d)(\d\d)-(\d\d)(\d\d)(\d\d)")
DONE = re.compile(r"ViceHook (\d[\w.]*)(?: dev ([0-9a-f]{7,}))?")
HASHED = re.compile(r"\S+\.(?:dll|asi) [0-9A-F]{16}")
LAYER = re.compile(r"\blayer (\w[\w-]*)")


def read_text(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def checks_of(folder):
    """{check: "PASS"|"FAIL"} from the run's self-test lines and its pictures, and its last done line."""
    text = read_text(os.path.join(folder, "lines.txt")) or read_text(os.path.join(folder, "ViceHook.log"))
    out = {}
    for line in text.splitlines():
        m = LINE.search(line)
        ok, what = (m.group(1), name_of(m.group(3))) if m else (None, None)
        if not m:
            m = OLD.search(line)
            if not m:
                continue
            ok, what = m.group(1), name_of(m.group(2))
        if out.get(what) != "FAIL":
            out[what] = ok
    for line in read_text(os.path.join(folder, "shotcheck.txt")).splitlines():
        m = SHOT.match(line.strip())
        if m:
            what = f"picture {m.group(2)}: {m.group(4).split(' (')[0]}"
            if out.get(what) != "FAIL":
                out[what] = m.group(1)
    done = [l.split("] ", 1)[-1] for l in text.splitlines() if "selftest: done" in l]
    return out, done[-1] if done else ""


def when(name, folder):
    m = STAMP.search(name)
    if m:
        y, mo, d, h, mi, s = m.groups()
        return f"{y}-{mo}-{d}T{h}:{mi}:{s}"
    import datetime
    return datetime.datetime.fromtimestamp(os.path.getmtime(folder)).strftime("%Y-%m-%dT%H:%M:%S")


def run_line(pc, folder, job=None, commit=None):
    name = os.path.basename(os.path.normpath(folder))
    checks, done = checks_of(folder)
    res = {}
    try:
        res = json.loads(read_text(os.path.join(folder, "result.json")) or "{}")
    except ValueError:
        pass
    m = DONE.search(done)
    layer = LAYER.search(done)
    build = "; ".join(HASHED.findall(read_text(os.path.join(folder, "build.txt"))))  # live.ps1: "ViceHook.dll 4ECC...; ..."
    fails = sum(v == "FAIL" for v in checks.values())
    verdict = res.get("verdict") or ("FAIL" if fails else "PASS" if done else "NO RESULT")
    part = res.get("part") or (name.rsplit("-", 1)[-1] if name.startswith("live-") else "")
    return {"pc": pc, "run": name, "job": job, "commit": commit or (m.group(2) if m else None),
            "version": m.group(1) if m else None, "layer": layer.group(1) if layer else None, "build": build or None,
            "verdict": verdict,
            "counts": {"pass": len(checks) - fails, "fail": fails}, "parts": [part] if part else [],
            "time": when(name, folder), "seconds": res.get("seconds"), "checks": checks}


def job_commit(jobs, name):
    try:
        return json.loads(read_text(os.path.join(jobs, name + ".json")) or "{}").get("commit") if jobs else None
    except ValueError:
        return None


RUN_FILES = {"result.json", "lines.txt", "ViceHook.log"}


def index(roots, pc, out, jobs=None):
    """The index's lines, reusing those of folders not changed since --out was written. A share is slow (tens of ms a
    file), so a folder whose time is unchanged is not listed again, and the file is written every 20 new lines: a run
    that is stopped keeps what it read."""
    old, old_jobs = {}, {}
    for line in read_text(out).splitlines():
        try:
            e = json.loads(line)
            old[(e["path"], e["mtime"])] = e
            if e.get("jobpath"):
                old_jobs.setdefault((e["jobpath"], e["jobmtime"]), []).append(e)
        except (ValueError, KeyError):
            pass
    lines, fresh = [], [0]

    def save():
        final, names = [], set()
        for e in reversed(lines):  # a run folder listed before its job folder came up is kept once, as the job's copy
            if e["run"] is None or e["run"] not in names:
                final.append(e)
                names.add(e["run"])
        final.sort(key=lambda e: e["time"])
        with open(out + ".part", "w", encoding="utf-8") as f:
            for e in final:
                f.write(json.dumps(e, ensure_ascii=False) + "\n")
        os.replace(out + ".part", out)
        return final

    def add(e):
        lines.append(e)
        fresh[0] += 1
        if fresh[0] % 20 == 0:
            save()

    for root in roots:
        for ent in sorted(os.scandir(root), key=lambda d: d.name):
            if not ent.is_dir() or ent.name.startswith("live-boot-"):
                continue
            folder, mt = ent.path, ent.stat().st_mtime
            if (folder, mt) in old:
                lines.append(old[(folder, mt)])
                continue
            if (folder, mt) in old_jobs:
                lines.extend(old_jobs[(folder, mt)])
                continue
            names = set(os.listdir(folder))
            if names & RUN_FILES:
                add(dict(run_line(pc, folder), path=folder, mtime=mt))
                continue
            if "summary.txt" not in names:
                continue
            commit = job_commit(jobs, ent.name)
            job = {"jobpath": folder, "jobmtime": mt}
            inner = [d for d in sorted(os.scandir(folder), key=lambda d: d.name)
                     if d.is_dir() and not d.name.startswith("live-boot-") and set(os.listdir(d.path)) & RUN_FILES]
            for d in inner:
                add(dict(run_line(pc, d.path, ent.name, commit), path=d.path, mtime=d.stat().st_mtime, **job))
            if not inner:
                summary = os.path.join(folder, "summary.txt")
                head = read_text(summary).splitlines() or [""]
                verdict = head[0].split(":", 1)[0]
                add(dict({"pc": pc, "run": None, "job": ent.name, "commit": commit, "version": None,
                          "verdict": verdict if verdict in ("PASS", "FAIL", "NO RESULT") else "NO RESULT",
                          "counts": {}, "parts": [], "time": when(ent.name, summary), "seconds": None, "checks": {},
                          "note": head[0][:200]}, path=folder, mtime=mt, **job))
    return save()


def load(paths):
    out = []
    for p in paths:
        out += [json.loads(l) for l in read_text(p).splitlines() if l.strip()]
    return sorted(out, key=lambda e: e["time"])


def flaky(entries):
    """[(commit, check, [(pc, run, PASS|FAIL)])] for checks seen both ways on one build: the same commit and, where
    the run says them, the same ViceHook.dll and plugin hashes (a local build of uncommitted code has the commit's
    name) and the same layer (a check may hold on one layer and not another)."""
    by = {}
    for e in entries:
        if not e.get("commit"):
            continue
        key = " ".join(filter(None, (e["commit"][:7], e.get("layer"), e.get("build"))))
        for check, v in e.get("checks", {}).items():
            by.setdefault((key, check), []).append((e["pc"], e["run"], v))
    return [(c, k, seen) for (c, k), seen in sorted(by.items()) if {v for *_, v in seen} == {"PASS", "FAIL"}]


def show(e):
    c = e.get("counts") or {}
    counts = f"{c.get('pass', 0)}/{c.get('fail', 0)}" if c else "-"
    return (f"{e['time']}  {e['pc']:<8} {e['verdict']:<9} {counts:>6}  {(e['commit'] or '-')[:7]:<7}  "
            f"{e['job'] or '-':<22} {e['run'] or e.get('note', '')}")


def selftest():
    import tempfile
    ok_all = True

    def check(ok, what):
        nonlocal ok_all
        ok_all &= ok
        print(("pass " if ok else "FAIL ") + what)

    with tempfile.TemporaryDirectory() as d:
        res, jobs = os.path.join(d, "results"), os.path.join(d, "jobs")
        os.makedirs(jobs)
        live = os.path.join(res, "live-20261219-010203-pipe")
        os.makedirs(live)
        open(os.path.join(live, "lines.txt"), "w").write(
            "[t] selftest PASS [strict]: K1: the pipe answers (x)\n"
            "[t] selftest: done (part): 1 PASS (0 accepted), 0 FAIL; ViceHook 0.20.0 dev b6b2535; game build 1\n")
        json.dump({"verdict": "PASS", "part": "pipe", "seconds": 1.5}, open(os.path.join(live, "result.json"), "w"))
        open(os.path.join(live, "build.txt"), "w").write("ViceHook.dll 4ECC528501282326; ViceHookTest.asi A47FFA4B18643786; part pipe; by x")
        other = os.path.join(res, "live-20261219-010500-pipe")  # the same commit, uncommitted plugin code: not flaky with it
        os.makedirs(other)
        open(os.path.join(other, "lines.txt"), "w").write("[t] selftest FAIL [strict]: K1: the pipe answers (x)\n"
                                                          "[t] selftest: done (part): 0 PASS; ViceHook 0.20.0 dev b6b2535\n")
        open(os.path.join(other, "build.txt"), "w").write("ViceHook.dll 4ECC528501282326; ViceHookTest.asi DB3B5D889044BD13; part pipe; by x")
        os.makedirs(os.path.join(res, "live-boot-20261219-010100"))
        rt = os.path.join(res, "t1-b6b2535-larp-20261219-020000-run1")
        os.makedirs(rt)
        open(os.path.join(rt, "ViceHook.log"), "w").write(
            "[t] selftest FAIL [strict]: K1: the pipe answers (no answer)\n[t] selftest PASS: old style (y)\n"
            "[t] selftest: done: 1 PASS, 1 FAIL; ViceHook 0.20.0 dev b6b2535\n")
        open(os.path.join(rt, "shotcheck.txt"), "w").write("shot PASS hud: the box (40% drawn)\n")
        home = os.path.join(d, "home")
        job = os.path.join(home, "f5a-b6b2535")
        inner = os.path.join(job, "live-20261219-030000-pipe")
        os.makedirs(inner)
        open(os.path.join(job, "summary.txt"), "w").write("PASS: part pipe 1 strict PASS 0 FAIL\n")
        open(os.path.join(inner, "lines.txt"), "w").write("[t] selftest PASS [strict]: K1: the pipe answers (x)\n")
        broke = os.path.join(home, "b9-1234567")
        os.makedirs(broke)
        open(os.path.join(broke, "summary.txt"), "w").write("NO RESULT: the build failed (build.log)\n")
        json.dump({"commit": "1234567abcdef", "run": "x"}, open(os.path.join(jobs, "b9-1234567.json"), "w"))
        json.dump({"commit": "b6b2535ffff"}, open(os.path.join(jobs, "f5a-b6b2535.json"), "w"))
        here = index([res], "main", os.path.join(d, "main.json"))
        there = {e["job"]: e for e in index([home], "second", os.path.join(d, "second.json"), jobs)}
        check([e["run"] for e in here] == ["live-20261219-010203-pipe", "live-20261219-010500-pipe",
                                           "t1-b6b2535-larp-20261219-020000-run1"],
              "a results folder: its live and rt.ps1 runs, oldest first, boots left out")
        a, b = here[0], here[2]
        check(a["verdict"] == "PASS" and a["parts"] == ["pipe"] and a["commit"] == "b6b2535" and a["seconds"] == 1.5
              and a["build"] == "ViceHook.dll 4ECC528501282326; ViceHookTest.asi A47FFA4B18643786",
              "a live run: verdict, part and seconds from result.json, the commit from the done line, hashes from build.txt")
        check(b["verdict"] == "FAIL" and b["counts"] == {"pass": 2, "fail": 1} and b["checks"]["old style"] == "PASS"
              and b["checks"]["picture hud: the box"] == "PASS", "an rt.ps1 run: its log's checks, old-style and pictures")
        f5, b9 = there.get("f5a-b6b2535", {}), there.get("b9-1234567", {})
        check(len(there) == 2 and f5.get("run") == "live-20261219-030000-pipe" and f5.get("commit") == "b6b2535ffff"
              and b9.get("verdict") == "NO RESULT" and b9.get("run", 1) is None and b9.get("commit") == "1234567abcdef",
              "a job folder: its run named with the job and the job file's commit; a job with no run is a line")
        bad = flaky(load([os.path.join(d, "main.json"), os.path.join(d, "second.json")]))
        check(len(bad) == 1 and bad[0][1] == "K1: the pipe answers" and len(bad[0][2]) == 2,
              "flaky: a check that passed and failed on one build, across both PCs' indexes; not across plugin hashes")
        mt = os.path.getmtime(live)
        cached = index([res], "main", os.path.join(d, "main.json"))
        check(cached[0]["mtime"] == mt and len(cached) == 3, "a second index keeps the lines of unchanged folders")
    return 0 if ok_all else 1


def main():
    if sys.argv[1:] == ["selftest"]:
        return selftest()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", choices=["index", "list", "flaky"])
    ap.add_argument("paths", nargs="+")
    ap.add_argument("--pc", default="")
    ap.add_argument("--out", default="")
    ap.add_argument("--jobs", default="")
    ap.add_argument("--day", default="")
    a = ap.parse_args()
    if a.what == "index":
        if not a.pc or not a.out:
            ap.error("index needs --pc and --out")
        e = index(a.paths, a.pc, a.out, a.jobs or None)
        print(f"{len(e)} runs in {a.out}")
        return 0
    entries = [e for e in load(a.paths) if e["time"].startswith(a.day)]
    if a.what == "list":
        for e in entries:
            print(show(e))
        print(f"{len(entries)} runs; " + ", ".join(f"{v} {sum(e['verdict'] == v for e in entries)}"
                                                   for v in ("PASS", "FAIL", "NO RESULT")))
        return 0
    bad = flaky(entries)
    for commit, check, seen in bad:
        print(f"{commit}  {check}")
        for pc, run, v in seen:
            print(f"    {v:<4} {pc}: {run}")
    print(f"flaky: {len(bad)} checks seen both ways on one commit")
    return 0


if __name__ == "__main__":
    sys.exit(main())
