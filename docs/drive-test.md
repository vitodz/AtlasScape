# Simulated drive test (idle mode)

A car follows the roads with a phone in **idle mode**: the phone listens, camps on a cell and chooses
another one by itself. The result is what idle mode can show: coverage and cell selection.
**The values are predictions, not measurements**: they are as good as the propagation model, which
is not calibrated.

In the web viewer, click **Drive test**; in Unreal, press **T**. Click the start, then the arrival.
Each further click adds a stop. The map needs a coverage and a `roads.json`
(see [new-area.md](new-area.md)).

Everything that needs a connection or depends on the traffic is left out: SINR, throughput,
handovers, drops, voice quality.

## What it shows

| Result | Meaning |
| --- | --- |
| RSRP | Level of the cell the phone camps on: mean, lowest, share of the route at -105 dBm or more |
| No service | Even the best cell is not above Qrxlevmin |
| Reselections | The phone changes cell by itself |
| Weak dominance | The best cell is less than 3 dB above the next one |
| Pilot pollution | Four cells or more within 6 dB of the best one, best included |
| Overshooting | Three other sites or more are nearer than the site of the serving cell |

The shares are of the driving time outside tunnels. The dots of the route take the colours of the
layer shown: RSRP, best server, handover zones (gap to the next cell) or **Pilot pollution**, a map
layer that counts the cells within 6 dB everywhere.

## Settings

| Setting | Default | Meaning |
| --- | --- | --- |
| Qrxlevmin | -120 dBm | A cell must be above it to be used (criterion S) |
| Qhyst | 4 dB | Another cell must be better by more than this (criterion R)... |
| Treselection | 1 s | ...for this long |

Use the values of your network. Qoffset, cell priorities, other frequencies, RSRQ and the sleep
cycle of the phone (DRX) are not simulated.

## How it works

- **Route:** the shortest driving time on streets (30 km/h), main roads (50 km/h) and motorways
  (90 km/h). One-way streets are respected; if there is no other way they are ignored, and the
  panel says so. Traffic, traffic lights and turn restrictions are not simulated.
- **Levels:** read every 0.2 s of driving; one line per second is kept in the log.
- **Lost cell:** if the serving cell falls to Qrxlevmin and another one is above it, the change is
  immediate.
- **Tunnels:** no prediction. The phone keeps its cell.

There is no fast fading and no loss inside the car: a real drive test varies more.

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
| `cell`, `rsrp_dbm` | Cell the phone camps on; empty without service or in a tunnel |
| `dominance_db` | Best cell above the next one; empty if there is no other |
| `cells_within_6db` | Best cell included, 6 = 6 or more |
| `site_distance_m`, `overshooting` | Distance to the serving site; 1 if it overshoots |
| `event` | `reselection from ...`, `tunnel` or `no service` |

The calculation is in [`Core/src/drive.cpp`](../Core/src/drive.cpp), and in JavaScript in
[`viewer/index.html`](../viewer/index.html).
