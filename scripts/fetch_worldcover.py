#!/usr/bin/env python3
"""Extract ESA WorldCover 10 m land cover (free, CC-BY 4.0) as an AtlasScape clutter BIL.

    python fetch_worldcover.py --bbox 36.60 2.85 36.85 3.25 --out ../Data/clutter/alger_clutter

Writes <out>.bil/.hdr (uint8 class codes, WGS84 geographic, ~10 m).
Only the needed blocks are read over HTTP (Cloud Optimized GeoTIFF), so a city
costs a few MB. Use with samples/clutter/worldcover_classes.csv as clutter table.
Needs: numpy, rasterio.
Source: ESA WorldCover 2021 v200 - https://esa-worldcover.org (attribution required).
"""
import argparse
import math
import os

import numpy as np
import rasterio
from rasterio.windows import from_bounds

URL = "https://esa-worldcover.s3.eu-central-1.amazonaws.com/v200/2021/map/ESA_WorldCover_10m_2021_v200_{tile}_Map.tif"
RES = 1.0 / 12000.0  # 10 m class grid (3 deg / 36000 px)


def tile_name(lat3, lon3):
    return f"{'N' if lat3 >= 0 else 'S'}{abs(lat3):02d}{'E' if lon3 >= 0 else 'W'}{abs(lon3):03d}"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bbox", nargs=4, type=float, required=True, metavar=("LAT_MIN", "LON_MIN", "LAT_MAX", "LON_MAX"))
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    lat_min, lon_min, lat_max, lon_max = args.bbox

    ncols = int(round((lon_max - lon_min) / RES))
    nrows = int(round((lat_max - lat_min) / RES))
    out = np.zeros((nrows, ncols), dtype=np.uint8)  # 0 = no data

    for lat3 in range(3 * math.floor(lat_min / 3), int(math.ceil(lat_max / 3)) * 3, 3):
        for lon3 in range(3 * math.floor(lon_min / 3), int(math.ceil(lon_max / 3)) * 3, 3):
            t_lat0, t_lat1 = max(lat_min, lat3), min(lat_max, lat3 + 3)
            t_lon0, t_lon1 = max(lon_min, lon3), min(lon_max, lon3 + 3)
            if t_lat0 >= t_lat1 or t_lon0 >= t_lon1:
                continue
            name = tile_name(lat3, lon3)
            print(f"  reading {name} window ...", flush=True)
            try:
                with rasterio.open(URL.format(tile=name)) as src:
                    win = from_bounds(t_lon0, t_lat0, t_lon1, t_lat1, src.transform).round_offsets().round_lengths()
                    data = src.read(1, window=win)
            except rasterio.errors.RasterioIOError as exc:
                print(f"  (no tile {name}: {exc})")
                continue
            r0 = int(round((lat_max - t_lat1) / RES))
            c0 = int(round((t_lon0 - lon_min) / RES))
            h = min(data.shape[0], nrows - r0)
            w = min(data.shape[1], ncols - c0)
            out[r0:r0 + h, c0:c0 + w] = data[:h, :w]

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    out.tofile(args.out + ".bil")
    with open(args.out + ".hdr", "w") as f:
        f.write("BYTEORDER I\nLAYOUT BIL\n")
        f.write(f"NROWS {nrows}\nNCOLS {ncols}\nNBANDS 1\nNBITS 8\nPIXELTYPE UNSIGNEDINT\n")
        f.write(f"ULXMAP {lon_min + RES / 2:.10f}\nULYMAP {lat_max - RES / 2:.10f}\n")
        f.write(f"XDIM {RES:.12f}\nYDIM {RES:.12f}\nNODATA 0\nATLASSCAPE_CRS GEOGRAPHIC\n")
    codes, counts = np.unique(out, return_counts=True)
    print(f"Written {args.out}.bil  {ncols}x{nrows}")
    for c, n in zip(codes, counts):
        print(f"  class {c:3d}: {100.0 * n / out.size:5.1f} %")


if __name__ == "__main__":
    main()
