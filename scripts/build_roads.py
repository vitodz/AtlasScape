#!/usr/bin/env python3
"""Add the roads and railways to an AtlasScape map, as one small file that both viewers lay on the terrain.

    python build_roads.py --pack ../Unreal/AtlasScape/Content/TilePack/tlemcen --roads ../Data/tlemcen/roads.geojson

Writes roads.json in the pack, and "roads_file": "roads.json" in georef.json:
  classes  name, label, width (m), colour and speed of a car (kmh), narrowest first
  roads    c = class, p = points in decimetres from the origin of the map: x, y of the first one,
           then the difference with the previous one (x = east, y = north)
           optional: b = 1 bridge, t = 1 tunnel (not drawn), o = 1 or -1 one-way (along / against the line)
Lines that meet share exactly the same point, so the file is also a road network.
Needs: numpy, pyproj, shapely.
"""
import argparse
import json
import os

import numpy as np
from pyproj import Transformer
from shapely.geometry import LineString, box

# name, label, classes of Overture, width drawn (m), colour, speed of a car (km/h, None: no cars). Neutral colours: the others show the radio levels.
CLASSES = [
    ("path", "Paths", {"footway", "pedestrian", "steps", "path", "cycleway", "track", "bridleway"}, 2.5, "#7a6f62", None),
    ("rail", "Railways", None, 4.0, "#141418", None),
    ("street", "Streets", None, 6.0, "#46525f", 30),
    ("main", "Main roads", {"primary", "secondary", "tertiary"}, 10.0, "#2b3644", 50),
    ("motorway", "Motorways", {"motorway", "trunk"}, 15.0, "#18202b", 90),
]
NAMES = [c[0] for c in CLASSES]


def class_of(props):
    if props.get("subtype") == "rail":
        return NAMES.index("rail")
    for i, (_, _, known, *_) in enumerate(CLASSES):
        if known and props.get("class") in known:
            return i
    return NAMES.index("street")


def split(xy, cuts):
    """Cuts a line at fractions of its length. Returns [(start, end, points)]."""
    at = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(xy, axis=0).T))])
    total = at[-1]
    stops = [0.0, *sorted({min(max(c, 0.0), 1.0) for c in cuts} - {0.0, 1.0}), 1.0]
    out = []
    for a, b in zip(stops[:-1], stops[1:]):
        ends = [[np.interp(f * total, at, xy[:, k]) for k in (0, 1)] for f in (a, b)]
        inside = xy[(at > a * total + 1e-6) & (at < b * total - 1e-6)]
        out.append((a, b, np.vstack([ends[0], inside, ends[1]])))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pack", required=True, help="map folder (with georef.json)")
    ap.add_argument("--roads", required=True, help="GeoJSON from fetch_overture_roads.py")
    args = ap.parse_args()
    georef_path = os.path.join(args.pack, "georef.json")
    with open(georef_path, encoding="utf-8") as f:
        geo = json.load(f)
    with open(args.roads, encoding="utf-8") as f:
        feats = json.load(f)["features"]
    proj, tiles = geo["projection"], geo["tiles"]
    to_utm = Transformer.from_crs("EPSG:4326", f"EPSG:{proj['epsg']}", always_xy=True)
    area = box(min(t["min_e"] for t in tiles), min(t["min_n"] for t in tiles),
               max(t["min_e"] + t["size_m"] for t in tiles), max(t["min_n"] + t["size_m"] for t in tiles))

    roads, length = [], [0.0] * len(CLASSES)
    for ft in feats:
        props, g = ft["properties"], ft["geometry"]
        c = class_of(props)
        for line in [g["coordinates"]] if g["type"] == "LineString" else g["coordinates"]:
            lonlat = np.asarray(line, dtype=float)[:, :2]
            x, y = to_utm.transform(lonlat[:, 0], lonlat[:, 1])
            xy = np.column_stack([np.asarray(x) - proj["origin_easting"], np.asarray(y) - proj["origin_northing"]])
            if len(xy) < 2 or not np.any(np.ptp(xy, axis=0) > 0.1):
                continue
            bridges, tunnels = props.get("bridges") or [], props.get("tunnels") or []
            for a, b, part in split(xy, [v for s in bridges + tunnels for v in s]):
                mid = (a + b) / 2
                shape = LineString(part)
                if shape.within(area):
                    pieces = [shape]   # untouched: the points shared with other roads stay the same
                else:
                    cut = shape.intersection(area)
                    pieces = [p for p in getattr(cut, "geoms", [cut]) if p.geom_type == "LineString" and not p.is_empty]
                for p in pieces:
                    q = np.rint(np.asarray(p.coords) * 10).astype(int)
                    q = q[np.concatenate([[True], np.any(np.diff(q, axis=0) != 0, axis=1)])]
                    if len(q) < 2:
                        continue
                    road = {"c": c, "p": np.vstack([q[:1], np.diff(q, axis=0)]).ravel().tolist()}
                    if any(s[0] <= mid <= s[1] for s in bridges):
                        road["b"] = 1
                    if any(s[0] <= mid <= s[1] for s in tunnels):
                        road["t"] = 1
                    if props.get("oneway"):
                        road["o"] = props["oneway"]
                    roads.append(road)
                    length[c] += p.length / 1000
    out = {"format": "AtlasScape roads 1",
           "classes": [{"name": n, "label": label, "width_m": w, "color": col, **({"kmh": v} if v else {})}
                       for n, label, _, w, col, v in CLASSES],
           "roads": sorted(roads, key=lambda r: r["c"])}
    path = os.path.join(args.pack, "roads.json")
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(out, f, separators=(",", ":"))
        f.write("\n")
    geo["roads_file"] = "roads.json"
    credit = "OpenStreetMap contributors, Overture Maps Foundation (ODbL 1.0)"
    if credit not in geo.setdefault("sources", []):
        geo["sources"].append(credit)
    with open(georef_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(geo, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print(f"{len(roads)} roads, {os.path.getsize(path) / 1024:.0f} kB: " +
          ", ".join(f"{label} {km:.0f} km" for (_, label, *_), km in zip(CLASSES, length)))


if __name__ == "__main__":
    main()
