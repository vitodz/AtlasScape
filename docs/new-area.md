# Build a map of your city

One area = one small file in `areas/`. Tlemcen and Algiers are included. For Biskra,
Oran or anywhere else, copy a file and change the name and the centre.

## 1. Prepare (once)

Compile the engine (see the README), then:

```bash
pip install -r scripts/requirements.txt
```

## 2. Describe the area

`areas/biskra.json`:

```json
{
  "name": "Biskra",
  "center": [34.850, 5.728],
  "size_km": 10,
  "sites": "samples/biskra/sites.csv",
  "radius_m": 8000,
  "resolution_m": 25
}
```

## 3. Run

```bash
python scripts/build_area.py areas/biskra.json
```

The command downloads the terrain, land cover, buildings and roads, builds the 3D map,
computes the coverage and drapes it on the map. The download only happens the first
time, and that is the only moment when internet access is needed.

## 4. Use your own sites

```bash
python scripts/build_area.py areas/tlemcen.json --sites my_sites.csv --antennas my_antennas
```

The map goes to a folder ending in `_private`, which Git ignores. Keep your CSV and
antenna files **outside the repository** too, or in `Data/`, which is also ignored.
Warning: a packaged Unreal game contains every map of `Content/TilePack`, including
the `_private` ones. Remove them before you share a build.

The CSV has one row per sector. Files saved by Excel (`;` and decimal commas) are
accepted. Template: `samples/tlemcen_demo/sites.csv`.

| Column | Content | Required |
|---|---|---|
| `site`, `sector` | Site name, unique sector name | yes |
| `lat`, `lon` | WGS84 GPS position in decimal degrees | yes |
| `height_m` | Antenna height above ground | yes |
| `azimuth_deg` | Azimuth, 0 = north | yes |
| `freq_mhz` | Frequency | yes |
| `mech_tilt_deg`, `elec_tilt_deg` | Tilts (0 if empty) | no |
| `pilot_power_dbm` | Reference signal power per RE (15.2 if empty) | no |
| `antenna` | `.msi` file of the antenna folder, or `default` | no |
| `losses_db` | Cable losses (0 if empty) | no |

With an `.msi` file, the electrical tilt comes from the file, not from the CSV.

## 5. Add cell details (optional)

With `--info my_info.json`, the viewer also shows the other bands, the PCIs and the
KPIs. This file is only accepted together with `--sites` and stays in the private folder.

```json
{
  "cells": [{"name": "4SITE_A_4", "site": "SITE_A", "band": "L2100", "freq_mhz": 2162.5, "pci": 209, "azimuth_deg": 20}],
  "sites": {"SITE_A": {"name": "Downtown", "kpi": {
    "scope": "whole site",
    "columns": [{"label": "DL traffic", "unit": "GB/day"}],
    "rows": [["2026-12-21", 1900.5], ["2026-12-22", 2042.1]]}}}
}
```

Click an antenna to open the details of its cell. **View from the antenna** puts the
camera at its height, along its azimuth and tilt. With a cell selected, in that view or from
outside, click the ground or a building to read the predicted RSRP and SINR of the coverage
map at that place, and the next cell. The **Handover zones** layer shows where two cells of
the same frequency are within 3 dB, and the details of a cell list its handover neighbours.
This comes from the predicted levels only: no time to trigger, no measured handovers. The
**Pilot pollution** layer counts the cells within 6 dB of the best one. Maps built before these
layers existed need `python scripts/compute_coverage.py <map folder>` once more. The page reads `viewer/pack/cells.json` again every 30 seconds: if an
export replaces this file, the details are updated.

## 6. See the map

- **Browser:** `python -m http.server 8000 --directory viewer`, then <http://localhost:8000>.
  The **Demo** button starts an optional guided tour of all the features.
- **Unreal:** in `Config/DefaultGame.ini`, set `PackDirectory=TilePack/biskra`,
  or start the game with `-AtlasPack=biskra`.

Both viewers can show the map with several propagation models: see [models.md](models.md). For
a map made before this choice existed, or after an update of the engine, run
`python scripts/compute_coverage.py Unreal/AtlasScape/Content/TilePack/<map>`: only the
coverage is computed again, with the sites and options of the map.

The model is not calibrated: without field measurements, the levels are only indicative.
