#!/usr/bin/env python3
"""Download roads and railways from Overture Maps (theme=transportation, open data on AWS S3) as GeoJSON.

Overture transportation segments come from OpenStreetMap.
Licence: ODbL 1.0 (attribution: (c) OpenStreetMap contributors, Overture Maps Foundation).

    python fetch_overture_roads.py --bbox 36.72 2.99 36.81 3.11 --out ../Data/osm/alger_roads.geojson

Properties written: overture_id, subtype (road / rail / water), class (motorway, primary,
residential, ...), subclass, name, is_bridge, is_tunnel.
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


def flag(flags, name):
    """True when a road_flags / rail_flags entry has this value (whole segment or part of it)."""
    for f in flags or []:
        if name in (f.get("values") or []):
            return True
    return False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--bbox", nargs=4, type=float, required=True, metavar=("LAT_MIN", "LON_MIN", "LAT_MAX", "LON_MAX"))
    ap.add_argument("--out", required=True)
    ap.add_argument("--release", help="e.g. 2026-11-18.0 (default: latest)")
    args = ap.parse_args()
    lat0, lon0, lat1, lon1 = args.bbox

    release = args.release or latest_release()
    print(f"Overture release {release}", flush=True)
    proxy = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy")
    kw = {"proxy_options": proxy} if proxy else {}
    fs = pafs.S3FileSystem(anonymous=True, region="us-west-2", **kw)
    dset = ds.dataset(f"{BUCKET}/release/{release}/theme=transportation/type=segment/", filesystem=fs, format="parquet")
    names = set(dset.schema.names)
    # Intersects the bbox (roads cross the edges; the tile builder clips them).
    flt = ((pc.field("bbox", "xmax") >= lon0) & (pc.field("bbox", "xmin") <= lon1) &
           (pc.field("bbox", "ymax") >= lat0) & (pc.field("bbox", "ymin") <= lat1))
    cols = [c for c in ("id", "geometry", "subtype", "class", "subclass", "names", "road_flags", "rail_flags")
            if c in names]
    t = time.time()
    tb = dset.to_table(columns=cols, filter=flt)
    print(f"  {tb.num_rows} segments read in {time.time() - t:.0f} s", flush=True)

    data = {c: tb.column(c).to_pylist() for c in cols}
    feats, by_class = [], {}
    for i in range(tb.num_rows):
        geom = wkb.loads(data["geometry"][i])
        if geom.geom_type not in ("LineString", "MultiLineString"):
            continue
        subtype = data.get("subtype", [None] * tb.num_rows)[i]
        if subtype == "water":
            continue
        cls = data.get("class", [None] * tb.num_rows)[i] or "unknown"
        nm = data.get("names", [None] * tb.num_rows)[i]
        flags = (data.get("road_flags", [None] * tb.num_rows)[i] or []) + (data.get("rail_flags", [None] * tb.num_rows)[i] or [])
        props = {"overture_id": data["id"][i], "subtype": subtype, "class": cls,
                 "subclass": data.get("subclass", [None] * tb.num_rows)[i],
                 "name": (nm or {}).get("primary"),
                 "is_bridge": flag(flags, "is_bridge"), "is_tunnel": flag(flags, "is_tunnel")}
        feats.append({"type": "Feature", "properties": props, "geometry": mapping(geom)})
        key = f"{subtype}/{cls}"
        by_class[key] = by_class.get(key, 0) + 1

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump({"type": "FeatureCollection",
                   "attribution": "(c) OpenStreetMap contributors, Overture Maps Foundation - ODbL 1.0",
                   "release": release, "features": feats}, f, ensure_ascii=False)
    print(f"Written {args.out}: {len(feats)} segments")
    for k in sorted(by_class, key=lambda k: -by_class[k]):
        print(f"  {k:30s} {by_class[k]}")


if __name__ == "__main__":
    main()
