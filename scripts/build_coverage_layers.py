#!/usr/bin/env python3
"""Add radio coverage layers to an AtlasScape tile pack, so the 3D viewers can drape them.

    python build_coverage_layers.py --results ../Data/results/alger_demo --pack ../Data/tilepack/alger

Reads rsrp.bil, sinr.bil, best_server.bil, handover.bil, second_server.bil and sectors_report.csv
written by "atlasscape coverage"
and writes, for the area of the pack only:
  coverage/<layer>.png    8-bit codes, row 0 = north, 0 = no service
  coverage/coverage.json  grid, layers, legend, and how to read a code:
     value = offset + code * scale      (rsrp in dBm, sinr in dB)
     sector = sectors[code - 1]         (best_server)
     handover = level of the best cell minus the next one on the same frequency, in dB;
                code 255 = no other cell
  coverage/second_server.png  that next cell, coded like best_server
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
# Within 3 dB (a usual A3 offset) either cell can serve the phone.
HANDOVER_DB = 3
HANDOVER = [(6, (70, 130, 180), ">= 6 dB, one clear cell"), (HANDOVER_DB, (255, 200, 0), "3 .. 6 dB, near a handover"),
            (None, (214, 0, 140), "< 3 dB, handover zone")]
# id, label, unit, offset, scale, legend
VALUE_LAYERS = [("rsrp", "RSRP level", "dBm", -150.5, 0.5, RSRP), ("sinr", "SINR ratio", "dB", -30.25, 0.25, SINR)]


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


def oklab(rgb):
    """Colours 0..1 to OKLab, where a distance is close to the difference the eye sees."""
    rgb = np.asarray(rgb, float)
    lin = np.where(rgb <= 0.04045, rgb / 12.92, ((rgb + 0.055) / 1.055) ** 2.4)
    lms = np.cbrt(lin @ np.array([[0.4122, 0.2119, 0.0883], [0.5363, 0.6807, 0.2817], [0.0515, 0.1074, 0.6300]]))
    return lms @ np.array([[0.2105, 1.9780, 0.0259], [0.7936, -2.4286, 0.7828], [-0.0041, 0.4506, -0.8087]])


def palette(size):
    """Vivid colours, each one as far as possible from the others."""
    rgb = np.array([colorsys.hsv_to_rgb(h / 72, s, v) for h in range(72) for s in (0.4, 0.62, 0.85) for v in (0.55, 0.78, 0.96)])
    lab = oklab(rgb)
    keep = (np.hypot(lab[:, 1], lab[:, 2]) > 0.08) & (lab[:, 0] > 0.42)   # not grey, not nearly black
    rgb, lab = rgb[keep], lab[keep]
    chosen = [int(np.argmax(lab[:, 1]))]
    gap = np.linalg.norm(lab - lab[chosen[0]], axis=1)
    while len(chosen) < size:
        chosen.append(int(np.argmax(gap)))
        gap = np.minimum(gap, np.linalg.norm(lab - lab[chosen[-1]], axis=1))
    return rgb[chosen], lab[chosen]


def server_colors(servers, count):
    """One colour per sector. Sectors that touch on the map get very different ones."""
    border = np.zeros((count, count))
    for a, b in ((servers[1:], servers[:-1]), (servers[:, 1:], servers[:, :-1])):
        side = (a != b) & (a >= 0) & (b >= 0)
        np.add.at(border, (a[side], b[side]), 1)
    border += border.T
    touch = np.sqrt(border / max(border.max(), 1)) + 0.02   # long borders matter most, the rest a little
    np.fill_diagonal(touch, 0)
    rgb, lab = palette(max(3, min(count, 24)))
    clash = 1 / (np.linalg.norm(lab[:, None] - lab[None], axis=2) ** 2 + 0.002)
    use = np.arange(count) % len(rgb)
    for _ in range(50):
        changed = False
        for i in range(count):
            cost = touch[i] @ clash[use]          # cost of every colour for sector i
            if count > len(rgb):                  # more sectors than colours: some are used twice
                best = int(np.argmin(cost))
                if cost[best] < cost[use[i]] - 1e-9:
                    use[i], changed = best, True
                continue
            for j in range(i + 1, count):         # exchange the colours of two sectors
                a, b = clash[use[i]][use], clash[use[j]][use]
                gain = (touch[i] - touch[j]) @ (b - a) - (touch[i, j] * (clash[use[j], use[j]] + clash[use[i], use[i]] - 2 * clash[use[i], use[j]]))
                if gain < -1e-9:
                    use[i], use[j], changed = use[j], use[i], True
        if not changed:
            break
    return [[int(round(255 * c)) for c in rgb[k]] for k in use]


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
        "label": "Best server",
        "sectors": [{"name": n, "color": c} for n, c in zip(names, server_colors(servers, len(names)))]})

    data, hdr = read_bil(os.path.join(args.results, "handover.bil"))
    window, g = pack_window(geo, hdr)
    add("handover", encode(data[window], float(hdr["NODATA"]), -0.25, 0.25), g, {
        "label": "Handover zones", "unit": "dB", "offset": -0.25, "scale": 0.25, "alone": 255,
        "legend": [{"min": m if m is not None else -1000, "color": list(c), "label": t} for m, c, t in HANDOVER]})
    data, hdr = read_bil(os.path.join(args.results, "second_server.bil"))
    window, g = pack_window(geo, hdr)
    if g != grid:
        raise SystemExit("second_server.bil is not on the same grid as the other results.")
    second = np.where(data[window] >= 0, data[window].astype(int) + 1, 0).astype(np.uint8)
    Image.fromarray(second, "L").save(os.path.join(out, "second_server.png"), optimize=True)
    handover = {"margin_db": HANDOVER_DB, "second_server": "coverage/second_server.png"}

    with open(os.path.join(out, "coverage.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({"format": "AtlasScape coverage 1", "grid": grid, "layers": layers, "handover": handover}, f, indent=1)
        f.write("\n")
    geo["coverage"] = "coverage/coverage.json"
    with open(georef_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(geo, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print("Written", out)


if __name__ == "__main__":
    main()
