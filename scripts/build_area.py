#!/usr/bin/env python3
"""Build a complete AtlasScape area (map + radio coverage) with one command.

    python scripts/build_area.py areas/tlemcen.json
    python scripts/build_area.py areas/tlemcen.json --sites my_sites.csv --antennas my_antennas/

An area is a small JSON file: copy areas/tlemcen.json, change the name and the centre, run again.
  name, center [lat, lon], size_km, sites (CSV), radius_m, resolution_m
  optional, for large maps: tile_km (2) and step_m (30, terrain detail)
  optional: engine_options, e.g. ["--k1", "20"]  (see atlasscape --help)

Steps: download terrain, land cover and buildings (once, kept in Data/), build the 3D tile pack,
compute the coverage, drape it on the map, and install the map in viewer/.

Your own sites stay private: with --sites, the map goes to a folder ending in "_private",
which Git ignores. CSV files saved by Excel (";" and decimal commas) are accepted.
Needs: pip install -r scripts/requirements.txt, and the compiled engine (see README).
"""
import argparse
import csv
import io
import json
import math
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPTS = os.path.join(ROOT, "scripts")
PACKS = os.path.join(ROOT, "Unreal", "AtlasScape", "Content", "TilePack")
NUMBERS = ("lat", "lon", "height_m", "azimuth_deg", "mech_tilt_deg", "elec_tilt_deg", "pilot_power_dbm",
           "freq_mhz", "losses_db")
COLUMNS = ("site", "sector", "lat", "lon", "height_m", "azimuth_deg", "mech_tilt_deg", "elec_tilt_deg",
           "pilot_power_dbm", "freq_mhz", "antenna", "losses_db")
REQUIRED = ("site", "sector", "lat", "lon", "height_m", "azimuth_deg", "freq_mhz")
DEFAULTS = {"mech_tilt_deg": "0", "elec_tilt_deg": "0", "pilot_power_dbm": "15.2", "antenna": "default", "losses_db": "0"}


def run(*cmd):
    print("\n> " + " ".join(os.path.basename(str(c)) if i < 2 else str(c) for i, c in enumerate(cmd)), flush=True)
    if subprocess.run([str(c) for c in cmd], cwd=ROOT).returncode != 0:
        sys.exit(f"Failed: {os.path.basename(str(cmd[0]))} {os.path.basename(str(cmd[1]))}")


def run_together(cmds):
    """Runs independent downloads at the same time."""
    jobs = []
    for cmd in cmds:
        print("> " + " ".join(os.path.basename(str(c)) if i < 2 else str(c) for i, c in enumerate(cmd)), flush=True)
        jobs.append((cmd, subprocess.Popen([str(c) for c in cmd], cwd=ROOT)))
    failed = [os.path.basename(str(cmd[1])) for cmd, job in jobs if job.wait() != 0]
    if failed:
        sys.exit("Failed: " + ", ".join(failed))


def bbox(center, half_m):
    dlat = half_m / 110540.0
    dlon = half_m / (111320.0 * math.cos(math.radians(center[0])))
    return [f"{v:.5f}" for v in (center[0] - dlat, center[1] - dlon, center[0] + dlat, center[1] + dlon)]


def read_sites(path, antennas):
    """Checks a sites CSV and returns (comment lines, clean rows). Stops with a clear message on errors."""
    raw = open(path, "rb").read()
    try:
        text = raw.decode("utf-8-sig")
    except UnicodeDecodeError:
        text = raw.decode("cp1252")
    lines = [ln for ln in text.splitlines() if ln.strip(" ;,\t")]
    comments = [ln.rstrip(" ;,\t") for ln in lines if ln.startswith("#")]
    body = [ln for ln in lines if not ln.startswith("#")]
    if len(body) < 2:
        sys.exit(f"{path}: no sites found")
    sep = max(";\t,", key=body[0].count)
    table = csv.DictReader(io.StringIO("\n".join(body)), delimiter=sep)
    table.fieldnames = [(h or "").strip().lower() for h in table.fieldnames]
    missing = [c for c in REQUIRED if c not in table.fieldnames]
    if missing:
        sys.exit(f"{path}: missing columns {', '.join(missing)}\nExpected: {','.join(COLUMNS)}")
    rows, errors, seen = [], [], set()
    for i, src in enumerate(table, 1):
        row = {c: (src.get(c) or "").strip() or DEFAULTS.get(c, "") for c in COLUMNS}
        where = f"row {i} ({row['sector'] or row['site'] or '?'})"
        for c in NUMBERS:
            row[c] = row[c].replace(",", ".")
            try:
                if not math.isfinite(float(row[c])):
                    raise ValueError
            except ValueError:
                errors.append(f"{where}: {c} = '{row[c]}' is not a number")
                row[c] = "nan"
        if abs(float(row["lat"])) > 90 or abs(float(row["lon"])) > 180:
            errors.append(f"{where}: wrong GPS position (decimal degrees expected, WGS84)")
        if not row["site"] or not row["sector"]:
            errors.append(f"{where}: site and sector names are required")
        elif row["sector"] in seen:
            errors.append(f"{where}: this sector name is used twice")
        seen.add(row["sector"])
        for c in ("site", "sector", "antenna"):
            if "," in row[c] or ";" in row[c]:
                errors.append(f"{where}: {c} must not contain , or ;")
        if row["antenna"].lower() == "default":
            row["antenna"] = "default"
        elif not antennas:
            errors.append(f"{where}: antenna '{row['antenna']}' needs --antennas FOLDER (or write 'default')")
        else:
            # The engine needs the exact file name; the extension is optional in the CSV.
            names = [row["antenna"] + ext for ext in ("", ".msi", ".MSI", ".txt")]
            found = next((n for n in names if os.path.isfile(os.path.join(antennas, n))), None)
            if found:
                row["antenna"] = found
            else:
                errors.append(f"{where}: antenna file '{row['antenna']}' not found in {antennas}")
        rows.append(row)
    if errors:
        more = f"\n  ... and {len(errors) - 20} more" if len(errors) > 20 else ""
        sys.exit(f"{path}: {len(errors)} problem(s)\n  " + "\n  ".join(errors[:20]) + more)
    return comments, rows


