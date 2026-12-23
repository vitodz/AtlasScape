# AtlasScape dans Unreal 5.9 — étape 1

Le projet `Unreal/AtlasScape` affiche la carte d'Alger hors ligne :
- **Terrain :** relief et fond de carte.
- **Bâtiments :** 57 223 boîtes grises.
- **Sites radio :** des assets Unreal (pylône et antennes orientées).
- **Sous la souris :** latitude, longitude, altitude, clutter et coordonnées UTM.

Tout le code est dans le plugin `Plugins/AtlasScape`. Les données de la carte sont
déjà incluses dans `Content/TilePack/alger` : aucun script à lancer.

## 1. Récupérer le projet

```bash
git clone https://github.com/vitodz/AtlasScape.git
```

## 2. Compiler et ouvrir

1. Faire un clic droit sur `AtlasScape.uproject`, puis
   **Generate Visual Studio project files**.
   - Si Windows demande la version, choisir **5.9**.
2. Double-cliquer sur `AtlasScape.uproject`.
   - Unreal propose de compiler les modules manquants : répondre **Oui**.
   - Si ça échoue, ouvrir `AtlasScape.sln` dans Visual Studio, choisir
     **Development Editor / Win64**, puis faire **Générer**. Le message d'erreur exact
     est dans la fenêtre « Sortie ».

## 3. Niveau et matériaux

Le niveau `Content/Maps/Main` et les matériaux `M_AtlasTerrain` et `M_AtlasBuilding`
sont inclus. Pour les recréer, exécuter `Scripts/setup_level_materials.py`, puis
`Scripts/place_map_in_main.py` dans l'éditeur (plugin Python activé).

## 4. Tester dans l'éditeur

Cliquer sur **Play**. On doit voir :
- **En haut à gauche :** « Chargement x / 31 », puis « Carte chargée : 16 tuiles, 2 sites (4 hors zone) ».
- **La carte d'Alger :** relief, mer et bâtiments gris.
- **En bas à gauche :** latitude, longitude, altitude, clutter et UTM sous la souris.
- **Les sites :** ALG_CENTRE et ALG_BOUZAREAH, avec leur nom au-dessus.
  Un clic sur un site affiche ses secteurs en bas à droite.

**Commandes :**

| Action | Effet |
|---|---|
| Clic gauche + glisser | Déplacer |
| Clic droit + glisser | Pivoter |
| Molette | Zoom |
| W / A / S / D ou flèches | Déplacer |
| Q / E | Tourner |
| Touche Origine (Home) | Vue d'ensemble |
| C | Couche de couverture suivante (RSRP, SINR, meilleur serveur, aucune) |
| B | Afficher ou masquer les bâtiments |

## 5. Exporter pour le navigateur (Web 5.9)

1. Menu **Platforms → Web → Package Project** (le nom peut être « Wasm »).
   Choisir un dossier de sortie.
2. Servir ce dossier en local, par exemple :
   ```bash
   python -m http.server 8000
   ```
3. Ouvrir `http://localhost:8000` dans **Chrome**.
   - Si Chrome se plaint de `SharedArrayBuffer` ou de « cross-origin isolation »,
     il faut un serveur qui envoie les en-têtes COOP/COEP. Utiliser alors le script
     ou le serveur fourni par Epic avec le build Web.

Les fichiers de la carte sont inclus dans le build (`DirectoriesToAlwaysStageAsUFS`).
Tout fonctionne donc **hors ligne**.

## Réglages utiles (acteur AtlasTilePack)

Pour régler la carte, la poser soi-même dans le niveau : **Place Actors**, chercher
« AtlasTilePack ». Ses options :

| Option | Rôle |
|---|---|
| `PackDirectory` | Dossier du tile pack sous `Content` (par défaut `TilePack/alger`) |
| `SitesFile` | Fichier CSV des sites, dans ce dossier |
| `CoverageLayer` | Couverture affichée : `rsrp`, `sinr`, `best_server`, ou vide |
| `CoverageOpacity` | Opacité de la couverture, de 0 à 1 |
| `bLoadBuildings`, `bLoadSites` | Activer ou masquer les couches |
| `SiteClass` | Une **Blueprint enfant d'AtlasSite** pour donner vos propres modèles 3D aux sites |
| `SiteVisualScale` | Grossissement des pylônes (×6 par défaut, sinon ils sont invisibles de loin) |
| `bFlipWinding` | À cocher si le terrain ou les bâtiments apparaissent « à l'envers » (faces invisibles) |
| `BaseUrl` | Secours : charger les tuiles par HTTP si elles ne sont pas sur le disque |

Fonctions Blueprint disponibles :
- `GeoToWorld` / `WorldToGeo` : GPS ↔ position Unreal ;
- `GroundAltitudeAt` : altitude du sol ;
- `ClutterAt` / `ClutterName` : classe de clutter et son nom ;
- `RaycastTerrain` : point du terrain visé par un rayon ;
- `GetSites` : liste des sites.

**Repère :** X = Est, Y = Sud, Z = Haut, en centimètres. Z = 0 correspond au niveau
de la mer, et l'origine est le centre du tile pack. C'est la même convention que
Cesium for Unreal.
