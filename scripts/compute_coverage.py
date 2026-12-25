#!/usr/bin/env python3
"""Compute the coverage of an AtlasScape map again, with every propagation model, and drape it on the map.

    python scripts/compute_coverage.py Unreal/AtlasScape/Content/TilePack/tlemcen

Reads the sites and the options of the map (coverage/compute.json, written by build_area.py) and
changes only its coverage/ folder. Use it after an update of the engine; build_area.py calls it too.
Needs: numpy, pillow and the compiled engine (see README).
"""
import argparse
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATHS = ("dem", "clutter", "clutter-table", "sites", "antennas")


def find_engine(explicit=None):
    names = [explicit] if explicit else [os.path.join(ROOT, d, n) for d in ("build", "Core/build")
                                         for n in ("Release/atlasscape.exe", "atlasscape.exe", "atlasscape")]
    for n in names:
        if os.path.isfile(n):
            return os.path.abspath(n)
    sys.exit("AtlasScape engine not found. Compile it first (see README) or use --engine PATH.")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack", help="map folder (with georef.json)")
    ap.add_argument("--engine", help="path of the atlasscape program (default: found in build/)")
    args = ap.parse_args()
    engine, pack = find_engine(args.engine), os.path.abspath(args.pack)
    with open(os.path.join(pack, "coverage", "compute.json"), encoding="utf-8") as f:
        options = json.load(f)
    for k in PATHS:
        if k in options:
            options[k] = os.path.normpath(os.path.join(pack, options[k]))
    listed = subprocess.run([engine, "models"], capture_output=True, text=True, encoding="utf-8")
    if listed.returncode:
        sys.exit("The engine is too old: compile it again (see README).")
    models = [dict(zip(("id", "label", "note", "listed"), line.split("\t"))) for line in listed.stdout.splitlines() if line]
    # The model of the map comes first, then the others of the list.
    main_id = options.pop("model", "spm").lower()
    env = options.pop("hata-env", None)
    if main_id in ("hata", "cost231"):
        main_id = f"hata-{env}" if env and env != "urban" else "hata"
    main_id = "fspl" if main_id == "freespace" else main_id
    first = [m for m in models if m["id"] == main_id] or sys.exit(f"Unknown propagation model: {main_id}")
    results = os.path.join(ROOT, "Data", "results", os.path.basename(pack))
    os.makedirs(results, exist_ok=True)
    index = []
    for m in first + [m for m in models if m["listed"] == "1" and m["id"] != main_id]:
        print(f"\n> {m['label']}", flush=True)
        out = os.path.join(results, m["id"])
        cmd = [engine, "coverage", "--model", m["id"], *(x for k, v in options.items() for x in ("--" + k, str(v))), "--out", out]
        if subprocess.run(cmd).returncode:
            sys.exit(f"Failed: {m['label']}")
        index.append({"id": m["id"], "label": m["label"], "note": m["note"], "results": out})
    path = os.path.join(results, "models.json")
    with open(path, "w", encoding="utf-8") as f:
        json.dump(index, f, indent=1)
    print(flush=True)
    layers = [sys.executable, os.path.join(ROOT, "scripts", "build_coverage_layers.py"), "--models", path, "--pack", pack]
    sys.exit(subprocess.run(layers).returncode)


if __name__ == "__main__":
    main()
