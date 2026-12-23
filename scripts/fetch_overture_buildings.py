#!/usr/bin/env python3
"""Download building footprints from Overture Maps (open data on AWS S3) as GeoJSON.

Overture "buildings" merges OpenStreetMap with Microsoft and Google open
building footprints, with height / number of floors when known.
Licence: ODbL 1.0 (attribution: (c) OpenStreetMap contributors, Overture Maps Foundation).

    python fetch_overture_buildings.py --bbox 36.60 2.85 36.85 3.25 --out ../Data/osm/alger_buildings.geojson

The output has the same properties as extract_osm_buildings.py (height,
building:levels, building) so build_tile_pack.py can use either.
Needs: pyarrow, shapely.  Only the row groups intersecting the bbox are read.
"""
import argparse
import json
import os
import time
import urllib.request

import pyarrow.compute as pc
import pyarrow.dataset as ds
import pyarrow.fs as pafs
from shapely import wkb
from shapely.geometry import mapping

BUCKET = "overturemaps-us-west-2"
HOST = f"https://{BUCKET}.s3.us-west-2.amazonaws.com"


def latest_release():
    with urllib.request.urlopen(f"{HOST}/?list-type=2&prefix=release/&delimiter=/", timeout=60) as r:
        xml = r.read().decode()
    rel = sorted(p.split("/")[1] for p in xml.split("<Prefix>")[1:] if p.startswith("release/2"))
    return rel[-1].split("<")[0]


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
    dset = ds.dataset(f"{BUCKET}/release/{release}/theme=buildings/type=building/", filesystem=fs, format="parquet")
    flt = ((pc.field("bbox", "xmin") >= lon0) & (pc.field("bbox", "xmax") <= lon1) &
           (pc.field("bbox", "ymin") >= lat0) & (pc.field("bbox", "ymax") <= lat1))
    t = time.time()
    tb = dset.to_table(columns=["id", "geometry", "height", "num_floors", "class", "subtype", "names", "sources"], filter=flt)
    print(f"  {tb.num_rows} buildings read in {time.time() - t:.0f} s", flush=True)

    feats = []
    cols = {c: tb.column(c).to_pylist() for c in ("id", "geometry", "height", "num_floors", "class", "subtype", "names", "sources")}
    for i in range(tb.num_rows):
        geom = wkb.loads(cols["geometry"][i])
        if geom.geom_type not in ("Polygon", "MultiPolygon"):
            continue
        props = {"overture_id": cols["id"][i], "building": cols["class"][i] or "yes"}
        if cols["subtype"][i]:
            props["subtype"] = cols["subtype"][i]
        nm = cols["names"][i]
        if nm and nm.get("primary"):
            props["name"] = nm["primary"]
        if cols["height"][i] is not None:
            props["height"] = round(float(cols["height"][i]), 2)
        if cols["num_floors"][i] is not None:
            props["building:levels"] = int(cols["num_floors"][i])
        src = cols["sources"][i]
        if src:
            props["source"] = src[0].get("dataset")
        feats.append({"type": "Feature", "properties": props, "geometry": mapping(geom)})

    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump({"type": "FeatureCollection",
                   "attribution": "(c) OpenStreetMap contributors, Overture Maps Foundation - ODbL 1.0",
                   "release": release, "features": feats}, f, ensure_ascii=False)
    with_h = sum(1 for ft in feats if "height" in ft["properties"] or "building:levels" in ft["properties"])
    by_src = {}
    for ft in feats:
        s = ft["properties"].get("source")
        by_src[s] = by_src.get(s, 0) + 1
    print(f"Written {args.out}: {len(feats)} buildings, {with_h} with height/levels, sources {by_src}")


if __name__ == "__main__":
    main()
