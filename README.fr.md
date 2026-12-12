# District Planner — un mod de planification et de construction pour Workers & Resources: Soviet Republic

<p align="center">
  <img src="docs/img/logo.png" alt="District Planner" width="160">
</p>

<p align="center"><b>Mod gratuit. S'il vous plaît, vous pouvez soutenir son développement :</b></p>

<p align="center">
  <a href="https://github.com/sponsors/Jaroslawczyk"><img alt="GitHub Sponsors" src="https://img.shields.io/badge/GitHub%20Sponsors-Sponsor-EA4AAA?style=for-the-badge&logo=githubsponsors&logoColor=white"></a>
  <a href="https://ko-fi.com/jaroslaw_moder"><img alt="Ko-fi" src="https://img.shields.io/badge/Ko--fi-Support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white"></a>
  <a href="https://www.buymeacoffee.com/jaroslaw_moder"><img alt="Buy Me a Coffee" src="https://img.shields.io/badge/Buy%20Me%20a%20Coffee-Donate-FFDD00?style=for-the-badge&logo=buymeacoffee&logoColor=black"></a>
  <a href="https://www.patreon.com/c/Jaroslaw_moder"><img alt="Patreon" src="https://img.shields.io/badge/Patreon-Support-F96854?style=for-the-badge&logo=patreon&logoColor=white"></a>
  <a href="https://www.donationalerts.com/r/jaroslaw_moder"><img alt="DonationAlerts" src="https://img.shields.io/badge/DonationAlerts-Donate-F57D07?style=for-the-badge"></a>
  <a href="https://youtube.com/@jaroslaw-moder"><img alt="YouTube" src="https://img.shields.io/badge/YouTube-Subscribe-FF0000?style=for-the-badge&logo=youtube&logoColor=white"></a>
</p>

**Languages:** English · [Русский](README.ru.md) · [Polski](README.pl.md) · [Français](README.fr.md) · [Español](README.es.md) · [简体中文](README.zh.md)

District Planner est un mod non officiel pour *Workers & Resources: Soviet Republic*. Vous délimitez une portion de
terrain sur la carte et choisissez ce qui doit s'y trouver. Le mod dessine par-dessus le monde du jeu un plan
complet : logements, services, rues, accès, chemins piétons, arrêts de bus, nœuds de réseaux et lignes électriques.
Il **construit ensuite tout le plan dans le vrai jeu en un seul clic**. Il construit dans le mode de construction
que vous avez sélectionné dans le jeu, et le jeu facture comme d'habitude.

Outre les quartiers résidentiels, le mod planifie des parcs, des zones industrielles avec chaînes de production,
des itinéraires routiers et ferroviaires avec ponts, tunnels et échangeurs. Il calcule aussi les transports en
commun, affiche les statistiques de zone et démolit des zones.

L'interface est **en anglais par défaut**. Dix autres langues peuvent être choisies dans *Paramètres* : Русский,
Polski, Deutsch, Français, 简体中文, Español, العربية, Slovenčina, Čeština, Српски.

> **Versions du jeu prises en charge :** les deux options de lancement, 64 bits. DirectX 11.1 (`SOVIET64.exe`) : 1.1.1.13 et les builds Steam 26898154 / 26953348. DirectX 11.0 (`SOVIET.exe`) : build Steam 26953348.
> Sur toute autre version, le mod dessine toujours des plans, mais les boutons de construction sont désactivés.
> Les fonctions internes du jeu changent d'adresse d'une version à l'autre, et appeler une mauvaise adresse ferait
> planter le jeu. Le journal indique alors `direct build calls: this game build is not supported`.

---

## Sommaire

