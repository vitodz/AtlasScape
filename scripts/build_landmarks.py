#!/usr/bin/env python3
"""Important buildings and infrastructure of an AtlasScape tile pack, each as its own object.

    python build_landmarks.py --pack ../Data/tilepack/alger \
        --buildings ../Data/osm/alger_buildings.geojson --infra ../Data/osm/alger_infrastructure.geojson

Writes  landmarks/<n>.glb  (one mesh per object, same frame as the tiles) and  landmarks.json:
  {"categories": [{"name", "color"}], "items": [{"id", "name", "category", "kind", "subtype", "class",
   "height_m", "height_known", "base_m", "e", "n", "file"}]}
and adds "landmarks": "landmarks.json" to georef.json.
Then rebuild the ordinary buildings without them:
    python build_building_tiles.py ... --exclude <pack>/landmarks.json
Important building = a building with a name or a notable class (mosque, ministry, hospital...), sorted
into categories by its name (French / Arabic keywords) and its Overture subtype / class.
Needs: numpy, pyproj, shapely, mapbox_earcut.
"""
import argparse
import json
import os
import re

import mapbox_earcut as earcut
import numpy as np
from pyproj import Transformer
from shapely.geometry import shape
import shapely

from build_road_tiles import Ground
from build_tile_pack import building_height, extrude, write_glb

# name, colour (linear RGB), default height (m)
CATEGORIES = [
    ("Gouvernement", (0.10, 0.25, 0.85), 18.0),
    ("Religieux", (0.05, 0.60, 0.30), 15.0),
    ("Sante", (0.90, 0.10, 0.12), 15.0),
    ("Education", (0.55, 0.25, 0.80), 15.0),
    ("Transport", (0.95, 0.55, 0.05), 12.0),
    ("Culture", (0.85, 0.20, 0.60), 14.0),
    ("Economie", (0.90, 0.75, 0.10), 20.0),
    ("Sport", (0.20, 0.75, 0.85), 15.0),
    ("Public", (0.45, 0.55, 0.75), 12.0),
    ("Port", (0.15, 0.35, 0.55), 5.0),
    ("Energie", (0.95, 0.85, 0.20), 12.0),
    ("Telecom", (0.60, 0.60, 0.65), 40.0),
    ("Aviation", (0.80, 0.80, 0.85), 0.6),
]
CAT = {c[0]: c for c in CATEGORIES}

RULES = [  # (category, name regex) checked in order
    ("Religieux", r"mosqu|masjid|masdjid|djama|jama[a ]|zaou?ia|cath[ée]dral|basilique|[ée]glise|chapelle|synagog|مسجد|جامع|زاوية|كاتدرائية|كنيسة"),
    ("Gouvernement", r"minist|pr[ée]sidence|palais d'el mouradia|assembl[ée]e|s[ée]nat|conseil de la nation|wilaya|da[iï]ra|mairie|\bapc\b|"
                     r"h[ôo]tel de ville|tribunal|\bcour\b|ambassade|consulat|gendarmerie|s[ûu]ret[ée]|police|douane|direction g[ée]n[ée]rale|"
                     r"وزارة|رئاسة|سفارة|بلدية|ولاية|دائرة|محكمة|مجلس"),
    ("Sante", r"h[ôo]pital|\bchu\b|clinique|polyclinique|urgences|مستشفى|عيادة"),
    ("Education", r"universit|[ée]cole nationale|ecole sup|institut|lyc[ée]e|جامعة|معهد"),
    ("Transport", r"\bgare\b|station|a[ée]roport|terminal|محطة"),
    ("Culture", r"mus[ée]e|th[ée][âa]tre|palais de la culture|biblioth[èe]que|cin[ée]m|op[ée]ra|متحف|مسرح|مكتبة"),
    ("Economie", r"banque|\bbna\b|\bbea\b|\bcnep\b|sonatrach|sonelgaz|alg[ée]rie poste|bureau de poste|\bposte\b|h[ôo]tel\b|"
                 r"si[èe]ge|bourse|بنك|بريد|فندق|سوناطراك"),
    ("Sport", r"stade|salle omnisport|coupole|piscine|ملعب"),
]
CLASS_CAT = {
    "mosque": "Religieux", "church": "Religieux", "cathedral": "Religieux", "chapel": "Religieux", "temple": "Religieux",
    "government": "Gouvernement", "hospital": "Sante", "university": "Education", "college": "Education",
    "train_station": "Transport", "transportation": "Transport", "stadium": "Sport", "grandstand": "Sport",
    "post_office": "Economie", "hotel": "Economie", "library": "Culture", "public": "Public",
}
SUBTYPE_CAT = {"religious": "Religieux", "medical": "Sante", "civic": "Public", "entertainment": "Culture"}

