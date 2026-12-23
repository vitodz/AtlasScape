#!/usr/bin/env python3
"""Quick 2D preview: a coverage PNG blended over a hill-shaded DEM, with site markers.

    python preview_coverage.py --results ../Data/results/alger_demo --dem ../Data/dem/alger_dem \
        --sites ../samples/alger_demo/sites.csv --layer rsrp --out preview_rsrp.png

The coverage grid is UTM; positions are interpolated from the WGS84 corners in
bounds.json (accurate enough for a preview over a few tens of km).
Needs: numpy, pillow.
"""
import argparse
import csv
import json

import numpy as np
from PIL import Image, ImageDraw


def read_hdr(path):
    kv = {}
    with open(path) as f:
        for line in f:
            parts = line.split()
            if len(parts) >= 2:
                kv[parts[0].upper()] = parts[1]
    return kv


def load_dem(base):
    h = read_hdr(base + ".hdr")
    rows, cols = int(h["NROWS"]), int(h["NCOLS"])
    dtype = {"32": "<f4", "16": "<i2"}[h.get("NBITS", "32")]
    data = np.fromfile(base + ".bil", dtype=dtype).reshape(rows, cols).astype(np.float32)
    return data, float(h["ULXMAP"]), float(h["ULYMAP"]), float(h["XDIM"]), float(h["YDIM"])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--results", required=True)
    ap.add_argument("--dem", required=True, help="DEM path without extension (geographic BIL)")
    ap.add_argument("--sites")
    ap.add_argument("--layer", default="rsrp")
    ap.add_argument("--out", required=True)
    ap.add_argument("--max-width", type=int, default=1400)
    args = ap.parse_args()

    with open(f"{args.results}/bounds.json") as f:
        b = json.load(f)
    cols, rows = b["cols"], b["rows"]
    c = b["corners_wgs84"]
    ul, ur, lr, ll = (np.array(c[k]) for k in ("upper_left", "upper_right", "lower_right", "lower_left"))

    # Bilinear interpolation of lat/lon for every coverage pixel centre.
    u = (np.arange(cols) + 0.5) / cols
    v = (np.arange(rows) + 0.5) / rows
    U, V = np.meshgrid(u, v)
    top = ul[None, None, :] * (1 - U[..., None]) + ur[None, None, :] * U[..., None]
    bot = ll[None, None, :] * (1 - U[..., None]) + lr[None, None, :] * U[..., None]
    latlon = top * (1 - V[..., None]) + bot * V[..., None]

    dem, ulx, uly, xdim, ydim = load_dem(args.dem)
    ci = np.clip(np.round((latlon[..., 1] - ulx) / xdim).astype(int), 0, dem.shape[1] - 1)
    ri = np.clip(np.round((uly - latlon[..., 0]) / ydim).astype(int), 0, dem.shape[0] - 1)
    z = dem[ri, ci]
    z[z < -1000] = 0

    # Hillshade on the UTM grid (pixel size from bounds.json).
    res = b["resolution_m"]
    gy, gx = np.gradient(z, res)
    slope = np.arctan(np.hypot(gx, gy))
    aspect = np.arctan2(-gx, gy)
    az, alt = np.radians(315), np.radians(45)
    shade = np.cos(alt) * np.cos(slope) + np.sin(alt) * np.sin(slope) * np.cos(az - aspect)
    shade = np.clip(shade, 0, 1)
    grey = (60 + shade * 195).astype(np.uint8)
    sea = z <= 0.5
    base = np.stack([grey, grey, grey], axis=-1)
    base[sea] = (170, 200, 230)
    img = Image.fromarray(base, "RGB").convert("RGBA")

    cov = Image.open(f"{args.results}/{args.layer}.png").convert("RGBA")
    a = np.array(cov)
    a[..., 3] = (a[..., 3].astype(np.float32) * 0.65).astype(np.uint8)
    img.alpha_composite(Image.fromarray(a, "RGBA"))

    if args.sites:
        draw = ImageDraw.Draw(img)
        seen = set()
        with open(args.sites) as f:
            rows_csv = [r for r in csv.reader(l for l in f if not l.startswith("#"))]
        hdr = [h.strip().lower() for h in rows_csv[0]]
        for r in rows_csv[1:]:
            d = dict(zip(hdr, r))
            if d["site"] in seen:
                continue
            seen.add(d["site"])
            lat, lon = float(d["lat"]), float(d["lon"])
            dist = (latlon[..., 0] - lat) ** 2 + (latlon[..., 1] - lon) ** 2
            py, px = np.unravel_index(np.argmin(dist), dist.shape)
            draw.ellipse([px - 6, py - 6, px + 6, py + 6], fill=(20, 20, 20, 255), outline=(255, 255, 255, 255), width=2)
            draw.text((px + 9, py - 7), d["site"], fill=(0, 0, 0, 255))

    if img.width > args.max_width:
        img = img.resize((args.max_width, int(img.height * args.max_width / img.width)), Image.LANCZOS)
    img.convert("RGB").save(args.out)
    print("Written", args.out)


if __name__ == "__main__":
    main()
