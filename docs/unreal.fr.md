# AtlasScape dans Unreal 5.9 — étape 1

Le projet `Unreal/AtlasScape` affiche une carte hors ligne, Tlemcen par défaut :
- **Terrain :** relief et fond de carte.
- **Bâtiments :** des boîtes grises (28 764 à Tlemcen).
- **Sites radio :** des assets Unreal (pylône et antennes orientées).
- **Sous la souris :** latitude, longitude, altitude, clutter et coordonnées UTM.

Tout le code est dans le plugin `Plugins/AtlasScape`. Les données de la carte sont
déjà incluses dans `Content/TilePack/tlemcen` et `alger` : aucun script à lancer.
Pour une autre ville, voir [Créer une carte pour sa ville](nouvelle-zone.fr.md).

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
- **En haut à gauche :** la progression, puis « Carte chargée : 25 tuiles, 6 sites (0 hors zone) ».
- **La carte de Tlemcen :** relief, couverture radio et bâtiments gris.
- **En bas à gauche :** latitude, longitude, altitude, clutter et UTM sous la souris.
- **Les sites :** TLM_DEMO_1 à TLM_DEMO_6 (fictifs), avec leur nom au-dessus.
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
| Clic sur un site ou une antenne | Sélectionner le site ou la cellule |
| V | Entrer dans la vue depuis l'antenne, ou en sortir |
| N | Cellule suivante du site |

La liste **Sites et cellules**, à droite, sert aussi à choisir. Quand on choisit une
cellule, la caméra se met à la place de l'antenne : à sa hauteur, avec son azimut et son
tilt. On voit ce que la cellule voit. Glisser ou utiliser les flèches pour regarder autour,
la molette pour zoomer, **Recentrer** pour revenir à l'axe de la cellule. Cela ne change ni
la cellule ni la couverture calculée. **Quitter** (ou V) montre la cellule de l'extérieur.

Dans cette vue, cliquer sur le sol ou sur un bâtiment affiche le calcul à cet endroit : RSRP
de la cellule, meilleure cellule et son RSRP, SINR, distance. Un bâtiment cliqué montre aussi
sa fiche. Le niveau est celui de dehors, à 1,5 m du sol, dans la case du calcul (25 ou 50 m) :
ce n'est pas le niveau dans le bâtiment ni sur son toit. Le point disparaît en quittant la vue.
Hors de cette vue, les bâtiments ne répondent pas au clic (option `bPickBuildingsOutside`).
Une carte créée avant cette fonction n'a pas de fiches de bâtiments : relancer `build_area.py`
avec `--rebuild-map`.

Vus de loin, les pylônes sont dessinés 6 fois plus grands pour rester visibles. Ils reprennent
leur vraie taille quand la caméra s'approche à moins de 200 m.

### Changer l'azimut ou le tilt

Quand une cellule est choisie, les boutons du bas (**Azimut -5 / -1 / +1 / +5**, **Tilt -1 / +1**)
tournent ou inclinent l'antenne, et la couverture est recalculée tout de suite avec le même
moteur que `build_area.py`. Dans la vue depuis l'antenne, **Viser ici** oriente l'antenne là
où la caméra regarde. Ensuite :

- **Avant**, **Apres** et **Ecart** comparent les deux calculs (vert : mieux, rouge : moins bien) ;
- **Annuler** remet la cellule à ses valeurs de départ ;
- **Enregistrer** garde l'azimut et le tilt de toutes les cellules changées. Ils reviennent à
  la prochaine ouverture de la carte, et la couverture est recalculée avec.

Avec l'antenne `default`, c'est le tilt électrique qui change (de 0 à 12°), puis le tilt
mécanique. Avec un fichier d'antenne, seul le tilt mécanique change. Seules les cellules de
`sites.csv` sont recalculées.

Les réglages sont écrits dans `Saved/AtlasScape/<carte>_antennes.csv` (dossier du projet
Unreal, ignoré par Git). Les fichiers de la carte ne changent pas : **Avant** et **Annuler**
marchent donc toujours. Pour oublier un réglage : **Annuler**, puis **Enregistrer**. Le
navigateur et `build_area.py` ne lisent pas ce fichier : pour eux, reporter les valeurs dans
le fichier de sites.

Le recalcul lit `coverage/compute.json` et les données de `Data/`, créés par `build_area.py`.
S'ils manquent, la carte s'ouvre normalement, sans ces boutons.

La case **Survol entre les sites** choisit le déplacement vers un autre site. Cochée : la
caméra monte, se tourne vers le site, puis va vers lui. Décochée : déplacement direct et court.

Les couleurs de la couverture sont fondues entre les points du calcul, donc sans carrés.
Seul le dessin est lissé : la valeur lue sous la souris reste celle du calcul.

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
| `PackDirectory` | Dossier du tile pack sous `Content` ; la valeur par défaut est dans `Config/DefaultGame.ini` |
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