INFRA = {  # class -> (category, width when a line or a point (m), height (m))
    "breakwater": ("Port", 10.0, 6.0), "pier": ("Port", 8.0, 3.0), "quay": ("Port", 8.0, 3.0), "dock": ("Port", 8.0, 3.0),
    "marina": ("Port", 0.0, 0.8), "naval_base": ("Port", 0.0, 0.8), "port": ("Port", 0.0, 0.8), "harbour": ("Port", 0.0, 0.8),
    "plant": ("Energie", 20.0, 20.0), "substation": ("Energie", 15.0, 6.0), "storage_tank": ("Energie", 16.0, 12.0),
    "communication_tower": ("Telecom", 4.0, 40.0), "lighthouse": ("Port", 6.0, 25.0),
    # Flat airport surfaces, stacked so they do not flicker: area < apron < taxiway < runway.
    "international_airport": ("Aviation", 0.0, 0.3), "aerodrome": ("Aviation", 0.0, 0.3), "airfield": ("Aviation", 0.0, 0.3),
    "apron": ("Aviation", 0.0, 0.5), "taxiway": ("Aviation", 20.0, 0.7), "runway": ("Aviation", 45.0, 0.9),
    "stopway": ("Aviation", 45.0, 0.9), "helipad": ("Aviation", 20.0, 0.6), "heliport": ("Aviation", 0.0, 0.6),
}


def building_category(props):
    name = props.get("name") or ""
    for cat, rx in RULES:
        if name and re.search(rx, name, re.I):
            return cat
    cls = props.get("building")
    if cls in CLASS_CAT and (name or cls not in ("public",)):
        return CLASS_CAT[cls]
    if name and props.get("subtype") in SUBTYPE_CAT:
        return SUBTYPE_CAT[props["subtype"]]
    return None


LABEL_FR = {"mosque": "Mosquee", "church": "Eglise", "cathedral": "Cathedrale", "hospital": "Hopital",
            "university": "Universite", "breakwater": "Digue", "pier": "Jetee", "storage_tank": "Reservoir",
            "communication_tower": "Antenne", "substation": "Poste electrique", "plant": "Centrale",
            "helipad": "Heliport", "heliport": "Heliport", "runway": "Piste", "taxiway": "Voie de circulation",
            "apron": "Aire de stationnement", "international_airport": "Aeroport", "stopway": "Prolongement d'arret", "marina": "Marina", "naval_base": "Base navale"}


def label_of(name, cat, cls):
    """Short label in Latin script (the HUD font has no Arabic / Tifinagh glyphs)."""
    latin = re.split(r"[\u0600-\u06FF\u2D30-\u2D7F]", name or "")[0].strip(" -;,/(")
    if latin:
        return latin
    return LABEL_FR.get(cls, cat)


