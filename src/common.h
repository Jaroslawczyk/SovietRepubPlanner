#pragma once
#include <array>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include <cmath>
#include <functional>
#include <atomic>
#include <map>
#include "diag.h"

struct V3 { float x, y, z; };
struct V2 { float u, v; };
struct M4 { float m[4][4]; };

void Log(const char* fmt, ...);
std::wstring GameDir();              // folder of SOVIET64.exe, with trailing backslash
std::string WideToUtf8(const std::wstring& w);

// ---- interface language ----
namespace i18n {
    enum { EN, RU, PL, DE, FR, ZH, ES, AR, SK, CS, SR, COUNT };
    extern int lang;                     // current interface language (default English)
    extern int gen;                      // grows on every language change: caches of translated names re-read
    const char* T(const char* ru);       // the Russian UI string of the code -> current language
    void SetLang(int l);
    const char* Code(int l); int FromCode(const char* code);
    const char* NativeName(int l);       // "Deutsch", "简体中文", ...
    const wchar_t* GameFile(int l);      // media_soviet/soviet<X>.btf of the language, nullptr = the game has none
    std::string Arabic(const std::string& logical);   // shaped, visual right-to-left order
    std::string ArabicName(const std::string& en);   // game name (English) -> Arabic, visual order
}
using i18n::T;
// game icon (media_soviet/editor/tool_<id>.png) as an ImGui texture id; nullptr when there is none
void* LoadIconTexture(const std::wstring& path);
bool LoadImageRGBA(const std::wstring& path, std::vector<unsigned char>& px, unsigned& w, unsigned& h);   // a picture file as RGBA (WIC)
void* LoadDdsTexture(const std::wstring& path);   // DDS (DXT1/3/5) top mip as a texture; PNG beside it if no DDS

// The engine: C3DDLL64.dll under the DirectX 11.1 game (SOVIET64.exe), C3DDLL.dll under the DirectX 11.0 one (SOVIET.exe).
inline HMODULE EngineModule() { HMODULE m = GetModuleHandleW(L"C3DDLL64.dll"); return m ? m : GetModuleHandleW(L"C3DDLL.dll"); }

