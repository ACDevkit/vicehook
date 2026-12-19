#!/usr/bin/env python3
"""Writes menu/placelist.h: ViceMenu's places, the map's own regions (state, counties, districts, cities and towns,
neighbourhoods, sub-neighbourhoods and bodies of water) and its activity spots (stunt jumps, shops, gas stations,
collectibles ...), from the game's files.

    python tools/placelist.py SHAPES TEXT [NOWORLD[;LOG...]]

SHAPES is a folder holding the converted region files, as
`vicerpf convert <game>/levels.rpf/levels/americas/gameshapes/americascommon.rpf -o SHAPES` writes them
(americascommon/map_regions_<NN>_<kind>/all.zmt.xml), and the story's own shapes beside them, as `vicerpf convert
<game>/pack/story000/story000.rpf/levels/americas/gameshapes/americasstory000.rpf -o SHAPES` writes them. TEXT is a folder of the game's text tables as JSON, as
`vicerpf convert <game>/data.rpf/data/lang/american_final.rpf -o TEXT` (and american_story000.rpf) writes them.

Each region has a name hash and an outline. The hash is joaat("region_" + its name in lowercase, without spaces):
region_littlecuba is Little Cuba. A region whose name is a whole text label of the game gets that label as its name.
The rest have no name the files give, so they are listed by the region they lie in ("Little Cuba, area 3"). A place's
point is inside its outline (the centre when that is inside, else the middle of the widest span through it); the
menu finds the ground there. An activity spot is a shape in one of the ACTIVITIES folders (stunt jumps, shops ...):
the game gives it no name, so it is listed by kind and the region it lies in ("Little Cuba, shop 2"); shapes of one
kind within 25 m of each other are one spot. NOWORLD is a ViceHook.log from ViceMenu's "noworld" self-test, which visits every land
place in the game: the places it logs ("noworld: <hash> <name>": no ground and no water there, or ground under water) are
left out. More ViceHook.logs may follow, separated by ";": a place their "places" self-test part landed in water ("places:
missed <name> (found ground, but ..., N m above ground, in air 0, falling 0, ...)", N over 2: the sweep's water read
misses the sea) is left out too. The header
is committed, so building ViceHook needs none of these.
"""
import glob
import itertools
import json
import math
import os
import re
import sys
import xml.etree.ElementTree as ET

KINDS = {"10_states": "State", "20_counties": "County", "30_districts": "District", "40_city_town_rural": "City or town",
         "50_neighborhoods": "Neighbourhood", "90_subneighborhoods": "Sub-neighbourhood", "97_water": "Water"}
# Shape folders of activity spots, in either archive: folder -> the kind's name in a place name
ACTIVITIES = {"stuntjumps": "stunt jump", "basejumps": "base jump", "underthebridge": "bridge",
              "knifeflights": "knife flight", "droneraces": "drone race", "photo_collectibles": "photo spot",
              "discoverables": "discoverable", "puzzles": "puzzle", "secrets": "secret",
              "discovery_activitylocationsandstrangers": "activity", "map_locations_poi": "point of interest",
              "shops_mapstates": "shop", "gasstations": "gas station", "realestate": "property", "sports": "sport"}


