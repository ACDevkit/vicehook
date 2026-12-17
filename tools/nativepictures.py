#!/usr/bin/env python3
"""Build menu/nativepictures.h from the same game folder used by picturetest.

    python tools/nativepictures.py GAME_DIR [--vicerpf PATH] [--check]

Requires Python 3.9+ and ViceRPF (tested on 0.3.4 with game build 1.0.2.1).
Only the UI index and catalog metadata are read. No game artwork is exported.
"""

import argparse
from collections import defaultdict
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import xml.etree.ElementTree as ET

from spawnlist import LOOKS, name64

MENU = Path(__file__).resolve().parents[1] / "menu"
CATALOG = "pack/story000/story000.rpf/data/itemdatabase/catalog_sp.rpf/catalog_sp.zmt"
RIM_SLOT = next(key for key, label in LOOKS if label == "Rims")

# Suffixes of GRID_SML_L_VEH_ for models whose artwork has a different name.
# The spelling and preset exceptions follow Kerosene's Vehicle Pictures research.
ALIASES = {
    "216cstreamer": "216C_STREAMER",
    "baller8": "BALLER8_UNIQUE_WASHINGTONBEACH_BLACK_PRESET1",
    "coastguard": "COASTGUARD_POLICE",
    "comet7": "COMET7_EXCON_MOTEL_SALTON_PRESET1",
    "cometretro": "COMET_RETRO",
    "digger": "DIGGER_BUCKET",
    "gauntlet5": "GAUNTLET5_EXCON_SHIPPINGCONTAINER_PRESET1",
    "inflatableflamingo": "FLAMINGO",
    "italirsx": "ITALI_RSX",
    "polmav": "POLMAV_UNIQUE_POLICESPECIAL_PRESET1",
    "taco": "TACO_TRUCK",
    "tulip2": "TULIP2_CMP_S4S_IMPORTGARAGE_PRESET01",
    "wymankitcar": "WYMAN_KITCAR",
}


def texture_keys(path):
    """Read only the RDS5/ETPF index (src/ttpf.cpp). picturetest checks decoding."""
    with path.open("rb") as store:
        header = store.read(24)
        if len(header) != 24 or header[:4] != b"RDS5":
            raise ValueError("not an RDS5 texture store")
        offset = struct.unpack_from("<I", header, 16)[0] << 8
        store.seek(offset)
        index = store.read(16)
        if len(index) != 16 or index[:4] != b"ETPF":
            raise ValueError("missing ETPF index")
        count = struct.unpack_from("<I", index, 8)[0]
        if not 0 < count <= 1 << 21 or offset + 16 + count * 24 > path.stat().st_size:
            raise ValueError("invalid ETPF texture count")
        store.seek(offset + 16 + count * 16)  # one descriptor per key
        return {key for key, in struct.iter_unpack("<Q", store.read(count * 8)) if key}


def number(row, tag):
    # ViceRPF's hex fields are raw bytes in file order.
    raw = row.findtext(tag)
    if not raw:
        raise ValueError(f"missing {tag} in {row.get('type')} (check the ViceRPF XML schema)")
    return int.from_bytes(bytes.fromhex(raw), "little")


def catalog(xml, available):
    """Join inventory IDs to model keys, shop part IDs and UI textures."""
    props, parts = {}, {}
    icons, photos = defaultdict(set), defaultdict(set)
    for _, row in ET.iterparse(xml, events=("end",)):
        kind = row.get("type")
        if kind == "_0x78A842AD":  # item definition
            item = number(row, "kEY")
            if number(row, "Group") == 0x7A5E4819:
                parts[item] = number(row, "_0x6C42F444")
            else:
                props[item] = number(row, "_0xA56A5DFC")
        elif kind == "_0xBE8D71A3":  # item pictures
            item = number(row, "kEY")
            for entry in row.findall("_0xA26A72DD/Item"):
                key = number(entry, "_0x5000F2EE")
                if key not in available:
                    continue
                role = number(entry, "type")
                if role == 0xAB4B056D:
                    icons[item].add(key)
                elif role == 0x7AFDA43C:
                    photos[item].add(key)
        else:
            continue
        row.clear()
    return props, parts, icons, photos


