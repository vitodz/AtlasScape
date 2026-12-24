#!/usr/bin/env python3
"""Build an offline AtlasScape "tile pack": terrain tiles (glTF .glb with a draped
map texture) + grey-box building tiles, all in one local metric frame.

    python build_tile_pack.py --center 36.75 3.05 --size-km 12 \
        --dem ../Data/dem/alger_dem --clutter ../Data/clutter/alger_clutter \
        --clutter-table ../samples/clutter/worldcover_classes.csv \
        --buildings ../Data/osm/alger_buildings.geojson --out ../Data/tilepack/alger

Frame (written to georef.json):
  * UTM projection (zone of the centre), origin = centre point, heights = metres AMSL.
  * glTF axes: +X = East, +Y = Up, +Z = South (glTF is right-handed, Y-up, metres).
    Unreal's glTF importer converts to Z-up centimetres.
  * Earth curvature is ignored (flat UTM plane): fine for a city / wilaya.

Needs: numpy, pillow, pyproj, mapbox_earcut (buildings only).
"""
import argparse
import io
import json
import math
import os
import struct

import numpy as np
from PIL import Image
from pyproj import Transformer

# ---------------------------------------------------------------- rasters


def read_bil(base):
    kv = {}
    with open(base + ".hdr") as f:
        for line in f:
            p = line.split()
            if len(p) >= 2:
                kv[p[0].upper()] = p[1]
    rows, cols, nbits = int(kv["NROWS"]), int(kv["NCOLS"]), int(kv.get("NBITS", 8))
    ptype = kv.get("PIXELTYPE", "").upper()
    dtype = {8: "u1", 16: "<i2" if ptype != "UNSIGNEDINT" else "<u2", 32: "<f4" if ptype == "FLOAT" else "<i4"}[nbits]
    data = np.fromfile(base + ".bil", dtype=dtype).reshape(rows, cols)
    return {
        "data": data,
        "ulx": float(kv["ULXMAP"]), "uly": float(kv["ULYMAP"]),
        "xdim": float(kv["XDIM"]), "ydim": float(kv["YDIM"]),
        "nodata": float(kv["NODATA"]) if "NODATA" in kv else None,
    }


def sample_bilinear(r, lon, lat):
    d = r["data"].astype(np.float32, copy=False)  # no copy: called once per building
    fc = (lon - r["ulx"]) / r["xdim"]
    fr = (r["uly"] - lat) / r["ydim"]
    fc = np.clip(fc, 0, d.shape[1] - 1.001)
    fr = np.clip(fr, 0, d.shape[0] - 1.001)
    c0, r0 = np.floor(fc).astype(int), np.floor(fr).astype(int)
    tx, ty = fc - c0, fr - r0
    v = (d[r0, c0] * (1 - tx) + d[r0, c0 + 1] * tx) * (1 - ty) + (d[r0 + 1, c0] * (1 - tx) + d[r0 + 1, c0 + 1] * tx) * ty
    if r["nodata"] is not None:
        v = np.where(v < -1000, 0.0, v)
    return v


def sample_nearest(r, lon, lat):
    d = r["data"]
    c = np.clip(np.round((lon - r["ulx"]) / r["xdim"]).astype(int), 0, d.shape[1] - 1)
    rr = np.clip(np.round((r["uly"] - lat) / r["ydim"]).astype(int), 0, d.shape[0] - 1)
    return d[rr, c]


# ---------------------------------------------------------------- glTF writer


