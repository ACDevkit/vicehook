#!/usr/bin/env python3
"""Makes ViceMenu's pictures of props and vehicles from your own game files: VicePreviews/props/<model>.png and
VicePreviews/vehicles/<model>.png, the files the menu shows beside a row (docs/VICEMENU.md, Previews). Nothing is
downloaded and no art ships with ViceHook: the pictures are drawn on your machine from your copy of the game.

    python tools/previews.py GAME_DIR INDEX.tsv OUT [--blender PATH] [--vicerpf PATH] [--kinds props,vehicles]
                             [--only N] [--models NAME,...] [--redo]
    python tools/previews.py selftest

GAME_DIR is the game folder. INDEX.tsv is a vicerpf archive index (%LOCALAPPDATA%/vicerpf/index/*.tsv), for where each
model lives. OUT is the VicePreviews folder to fill (beside ViceMenu.asi). The models are the ones in the menu's lists
(menu/spawnlist.h). Each archive holding them is converted once with `vicerpf convert` (models to glTF) into a work
folder under OUT, then Blender draws each model (tools/previews_blender.py: 400 x 225, a three-quarter view, the
model's own textures). A picture already there is kept unless --redo. --only N stops after N models of each kind, for
a quick try. Vehicles the game has a picture of itself (menu/nativepictures.h) are skipped.

Needs Python 3.9+, vicerpf (0.3.4 or later) and Blender (tested with 5.1). It takes a while: about a second a model.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections import defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
MENU = HERE.parent / "menu"
VEH = re.compile(r"^levels\.rpf/levels/americas/vehicles/vehicles_[a-z0-9_-]+\.rpf/([a-z0-9]+)\.zft$")
PROP = re.compile(r"/levels/americas/(?:props|vegetation)/.*/([a-z0-9_]+)\.(zft|zdr)$")


def menu_models():
    """(props, vehicles) by name, from menu/spawnlist.h; the vehicles with a game picture left out."""
    text = (MENU / "spawnlist.h").read_text(encoding="utf-8")
    names = lambda part: set(re.findall(r'\{"([a-z0-9_]+)", 0x[0-9A-F]{16}ull\}', part))
    # the model arrays come before their shelf: vehicles, then props, then peds
    a, b = text.index("inline const SpawnShelf kVehicles"), text.index("inline const SpawnShelf kProps")
    vehicles, props = names(text[:a]), names(text[a:b])
    native = MENU / "nativepictures.h"
    if native.exists():  # the vehicles block names each model in a comment
        block = native.read_text(encoding="utf-8").split("vehicles[] = {", 1)[1].split("};", 1)[0]
        vehicles -= set(re.findall(r"// ([a-z0-9_]+)", block))
    return props, vehicles


def find_models(lines, kinds, want, have):
    """model -> (kind, archive path, entry name): the first archive of the index LINES that holds each wanted model of
    KINDS, leaving out those HAVE(kind, model) says are drawn already."""
    where = {}
    for line in lines:
        path = line.split("\t", 1)[0]
        m = VEH.match(path)
        kind = "vehicles" if m else None
        if not m:
            m = PROP.search(path)
            kind = "props" if m else None
        if not m or kind not in kinds or m[1] not in want[kind] or m[1] in where or have(kind, m[1]):
            continue
        archive, entry = path.rsplit("/", 1)
        where[m[1]] = (kind, archive, entry)
    return where


def selftest():
    props, vehicles = menu_models()
    assert len(props) >= 26531 and "prop_am_barrel_biohazard_01a" in props, len(props)
    assert vehicles and "seacab" not in vehicles and "dzy" in vehicles, sorted(vehicles)[:5]  # seacab has a game picture
    lines = ["levels.rpf/levels/americas/props/storage/am_barrels.rpf/prop_am_barrel_biohazard_01a.zft\t1\t2",
             "levels.rpf/levels/americas/props/storage/other.rpf/prop_am_barrel_biohazard_01a.zft\t1\t2",
             "levels.rpf/levels/americas/vehicles/vehicles_flyers.rpf/dzy.zft\t1\t2",
             "levels.rpf/levels/americas/vehicles/vehicles_flyers.rpf/seacab.zft\t1\t2",
             "levels.rpf/levels/americas/props/storage/am_barrels.rpf/not_in_the_menu.zdr\t1\t2"]
    want = {"props": props, "vehicles": vehicles}
    w = find_models(lines, ["props", "vehicles"], want, lambda k, m: False)
    assert w == {"prop_am_barrel_biohazard_01a": ("props", "levels.rpf/levels/americas/props/storage/am_barrels.rpf",
                                                  "prop_am_barrel_biohazard_01a.zft"),
                 "dzy": ("vehicles", "levels.rpf/levels/americas/vehicles/vehicles_flyers.rpf", "dzy.zft")}, w
    assert find_models(lines, ["props"], want, lambda k, m: m == "prop_am_barrel_biohazard_01a") == {}
    print(f"previews selftest: ok ({len(props)} props, {len(vehicles)} vehicles without a game picture)")
    return 0


def main():
    if sys.argv[1:] == ["selftest"]:
        return selftest()
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("game")
    ap.add_argument("index")
    ap.add_argument("out")
    ap.add_argument("--blender", default=r"C:\Program Files\Blender Foundation\Blender 5.1\blender.exe")
    ap.add_argument("--vicerpf", default="vicerpf")
    ap.add_argument("--kinds", default="props,vehicles")
    ap.add_argument("--only", type=int, default=0)
    ap.add_argument("--models", default="", help="only these models, by name, comma-separated")
    ap.add_argument("--redo", action="store_true")
    a = ap.parse_args()
    out = Path(a.out)
    props, vehicles = menu_models()
    if a.models:
        pick = set(a.models.split(","))
        props, vehicles = props & pick, vehicles & pick
    want = {"props": props, "vehicles": vehicles}
    kinds = [k for k in a.kinds.split(",") if k]
    with open(a.index, encoding="utf-8") as f:
        where = find_models(f, kinds, want, lambda kind, model: not a.redo and (out / kind / f"{model}.png").exists())
    if a.only:
        picked, per = {}, defaultdict(int)
        for model, w in sorted(where.items()):
            if per[w[0]] < a.only:
                picked[model], per[w[0]] = w, per[w[0]] + 1
        where = picked
    by_archive = defaultdict(list)
    for model, (kind, archive, entry) in where.items():
        by_archive[archive].append((model, kind, entry))
    print(f"{len(where)} models in {len(by_archive)} archives to draw")
    work = Path(tempfile.mkdtemp(prefix="glb-", dir=out if out.exists() else None))
    done = skipped = 0
    try:
        listing = []
        for archive, models in sorted(by_archive.items()):
            conv = work / str(len(listing))
            r = subprocess.run([a.vicerpf, "convert", os.path.join(a.game, archive), "-o", str(conv)],
                               capture_output=True, text=True)
            if r.returncode:
                print(f"convert failed for {archive}: {r.stderr.strip()[:200]}")
                continue
            for model, kind, entry in models:
                glb = next(conv.rglob(entry + ".glb"), None)
                if glb is None:
                    print(f"skip {model}: no glTF for {entry}")
                    skipped += 1
                    continue
                (out / kind).mkdir(parents=True, exist_ok=True)
                listing.append((glb, out / kind / f"{model}.png"))
            # Blender in batches, so a crash costs one batch and the work folder stays small
            if len(listing) >= 200 or archive == max(by_archive):
                d, s = render(a.blender, listing, work)
                done, skipped = done + d, skipped + s
                listing.clear()
                for p in work.iterdir():
                    if p.is_dir():
                        shutil.rmtree(p, ignore_errors=True)
        if listing:
            d, s = render(a.blender, listing, work)
            done, skipped = done + d, skipped + s
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"pictures written {done}, models skipped {skipped}")
    return 0


def render(blender, listing, work):
    lst = work / "list.tsv"
    lst.write_text("".join(f"{g}\t{p}\n" for g, p in listing), encoding="utf-8")
    r = subprocess.run([blender, "-b", "--factory-startup", "-P", str(HERE / "previews_blender.py"), "--", str(lst)],
                       capture_output=True, text=True)
    done = sum(1 for l in r.stdout.splitlines() if l.startswith("done "))
    for l in r.stdout.splitlines():
        if l.startswith("skip "):
            print(l)
    if done < len(listing) and r.returncode:
        print(f"blender stopped (exit {r.returncode}) after {done} of {len(listing)}")
    return done, len(listing) - done


if __name__ == "__main__":
    sys.exit(main())
