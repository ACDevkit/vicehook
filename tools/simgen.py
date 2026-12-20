# Writes sdk/sim/stubs.inc and sdk/sim/names.inc for the plugin simulator (sdk/sim), from sdk/abi/exports.txt and
# sdk/abi/natives.txt: a stub for every export the simulator doesn't run itself, so any plugin loads in it, and each
# native's name by its id, for its transcript.
#   python tools/simgen.py          write them
#   python tools/simgen.py check    exit 1 when the files in the repo aren't what it would write
import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parent.parent
sim = root / "sdk/sim"
# What sdk/sim/vhsim.cpp does itself
HAND = {"scriptRegister", "scriptUnregister", "scriptRegisterAdditionalThread", "scriptWait", "nativeInit", "nativePush64",
        "nativeCall", "keyboardHandlerRegister", "keyboardHandlerUnregister", "unloadHandlerRegister", "showNotification",
        "logLine", "menuPageAdd", "menuItemAdd", "menuItemSet", "getHookVersion", "drawText", "drawRect"}


def stubs():
    out = ["// Made by tools/simgen.py from sdk/abi/exports.txt: do not edit. Every export the simulator doesn't run itself:",
           "// it does nothing and gives 0, FALSE or null, and the transcript says it was called.", ""]
    for line in (root / "sdk/abi/exports.txt").read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        name, _, decl = line.split("  ", 2)
        if name in HAND:
            continue
        ret = decl[: decl.index(name + "(")].strip()
        body = "{ simCalled(\"%s\"); }" % name if ret == "void" else "{ simCalled(\"%s\"); return {}; }" % name
        out.append(f"VH_API {decl.strip()} {body}")
    return "\n".join(out) + "\n"


def names():
    out = ["// Made by tools/simgen.py from sdk/abi/natives.txt: do not edit. Each native's name by its id.",
           "static const SimName kNativeNames[] = {"]
    for line in (root / "sdk/abi/natives.txt").read_text(encoding="utf-8").splitlines():
        m = re.match(r"^(\S+::\S+)\s+0x([0-9A-F]{16})$", line.strip())
        if m:
            out.append('    {0x%sull, "%s"},' % (m.group(2), m.group(1)))
    out.append("};")
    return "\n".join(out) + "\n"


files = {sim / "stubs.inc": stubs(), sim / "names.inc": names()}
if sys.argv[1:] == ["check"]:
    stale = [p.name for p, t in files.items() if not p.exists() or p.read_text(encoding="utf-8") != t]
    if stale:
        sys.exit("sdk/sim/" + ", ".join(stale) + " not current: run python tools/simgen.py")
    print("sdk/sim/stubs.inc and names.inc are current")
else:
    for p, t in files.items():
        p.write_text(t, encoding="utf-8")
    print(f"sdk/sim: {files[sim / 'stubs.inc'].count('VH_API')} stubs, {files[sim / 'names.inc'].count('ull,')} native names")
