# Line of sight

Click a place on the map: a line joins the antenna to it, in the browser and in Unreal.

| Line | Meaning |
|---|---|
| Green | Clear: nothing on the line, and at least 60 % of the first Fresnel zone is free |
| Orange | Partly blocked: the line passes, but the terrain or a building is inside that zone |
| Red | No line of sight: the terrain or a building cuts the line |

A dark mark shows where the obstacle is. The card gives its type, its distance from the antenna and,
for a red line, its height above the line.

## Which antenna

- With a selected cell: its antenna.
- Without one: the antenna of the site that covers the place.

## How it is calculated

- The line goes from the antenna, at its real height on the mast, to 1.5 m above the ground or the roof
  you clicked. On a wall, it ends 0.5 m in front of it.
- The terrain is read every 5 m, on the surface drawn on the screen.
- Every building of the map counts, also when the buildings are hidden.
- The curvature of the Earth is included, with the usual 4/3 radius.
- The size of the Fresnel zone depends on the frequency of the cell.

## Limits

- The buildings are simple boxes. Many have a default height, because the open data does not give the real one.
- The terrain is a surface model (Copernicus GLO-30, 30 m): it already includes part of the buildings and trees.
- Trees, cars and landmarks are not obstacles.
- The predicted RSRP does not use the 3D buildings: it comes from the propagation model, the terrain and the
  land cover. A red line with a good level is therefore possible, and common in a city, where the signal
  arrives by reflection and diffraction.

The calculation is in [`Core/src/los.cpp`](../Core/src/los.cpp), and in JavaScript in
[`viewer/index.html`](../viewer/index.html).
