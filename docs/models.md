# Propagation models

The model gives the loss between an antenna and a place. None of them is calibrated here:
compare them, then keep the one that fits your own drive-test measurements.

| Name (`--model`) | In the viewers | Made for |
|---|---|---|
| `spm` (default) | SPM | Standard model with land cover, K1 to K6 can be calibrated |
| `uma` | 3GPP UMa | Towns, masts above the roofs (TR 38.901) |
| `rma` | 3GPP RMa | Countryside (TR 38.901) |
| `hata-suburban` | Hata suburban | Edge of towns |
| `hata-rural` | Hata rural | Open country, no obstacle: optimistic |
| `fspl` | Free space | Only the distance and the terrain: the best possible case |
| `hata`, `hata-dense` | not listed | Towns. Before calibration, `hata` gives the same map as `spm` |

- **Browser:** *Layers*, *Propagation model*. The maps are computed in advance.
- **Unreal:** the list under the legend, or the M key. The map is computed at once, also with
  the azimuths and tilts you changed.
- **Command line:** `atlasscape coverage --model uma ...`; `atlasscape models` gives the list.

## How they are used

- **Terrain:** every model adds the Deygout diffraction over the hills.
- **Land cover:** the losses of the clutter table are relative to a built-up area, so they are
  only used by the models made for one: `spm`, `uma`, `hata` and `hata-dense`.
- **Hata** is the Okumura-Hata formula up to 1500 MHz, and COST-231 Hata above. It was made for
  1 to 20 km, 150 to 2000 MHz and antennas at 30 m or more: elsewhere it is extrapolated.
- **3GPP:** the line-of-sight and the blocked losses are averaged with the line-of-sight
  probability of the report. Behind a hill, only the blocked loss is used. The height is the one
  of the mast above its ground. RMa uses the default 5 m buildings and 20 m streets. Far from
  the site (above about 5 km for UMa, 10 km for RMa) the formulas are extrapolated.

To add a model: its formula in `Core/src/propagation.cpp`, and a line in `modelChoices()`. The
scripts and both viewers then show it.
