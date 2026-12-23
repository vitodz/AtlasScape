#!/usr/bin/env python3
"""Extract building footprints from an OpenStreetMap .pbf extract into GeoJSON.

    # once (online): the Algeria extract from Geofabrik (OpenStreetMap, ODbL)
    #   https://download.geofabrik.de/africa/algeria-latest.osm.pbf
    python extract_osm_buildings.py --pbf algeria-latest.osm.pbf \
        --bbox 36.60 2.85 36.85 3.25 --out ../Data/osm/alger_buildings.geojson

Keeps: osm id, building type, height, building:levels, min_height, name.
Needs: osmium (pyosmium).  Data (c) OpenStreetMap contributors, ODbL 1.0.
"""
import argparse
import json
import os

import osmium

KEEP = ("building", "height", "building:height", "building:levels", "min_height", "building:min_level", "name")


class Buildings(osmium.SimpleHandler):
    def __init__(self, bbox):
        super().__init__()
        self.lat0, self.lon0, self.lat1, self.lon1 = bbox
        self.features = []
        self.skipped = 0

    def area(self, a):
        if "building" not in a.tags or a.tags.get("building") == "no":
            return
        try:
            polys = []
            for outer in a.outer_rings():
                ring = [[n.lon, n.lat] for n in outer]
                holes = [[[n.lon, n.lat] for n in inner] for inner in a.inner_rings(outer)]
                polys.append([ring] + holes)
        except osmium.InvalidLocationError:
            self.skipped += 1
            return
        if not polys:
            return
        lon, lat = polys[0][0][0]
        if not (self.lat0 <= lat <= self.lat1 and self.lon0 <= lon <= self.lon1):
            return
        props = {k: a.tags.get(k) for k in KEEP if k in a.tags}
        props["osm_id"] = a.orig_id()
        props["osm_type"] = "way" if a.from_way() else "relation"
        geom = {"type": "Polygon", "coordinates": polys[0]} if len(polys) == 1 else \
               {"type": "MultiPolygon", "coordinates": polys}
        self.features.append({"type": "Feature", "properties": props, "geometry": geom})


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pbf", required=True)
    ap.add_argument("--bbox", nargs=4, type=float, required=True, metavar=("LAT_MIN", "LON_MIN", "LAT_MAX", "LON_MAX"))
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    h = Buildings(args.bbox)
    h.apply_file(args.pbf, locations=True, idx="flex_mem")
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w") as f:
        json.dump({"type": "FeatureCollection",
                   "attribution": "(c) OpenStreetMap contributors, ODbL 1.0",
                   "features": h.features}, f)
    with_h = sum(1 for ft in h.features if "height" in ft["properties"] or "building:levels" in ft["properties"])
    print(f"Written {args.out}: {len(h.features)} buildings ({with_h} with height/levels), {h.skipped} skipped")


if __name__ == "__main__":
    main()
