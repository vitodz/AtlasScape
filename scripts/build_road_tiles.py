#!/usr/bin/env python3
"""Add roads and railways to an existing AtlasScape tile pack, draped on its terrain.

    python build_road_tiles.py --pack ../Data/tilepack/alger --roads ../Data/osm/alger_roads.geojson

Reads georef.json and the terrain tiles of the pack (for the ground height), writes one
glTF ribbon mesh per layer and per tile: roads/<layer>/<tile>.glb, and adds to each tile
of georef.json:  "roads": {"<layer>": "roads/<layer>/<tile>.glb", ...}
plus a "road_layers" list (name, colour, width) at the top level.
Tunnels are skipped. Bridges are drawn straight between their two ends (never under the ground).
Needs: numpy, pyproj (+ pillow through build_tile_pack).
"""
import argparse
import json
import os
import struct

import numpy as np
from pyproj import Transformer

from build_tile_pack import write_glb

# name, classes, width (m), height above ground (m), colour (linear RGB)
LAYERS = [
    ("autoroutes", {"motorway", "trunk"}, 14.0, 2.2, (0.95, 0.45, 0.10)),
    ("principales", {"primary", "secondary"}, 10.0, 2.0, (0.95, 0.80, 0.25)),
    ("rues", {"tertiary", "residential", "unclassified", "living_street", "service", "unknown"}, 6.0, 1.8, (0.92, 0.92, 0.90)),
    ("chemins", {"footway", "pedestrian", "steps", "path", "cycleway", "track", "bridleway"}, 2.5, 1.6, (0.70, 0.62, 0.50)),
    ("rail", None, 4.0, 2.1, (0.25, 0.25, 0.28)),  # every rail subtype
    ("ponts", None, 12.0, 2.4, (0.70, 0.25, 0.20)),  # every bridge, whatever its class
]
DENSIFY_M = 10.0


def layer_of(props):
    if props.get("is_bridge"):
        return "ponts"
    if props.get("subtype") == "rail":
        return "rail"
    cls = props.get("class") or "unknown"
    for name, classes, *_ in LAYERS:
        if classes and cls in classes:
            return name
    return "rues"


def read_glb_positions(path):
    """POSITION of the first primitive of one of our own .glb files (float32 x, y, z)."""
    with open(path, "rb") as f:
        data = f.read()
    jlen = struct.unpack_from("<I", data, 12)[0]
    gl = json.loads(data[20:20 + jlen])
    bin0 = 20 + jlen + 8
    acc = gl["accessors"][gl["meshes"][0]["primitives"][0]["attributes"]["POSITION"]]
    view = gl["bufferViews"][acc["bufferView"]]
    off = bin0 + view.get("byteOffset", 0) + acc.get("byteOffset", 0)
    return np.frombuffer(data, dtype="<f4", count=acc["count"] * 3, offset=off).reshape(-1, 3)


class Ground:
    """Height (m AMSL) at local (E, N), bilinear on the terrain grids of the pack."""

    def __init__(self, pack, georef):
        self.tile = georef["tile_size_m"]
        self.step = georef["terrain_step_m"]
        self.grids = {}
        for t in georef["tiles"]:
            p = read_glb_positions(os.path.join(pack, t["terrain"]))
            n = int(round(t["size_m"] / self.step)) + 1
            if len(p) != n * n:
                raise SystemExit(f"{t['terrain']}: {len(p)} vertices, expected {n * n}")
            e, north, h = p[:, 0], -p[:, 2], p[:, 1]
            ii = np.rint((e - t["min_e"]) / self.step).astype(int)
            jj = np.rint((north - t["min_n"]) / self.step).astype(int)
            g = np.full((n, n), np.nan)
            g[jj, ii] = h
            self.grids[(t["i"], t["j"])] = (t["min_e"], t["min_n"], g)
        self.min_e = min(v[0] for v in self.grids.values())
        self.min_n = min(v[1] for v in self.grids.values())

    def height(self, e, n):
        e = np.asarray(e, dtype=float); n = np.asarray(n, dtype=float)
        out = np.full(e.shape, np.nan)
        ti = np.floor((e - self.min_e) / self.tile).astype(int)
        tj = np.floor((n - self.min_n) / self.tile).astype(int)
        for key in set(zip(ti.ravel().tolist(), tj.ravel().tolist())):
            if key not in self.grids:
                continue
            m = (ti == key[0]) & (tj == key[1])
            e0, n0, g = self.grids[key]
            last = g.shape[0] - 1
            fx = np.clip((e[m] - e0) / self.step, 0, last - 1e-9)
            fy = np.clip((n[m] - n0) / self.step, 0, last - 1e-9)
            x0 = np.floor(fx).astype(int); y0 = np.floor(fy).astype(int)
            ax = fx - x0; ay = fy - y0
            out[m] = (g[y0, x0] * (1 - ax) * (1 - ay) + g[y0, x0 + 1] * ax * (1 - ay) +
                      g[y0 + 1, x0] * (1 - ax) * ay + g[y0 + 1, x0 + 1] * ax * ay)
        return out


def densify(xy):
    pts = [xy[0]]
    for a, b in zip(xy[:-1], xy[1:]):
        d = float(np.hypot(*(b - a)))
        k = max(1, int(np.ceil(d / DENSIFY_M)))
        for s in range(1, k + 1):
            pts.append(a + (b - a) * s / k)
    return np.array(pts)


