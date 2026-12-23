#!/usr/bin/env python3
"""(Re)build the building tiles of an existing AtlasScape tile pack, with an index per building.

    python build_building_tiles.py --pack ../Data/tilepack/alger --buildings ../Data/osm/alger_buildings.geojson

For each tile:
  buildings/<tile>.glb   grey boxes of the tile, one mesh, buildings one after the other
  buildings/<tile>.json  one row per building: which triangles are its own + its attributes
     {"fields": [...], "rows": [[...], ...]}  fields = id, class, source, height_m, height_known,
     levels, base_m, e, n, tri0, ntri   (e, n = centre in local metres; tri0/ntri = triangle range)
georef.json: "buildings", "building_index" and "building_count" of each tile are updated.
The base of a building is the lowest ground point under its footprint, from the pack's terrain.
Needs: numpy, pyproj, mapbox_earcut.
"""
import argparse
import json
import os

import mapbox_earcut as earcut
import numpy as np
from pyproj import Transformer

from build_road_tiles import Ground
from build_tile_pack import building_height, extrude, write_glb

FIELDS = ["id", "class", "source", "height_m", "height_known", "levels", "base_m", "e", "n", "tri0", "ntri"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pack", required=True)
    ap.add_argument("--buildings", required=True, help="GeoJSON from fetch_overture_buildings.py")
    ap.add_argument("--default-height", type=float, default=9.0)
    ap.add_argument("--exclude", help="landmarks.json: its buildings are left out (drawn on their own)")
    args = ap.parse_args()

    gpath = os.path.join(args.pack, "georef.json")
    with open(gpath, encoding="utf-8") as f:
        georef = json.load(f)
    proj = georef["projection"]
    fwd = Transformer.from_crs("EPSG:4326", f"EPSG:{proj['epsg']}", always_xy=True)
    e0, n0 = proj["origin_easting"], proj["origin_northing"]
    ground = Ground(args.pack, georef)
    tile = georef["tile_size_m"]

    skip = set()
    if args.exclude:
        with open(args.exclude, encoding="utf-8") as f:
            skip = {it["id"] for it in json.load(f)["items"] if it["kind"] == "building"}
    with open(args.buildings, encoding="utf-8") as f:
        feats = [ft for ft in json.load(f)["features"] if ft["properties"].get("overture_id") not in skip]
    per_tile = {}  # (i, j) -> list of (mesh, row)
    for ft in feats:
        g = ft["geometry"]
        props = ft.get("properties", {})
        polys = [g["coordinates"]] if g["type"] == "Polygon" else g["coordinates"]
        known = building_height(props)
        h = known or args.default_height
        for k, poly in enumerate(polys):
            rings = []
            for ring in poly:
                arr = np.asarray(ring, dtype=np.float64)[:, :2]
                if len(arr) > 1 and np.allclose(arr[0], arr[-1]):
                    arr = arr[:-1]
                if len(arr) < 3:
                    continue
                x, y = fwd.transform(arr[:, 0], arr[:, 1])
                rings.append(np.column_stack([np.asarray(x) - e0, np.asarray(y) - n0]))
            if not rings:
                continue
            cx, cy = rings[0].mean(axis=0)
            ti = int(np.floor((cx - ground.min_e) / tile)); tj = int(np.floor((cy - ground.min_n) / tile))
            if (ti, tj) not in ground.grids:
                continue
            hs = ground.height(rings[0][:, 0], rings[0][:, 1])
            if np.isnan(hs).all():
                continue
            base = float(np.nanmin(hs))
            m = extrude(rings, base, base + h, earcut)
            if m is None:
                continue
            bid = props.get("overture_id") or props.get("id") or ""
            if len(polys) > 1:
                bid = f"{bid}#{k}"
            row = [bid, props.get("building"), props.get("source"), round(h, 2), known is not None,
                   props.get("building:levels"), round(base, 2), round(float(cx), 1), round(float(cy), 1)]
            per_tile.setdefault((ti, tj), []).append((m, row))

    os.makedirs(os.path.join(args.pack, "buildings"), exist_ok=True)
    total = 0
    for t in georef["tiles"]:
        for key in ("buildings", "building_index", "building_count"):
            t.pop(key, None)
        items = per_tile.get((t["i"], t["j"]))
        if not items:
            continue
        P, N, I, rows, off, tri = [], [], [], [], 0, 0
        for (p, n, i), row in items:
            P.append(p); N.append(n); I.append(i + off); off += len(p)
            ntri = len(i) // 3
            rows.append(row + [tri, ntri]); tri += ntri
        rel = f"buildings/{t['name']}.glb"
        write_glb(os.path.join(args.pack, rel), np.concatenate(P), np.concatenate(N), np.concatenate(I),
                  color=(0.78, 0.78, 0.80, 1.0))
        rel_idx = f"buildings/{t['name']}.json"
        with open(os.path.join(args.pack, rel_idx), "w", encoding="utf-8") as f:
            json.dump({"fields": FIELDS, "rows": rows}, f, ensure_ascii=False, separators=(",", ":"))
        t["buildings"], t["building_index"], t["building_count"] = rel, rel_idx, len(rows)
        total += len(rows)
    with open(gpath, "w", encoding="utf-8") as f:
        json.dump(georef, f, indent=2)
    known = sum(1 for v in per_tile.values() for _, r in v if r[4])
    print(f"{total} buildings in {len(per_tile)} tiles ({known} with a known height)")


if __name__ == "__main__":
    main()
