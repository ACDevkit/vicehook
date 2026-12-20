# Writes vscode/natives.json, the natives the VS Code extension completes inside vh.native("..."), from sdk/inc/natives.h:
# each one's "NAMESPACE::NAME", what it returns, its parameters and how far its name was checked.
#   python tools/vscodenatives.py          write it
#   python tools/vscodenatives.py check    exit 1 when the file in the repo isn't what it would write
import json
import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parent.parent
LINE = re.compile(r"static inline (\w+) (\w+)\(([^)]*)\) \{.*?invoke<\w+>\(0x([0-9A-F]+)ull")


def natives():
    out, ns, status = [], None, None
    for line in (root / "sdk/inc/natives.h").read_text(encoding="utf-8").splitlines():
        c = re.match(r"\s*// (\S.*)$", line)
        if c:
            status = c.group(1)
            continue
        m = re.match(r"namespace (\w+) \{", line)
        if m:
            ns = m.group(1)
            continue
        m = LINE.search(line)
        if not m:
            status = None
            continue
        ret, name, params, nid = m.groups()
        out.append({"n": f"{ns}::{name}", "r": ret, "p": params.strip(), "id": "0x" + nid, "s": status or ""})
        status = None
    return out


text = json.dumps(natives(), separators=(",", ":")) + "\n"
path = root / "vscode/natives.json"
if sys.argv[1:] == ["check"]:
    if not path.exists() or path.read_text(encoding="utf-8") != text:
        print("vscode/natives.json is not current: run python tools/vscodenatives.py")
        sys.exit(1)
    print("vscode/natives.json is current")
else:
    path.write_text(text, encoding="utf-8")
    print(f"vscode/natives.json: {text.count(chr(123))} natives")