def polygons_of(geom):
    if geom.is_empty:
        return []
    if geom.geom_type == "Polygon":
        return [geom]
    if geom.geom_type in ("MultiPolygon", "GeometryCollection"):
        return [g for g in geom.geoms if g.geom_type == "Polygon"]
    return []


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pack", required=True)
    ap.add_argument("--buildings", required=True)
    ap.add_argument("--infra", required=True)
    ap.add_argument("--overrides", help="CSV overture_id,name,category,height_m (see samples/landmarks)")
    args = ap.parse_args()

    gpath = os.path.join(args.pack, "georef.json")
    with open(gpath, encoding="utf-8") as f:
        georef = json.load(f)
    proj = georef["projection"]
    fwd = Transformer.from_crs("EPSG:4326", f"EPSG:{proj['epsg']}", always_xy=True)
    e0, n0 = proj["origin_easting"], proj["origin_northing"]
    ground = Ground(args.pack, georef)

    def to_local(geom):
        def xy(c):
            x, y = fwd.transform(c[:, 0], c[:, 1])
            return np.column_stack([np.asarray(x) - e0, np.asarray(y) - n0])
        return shapely.transform(geom, xy)

    out_dir = os.path.join(args.pack, "landmarks")
    os.makedirs(out_dir, exist_ok=True)
    for old in os.listdir(out_dir):
        if old.endswith(".glb"):
            os.remove(os.path.join(out_dir, old))
    items = []

    def emit(oid, name, cat, kind, subtype, cls, polys, height, known, sea_floor=False):
        meshes, base = [], None
        for poly in polys:
            ring = np.asarray(poly.exterior.coords)[:-1, :2]
            hs = ground.height(ring[:, 0], ring[:, 1])
            if np.isnan(hs).all():
                continue
            b = float(np.nanmin(hs))
            if sea_floor:
                b = max(b, 0.0)
            base = b if base is None else min(base, b)
            rings = [ring] + [np.asarray(h.coords)[:-1, :2] for h in poly.interiors if len(h.coords) > 3]
            m = extrude(rings, b, b + height, earcut)
            if m is not None:
                meshes.append(m)
        if not meshes:
            return
        P, N, I, off = [], [], [], 0
        for p, n, i in meshes:
            P.append(p); N.append(n); I.append(i + off); off += len(p)
        rel = f"landmarks/{len(items):04d}.glb"
        write_glb(os.path.join(args.pack, rel), np.concatenate(P), np.concatenate(N), np.concatenate(I),
                  color=CAT[cat][1] + (1.0,))
        c = max(polys, key=lambda p: p.area).centroid
        items.append({"id": oid, "name": name, "label": label_of(name, cat, cls), "category": cat, "kind": kind, "subtype": subtype, "class": cls,
                      "height_m": round(height, 2), "height_known": known, "base_m": round(base, 2),
                      "e": round(c.x, 1), "n": round(c.y, 1), "file": rel})

    def inside(g):
        return not np.isnan(ground.height(np.array([g.centroid.x]), np.array([g.centroid.y]))[0])

    overrides = {}
    if args.overrides:
        import csv
        with open(args.overrides, encoding="utf-8") as f:
            for row in csv.DictReader(line for line in f if not line.startswith("#")):
                overrides[row["overture_id"]] = row

    with open(args.buildings, encoding="utf-8") as f:
        for ft in json.load(f)["features"]:
            props = dict(ft["properties"])
            ov = overrides.get(props.get("overture_id"))
            if ov:
                props["name"] = ov.get("name") or props.get("name")
                if ov.get("height_m"):
                    props["height"] = float(ov["height_m"])
            cat = (ov or {}).get("category") or building_category(props)
            if not cat:
                continue
            geom = to_local(shape(ft["geometry"]))
            if not inside(geom):
                continue
            known = building_height(props)
            emit(props.get("overture_id"), props.get("name") or "", cat, "building", props.get("subtype"),
                 props.get("building"), polygons_of(geom), known or CAT[cat][2], known is not None)

    with open(args.infra, encoding="utf-8") as f:
        for ft in json.load(f)["features"]:
            props = ft["properties"]
            cls = props.get("class")
            if cls not in INFRA:
                continue
            cat, width, height = INFRA[cls]
            geom = to_local(shape(ft["geometry"]))
            if not inside(geom):
                continue
            if geom.geom_type in ("LineString", "MultiLineString", "Point", "MultiPoint"):
                if width <= 0:
                    continue
                geom = geom.buffer(width / 2, cap_style="flat" if "Line" in geom.geom_type else "round")
            if props.get("height"):
                height = float(props["height"])
            emit(props.get("overture_id"), props.get("name") or "", cat, "infrastructure", props.get("subtype"), cls,
                 polygons_of(geom), height, bool(props.get("height")), sea_floor=(cat == "Port"))

    with open(os.path.join(args.pack, "landmarks.json"), "w", encoding="utf-8") as f:
        json.dump({"categories": [{"name": n, "color": list(c)} for n, c, _ in CATEGORIES], "items": items},
                  f, ensure_ascii=False, indent=0)
    georef["landmarks"] = "landmarks.json"
    with open(gpath, "w", encoding="utf-8") as f:
        json.dump(georef, f, indent=2)
    counts = {}
    for it in items:
        counts[it["category"]] = counts.get(it["category"], 0) + 1
    print(f"{len(items)} landmarks:", counts)


if __name__ == "__main__":
    main()