def joaat(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


assert joaat("region_littlecuba") == 0x0FCAD4B5


def inside(pt, poly):
    x, y = pt
    c = False
    for (x1, y1), (x2, y2) in zip(poly, poly[1:] + poly[:1]):
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            c = not c
    return c


def spans_at(poly, y):
    xs = sorted((x2 - x1) * (y - y1) / (y2 - y1) + x1
                for (x1, y1), (x2, y2) in zip(poly, poly[1:] + poly[:1]) if (y1 > y) != (y2 > y))
    return [(xs[i], xs[i + 1]) for i in range(0, len(xs) - 1, 2)]


def point_in(poly, water=()):
    """A point inside POLY and, for a land region, outside every body of water: the centre when it is, else the
    middle of the widest span of lines across the region from its middle outwards."""
    cx = sum(p[0] for p in poly) / len(poly)
    cy = sum(p[1] for p in poly) / len(poly)
    ok = lambda pt: inside(pt, poly) and not any(inside(pt, w) for w in water)
    if ok((cx, cy)):
        return cx, cy
    lo, hi = min(p[1] for p in poly), max(p[1] for p in poly)
    for f in (0.5, 0.4, 0.6, 0.3, 0.7, 0.2, 0.8, 0.1, 0.9):
        y = lo + (hi - lo) * f
        for a, b in sorted(spans_at(poly, y), key=lambda s: s[0] - s[1]):
            for g in (0.5, 0.25, 0.75):
                pt = (a + (b - a) * g, y)
                if ok(pt):
                    return pt
    s = spans_at(poly, cy)
    return ((s[0][0] + s[0][1]) / 2, cy) if s else (poly[0][0], poly[0][1])


def nicer(a, b):
    """The better of two texts for one name: starts with a letter, then has capitals (Port VC over port vc)."""
    def score(s):
        return (s[:1].isalpha(), any(c.isupper() for c in s), -len(s))
    return score(a) > score(b)


# A place the "places" self-test part landed in water: on the sea, metres above the sea floor, neither in the air nor falling.
WET_LINE = re.compile(r"places: missed (.+?) \(found ground, but z \S+ -> \S+, ([\d.]+) m above ground, in air 0, falling 0")


def main(shapes, text, noworld=None):
    labels = {}  # joaat("region_" + words) -> the label's text
    for f in glob.glob(os.path.join(text, "**", "*.json"), recursive=True):
        for v in json.load(open(f, encoding="utf-8")).values():
            if not isinstance(v, str):
                continue
            words = [w.replace("'", "") for w in re.findall(r"[a-z0-9']+", v.lower())]
            if 0 < len(words) <= 5 and len(v) < 40:
                for seps in itertools.product(("", "_"), repeat=len(words) - 1):  # vicedale_county: both kinds
                    key = words[0] + "".join(s + w for s, w in zip(seps, words[1:]))
                    h = joaat("region_" + key)
                    if h not in labels or nicer(v.strip(), labels[h]):
                        labels[h] = v.strip()
    regions, skipped = [], []  # (kind index, hash, outline); regions with no outline
    for kind_i, (key, _) in enumerate(KINDS.items()):
        hits = glob.glob(os.path.join(shapes, "**", f"map_regions_{key}", "all.zmt.xml"), recursive=True)
        if not hits:
            sys.exit(f"map_regions_{key}/all.zmt.xml not found under {shapes}")
        for it in ET.parse(hits[0]).getroot().iter("Item"):
            if it.get("type") != "_0xB55501C9":
                continue
            outline = next((e for e in it.iter() if e.tag == "_0x6120CADE"), None)
            if outline is None or len(outline) < 3:  # a region with no outline of its own: nowhere to go
                skipped.append(it.findtext("_0xACEC22BE"))
                continue
            poly = [tuple(map(float, p.text.split(",")))[:2] for p in outline]
            regions.append((kind_i, int(it.findtext("_0xACEC22BE"), 16), poly))
    for kind_i, folder in enumerate(ACTIVITIES, len(KINDS)):
        spots = []
        for f in sorted(glob.glob(os.path.join(shapes, "**", folder, "**", "*.xml"), recursive=True)):
            for it in ET.parse(f).getroot().iterfind("./_0x2FEEA5D2/Item[@type='_0xB55501C9']"):
                c = it.findtext("_0xAB0B13D9/_0x82DCC546")
                if c:
                    pt = tuple(map(float, c.split(",")))[:3]
                else:
                    outline = next((e for e in it.iter() if e.tag == "_0x6120CADE"), None)
                    if outline is None or not len(outline):
                        continue
                    pts = [tuple(map(float, p.text.split(",")))[:2] for p in outline]
                    pt = (sum(p[0] for p in pts) / len(pts), sum(p[1] for p in pts) / len(pts), 100.0)  # no height: land
                if all(math.dist(pt[:2], q[:2]) > 25 for q in spots):
                    spots.append(pt)
                    regions.append((kind_i, int(it.findtext("_0xACEC22BE"), 16), [pt]))
        if not spots:
            sys.exit(f"no {folder} shapes under {shapes}")
    places = []
    water = [poly for kind_i, _, poly in regions if kind_i == 6]
    for kind_i, h, poly in regions:
        x, y = poly[0][:2] if len(poly) == 1 else point_in(poly, water if kind_i != 6 else ())
        # a spot at or below the water line (an underwater discoverable), or a flying one over a body of water (a drone
        # race gate above the bay): in the list, but not a land place
        flying = KINDS_SHORT[kind_i] in ("bridge", "knife flight", "drone race")
        wet = kind_i == 6 or (len(poly) == 1 and (poly[0][2] < 1.5 or flying and any(inside((x, y), w) for w in water)))
        places.append({"kind": kind_i, "hash": h, "x": x, "y": y, "poly": poly, "name": labels.get(h), "water": wet})
    # the region a place lies in: the smallest named region of a bigger kind (not water) holding its point
    for p in places:
        p["in"] = None
        for q in sorted(places, key=lambda q: -q["kind"]):
            if q["kind"] < min(p["kind"], 6) and q["name"] and inside((p["x"], p["y"]), q["poly"]):
                p["in"] = q["name"]
                break
    unnamed = {}
    for p in places:
        if not p["name"]:
            base = p["in"] or "Leonida"
            key = base if p["kind"] < len(KINDS) else (base, p["kind"])  # a spot is numbered among its own kind
            unnamed[key] = unnamed.get(key, 0) + 1
            p["name"] = f"{base}, {KINDS_SHORT[p['kind']]} {unnamed[key]}"
    if noworld:
        logs = [open(f, encoding="utf-8", errors="replace").read() for f in noworld.split(";")]
        empty = {int(m.group(1), 16) for m in re.finditer(r"noworld: ([0-9A-F]{8}) ", logs[0])}
        assert empty, f"no noworld lines in {noworld.split(';')[0]}"
        wet = {name for log in logs[1:] for name, above in WET_LINE.findall(log) if float(above) > 2}
        before = len(places)
        places = [p for p in places if p["kind"] == 6 or (p["hash"] not in empty and p["name"] not in wet)]
        print(f"left out {before - len(places)} places with no ground, or ground under water, in the game"
              f" ({len(wet)} of them by name from a places run: {', '.join(sorted(wet))})")
    out = ["// Generated by tools/placelist.py: do not edit. The map's own regions and activity spots (build 1.0.2.1 map shapes).",
           "#pragma once", "#include <cstdint>", "",
           "struct MapPlace { const char* name; const char* in; uint8_t kind; bool named; bool water; uint32_t hash; float x, y; };", "",
           "inline const char* const kPlaceKinds[] = {" + ", ".join(f'"{k}"' for k in list(KINDS.values()) + list(ACTIVITIES.values())) + "};",
           "inline const MapPlace kPlaces[] = {"]
    for p in sorted(places, key=lambda p: (p["kind"], p["name"].lower())):
        assert '"' not in p["name"]
        named = p["hash"] in labels
        inn = f'"{p["in"]}"' if p["in"] else "nullptr"
        out.append(f'    {{"{p["name"]}", {inn}, {p["kind"]}, {"true" if named else "false"}, {"true" if p["water"] else "false"}, 0x{p["hash"]:08X}u, '
                   f'{p["x"]:.1f}f, {p["y"]:.1f}f}},')
    out.append("};")
    open("menu/placelist.h", "w", encoding="utf-8", newline="\n").write("\n".join(out) + "\n")
    named = sum(p["hash"] in labels for p in places)
    print(f"regions with no outline: {len(skipped)}")
    print(f"places {len(places)} ({sum(p['kind'] >= len(KINDS) for p in places)} activity spots), "
          f"named in the game's text {named}, the rest by the region they lie in; "
          f"{sum(p['water'] and p['kind'] != 6 for p in places)} spots in water")


KINDS_SHORT = ["state", "county", "district", "town", "neighbourhood", "area", "water"] + list(ACTIVITIES.values())

if __name__ == "__main__":
    main(*sys.argv[1:4])
