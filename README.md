# District Planner — a planning and building mod for Workers & Resources: Soviet Republic

<p align="center">
  <img src="docs/img/logo.png" alt="District Planner" width="160">
</p>

<p align="center"><b>Free mod. If it saves you time, you can support its development:</b></p>

<p align="center">
  <a href="https://github.com/sponsors/Jaroslawczyk"><img alt="GitHub Sponsors" src="https://img.shields.io/badge/GitHub%20Sponsors-Sponsor-EA4AAA?style=for-the-badge&logo=githubsponsors&logoColor=white"></a>
  <a href="https://ko-fi.com/jaroslaw_moder"><img alt="Ko-fi" src="https://img.shields.io/badge/Ko--fi-Support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white"></a>
  <a href="https://www.buymeacoffee.com/jaroslaw_moder"><img alt="Buy Me a Coffee" src="https://img.shields.io/badge/Buy%20Me%20a%20Coffee-Donate-FFDD00?style=for-the-badge&logo=buymeacoffee&logoColor=black"></a>
  <a href="https://www.patreon.com/c/Jaroslaw_moder"><img alt="Patreon" src="https://img.shields.io/badge/Patreon-Support-F96854?style=for-the-badge&logo=patreon&logoColor=white"></a>
  <a href="https://www.donationalerts.com/r/jaroslaw_moder"><img alt="DonationAlerts" src="https://img.shields.io/badge/DonationAlerts-Donate-F57D07?style=for-the-badge"></a>
  <a href="https://youtube.com/@jaroslaw-moder"><img alt="YouTube" src="https://img.shields.io/badge/YouTube-Subscribe-FF0000?style=for-the-badge&logo=youtube&logoColor=white"></a>
</p>

**Languages:** English · [Русский](README.ru.md) · [Polski](README.pl.md) · [Français](README.fr.md) · [Español](README.es.md) · [简体中文](README.zh.md)

District Planner is an unofficial mod for *Workers & Resources: Soviet Republic*. You outline a piece of land on the
map and choose what should stand there. The mod draws a complete plan over the game world: housing, services,
streets, driveways, footpaths, bus stops, utility nodes and power lines. Then it **builds the whole plan in the real
game with one button**. It builds in the construction mode you selected in the game, and the game charges for it
as usual.

Besides residential districts the mod plans parks, industrial zones with production chains, road and rail routes
with bridges, tunnels and interchanges. It also calculates public transport, shows zone statistics and demolishes
zones.

The interface is in **English by default**. Ten more languages can be chosen in *Settings*: Русский, Polski,
Deutsch, Français, 简体中文, Español, العربية, Slovenčina, Čeština, Српски.

> **Supported game builds:** both launch options of the game, 64-bit. DirectX 11.1 (`SOVIET64.exe`): 1.1.1.13 and Steam builds 26898154 / 26953348. DirectX 11.0 (`SOVIET.exe`): Steam build 26953348.
> On any other build the mod still draws plans, but the build buttons are turned off. The game's internal
> functions move between builds, and calling a wrong address would crash the game. The log then says
> `direct build calls: this game build is not supported`.

---

## Contents