def write_glb(path, positions, normals, indices, uvs=None, png_bytes=None, color=(0.8, 0.8, 0.8, 1.0)):
    positions = np.ascontiguousarray(positions, dtype=np.float32)
    normals = np.ascontiguousarray(normals, dtype=np.float32)
    indices = np.ascontiguousarray(indices, dtype=np.uint32)
    blobs, views, accessors = [], [], []

    def add_view(data, target=None):
        offset = sum(len(b) for b in blobs)
        raw = data.tobytes() if isinstance(data, np.ndarray) else data
        pad = (-len(raw)) % 4
        blobs.append(raw + b"\0" * pad)
        v = {"buffer": 0, "byteOffset": offset, "byteLength": len(raw)}
        if target:
            v["target"] = target
        views.append(v)
        return len(views) - 1

    def add_accessor(arr, gl_type, comp, target, minmax=False):
        a = {"bufferView": add_view(arr, target), "componentType": comp, "count": int(arr.shape[0]), "type": gl_type}
        if minmax:
            a["min"] = arr.min(axis=0).tolist()
            a["max"] = arr.max(axis=0).tolist()
        accessors.append(a)
        return len(accessors) - 1

    attrs = {
        "POSITION": add_accessor(positions, "VEC3", 5126, 34962, minmax=True),
        "NORMAL": add_accessor(normals, "VEC3", 5126, 34962),
    }
    if uvs is not None:
        attrs["TEXCOORD_0"] = add_accessor(np.ascontiguousarray(uvs, dtype=np.float32), "VEC2", 5126, 34962)
    idx = add_accessor(indices.reshape(-1, 1), "SCALAR", 5125, 34963)
    accessors[idx]["type"] = "SCALAR"

    material = {"pbrMetallicRoughness": {"metallicFactor": 0.0, "roughnessFactor": 1.0}, "doubleSided": False}
    gltf = {"asset": {"version": "2.0", "generator": "AtlasScape tile pack"}}
    if png_bytes is not None:
        img_view = add_view(png_bytes)
        gltf["images"] = [{"bufferView": img_view, "mimeType": "image/png"}]
        gltf["samplers"] = [{"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071}]
        gltf["textures"] = [{"sampler": 0, "source": 0}]
        material["pbrMetallicRoughness"]["baseColorTexture"] = {"index": 0}
    else:
        material["pbrMetallicRoughness"]["baseColorFactor"] = list(color)

    binary = b"".join(blobs)
    gltf.update({
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": os.path.splitext(os.path.basename(path))[0]}],
        "meshes": [{"primitives": [{"attributes": attrs, "indices": idx, "material": 0}]}],
        "materials": [material],
        "buffers": [{"byteLength": len(binary)}],
        "bufferViews": views,
        "accessors": accessors,
    })
    js = json.dumps(gltf, separators=(",", ":")).encode()
    js += b" " * ((-len(js)) % 4)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(binary)))
        f.write(struct.pack("<II", len(js), 0x4E4F534A) + js)
        f.write(struct.pack("<II", len(binary), 0x004E4942) + binary)


# ---------------------------------------------------------------- map style

# Muted "classic map" palette per WorldCover class (OSM-like colours).
MAP_COLORS = {
    10: (173, 209, 158), 20: (205, 222, 170), 30: (222, 236, 190), 40: (238, 235, 205),
    50: (224, 219, 212), 60: (236, 228, 212), 70: (245, 245, 245), 80: (170, 211, 223),
    90: (196, 226, 214), 95: (160, 210, 180), 100: (240, 232, 200), 0: (236, 228, 212),
}


def hillshade(z, res):
    gy, gx = np.gradient(z, res)
    slope = np.arctan(np.hypot(gx, gy))
    aspect = np.arctan2(-gx, gy)
    az, alt = math.radians(315), math.radians(45)
    s = np.cos(alt) * np.cos(slope) + np.sin(alt) * np.sin(slope) * np.cos(az - aspect)
    return np.clip(s, 0, 1)


# ---------------------------------------------------------------- terrain


def build_terrain_tile(x0, y0, tile_m, step_m, tex_px, to_ll, dem, clutter):
    n = int(round(tile_m / step_m)) + 1
    xs = x0 + np.arange(n) * step_m           # east (local)
    ys = y0 + np.arange(n) * step_m           # north (local), south -> north
    X, Y = np.meshgrid(xs, ys)                # row j = north index
    lon, lat = to_ll(X, Y)
    Z = sample_bilinear(dem, lon, lat).astype(np.float32)

    gy, gx = np.gradient(Z, step_m)          # gy: d/dNorth, gx: d/dEast
    # glTF frame: X=E, Y=Up, Z=South -> normal = (-dz/dE, 1, +dz/dN) normalised
    nrm = np.stack([-gx, np.ones_like(Z), gy], axis=-1)
    nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True)

    pos = np.stack([X, Z, -Y], axis=-1).reshape(-1, 3)
    u = (X - x0) / tile_m
    v = 1.0 - (Y - y0) / tile_m
    uv = np.stack([u, v], axis=-1).reshape(-1, 2)

    i = np.arange(n - 1)
    jj, ii = np.meshgrid(i, i, indexing="ij")
    a = (jj * n + ii).ravel()
    b, c, d = a + 1, a + n, a + n + 1
    idx = np.stack([a, b, c, b, d, c], axis=-1).ravel()

    # Texture: classic map colours x hillshade, row 0 = north.
    t = (np.arange(tex_px) + 0.5) / tex_px * tile_m
    TX, TY = np.meshgrid(x0 + t, y0 + tile_m - t)
    tlon, tlat = to_ll(TX, TY)
    tz = sample_bilinear(dem, tlon, tlat)
    shade = hillshade(tz[::-1], tile_m / tex_px)[::-1]  # gradient expects south->north rows
    rgb = np.zeros((tex_px, tex_px, 3), dtype=np.float32)
    if clutter is not None:
        cls = sample_nearest(clutter, tlon, tlat)
        for code, col in MAP_COLORS.items():
            rgb[cls == code] = col
    else:
        rgb[:] = MAP_COLORS[0]
    water = rgb[..., 2] > rgb[..., 0] + 30
    light = 0.62 + 0.38 * shade
    rgb = np.where(water[..., None], rgb, rgb * light[..., None])
    buf = io.BytesIO()
    Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8), "RGB").save(buf, "PNG", optimize=True)
    return pos, nrm.reshape(-1, 3), idx, uv, buf.getvalue(), float(Z.min()), float(Z.max())


