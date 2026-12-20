#!/usr/bin/env python3
"""Compares the self-test's pictures against what each step should show (T1 in the roadmap: a screen check, not by eye).

    python tools/shotcheck.py SHOTS [SPECS]
    python tools/shotcheck.py selftest

SHOTS holds the run's pictures, <name>.png: ViceHook's overlay (`overlayshot`, transparent where nothing is drawn) or
the game window (PrintWindow). SPECS (default tests/shots) holds <name>.json for each, a list of regions:

    {"kind": "overlay", "regions": [
        {"name": "the HUD box", "box": [0.02, 0.62, 0.24, 0.07], "expect": "drawn"},
        {"name": "nothing at the top", "box": [0, 0, 1, 0.1], "expect": "empty"},
        {"name": "orange picture", "box": [0.22, 0.627, 0.03, 0.05], "expect": "colour", "colour": "#FF8020", "tol": 40,
         "min": 0.3},
        {"name": "the page changed", "box": [0, 0, 1, 1], "expect": "differs", "from": "menu-before", "min": 0.01}]}

box is x, y, width, height in 0..1 of the picture. drawn: in an overlay picture, at least min (0.02) of the pixels
are not transparent; in a window picture, the region is not one flat colour. empty: an overlay region with no more
than max (0.005) of its pixels drawn. colour: at least min (0.2) of the pixels within tol (30) of the colour on each
channel; with max instead, no more than max of them (the colour is not there). differs: at least min (0.01) of the pixels differ by more than tol (30) from the same region of shot FROM; with max
instead, no more than max of them (the two look the same). smoother: the region's roughness (the mean change in
brightness from each pixel to the next across and down) is at most max (0.6) times the same region's in shot FROM: a
blur; with min instead, at least min times FROM's (as sharp as it was).
A region with "accepted": "why" checks less than what a player sees (a window picture only shows the game drew a
scene, say): its line says "[accepted: why]" and tools/runsummary.py counts it apart from the strict ones.
A numbered picture, NAME-03, uses NAME.json when it has no spec of its own. A picture with no spec fails: every step
that shows something is compared. NAME.none (the run script took no picture on purpose, its reason inside, e.g. a
window picture under larp) reports each region of NAME's spec as "[accepted: not taken: REASON]". NAME.missing (asked
for, never came) fails. Prints one line per region,
"shot PASS name: region (numbers)" or "shot FAIL ...", and exits with the number of failures.
"""
import json
import os
import struct
import sys
import zlib


def read_png(path):
    """(width, height, rows of (r, g, b, a) tuples) of an 8-bit RGB or RGBA PNG, not interlaced."""
    b = open(path, "rb").read()
    if b[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: not a PNG")
    pos, idat, w = 8, b"", 0
    while pos < len(b):
        n, kind = struct.unpack(">I4s", b[pos:pos + 8])
        data = b[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, inter = struct.unpack(">IIBBBBB", data)
            if depth != 8 or ctype not in (2, 6) or inter:
                raise ValueError(f"{path}: only 8-bit RGB or RGBA, not interlaced")
            bpp = 4 if ctype == 6 else 3
        elif kind == b"IDAT":
            idat += data
        pos += 12 + n
    raw, stride, rows, prev = zlib.decompress(idat), w * bpp, [], bytearray(w * bpp)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            c = prev[i - bpp] if i >= bpp else 0
            up = prev[i]
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + up) & 255
            elif f == 3:
                line[i] = (line[i] + (a + up) // 2) & 255
            elif f == 4:
                p = a + up - c
                pa, pb, pc = abs(p - a), abs(p - up), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else up if pb <= pc else c)) & 255
        rows.append([tuple(line[x * bpp:x * bpp + bpp]) + ((255,) if bpp == 3 else ()) for x in range(w)])
        prev = line
    return w, h, rows


def write_png(path, w, h, pixel):
    """A test picture: pixel(x, y) gives (r, g, b, a)."""
    raw = b"".join(b"\0" + bytes(c for x in range(w) for c in pixel(x, y)) for y in range(h))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def region(img, box):
    w, h, rows = img
    x0, y0 = int(box[0] * w), int(box[1] * h)
    x1, y1 = max(x0 + 1, int((box[0] + box[2]) * w)), max(y0 + 1, int((box[1] + box[3]) * h))
    return [rows[y][x] for y in range(y0, min(y1, h)) for x in range(x0, min(x1, w))]


def roughness(img, box):
    """The mean change in brightness (0..255) from each pixel to the one right of it and the one under it, in BOX."""
    w, h, rows = img
    x0, y0 = int(box[0] * w), int(box[1] * h)
    x1, y1 = min(w, max(x0 + 2, int((box[0] + box[2]) * w))), min(h, max(y0 + 2, int((box[1] + box[3]) * h)))
    lum = [[(p[0] * 299 + p[1] * 587 + p[2] * 114) / 1000 for p in rows[y][x0:x1]] for y in range(y0, y1)]
    total = n = 0
    for j in range(len(lum) - 1):
        for i in range(len(lum[j]) - 1):
            total += abs(lum[j][i + 1] - lum[j][i]) + abs(lum[j + 1][i] - lum[j][i])
            n += 2
    return total / max(n, 1)