1. [Installation](#installation)
2. [Using the mod](#using-the-mod)
3. [How it works — and why this way](#how-it-works--and-why-this-way)
4. [Architecture](#architecture)
5. [Where the data comes from](#where-the-data-comes-from)
6. [Translations](#translations)
7. [Building from source](#building-from-source)
8. [Debugging and test flags](#debugging-and-test-flags)
9. [Limitations](#limitations)
10. [Support the project](#support-the-project)
11. [Licences and disclaimer](#licences-and-disclaimer)

---

## Installation

**No building, no installers, nothing else to download** — the mod is one file.

1. Download `DistrictPlanner-vX.Y.Z.zip` from [Releases](https://github.com/Jaroslawczyk/SovietRepubPlanner/releases/latest).
2. Unpack `dinput8.dll` into the game folder, next to `SOVIET64.exe`. Either launch button works (DirectX 11.0 or 11.1).
   (Steam: right-click the game → *Manage* → *Browse local files*).
3. Start the game as usual and load a save. The mod's 8 buttons appear on the right; **F8** opens the planner.
4. To uninstall, delete `dinput8.dll` from the game folder.

The DLL needs only Windows 10/11 (64-bit): no Visual C++ Redistributable, no .NET, no mod loader. If another mod
already uses `dinput8.dll` (some mod loaders do), only one of them can be installed at a time.
Building it yourself is only needed for development — see [Building from source](#building-from-source).

Any graphics card that runs the game will do. The interface scales with the screen resolution; the size can be changed in the mod's settings.

**Linux / Steam Deck** (not tested): add `WINEDLLOVERRIDES="dinput8=n,b" %command%` to the game's launch options in Steam, or Proton ignores the mod's `dinput8.dll`.

The mod writes these files next to the exe:

| File | Purpose |
|---|---|
| `DistrictPlanner.log` | Log: what was loaded, hooked, planned and built, plus errors |
| `DistrictPlanner.ini` | ImGui window positions and sizes |
| `DistrictPlanner.settings.txt` | Your choices (language, road kinds, norms …) |
| `DistrictPlanner.metrics.txt` | Timing and call counters for diagnostics |

**Save before building.** You cannot undo a build or a terrain levelling with one button.

---

## Using the mod

After a save is loaded, a column of eight buttons appears on the right side of the screen. Each opens a window.
The district button (also **F8**) can be dragged.

| Button | Window | What it does |
|---|---|---|
| Houses | **District Planner** | Residential district inside any outline |
| Trees | **Parks** | Parks, lettering made of plants, planting brushes |
| Factory | **Industry** | Production chain and an industrial zone for it |
| Road | **Infrastructure** | Road / rail routes with bridges, tunnels, interchanges |
| Bus | **Public transport** | Which vehicles, and how many, a route needs |
| Chart | **Zone** | What a zone needs to be finished and what its buildings use and produce |
| Bulldozer | **Delete** | Demolish everything in a marked zone |
| Gear | **Settings** | Language, auto stops, re-read the game data |

### District Planner (tabs)

- **Area** — how to mark the land:
  - *Rectangle*: two clicks on opposite corners.
  - *Polygon*: click each corner, then close it by clicking the first point or pressing **Enter**.
  - *Brush*: hold the left button and paint. The radius is adjustable. **Enter** or *Done* finishes.
  - Right click cancels. *Reset* clears the area. *To the plan* moves the camera to it.

  This tab also has: layout rotation or alignment to the game's roads, steep-slope highlighting, the allowed
  height difference under a building, population target, density, layout type and a ring road along the
  outline.
- **Houses** — which residential buildings to use, as icons (in the order of the game's build menu) or as a
  table with search, filters and shares. If you pick nothing, the mod chooses by itself.
- **Services** — shops, kindergartens, schools, health care and so on. You can turn each one on, choose the
  building and set its norm (one per N residents). Services are placed by demand and by walking distance.
- **Roads** — kinds of streets, driveways and footpaths, and bus stops. Stops are placed automatically by
  walking coverage, or you place them by hand. Stops can be dragged on the map, and the plan is rebuilt.
- **Utilities** — water, sewage, heating and power nodes with their real service radii and loads.
- **Parks / Ready / Sketch** — parks inside the district, ready-made district sets (village, settlement,
  khrushchyovka block, microdistrict, old town block) and a quick sketch view.

The summary at the bottom shows houses, residents, lengths, earthworks, distances to stops and services, and what
did not fit.

- **Level the ground under the buildings** — instant and free; it bypasses the game's economy.
- **Build everything at once** — order: streets, buildings, driveways, footpaths, check of entrances,
  utility lines. The game itself checks every piece. If the game refuses a piece, the mod tries other variants
  and repairs gaps afterwards. The result is written at the bottom of the panel and in the log
  (`instant build summary`).

### Other windows

- **Parks** — nine park styles (formal, landscape, sports, boulevard, memorial square …) with density and a
  seed. *Ready parks* are fixed sets. *Lettering* writes text in trees or bushes. *Planting* is a set of
  brushes: a strip, a perimeter (square, circle, polygon) or an area, with chosen plant kinds and shares, and
  figures (symbols or your own picture) drawn in plants.
- **Industry** — choose a product and a yearly output. The mod builds the whole supplier chain (depth first),
  storages, conveyors and logistics, and lays it out in an industrial zone that you outline. *Ready complexes*
  are fixed sets such as a food plant or steel works.
- **Infrastructure** — a road or rail *route* drawn by points: road kind, bridges over water, tunnels through
  hills, one-way and parallel roads, curves fitted to the game's rules. *Interchanges* gives cloverleaf, diamond,
  trumpet-like and rail junctions (flyover, branch, wye).
  Railway routes follow their own rules: arcs that continue each other, as the game's rail tool draws them; a
  second track 6 m or more aside; stations at your intermediate points; straight approaches to
  bridges; no crossing of a road inside its bend.
  Routes are laid as straights and soft arcs with the road's own height: in the mountains they climb in serpentines,
  the ground is levelled into a clean bed with natural slopes (optionally one bed for both carriageways, which may be
  as close as 12 m).
  The *straight through* mode takes the shortest way: deep cuts and high fills, with sliders for the grade and depth.
  The route ends at the height of your points. A straight stretch that would need a deep cut becomes a tunnel (if
  tunnels are on). Banks stay under 10 m: a valley gets a bridge, and without bridges the route goes down and
  up. If there is no way within the mode's limits, the mod still finishes the route and tells the depth.
  The search does not stall the game. Trees on reshaped ground are removed.
  An interchange can be dragged with the mouse: moved, turned, resized, and reshaped joint by joint.
- **Infrastructure → Traffic** — junctions and streets of the game's own traffic, by clicks on the map:
  - Junction mode: no signs, main roads or traffic lights. Turns allowed from each entry, drawn as arcs and arrows
    on the asphalt. A turn can be banned for everyone or only for cars, buses, lorries, farm vehicles, trams or
    trains. Vehicles already on their way find a new way at once.
  - Speed limits 30–90, bans by vehicle kind and weight, one-way streets, removing signs, upgrading a street to
    any road kind (also to a boulevard), street lamps and poles to the other side.
  - **Trains on roads:** a road with tram tracks can be joined to railways with tram gates. Trains then drive on it
    whole, keep the road's speed limits and signs, stop at red lights, keep their distance to vehicles and to other
    trains ahead, and cars and buses wait instead of driving into a train.
  - **Signals for trains and trams** on roads with rails split the track into blocks: a train or tram waits before
    a signal while the block up to the next signal is taken.
  - Cars, buses and lorries do not overtake in the last 100 m before a junction and on roads with rails.
  - The game's traffic lights only work with electricity from a substation near the junction. The tab says so when
    a junction has lights but no power.
- **Public transport** — mark a route (A, stops, B) and enter the passengers per day. The mod suggests the kind
  of transport and the number of vehicles, using the game's own vehicle list, prices, years and countries.
- **Zone** — resources and money needed to finish everything in the zone, workers at a chosen load, and what
  the buildings consume and produce.
- **Delete** — mark a zone and confirm. Buildings and construction sites are removed directly. Roads, lines and
  trees are removed with the game's own *Demolish* brush.

---

## How it works — and why this way

### Why a DLL and not a script mod

The game's built-in script language (Pyrois scripts in `media_soviet/scripts`) cannot place buildings or draw
roads. The game's ini files describe buildings but contain no planning logic. So the only way to *build* from
a mod is to run code inside the game process and call the game's own construction functions. This mod does that.

### Getting into the game: `dinput8.dll` proxy

The game loads `dinput8.dll` from its own folder before the system one, which is standard Windows DLL search
order. The mod exports the same functions as the real DirectInput library (`src/dinput8.def`) and forwards every
call to `C:\Windows\System32\dinput8.dll`. That is why installing it is just a file copy, and uninstalling is
just deleting it. No game files are changed.

### Seeing and controlling the engine: IAT hooks on `C3DDLL64.dll`

The game engine `C3DDLL64.dll` exports about 2200 named C++ methods (`C3D_CAMERA`, `C3D_TERRAIN`, `C3D_INPUT`,
`C3D_BUILDING`, `C3D_FOREST` …). `SOVIET64.exe` imports them by name. The mod rewrites entries of the exe's
**import address table**, so the game calls the mod first and the mod then calls the original (`src/engine.cpp`).
This is stable across game updates, because import names do not change, unlike code addresses. Through these
hooks the mod reads the camera, terrain heights, mouse and keyboard, existing buildings and forests.

### Drawing the panel: `IDXGISwapChain::Present`

The overlay is drawn with Dear ImGui on DirectX 11. The mod hooks `Present` of the game's swap chain. The hook is
installed **late**, after the game has created its own device: hooking earlier crashed the game at start. Input
goes through a `WH_GETMESSAGE` hook, not window subclassing, and mouse and key bytes are read straight from the
`C3D_INPUT` object. The game uses DirectInput in exclusive mode, so normal window messages never arrive.

### Building: calling the game's own tools

Construction logic (placing buildings, roads, footpaths, utility lines) lives inside `SOVIET64.exe`, which has
no symbols. It was found by reverse engineering: string cross-references, the `.pdata` function table,
disassembly, and logging the game's own calls while a player uses a tool. The mod calls the same functions the
game's tools call:

- **Buildings** — the building tool's update function with "place if valid", the same path the game uses when
  it pastes a copied area. Rotation and mirroring are passed directly.
- **Lines** (roads, footpaths, rail, pipes, wires, bridges, tunnels) — the network manager's
  *start / update / commit* functions, with snapping to existing objects.
- **Validity probe** — before committing, the mod reads the preview's *valid* flag (`mgr+0x315`). So it can
  try many variants (another angle, another point, an underground cable instead of an overhead line) **without
  building anything**, instead of guessing the game's rules.
- **Trees** are planted inside the engine's own `C3D_FOREST::Refresh`, on the render thread, because planting
  from another thread crashed the renderer.

Every such call runs **on the game's update thread**. The mod gets there through its hook of
`CommonInterfaceGetButtonPress("TOOL_CANCEL")`, which the game polls every frame. Calling from any other thread
corrupts game state.

Because the game itself accepts or refuses every piece and charges for it, the mod never edits money, resources
or save files. Whatever is built is ordinary game construction. Only *Level the ground* writes the terrain
directly, and the panel says so.

### Different game builds

Addresses of exe functions and offsets of fields in the game state object change with every game update. The mod
keeps a table per build (`kBuilds` in `src/engine.cpp`), recognised by the exe's `SizeOfImage`. On an unknown
build the build buttons are disabled rather than risking a crash. The porting method is described in
[docs/internals.md](docs/internals.md).

---

## Architecture

```
SOVIET64.exe ──loads──▶ dinput8.dll (this mod)
                          │
   main.cpp ──────────────┤  proxy exports → System32\dinput8.dll
                          │  late hook of IDXGISwapChain::Present → ImGui frame
                          │  WH_GETMESSAGE hook, fonts, icon/texture loading (WIC, DDS)
                          │
   engine.cpp ────────────┤  IAT hooks on C3DDLL64 imports (camera, terrain, input, buildings, forest)
                          │  per-build address table (kBuilds), game-state access (G)
                          │  instant-build job queue executed on the game thread
                          │  network reports (what is really connected), zone scan, demolition
                          │
   catalog.cpp ───────────┤  building types from media_soviet/buildings_types/*.ini + .bbox and DLC folders,
                          │  connections, loads (heat/power formulas from the exe), names from soviet<Lang>.btf
                          │
   planner.cpp ───────────┤  pure geometry: outline → streets, blocks, rows of houses, services, stops,
                          │  footpaths, utility nodes and lines; walking network (Dijkstra)
                          │
   ui.cpp ────────────────┤  windows, tabs, map picking, plan preview over the terrain, settings
     ├─ parks.inl, plants.inl, plantbrush.inl, plantfigures.inl   parks and planting
     ├─ industry.inl                                              production chains, industrial zones
     ├─ transport.inl                                             transport calculator, routes, test flags
     ├─ interchange.inl                                           road and rail interchanges
     ├─ zone.inl, demolish.inl, presets.inl                       zone statistics, deletion, ready sets
                          │
   i18n.cpp + lang_data.inl  T() translation, Arabic shaping and right-to-left order
   diag.cpp / diag.h         guarded calls, crash breadcrumbs, metrics, ImGui asserts logged
```

### Threads

| Thread | What runs there |
|---|---|
| Render thread (`Present` hook) | ImGui UI, overlay drawing, tree planting inside `C3D_FOREST::Refresh` |
| Game update thread (`TOOL_CANCEL` poll hook) | Every call into the exe's construction code: buildings, lines, demolition, snapping, probes |
| Plan worker thread | Rebuilding the plan (`RegenStart` / `RegenPoll` in `ui.cpp`) so the game never freezes |

The UI never calls construction code directly. It puts **instant jobs** into a queue (`eng::QueueInstant`), and
the game thread runs them a few per frame. The result of each job is checked against the real game networks:
the length of the manager vectors and the building connection records. So the summary reports what really
exists, not what was requested.

### Plan flow

1. **Outline** (rectangle, polygon or brush) → polygon in world coordinates.
2. **Raster**: terrain heights, slopes, existing buildings, roads and water read from the engine.
3. **Planner** (`planner.cpp`): street skeleton (ring / grid / village), blocks, rows of houses picked from the
   catalog, services by demand and walking distance, stops by coverage, footpath network, utility nodes within
   their real radii.
4. **Preview**: the plan drawn over the terrain (slopes, cut/fill, ghosts of buildings, lines).
5. **Build**: queued jobs in the order streets → buildings → driveways → footpaths → utilities, each checked;
   refused pieces get variants; gaps get repaired; a network report is written.

### Robustness

- `diag::Guard` / `DIAG_SCOPE` wrap risky calls in SEH and C++ exception handlers. A fault is logged with
  module + offset and a breadcrumb of what was running, and the mod switches off that feature instead of
  killing the game.
- ImGui asserts are force-included as log lines (`src/imgui_assert.h`).
- `build\dinput8.map` turns a logged offset into a function name.

---

## Where the data comes from

The mod contains **no game files**. Everything is read at run time from your installation:

| Data | Source |
|---|---|
| Buildings: size, entrances, connections, workers, capacity, consumption, production, style | `media_soviet/buildings_types/*.ini`, `*.bbox`; DLC: `media_soviet/dlc*/buildings/<id>/building.ini` |
| Building icons | `media_soviet/editor/tool_<id>.png`, DLC `imagegui.png` |
| Names of buildings, vehicles, countries, resources | `media_soviet/soviet<Language>.btf` (the game's own translations) |
| Vehicles: capacity, speed, price, years, country, picture | `media_soviet/{vehicles,trains,helicopters,airplanes}/<id>/script.ini`, `preview.dds` |
| Heat / power loads, service radii, refusal codes | reverse-engineered from `SOVIET64.exe` (documented in `docs/`) |
| Terrain, existing objects, construction state, prices | read live from the engine and the game state |

Everything learned about the game is written down in [docs/](docs/README.md), with a source tag for each fact
(files / game / code / unverified): rules in `mechanics.md`, exe addresses in `internals.md`, generated tables of
all buildings and loads, and the development roadmap.

---

## Translations

- The code writes every UI string in Russian, wrapped in `T("…")`. The Russian text is the key.
- `tools/lang/strings.json` holds every key with its English text. `tools/lang/<code>.json` holds the other
  languages, and `tools/lang/names_ar.json` holds Arabic names of game objects, because the game has no Arabic
  file.
- Names of buildings and vehicles come from the game's own `.btf` file of the chosen language. If a name is
  missing there, the English one is used.
- Arabic is shaped (joined letter forms, lam-alef) and put into right-to-left order by the mod, because ImGui
  draws text left to right only.
- The font is Segoe UI with Tahoma and Microsoft YaHei merged in. Glyphs are loaded on demand, so Chinese and
  Arabic work without a huge font atlas.

To add or change a string:

```bat
python tools\lang_extract.py      :: collect keys from src\ into tools\lang\strings.json
rem   add the English text and the translations in tools\lang\*.json
python tools\lang_check.py        :: every key present, same %d/%s order, same ##ids and \n
python tools\gen_lang.py          :: writes src\lang_data.inl
build.bat
```

---

## Building from source

Requirements: Windows, Visual Studio or Build Tools with the "C++ x64" workload, git, and Python 3 for the
translation tools.

```bat
git clone git@github.com:Jaroslawczyk/SovietRepubPlanner.git DistrictPlanner
cd DistrictPlanner
build.bat
```

`build.bat` finds Visual Studio through `vswhere`. On the first run it clones Dear ImGui into `third_party\imgui`
at a pinned, tested commit. Output: `build\dinput8.dll` and `build\dinput8.map`. Copy the DLL next to
`SOVIET64.exe`.

`powershell -NoProfile -File tools\make_release.ps1` builds and packs the player download
`build\release\DistrictPlanner-<version>.zip` (the DLL + `INSTALL.txt`), the file attached to a GitHub release.

Offline test harnesses (no game needed): `tools\plan_test.bat` and `tools\park_test.bat` compile the planner with
a stubbed engine and render the plan to a PNG.

---

## Debugging and test flags

The log is `DistrictPlanner.log` next to `SOVIET64.exe`. Flag files placed next to the exe are read once and
deleted by the mod:

| File | Content | Effect |
|---|---|---|
| `DistrictPlanner.selftest` | `1` normal, `3` dense, `4` village, `5` free outline with ring road | Plans a test district on free flat land near the camera |
| `DistrictPlanner.instant` | — | Builds the current plan |
| `DistrictPlanner.netreport` | `x z r` | Writes what is really connected around a point to `DistrictPlanner.report.txt` |
| `DistrictPlanner.uitest` | `set`, `inf`, `tr …`, `park`, `off` | Opens or closes windows (for screenshots) |
| `DistrictPlanner.lang` | `en`, `de`, `zh` … | Switches the interface language |
| `DistrictPlanner.inftest` | `mode build seed x z …` | Plans a route through the points (`111` railway, `101` road), builds it if `build` is 1 |
| `DistrictPlanner.railbridge` | `x1 x2 z0 dz n` | Tries variants of a railway bridge over a west-east water crossing |
| `DistrictPlanner.hide` | — | Hides the overlay for clean screenshots |
| `DistrictPlanner.goto` / `.lookat` | `x z` | Moves the camera |
| `DistrictPlanner.stamptest` | `kind idx [x z angle]` | Places a ready set (1 district, 2 park, 3 industry) |
| `DistrictPlanner.tool` | `<tool name>` | Selects a game tool and logs its start/update/commit calls (for reverse engineering) |
| `DistrictPlanner.trban` | `x z from to 0\|1 [who]` | Bans or allows a turn at a junction (angles in degrees; who: `0x10000` trams, `0x20000` trains) |
| `DistrictPlanner.trcross` | `x z mode` | Junction mode: 0 no signs, 1 main roads, 2 traffic lights |
| `DistrictPlanner.trsig` | `x z dx dz 0\|1` | Places or removes a signal for trains and trams on a road with rails |
| `DistrictPlanner.trfuel` | `1` / `0` | Fills the tanks of all rail vehicles / only logs them |

`tools\launch.ps1 -Restart` starts the game and enters the last save in about a minute. `tools\shot.ps1` takes a
screenshot of the game window. `tools\*test.ps1` are one-command in-game tests.

---

## Limitations

- Windows, DirectX 11, 64-bit; game builds 1.1.1.13, 26898154 and 26953348 only for building (planning works everywhere).
- The game window must be in front while an instant build runs. The game does not update the world in the
  background.
- In very dense layouts a single street piece, footpath or substation may stay unconnected. The panel and the
  network report show such gaps in red.
- Translations are machine-assisted, with game terms taken from the game's own language files. Long wrapped
  Arabic tooltips may wrap from the wrong end.
- The mod is not affiliated with the developer. A game update can break it until a new address table is added.

---

## Support the project

The mod is free and will stay free. If it saves you time, a voluntary donation helps me keep it working after game updates. Donations give no extra features. Bug reports on GitHub are just as valuable.

- [GitHub Sponsors](https://github.com/sponsors/Jaroslawczyk)
- [Ko-fi](https://ko-fi.com/jaroslaw_moder)
- [Buy Me a Coffee](https://www.buymeacoffee.com/jaroslaw_moder)
- [Patreon](https://www.patreon.com/c/Jaroslaw_moder)
- [DonationAlerts](https://www.donationalerts.com/r/jaroslaw_moder)

---

## Licences and disclaimer

- **Dear ImGui** — MIT licence, © Omar Cornut. It is downloaded at build time and is not part of this repository.
- Fonts (Segoe UI, Tahoma, Microsoft YaHei) are loaded from your Windows installation and are not distributed.
- The mod contains no files of the game. *Workers & Resources: Soviet Republic* is © 3Division. This project is
  not affiliated with or endorsed by 3Division.
- Use it at your own risk and keep backups of your saves.