def read_catalog(args, available):
    if args.catalog_xml:
        return catalog(args.catalog_xml, available)
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run([args.vicerpf, "convert", args.game / CATALOG, "-o", tmp], check=True)
        files = list(Path(tmp).rglob("*.xml"))
        if len(files) != 1:
            raise ValueError(f"expected one story catalog XML, got {len(files)}")
        return catalog(files[0], available)


def models(section):
    rows = {}
    for name, key in re.findall(r'\{"([a-z0-9_]+)", 0x([0-9A-Fa-f]+)ull\}', section):
        key = int(key, 16)
        if name64(name) != key:
            raise ValueError(f"unexpected model key for {name}")
        rows[key] = name
    return rows


def unique_pictures(rows, ids, art):
    # Several items can use the same model. Only show an unambiguous match.
    matches = defaultdict(set)
    for item, textures in art.items():
        key = ids.get(item)
        if key in rows:
            matches[key].update(textures)
    return {key: next(iter(values)) for key, values in matches.items() if len(values) == 1}


def generate(args):
    available = texture_keys(args.game / "data/ttdb/ui/ttdb_ui.ttpf")
    props, parts, icons, photos = read_catalog(args, available)
    spawn = (MENU / "spawnlist.h").read_text(encoding="utf-8")
    before, after = spawn.split("inline const SpawnShelf kVehicles =")
    vehicles = models(before)
    objects = models(after.split("inline const SpawnShelf kProps[]")[0])
    _, marker, look = spawn.partition(f"kLook{RIM_SLOT}[] = {{")
    if not marker:
        raise ValueError("rim IDs missing from spawnlist.h")
    look = look.split("};")[0]
    rims = {int(k, 16) for k in re.findall(r"0x([0-9A-Fa-f]+)", look)}
    give = (MENU / "weaponlist.h").read_text(encoding="utf-8")
    inventory = {int(k, 16) for k in re.findall(r', 0x([0-9A-Fa-f]{8})\}', give)}

    cars = {}
    for key, name in vehicles.items():
        for suffix in (name, ALIASES.get(name)):
            if suffix and (texture := name64("GRID_SML_L_VEH_" + suffix)) in available:
                cars[key] = texture
                break

    out = ["// Generated by tools/nativepictures.py. Do not edit.",
           "// The identifiers are catalog keys only. No artwork is embedded here.",
           "#pragma once", "#include <cstdint>", "", "namespace vm {", "namespace native {",
           "struct Binding { uint64_t row, texture; };", ""]

    def table(name, rows, pictures):
        if not pictures:
            raise ValueError(f"no {name} matched, check the menu lists and game data")
        print(f"{name}: {len(pictures)}/{len(rows)}")
        out.append(f"inline constexpr Binding {name}[] = {{")
        for key, texture in sorted(pictures.items()):
            if isinstance(rows, dict):
                out.append(f"    {{0x{key:016X}ull, 0x{texture:016X}ull}},  // {rows[key]}")
            else:
                out.append(f"    {{0x{key:08X}u, 0x{texture:016X}ull}},")
        out.extend(["};", ""])

    table("vehicles", vehicles, cars)
    table("props", objects, unique_pictures(objects, props, icons))
    table("inventory", inventory, {k: next(iter(v)) for k, v in icons.items() if k in inventory and len(v) == 1})
    out.append(f"inline constexpr uint32_t rimSlot = 0x{int(RIM_SLOT, 16):08X}u;")
    table("rims", rims, unique_pictures(rims, parts, photos))
    out.extend(["}  // namespace native", "}  // namespace vm", ""])
    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path, help="game folder containing data and pack")
    source = parser.add_mutually_exclusive_group()
    source.add_argument("--vicerpf", default="vicerpf", help="path to the ViceRPF executable")
    source.add_argument("--catalog-xml", type=Path, help="reuse catalog_sp.zmt XML already exported with ViceRPF")
    parser.add_argument("--check", action="store_true", help="verify the committed file without writing")
    args = parser.parse_args()
    dest = MENU / "nativepictures.h"
    try:
        text = generate(args)
        if args.check:
            if not dest.is_file() or dest.read_text(encoding="utf-8") != text:
                parser.error(f"{dest} is missing or out of date")
        else:
            dest.write_bytes(text.encode("utf-8"))
    except (ValueError, OSError, ET.ParseError, subprocess.CalledProcessError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
