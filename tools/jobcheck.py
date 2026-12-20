#!/usr/bin/env python3
"""Checks a job file for the second PC before it is queued: the setup faults that cost whole runs.

    python tools/jobcheck.py JOB.json [--home \\\\SECOND-PC\\GTA6] [--repo DIR]
    python tools/jobcheck.py selftest

Prints one line per finding, "ERROR: ..." (the run would test nothing, or the wrong thing) or "WARN: ..." (it may
still run), then "jobcheck: OK", "jobcheck: OK with N warnings" or "jobcheck: N errors". Exits 1 when there is an
error. --home is the second PC's GTA6 share, where the job's E:\\GTA6\\... paths are looked up; --repo is the local clone
the job's commit is checked in (this script's own clone by default, or a sibling vicerpf clone for a vicerpf job).

What it checks, each from a run lost on 2026-12-18:
- the fields the second PC reads: from, repo (vicehook or vicerpf), commit, run, layers, boots
- the job's name is new: no results\\NAME\\ and no NAME.done, .failed or .cancelled on the second PC. A started job's file is
  never removed or renamed (w12-b11022f was removed while it ran); to stop one, drop NAME.cancel beside it
- the commit is in the clone and pushed, as the second PC builds it from GitHub
- each part word (live.ps1 -Part, rt.ps1 and the C2 kit's -Word) is a part of the plugin at that commit, so a typo or
  a part another branch has doesn't run some other part or none
- the commit has the run script's tools: live.py with --specs (from 4ab0eea), or live.ps1 runs the share's copy
  instead (w5-6aad6c1 stopped with "unrecognized arguments: --specs" before that fallback)
- live.ps1: a run whose -HookIni differs from its start's boots again before the part; a run with none keeps the
  start's lines only with live.ps1 from 2026-12-18 17:00 on (w13b-5ed6eb1 lost its [vicerpf] lines that way)
- a part that needs vicerpf (atlas) gets ViceHook.ini [vicerpf] exe= and game=, and those paths are on the second PC
  (w13-5ed6eb1 had none: "vicerpf.exe not found")
- every E:\\GTA6\\... path the job names is on the second PC (its own build output aside), and no path is on this PC (H:)
- a -Loose folder holds one folder per mod: loose\\<mod>\\stream\\..., never loose\\stream\\... (w12-3ff6abb: the loader
  skipped loose\\stream\\vh_w12.ztd, so "pictureDictionaryLoad(vh_w12) -1")
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

HOME = os.environ.get("JOBCHECK_HOME", "")  # the second PC's GTA6 share, e.g. \\SECOND-PC\GTA6
FIELDS = ("from", "repo", "commit", "run", "layers", "boots")
TAKES_ARG = {"others", "settle"}  # parts whose next word is theirs: a key to press, seconds to wait
SPECS_COMMIT = "4ab0eea"  # live.py: --specs, pictures checked before the verdict
NEEDS_VICERPF = {"atlas": "gameAtlas copies the game's font files out with vicerpf"}
LOOSE_KINDS = ("common", "platform", "audio", "g", "stream")  # what goes inside loose\<mod>\ (vicerpf mod pack --loose)
GAME_PATH = re.compile(r"[A-Za-z]:\\GTA6(?=[\\'\"|\s]|$)(?:\\[^'\"|\s]+)*")  # GTA6 itself, not GTA6-PS5
PLUGIN_FILE = {"ViceHookTest": "tests/vhtest.cpp", "ViceMenu": "menu/menu.cpp"}


def run_lines(job):
    return job["run"] if isinstance(job.get("run"), list) else [job.get("run", "")]


def arg(line, name):
    """The value of -NAME in a PowerShell line, quoted or not."""
    m = re.search(r"-%s\s+(?:'([^']*)'|\"([^\"]*)\"|(\S+))" % name, line, re.I)
    return next((g for g in m.groups() if g is not None), "") if m else None


def git(repo, *args):
    p = subprocess.run(["git", "-C", repo] + list(args), capture_output=True, text=True)
    return p.returncode, p.stdout


def check(job_path, home=HOME, repo=None, git=git):
    """The findings for one job file: a list of "ERROR: ..." and "WARN: ..." lines."""
    out = []
    err = lambda s: out.append("ERROR: " + s)  # noqa: E731
    warn = lambda s: out.append("WARN: " + s)  # noqa: E731
    try:
        job = json.load(open(job_path, encoding="utf-8-sig"))
    except (OSError, ValueError) as e:
        return ["ERROR: not a job file (%s)" % e]
    name = os.path.splitext(os.path.basename(job_path))[0]
    missing = [f for f in FIELDS if f not in job]
    if missing:
        err("missing " + ", ".join(missing) + " (the second PC reads from, repo, commit, run, layers, boots)")
    kind = job.get("repo")
    if kind not in ("vicehook", "vicerpf"):
        err("repo is %r: vicehook or vicerpf" % kind)
    lines = run_lines(job)
    text = "\n".join(lines + [str(f) for f in job.get("files", [])])

    # the name, on the second PC
    reachable = bool(home) and os.path.isdir(os.path.join(home, "runner"))
    if not reachable:
        warn("the second PC's share %s: its paths and the job's name aren't checked" %
             ("%s isn't reachable" % home if home else "isn't given (--home or JOBCHECK_HOME)"))
    if reachable:
        jobs, results = os.path.join(home, "runner", "jobs"), os.path.join(home, "runner", "results")
        used = [m for m in (".done", ".failed", ".cancelled") if os.path.exists(os.path.join(jobs, name + m))]
        if os.path.isdir(os.path.join(results, name)) or used:
            err("the name %s is taken (%s): a started job's file is never removed or renamed. To stop one, drop "
                "%s.cancel beside it; to run again, use a new name" % (name, ", ".join(used) or "results\\" + name, name))

    # the commit, and what it holds
    commit, src = str(job.get("commit", "")), None
    if repo is None:
        here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        repo = here if kind != "vicerpf" else os.path.join(os.path.dirname(here), "vicerpf")
    if commit and git(repo, "rev-parse", "--verify", "--quiet", commit + "^{commit}")[0] == 0:
        src = commit
        if not git(repo, "branch", "-r", "--contains", commit)[1].strip():
            err("commit %s isn't on GitHub (no remote branch has it): the second PC fetches it from there" % commit)
    elif commit:
        warn("commit %s isn't in %s (git fetch?): its parts and tools aren't checked" % (commit, repo))

    live = [ln for ln in lines if re.search(r"live\.ps1'?\s+run\b", ln, re.I)]
    if src and kind == "vicehook":
        for ln in lines:
            words = arg(ln, "Part") if re.search(r"live\.ps1", ln, re.I) else arg(ln, "Word")
            if not words:
                continue
            plugin = arg(ln, "Plugin") or ("ViceHookTest" if re.search(r"live\.ps1|run\.ps1|-NoMenu", ln, re.I) else "ViceMenu")
            code = git(repo, "show", "%s:%s" % (src, PLUGIN_FILE.get(plugin, PLUGIN_FILE["ViceHookTest"])))[1]
            ws = re.split(r"[,\s]+", words.strip())
            for i, w in enumerate(ws):
                if i and ws[i - 1] in TAKES_ARG:
                    continue  # "others KEY", "settle N": the word after is the part's own, not a part
                if w and w not in ("default", "hold") and '"%s"' % w not in code:
                    err("part %r isn't in %s's %s at %s: the plugin would run another part or none"
                        % (w, plugin, PLUGIN_FILE.get(plugin, "?"), src))
        if live and git(repo, "merge-base", "--is-ancestor", SPECS_COMMIT, src)[0] != 0:
            warn("%s is older than %s, so its tools\\live.py has no --specs: live.ps1 runs the share's layers\\live.py "
                 "instead (from 2026-12-18 20:00 on); an older live.ps1 stops before the part" % (src, SPECS_COMMIT))

    # live.ps1's ViceHook.ini lines, start against run
    starts = [arg(ln, "HookIni") for ln in lines if re.search(r"live\.ps1'?\s+start\b", ln, re.I)]
    have = starts[-1] if starts else None
    for ln in live:
        want = arg(ln, "HookIni")
        if want is not None and want != (have or ""):
            warn("a run's -HookIni (%s) differs from its start's (%s): the game boots again first" % (want, have or "none"))
        elif want is None and have:
            warn("the run has no -HookIni after a start with one: live.ps1 keeps the start's lines from 2026-12-18 "
                 "17:00 on; an older one boots again without them (w13b-5ed6eb1)")
    for ln in lines:
        words = (arg(ln, "Part") or arg(ln, "Word") or "").split(",")
        for w in words:
            if w.strip() in NEEDS_VICERPF:
                ini = " ".join(x for x in [arg(l2, "HookIni") or "" for l2 in lines] if x)
                if not re.search(r"\[vicerpf\].*\bexe=", ini, re.I) or not re.search(r"\bgame=", ini, re.I):
                    err("part %s needs ViceHook.ini [vicerpf] exe= and game= (-HookIni '[vicerpf]|exe=...|game=...'): %s"
                        % (w.strip(), NEEDS_VICERPF[w.strip()]))

    # paths
    for p in sorted(set(GAME_PATH.findall(text))):
        if p[0].upper() != "E":
            err("%s is a path on this PC: the second PC's files are under E:\\GTA6" % p)
            continue
        rel = p[len("E:\\GTA6"):].lstrip("\\")
        if rel.lower().startswith(("src\\%s\\build" % kind, "src\\%s\\target" % kind, "layers\\results",
                                   "runner\\results\\" + name.lower())):
            continue  # the job's own build output and results, made by the job
        if reachable and not os.path.exists(os.path.join(home, rel)):
            err("%s isn't on the second PC" % p)

    # -Loose: one folder per mod
    for ln in lines:
        loose = arg(ln, "Loose")
        if not loose or not reachable:
            continue
        where = os.path.join(home, loose[len("E:\\GTA6"):].lstrip("\\")) if loose.upper().startswith("E:\\GTA6") else loose
        if os.path.isdir(where):
            for e in sorted(os.listdir(where)):
                if e.lower() in LOOSE_KINDS or os.path.isfile(os.path.join(where, e)):
                    err("-Loose %s has %s at its top: it goes to mods\\loose\\, and the loader reads "
                        "mods\\loose\\<mod>\\%s, so put it in a folder named for the mod" % (loose, e, e))
    return out


# ---- selftest: today's job files, each against a the second PC share and a clone made here
def selftest():
    fails = []

    def expect(what, ok, detail=""):
        print("%s: %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        if not ok:
            fails.append(what)

    # a stand-in clone: commit "new" holds parts sprite, atlas, lua, luau and live.py --specs; "old" lacks them
    code = {"new": 'kParts = {{"sprite", a}, {"atlas", b}, {"lua", c}, {"luau", d}, {"pipe", e}};',
            "old": 'kParts = {{"sprite", a}, {"lua", c}, {"pipe", e}};'}
    pushed = {"new", "old"}

    def fake_git(repo, *a):
        if a[0] == "rev-parse":
            c = a[-1].split("^")[0]
            return (0, c) if c in code or c == "local" else (1, "")
        if a[0] == "branch":
            return 0, "origin/x" if a[-1] in pushed else ""
        if a[0] == "show":
            c, f = a[1].split(":")
            return 0, code.get(c, "") if f == "tests/vhtest.cpp" else ""
        if a[0] == "merge-base":
            return (0 if a[-1] == "new" else 1), ""
        return 1, ""
    code["local"] = code["new"]

    with tempfile.TemporaryDirectory() as tmp:
        home = os.path.join(tmp, "GTA6")
        for d in (r"runner\jobs", r"runner\results\w12-b11022f", r"layers", r"src\vicehook", r"src\vicerpf\target\release",
                  r"GTA6.Xbox.v1.0.2.1", r"research-scratch\c2-stream\loader", r"research-scratch\w12\loose\stream",
                  r"research-scratch\w12ok\loose\w12\stream"):
            os.makedirs(os.path.join(home, d))
        for f in (r"layers\live.ps1", r"layers\rt.ps1", r"src\vicerpf\target\release\vicerpf.exe", r"research-scratch\c2-stream\run.ps1",
                  r"research-scratch\c2-stream\loader\vicerpf_mods-5478185.dll",
                  r"research-scratch\w12\loose\stream\vh_w12.ztd", r"research-scratch\w12ok\loose\w12\stream\vh_w12.ztd"):
            open(os.path.join(home, f), "w").close()
        open(os.path.join(home, r"runner\jobs\w12-b11022f.failed"), "w").close()

        def job(name, commit, run, **more):
            p = os.path.join(tmp, name + ".json")
            json.dump(dict({"from": "tester", "repo": "vicehook", "commit": commit, "run": run, "layers": "larp",
                            "boots": 1}, **more), open(p, "w"))
            return check(p, home, "repo", fake_git)

        def has(found, text):
            return any(text in f for f in found)
        live = r"& 'E:\GTA6\layers\live.ps1' "
        start = live + r"start -Bin 'E:\GTA6\src\vicehook\build\Release' -Repo 'E:\GTA6\src\vicehook' -Session pc2-runner"
        ini = r" -HookIni '[vicerpf]|exe=E:\GTA6\src\vicerpf\target\release\vicerpf.exe|game=E:\GTA6\GTA6.Xbox.v1.0.2.1'"
        c2 = (r"& 'E:\GTA6\research-scratch\c2-stream\run.ps1' -Layer larp -Vicerpf "
              r"'E:\GTA6\src\vicerpf\target\release\vicerpf.exe' -PadMs 500 -Loader "
              r"'E:\GTA6\research-scratch\c2-stream\loader\vicerpf_mods-5478185.dll' -Vh 'E:\GTA6\src\vicehook\build\Release' "
              r"-Name w12a -Loose '%s' -Word sprite")

        f = job("good-new", "new", [start + ini, live + "wait", live + "run -Part atlas -Session pc2-runner" + ini])
        expect("a good job has no findings", f == [], "; ".join(f))
        f = job("w13-5ed6eb1", "new", [start, live + "wait", live + "run -Part atlas -Session pc2-runner"])
        expect("w13-5ed6eb1: a part that needs vicerpf with no [vicerpf] lines", has(f, "ERROR: part atlas needs"), "; ".join(f))
        f = job("w13b-5ed6eb1", "new", [start + ini, live + "wait", live + "run -Part atlas -Minutes 10 -Session pc2-runner"])
        expect("w13b-5ed6eb1: -HookIni on start but not on run", has(f, "WARN: the run has no -HookIni"), "; ".join(f))
        f = job("w5-6aad6c1", "old", [start, live + "wait", live + "run -Part sprite -Session pc2-runner"])
        expect("w5-6aad6c1: a branch without live.py --specs", has(f, "older than 4ab0eea"), "; ".join(f))
        f = job("noluau", "old", [r"& 'E:\GTA6\layers\rt.ps1' -Layer larp -NoMenu -Word luau -Minutes 30"])
        expect("a part word the build doesn't have", has(f, "ERROR: part 'luau' isn't in ViceHookTest"), "; ".join(f))
        f = job("others-f5", "old", [r"& 'E:\GTA6\layers\rt.ps1' -Layer larp -NoMenu -Word 'others F5' -Minutes 30"])
        expect("others KEY: the key after others isn't read as a part", not has(f, "part 'F5'"), "; ".join(f))
        f = job("w12-3ff6abb", "new", [c2 % r"E:\GTA6\research-scratch\w12\loose"])
        expect("w12-3ff6abb: a loose file not under a mod folder", has(f, "has stream at its top"), "; ".join(f))
        f = job("w12-7686a99", "new", [c2 % r"E:\GTA6\research-scratch\w12ok\loose"])
        expect("w12-7686a99: loose\\w12\\stream is right", f == [], "; ".join(f))
        f = job("w12-b11022f", "new", [c2 % r"E:\GTA6\research-scratch\w12ok\loose"])
        expect("w12-b11022f: a name already used (its file was removed mid-run)", has(f, "ERROR: the name w12-b11022f is taken"), "; ".join(f))
        f = job("paths", "new", [start + r" -Extra 'E:\GTA6\research-scratch\nothere'", r"copy 'H:\GTA6\layers\x'"])
        g = job("own", "new", [start + r" -Out 'E:\GTA6\runner\results\own' -Ps5 'G:\GTA6-PS5\extracted (2)'"])
        expect("the job's own results folder and a GTA6-PS5 folder aren't faults (v30-9b238e7)", g == [], "; ".join(g))
        expect("a path that isn't on the second PC, and one on this PC", has(f, "nothere isn't on the second PC") and has(f, "a path on this PC"), "; ".join(f))
        f = job("local", "notpushed", [start])
        expect("a commit the clone doesn't have is a warning", has(f, "WARN: commit notpushed isn't in"), "; ".join(f))
        pushed.discard("new")
        f = job("unpushed", "new", [start])
        expect("a commit that isn't on GitHub", has(f, "isn't on GitHub"), "; ".join(f))
        p = os.path.join(tmp, "short.json")
        json.dump({"from": "x", "repo": "vicehook"}, open(p, "w"))
        expect("missing fields", has(check(p, home, "repo", fake_git), "missing commit, run, layers, boots"))
    print("jobcheck selftest: %s" % ("PASS" if not fails else "FAIL: " + ", ".join(fails)))
    return 1 if fails else 0


def main():
    if sys.argv[1:] == ["selftest"]:
        return selftest()
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("job")
    ap.add_argument("--home", default=HOME)
    ap.add_argument("--repo")
    a = ap.parse_args()
    found = check(a.job, a.home, a.repo)
    for f in found:
        print(f)
    errors = sum(f.startswith("ERROR") for f in found)
    warns = len(found) - errors
    print("jobcheck: " + ("%d error%s" % (errors, "" if errors == 1 else "s") if errors else
                          "OK" + (" with %d warning%s" % (warns, "" if warns == 1 else "s") if warns else "")))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
