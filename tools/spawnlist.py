#!/usr/bin/env python3
"""Writes menu/spawnlist.h: ViceMenu's spawn lists and vehicle looks options.

    python tools/spawnlist.py INDEX.tsv NAMES.txt VEHPARTS.json [LOOKNAMES.tsv]

INDEX.tsv is a vicerpf archive index (%LOCALAPPDATA%/vicerpf/index/*.tsv), NAMES.txt vicerpf's name list
(%LOCALAPPDATA%/vicerpf/names.txt), VEHPARTS.json the save editor's vehparts.json. The header is committed,
so building ViceHook does not need any of them. LOOKNAMES.tsv (slot, option, recipe_id, name, evidence, confidence)
names more Looks options, where VEHPARTS.json has no name: the window tint, neon and rim names are the game's own shop
item names (the story item catalogue links each item to its part id). Its Wheels rows are skipped: those options are
sets of wheel positions, and the names there are descriptions, not the game's. Its Rims rows are also that slot's
options: VEHPARTS.json lists 2 of the 586 rim recipes (wheels.zmt, slot joaat("rims")), the rows the 475 the shop names.

A model key is the low 64 bits of MurmurHash3 x64_128 (seed 0) of the lowercase model name (vicerpf name64).
"""
import csv
import json
import re
import sys
from collections import defaultdict

M64 = (1 << 64) - 1


def rotl(x, r):
    return ((x << r) | (x >> (64 - r))) & M64


def fmix(k):
    k ^= k >> 33
    k = (k * 0xFF51AFD7ED558CCD) & M64
    k ^= k >> 33
    k = (k * 0xC4CEB9FE1A85EC53) & M64
    return k ^ (k >> 33)


def name64(name):
    data = name.lower().encode()
    c1, c2 = 0x87C37B91114253D5, 0x4CF5AD432745937F
    h1 = h2 = 0
    n = len(data) // 16
    for i in range(n):
        k1 = int.from_bytes(data[i * 16:i * 16 + 8], "little")
        k2 = int.from_bytes(data[i * 16 + 8:i * 16 + 16], "little")
        h1 ^= rotl((k1 * c1) & M64, 31) * c2 & M64
        h1 = (rotl(h1, 27) + h2) & M64
        h1 = (h1 * 5 + 0x52DCE729) & M64
        h2 ^= rotl((k2 * c2) & M64, 33) * c1 & M64
        h2 = (rotl(h2, 31) + h1) & M64
        h2 = (h2 * 5 + 0x38495AB5) & M64
    tail = data[n * 16:]
    k1 = int.from_bytes(tail[:8], "little")
    k2 = int.from_bytes(tail[8:], "little")
    if k2:
        h2 ^= rotl((k2 * c2) & M64, 33) * c1 & M64
    if k1:
        h1 ^= rotl((k1 * c1) & M64, 31) * c2 & M64
    h1 ^= len(data)
    h2 ^= len(data)
    h1 = (h1 + h2) & M64
    h2 = (h2 + h1) & M64
    h1, h2 = fmix(h1), fmix(h2)
    return (h1 + h2) & M64


# Keys seen in game (docs/SPAWNING.md) and from vicerpf: refuse to write anything if the hash is wrong.
for n, k in [("player_story000_00", 0x6B13B6B43F959856), ("prop_am_gurney_01a", 0x69A90EE1885248A2),
             ("banshee", 0x4892BE1F9E76DE37), ("a_f_m_aa_corporate_formal_mixed_high_00", 0x05FE32FB3876D61D)]:
    assert name64(n) == k, (n, hex(name64(n)))

VEH = re.compile(r"^levels\.rpf/levels/americas/vehicles/vehicles_((?!mods)[a-z0-9_-]+)\.rpf/([a-z0-9]+)\.zft$")
PROP = re.compile(r"^levels\.rpf/levels/americas/props/([a-z0-9_]+)/([a-z0-9_]+)\.rpf/(prop_[a-z0-9_]+)\.(zft|zdr)$")
# Ped models: whole characters, never their clothing parts (those carry a body type such as _fr1_ / _mr1_).
PED = re.compile(r"^(a|s|g|u|cs|ig|player)_[a-z0-9_]+_[0-9]{2}$")
PART = re.compile(r"_[mf][a-z]1_")
PED_GROUPS = [("a_f_", "Ambient women"), ("a_m_", "Ambient men"), ("s_f_", "Service women"), ("s_m_", "Service men"),
              ("g_", "Gangs"), ("cs_", "Story characters"), ("u_", "Story characters"), ("ig_", "Story characters"),
              ("player_", "Leads")]
# Vehicle part slots the menu offers (slot joaat -> label), from the save editor's vehparts.json.
LOOKS = [("6111a819", "Paint 1"), ("0ee0d415", "Paint 2"), ("af7c31ec", "Paint 3"), ("6b7cd98d", "Paint 4"),
         ("fcc27e2b", "Paint 5"), ("8fa5bfc6", "Window tint"), ("e709e2d2", "Neon"), ("975ac445", "Wheels"),
         ("5fbd8e4d", "Rims")]


