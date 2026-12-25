# Simulated drive test

A car follows the roads between the places you choose and notes what a phone would report. **The
values are predictions, not measurements**: they are as good as the propagation model, which is
not calibrated.

In the web viewer, click **Drive test**; in Unreal, press **T**. Click the start, then the arrival.
Each further click adds a stop. The map needs a coverage and a `roads.json`
(see [new-area.md](new-area.md)).

## How it works

- **Route:** the shortest driving time on streets (30 km/h), main roads (50 km/h) and motorways
  (90 km/h). One-way streets are respected; if there is no other way they are ignored, and the
  panel says so. Traffic, traffic lights and turn restrictions are not simulated.
- **Levels:** read every 0.2 s of driving; one line per second is kept in the log. The antenna
  load of the other cells is 50 %, as in the SINR map.
- **Handover:** another cell must be at least 3 dB better during 0.32 s (event A3 of LTE). If the
  serving cell is not received any more, the change is immediate.
- **Ping-pong:** back to the previous cell in less than 5 s.
- **Tunnels:** no prediction. The phone keeps its cell.

There is no fast fading, no indoor loss and no failed handover: a real drive test varies more.

The web viewer only has the two strongest cells of each place. If the serving cell is the third
one, its level is taken as that of the second one. Unreal and the C++ engine use the exact level of
each cell, so small differences are normal.

## CSV log

| Column | Meaning |
| --- | --- |
| `source` | Always `simulated` |
| `model` | Propagation model, for example `spm`, or `map` if the map does not say |
| `time_s`, `distance_m`, `speed_kmh` | Along the route |
| `lat`, `lon` | WGS 84 |
| `cell`, `rsrp_dbm`, `sinr_db` | Serving cell; empty without service or in a tunnel |
| `event` | `handover from ...`, `ping-pong from ...`, `tunnel` or `no service` |

The calculation is in [`Core/src/drive.cpp`](../Core/src/drive.cpp), and in JavaScript in
[`viewer/index.html`](../viewer/index.html).
