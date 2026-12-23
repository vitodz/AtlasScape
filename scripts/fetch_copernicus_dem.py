#!/usr/bin/env python3
"""Download Copernicus DEM GLO-30 tiles (public, free) and export a BIL for AtlasScape.

Example (Algiers area):
    python fetch_copernicus_dem.py --bbox 36.55 2.80 36.90 3.30 --out ../Data/dem/alger_dem

Writes <out>.bil + <out>.hdr (float32, WGS84 geographic, ~30 m).
Needs: numpy, pillow.  Tiles are cached in --cache (default: ./dem_cache).
Source: https://copernicus-dem-30m.s3.amazonaws.com (ESA / Airbus, free licence).
"""
import argparse
import math
import os
import sys
import urllib.request

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None
BASE = "https://copernicus-dem-30m.s3.amazonaws.com"


def tile_name(lat, lon):
    ns = "N" if lat >= 0 else "S"
    ew = "E" if lon >= 0 else "W"
    return f"Copernicus_DSM_COG_10_{ns}{abs(lat):02d}_00_{ew}{abs(lon):03d}_00_DEM"


def fetch_tile(lat, lon, cache):
    name = tile_name(lat, lon)
    path = os.path.join(cache, name + ".tif")
    if not os.path.exists(path):
        url = f"{BASE}/{name}/{name}.tif"
        print(f"  downloading {name} ...", flush=True)
        try:
            urllib.request.urlretrieve(url, path + ".part")
        except Exception as exc:  # sea tiles do not exist
            print(f"  (no tile: {exc})")
            return None
        os.replace(path + ".part", path)
    return np.array(Image.open(path), dtype=np.float32)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bbox", nargs=4, type=float, required=True, metavar=("LAT_MIN", "LON_MIN", "LAT_MAX", "LON_MAX"))
    ap.add_argument("--out", required=True, help="output path without extension")
    ap.add_argument("--cache", default="dem_cache")
    args = ap.parse_args()

    lat_min, lon_min, lat_max, lon_max = args.bbox
    if lat_min >= lat_max or lon_min >= lon_max:
        sys.exit("bbox must be LAT_MIN LON_MIN LAT_MAX LON_MAX")
    os.makedirs(args.cache, exist_ok=True)
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)

    # Copernicus tiles: 1x1 degree, 3600 px wide below 50 deg latitude.
    res = 1.0 / 3600.0
    ncols = int(round((lon_max - lon_min) / res))
    nrows = int(round((lat_max - lat_min) / res))
    out = np.full((nrows, ncols), -9999.0, dtype=np.float32)

    for tlat in range(math.floor(lat_min), math.ceil(lat_max)):
        for tlon in range(math.floor(lon_min), math.ceil(lon_max)):
            tile = fetch_tile(tlat, tlon, args.cache)
            if tile is None:
                continue
            th, tw = tile.shape
            if tw != 3600 or th != 3600:
                print(f"  warning: tile {tlat},{tlon} is {tw}x{th}, resampling not implemented - skipped")
                continue
            # Pixel (i, j) centre: lat = tlat+1 - (i+0.5)/3600, lon = tlon + (j+0.5)/3600
            for_rows = np.arange(nrows)
            lat_c = lat_max - (for_rows + 0.5) * res
            ti = np.floor((tlat + 1 - lat_c) * 3600).astype(int)
            rmask = (ti >= 0) & (ti < th)
            lon_c = lon_min + (np.arange(ncols) + 0.5) * res
            tj = np.floor((lon_c - tlon) * 3600).astype(int)
            cmask = (tj >= 0) & (tj < tw)
            if rmask.any() and cmask.any():
                out[np.ix_(for_rows[rmask], np.nonzero(cmask)[0])] = tile[np.ix_(ti[rmask], tj[cmask])]

    out.astype("<f4").tofile(args.out + ".bil")
    with open(args.out + ".hdr", "w") as h:
        h.write("BYTEORDER I\nLAYOUT BIL\n")
        h.write(f"NROWS {nrows}\nNCOLS {ncols}\nNBANDS 1\nNBITS 32\nPIXELTYPE FLOAT\n")
        h.write(f"ULXMAP {lon_min + res / 2:.10f}\nULYMAP {lat_max - res / 2:.10f}\n")
        h.write(f"XDIM {res:.12f}\nYDIM {res:.12f}\nNODATA -9999\n")
        h.write("ATLASSCAPE_CRS GEOGRAPHIC\n")
    valid = out[out > -9999]
    print(f"Written {args.out}.bil  {ncols}x{nrows}  height {valid.min():.0f}..{valid.max():.0f} m")


if __name__ == "__main__":
    main()
