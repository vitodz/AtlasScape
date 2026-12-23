#!/usr/bin/env python3
"""Add radio coverage layers to an AtlasScape tile pack, so the 3D viewers can drape them.

    python build_coverage_layers.py --results ../Data/results/alger_demo --pack ../Data/tilepack/alger

Reads rsrp.bil, sinr.bil, best_server.bil and sectors_report.csv written by "atlasscape coverage"
and writes, for the area of the pack only:
  coverage/<layer>.png    8-bit codes, row 0 = north, 0 = no service
  coverage/coverage.json  grid, layers, legend, and how to read a code:
     value = offset + code * scale      (rsrp in dBm, sinr in dB)
     sector = sectors[code - 1]         (best_server)
Also adds "coverage": "coverage/coverage.json" to georef.json.
Needs: numpy, pillow.
"""
import argparse
import colorsys
import csv
import json
import os

import numpy as np
from PIL import Image

# Same classes as rsrpLegend() / sinrLegend() in Core/src/image.cpp (highest first).
RSRP = [(-75, (0, 97, 0), ">= -75 dBm"), (-85, (0, 170, 0), "-85 .. -75 dBm"),
        (-95, (170, 220, 0), "-95 .. -85 dBm"), (-105, (255, 200, 0), "-105 .. -95 dBm"),
        (-115, (255, 110, 0), "-115 .. -105 dBm"), (-125, (220, 0, 0), "-125 .. -115 dBm"),
        (None, (120, 0, 60), "< -125 dBm")]
SINR = [(20, (0, 97, 0), ">= 20 dB"), (13, (0, 170, 0), "13 .. 20 dB"), (5, (170, 220, 0), "5 .. 13 dB"),
        (0, (255, 200, 0), "0 .. 5 dB"), (-3, (255, 110, 0), "-3 .. 0 dB"), (None, (220, 0, 0), "< -3 dB")]
# id, label, unit, offset, scale, legend
VALUE_LAYERS = [("rsrp", "Niveau RSRP", "dBm", -150.5, 0.5, RSRP), ("sinr", "Rapport SINR", "dB", -30.25, 0.25, SINR)]


def read_bil(path):
    """Returns (array, header dict) of a single-band BIL written by AtlasScape Core."""
    hdr = {}
    with open(os.path.splitext(path)[0] + ".hdr", encoding="ascii") as f:
        for line in f:
            parts = line.split()
            if len(parts) >= 2:
                hdr[parts[0].upper()] = parts[1]
    kind = {("32", "FLOAT"): "<f4", ("16", "SIGNEDINT"): "<i2"}[(hdr["NBITS"], hdr["PIXELTYPE"])]
    data = np.fromfile(path, dtype=kind).reshape(int(hdr["NROWS"]), int(hdr["NCOLS"]))
    return data, hdr


def pack_window(geo, hdr):
    """Rows / columns of the raster that touch the pack, and the grid in pack coordinates."""
    proj = geo["projection"]
    zone, hemi = int(hdr.get("ATLASSCAPE_UTM_ZONE", 0)), hdr.get("ATLASSCAPE_UTM_HEMISPHERE", "N")
    if zone != proj["zone"] or hemi != proj["hemisphere"]:
        raise SystemExit(f"UTM zone mismatch: results {zone}{hemi}, pack {proj['zone']}{proj['hemisphere']}")
    res = float(hdr["XDIM"])
    # ULXMAP / ULYMAP are the centre of the upper-left pixel.
    west = float(hdr["ULXMAP"]) - res / 2 - proj["origin_easting"]
    north = float(hdr["ULYMAP"]) + res / 2 - proj["origin_northing"]
    min_e = min(t["min_e"] for t in geo["tiles"])
    min_n = min(t["min_n"] for t in geo["tiles"])
    max_e = max(t["min_e"] + t["size_m"] for t in geo["tiles"])
    max_n = max(t["min_n"] + t["size_m"] for t in geo["tiles"])
    c0 = max(0, int(np.floor((min_e - west) / res)))
    c1 = min(int(hdr["NCOLS"]), int(np.ceil((max_e - west) / res)))
    r0 = max(0, int(np.floor((north - max_n) / res)))
    r1 = min(int(hdr["NROWS"]), int(np.ceil((north - min_n) / res)))
    if c0 >= c1 or r0 >= r1:
        raise SystemExit("The coverage results do not overlap the tile pack.")
    grid = {"min_e": west + c0 * res, "min_n": north - r1 * res, "res_m": res,
            "cols": c1 - c0, "rows": r1 - r0, "row0": "north"}
    return (slice(r0, r1), slice(c0, c1)), grid


def encode(values, nodata, offset, scale):
    """Values to codes 1..255; 0 where there is no service."""
    ok = np.isfinite(values) & (values != nodata)
    codes = np.zeros(values.shape, np.uint8)
    codes[ok] = np.clip(np.rint((values[ok] - offset) / scale), 1, 255).astype(np.uint8)
    return codes


def server_color(i):
    """Same hues as writeBestServerPng() in Core."""
    return [int(c * 255) for c in colorsys.hsv_to_rgb((i * 137.508 % 360) / 360, 0.75, 0.95)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--results", required=True, help="output folder of 'atlasscape coverage'")
    ap.add_argument("--pack", required=True, help="tile pack folder (with georef.json)")
    args = ap.parse_args()

    georef_path = os.path.join(args.pack, "georef.json")
    with open(georef_path, encoding="utf-8") as f:
        geo = json.load(f)
    out = os.path.join(args.pack, "coverage")
    os.makedirs(out, exist_ok=True)

    layers, grid = [], None

    def add(name, codes, window_grid, info):
        nonlocal grid
        if grid is not None and grid != window_grid:
            raise SystemExit(f"{name}.bil is not on the same grid as the other results.")
        grid = window_grid
        Image.fromarray(codes, "L").save(os.path.join(out, name + ".png"), optimize=True)
        layers.append({"id": name, "file": f"coverage/{name}.png", **info})
        print(f"{name:12s} {codes.shape[1]} x {codes.shape[0]}, {100 * np.mean(codes > 0):.1f} % covered")

    for name, label, unit, offset, scale, legend in VALUE_LAYERS:
        data, hdr = read_bil(os.path.join(args.results, name + ".bil"))
        window, g = pack_window(geo, hdr)
        add(name, encode(data[window], float(hdr["NODATA"]), offset, scale), g, {
            "label": label, "unit": unit, "offset": offset, "scale": scale,
            "legend": [{"min": m if m is not None else -1000, "color": list(c), "label": t} for m, c, t in legend]})

    data, hdr = read_bil(os.path.join(args.results, "best_server.bil"))
    window, g = pack_window(geo, hdr)
    servers = data[window].astype(int)
    with open(os.path.join(args.results, "sectors_report.csv"), encoding="utf-8") as f:
        names = [row["sector"] for row in csv.DictReader(f)]
    if len(names) > 255:
        raise SystemExit("best_server: more than 255 sectors does not fit in an 8-bit layer.")
    add("best_server", np.where(servers >= 0, servers + 1, 0).astype(np.uint8), g, {
        "label": "Meilleur serveur",
        "sectors": [{"name": n, "color": server_color(i)} for i, n in enumerate(names)]})

    with open(os.path.join(out, "coverage.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"format": "AtlasScape coverage 1", "grid": grid, "layers": layers}, f, indent=1)
        f.write("\n")
    geo["coverage"] = "coverage/coverage.json"
    with open(georef_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(geo, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print("Written", out)


if __name__ == "__main__":
    main()