# ---------------------------------------------------------------- buildings


def building_height(props):
    for key in ("height", "building:height"):
        h = props.get(key)
        if h:
            try:
                return max(2.5, float(str(h).lower().replace("m", "").replace(",", ".").split()[0]))
            except ValueError:
                pass
    lv = props.get("building:levels") or props.get("levels")
    if lv:
        try:
            return max(2.5, float(str(lv).replace(",", ".").split(";")[0]) * 3.0 + 1.0)
        except ValueError:
            pass
    return None


INDEX_FIELDS = ["id", "class", "source", "height_m", "height_known", "levels", "base_m", "e", "n", "tri0", "ntri"]


def index_row(props, height, known, base, e, n):
    """One line of buildings/<tile>.json: what the 3D application shows when a building is clicked."""
    levels = props.get("building:levels") or props.get("levels")
    try:
        levels = int(float(str(levels).replace(",", ".").split(";")[0]))
    except ValueError:
        levels = None
    kind = props.get("subtype") or props.get("building")
    ident = props.get("overture_id") or props.get("osm_id") or props.get("id") or ""
    return [str(ident), None if kind in (None, "", "yes") else str(kind), props.get("source"),
            round(height, 1), known, levels, round(base, 1), round(float(e), 1), round(float(n), 1)]


def extrude(rings_xy, base, top, earcut):
    """rings_xy: list of (N,2) arrays (outer first, then holes), local metres (E, N)."""
    pos, nrm, idx = [], [], []
    # Roof
    verts = np.concatenate(rings_xy)
    ends = np.cumsum([len(r) for r in rings_xy]).astype(np.uint32)
    tri = earcut.triangulate_float64(verts.astype(np.float64), ends)
    if len(tri) == 0:
        return None
    roof = np.column_stack([verts[:, 0], np.full(len(verts), top), -verts[:, 1]])
    pos.append(roof)
    nrm.append(np.tile([0.0, 1.0, 0.0], (len(verts), 1)))
    t = tri.reshape(-1, 3)
    # earcut keeps input winding; make roof triangles face up (+Y).
    p = verts[t]
    cross = (p[:, 1, 0] - p[:, 0, 0]) * (p[:, 2, 1] - p[:, 0, 1]) - (p[:, 1, 1] - p[:, 0, 1]) * (p[:, 2, 0] - p[:, 0, 0])
    t = np.where((cross > 0)[:, None], t, t[:, [0, 2, 1]])
    idx.append(t.ravel())
    count = len(verts)
    # Walls (outward normals; each ring edge -> 4 vertices)
    for ring in rings_xy:
        area2 = np.sum(ring[:, 0] * np.roll(ring[:, 1], -1) - np.roll(ring[:, 0], -1) * ring[:, 1])
        for k in range(len(ring)):
            p0, p1 = ring[k], ring[(k + 1) % len(ring)]
            e = p1 - p0
            L = math.hypot(e[0], e[1])
            if L < 1e-6:
                continue
            # outward normal in (E,N) for CCW ring is (e_n, -e_e); flip for CW
            ne, nn = (e[1] / L, -e[0] / L) if area2 > 0 else (-e[1] / L, e[0] / L)
            q = np.array([[p0[0], base, -p0[1]], [p1[0], base, -p1[1]], [p1[0], top, -p1[1]], [p0[0], top, -p0[1]]])
            pos.append(q)
            nrm.append(np.tile([ne, 0.0, -nn], (4, 1)))
            # Choose winding so the face normal matches the outward normal.
            a, b, c = q[0], q[1], q[2]
            fn = np.cross(b - a, c - a)
            order = [0, 1, 2, 0, 2, 3] if np.dot(fn, [ne, 0, -nn]) > 0 else [0, 2, 1, 0, 3, 2]
            idx.append(np.array(order) + count)
            count += 4
    return np.concatenate(pos), np.concatenate(nrm), np.concatenate(idx)


