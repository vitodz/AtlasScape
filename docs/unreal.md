# AtlasScape in Unreal 5.9

The project `Unreal/AtlasScape` shows an offline map, Tlemcen by default:
- **Terrain:** relief and base map.
- **Buildings:** grey boxes (28,764 in Tlemcen).
- **Radio sites:** Unreal actors (mast and oriented antennas).
- **Under the mouse:** latitude, longitude, altitude, clutter and UTM coordinates.

All the code is in the plugin `Plugins/AtlasScape`. The map data is already included in
`Content/TilePack/tlemcen` and `alger` (Algiers): there is no script to run.
For another city, see [Build a map of your city](new-area.md).

## 1. Get the project

```bash
git clone https://github.com/vitodz/AtlasScape.git
```

## 2. Compile and open

1. Right-click `AtlasScape.uproject`, then **Generate Visual Studio project files**.
   - If Windows asks for the version, choose **5.9**.
2. Double-click `AtlasScape.uproject`.
   - Unreal offers to compile the missing modules: answer **Yes**.
   - If that fails, open `AtlasScape.sln` in Visual Studio, choose
     **Development Editor / Win64**, then **Build**. The exact error message is in the
     Output window.

## 3. Level and materials

The level `Content/Maps/Main` and the materials `M_AtlasTerrain` and `M_AtlasBuilding`
are included. To create them again, run `Scripts/setup_level_materials.py`, then
`Scripts/place_map_in_main.py` in the editor (Python plugin enabled).

## 4. Test in the editor

Click **Play**. You should see:
- **Top left:** the progress, then "Map loaded: 25 tiles, 6 sites (0 outside the area)".
- **The map of Tlemcen:** terrain, radio coverage and grey buildings.
- **Bottom left:** latitude, longitude, altitude, clutter and UTM under the mouse.
- **The sites:** TLM_DEMO_1 to TLM_DEMO_6 (fictitious), with their name above them.
  Click a site to show its sectors at the bottom right.

**Controls:**

| Action | Effect |
|---|---|
| Right drag | Look around, on the spot |
| Any mouse button held + W / A / S / D | Fly forward, left, back, right |
| Any mouse button held + Q / E | Fly down / up |
| Any mouse button held + Z / C | Wider / narrower view, back to normal on release |
| Left drag | Up and down: forward and back. Sideways: turn |
| Middle drag, or left + right drag | Slide sideways, up and down |
| Wheel | Forward, back |
| Right button held + wheel | Flight speed (shown at the top right) |
| Alt + left / right / middle drag | Orbit / closer, further / slide |
| Arrows, Page Up / Page Down | Fly without the mouse |
| F | Go to the clicked place, the selected site or the car |
| Home | Overview |
| C (no mouse button held) | Next coverage layer (RSRP, SINR, best server, handover zones, pilot pollution, none) |
| M | Next propagation model |
| B | Show or hide the buildings |
| R | Show or hide the roads |
| T | Open or close the simulated drive test |
| Space | Start or pause the drive test |
| Click a site or an antenna | Select the site or the cell; the area it covers shines. Click it again to leave it |
| Click the map | Show the site that covers the place; its area shines |
| Click an empty place or the sky | The light stops |
| V | Enter or leave the view from the antenna |
| N | Next cell of the site |

The camera moves like in a perspective view of the Unreal editor: same gestures, directions and
mouse sensitivity. One difference: the speed also follows the height above the ground, so the
same keys cross the whole map from high up and move slowly between the buildings. In the view
from an antenna the camera stays at the antenna: it only looks around and zooms.

With a coverage layer on, the site and cell that cover the place are shown beside the mouse.
If that site is out of view, an orange arrow at the edge of the screen points to it. Click the
arrow: the camera steps back until the site is in view, still looking at the place. The light
needs the included `M_AtlasTerrain` material; another terrain material works without it.

The **Sites and cells** list on the right can also be used to choose. When you choose a
cell, the camera takes the place of the antenna: at its height, with its azimuth and tilt.
You see what the cell sees. Drag (either button) or use the arrows to look around, the wheel to zoom, and
**Recentre** to return to the axis of the cell. This changes neither the cell nor the
computed coverage. **Leave** (or V) shows the cell from outside.

While a cell is selected, in this view or from outside, click the ground or a building to
show the result at that place: RSRP of the cell, best cell and its RSRP, SINR, distance. A
clicked building also shows its details. The level is the outdoor one, 1.5 m above ground, in
the grid cell of the calculation (25 or 50 m): it is not the level inside the building or on
its roof. The point disappears when you leave the antenna view or change site. From outside, a
click on the sky leaves the cell. Without a selected cell, buildings do not respond to clicks
(option `bPickBuildingsOutside`). A map made before this feature has no building details: run
`build_area.py` again with `--rebuild-map`.