def check(name, spec, shots):
    img = read_png(os.path.join(shots, name + ".png"))
    overlay = spec.get("kind", "overlay") == "overlay"
    out = []
    for r in spec["regions"]:
        px, e, what = region(img, r["box"]), r["expect"], r.get("name", r["expect"])
        if r.get("accepted"):
            what = f"[accepted: {r['accepted']}] {what}"
        if e in ("drawn", "empty") and overlay:
            share = sum(1 for p in px if p[3] > 8) / len(px)
            ok = share >= r.get("min", 0.02) if e == "drawn" else share <= r.get("max", 0.005)
            out.append((ok, f"{what} ({share:.1%} drawn)"))
        elif e == "drawn":  # a window picture: not one flat colour
            lum = [p[0] * 3 + p[1] * 6 + p[2] for p in px]
            mean = sum(lum) / len(lum)
            spread = (sum((v - mean) ** 2 for v in lum) / len(lum)) ** 0.5
            out.append((spread > r.get("min", 20), f"{what} (spread {spread:.0f})"))
        elif e == "colour":
            want = [int(r["colour"][i:i + 2], 16) for i in (1, 3, 5)]
            tol = r.get("tol", 30)
            share = sum(1 for p in px if all(abs(p[i] - want[i]) <= tol for i in range(3))) / len(px)
            ok = share <= r["max"] if "max" in r else share >= r.get("min", 0.2)  # max: the colour must not be there
            out.append((ok, f"{what} ({share:.1%} within {tol} of {r['colour']})"))
        elif e == "differs":
            other = region(read_png(os.path.join(shots, r["from"] + ".png")), r["box"])
            tol = r.get("tol", 30)
            n = min(len(px), len(other))
            share = sum(1 for a, b in zip(px, other) if max(abs(a[i] - b[i]) for i in range(4)) > tol) / max(n, 1)
            ok = share <= r["max"] if "max" in r else share >= r.get("min", 0.01)
            out.append((ok, f"{what} ({share:.1%} differs from {r['from']})"))
        elif e == "smoother":
            mine, theirs = roughness(img, r["box"]), roughness(read_png(os.path.join(shots, r["from"] + ".png")), r["box"])
            ok = mine >= r["min"] * theirs if "min" in r else mine <= r.get("max", 0.6) * theirs
            out.append((ok, f"{what} (roughness {mine:.1f} against {theirs:.1f} in {r['from']})"))
        else:
            out.append((False, f"{what}: unknown expect {e}"))
    return out


def spec_path(specs, name):
    path = os.path.join(specs, name + ".json")
    base, _, num = name.rpartition("-")
    if not os.path.exists(path) and base and num.isdigit():
        path = os.path.join(specs, base + ".json")
    return path


def run(shots, specs):
    fails = 0
    for f in sorted(os.listdir(shots)):
        if f.endswith(".missing"):
            print(f"shot FAIL {f[:-8]}: the picture was asked for and never came")
            fails += 1
            continue
        if f.endswith(".none"):
            name = f[:-5]
            why = open(os.path.join(shots, f), encoding="utf-8", errors="replace").read().strip() or "no reason given"
            path = spec_path(specs, name)
            regions = json.load(open(path, encoding="utf-8"))["regions"] if os.path.exists(path) else [{"name": "the picture"}]
            for r in regions:
                print(f"shot PASS {name}: [accepted: not taken: {why}] {r.get('name', r.get('expect', 'region'))}")
            continue
        if not f.endswith(".png"):
            continue
        name = f[:-4]
        path = spec_path(specs, name)
        if not os.path.exists(path):
            print(f"shot FAIL {name}: no spec in {specs} (every picture is compared)")
            fails += 1
            continue
        try:
            results = check(name, json.load(open(path, encoding="utf-8")), shots)
        except (OSError, ValueError, KeyError) as e:
            results = [(False, f"unreadable: {e}")]
        for ok, line in results:
            print(f"shot {'PASS' if ok else 'FAIL'} {name}: {line}")
            fails += not ok
    return fails


