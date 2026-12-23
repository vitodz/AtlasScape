#!/usr/bin/env python3
"""Download infrastructure from Overture Maps (theme=base: infrastructure + land_use) as GeoJSON:
piers, breakwaters, power plants, towers, ports, marinas, airports, runways...

    python fetch_overture_infrastructure.py --bbox 36.725 2.99 36.805 3.11 --out ../Data/osm/alger_infrastructure.geojson

Properties: overture_id, theme_type (infrastructure / land_use), subtype, class, name, height.
Licence: ODbL 1.0 (attribution: (c) OpenStreetMap contributors, Overture Maps Foundation).
Needs: pyarrow, shapely.
"""
import argparse
import json
import os
import time

import pyarrow.compute as pc
import pyarrow.dataset as ds
import pyarrow.fs as pafs
from shapely import wkb
from shapely.geometry import mapping

from fetch_overture_buildings import BUCKET, latest_release

# (type, subtype or None, class or None): what is kept.
KEEP = [
    ("infrastructure", None, "pier"), ("infrastructure", None, "breakwater"), ("infrastructure", None, "quay"),
    ("infrastructure", None, "dock"), ("infrastructure", None, "plant"), ("infrastructure", None, "substation"),
    ("infrastructure", None, "communication_tower"), ("infrastructure", None, "lighthouse"),
    ("infrastructure", None, "storage_tank"), ("infrastructure", "airport", None), ("infrastructure", None, "runway"),
    ("infrastructure", None, "taxiway"), ("infrastructure", None, "apron"), ("infrastructure", None, "helipad"),
    ("land_use", None, "port"), ("land_use", None, "harbour"), ("land_use", None, "marina"),
    ("land_use", None, "naval_base"), ("land_use", None, "aerodrome"), ("land_use", None, "airfield"),
]


def kept(typ, subtype, cls):
    return any(t == typ and (s is None or s == subtype) and (c is None or c == cls) for t, s, c in KEEP)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bbox", nargs=4, type=float, required=True, metavar=("LAT_MIN", "LON_MIN", "LAT_MAX", "LON_MAX"))
    ap.add_argument("--out", required=True)
    ap.add_argument("--release")
    args = ap.parse_args()
    lat0, lon0, lat1, lon1 = args.bbox
    release = args.release or latest_release()
    print(f"Overture release {release}", flush=True)
    proxy = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy")
    kw = {"proxy_options": proxy} if proxy else {}
    fs = pafs.S3FileSystem(anonymous=True, region="us-west-2", **kw)
    flt = ((pc.field("bbox", "xmax") >= lon0) & (pc.field("bbox", "xmin") <= lon1) &
           (pc.field("bbox", "ymax") >= lat0) & (pc.field("bbox", "ymin") <= lat1))
    feats, counts = [], {}
    for typ in ("infrastructure", "land_use"):
        dset = ds.dataset(f"{BUCKET}/release/{release}/theme=base/type={typ}/", filesystem=fs, format="parquet")
        cols = [c for c in ("id", "geometry", "subtype", "class", "names", "height") if c in dset.schema.names]
        t = time.time()
        tb = dset.to_table(columns=cols, filter=flt)
        print(f"  {typ}: {tb.num_rows} features read in {time.time() - t:.0f} s", flush=True)
        data = {c: tb.column(c).to_pylist() for c in cols}
        for i in range(tb.num_rows):
            sub, cls = data["subtype"][i], data["class"][i]
            if not kept(typ, sub, cls):
                continue
            nm = data["names"][i] or {}
            props = {"overture_id": data["id"][i], "theme_type": typ, "subtype": sub, "class": cls,
                     "name": nm.get("primary")}
            if "height" in data and data["height"][i] is not None:
                props["height"] = float(data["height"][i])
            feats.append({"type": "Feature", "properties": props, "geometry": mapping(wkb.loads(data["geometry"][i]))})
            counts[f"{typ}/{sub}/{cls}"] = counts.get(f"{typ}/{sub}/{cls}", 0) + 1
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump({"type": "FeatureCollection",
                   "attribution": "(c) OpenStreetMap contributors, Overture Maps Foundation - ODbL 1.0",
                   "release": release, "features": feats}, f, ensure_ascii=False)
    print(f"Written {args.out}: {len(feats)} features")
    for k in sorted(counts, key=lambda k: -counts[k]):
        print(f"  {k:45s} {counts[k]}")


if __name__ == "__main__":
    main()