def ribbon(xy, z, width):
    """Flat ribbon along a polyline. Returns glTF positions (x=E, y=up, z=-N), normals, indices."""
    n = len(xy)
    d = np.zeros_like(xy)
    d[1:-1] = xy[2:] - xy[:-2]
    d[0] = xy[1] - xy[0]
    d[-1] = xy[-1] - xy[-2]
    d /= np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-9)
    side = np.column_stack([-d[:, 1], d[:, 0]]) * (width / 2)
    left, right = xy + side, xy - side
    pos = np.empty((2 * n, 3), np.float32)
    pos[0::2, 0], pos[0::2, 2] = left[:, 0], -left[:, 1]
    pos[1::2, 0], pos[1::2, 2] = right[:, 0], -right[:, 1]
    pos[0::2, 1] = pos[1::2, 1] = z
    k = np.arange(n - 1) * 2
    idx = np.stack([k, k + 1, k + 2, k + 1, k + 3, k + 2], axis=1).ravel().astype(np.uint32)
    # Faces must point up (+Y): fix the winding where needed.
    tri = idx.reshape(-1, 3)
    a, b, c = pos[tri[:, 0]], pos[tri[:, 1]], pos[tri[:, 2]]
    up = np.cross(b - a, c - a)[:, 1]
    tri[up < 0] = tri[up < 0][:, [0, 2, 1]]
    nrm = np.tile(np.array([0, 1, 0], np.float32), (2 * n, 1))
    return pos, nrm, tri.ravel()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pack", required=True, help="tile pack folder (with georef.json)")
    ap.add_argument("--roads", required=True, help="GeoJSON from fetch_overture_roads.py")
    ap.add_argument("--min-width", type=float, default=0.0, help="drop layers narrower than this (m)")
    args = ap.parse_args()

    gpath = os.path.join(args.pack, "georef.json")
    with open(gpath, encoding="utf-8") as f:
        georef = json.load(f)
    proj = georef["projection"]
    fwd = Transformer.from_crs("EPSG:4326", f"EPSG:{proj['epsg']}", always_xy=True)
    e0, n0 = proj["origin_easting"], proj["origin_northing"]
    ground = Ground(args.pack, georef)
    tile = georef["tile_size_m"]
    layers = {name: (w, lift, col) for name, _, w, lift, col in LAYERS if w >= args.min_width}

    with open(args.roads, encoding="utf-8") as f:
        feats = json.load(f)["features"]
    parts = {}  # (layer, i, j) -> list of (pos, nrm, idx)
    counts = {}
    for ft in feats:
        props = ft["properties"]
        if props.get("is_tunnel"):
            continue
        layer = layer_of(props)
        if layer not in layers:
            continue
        width, lift, _ = layers[layer]
        g = ft["geometry"]
        lines = [g["coordinates"]] if g["type"] == "LineString" else g["coordinates"]
        for line in lines:
            arr = np.asarray(line, dtype=float)[:, :2]
            if len(arr) < 2:
                continue
            x, y = fwd.transform(arr[:, 0], arr[:, 1])
            xy = densify(np.column_stack([np.asarray(x) - e0, np.asarray(y) - n0]))
            h = ground.height(xy[:, 0], xy[:, 1])
            if props.get("is_bridge"):
                ends = h[[0, -1]]
                if np.isnan(ends).any():
                    continue
                t = np.linspace(0, 1, len(h))
                deck = ends[0] * (1 - t) + ends[1] * t
                h = np.fmax(deck, np.nan_to_num(h, nan=-1e9))
            ok = ~np.isnan(h)
            # Split into runs inside the pack and inside one tile (by the midpoint of each piece).
            mid = (xy[:-1] + xy[1:]) / 2
            ti = np.floor((mid[:, 0] - ground.min_e) / tile).astype(int)
            tj = np.floor((mid[:, 1] - ground.min_n) / tile).astype(int)
            good = ok[:-1] & ok[1:]
            s = 0
            while s < len(mid):
                if not good[s]:
                    s += 1
                    continue
                e = s
                while e + 1 < len(mid) and good[e + 1] and ti[e + 1] == ti[s] and tj[e + 1] == tj[s]:
                    e += 1
                key = (layer, int(ti[s]), int(tj[s]))
                if (key[1], key[2]) in ground.grids:
                    pts = xy[s:e + 2]
                    parts.setdefault(key, []).append(ribbon(pts, h[s:e + 2] + lift, width))
                s = e + 1
            counts[layer] = counts.get(layer, 0) + 1

    for t in georef["tiles"]:
        t.pop("roads", None)
        for layer in layers:
            meshes = parts.get((layer, t["i"], t["j"]))
            if not meshes:
                continue
            P, N, I, off = [], [], [], 0
            for p, n, i in meshes:
                P.append(p); N.append(n); I.append(i + off); off += len(p)
            rel = f"roads/{layer}/{t['name']}.glb"
            os.makedirs(os.path.join(args.pack, "roads", layer), exist_ok=True)
            write_glb(os.path.join(args.pack, rel), np.concatenate(P), np.concatenate(N), np.concatenate(I),
                      color=layers[layer][2] + (1.0,))
            t.setdefault("roads", {})[layer] = rel
    georef["road_layers"] = [{"name": n, "width_m": w, "color": list(c)} for n, (w, _, c) in layers.items()]
    src = "Roads: OpenStreetMap contributors, Overture Maps Foundation (ODbL 1.0)"
    georef["sources"] = [s for s in georef.get("sources", []) if not s.startswith("Roads:")] + [src]
    with open(gpath, "w", encoding="utf-8") as f:
        json.dump(georef, f, indent=2)
    print("Segments per layer:", counts)
    print(f"Roads added to {args.pack}")


if __name__ == "__main__":
    main()