A line joins the antenna to the place: green when the line of sight is clear, orange when it is partly
blocked, red when the terrain or a building cuts it. See [line of sight](line-of-sight.md).

From afar, masts are drawn 6 times larger so that they stay visible. They return to their
real size when the camera comes within 200 m, or when a line of sight starts from them.

### Simulate a drive test

Press **T**, then click the start and the arrival. A car follows the roads with a phone in idle
mode and shows the predicted RSRP, the cell it camps on, the reselections, weak dominance, pilot
pollution and overshooting. Click Qrxlevmin, Qhyst or Treselection to change them. Click the graph to move the car, or the map to
go further. **Save CSV** writes the log in `Saved/AtlasScape/`. See [drive-test.md](drive-test.md).

### Choose the propagation model

The **Propagation model** list, under the legend, changes the model of the whole map (see
[models.md](models.md)). The terrain profiles are kept in memory, so the new map takes less
than a second. The azimuths and tilts you changed stay, and **Before** is computed with the
same model: it only shows the effect of the antennas. The choice is not kept for the next
time; to change the model a map starts with, add `"engine_options": ["--model", "uma"]` to its
area file. Like the changes of antenna, this needs `coverage/compute.json` and `Data/`.

### Change the azimuth or the tilt

When a cell is selected, the buttons at the bottom (**Azimuth -5 / -1 / +1 / +5**,
**Tilt -1 / +1**) turn or tilt the antenna, and the coverage is computed again straight
away with the same engine as `build_area.py`. In the view from the antenna, **Aim here**
points the antenna where the camera is looking. Then:

- **Before**, **After** and **Difference** compare the two results (green: better, red: worse);
- **Undo** returns the cell to its original values;
- **Save** keeps the azimuth and tilt of every changed cell. They come back the next time
  the map is opened, and the coverage is computed with them.

With the `default` antenna, the electrical tilt changes first (0 to 12°), then the
mechanical tilt. With an antenna file, only the mechanical tilt changes. Only the cells of
`sites.csv` are computed again.

The settings are written to `Saved/AtlasScape/<map>_antennas.csv` (in the Unreal project
folder, ignored by Git). The files of the map do not change, so **Before** and **Undo**
always work. To forget a setting: **Undo**, then **Save**. The browser viewer and
`build_area.py` do not read this file: for them, copy the values to the sites file.

The recalculation reads `coverage/compute.json` and the data in `Data/`, both created by
`build_area.py`. If they are missing, the map opens normally, without these buttons.

The **Fly over between sites** box sets how the camera moves to another site. Ticked: the
camera climbs, turns towards the site, then goes to it. Unticked: a short, direct move.

The coverage colours are blended between the computed points, so no squares are visible.
Only the drawing is smoothed: the value read under the mouse is still the computed one.

## 5. Export for the browser (Web 5.9)

1. Menu **Platforms → Web → Package Project** (it may be called "Wasm").
   Choose an output folder.
2. Serve that folder locally, for example:
   ```bash
   python -m http.server 8000
   ```
3. Open `http://localhost:8000` in **Chrome**.
   - If Chrome complains about `SharedArrayBuffer` or cross-origin isolation, the server
     must send the COOP/COEP headers. In that case use the script or server that Epic
     supplies with the Web build.

The map files are included in the build (`DirectoriesToAlwaysStageAsUFS`), so everything
works **offline**.

## Useful settings (AtlasTilePack actor)

To adjust the map, place it in the level yourself: **Place Actors**, search for
"AtlasTilePack". Its options:

| Option | Purpose |
|---|---|
| `PackDirectory` | Tile pack folder under `Content`; the default is in `Config/DefaultGame.ini` |
| `SitesFile` | Sites CSV file, in that folder |
| `CoverageLayer` | Coverage shown: `rsrp`, `sinr`, `best_server`, `handover`, `overlap`, or empty |
| `CoverageOpacity` | Coverage opacity, from 0 to 1 |
| `bLoadBuildings`, `bLoadSites` | Turn the layers on or off |
| `SiteClass` | A **Blueprint child of AtlasSite**, to give the sites your own 3D models |
| `SiteVisualScale` | Mast enlargement (×6 by default, otherwise they cannot be seen from afar) |
| `bFlipWinding` | Tick it if the terrain or the buildings look inside out (invisible faces) |
| `BaseUrl` | Fallback: load the tiles over HTTP if they are not on disk |

Blueprint functions:
- `GeoToWorld` / `WorldToGeo`: GPS ↔ Unreal position;
- `GroundAltitudeAt`: ground altitude;
- `ClutterAt` / `ClutterName`: clutter class and its name;
- `RaycastTerrain`: terrain point hit by a ray;
- `GetSites`: list of the sites.

**Frame:** X = East, Y = South, Z = Up, in centimetres. Z = 0 is sea level, and the origin
is the centre of the tile pack. This is the same convention as Cesium for Unreal.
