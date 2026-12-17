#!/usr/bin/env python3
"""Writes the native table for another game build: the names of an older table, by id, at the new build's handlers.

    python tools/restamp.py OLD.json IDS.tsv BUILD VERSION OUT.json
    python tools/restamp.py selftest

OLD.json is a table such as data/natives-1794606036.json. IDS.tsv is what `selftest.exe --report <exe> OLD.json IDS.tsv`
wrote: each native the new exe has, "id<TAB>handler offset". BUILD is the new exe's build stamp, VERSION its version
("1.0.3.0"). For the same build as OLD.json the table comes out as it was. A native of OLD.json the new exe doesn't have keeps its entry with "rva": null (a name is never removed:
tools/gen_natives.py). A new id is added as "_0x<id>", unnamed, with no parameters known. tools/newbuild.ps1 runs it.
"""
import json
import sys


def restamp(old, ids, build, version):
    seen = {}
    for line in ids.splitlines():
        if line.strip():
            i, rva = line.split("\t")
            seen[int(i, 16)] = int(rva, 16)
    natives, moved, gone = {}, 0, 0
    for name, v in old["natives"].items():
        i = int(v["id"], 16)
        rva = seen.pop(i, None)
        if rva is None:
            gone += 1
        elif rva != int(v["rva"] or "0", 16):
            moved += 1
        if rva is None and old["build"]["pe_timestamp"] == build:
            natives[name] = v  # the same build: the scan binds some natives the table has by hand; keep them
        else:
            natives[name] = dict(v, rva=None if rva is None else f"0x{rva:X}")
    for i, rva in sorted(seen.items()):
        natives[f"_0x{i:016X}"] = {"rva": f"0x{rva:X}", "id": f"0x{i:016X}", "args": 0, "ret": None, "params": [],
                                   "namespace": "_UNNAMED", "confidence": "unnamed"}
    build_info = dict(old["build"], version=version, pe_timestamp=build)
    about = old["_about"]
    if old["build"]["pe_timestamp"] != build:
        about += f" Re-stamped by tools/restamp.py from build {old['build']['pe_timestamp']}: names by id, rva from this build."
    return {"_about": about, "build": build_info, "natives": dict(sorted(natives.items()))}, moved, gone, len(seen)


def selftest():
    old = {"_about": "t", "build": {"exe": "g.exe", "version": "1.0.2.1", "pe_timestamp": 1},
           "natives": {"A": {"rva": "0x10", "id": "0x1", "params": []}, "B": {"rva": "0x20", "id": "0x2", "params": []}}}
    same, moved, gone, new = restamp(old, "0x0000000000000001\t0x10\n0x0000000000000002\t0x20\n", 1, "1.0.2.1")
    ok1 = same == old and (moved, gone, new) == (0, 0, 0)
    t, moved, gone, new = restamp(old, "0x0000000000000001\t0x30\n0x0000000000000003\t0x40\n", 2, "1.0.3.0")
    ok2 = (t["natives"]["A"]["rva"] == "0x30" and t["natives"]["B"]["rva"] is None and
           t["natives"]["_0x0000000000000003"]["rva"] == "0x40" and t["build"]["pe_timestamp"] == 2 and
           (moved, gone, new) == (1, 1, 1))
    print(("pass" if ok1 else "FAIL") + " the same build gives the same table")
    print(("pass" if ok2 else "FAIL") + " a new build: moved, gone (kept, rva null) and new (unnamed) natives")
    return 0 if ok1 and ok2 else 1


def main():
    if sys.argv[1:] == ["selftest"]:
        return selftest()
    old_path, ids_path, build, version, out = sys.argv[1:6]
    old = json.load(open(old_path, encoding="utf-8"))
    t, moved, gone, new = restamp(old, open(ids_path, encoding="utf-8").read(), int(build), version)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("{\n")
        f.write(f'  "_about": {json.dumps(t["_about"], ensure_ascii=False)},\n')
        f.write(f'  "build": {json.dumps(t["build"])},\n')
        f.write('  "natives": {\n')
        items = list(t["natives"].items())
        for k, (name, v) in enumerate(items):
            f.write(f"    {json.dumps(name)}: {json.dumps(v, ensure_ascii=False)}{',' if k < len(items) - 1 else ''}\n")
        f.write("  }\n}\n")
    kept = "kept as they were" if old["build"]["pe_timestamp"] == int(build) else "kept, rva null"
    print(f"{out}: {len(t['natives'])} natives, {moved} moved, {gone} not found by the scan ({kept}), {new} new")
    return 0


if __name__ == "__main__":
    sys.exit(main())