// ---- engine access (IAT hooks on the engine imports) ----
namespace eng {
    void InstallIatHooks();
    bool CameraSeen();                              // the game has started using its camera
    bool Ready();                                   // camera and terrain captured
    bool WorldToScreen(const V3& w, float sw, float sh, float& sx, float& sy);
    bool ScreenToTerrain(float sx, float sy, float sw, float sh, V3& out);
    float TerrainHeight(float x, float z);
    // air pollution grid of the game (200 m cells, see docs/internals.md): the two floats of the cell at (x, z);
    // false when the grid is not there
    bool PollutionAt(float x, float z, float& a, float& b);
    void LogPollutionGrid();                        // debug: size and maxima of the whole grid
    void QueueLevel(const std::vector<V3>& pts, bool exact = false);
    bool TerrainGrid(float& originX, float& originZ, float& step);   // heightmap texel positions: origin + i * step    // flatten: each point is x, target height, z
    void LevelTick();                               // one levelling pass; call on the render thread
    int  LevelPending();                            // points still being levelled, 0 = idle
    int  Occupied(float x, float z);                // 1 = an existing building here, 2 = an existing engine path
    bool OccupancyReady();
    bool CursorActive();                            // the player has a building selected in the game's build menu
    float CursorRot();                              // its rotation, radians
    std::string SelectedType(DWORD* tick);          // ini name of the building picked last in the game menu
    std::string CursorTypeName();                   // engine identifier of that building type
    void StartAutoBuild(const std::vector<V3>& pos, const std::vector<float>& rot, float sw, float sh);
    // line script with the real mouse: action 0 = move only, 3 = left button held for the step (drag)
    void StartScript(const std::vector<V3>& pos, const std::vector<int>& action, const std::vector<int>& frames, float sw, float sh);
    void DumpToolRecords(const std::vector<std::string>& want);
    int  ToolOrder(const std::string& id);          // position of the building in the game's tool table (build menu order), -1 = unknown
    bool InstantSupported();                        // direct build calls exist for this game build
    // one direct call into the game: kind 0 = building "type" at a turned by rot, 1 = road a->b, 2 = footpath a->b
    // kind 3 = a utility line a->b: mgr = offset of the network manager in the game state, lineType / sub / arg as the game's own tool passes them
    struct InstantJob { unsigned char groundOnly = 0; /* tunnel: an end was brought out to the ground (bit 0 A, bit 1 B): then neither end is asked for deeper than planned */ int kind = 0; std::string type; V3 a{}, b{}; float rot = 0; int lineType = 0; uintptr_t ptr = 0; int mgr = 0, sub = 0, arg = -20; float ha = 0, hb = 0; bool design = false /* interchange heights: not smoothed */; bool onBed = false /* route pieces on their levelled bed */; bool curve = false; int chain = -1; bool mirror = false; bool shift = false; int noSnap = 0; float sdx = 0, sdz = 0, edx = 0, edz = 0; /* heading unit vectors at the start / end of a planned arc (the plan's true ones) */ /* curve pieces: the planned heading at the start (unit vector), used when the game found no tangent to continue */ bool retry = false; bool absH = false; int oneWay = 0; float arcR = 0; };   // arcR (curve pieces): the game tool's wheel radius (road manager +0x48) - an arc of that radius, then straight to b; 0: the radius whose arc ends in b (25 m at least), -1: 25 m   // oneWay: 1 traffic a -> b, 2 b -> a (road int +0x1bc, set after the build)   // absH: ha / hb are absolute heights (the ground was raised to them first)   // retry: a refused piece is tried once more after the whole queue (route pieces)   // noSnap: 1 start, 2 end of a road piece not snapped (route pieces: the snap made every free end within ~35 m of another road refused)   // shift: a building refused for a road (code 1) is moved 2 / 4 / 6 m away from the nearest built road   // chain: pieces of one utility line, built in order, the rest skipped after a refusal
    void QueueInstant(const std::vector<InstantJob>& jobs);
    bool InstantBusy();
    std::vector<std::string> TreeTypes();           // forest type names (InstantJob kind 6 plants j.type at j.a)
    void ArcShapeReport(int mgrOffset, float sx, float sz, float cx, float cz, float R, int tag);   // test: how well the built piece starting at (sx, sz) follows the circle round (cx, cz)
    bool InstantTunnelHeights(size_t at, float& ya, float& yb);   // a tunnel job's end heights as built (absolute), when the job loop chose them
    void InstantResults(std::vector<int>& codes);   // building: -1 placed, 10 ground too uneven; line: 1 placed
    void DebugDumpTools();
    void DebugDumpLoad();
    void DebugDumpRoads();
    void LogDarkness();                             // debug: log exe+0x9d5d84 every 20 s while DistrictPlanner.darkness exists                           // debug: log node capacities and building loads from the running game
    void SetPathSnapMode(int mode);
    void SetStraightLines(bool on);
    void SetLookOffset(bool on, float dx, float dy, float dz);
    void DebugCamFind();
    bool LookAtNow(V3& out);                       // the point the view looks at (last frame)
    void MoveCamera(float dx, float dy, float dz); // shift the game view
    void MoveEye(float dx, float dy, float dz);    // test: shift only the eye (a tilted view)
    bool GamePaused();                              // the game is on pause (G+0x5cc = 0, found 2026-12-06 by comparing memory before / after the pause key)
    bool SetDemolishResidents(bool force);          // true: the demolition call takes houses with people in (they are moved to other houses); false: the game's rule
    int KillResidents(uintptr_t bl);                // (unused, kept for the callers)
    int FinishDemolition(uintptr_t bl);             // a building the game has taken for demolition: progress to 0, gone next frame (1 done, 0 not (yet) demolishing, -1 gone)
    int GameSpeed();                                // G+0x5cc as it is (0 paused)
    void SetGameSpeed(int v);                       // writes it (v > 0) - the delete run speeds the game up
    int AchievementFlags();
    bool ClearSettingsChanged();                    // G+0xd49a = 0 (achievements no longer blocked by a parameters change)                         // bits: 1 achievements on, 2 cheats used, 4 game settings changed; -1 unknown build
    void TogglePause();                             // the game's own TOGGLE_PAUSE button, pressed once
    void MoveCameraTo(float x, float z);           // put the view centre on this world point (read from the game at move time)                            // debug: where the game keeps the camera look-at / position   // debug: every view position is shifted by (dx, dz)                 // debug: 0 = snap footpath ends like the area paste, 1 = like the building tool
    void DebugSetTool(const char* name);            // debug: make this game tool the current one
    void InstallPathLogging();
    // buildings already standing in the game (engine list exe+0x9e6a18): ini name, position, yaw (radians, same
    // sense as the build cursor rotation)
    struct WorldBld { std::string id; V3 pos; float yaw; };
    void ListBuildings(std::vector<WorldBld>& out);
    // a standing building for the zone statistics: construction site flag (+0xe58), workers now (+0xc40) and needed
    // (+0xdec), construction stages (+0x610: per resource delivered / needed, "workers" = man-days of work)
    struct ZoneRes { std::string res; float have = 0, need = 0; };
    // connections (+0xa10, records gx::CS() bytes): kind +0, world position +8, attached +0x28 (see docs/internals.md)
    struct ZoneConn { int kind = 0; V3 p; bool att = false; };
    struct ZoneBld { uintptr_t ptr = 0; std::string id; V3 pos; float yaw = 0; bool mirror = false; bool site = false; int wNow = 0, wNeed = 0, live = 0, liveAll = 0; std::vector<ZoneRes> cost; std::vector<ZoneConn> conns; };
    void ZoneScan(std::vector<ZoneBld>& out);
    // purchase / sale prices of every resource (resource object +0x58 +0x5c +0x60 +0x64), build 26898154 only
    bool ResourcePrices(std::vector<std::pair<std::string, std::array<float, 4>>>& out);
    // the game's own vehicle prices (VehicleTypes, script 112000): array at G+0x128f8 of 0xa0c8-byte records, name
    // +0x200, price USD +0x860c, RUB +0x8610 (build 26898154; the files all say COST_RUB 4300)
    bool VehiclePrices(std::map<std::string, std::pair<int, int>>& rubUsd);
    // lines already built in the game: mgrOffset 0xf7a0 roads, 0xf968 footpaths; each piece as its curve points
    void ListNetLines(int mgrOffset, std::vector<std::vector<V3>>& out);
    // the same with both node positions as the ends (the curve points stop short of the nodes: the zone map showed
    // cut dead ends and gaps at junctions) and every node with the number of pieces that meet there
    struct NetPiece { std::vector<V3> pts; UINT64 n1 = 0, n2 = 0; int type = -99; int oneway = 0; };   // type: road kind at piece+0x120 (roads only)
    struct NetNode { V3 p; int deg = 0; };
    void ListNetPieces(int mgrOffset, std::vector<NetPiece>& pieces, std::vector<NetNode>& nodes);
    // traffic (traffic_game.inl): the game's own signs, junction modes and one-way roads, and the mod's turn bans
    struct TrRoad { V3 to; int deg; int oneway; int sign; int value; int type = 1; std::vector<V3> line; };     // line: the road from the node outwards (up to ~50 m), type: piece +0x120     // a road at a node: neighbour node, compass angle, 1 leaves only / 2 enters only; the sign met driving along it from the node
    struct TrNode { V3 p; int cross; std::vector<TrRoad> roads; bool lit = false; };   // lit: the lights have power (junction +0xd2; the game switches them off without it)          // junctions (3+ roads) and nodes with a sign; cross: -1 none, 0 no signs, 1 main roads, 2 lights
    struct TrCmd { int kind; V3 p, q; int a = 0, b = 0; bool both = false; };   // 0 sign, 1 sign off, 2 junction mode, 3 one-way, 4 road kind a / b, 5 lamps to the other side, 6 vehicles through the junction at p find a new way
    struct TurnBan { float x, z; int from, to; int who = 0; };   // who: 0 every road vehicle, else the game's vehicle bits (1 cars, 0x10 buses, 0x100 farm, 0x1000 trucks) or the mod's 0x10000 trams, 0x20000 trains                           // at the junction x z: not from the road at angle `from` onto the road at angle `to`
    bool TrafficOk();
    void TrafficList(const V3& c, float r, std::vector<TrNode>& out);
    void TrafficQueue(const TrCmd& c);
    void TurnList(std::vector<TurnBan>& out);
    void TurnSet(const TurnBan& b, bool banned);
    struct RailSignal { V3 p, d; bool busy = false; std::vector<V3> lane; };   // a block signal for trains and trams on a road with rails: at p for travel along d; lane: its block
    void SignalList(std::vector<RailSignal>& out);
    void SignalSet(const V3& p, const V3& d, bool on);
    int TurnRefused();
    int GameWindows();                                                     // how many of the game's own windows are open
    // test: road pieces with a point within r of c - their ints +0..+0x3ff logged; setOff >= 0 writes setVal there
    void RoadFields(V3 c, float r, int setOff, int setVal);
    // test: the road construction manager (0x1000 bytes) and G+0xf000..+0x10000 written to DistrictPlanner.mgr_<tag>.bin
    void DumpRoadMgr(const char* tag);
    // trees in a box (3 m cells with at least one tree), counted by the forest's editor selection on the render thread:
    // request, then take the result a frame or more later
    void RequestTreeScan(V3 mn, V3 mx);
    bool TakeTreeScan(std::vector<V3>& out);
    // trees in these boxes removed (forest editor selection + delete, render thread); done after a frame or more
    void RequestTreeDelete(const std::vector<std::pair<V3, V3>>& boxes);
    bool TreeDeleteDone(int* count);
    // building types the game replaced by newer ones: their tool record (G+0xd280, 0x2d0 bytes) has a pointer at +0x60
    // (to the newer type's object, which that type keeps at +0x58); such types are not in the build menu
    bool ReplacedTypes(std::vector<std::string>& out);
    bool TreeTools(std::vector<std::pair<std::string, std::vector<std::string>>>& out, bool log = false);
    bool GameGuiHiddenNow();         // reads the game's own flag (G+0xffc)
    extern bool g_gameGuiHidden;     // the game's own interface is hidden (TOGGLE_GUI): the mod draws nothing
    void StopAutoBuild();
    bool ScriptActive();                            // a line script is driving the real mouse
    bool AutoBuildActive();
    void AutoBuildStats(int& done, int& failed, int& left);
    void BeginFrame();                              // refresh cached matrices
    extern char g_scriptButton[64];
    extern bool g_blockMouseButtons;                // game sees no mouse buttons
    extern bool g_blockMouseMove;                   // game sees no wheel / relative motion
    float TakeWheel();                              // wheel notches the game read while the cursor was over our panel
    extern int g_frame;                             // our frame counter (the wheel is taken once a frame)
    extern bool g_hideMouse;                        // game sees the cursor tooFar off-screen
    const unsigned char* KeyStates();               // DirectInput key states of the game (256 DIK bytes) or null
    extern bool g_blockKeys;                        // game sees no keyboard
    extern bool g_modWantsEsc;
    extern std::atomic<bool> g_escHit;              // Esc was pressed (set by the input refresh, taken by the UI)                      // a mod window is in front or a pick is on: Esc is the mod's (game sees none)
}

