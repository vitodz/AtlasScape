# AtlasScape

Open-source 3D radio coverage planning that works offline, with demo maps of Tlemcen and Algiers.

AtlasScape computes mobile network coverage over real terrain and shows sites,
buildings and terrain in 3D. It uses only public data and does not need an online map API.

> **Status: early stage.** The propagation model is not calibrated against field
> measurements. Do not use the results for real network decisions.

## Try it in your browser

**[Open the live demo](https://vitodz.github.io/AtlasScape/)**: nothing to install, works on a phone too. The **Demo**
button starts a short guided tour. All sites in it are fictitious.

[![Web viewer: predicted level at a clicked place in Tlemcen](docs/images/web_demo.jpg)](https://vitodz.github.io/AtlasScape/)

## What you can do

- Fly over a city in 3D with its terrain, buildings and predicted coverage (RSRP, SINR, best server)
- Point at any place to see which site covers it; an arrow leads to the site when it is out of view
- Simulate a drive test on the roads, phone in idle mode: level, serving cell, reselections, weak
  dominance, pilot pollution and overshooting along a route, with a CSV log ([details](docs/drive-test.md))
- See the handover zones, where two cells are within 3 dB, and the neighbours of each cell
- Select a site and a cell, then click the ground or a building to read the predicted level there
- See the line of sight from the antenna to that place: green when clear, orange when partly blocked,
  red when the terrain or a building cuts it ([details](docs/line-of-sight.md))
- Stand in place of an antenna, with its real height, azimuth and tilt, and see what it sees
- In Unreal: change the azimuth or tilt, get the coverage computed again, and compare before, after and difference
- Build the map of your own city from open data with one command

![Unreal application: selected cell, level at a clicked place and antenna controls](docs/images/unreal_demo.jpg)

## What is in the repository

| Folder | Content |
|---|---|
| `Core/` | Radio engine and command-line tool in C++17, no third-party dependency |
| `scripts/` | Python tools that turn open data into offline maps |
| `viewer/` | three.js page to inspect a map without Unreal |
| `Unreal/AtlasScape/` | Unreal Engine 5.9 project and plugin, with maps of Tlemcen (10 x 10 km) and Algiers (8 x 8 km) |
| `areas/` | One small file per city |
| `samples/` | Fictitious radio sites and the land-cover class table |

## Radio engine

- **Models:** SPM (adjustable K1 to K6), 3GPP TR 38.901 UMa and RMa, Okumura-Hata / COST-231, free space, with Deygout
  diffraction and clutter losses. Choose the model live in both viewers ([details](docs/models.md))
- **Results:** RSRP, best server, SINR, handover margin and next cell, pilot pollution, path loss, statistics per sector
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

## Build a map of any city

Each area is a small file in `areas/`. One command downloads the open data, builds the
3D map, computes the coverage and drapes it on the map:

```bash
pip install -r scripts/requirements.txt
python scripts/build_area.py areas/tlemcen.json
```

For another city, copy `areas/tlemcen.json` and change the name, centre and sites file.
The data is downloaded once; the calculation then runs offline.

To use your own sites and antenna files:

```bash
python scripts/build_area.py areas/tlemcen.json --sites my_sites.csv --antennas my_antennas
```

The result goes to a `_private` folder that Git ignores. See the
[area guide](docs/new-area.md) for the CSV columns.

## View the map in 3D

**In a browser:** `build_area.py` installs the map in the viewer. Serve the folder:

```bash
python -m http.server 8000 --directory viewer
```

Open <http://localhost:8000>. The page loads three.js from a CDN, so the viewer needs internet access.

The camera moves like in the Unreal editor: right drag to look around, left drag to go forward and turn,
middle drag to slide, wheel to go forward, right button with W A S D Q E to fly, F to focus. On a phone:
one finger moves the map, two fingers zoom and turn.

**In Unreal Engine 5.9:** open `Unreal/AtlasScape/AtlasScape.uproject`, let Unreal
compile the modules, then press Play. Press **C** to change the coverage layer and
**B** or **R** to show or hide buildings or roads. The map shown at start is `PackDirectory` in
`Config/DefaultGame.ini`. See the [Unreal guide](docs/unreal.md).

## Known limits

- The model needs calibration with drive-test measurements.
- Copernicus GLO-30 is a surface model: it includes buildings and trees, so
  diffraction can be counted twice in cities.
- The bundled maps have no landmarks. The scripts to add them are in `scripts/`.

## Roadmap

1. Calibrate SPM with measurements
2. Read GeoTIFF directly in the engine
3. Add more cities

## Contributing

Issues and pull requests are welcome. Please run the unit tests first, and never
submit confidential maps or real operator site data. Radio engineers: feedback on the model
and measurements that you are allowed to share are especially useful.

## Licence

Code: [MIT](LICENSE). Bundled map data: see [DATA_LICENSES.md](DATA_LICENSES.md).

AtlasScape is developed with the help of Claude Code.
