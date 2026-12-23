# AtlasScape

Open-source 3D radio coverage planning that works offline, with a first demo on Algiers.

AtlasScape computes mobile network coverage over real terrain and shows sites,
buildings and terrain in 3D. It uses only public data and does not need an online map API.

> **Status: early stage.** The propagation model is not calibrated against field
> measurements. Do not use the results for real network decisions.

![RSRP coverage around Algiers, fictitious sites](docs/images/alger_demo_rsrp.png)

## What is in the repository

| Folder | Content |
|---|---|
| `Core/` | Radio engine and command-line tool in C++17, no third-party dependency |
| `scripts/` | Python tools that turn open data into offline maps |
| `viewer/` | three.js page to inspect a map without Unreal |
| `Unreal/AtlasScape/` | Unreal Engine 5.9 project and plugin, with an 8 x 8 km map of Algiers |
| `samples/` | Fictitious radio sites and the land-cover class table |

## Radio engine

- **Models:** free space, Okumura-Hata / COST-231, SPM (adjustable K1 to K6), Deygout diffraction, clutter losses
- **Results:** RSRP, best server, SINR, path loss, statistics per sector
- **Input:** ESRI BIL/HDR rasters, Planet/MSI antenna files, CSV sites
- **Output:** BIL rasters, PNG images, and WGS84 bounds for draping in 3D

## Build and test

Needs CMake and a C++17 compiler.

```bash
cmake -S Core -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
./build/atlasscape_tests
```

With Visual Studio, the programs are in `build/Release/`.

## Run the Algiers demo

```bash
pip install numpy pillow
python scripts/fetch_copernicus_dem.py --bbox 36.60 2.85 36.85 3.25 --out Data/dem/alger_dem
./build/atlasscape coverage --dem Data/dem/alger_dem.bil --sites samples/alger_demo/sites.csv --res 25 --radius 8000 --out Data/results/alger_demo
python scripts/preview_coverage.py --results Data/results/alger_demo --dem Data/dem/alger_dem --sites samples/alger_demo/sites.csv --layer rsrp --out preview.png
```

The elevation data is downloaded once; the calculation then runs offline.

## Drape the coverage on the 3D map

The bundled Algiers map already includes the demo coverage. To use your own results:

```bash
python scripts/build_coverage_layers.py --results Data/results/alger_demo --pack Unreal/AtlasScape/Content/TilePack/alger
```

It adds RSRP, SINR and best server layers to the map. Both 3D viewers show them with
a legend and the value under the mouse.

## View the map in 3D

**In a browser:** copy the bundled map next to the viewer, then serve the folder.

```bash
cp -r Unreal/AtlasScape/Content/TilePack/alger viewer/pack
cp samples/alger_demo/sites.csv viewer/
python -m http.server 8000 --directory viewer
```

Open <http://localhost:8000>. The page loads three.js from a CDN, so the viewer needs internet access.

**In Unreal Engine 5.9:** open `Unreal/AtlasScape/AtlasScape.uproject`, let Unreal
compile the modules, then press Play. Press **C** to change the coverage layer and
**B** to show or hide buildings. See the [guide in French](docs/unreal.fr.md).

## Known limits

- The model needs calibration with drive-test measurements.
- Copernicus GLO-30 is a surface model: it includes buildings and trees, so
  diffraction can be counted twice in cities.
- The bundled map has no roads or landmarks. The scripts to add them are in `scripts/`.

## Roadmap

1. Calibrate SPM with measurements
2. Read GeoTIFF directly in the engine
3. Add more cities

## Contributing

Issues and pull requests are welcome. Please run the unit tests first, and never
submit confidential maps or real operator site data.

## Licence

Code: [MIT](LICENSE). Bundled map data: see [DATA_LICENSES.md](DATA_LICENSES.md).

AtlasScape is developed with the help of Claude Code.
