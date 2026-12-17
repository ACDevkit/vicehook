#!/usr/bin/env python3
"""Writes menu/spawnlist.h: ViceMenu's spawn lists and vehicle looks options.

    python tools/spawnlist.py INDEX.tsv VEHPARTS.json [LOOKNAMES.tsv]

INDEX.tsv is a vicerpf archive index (%LOCALAPPDATA%/vicerpf/index/*.tsv), built with vicerpf's name list, so its
entries carry names; VEHPARTS.json is the save editor's vehparts.json. The header is committed,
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
from collections import Counter, defaultdict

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
# Every model under props/ and vegetation/ (prop_, prefab_, mint_, veg_, rock_ ...): category, archive, name
# The two packs the story loads (core_restofworld, shared_minigame000) hold 369 more under the same folders.
PROP = re.compile(r"^(?:levels\.rpf|pack/[a-z0-9_]+/[a-z0-9_]+\.rpf)/levels/americas/(?:props|(vegetation))/([a-z0-9_]+)/(?:[a-z0-9_/]+/)?([a-z0-9_]+)\.rpf/([a-z0-9_]+)\.(zft|zdr)$")
# Low-detail copies (_lod, slod_, batchlod, flatlod ...); a word match, so veg_pot_philodendron_01 stays.
# The flat stand-ins the game draws for plants far away (veg_bush_lrg_01_imposter): models of their own, listed apart.
CARD = re.compile(r"^levels\.rpf/levels/americas/vegetation/imposters\.rpf/([a-z0-9_]+)\.(zft|zdr)$")
LOD = re.compile(r"(^|[_/])s?lod|lod(\d+)?(_[a-z0-9]+)?$|batch_?s?lod")
# Ped models: the game's character kits, one per ped model: spawning one by its key makes that ped. A kit the name
# list has no name for is listed by its key. The animal skeletons in metaped_fragments with no kit of their own
# (a_c_alligator_01 and 46 more) are not models: the game refused each one tried (in game 2026-12-16).
KIT = re.compile(r"^packs\.rpf/packs/base/data/character_kits_streamed\.rpf/([a-z0-9_]+)$")
UNNAMED = re.compile(r"^[0-9a-f]{16}$")
# (prefix, category). The first prefix a name starts with wins; prefixes with fewer than 20 models go to "More".
PED_GROUPS = [("a_f_", "Ambient women"), ("a_m_", "Ambient men"), ("s_f_", "Service women"), ("s_m_", "Service men"),
              ("g_", "Gangs"), ("player_", "Leads"), ("cs_", "Story characters"), ("csc_", "Story scene characters (csc)"),
              ("m_", "Mission characters (m)"), ("ie_", "Encounter characters (ie)"), ("cmp_", "Characters (cmp)"),
              ("ex_", "Extras (ex)"), ("cti_", "Characters (cti)"), ("sws_", "Characters (sws)"), ("com_", "Characters (com)"),
              ("shops_", "Mannequins"), ("crm_", "Animals: mammals"), ("crb_", "Animals: birds"), ("crf_", "Animals: fish"),
              ("crr_", "Animals: reptiles"), ("cra_", "Animals: frogs and toads"), ("crc_", "Animals: crabs")]
def ped_group(n):
    return next((g for p, g in PED_GROUPS if n.startswith(p)), "More characters")


# Vehicle part slots the menu offers (slot joaat -> label), from the save editor's vehparts.json.
LOOKS = [("6111a819", "Paint 1"), ("0ee0d415", "Paint 2"), ("af7c31ec", "Paint 3"), ("6b7cd98d", "Paint 4"),
         ("fcc27e2b", "Paint 5"), ("8fa5bfc6", "Window tint"), ("e709e2d2", "Neon"), ("975ac445", "Wheels"),
         ("5fbd8e4d", "Rims")]


def nice(s):
    return s.replace("_", " ").capitalize()


def main(index, vehparts, looknames=None):
    vehicles, props = defaultdict(set), defaultdict(lambda: defaultdict(set))
    seen_props, left_out = set(), Counter()
    # Every model file under props/ and vegetation/, so the count can be checked: the rest are low-detail copies,
    # far-away plant cards (vegetation/imposters.rpf) and collision meshes.
    every = re.compile(r"/levels/americas/(?:props|vegetation)/.*/([a-z0-9_]+)\.(zft|zdr)$")
    with open(index, encoding="utf-8") as f:
        for line in f:
            path = line.split("\t", 1)[0]
            if m := VEH.match(path):
                vehicles[m[1]].add(m[2])
                continue
            if (c := CARD.match(path)) and not LOD.search(c[1]) and c[1] not in seen_props:
                seen_props.add(c[1])
                props["vegetation far-away cards"]["imposters"].add(c[1])
                continue
            if (e := every.search(path)) and not PROP.match(path):
                left_out["other"] += 1
            elif e and LOD.search(path.rsplit("/", 2)[1] + "/" + e[1]):
                left_out["low-detail copies"] += 1
            elif e and e[1].startswith("collision_"):
                left_out["collision meshes"] += 1
            if (m := PROP.match(path)) and not LOD.search(m[3] + "/" + m[4]) and not m[4].endswith("_hi") \
                    and not m[4].startswith("collision_") and m[4] not in seen_props:
                seen_props.add(m[4])  # once, in the first archive that holds it
                props[("vegetation " if m[1] else "") + m[2]][m[3]].add(m[4])
    peds, kits = defaultdict(set), set()
    with open(index, encoding="utf-8") as f:
        for line in f:
            path = line.split("\t", 1)[0]
            if m := KIT.match(path):
                kits.add(m[1])
    for n in kits:
        if UNNAMED.match(n):
            peds["Unnamed (by key)"].add(n)
        else:
            peds[ped_group(n)].add(n)
    for g in [g for g in peds if g in dict(PED_GROUPS).values() and g != "Unnamed (by key)"]:
        prefix = next(p for p, t in PED_GROUPS if t == g)
        if len(peds[g]) < 20 and not g.startswith("Animals") and prefix not in ("player_", "shops_"):
            peds["More characters"] |= peds.pop(g)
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
            # a model with no name is listed by its key, which is the name64 of the name nobody knows
            out.extend(f'    {{"{n}", 0x{int(n, 16) if UNNAMED.match(n) else name64(n):016X}ull}},' for n in sorted(ns))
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
    order = list(dict.fromkeys([g for _, g in PED_GROUPS] + ["More characters", "Unnamed (by key)"]))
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
          f"peds {sum(map(len, peds.values()))} in {len(peds)} categories, looks {len(looks)} slots")
    print("model files left out of props: " + ", ".join(f"{n} {k}" for k, n in sorted(left_out.items())))


if __name__ == "__main__":
    main(*sys.argv[1:4])
