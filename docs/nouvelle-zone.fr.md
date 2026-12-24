# Créer une carte pour sa ville

Une zone = un petit fichier dans `areas/`. Tlemcen et Alger sont fournies ; pour
Biskra, Oran ou ailleurs, on copie le fichier et on change le nom et le centre.

## 1. Préparer (une seule fois)

Compiler le moteur (voir le README), puis :

```bash
pip install -r scripts/requirements.txt
```

## 2. Décrire la zone

`areas/biskra.json` :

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

## 3. Lancer

```bash
python scripts/build_area.py areas/biskra.json
```

La commande télécharge le relief, l'occupation du sol et les bâtiments, construit
la carte 3D, calcule la couverture et l'affiche sur la carte. Le téléchargement
n'a lieu que la première fois ; il faut Internet à ce moment-là seulement.

## 4. Utiliser ses propres sites

```bash
python scripts/build_area.py areas/tlemcen.json --sites mes_sites.csv --antennas mes_antennes
```

La carte va dans un dossier qui finit par `_prive`, ignoré par Git. Garder aussi
son CSV et ses antennes **hors du dépôt**, ou dans `Data/`, lui aussi ignoré.
Attention : un jeu Unreal exporté contient toutes les cartes de `Content/TilePack`,
y compris les cartes `_prive`. Les retirer avant de partager un export.

Le CSV a une ligne par secteur. Celui enregistré par Excel (`;` et virgules
décimales) est accepté. Modèle : `samples/tlemcen_demo/sites.csv`.

| Colonne | Contenu | Obligatoire |
|---|---|---|
| `site`, `sector` | Nom du site, nom unique du secteur | oui |
| `lat`, `lon` | GPS WGS84 en degrés décimaux | oui |
| `height_m` | Hauteur de l'antenne au-dessus du sol | oui |
| `azimuth_deg` | Azimut, 0 = nord | oui |
| `freq_mhz` | Fréquence | oui |
| `mech_tilt_deg`, `elec_tilt_deg` | Tilts (0 si vide) | non |
| `pilot_power_dbm` | Puissance du signal de référence par RE (15,2 si vide) | non |
| `antenna` | Fichier `.msi` du dossier d'antennes, ou `default` | non |
| `losses_db` | Pertes de câbles (0 si vide) | non |

Avec un fichier `.msi`, le tilt électrique vient du fichier, pas du CSV.

## 5. Ajouter les détails des cellules (facultatif)

Avec `--info mes_infos.json`, la visionneuse affiche aussi les autres bandes, les PCI
et les KPI. Ce fichier n'est accepté qu'avec `--sites` et reste dans le dossier privé.

```json
{
  "cells": [{"name": "4SITE_A_4", "site": "SITE_A", "band": "L2100", "freq_mhz": 2162.5, "pci": 209, "azimuth_deg": 20}],
  "sites": {"SITE_A": {"name": "Centre", "kpi": {
    "scope": "site entier",
    "columns": [{"label": "Trafic DL", "unit": "Go/j"}],
    "rows": [["2026-12-21", 1900.5], ["2026-12-22", 2042.1]]}}}
}
```

Un clic sur une antenne ouvre la fiche de la cellule ; **Voir depuis l'antenne** place la
caméra à sa hauteur, dans son azimut et son tilt. La page relit `viewer/pack/cells.json`
toutes les 30 secondes : si un export remplace ce fichier, la fiche se met à jour.

## 6. Voir la carte

- **Navigateur :** `python -m http.server 8000 --directory viewer`, puis <http://localhost:8000>.
- **Unreal :** dans `Config/DefaultGame.ini`, mettre `PackDirectory=TilePack/biskra`,
  ou lancer le jeu avec `-AtlasPack=biskra`.

Le modèle n'est pas calibré : sans mesures terrain, les niveaux restent indicatifs.
