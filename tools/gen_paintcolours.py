#!/usr/bin/env python3
"""Makes src/paintcolours.inc, the table paintNearest looks in: every paint part of the game, and the colour it stands for.

    python tools/gen_paintcolours.py CONVERTED PAINT.json > src/paintcolours.inc

CONVERTED is the folder `vicerpf convert -r` wrote for packs.rpf/packs/base/data/vehicles/vehicle_metadata.rpf (it has
.../_common/paint1_premix.zmt.xml and so on). PAINT.json is `catalogGet("paint")`'s answer (vicerpf catalog export paint):
{"key", "slot"} for each paint part. For each part: its preset names a group, the group's albedo record names an entry of
albedopalettes.zmt, and that entry's colour (the field _0x5BDC13E3, a u32 with red in the low byte) is the part's colour.
Prints a line to stderr for every part it can't resolve, and exits 1 then.
"""
import collections
import json
import os
import sys
import xml.etree.ElementTree as ET

SLOTS = [("6111a819", 1), ("0ee0d415", 2), ("af7c31ec", 3), ("6b7cd98d", 4), ("fcc27e2b", 5)]


def load(common, name):
    items = {}
    for arr in ET.parse(os.path.join(common, name)).getroot():
        for it in arr.findall("Item"):
            n = it.find("name")
            if n is not None:
                items[n.text.strip().upper()] = it
    return items


def main(converted, paint_json):
    common = None
    for root, dirs, files in os.walk(converted):
        if "albedopalettes.zmt.xml" in files:
            common = root
            break
    if not common:
        sys.exit("no albedopalettes.zmt.xml under " + converted)
    index = {}
    for i in range(1, 6):
        for f in ("paint%d_premix.zmt.xml" % i, "paint%d.zmt.xml" % i):
            index.update(load(common, f))
    palette = {}
    for h, it in load(common, "albedopalettes.zmt.xml").items():
        v = it.find("_0x5BDC13E3")
        if v is not None:
            palette[h] = int(v.text)

    def entries(h, seen, out):
        h = h.upper()
        if h in seen or h not in index:
            return
        seen.add(h)
        it = index[h]
        if it.get("type") == "_0xC328E66E":
            f = it.find("_0xC8D27281")
            if f is not None:
                out.append(f.text.strip().upper())
        for c in it:
            for sub in c.findall("Item"):
                if sub.text:
                    entries(sub.text.strip(), seen, out)

    parts = json.load(open(paint_json))
    table = collections.defaultdict(list)
    bad = 0
    for p in parts:
        out = []
        entries("0X" + p["key"].upper(), set(), out)
        cols = sorted(set(palette[o] for o in out if o in palette))
        if not cols:
            print("no colour for part %s" % p["key"], file=sys.stderr)
            bad += 1
            continue
        argb = cols[0]
        table[p["slot"]].append((int(p["key"], 16), (argb & 255) << 16 | ((argb >> 8) & 255) << 8 | ((argb >> 16) & 255)))
    print("// The game's paint parts and the colour each stands for, for paintNearest (W28). Made by tools/gen_paintcolours.py from")
    print("// the game's own files: each paint part names a group whose albedo record names an entry of _common/albedopalettes.zmt,")
    print("// whose colour is a u32 the game keeps as 0xAABBGGRR; here it is 0xRRGGBB. Made again for a new build.")
    print()
    for slot, n in SLOTS:
        rows = sorted(table[slot])
        print("// Paint %d (slot %s): %d parts" % (n, slot.upper(), len(rows)))
        print("constexpr PaintColour kPaint%d[] = {" % n)
        line = " "
        for part, rgb in rows:
            item = " {0x%08Xu, 0x%06Xu}," % (part, rgb)
            if len(line) + len(item) > 118:
                print(line)
                line = " "
            line += item
        print(line)
        print("};")
        print()
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(main(sys.argv[1], sys.argv[2]))