def nice(s):
    return s.replace("_", " ").capitalize()


def main(index, names, vehparts, looknames=None):
    vehicles, props = defaultdict(set), defaultdict(lambda: defaultdict(set))
    with open(index, encoding="utf-8") as f:
        for line in f:
            path = line.split("\t", 1)[0]
            if m := VEH.match(path):
                vehicles[m[1]].add(m[2])
            elif (m := PROP.match(path)) and "lod" not in m[2] + m[3]:
                props[m[1]][m[2]].add(m[3])
    peds = defaultdict(set)
    with open(names, encoding="utf-8") as f:
        for n in map(str.strip, f):
            if PED.match(n) and not PART.search(n):
                group = next((g for p, g in PED_GROUPS if n.startswith(p)), None)
                if group:
                    peds[group].add(n)
    vp = json.load(open(vehparts, encoding="utf-8"))
    parts, pnames, rims = vp["slots"], vp.get("names", {}), []   # names: the paint colours' (save editor's schema/vehparts.py)
    if looknames:
        with open(looknames, encoding="utf-8") as f:
            for row in list(csv.reader(f, delimiter="\t"))[1:]:
                if row[0] == "Rims":
                    rims.append(row[2].lower())
                if row[0] != "Wheels":
                    pnames.setdefault(row[2].lower(), row[3])
    if rims:
        parts["5fbd8e4d"] = rims

    out = ["// Generated by tools/spawnlist.py: do not edit. Model key = low 64 bits of MurmurHash3 x64_128 of the name.",
           "#pragma once", "#include <cstdint>", "",
           "struct SpawnModel { const char* name; uint64_t key; };",
           "struct SpawnGroup { const char* title; const SpawnModel* models; int count; };",
           "struct SpawnShelf { const char* title; const SpawnGroup* groups; int count; };",
           "struct LookSlot { const char* title; uint32_t slot; const uint32_t* ids; int count; const char* const* names; };", ""]
    counter = [0]

    def group_table(sets):  # [(title, names)] -> name of a SpawnGroup array
        refs = []
        for title, ns in sets:
            arr = f"kM{counter[0]}"
            counter[0] += 1
            out.append(f"inline const SpawnModel {arr}[] = {{")
            out.extend(f'    {{"{n}", 0x{name64(n):016X}ull}},' for n in sorted(ns))
            out.append("};")
            refs.append(f'{{"{title}", {arr}, {len(ns)}}}')
        arr = f"kG{counter[0]}"
        counter[0] += 1
        out.append(f"inline const SpawnGroup {arr}[] = {{" + ", ".join(refs) + "};")
        return arr, len(refs)

    arr, n = group_table([(nice(c), vs) for c, vs in sorted(vehicles.items())])
    out.append(f'inline const SpawnShelf kVehicles = {{"Vehicles", {arr}, {n}}};')
    shelves = []
    for cat, archives in sorted(props.items()):
        arr, n = group_table([(nice(a.removeprefix("am_")), ps) for a, ps in sorted(archives.items())])
        shelves.append(f'{{"{nice(cat)}", {arr}, {n}}}')
    out.append("inline const SpawnShelf kProps[] = {" + ", ".join(shelves) + "};")
    order = list(dict.fromkeys(g for _, g in PED_GROUPS))
    arr, n = group_table([(g, peds[g]) for g in order if peds[g]])
    out.append(f'inline const SpawnShelf kPeds = {{"Peds", {arr}, {n}}};')
    out.append("")
    looks = []
    for slot, title in LOOKS:
        ids = [int(i, 16) for i in parts[slot]]
        out.append(f"inline const uint32_t kLook{slot}[] = {{" + ", ".join(f"0x{i:08X}" for i in ids) + "};")
        nm = [pnames.get(f"{i:08x}") for i in ids]
        assert all(n is None or '"' not in n and "\\" not in n for n in nm)
        if any(nm):
            out.append(f"inline const char* const kLookName{slot}[] = {{" + ", ".join(f'"{n}"' if n else "nullptr" for n in nm) + "};")
        looks.append(f'{{"{title}", 0x{slot}, kLook{slot}, {len(ids)}, {f"kLookName{slot}" if any(nm) else "nullptr"}}}')
    out.append("inline const LookSlot kLooks[] = {" + ", ".join(looks) + "};")
    open("menu/spawnlist.h", "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")
    print(f"vehicles {sum(map(len, vehicles.values()))} in {len(vehicles)} classes, "
          f"props {sum(len(p) for a in props.values() for p in a.values())} in {len(props)} categories, "
          f"peds {sum(map(len, peds.values()))}, looks {len(looks)} slots")


if __name__ == "__main__":
    main(*sys.argv[1:5])