# ---------------------------------------------------------------- main


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--center", nargs=2, type=float, required=True, metavar=("LAT", "LON"))
    ap.add_argument("--size-km", type=float, default=10.0, help="side of a square pack")
    ap.add_argument("--size-ew-km", type=float, help="east-west size (rectangular pack; default: --size-km)")
    ap.add_argument("--size-ns-km", type=float, help="north-south size (rectangular pack; default: --size-km)")
    ap.add_argument("--tile-km", type=float, default=2.0)
    ap.add_argument("--step", type=float, default=30.0, help="terrain vertex spacing (m)")
    ap.add_argument("--tex-px", type=int, default=512, help="map texture size per tile")
    ap.add_argument("--dem", required=True)
    ap.add_argument("--clutter")
    ap.add_argument("--clutter-table")
    ap.add_argument("--buildings", help="GeoJSON from extract_osm_buildings.py")
    ap.add_argument("--default-building-height", type=float, default=9.0)
    ap.add_argument("--buildings-source", default="OpenStreetMap contributors, Overture Maps Foundation (ODbL 1.0)")
    ap.add_argument("--clutter-res", type=float, default=10.0, help="resolution of clutter.png (m)")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    lat0, lon0 = args.center
    zone = int((lon0 + 180) // 6) + 1
    epsg = 32600 + zone if lat0 >= 0 else 32700 + zone
    fwd = Transformer.from_crs("EPSG:4326", f"EPSG:{epsg}", always_xy=True)
    inv = Transformer.from_crs(f"EPSG:{epsg}", "EPSG:4326", always_xy=True)
    e0, n0 = fwd.transform(lon0, lat0)

    def to_ll(x, y):
        return inv.transform(np.asarray(x) + e0, np.asarray(y) + n0)

    dem = read_bil(args.dem)
    clutter = read_bil(args.clutter) if args.clutter else None
    origin_alt = float(sample_bilinear(dem, np.array([lon0]), np.array([lat0]))[0])

    tile_m = args.tile_km * 1000.0
    nx = int(math.ceil((args.size_ew_km or args.size_km) * 1000.0 / tile_m))
    ny = int(math.ceil((args.size_ns_km or args.size_km) * 1000.0 / tile_m))
    start_x = -nx * tile_m / 2
    start_y = -ny * tile_m / 2
    os.makedirs(os.path.join(args.out, "terrain"), exist_ok=True)
    os.makedirs(os.path.join(args.out, "buildings"), exist_ok=True)

    tiles = []
    for tj in range(ny):
        for ti in range(nx):
            x0, y0 = start_x + ti * tile_m, start_y + tj * tile_m
            name = f"t_{ti:02d}_{tj:02d}"
            pos, nrm, idx, uv, png, zmin, zmax = build_terrain_tile(
                x0, y0, tile_m, args.step, args.tex_px, to_ll, dem, clutter)
            write_glb(os.path.join(args.out, "terrain", name + ".glb"), pos, nrm, idx, uv, png)
            tiles.append({"name": name, "i": ti, "j": tj, "min_e": x0, "min_n": y0, "size_m": tile_m,
                          "terrain": f"terrain/{name}.glb", "z_min": zmin, "z_max": zmax})
            print(f"  terrain {name}  z {zmin:6.1f}..{zmax:6.1f} m", flush=True)

    nb = 0
    if args.buildings:
        import mapbox_earcut as earcut
        with open(args.buildings, encoding="utf-8") as f:
            feats = json.load(f)["features"]
        per_tile = {}
        for ft in feats:
            g = ft["geometry"]
            polys = [g["coordinates"]] if g["type"] == "Polygon" else g["coordinates"]
            props = ft.get("properties", {})
            known = building_height(props)
            h = known or args.default_building_height
            for poly in polys:
                rings = []
                for ring in poly:
                    arr = np.asarray(ring, dtype=np.float64)
                    if len(arr) > 1 and np.allclose(arr[0], arr[-1]):
                        arr = arr[:-1]
                    if len(arr) < 3:
                        continue
                    x, y = fwd.transform(arr[:, 0], arr[:, 1])
                    rings.append(np.column_stack([np.asarray(x) - e0, np.asarray(y) - n0]))
                if not rings:
                    continue
                cx, cy = rings[0].mean(axis=0)
                ti, tj = int((cx - start_x) // tile_m), int((cy - start_y) // tile_m)
                if not (0 <= ti < nx and 0 <= tj < ny):
                    continue
                lon, lat = to_ll(rings[0][:, 0], rings[0][:, 1])
                base = float(sample_bilinear(dem, np.asarray(lon), np.asarray(lat)).min())
                m = extrude(rings, base, base + h, earcut)
                if m is None:
                    continue
                per_tile.setdefault((ti, tj), []).append((m, index_row(props, h, known is not None, base, cx, cy)))
                nb += 1
        for t in tiles:
            meshes = per_tile.get((t["i"], t["j"]))
            if not meshes:
                continue
            P, N, I, rows, off, tri = [], [], [], [], 0, 0
            for (p, n, i), row in meshes:
                P.append(p); N.append(n); I.append(i + off); off += len(p)
                rows.append(row + [tri, len(i) // 3])   # triangles of this building in the tile
                tri += len(i) // 3
            path = f"buildings/{t['name']}.glb"
            write_glb(os.path.join(args.out, path), np.concatenate(P), np.concatenate(N), np.concatenate(I),
                      color=(0.78, 0.78, 0.80, 1.0))
            t["buildings"] = path
            t["building_count"] = len(meshes)
            t["building_index"] = f"buildings/{t['name']}.json"
            with open(os.path.join(args.out, t["building_index"]), "w", encoding="utf-8", newline="\n") as f:
                json.dump({"fields": INDEX_FIELDS, "rows": rows}, f, ensure_ascii=False, separators=(",", ":"))
        print(f"  buildings: {nb}")

    clutter_info = None
    if clutter is not None:
        # North-up grid of class codes over the whole pack, for lookups in viewers.
        span_x, span_y = nx * tile_m, ny * tile_m
        cols = int(round(span_x / args.clutter_res))
        rows = int(round(span_y / args.clutter_res))
        cx = (np.arange(cols) + 0.5) * args.clutter_res
        cy = (np.arange(rows) + 0.5) * args.clutter_res
        CX, CY = np.meshgrid(start_x + cx, start_y + span_y - cy)
        clon, clat = to_ll(CX, CY)
        codes = sample_nearest(clutter, clon, clat).astype(np.uint8)
        Image.fromarray(codes, "L").save(os.path.join(args.out, "clutter.png"), optimize=True)
        classes = {}
        if args.clutter_table:
            with open(args.clutter_table) as f:
                for line in f:
                    parts = line.strip().split(",")
                    if len(parts) >= 2 and parts[0].isdigit():
                        classes[parts[0]] = parts[1]
        clutter_info = {"file": "clutter.png", "min_e": start_x, "min_n": start_y, "res_m": args.clutter_res,
                        "cols": cols, "rows": rows, "row0": "north", "classes": classes}

    georef = {
        "format": "AtlasScape tile pack 1",
        "origin_wgs84": {"lat": lat0, "lon": lon0, "alt_m": origin_alt},
        "projection": {"type": "UTM", "zone": zone, "hemisphere": "N" if lat0 >= 0 else "S", "epsg": epsg,
                       "origin_easting": e0, "origin_northing": n0},
        "axes": "glTF: +X East, +Y Up (metres AMSL), +Z South. Local (E,N) = (x, -z).",
        "tile_size_m": tile_m,
        "terrain_step_m": args.step,
        "texture_px": args.tex_px,
        "clutter": clutter_info,
        "tiles": tiles,
        "sources": ["Copernicus DEM GLO-30 (ESA/Airbus)", "ESA WorldCover 2021 v200 (CC-BY 4.0)"] +
                   ([args.buildings_source] if args.buildings else []),
    }
    with open(os.path.join(args.out, "georef.json"), "w") as f:
        json.dump(georef, f, indent=2)
    print(f"Tile pack written to {args.out}: {len(tiles)} tiles, {nb} buildings")


if __name__ == "__main__":
    main()