// ---- building catalog ----
// Where a footpath (kind 0) or a road (kind 1) joins the building: model coordinates, direction pointing outwards.
// Utilities: 2 water in, 3 water out, 4 sewage in, 5 sewage out, 6 heating (small pipe), 8 power in, 9 power out (medium voltage).
struct Conn { int kind; float x, z, dx, dz; float y = 0; };   // y: height of the connection point above the model origin
struct BuildingType {
    std::string id;         // ini file name without extension
    bool inMenu = true;     // false: the game's tool record names a newer type that replaced it (tool +0x60), so it is
                            // not in the build menu (playground_tenis -> playground_tenis2); the planner never picks it
    std::wstring icon;      // own picture (DLC: imagegui.png in its folder); empty = media_soviet/editor/tool_<id>.png
    bool dlc = false;       // from media_soviet/dlc*/buildings/<id>/
    bool lshape = false;    // an L-shaped (corner) section: its box has two parts and one corner of it is empty
    float lex = 0, lez = 0; // that empty corner's side in the model (+-1 x, +-1 z): it goes into the courtyard
    std::string name;       // localized, UTF-8 (current interface language)
    int nameId = -1;        // id in the game text files (media_soviet/soviet<Language>.btf)
    std::string category;   // LIVING, SHOP, ...
    std::string material;   // brick / panels / wood ... (from construction cost)
    std::string style;      // STYLE_FLAG
    int   capacity = 0;     // residents (LIVING)
    float quality = 0;      // QUALITY_OF_LIVING
    int   workers = 0;
    float sx = 0, sz = 0;   // footprint size, meters
    float height = 0;
    float cx = 0, cz = 0;   // footprint centre in model coordinates (the model origin is rarely the centre)
    std::vector<Conn> conns;
    bool  needsRoad = false; // cannot work without a road for vehicles
    int   vehStations = 0;
    std::vector<Conn> railConns;   // $CONNECTION_RAIL / _ALLOWPASS (kind 14), kept apart: industry boxes use conns  // $VEHICLE_STATION: places where trucks load / unload at the building itself
    // Utility loads the way the game's type loader (SOVIET64.exe 0x10e1f0) computes them, see docs/mechanics.md 4.4.
    int   profs = 0;        // $PROFESORS_NEEDED
    int   serve = 0;        // $CITIZEN_ABLE_SERVE
    float fLive = 1.0f, fLiveServe = 0.2f, fLight = 1.0f, fLightServe = 0.2f;   // $ELETRIC_CONSUMPTION_*_FACTOR*
    bool  heatBig = false;  // has $CONNECTION_HEATING_BIG
    float engineSpeed = 0;  // $ENGINE_SPEED (pumps): adds engineSpeed x 0.01 MW
    float fWater = 1.0f;    // $WATER_CONSUMPTION_LIVING_WORKER_FACTOR
    int   fuelStorages = 0; // ini storages of liquids / water / sewage: each adds 0.05 MW
    bool  noHeat = false, noPower = false, noWater = false, noSewage = false;   // $HEATING_DISABLE, $ELECTRIC_DISABLE, $WATERSEWAGE_DISABLE, $SEWAGE_DISABLE
    float waterLoad = 0;    // water tank the building fills from the network (50 residents = 2.25)
    float sewageLoad = 0;   // the same for sewage
    float heatLoad = 0;     // hot-water tank units the building asks for (game value; 50 residents = 35)
    float powerLoad = 0;    // MW the building asks for
    float powerNight = 0;   // MW drawn at full darkness with every worker present (adds the lighting half, 0x1bca60)
    float heatCap = 0;      // heat exchanger / heat pumping station: what it can serve (1000, big 3000)
    float powerCap = 0;     // substation 2.5, transformer 19, rail trafo 14 MW
    // $PRODUCTION / $CONSUMPTION <resource> <t per worker per day at full effect>, $CONSUMPTION_PER_SECOND (power, MW per worker)
    std::vector<std::pair<std::string, float>> prod, cons;
    float powerPerWorker = 0;
};
namespace catalog {
    void Load();
    const std::vector<BuildingType>& All();
    void SetLanguage(int lang);                     // switch BuildingType::name and GameText to i18n language
    void SetReplaced(const std::vector<std::string>& ids);   // marks these types inMenu = false
    std::string GameText(int id);                   // a string of the game's text files by id (current language)
}