1. [Installation](#installation)
2. [Utilisation du mod](#utilisation-du-mod)
3. [Comment ça marche — et pourquoi ainsi](#comment-ça-marche--et-pourquoi-ainsi)
4. [Architecture](#architecture)
5. [Origine des données](#origine-des-données)
6. [Traductions](#traductions)
7. [Compilation depuis les sources](#compilation-depuis-les-sources)
8. [Débogage et drapeaux de test](#débogage-et-drapeaux-de-test)
9. [Limites](#limites)
10. [Licences et avertissement](#licences-et-avertissement)

---

## Installation

**Rien à compiler ni à installer** — le mod tient en un seul fichier.

1. Téléchargez `DistrictPlanner-vX.Y.Z.zip` depuis [Releases](https://github.com/Jaroslawczyk/SovietRepubPlanner/releases/latest).
2. Décompressez `dinput8.dll` dans le dossier du jeu, à côté de `SOVIET64.exe`. Les deux boutons de lancement conviennent (DirectX 11.0 ou 11.1).
   (Steam : clic droit sur le jeu → *Gérer* → *Parcourir les fichiers locaux*).
3. Lancez le jeu comme d'habitude et chargez une partie. Les 8 boutons du mod apparaissent à droite ; **F8** ouvre le planificateur.
4. Pour désinstaller, supprimez `dinput8.dll` du dossier du jeu.

Seul Windows 10/11 (64 bits) est requis : pas de Visual C++ Redistributable, pas de .NET, pas de chargeur de mods. Si un
autre mod utilise déjà `dinput8.dll` (certains chargeurs de mods le font), un seul des deux peut être installé.
Compiler soi-même n'est utile que pour le développement — voir [Compilation depuis les sources](#compilation-depuis-les-sources).

Toute carte graphique qui fait tourner le jeu convient. L'interface s'adapte à la résolution de l'écran ; sa taille se règle dans les paramètres du mod.

**Linux / Steam Deck** (non testé) : ajoutez `WINEDLLOVERRIDES="dinput8=n,b" %command%` aux options de lancement du jeu dans Steam, sinon Proton ignore le `dinput8.dll` du mod.

Le mod écrit ces fichiers à côté de l'exe :

| Fichier | Rôle |
|---|---|
| `DistrictPlanner.log` | Journal : ce qui a été chargé, intercepté, planifié et construit, ainsi que les erreurs |
| `DistrictPlanner.ini` | Positions et tailles des fenêtres ImGui |
| `DistrictPlanner.settings.txt` | Vos choix (langue, types de routes, normes …) |
| `DistrictPlanner.metrics.txt` | Temps et compteurs d'appels pour le diagnostic |

**Sauvegardez avant de construire.** On ne peut pas annuler une construction ni un nivellement du terrain d'un seul clic.

---

## Utilisation du mod

Une fois une sauvegarde chargée, une colonne de huit boutons apparaît sur le côté droit de l'écran. Chacun ouvre une fenêtre.
Le bouton de quartier (aussi **F8**) peut être déplacé.

| Bouton | Fenêtre | Ce qu'il fait |
|---|---|---|
| Maisons | **District Planner** | Quartier résidentiel à l'intérieur d'un contour quelconque |
| Arbres | **Parcs** | Parcs, lettrage en végétaux, pinceaux de plantation |
| Usine | **Industrie** | Chaîne de production et zone industrielle correspondante |
| Route | **Infrastructure** | Itinéraires routiers / ferroviaires avec ponts, tunnels, échangeurs |
| Bus | **Transports en commun** | Quels véhicules, et en quel nombre, il faut pour une ligne |
| Graphique | **Zone** | Ce qu'il faut pour terminer une zone, et ce que ses bâtiments consomment et produisent |
| Bulldozer | **Suppression** | Démolir tout ce qui se trouve dans une zone marquée |
| Engrenage | **Paramètres** | Langue, arrêts automatiques, relecture des données du jeu |

### District Planner (onglets)

- **Zone** — comment marquer le terrain :
  - *Rectangle* : deux clics sur des coins opposés.
  - *Polygone* : cliquez sur chaque coin, puis fermez en cliquant sur le premier point ou en appuyant sur **Entrée**.
  - *Pinceau* : maintenez le bouton gauche et peignez. Le rayon est réglable. **Entrée** ou *Terminé* valide.
  - Le clic droit annule. *Réinitialiser* efface la zone. *Vers le plan* déplace la caméra dessus.

  Cet onglet contient aussi : rotation de la disposition ou alignement sur les routes du jeu, surlignage des fortes
  pentes, dénivelé admis sous un bâtiment, objectif de population, densité, type de disposition et route de
  ceinture le long du contour.
- **Maisons** — quels bâtiments résidentiels utiliser, sous forme d'icônes (dans l'ordre du menu de construction
  du jeu) ou de tableau avec recherche, filtres et parts. Si vous ne choisissez rien, le mod choisit lui-même.
- **Services** — commerces, jardins d'enfants, écoles, santé, etc. Vous pouvez activer chacun, choisir le
  bâtiment et fixer sa norme (un pour N habitants). Les services sont placés selon la demande et la distance
  à pied.
- **Routes** — types de rues, d'accès et de chemins piétons, et arrêts de bus. Les arrêts sont placés
  automatiquement selon la couverture à pied, ou à la main. On peut les faire glisser sur la carte, et le plan est
  recalculé.
- **Réseaux** — nœuds d'eau, d'assainissement, de chauffage et d'électricité avec leurs vrais rayons de service et
  leurs charges.
- **Parcs / Prêts / Esquisse** — parcs à l'intérieur du quartier, ensembles de quartiers prêts à l'emploi (village,
  bourgade, îlot de khrouchtchevkas, microquartier, îlot de vieille ville) et vue d'esquisse rapide.

Le récapitulatif en bas indique les maisons, les habitants, les longueurs, les terrassements, les distances aux
arrêts et aux services, et ce qui n'a pas pu être placé.

- **Niveler le terrain sous les bâtiments** — instantané et gratuit ; contourne l'économie du jeu.
- **Tout construire d'un coup** — ordre : rues, bâtiments, accès, chemins piétons, contrôle des entrées,
  lignes de réseaux. Le jeu vérifie lui-même chaque élément. Si le jeu refuse un élément, le mod essaie d'autres
  variantes puis répare les trous. Le résultat est écrit en bas du panneau et dans le journal
  (`instant build summary`).

### Autres fenêtres

- **Parcs** — neuf styles de parcs (formel, paysager, sportif, boulevard, square commémoratif …) avec densité et
  graine aléatoire. Les *parcs prêts* sont des ensembles fixes. *Lettrage* écrit du texte en arbres ou en buissons.
  *Plantation* est un ensemble de pinceaux : une bande, un périmètre (carré, cercle, polygone) ou une surface, avec
  les espèces de plantes et les parts choisies, ainsi que des figures (symboles ou votre propre image) dessinées en plantes.
- **Industrie** — choisissez un produit et une production annuelle. Le mod construit toute la chaîne de
  fournisseurs (en profondeur d'abord), les stockages, les convoyeurs et la logistique, et les dispose dans une
  zone industrielle que vous délimitez. Les *complexes prêts* sont des ensembles fixes, comme une usine
  agroalimentaire ou une aciérie.
- **Infrastructure** — un *itinéraire* routier ou ferroviaire tracé par points : type de route, ponts au-dessus de
  l'eau, tunnels sous les collines, routes à sens unique et parallèles, courbes ajustées aux règles du jeu. *Échangeurs*
  propose des trèfles, des losanges, des échangeurs en trompette et des jonctions ferroviaires (saut-de-mouton,
  embranchement, triangle de virage).
  La voie ferrée suit ses propres règles : des arcs qui se prolongent, comme l'outil du jeu les trace ; une seconde
  voie à 6 m ou plus ; des gares à vos points intermédiaires ; des accès droits aux ponts ; pas
  de traversée d'une route dans son virage.
  Le tracé suit des droites et des arcs doux en tenant compte de la hauteur : en montagne il monte en lacets, le sol
  est nivelé en une plate-forme nette à talus naturels (au choix une seule pour les deux chaussées, dès 12 m).
  Le mode *tout droit* prend le plus court chemin : déblais profonds et hauts remblais, pente et profondeur réglables.
- **Infrastructure → Trafic** — carrefours et rues de la circulation du jeu lui-même, par clics sur la carte :
  - Mode de carrefour : sans panneaux, routes prioritaires ou feux. Les virages autorisés depuis chaque entrée sont
    dessinés en arcs et flèches sur l'asphalte. Un virage peut être interdit à tous ou seulement aux voitures, bus,
    camions, engins agricoles, tramways ou trains. Les véhicules déjà en route cherchent aussitôt un autre chemin.
  - Limitations de vitesse 30–90, interdictions par type et poids de véhicule, sens uniques, retrait de panneaux,
    mise à niveau d'une rue vers n'importe quel type de route (aussi en boulevard), lampadaires et poteaux de l'autre côté.
  - **Trains sur les routes :** une route avec voies de tram peut être reliée au chemin de fer par des portes de tram.
    Le train y roule entier, respecte les limitations et panneaux, s'arrête au rouge, garde ses distances avec les
    véhicules et les autres trains devant, et les voitures et bus attendent au lieu de rentrer dans le train.
  - **Signaux pour trains et tramways** sur les routes avec rails : ils découpent la voie en cantons ; un train ou un
    tram attend devant le signal tant que le canton jusqu'au signal suivant est occupé.
  - Voitures, bus et camions ne dépassent pas dans les 100 derniers mètres avant un carrefour ni sur les routes avec rails.
  - Les feux du jeu ne fonctionnent qu'avec l'électricité d'une sous-station proche du carrefour. L'onglet le signale
    quand un carrefour a des feux sans courant.
- **Transports en commun** — marquez une ligne (A, arrêts, B) et saisissez le nombre de passagers par jour. Le mod
  propose le type de transport et le nombre de véhicules, à partir de la liste de véhicules du jeu, des prix, des
  années et des pays.
- **Zone** — ressources et argent nécessaires pour terminer tout ce qui se trouve dans la zone, travailleurs à une
  charge choisie, et ce que les bâtiments consomment et produisent.
- **Suppression** — marquez une zone et confirmez. Les bâtiments et chantiers sont supprimés directement. Les routes,
  lignes et arbres sont supprimés avec le pinceau *Démolir* du jeu.

---

## Comment ça marche — et pourquoi ainsi

### Pourquoi une DLL et non un mod de script

Le langage de script intégré au jeu (scripts Pyrois dans `media_soviet/scripts`) ne peut ni placer de bâtiments ni
tracer de routes. Les fichiers ini du jeu décrivent les bâtiments mais ne contiennent aucune logique de
planification. La seule façon de *construire* depuis un mod est donc d'exécuter du code dans le processus du jeu
et d'appeler les fonctions de construction du jeu lui-même. C'est ce que fait ce mod.

### Entrer dans le jeu : le proxy `dinput8.dll`

Le jeu charge `dinput8.dll` depuis son propre dossier avant celle du système, ce qui correspond à l'ordre de
recherche standard des DLL sous Windows. Le mod exporte les mêmes fonctions que la vraie bibliothèque DirectInput
(`src/dinput8.def`) et transmet chaque appel à `C:\Windows\System32\dinput8.dll`. C'est pourquoi l'installation
se résume à copier un fichier, et la désinstallation à le supprimer. Aucun fichier du jeu n'est modifié.

### Voir et contrôler le moteur : hooks IAT sur `C3DDLL64.dll`

Le moteur du jeu `C3DDLL64.dll` exporte environ 2200 méthodes C++ nommées (`C3D_CAMERA`, `C3D_TERRAIN`,
`C3D_INPUT`, `C3D_BUILDING`, `C3D_FOREST` …). `SOVIET64.exe` les importe par leur nom. Le mod réécrit des entrées
de la **table d'adresses d'importation** de l'exe, de sorte que le jeu appelle d'abord le mod, qui appelle ensuite
l'original (`src/engine.cpp`). C'est stable d'une mise à jour à l'autre, car les noms d'import ne changent pas,
contrairement aux adresses du code. Grâce à ces hooks, le mod lit la caméra, les altitudes du terrain, la souris et
le clavier, les bâtiments et les forêts existants.

### Dessiner le panneau : `IDXGISwapChain::Present`

La surcouche est dessinée avec Dear ImGui sur DirectX 11. Le mod intercepte `Present` de la chaîne d'échange du
jeu. Le hook est installé **tardivement**, une fois que le jeu a créé son propre périphérique : un hook plus
précoce faisait planter le jeu au démarrage. Les entrées passent par un hook `WH_GETMESSAGE`, et non par un
sous-classement de la fenêtre, et les octets de la souris et du clavier sont lus directement dans l'objet
`C3D_INPUT`. Le jeu utilise DirectInput en mode exclusif, si bien que les messages de fenêtre habituels
n'arrivent jamais.

### Construire : appeler les outils du jeu lui-même

La logique de construction (pose de bâtiments, routes, chemins piétons, lignes de réseaux) se trouve dans
`SOVIET64.exe`, qui n'a pas de symboles. Elle a été retrouvée par rétro-ingénierie : références croisées de
chaînes, table de fonctions `.pdata`, désassemblage et journalisation des appels du jeu pendant qu'un joueur
utilise un outil. Le mod appelle les mêmes fonctions que les outils du jeu :

- **Bâtiments** — la fonction de mise à jour de l'outil de construction avec « placer si valide », le même chemin
  que le jeu emprunte pour coller une zone copiée. La rotation et la symétrie sont transmises directement.
- **Lignes** (routes, chemins piétons, rails, canalisations, câbles, ponts, tunnels) — les fonctions
  *start / update / commit* du gestionnaire de réseaux, avec accrochage aux objets existants.
- **Sonde de validité** — avant de valider, le mod lit l'indicateur *valid* de l'aperçu (`mgr+0x315`). Il peut ainsi
  essayer de nombreuses variantes (autre angle, autre point, câble souterrain au lieu d'une ligne aérienne)
  **sans rien construire**, au lieu de deviner les règles du jeu.
- **Les arbres** sont plantés dans le `C3D_FOREST::Refresh` du moteur lui-même, sur le thread de rendu, car planter
  depuis un autre thread faisait planter le moteur de rendu.

Chacun de ces appels s'exécute **sur le thread de mise à jour du jeu**. Le mod y accède via son hook de
`CommonInterfaceGetButtonPress("TOOL_CANCEL")`, que le jeu interroge à chaque image. Un appel depuis n'importe quel
autre thread corrompt l'état du jeu.

Comme le jeu accepte ou refuse lui-même chaque élément et le facture, le mod ne modifie jamais l'argent, les
ressources ni les fichiers de sauvegarde. Tout ce qui est construit est de la construction ordinaire du jeu. Seul
*Niveler le terrain* écrit directement dans le terrain, et le panneau le signale.

### Différentes versions du jeu

Les adresses des fonctions de l'exe et les décalages des champs de l'objet d'état du jeu changent à chaque mise à
jour. Le mod garde une table par version (`kBuilds` dans `src/engine.cpp`), reconnue grâce au `SizeOfImage` de
l'exe. Sur une version inconnue, les boutons de construction sont désactivés plutôt que de risquer un plantage. La
méthode de portage est décrite dans [docs/internals.md](docs/internals.md).

---

## Architecture

```
SOVIET64.exe ──loads──▶ dinput8.dll (this mod)
                          │
   main.cpp ──────────────┤  exports proxy → System32\dinput8.dll
                          │  hook tardif de IDXGISwapChain::Present → image ImGui
                          │  hook WH_GETMESSAGE, polices, chargement d'icônes/textures (WIC, DDS)
                          │
   engine.cpp ────────────┤  hooks IAT sur les imports de C3DDLL64 (caméra, terrain, entrées, bâtiments, forêt)
                          │  table d'adresses par version (kBuilds), accès à l'état du jeu (G)
                          │  file de tâches de construction instantanée exécutée sur le thread du jeu
                          │  rapports de réseaux (ce qui est réellement connecté), analyse de zone, démolition
                          │
   catalog.cpp ───────────┤  types de bâtiments depuis media_soviet/buildings_types/*.ini + .bbox et dossiers DLC,
                          │  raccordements, charges (formules chaleur/électricité de l'exe), noms depuis soviet<Lang>.btf
                          │
   planner.cpp ───────────┤  géométrie pure : contour → rues, îlots, rangées de maisons, services, arrêts,
                          │  chemins piétons, nœuds et lignes de réseaux ; réseau piéton (Dijkstra)
                          │
   ui.cpp ────────────────┤  fenêtres, onglets, sélection sur la carte, aperçu du plan sur le terrain, paramètres
     ├─ parks.inl, plants.inl, plantbrush.inl, plantfigures.inl   parcs et plantation
     ├─ industry.inl                                              chaînes de production, zones industrielles
     ├─ transport.inl                                             calculateur de transport, itinéraires, drapeaux de test
     ├─ interchange.inl                                           échangeurs routiers et ferroviaires
     ├─ zone.inl, demolish.inl, presets.inl                       statistiques de zone, suppression, ensembles prêts
                          │
   i18n.cpp + lang_data.inl  traduction T(), mise en forme de l'arabe et ordre de droite à gauche
   diag.cpp / diag.h         appels protégés, traces de plantage, métriques, assertions ImGui journalisées
```

### Threads

| Thread | Ce qui s'y exécute |
|---|---|
| Thread de rendu (hook `Present`) | Interface ImGui, dessin de la surcouche, plantation d'arbres dans `C3D_FOREST::Refresh` |
| Thread de mise à jour du jeu (hook d'interrogation `TOOL_CANCEL`) | Chaque appel au code de construction de l'exe : bâtiments, lignes, démolition, accrochage, sondes |
| Thread de calcul du plan | Reconstruction du plan (`RegenStart` / `RegenPoll` dans `ui.cpp`) pour que le jeu ne se fige jamais |

L'interface n'appelle jamais directement le code de construction. Elle place des **tâches instantanées** dans une
file (`eng::QueueInstant`), et le thread du jeu en exécute quelques-unes par image. Le résultat de chaque tâche est
vérifié par rapport aux vrais réseaux du jeu : la longueur des vecteurs des gestionnaires et les enregistrements
de raccordement des bâtiments. Le récapitulatif indique donc ce qui existe réellement, et non ce qui a été demandé.

### Déroulement du plan

1. **Contour** (rectangle, polygone ou pinceau) → polygone en coordonnées du monde.
2. **Raster** : altitudes du terrain, pentes, bâtiments existants, routes et eau lus depuis le moteur.
3. **Planificateur** (`planner.cpp`) : squelette de rues (anneau / grille / village), îlots, rangées de maisons
   choisies dans le catalogue, services selon la demande et la distance à pied, arrêts selon la couverture,
   réseau de chemins piétons, nœuds de réseaux dans leurs rayons réels.
4. **Aperçu** : le plan dessiné sur le terrain (pentes, déblai/remblai, fantômes de bâtiments, lignes).
5. **Construction** : tâches en file dans l'ordre rues → bâtiments → accès → chemins piétons → réseaux, chacune
   vérifiée ; les éléments refusés reçoivent des variantes ; les trous sont réparés ; un rapport de réseaux est écrit.

### Robustesse

- `diag::Guard` / `DIAG_SCOPE` enveloppent les appels risqués dans des gestionnaires SEH et d'exceptions C++. Une
  erreur est journalisée avec module + décalage et une trace de ce qui s'exécutait, et le mod désactive cette
  fonctionnalité au lieu de tuer le jeu.
- Les assertions ImGui sont forcées en lignes de journal (`src/imgui_assert.h`).
- `build\dinput8.map` transforme un décalage journalisé en nom de fonction.

---

## Origine des données

Le mod ne contient **aucun fichier du jeu**. Tout est lu à l'exécution depuis votre installation :

| Données | Source |
|---|---|
| Bâtiments : taille, entrées, raccordements, travailleurs, capacité, consommation, production, style | `media_soviet/buildings_types/*.ini`, `*.bbox` ; DLC : `media_soviet/dlc*/buildings/<id>/building.ini` |
| Icônes de bâtiments | `media_soviet/editor/tool_<id>.png`, DLC `imagegui.png` |
| Noms des bâtiments, véhicules, pays, ressources | `media_soviet/soviet<Language>.btf` (les traductions du jeu lui-même) |
| Véhicules : capacité, vitesse, prix, années, pays, image | `media_soviet/{vehicles,trains,helicopters,airplanes}/<id>/script.ini`, `preview.dds` |
| Charges de chauffage / électriques, rayons de service, codes de refus | obtenus par rétro-ingénierie de `SOVIET64.exe` (documentés dans `docs/`) |
| Terrain, objets existants, état de construction, prix | lus en direct depuis le moteur et l'état du jeu |

Tout ce qui a été appris sur le jeu est consigné dans [docs/](docs/README.md), avec une étiquette de source pour
chaque fait (files / game / code / unverified) : règles dans `mechanics.md`, adresses de l'exe dans
`internals.md`, tables générées de tous les bâtiments et charges, et feuille de route du développement.

---

## Traductions

- Le code écrit chaque chaîne de l'interface en russe, enveloppée dans `T("…")`. Le texte russe sert de clé.
- `tools/lang/strings.json` contient chaque clé avec son texte anglais. `tools/lang/<code>.json` contient les autres
  langues, et `tools/lang/names_ar.json` contient les noms arabes des objets du jeu, car le jeu n'a pas de
  fichier arabe.
- Les noms de bâtiments et de véhicules proviennent du fichier `.btf` du jeu pour la langue choisie. Si un nom y
  manque, le nom anglais est utilisé.
- L'arabe est mis en forme (formes de lettres liées, lam-alif) et placé de droite à gauche par le mod, car ImGui
  ne dessine le texte que de gauche à droite.
- La police est Segoe UI avec Tahoma et Microsoft YaHei fusionnées. Les glyphes sont chargés à la demande, de sorte
  que le chinois et l'arabe fonctionnent sans énorme atlas de police.

Pour ajouter ou modifier une chaîne :

```bat
python tools\lang_extract.py      :: collecte les clés de src\ dans tools\lang\strings.json
rem   ajoutez le texte anglais et les traductions dans tools\lang\*.json
python tools\lang_check.py        :: chaque clé présente, même ordre %d/%s, mêmes ##id et \n
python tools\gen_lang.py          :: écrit src\lang_data.inl
build.bat
```

---

## Compilation depuis les sources

Prérequis : Windows, Visual Studio ou Build Tools avec la charge de travail « C++ x64 », git, et Python 3 pour les
outils de traduction.

```bat
git clone git@github.com:Jaroslawczyk/SovietRepubPlanner.git DistrictPlanner
cd DistrictPlanner
build.bat
```

`build.bat` trouve Visual Studio via `vswhere`. Au premier lancement, il clone Dear ImGui dans `third_party\imgui`
à un commit figé et testé. Résultat : `build\dinput8.dll` et `build\dinput8.map`. Copiez la DLL à côté de
`SOVIET64.exe`.

Bancs de test hors ligne (sans le jeu) : `tools\plan_test.bat` et `tools\park_test.bat` compilent le planificateur
avec un moteur factice et rendent le plan dans un PNG.

---

## Débogage et drapeaux de test

Le journal est `DistrictPlanner.log`, à côté de `SOVIET64.exe`. Les fichiers drapeaux placés à côté de l'exe sont
lus une fois puis supprimés par le mod :

| Fichier | Contenu | Effet |
|---|---|---|
| `DistrictPlanner.selftest` | `1` normal, `3` dense, `4` village, `5` contour libre avec route de ceinture | Planifie un quartier de test sur un terrain plat libre près de la caméra |
| `DistrictPlanner.instant` | — | Construit le plan actuel |
| `DistrictPlanner.netreport` | `x z r` | Écrit dans `DistrictPlanner.report.txt` ce qui est réellement connecté autour d'un point |
| `DistrictPlanner.uitest` | `set`, `inf`, `tr …`, `park`, `off` | Ouvre ou ferme des fenêtres (pour des captures d'écran) |
| `DistrictPlanner.lang` | `en`, `de`, `zh` … | Change la langue de l'interface |
| `DistrictPlanner.hide` | — | Masque la surcouche pour des captures d'écran propres |
| `DistrictPlanner.goto` / `.lookat` | `x z` | Déplace la caméra |
| `DistrictPlanner.stamptest` | `kind idx [x z angle]` | Place un ensemble prêt (1 quartier, 2 parc, 3 industrie) |
| `DistrictPlanner.tool` | `<tool name>` | Sélectionne un outil du jeu et journalise ses appels start/update/commit (pour la rétro-ingénierie) |
| `DistrictPlanner.trban` | `x z from to 0\|1 [who]` | Interdit ou autorise un virage à un carrefour (angles en degrés ; who : `0x10000` tramways, `0x20000` trains) |
| `DistrictPlanner.trcross` | `x z mode` | Mode de carrefour : 0 sans panneaux, 1 prioritaires, 2 feux |
| `DistrictPlanner.trsig` | `x z dx dz 0\|1` | Place ou retire un signal pour trains et tramways sur une route avec rails |
| `DistrictPlanner.trfuel` | `1` / `0` | Remplit les réservoirs de tous les véhicules ferroviaires / les note seulement dans le journal |

`tools\launch.ps1 -Restart` lance le jeu et charge la dernière sauvegarde en environ une minute. `tools\shot.ps1`
prend une capture d'écran de la fenêtre du jeu. `tools\*test.ps1` sont des tests en jeu en une seule commande.

---

## Limites

- Windows, DirectX 11, 64 bits ; la construction n'est possible que sur les versions 1.1.1.13, 26898154 et 26953348 du jeu (la planification fonctionne partout).
- La fenêtre du jeu doit rester au premier plan pendant une construction instantanée. Le jeu ne met pas à jour le
  monde en arrière-plan.
- Dans les dispositions très denses, un tronçon de rue, un chemin piéton ou un poste électrique peut rester
  non connecté. Le panneau et le rapport de réseaux montrent ces trous en rouge.
- Les traductions sont assistées par machine, avec les termes du jeu tirés des fichiers de langue du jeu lui-même.
  Les longues infobulles arabes à retour à la ligne peuvent être coupées du mauvais côté.
- Le mod n'est pas affilié au développeur. Une mise à jour du jeu peut le casser tant qu'une nouvelle table
  d'adresses n'a pas été ajoutée.

---

## Soutenir le projet

Le mod est gratuit et le restera. S'il vous fait gagner du temps, un don volontaire m'aide à le maintenir après les mises à jour du jeu. Les dons ne donnent aucune fonction supplémentaire. Les rapports de bugs sur GitHub sont tout aussi précieux.

- [GitHub Sponsors](https://github.com/sponsors/Jaroslawczyk)
- [Ko-fi](https://ko-fi.com/jaroslaw_moder)
- [Buy Me a Coffee](https://www.buymeacoffee.com/jaroslaw_moder)
- [Patreon](https://www.patreon.com/c/Jaroslaw_moder)
- [DonationAlerts](https://www.donationalerts.com/r/jaroslaw_moder)

---

## Licences et avertissement

- **Dear ImGui** — licence MIT, © Omar Cornut. Il est téléchargé au moment de la compilation et ne fait pas partie de ce dépôt.
- Les polices (Segoe UI, Tahoma, Microsoft YaHei) sont chargées depuis votre installation Windows et ne sont pas distribuées.
- Le mod ne contient aucun fichier du jeu. *Workers & Resources: Soviet Republic* est © 3Division. Ce projet n'est
  ni affilié à 3Division ni approuvé par elle.
- Utilisez-le à vos risques et périls et gardez des sauvegardes de vos parties.