def selftest():
    import tempfile
    with tempfile.TemporaryDirectory() as d:
        shots, specs = os.path.join(d, "shots"), os.path.join(d, "specs")
        os.makedirs(shots), os.makedirs(specs)
        # an overlay picture: an orange box at the left middle, nothing else
        write_png(os.path.join(shots, "hud.png"), 100, 50,
                  lambda x, y: (255, 128, 32, 255) if 10 <= x < 40 and 20 <= y < 30 else (0, 0, 0, 0))
        write_png(os.path.join(shots, "blank.png"), 100, 50, lambda x, y: (0, 0, 0, 0))
        write_png(os.path.join(shots, "nospec.png"), 10, 10, lambda x, y: (0, 0, 0, 0))
        open(os.path.join(shots, "car.none"), "w").write("a window picture under larp ends the game\n")
        open(os.path.join(shots, "gone.missing"), "w").write("")
        write_png(os.path.join(shots, "hud-07.png"), 100, 50,  # numbered: uses hud.json
                  lambda x, y: (255, 128, 32, 255) if 10 <= x < 40 and 20 <= y < 30 else (0, 0, 0, 0))
        box = [0.1, 0.4, 0.3, 0.2]
        good = {"kind": "overlay", "regions": [
            {"name": "box", "box": box, "expect": "drawn"},
            {"name": "top", "box": [0, 0, 1, 0.3], "expect": "empty"},
            {"name": "orange", "box": box, "expect": "colour", "colour": "#FF8020", "min": 0.9},
            {"name": "no orange at the top", "box": [0, 0, 1, 0.3], "expect": "colour", "colour": "#FF8020", "max": 0.01},
            {"name": "changed", "box": box, "expect": "differs", "from": "blank", "min": 0.9},
            {"name": "the same as hud-07", "box": box, "expect": "differs", "from": "hud-07", "max": 0.01},
            {"name": "anything", "box": box, "expect": "drawn", "accepted": "only that something is there"}]}
        json.dump(good, open(os.path.join(specs, "hud.json"), "w"))
        json.dump({"kind": "overlay", "regions": [{"name": "box", "box": box, "expect": "drawn"}]},
                  open(os.path.join(specs, "blank.json"), "w"))
        r = check("hud", good, shots)
        ok1 = all(ok for ok, _ in r) and r[-1][1].startswith("[accepted: only that something is there] anything")
        write_png(os.path.join(shots, "stripes.png"), 20, 20, lambda x, y: (255, 255, 255, 255) if x % 2 else (0, 0, 0, 255))
        write_png(os.path.join(shots, "grey.png"), 20, 20, lambda x, y: (128, 128, 128, 255))
        smooth = {"regions": [{"box": [0, 0, 1, 1], "expect": "smoother", "from": "stripes"}]}
        rough = {"regions": [{"box": [0, 0, 1, 1], "expect": "smoother", "from": "grey"}]}
        sharp = {"regions": [{"box": [0, 0, 1, 1], "expect": "smoother", "from": "stripes", "min": 0.7}]}
        ok5 = (check("grey", smooth, shots)[0][0] and not check("stripes", rough, shots)[0][0] and not check("stripes", smooth, shots)[0][0]
               and check("stripes", sharp, shots)[0][0] and not check("grey", sharp, shots)[0][0])
        os.remove(os.path.join(shots, "stripes.png")), os.remove(os.path.join(shots, "grey.png"))
        ok2 = (not check("blank", {"kind": "overlay", "regions": [{"box": box, "expect": "drawn"}]}, shots)[0][0] and
               not check("hud", {"regions": [{"box": box, "expect": "colour", "colour": "#FF8020", "max": 0.01}]}, shots)[0][0] and
               not check("hud", {"regions": [{"box": box, "expect": "differs", "from": "blank", "max": 0.01}]}, shots)[0][0])
        import io
        import contextlib
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            fails = run(shots, specs)
        # blank's box not drawn, nospec has no spec; hud-07 passes on hud.json
        ok3 = (fails == 3 and "no spec" in out.getvalue() and "shot PASS hud-07: orange" in out.getvalue() and
               "shot PASS car: [accepted: not taken: a window picture under larp ends the game] the picture" in out.getvalue() and
               "shot FAIL gone: the picture was asked for and never came" in out.getvalue())
        w, h, rows = read_png(os.path.join(shots, "hud.png"))
        ok4 = (w, h) == (100, 50) and rows[25][20] == (255, 128, 32, 255) and rows[0][0][3] == 0
    for ok, what in ((ok4, "a PNG written and read back pixel for pixel"),
                     (ok5, "smoother: grey is smoother than stripes, stripes are not smoother than grey or themselves; with min, stripes are as sharp as themselves and grey is not"),
                     (ok1, "a picture that shows what its spec says passes every region"),
                     (ok2, "an empty overlay fails a region that should be drawn; a colour that is there, or a change, fails its max"),
                     (ok3, "a run counts the failures; no spec fails, a numbered picture uses its base spec, not taken is accepted, missing fails")):
        print(("pass " if ok else "FAIL ") + what)
    return 0 if ok1 and ok2 and ok3 and ok4 else 1


if __name__ == "__main__":
    if sys.argv[1:] == ["selftest"]:
        sys.exit(selftest())
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    sys.exit(min(run(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else os.path.join(root, "tests", "shots")), 100))