// ---- planner ----
// Works in a local frame (u, v) in meters; the UI maps it to the world and supplies terrain heights.
struct ServiceRule {
    const char* category;
    const char* label;
    bool  enabled;
    int   perResidents;     // one building per N residents
    int   typeIndex;        // index into catalog::All(), -1 = none
    const char* prefer = nullptr;   // building id picked by default (else the smallest of the category)
    // demand sizing (user, 2026-11-29: "one small grocery and a bar cannot serve the district - people queue"): the
    // district needs visitShare x residents places at once; buildings of the pool (comma list of ids, empty = the
    // whole category) are picked by their real capacity (workers x $CITIZEN_ABLE_SERVE) - one department store
    // rather than many small shops. 0 = the old "one per perResidents".
    float visitShare = 0;
    const char* pool = nullptr;
    int   minCount = 1;     // at least this many (sport "mixed": two pitches)
};
struct PlanInput {
    std::vector<std::pair<V2, int>> forceSvc;       // service type put in place of the house slot of a street row nearest the point
    int extraNorm[3] = { 0, 0, 0 };
    float extraNeed[3] = { 0, 0, 0 };   // places each of those extra ones should hold (sizes the building, not always the smallest)   // shops / kindergartens / schools added on top of the demand (houses past the walking norm)
    int ringCorners = 0;             // ring road corners: 0 arcs, 1 crossings with 12 m stubs              // shops added on top of the demand (houses past the walking norm)
    std::vector<V2> poly;                           // district outline
    int   population = 1000;
    float gap = 8.0f;
    float band = 7.0f;                              // strip of a footpath between two rows of buildings, m
    bool  fillAll = false;
    unsigned seed = 0;                              // H-<n>: 0 = plain order, otherwise the houses (and services) are shuffled
    int   servicePop = 0;                           // residents the services are counted for (0 = population)
    float linkEndOff = 2.0f;                        // village link end: metres beyond the planned road edge
    bool  straightLinks = true;
    bool  crossLinks = true;                        // village: each entrance link also crosses its street - the only way the game joins a footpath to a road (finished roads only; the build retries these later)                     // village: entrance footpaths as one straight piece to the street
    bool  axisLinks = true;                         // village: entrance links end on the street axis (joined there), no crossing
    bool  allEntrances = true;                      // a footpath to every pedestrian entrance (8 m apart at least), not only the cheapest
    bool  courtyards = false;                       // village: blocks with a footpath in the middle, houses facing it (user 2026-11-29)
    bool  pairCrossings = false;                    // village: opposite crossings share one (DistrictPlanner.paircross; off: half the crossings are refused and a pair then loses both houses)
    bool  ringRoad = false;
    bool  boiler = false;
    bool  autoStops = false;                        // village: the planner spreads the stops over all streets itself (stopsU ignored)                           // put a small boiler house (heating plant) far from the houses and feed the heat nodes from it                         // a street round the whole outline (village layout)
    int   layout = 1;                               // 0 parallel strips, 1 microdistricts (blocks), 2 village / suburb: houses on both sides of every street
    bool  blocks = true;                            // microdistricts: street grid, houses round each block, courtyards (false = old parallel strips)                          // build up the whole area: houses until nothing fits
    std::vector<int> houseTypes;                    // catalog indices
    std::vector<float> houseWeights;                // share of each type among the houses (any scale); empty = equal
    std::vector<ServiceRule>* services = nullptr;
    int   roadType = 1;                             // 0 none, 1 street, 2 avenue
    float roadV = 0;                                // where the street crosses the district
    std::vector<float> stopsU;                      // bus stops along the street
    struct ExtPort { int kind; float u, v, h; };        // a connection of a building that already stands (local frame)
    std::vector<ExtPort> extPorts;
    std::vector<std::vector<V2>> extRoads;          // roads already in the game (local frame): the plan joins them and does not double them                  // the planner feeds each network from the nearest fitting one
    int   stopType = -1;
    bool  crossRoad = false;                        // a second street across the first one (crossroads in the middle)                            // catalog index of the stop building (bus, trolleybus, tram); -1 = only mark the place
    float streetSpacing = 250;                      // a parallel street every N metres, 0 = one street only
    bool  utilBuild[4] = {};
    std::vector<V2> extNodes[4];                    // node buildings that already stand (local frame): they serve houses in reach                        // put this network's buildings and lines into the plan
    bool  utilChain = false;                        // also put switches and pipes between the nodes (the game bends such pipes into loops)
    bool  powerTrafo = true;                        // put a transformer for the substations too
    float utilRadius[4] = { 250, 250, 380, 250 };   // water, sewage, heating, power: how far a node serves, m (from the exe, see docs)
    // node load (the game checks only heating and power): a building's demand is split evenly among all nodes of the
    // network within reach; a node is overloaded above 90 % of its capacity. Values read from a running game.
    float utilPerPerson[4] = { 0, 0, 0.7f, 0.002f };  // heat-tank units / MW per resident (50-resident brick house: 35 and 0.1)
    float utilNodeCap[4] = { 0, 0, 1000, 2.5f };      // small heat exchanger 1000, substation 2.5 MW; 0 = the game sets no limit
    bool  houseMirror = false;                      // housing variety: mirror every other house (by the seed)
    std::vector<V2> noMirror;                       // house centres that stay unmirrored (no footpath found when mirrored)
    float houseTilt = 0;                            // housing variety: turn houses by up to this many degrees (lot permitting)
    float stopCover = 0.8f;                         // village auto stops: straight cover radius = walkRadius * this
    int   cornerType = -1;                          // perimeter blocks: the L-shaped section for the block corners (-1 none)
    bool  perimeter = false;                        // microdistricts as perimeter blocks: houses only along the block edges, end to end; the courtyard keeps the services and green
    bool  noServiceRows = false;                    // village: no deeper rows for shops / kindergartens / schools (they cost house lots)
    bool  localOnly = false;                        // leave out town-wide services: the residents did not fit with them
    bool  stopsAllStreets = false;                  // microdistricts: stops also on the streets parallel to the main one, in the main street's stop columns
    float walkRadius = 400;                         // how tooFar residents walk to a stop
    float maxDiff = 3.0f;                           // allowed height difference under one building
    std::function<bool(float, float)> occupied;     // something already stands at (u, v); may be empty
    std::function<float(float, float)> height;      // terrain height at (u, v); may be empty
};
struct Placed {
    int type; float u, v, w, d; bool rotated;
    int rot = 0;                                    // quarter turns: model X along +u, +v, -u, -v
    float ou = 0, ov = 0;                           // where the model origin goes (the game's cursor point)
    float pad = 0, cut = 0, fill = 0;               // levelled height, earth to remove / add (m3)
    bool tooFar = false;                               // too tooFar from every stop
    signed char net = -1, role = 0;                 // utility building: network 0..3; role 0 = node serving houses, 1 = switch / transformer
    short grp = 0;                                  // node and its switch share a number
    bool stop = false;                              // a stop the street runs through
    bool mirror = false;                            // the game's mirror flag (model z negated before turning)
    float tilt = 0;                                 // extra turn beyond the quarter turns, radians (housing variety)
    float normD[3] = { -1, -1, -1 };                // house: walk to the nearest shop / kindergarten / school (-1 none)
};
// A model point (or direction) of a placed building in plan axes, relative to its origin: mirror, quarter turns, tilt.
inline V2 PlacedTurn(const Placed& b, float x, float z) {
    if (b.mirror) z = -z;
    float a = (b.rot & 3) * 1.5707963f + b.tilt, c = cosf(a), s = sinf(a);
    return { x * c - z * s, x * s + z * c };
}
struct UtilSeg { int net; float u1, v1, u2, v2; float h1 = 0, h2 = 0; };   // h: height of the end above the ground (connection point)
struct PathSeg { float u1, v1, u2, v2; };
struct RoadSeg { float u1, v1, u2, v2, width; bool curve = false; };   // curve: built as an arc continuing the previous piece (rounded corner)
struct PlanResult {
    std::vector<Placed>  buildings;
    std::vector<PathSeg> paths;
    std::vector<PathSeg> kerbLinks;                 // paired crossings: pieces along the far kerb (pathBuild 2 = built after the crossings)
    std::vector<char>    pathBuild;                 // per path: 0 = only the walking line along a street (the street has pavements)
    std::vector<RoadSeg> roads;
    std::vector<V2>      stops, crossings;
    int joinedRoads = 0, droppedRoads = 0, straightDrives = 0;
    float steepCut = 0;
    int straightLinks = 0, straightMiss = 0;            // village: entrance links drawn straight / left to the path search                             // metres of street left out because the ground is too steep          // plan street ends tied to existing roads / plan pieces already built
    std::vector<PathSeg> drives;                    // driveways from the street to road connections
    std::vector<V2>      pedPts, roadPts;           // connection points that got a footpath / a driveway
    int noPath = 0, noRoad = 0;
    std::vector<V2> mirrorNoPath;                   // mirrored houses the plan found no footpath to
    int axisLinks = 0;                              // entrance links ending on a street axis
    int extraEntrances = 0;                         // footpaths to a building's further entrances (allEntrances)
    int walkUnjoined = 0;                           // houses with no planned way to any stop (distance estimated straight)
    int cutOff = 0, cutOffPaths = 0;                // buildings / footpaths dropped: not joined to the street net                     // buildings left without a footpath / without a needed road
    int capacity = 0, houses = 0, services = 0, unplaced = 0, farHouses = 0, steepSkipped = 0, jobs = 0, busySkipped = 0;
    std::vector<V2> utilNodes[4];                   // substations next to the streets
    int   utilUncovered[4] = {};                    // buildings out of reach of every node
    float utilDemand[4] = {};                       // total demand of the district (heat-tank units, MW)
    float utilMaxLoad[4] = {};                      // most loaded node, share of its capacity (0.9 and more = the game warns)
    int   utilOverloaded[4] = {};                   // nodes above 90 %
    std::vector<UtilSeg> utilLines;                 // pipes / wires between the utility buildings
    float utilLen[4] = {};                          // their length per network, m
    int   utilNoLine[4] = {};
    float utilFeed[4] = {};                         // length of the line from an existing source, 0 = none found                       // connections that found no way or no free port
    float normWalk[3] = { -1, -1, -1 }; int normFar[3] = { 0, 0, 0 };   // SNiP II-60-75 norms: shop 400, kindergarten 350, school 500 m
    bool localOnly = false;     // town-wide services were left out so that the houses fit
    float pathLength = 0, roadLength = 0, maxWalkToShop = -1, maxWalkToStop = -1, cut = 0, fill = 0;
};
PlanResult MakePlan(const PlanInput& in);
float NormRadius(const std::string& category);
bool PolyScan(const std::vector<V2>& poly, float v, float& left, float& right);   // widest span inside at height v
bool PolyContains(const std::vector<V2>& poly, float u, float v);
std::vector<RoadSeg> RingRoadAlong(const std::vector<V2>& poly, float hw, std::vector<V2>* axis = nullptr);   // ring road along an outline: legs + corner arcs

// ---- ui ----
namespace ui {
    void ApplyStyle();      // paper look matching the game windows
    float Scale(float screenHeight);   // interface size: 1 on a 1080p screen, or the player's own percentage
    void Draw();            // called once per frame between ImGui::NewFrame and Render
    bool WantsGameMouse();  // true while the mod uses clicks on the map (drawing the outline, dragging a stop)
}