def pack_matches(pack, center, size_km):
    """True if the pack on disk is the map of this area."""
    try:
        with open(os.path.join(pack, "georef.json"), encoding="utf-8") as f:
            geo = json.load(f)
    except (OSError, ValueError):
        return False
    o, tiles = geo["origin_wgs84"], geo["tiles"]
    width = max(t["min_e"] + t["size_m"] for t in tiles) - min(t["min_e"] for t in tiles)
    return (abs(o["lat"] - center[0]) < 1e-6 and abs(o["lon"] - center[1]) < 1e-6 and
            0 <= width - size_km * 1000 < tiles[0]["size_m"])


def find_engine(explicit):
    names = [explicit] if explicit else [os.path.join(ROOT, d, n) for d in ("build", "Core/build")
                                         for n in ("Release/atlasscape.exe", "atlasscape.exe", "atlasscape")]
    for n in names:
        if os.path.isfile(n):
            return os.path.abspath(n)
    sys.exit("AtlasScape engine not found. Compile it first (see README) or use --engine PATH.")


PATHS = ("dem", "clutter", "clutter-table", "sites", "antennas")


def parse_options(items):
    """["--k1", "20", "--no-diffraction"] -> {"k1": "20", "no-diffraction": "1"}, like the engine."""
    out, name = {}, None
    for x in map(str, items):
        if x.startswith("--"):
            name = x[2:]
            out[name] = "1"
        elif name:
            out[name], name = x, None
        else:
            sys.exit(f"engine_options: unexpected value {x}")
    return out


def relative(path, folder):
    """Path from the pack folder; absolute only if it is on another drive."""
    try:
        return os.path.relpath(path, folder).replace(os.sep, "/")
    except ValueError:
        return os.path.abspath(path).replace(os.sep, "/")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("area", help="area file, e.g. areas/tlemcen.json")
    ap.add_argument("--sites", help="your own sites CSV (the result stays out of Git)")
    ap.add_argument("--info", help="JSON with cell and KPI details shown in the viewer (see docs/new-area.md)")
    ap.add_argument("--antennas", help="folder with your .msi antenna files")
    ap.add_argument("--engine", help="path of the atlasscape program (default: found in build/)")
    ap.add_argument("--rebuild-map", action="store_true", help="download and build the map again")
    ap.add_argument("--no-viewer", action="store_true", help="do not copy the result to viewer/")
    args = ap.parse_args()

    with open(args.area, encoding="utf-8") as f:
        area = json.load(f)
    area_id = os.path.splitext(os.path.basename(args.area))[0]
    if not re.fullmatch(r"[A-Za-z0-9_-]+", area_id):
        sys.exit("The area file name may only contain letters, digits, - and _")
    if area_id.endswith(("_private", "_prive")):
        sys.exit("Names ending in _private or _prive are reserved for maps with your own sites")
    center, size_m = area["center"], area["size_km"] * 1000.0
    radius, res = area.get("radius_m", 8000), area.get("resolution_m", 25)
    antennas = os.path.abspath(args.antennas) if args.antennas else None
    # Check everything that can be wrong before the long downloads.
    engine = find_engine(args.engine)
    if args.info:
        if not args.sites:
            sys.exit("--info needs --sites, so that the details stay in a private folder")
        with open(args.info, encoding="utf-8") as f:
            json.load(f)
    comments, rows = read_sites(args.sites or os.path.join(ROOT, area["sites"]), antennas)

    # ---- map, from public data (kept and reused)
    data = os.path.join(ROOT, "Data", area_id)
    os.makedirs(data, exist_ok=True)
    dem, clutter, buildings = (os.path.join(data, n) for n in ("dem", "clutter", "buildings.geojson"))
    table = os.path.join(ROOT, "samples", "clutter", "worldcover_classes.csv")
    pack = os.path.join(PACKS, area_id)
    if args.sites:
        # Your own sites: everything stays in a folder that Git ignores.
        private = pack + "_private"
        if (not args.rebuild_map and pack_matches(pack, area["center"], area["size_km"]) and
                not pack_matches(private, area["center"], area["size_km"])):
            shutil.copytree(pack, private, dirs_exist_ok=True)
        pack = private
    wide = bbox(center, size_m / 2 + radius + 2000)
    near = bbox(center, size_m / 2 + 200)
    # The map is reused only if the area (centre, size, radius) has not changed.
    stamp_path = os.path.join(data, "area.json")
    stamp = {"wide": wide, "near": near, "size_km": area["size_km"]}
    try:
        with open(stamp_path, encoding="utf-8") as f:
            old = json.load(f)
    except (OSError, ValueError):
        old = {}
    py = sys.executable
    same = not args.rebuild_map
    jobs = []
    if not (same and old.get("wide") == wide and os.path.isfile(dem + ".hdr") and os.path.isfile(clutter + ".hdr")):
        jobs.append([py, os.path.join(SCRIPTS, "fetch_copernicus_dem.py"), "--bbox", *wide, "--out", dem,
                     "--cache", os.path.join(ROOT, "Data", "dem_cache")])
        jobs.append([py, os.path.join(SCRIPTS, "fetch_worldcover.py"), "--bbox", *wide, "--out", clutter])
    if not (same and pack_matches(pack, center, area["size_km"])):
        if not (same and old.get("near") == near and os.path.isfile(buildings)):
            jobs.append([py, os.path.join(SCRIPTS, "fetch_overture_buildings.py"), "--bbox", *near, "--out", buildings])
        build = True
    else:
        build = False
    if jobs:
        print("Downloading public data (a few minutes the first time)")
        run_together(jobs)
    with open(stamp_path, "w", encoding="utf-8") as f:
        json.dump(stamp, f)
    if build:
        run(py, os.path.join(SCRIPTS, "build_tile_pack.py"), "--center", *center, "--size-km", area["size_km"],
            "--dem", dem, "--clutter", clutter, "--clutter-table", table, "--buildings", buildings, "--out", pack,
            "--tile-km", area.get("tile_km", 2), "--step", area.get("step_m", 30))

    # ---- sites
    sites_csv = os.path.join(pack, "sites.csv")
    with open(sites_csv, "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(c + "\n" for c in comments) + ",".join(COLUMNS) + "\n")
        f.writelines(",".join(r[c] for c in COLUMNS) + "\n" for r in rows)

    if args.info:
        shutil.copyfile(args.info, os.path.join(pack, "cells.json"))

    # ---- coverage of the map area
    georef_path = os.path.join(pack, "georef.json")
    with open(georef_path, encoding="utf-8") as f:
        geo = json.load(f)
    geo["name"] = area["name"]
    geo["demo_sites"] = not args.sites
    with open(georef_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(geo, f, indent=2, ensure_ascii=False)
        f.write("\n")
    p, tiles = geo["projection"], geo["tiles"]
    utm = [p["origin_easting"] + min(t["min_e"] for t in tiles), p["origin_northing"] + min(t["min_n"] for t in tiles),
           p["origin_easting"] + max(t["min_e"] + t["size_m"] for t in tiles),
           p["origin_northing"] + max(t["min_n"] + t["size_m"] for t in tiles)]
    results = os.path.join(ROOT, "Data", "results", os.path.basename(pack))
    options = {"dem": dem + ".bil", "clutter": clutter + ".bil", "clutter-table": table, "sites": sites_csv,
               "utm-zone": p["zone"], "area": ",".join(f"{v:.3f}" for v in utm), "radius": radius, "res": res}
    if antennas:
        options["antennas"] = antennas
    options.update(parse_options(area.get("engine_options", [])))
    run(engine, "coverage", *(x for k, v in options.items() for x in ("--" + k, v)), "--out", results)
    run(py, os.path.join(SCRIPTS, "build_coverage_layers.py"), "--results", results, "--pack", pack)
    # Same options for the 3D application, which computes again when an antenna is turned or tilted.
    with open(os.path.join(pack, "coverage", "compute.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump({n: relative(v, pack) if n in PATHS else str(v) for n, v in options.items()}, f, indent=1)
        f.write("\n")

    if not args.no_viewer:
        viewer_pack = os.path.join(ROOT, "viewer", "pack")
        if os.path.isdir(viewer_pack):
            shutil.rmtree(viewer_pack)
        shutil.copytree(pack, viewer_pack)
    name = os.path.basename(pack)
    print(f"\n{area['name']} is ready: {len({r['site'] for r in rows})} sites, {len(rows)} sectors.")
    if not args.no_viewer:
        print("  Browser: python -m http.server 8000 --directory viewer   then open http://localhost:8000")
    print(f"  Unreal:  in Config/DefaultGame.ini, set PackDirectory=TilePack/{name}")


if __name__ == "__main__":
    main()
