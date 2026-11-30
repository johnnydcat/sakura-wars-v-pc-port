// DEV ONLY (--autobattle): plays SLG battles and clicks through story text for automated bring-up runs.
//
// It only reads game memory and returns input (buttons + Nunchuk stick) that main.cpp feeds through the same
// path as --input (swv_input_inject / swv_input_inject_stick). It never writes game state.
//
// Game structures read (offsets in the game's own layout, from the decomp; all native-endian on the PC):
//   gGnkSequenceId              s32   current game sequence (2001.. = SLG battles, 1000s = ADV)
//   gSlgWork (T_lbl_8056FFBC *) battle work, NULL outside battles
//     +0x0228  SlgUnit *[n]      unit list (text_801BE824.cpp: "the unit list, f3B4 entries")
//     +0x03B4  u32               unit count
//     +0x30AC  f32[4]            last stick direction in world space (SlgPadSys_CalcStick output; used to
//                                calibrate the camera yaw)
//   gSlgUnitSys +0x80           SlgArmsCommandMenu * (the Minus turn menu)
//     +0x4C  s32                 menu state: 0 closed, 4 selecting, 5.. a child window opening/open
//     +0x50  s32                 cursor: 1 Return, 2 End Turn, 3 Information, 4 Situation
//   MrsGetUnit(0x1000) +0x04    u32 flags of the message-window unit; bit 31 = busy (printing / waiting for A),
//                               the same test AdvScrInst_Print uses to wait for its message
//   SlgUnit
//     +0x070..0x07E s16[8]      stat block (logged; HP candidates)
//     +0x0048  s32               side: 0 player, 1 enemy, 2/3 neither (fn_801C1CD4: whom a unit may attack)
//     +0x0454  s32               field (map area) the unit is in
//     +0x0090  s32               unit index (the "Unit:%d" of the [SLG][State] log)
//     +0x0094  s32               character id (< 100: player side, >= 100: enemies)
//     +0x00BC  f32[4]            position (x, y, z, 1)
//     +0x0400  SlgUnitStateBase *current state task (+0x50 = state id, index into SlgUnitStateNames)
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_joystick.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

unsigned g_quietFrom = 0, g_quietTo = 0;
bool g_untilMyTurn = false;  // --autobattle-until-myturn: stop when a player unit is first in control ...
unsigned g_stopFrame = 0;    // ... which happened at this frame (0: not yet)
unsigned g_until = ~0u;  // --autobattle-until F: stop all automatic input from frame F  // --autobattle-quiet F:N: no automatic A presses in [F, F+N)

extern "C" {
void swv_gfx_dump_request(unsigned n);  // platform/gfx/src/gx_vertex.cpp (DEV)
void swv_dev_shot_burst(unsigned n, unsigned every);  // main.cpp (DEV)
extern int gGnkSequenceId;
extern void* gSlgWork;
extern void* gSlgUnitSys;
int MrsGetUnit(int id);  // the game's own unit lookup (a pure search of gMrsUnitManager)
// free-movement map (AMV), read-only queries of the game (decomp text_801E4380.cpp, text_801F3EF4.cpp)
int AmvConductor_GetHostPuppet(void* conductor);
int AmvConductor_IsControllable(void* conductor);
int AmvConductor_TestPlaceFlag(void* conductor, int place);
int AmvMap_GetCollisionNo(void* map, void* pos);  // vertical ray: floor attribute under pos (-1: none), sets pos.y
void AmvPuppet_GetCameraDir(void* puppet, float* right, float* forward);
int AmvPuppet_GetMode(void* puppet);
int AmvCTron_GetTime(void* ctron);
// SLG area exits (decomp text_801A60F4.cpp SlgUnit_GetAreaEntry: the same queries)
extern void* gSlgMain;
int SlgMapSys_GetFieldModel(void* mapSys, int field);
int SlgMapSys_GetFieldGrid(void* mapSys, int field);
void* SlgUnit_GetFieldData(void* unit);
void HyColl_SetBackfaceCull(int);
void HyColl_SetFirstHitOnly(int);
void* HyColl_QuerySegment(int model, void* fieldPos, int segment, int hits);
extern void* SysEyecatch_vtbl[];             // decomp text_800CD074.cpp
void SysEyecatch_State2(void* self);         // the menu's "waiting for input" state
extern void* SysMainMenu_vtbl[];             // decomp text_800DCE94.cpp
void SysMainMenu_State3(void* self);         // the main menu's "reading input" state
void SysCaution_StateCmdPrint(void* self);   // decomp text_800C7EB0.cpp: a message window with choices
int MrsClickLayer_HitTestScene(void* layer, int x, int y);  // decomp text_80082D1C.cpp: area id under a point
void swv_input_inject_pointer(int active, float x, float y);  // platform/gfx/src/input.cpp
void swv_dev_key(int scancode, int down);  // main.cpp (DEV): an SDL keyboard event, as --key sends them
void swv_input_set_map_walk_free(int on);  // platform/gfx/src/input.cpp (the "Map walking" setting)
int swv_input_map_walk_free(void);
// stick LIPS (decomp text_801DB44C.cpp): the gesture table (33 entries of 0x20 bytes: +8 name, +0xC start angle,
// +0x10 arc, +0x1C flags) and the recognizer of one dial (it only touches the dial record)
extern const unsigned char lbl_803C5368[];
void fn_801DD7E4(void* unit, void* dial, unsigned mode, float x, float y);
}

namespace {

enum : int {  // SlgUnitStateNames (text_801BE204.c)
  ST_STAY = 2,
  ST_BOOT = 3,
  ST_BEGIN_TURN = 4,
  ST_END_TURN = 5,
  ST_MYTURN_STAY = 6,
  ST_MOVE = 7,
  ST_LOCKON = 9,
  ST_ATK_NORMAL = 14,
  ST_DAMAGE = 20,
  ST_DESTROY = 21,
};

const char* const kStateNames[30] = {"-",        "-",        "STAY",      "BOOT",       "BEGIN_TURN", "END_TURN",
                                     "MYTURN",   "MOVE",     "JUMP",      "LOCKON",     "GUARD",      "RECOVER",
                                     "YELL",     "INVOKE",   "ATK_NORMAL", "ATK_SPECIAL", "ATK_UNION", "ATK_COOP",
                                     "ATK_COOPED", "FR_COUNTER", "DAMAGE", "DESTROY",   "CAPT_CMD",   "PROTECT",
                                     "AREA_MOVE", "HELP_ME",  "GEN_UNIT",  "CUSTOM",     "COUNTERED",  "EXT_OP"};

constexpr unsigned kA = 0x0800, kB = 0x0400, kDown = 0x0004, kUp = 0x0008, kZ = 0x2000, kPlus = 0x0010, kMinus = 0x1000;

template <typename T>
T rd(const void* base, unsigned off) {
  T v;
  std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof v);
  return v;
}

struct Unit {
  const void* p;
  int index, chara, state;
  int side, field;  // +0x48: 0 player, 1 enemy, 2/3 not a target (fn_801C1CD4); +0x454: map field (area)
  float x, z;
  short stats[8];
};

int read_units(Unit* out, int max) {
  const void* w = gSlgWork;
  if (w == nullptr) {
    return 0;
  }
  const unsigned n = rd<uint32_t>(w, 0x3B4);
  if (n > 256) {  // battle 2002 has unit slots up to 77
    return 0;
  }
  int k = 0;
  for (unsigned i = 0; i < n && k < max; ++i) {
    const void* u = rd<const void*>(w, 0x228 + i * 4);
    if (u == nullptr) {
      continue;
    }
    Unit& d = out[k++];
    d.p = u;
    d.index = rd<int32_t>(u, 0x90);
    d.chara = rd<int32_t>(u, 0x94);
    d.side = rd<int32_t>(u, 0x48);
    d.field = rd<int32_t>(u, 0x454);
    d.x = rd<float>(u, 0xBC);
    d.z = rd<float>(u, 0xC4);
    const void* st = rd<const void*>(u, 0x400);
    d.state = st ? rd<int32_t>(st, 0x50) : -1;
    std::memcpy(d.stats, static_cast<const uint8_t*>(u) + 0x70, sizeof d.stats);
  }
  return k;
}

const char* sname(int s) { return s >= 0 && s < 30 ? kStateNames[s] : "?"; }

struct State {
  float yaw = 0.f;          // camera yaw: world(x,z) = R(yaw) * (sx, -sy)
  float lastSx = 0.f, lastSy = 0.f;
  bool stickWas = false;
  unsigned stickRun = 0;    // consecutive frames with the stick pushed
  unsigned turnFrames = 0;  // frames this unit has been in control this turn
  unsigned pulse = 0;       // frames left of the current button pulse
  unsigned pulseMask = 0;
  unsigned cooldown = 0;    // frames before the next pulse
  int lastActive = -1, lastState = -1;
  unsigned sinceChange = 0; // frames in the same (unit, state)
  float lastX = 0.f, lastZ = 0.f;
  unsigned stuck = 0;
  unsigned detour = 0;
  int target = -1;
  unsigned lockTries = 0;
  bool giveUp = false;
  const void* dead[256] = {};  // per unit index: the unit object last seen in DESTROY (it stays in the list for a
                              // while). Events release and re-create units, and the indices are reused, so the
                              // object pointer and the character id are part of the key and an empty list clears it.
  int deadChara[256] = {};
  int lastSeq = -1;      // this turn: stop attacking and end the turn (a lock-on that does not resolve)
  int turnUnit = -1;
  float dbgDist = 0.f;
  unsigned camFrames = 0;   // frames the camera unit has been busy
  unsigned lipsFrames = 0;  // frames the LIPS unit has been busy
  unsigned farLocks = 0;    // lock-on attempts from a distance this turn
  float bestDist = 1e30f;   // closest this unit got to its target this turn
  bool improved = true;
  float detourSign = 1.f;
  unsigned detourLen = 60;
  float detourAngle = 0.f;
  unsigned blocked = 0;     // successive blocked detections without any movement
  unsigned retreat = 0;     // frames left of backing away from the nearest unit
  unsigned noMove = 0;      // frames in MYTURN with the stick pushed and no movement (move gauge empty)
  float turnX = 0.f, turnZ = 0.f;  // where the unit stood when this turn began
  bool retreatHome = false;        // the current retreat goes back there
  const void* skip[6] = {};  // this turn: enemies next to the unit that A would not lock on to
  int nSkip = 0;
  unsigned navStale = 0;  // frames on the grid path without getting closer; too many: straight line this turn
  float navBest = 1e30f;
  bool navOff = false;
  bool toExit = false;    // this frame: walking to / standing on an area exit (AreaMove instead of End Turn)
  int menuState = 0;      // SlgArmsCommandMenu state (+0x4C) and how long it has held
  unsigned menuSince = 0;
} g;

void press(unsigned mask, unsigned len, unsigned cool) {
  if (g.pulse == 0 && g.cooldown == 0) {
    g.pulseMask = mask;
    g.pulse = len;
    g.cooldown = len + cool;
  }
}

// ---- SLG area exits ---------------------------------------------------------------------------------------
// A battle map can have several fields (battle 2002: three); a unit only reaches enemies of its own field
// (unit +0x454). Fields are joined by exits: floor polygons whose collision attribute (hit +0x2C) is listed in
// the exit table gSlgWork->f50 (+0x44 count, +0x48 entries of 0x9C bytes: +0x80 field, +0x84 attribute = the
// field it leads to). Standing on one enables "AreaMove" (cursor 0) in the ARMS command menu.
// floor attribute under (x, z) in the unit's field, -1: none (the vertical ray of SlgUnit_GetAreaEntry)
int slg_floor_attr(const void* unit, float x, float z) {
  if (gSlgMain == nullptr) {
    return -1;
  }
  void* u = const_cast<void*>(unit);
  const int model = SlgMapSys_GetFieldModel(rd<void*>(gSlgMain, 0x80), rd<int32_t>(unit, 0x454));
  void* fd = SlgUnit_GetFieldData(u);
  if (model == 0 || fd == nullptr) {
    return -1;
  }
  const float y = rd<float>(unit, 0xC0);
  float seg[8] = {x, y + 60.f, z, 1.f, x, y - 1000.f, z, 1.f};
  int hits[5] = {0, 0, 0, 0, 0};
  HyColl_SetBackfaceCull(0);
  HyColl_SetFirstHitOnly(1);
  const void* r = HyColl_QuerySegment(model, static_cast<uint8_t*>(fd) + 0xD0, static_cast<int>(reinterpret_cast<intptr_t>(seg)),
                                      static_cast<int>(reinterpret_cast<intptr_t>(hits)));
  return r ? static_cast<int>(rd<uint32_t>(r, 0x2C)) : -1;
}

// ---- SLG grid path -------------------------------------------------------------------------------------------
// SlgGrid (SlgMapSys_GetFieldGrid; decomp text_8014233C.cpp): +0x48 cell count, +0x4C cells (0x10 bytes: +4 flags,
// +8 floor height), +0x68/+0x6C origin x/z, +0x70/+0x74 cell size, +0x78/+0x7A width/height (s16), +0x7C != 0 for
// the ring-shaped aerial maps (not handled). Cell flags: bit 0 floor, bit 1 obstacle (the rest is per-search state). This is the grid the
// CPU units plan their moves on. A breadth-first search from the target over walkable cells whose floor heights
// differ by less than a step gives every cell its distance; the unit walks down that gradient (around walls, up
// stairs) instead of straight at the target.
struct GridNav {
  const void* grid = nullptr;
  int w = 0, h = 0, tcx = -1, tcz = -1;
  float x0 = 0, z0 = 0, cw = 1, ch = 1;
  unsigned frame = 0;
  std::vector<int> dist;
};
GridNav g_nav;

bool nav_cell(const GridNav& n, float x, float z, int* cx, int* cz) {
  *cx = static_cast<int>(std::floor((x - n.x0) / n.cw));
  *cz = static_cast<int>(std::floor((z - n.z0) / n.ch));
  return *cx >= 0 && *cz >= 0 && *cx < n.w && *cz < n.h;
}

// distances to (tx, tz) in the unit's field; false: no usable grid
bool nav_build(const void* unit, float tx, float tz, unsigned frame) {
  GridNav& n = g_nav;
  const void* grid = gSlgMain ? reinterpret_cast<const void*>(static_cast<intptr_t>(
                                    SlgMapSys_GetFieldGrid(rd<void*>(gSlgMain, 0x80), rd<int32_t>(unit, 0x454))))
                              : nullptr;
  if (grid == nullptr || rd<int32_t>(grid, 0x7C) != 0) {
    n.grid = nullptr;
    return false;
  }
  GridNav t;
  t.grid = grid;
  t.w = rd<int16_t>(grid, 0x78);
  t.h = rd<int16_t>(grid, 0x7A);
  t.x0 = rd<float>(grid, 0x68);
  t.z0 = rd<float>(grid, 0x6C);
  t.cw = rd<float>(grid, 0x70);
  t.ch = rd<float>(grid, 0x74);
  const uint8_t* cells = rd<const uint8_t*>(grid, 0x4C);
  const int count = rd<int32_t>(grid, 0x48);
  if (cells == nullptr || t.w <= 0 || t.h <= 0 || t.w * t.h > count || t.w * t.h > 1 << 20 || t.cw <= 0.f || t.ch <= 0.f) {
    n.grid = nullptr;
    return false;
  }
  int cx, cz;
  nav_cell(t, tx, tz, &cx, &cz);
  cx = cx < 0 ? 0 : (cx >= t.w ? t.w - 1 : cx);
  cz = cz < 0 ? 0 : (cz >= t.h ? t.h - 1 : cz);
  if (n.grid == grid && n.tcx == cx && n.tcz == cz && frame - n.frame < 600 && !n.dist.empty()) {
    return true;
  }
  t.tcx = cx;
  t.tcz = cz;
  t.frame = frame;
  t.dist.assign(static_cast<size_t>(t.w) * t.h, -1);
  // a stair rises about half a cell per cell; much more than a cell is a ledge or a balcony edge
  const float step = (t.cw > t.ch ? t.cw : t.ch) * 1.5f + 2.f;
  auto ok = [&](int i) { const uint32_t f = rd<uint32_t>(cells + i * 0x10, 4); return (f & 3u) == 1u; };
  std::deque<int> q;
  // seeds: the target's cell and its neighbours (the cell under a unit or an object need not be walkable)
  for (int dz = -2; dz <= 2; ++dz) {
    for (int dx = -2; dx <= 2; ++dx) {
      const int x = cx + dx, z = cz + dz;
      if (x < 0 || z < 0 || x >= t.w || z >= t.h) continue;
      const int i = x + z * t.w;
      if ((dx == 0 && dz == 0) || ok(i)) {
        t.dist[i] = (dx || dz) ? 1 : 0;
        q.push_back(i);
      }
    }
  }
  while (!q.empty()) {
    const int i = q.front();
    q.pop_front();
    const int x = i % t.w, z = i / t.w;
    const float y = rd<float>(cells + i * 0x10, 8);
    static const int ox[4] = {1, -1, 0, 0}, oz[4] = {0, 0, 1, -1};
    for (int k = 0; k < 4; ++k) {
      const int nx = x + ox[k], nz = z + oz[k];
      if (nx < 0 || nz < 0 || nx >= t.w || nz >= t.h) continue;
      const int j = nx + nz * t.w;
      if (t.dist[j] >= 0 || !ok(j)) continue;
      if (std::fabs(rd<float>(cells + j * 0x10, 8) - y) > step) continue;
      t.dist[j] = t.dist[i] + 1;
      q.push_back(j);
    }
  }
  if (std::getenv("SWV_AUTO_GRID")) {  // DEV: the grid as text (# not walkable, digits = floor height / 10, * target)
    std::fprintf(stderr, "[auto] grid field %d: %dx%d cells of %.1fx%.1f from %.0f,%.0f, target cell %d,%d\n", rd<int32_t>(unit, 0x454),
                 t.w, t.h, t.cw, t.ch, t.x0, t.z0, cx, cz);
    std::unordered_map<uint32_t, int> hist;
    for (int i = 0; i < t.w * t.h; ++i) ++hist[rd<uint32_t>(cells + i * 0x10, 4)];
    for (auto& kv : hist) std::fprintf(stderr, "[auto] grid flags %08x: %d cells\n", kv.first, kv.second);
    for (int z = 0; z < t.h; ++z) {
      std::string line;
      for (int x = 0; x < t.w; ++x) {
        const int i = x + z * t.w;
        const int hgt = static_cast<int>(rd<float>(cells + i * 0x10, 8) / 10.f);
        line += (x == cx && z == cz) ? '*' : !ok(i) ? '#' : t.dist[i] < 0 ? '?' : static_cast<char>(hgt < 0 ? '-' : hgt > 9 ? '+' : '0' + hgt);
      }
      std::fprintf(stderr, "[auto] grid %s\n", line.c_str());
    }
  }
  n = std::move(t);
  return true;
}

// direction to walk from (x, z): towards the cell a few steps down the distance gradient; false: no path
bool nav_dir(float x, float z, float* dx, float* dz) {
  const GridNav& n = g_nav;
  int cx, cz;
  if (n.grid == nullptr || !nav_cell(n, x, z, &cx, &cz)) {
    return false;
  }
  int i = cx + cz * n.w;
  if (n.dist[i] < 0) {  // standing on a cell the search did not reach (a cell edge, an object): try around it
    int bi = -1;
    for (int oz = -1; oz <= 1; ++oz) {
      for (int ox = -1; ox <= 1; ++ox) {
        const int nx = cx + ox, nz = cz + oz;
        if (nx < 0 || nz < 0 || nx >= n.w || nz >= n.h) continue;
        const int j = nx + nz * n.w;
        if (n.dist[j] >= 0 && (bi < 0 || n.dist[j] < n.dist[bi])) bi = j;
      }
    }
    if (bi < 0) {
      return false;
    }
    i = bi;
  }
  for (int stepn = 0; stepn < 3 && n.dist[i] > 0; ++stepn) {
    const int x1 = i % n.w, z1 = i / n.w;
    int bi = -1;
    for (int oz = -1; oz <= 1; ++oz) {
      for (int ox = -1; ox <= 1; ++ox) {
        const int nx = x1 + ox, nz = z1 + oz;
        if ((!ox && !oz) || nx < 0 || nz < 0 || nx >= n.w || nz >= n.h) continue;
        const int j = nx + nz * n.w;
        if (n.dist[j] < 0 || n.dist[j] >= n.dist[i]) continue;
        // a diagonal step only where both straight neighbours are open (no corner cutting)
        if (ox && oz && (n.dist[x1 + ox + z1 * n.w] < 0 || n.dist[x1 + nz * n.w] < 0)) continue;
        if (bi < 0 || n.dist[j] < n.dist[bi]) bi = j;
      }
    }
    if (bi < 0) break;
    i = bi;
  }
  const float wx = n.x0 + (i % n.w + 0.5f) * n.cw, wz = n.z0 + (i / n.w + 0.5f) * n.ch;
  const float ddx = wx - x, ddz = wz - z, d = std::sqrt(ddx * ddx + ddz * ddz);
  if (d < 0.5f) {
    return false;
  }
  *dx = ddx / d;
  *dz = ddz / d;
  return true;
}

struct ExitMap {
  int field = -1, seq = -1;
  std::vector<float> xs, zs;
  std::vector<int> attr;
};
ExitMap g_exits;

// the exit cells of the unit's field (sampled once per field on a 6-unit grid)
const ExitMap& slg_exits(const void* unit, int seq) {
  const int field = rd<int32_t>(unit, 0x454);
  ExitMap& m = g_exits;
  if (m.field == field && m.seq == seq) {
    return m;
  }
  m.field = field;
  m.seq = seq;
  m.xs.clear();
  m.zs.clear();
  m.attr.clear();
  const void* tbl = gSlgWork ? rd<const void*>(gSlgWork, 0x50) : nullptr;
  const unsigned count = tbl ? rd<uint32_t>(tbl, 0x44) : 0;
  const uint8_t* ent = tbl ? rd<const uint8_t*>(tbl, 0x48) : nullptr;
  std::vector<int> ids;
  for (unsigned i = 0; ent != nullptr && i < count && i < 64; ++i) {
    std::fprintf(stderr, "[auto] area exit %u: field %d attr %u pos %.0f,%.0f,%.0f\n", i, rd<int32_t>(ent + i * 0x9C, 0x80),
                 rd<uint32_t>(ent + i * 0x9C, 0x84), rd<float>(ent + i * 0x9C, 0), rd<float>(ent + i * 0x9C, 4), rd<float>(ent + i * 0x9C, 8));
    if (rd<int32_t>(ent + i * 0x9C, 0x80) == field) {
      ids.push_back(static_cast<int>(rd<uint32_t>(ent + i * 0x9C, 0x84)));
    }
  }
  if (!ids.empty()) {
    // the area to sample: the field's grid (battle 2009's hub is 900 x 1500 units, its exit to area 3 lies at
    // z = -630; a fixed +-402 square missed it), else a +-1000 square
    float x0 = -1002.f, x1 = 1002.f, z0 = -1002.f, z1 = 1002.f;
    const void* grid = gSlgMain ? reinterpret_cast<const void*>(static_cast<intptr_t>(
                                      SlgMapSys_GetFieldGrid(rd<void*>(gSlgMain, 0x80), field)))
                                : nullptr;
    if (grid != nullptr && rd<int16_t>(grid, 0x78) > 0 && rd<int16_t>(grid, 0x7A) > 0 && rd<float>(grid, 0x70) > 0.f &&
        rd<float>(grid, 0x74) > 0.f) {
      x0 = rd<float>(grid, 0x68);
      z0 = rd<float>(grid, 0x6C);
      x1 = x0 + rd<float>(grid, 0x70) * rd<int16_t>(grid, 0x78);
      z1 = z0 + rd<float>(grid, 0x74) * rd<int16_t>(grid, 0x7A);
      x0 = x0 < -3000.f ? -3000.f : x0;
      z0 = z0 < -3000.f ? -3000.f : z0;
      x1 = x1 > 3000.f ? 3000.f : x1;
      z1 = z1 > 3000.f ? 3000.f : z1;
    }
    // 6 units apart, wider on a very large field (at most about 120000 rays)
    float step = std::sqrt((x1 - x0) * (z1 - z0) / 120000.f);
    step = step < 6.f ? 6.f : step;
    std::fprintf(stderr, "[auto] field %d: sampling exits over x %.0f..%.0f, z %.0f..%.0f, step %.1f\n", field, x0, x1, z0, z1, step);
    for (float z = z0 + step * 0.5f; z <= z1; z += step) {
      for (float x = x0 + step * 0.5f; x <= x1; x += step) {
        const int a = slg_floor_attr(unit, x, z);
        for (int id : ids) {
          if (a == id) {
            m.xs.push_back(x);
            m.zs.push_back(z);
            m.attr.push_back(a);
          }
        }
      }
    }
  }
  std::fprintf(stderr, "[auto] field %d: %zu exit attributes, %zu exit cells\n", field, ids.size(), m.xs.size());
  return m;
}

}  // namespace

struct SwvAutoInput {
  unsigned buttons;
  int stick;
  float sx, sy;
};

namespace {
// ---- AMV free movement (episode 2 on) --------------------------------------------------------------------
// AmvConductor (MrsGetUnit(0x1014)): +0x98 AmvMap *, +0xA0 AmvPuppet *[3], +0x500 state (0x11 = free movement),
// +0x514 code of the place the host stands in (place * 10; 9000 + 10 * i next to event puppet i; 0 none).
// AmvPuppet: +0xE0 position (x, y, z, 1). AmvMap: +0x1B4 area id.
// A (trigger) in a place runs its event module (AmvConductor_RunModule); events advance the clock, and when the
// clock passes the episode's limit the story goes on. Places ending in 00 / 50 have no event (plain ground / area
// exits). The walker samples the floor attributes around the host (AmvMap_GetCollisionNo, a vertical ray into
// the collision model) on a grid, flood-fills the walkable cells, and walks the shortest grid path to the nearest
// place it has not tried yet; then to an event puppet; then to an exit.
struct AmvCell {
  int code;
  float y;
  int dist;
  int parent;  // key of the previous cell on the path from the host
};
struct AmvWalk {
  void* map = nullptr;
  int area = -1;
  std::unordered_map<int, AmvCell> cells;
  std::deque<int> scanQueue;
  bool scanned = false;
  float ox = 0.f, oz = 0.f;  // grid origin
  int target = -1;           // place id walked to
  std::vector<int> path;     // cell keys, host -> target
  unsigned pathAge = 0;
  unsigned aWait = 0;        // frames since A was first pressed at the target
  float lastX = 0.f, lastZ = 0.f;
  unsigned still = 0;
  unsigned frames = 0;
  unsigned wander = 0;
  float wanderX = 0.f, wanderZ = 1.f;
  float sign = 1.f;          // +1: stick up moves along the camera's forward vector
  bool fresh = false;        // just arrived from another area: the place stood in is the way back
  unsigned freshFrames = 0;
} amv;
// What has been done in this stretch of free movement; survives the map being rebuilt after every event.
struct AmvSession {
  int seq = -1;
  std::unordered_map<int, std::vector<int>> tried;  // area -> place ids entered or given up
  std::vector<int> areas;                           // areas scanned
  int pendingPlace = -1, pendingArea = -1;          // A was pressed there: tried once its event starts
  unsigned worldFrames = 0;
  int lastArea = -1;
} amvs;
constexpr float kAmvStep = 6.f;
inline int amv_key(int ix, int iz) { return (ix + 512) * 1024 + (iz + 512); }
inline int amv_ix(int k) { return k / 1024 - 512; }
inline int amv_iz(int k) { return k % 1024 - 512; }

void amv_bfs(int from) {  // distances and parents over the known walkable cells
  for (auto& [k, c] : amv.cells) {
    c.dist = -1;
    c.parent = -1;
  }
  auto it = amv.cells.find(from);
  if (it == amv.cells.end()) {
    return;
  }
  std::deque<int> q{from};
  it->second.dist = 0;
  while (!q.empty()) {
    const int k = q.front();
    q.pop_front();
    const AmvCell& c = amv.cells[k];
    static const int d[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    for (const auto& o : d) {
      const int nk = amv_key(amv_ix(k) + o[0], amv_iz(k) + o[1]);
      auto n = amv.cells.find(nk);
      if (n == amv.cells.end() || n->second.code < 0 || n->second.dist >= 0) {
        continue;
      }
      if (o[0] != 0 && o[1] != 0) {  // no corner cutting
        auto a = amv.cells.find(amv_key(amv_ix(k) + o[0], amv_iz(k)));
        auto b = amv.cells.find(amv_key(amv_ix(k), amv_iz(k) + o[1]));
        if (a == amv.cells.end() || a->second.code < 0 || b == amv.cells.end() || b->second.code < 0) {
          continue;
        }
      }
      n->second.dist = c.dist + 1;
      n->second.parent = k;
      q.push_back(nk);
    }
  }
}

// returns true when the walker owns the input this frame
bool amv_step(unsigned frame, SwvAutoInput& in) {
  void* c = reinterpret_cast<void*>(static_cast<intptr_t>(MrsGetUnit(0x1014)));
  if (gGnkSequenceId != amvs.seq) {
    amvs = AmvSession{};
    amvs.seq = gGnkSequenceId;
  }
  if (c == nullptr) {
    return false;
  }
  const int state = rd<int32_t>(c, 0x500);
  if (amvs.pendingPlace >= 0 && state != 0x11 && state != 0xF) {  // the event of the place started
    amvs.tried[amvs.pendingArea].push_back(amvs.pendingPlace);
    amvs.pendingPlace = -1;
  }
  // The area map ("NEW YORK": AmvWorld at conductor +0x94; +0xA0 state 4 = open, +0xAC flag 6 = input on, +0xA4
  // cursor 0..4, +0xB4 mask of the areas offered; cursor k stands for area kWorldArea[k]): Up / Down to an area
  // that has not been walked yet, A.
  if (void* world = rd<void*>(c, 0x94); world != nullptr && rd<int32_t>(c, 0x468) == 6) {
    static const int kWorldArea[5] = {2, 1, 4, 0, 3};
    if (rd<int32_t>(world, 0xA0) != 4 || !(rd<int32_t>(world, 0xAC) & 0x40)) {
      amvs.worldFrames = 0;
      return true;
    }
    const int cur = rd<int32_t>(world, 0xA4), mask = rd<int32_t>(world, 0xB4);
    auto visited = [](int a) {
      for (int v : amvs.areas) {
        if (v == a) return true;
      }
      return false;
    };
    int want = -1;
    for (int k = 0; k < 5 && want < 0; ++k) {
      if ((mask & (1 << kWorldArea[k])) && !visited(kWorldArea[k])) {
        want = k;
      }
    }
    if (want < 0) {  // every area walked: start over (events can be repeated; each costs clock time)
      std::fprintf(stderr, "[auto] f%u amv: all areas walked, starting over\n", frame);
      amvs.areas.clear();
      amvs.tried.clear();
      return true;
    }
    if (++amvs.worldFrames % 20 == 10) {
      g.pulse = 0;
      g.cooldown = 0;
      if (cur == want) {
        std::fprintf(stderr, "[auto] f%u amv: area map: choosing area %d (cursor %d, mask %x)\n", frame, kWorldArea[want], cur, mask);
        press(kA, 4, 10);
      } else {
        press(kDown, 4, 10);
      }
    }
    return true;
  }
  amvs.worldFrames = 0;
  if (state != 0x11 || !AmvConductor_IsControllable(c)) {
    amv.aWait = 0;
    return false;
  }
  void* map = rd<void*>(c, 0x98);
  void* host = reinterpret_cast<void*>(static_cast<intptr_t>(AmvConductor_GetHostPuppet(c)));
  if (map == nullptr || host == nullptr) {
    return false;
  }
  const float px = rd<float>(host, 0xE0), py = rd<float>(host, 0xE4), pz = rd<float>(host, 0xE8);
  const int area = rd<int32_t>(map, 0x1B4);
  if (map != amv.map || area != amv.area) {  // a new map: scan again
    amv = AmvWalk{};
    amv.map = map;
    amv.area = area;
    amv.ox = px;
    amv.oz = pz;
    amv.cells[amv_key(0, 0)] = AmvCell{0, py, -1, -1};
    amv.scanQueue.push_back(amv_key(0, 0));
    std::fprintf(stderr, "[auto] f%u amv: free movement in area %d at %.0f,%.0f,%.0f, scanning\n", frame, area, px, py, pz);
    amv.fresh = amvs.lastArea >= 0 && amvs.lastArea != area;
    amvs.lastArea = area;
  }
  ++amv.frames;
  // flood-fill scan, a slice per frame
  for (int n = 0; n < 1500 && !amv.scanQueue.empty(); ++n) {
    const int k = amv.scanQueue.front();
    amv.scanQueue.pop_front();
    const float y = amv.cells[k].y;
    static const int d[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (const auto& o : d) {
      const int ix = amv_ix(k) + o[0], iz = amv_iz(k) + o[1];
      if (ix < -500 || ix > 500 || iz < -500 || iz > 500) {
        continue;
      }
      const int nk = amv_key(ix, iz);
      if (amv.cells.count(nk)) {
        continue;
      }
      float pos[4] = {amv.ox + ix * kAmvStep, y, amv.oz + iz * kAmvStep, 1.f};
      const int code = AmvMap_GetCollisionNo(map, pos);
      amv.cells[nk] = AmvCell{code, code < 0 ? y : pos[1], -1, -1};
      if (code >= 0 && amv.cells.size() < 60000) {
        amv.scanQueue.push_back(nk);
      }
    }
  }
  if (!amv.scanQueue.empty()) {
    return true;  // stand still while scanning
  }
  if (!amv.scanned) {
    amv.scanned = true;
    amvs.areas.push_back(area);
    std::unordered_map<int, int> count;
    int walk = 0;
    for (const auto& [k, cell] : amv.cells) {
      if (cell.code >= 0) {
        ++walk;
        ++count[cell.code];
      }
    }
    std::fprintf(stderr, "[auto] f%u amv: area %d: %d walkable cells; floor codes:", frame, area, walk);
    for (const auto& [code, n] : count) {
      std::fprintf(stderr, " %d(x%d%s)", code, n, code >= 1000 && AmvConductor_TestPlaceFlag(c, code / 10) ? "" : code ? ",off" : "");
    }
    std::fprintf(stderr, "\n");
  }
  const int here = amv_key(static_cast<int>(std::lround((px - amv.ox) / kAmvStep)), static_cast<int>(std::lround((pz - amv.oz) / kAmvStep)));
  const int code = rd<int32_t>(c, 0x514);
  const int place = code / 10;
  if (amv.frames % 300 == 0) {
    void* ctron = reinterpret_cast<void*>(static_cast<intptr_t>(MrsGetUnit(0x1013)));
    std::fprintf(stderr, "[auto] f%u amv: area %d pos %.0f,%.0f,%.0f place code %d target %d path %zu time %d\n", frame, area, px, py, pz,
                 code, amv.target, amv.path.size(), ctron ? AmvCTron_GetTime(ctron) : -1);
  }
  std::vector<int>& tried = amvs.tried[area];
  // Arrived from another area through a door (episode 3: place 605 of the theatre leads to place 505 outside): the
  // place the host stands in leads straight back, so it is not a target now.
  if (amv.fresh) {  // (the place code is 0 until the host has taken its first steps in a new map)
    if (place != 0 && place % 100 != 0) {
      std::fprintf(stderr, "[auto] f%u amv: arrived in place %d (the way back): skipping it\n", frame, place);
      tried.push_back(place);
      amv.fresh = false;
    } else if (place != 0 || ++amv.freshFrames > 400) {
      amv.fresh = false;  // (the code only appears once the host has moved: no waiting here)
    }
  }
  auto was_tried = [&tried](int pl) {
    for (int t : tried) {
      if (t == pl) return true;
    }
    return false;
  };
  // places: x01..x49 and x51..x89 have events; x90.. open the area map; x50 are passages; x00 is plain ground
  auto is_exit = [](int pl) { return pl % 100 == 50 || pl % 100 >= 90; };
  // standing in the place walked to (or in any untried event place): A
  if (place != 0 && place % 100 != 0 && !was_tried(place) && (place == amv.target || !is_exit(place))) {
    if (amv.aWait == 0) {
      std::fprintf(stderr, "[auto] f%u amv: at place %d (code %d): A\n", frame, place, code);
    }
    if (++amv.aWait > 240) {  // nothing happens here
      tried.push_back(place);
      amv.aWait = 0;
      amv.target = -1;
      amvs.pendingPlace = -1;
    } else if (amv.aWait % 30 == 5) {
      g.pulse = 0;
      g.cooldown = 0;
      press(kA, 4, 10);
      if (!is_exit(place)) {
        amvs.pendingPlace = place;
        amvs.pendingArea = area;
      }
    }
    amv.path.clear();
    return true;
  }
  amv.aWait = 0;
  // choose a target and a path
  if (amv.path.empty() || ++amv.pathAge > 240) {
    amv.pathAge = 0;
    amv.path.clear();
    amv_bfs(here);
    int best = -1, bestDist = 1 << 30, bestPlace = -1;
    for (int pass = 0; pass < 2 && best < 0; ++pass) {  // pass 0: event places; pass 1: exits
      for (const auto& [k, cell] : amv.cells) {
        const int pl = cell.code / 10;
        if (cell.code < 10 || cell.dist < 0 || pl % 100 == 0 || was_tried(pl) || !AmvConductor_TestPlaceFlag(c, pl)) {
          continue;
        }
        if (is_exit(pl) != (pass == 1)) {
          continue;
        }
        // a cell well inside the place (all eight neighbours belong to it): the host's exact position decides
        // the place, and an edge cell's centre can be reached without standing in it
        int inside = 0;
        for (int ox = -1; ox <= 1; ++ox) {
          for (int oz = -1; oz <= 1; ++oz) {
            const auto n = amv.cells.find(amv_key(amv_ix(k) + ox, amv_iz(k) + oz));
            inside += n != amv.cells.end() && n->second.code / 10 == pl;
          }
        }
        const int d = cell.dist + (9 - inside) * 6;
        if (d < bestDist) {
          bestDist = d;
          best = k;
          bestPlace = pl;
        }
      }
    }
    if (best >= 0) {
      if (bestPlace != amv.target) {
        std::fprintf(stderr, "[auto] f%u amv: walking to place %d (%d cells away)\n", frame, bestPlace, bestDist);
        // SWV_AUTO_AMV_SHOTS=N[:EVERY]: screenshots of the next N frames of each walk (animation checks)
        static const char* e = std::getenv("SWV_AUTO_AMV_SHOTS");
        if (e != nullptr) {
          const char* c2 = std::strchr(e, ':');
          swv_dev_shot_burst(static_cast<unsigned>(std::atoi(e)), c2 ? static_cast<unsigned>(std::atoi(c2 + 1)) : 2);
        }
      }
      amv.target = bestPlace;
      for (int k = best; k >= 0 && k != here; k = amv.cells[k].parent) {
        amv.path.push_back(k);
      }
      // path is target -> host; keep it that way and walk from the back
    } else {
      bool any = false;
      for (const auto& [ar, v] : amvs.tried) {
        any = any || !v.empty();
      }
      if (any) {  // everything tried in this area: start over (as the area map does)
        std::fprintf(stderr, "[auto] f%u amv: no untried place reachable: starting over\n", frame);
        amvs.tried.clear();
        amvs.areas.clear();
        return true;
      }
      if (amv.target != -2) {
        std::fprintf(stderr, "[auto] f%u amv: no untried place reachable: wandering\n", frame);
      }
      amv.target = -2;
    }
  }
  float dx = 0.f, dz = 0.f;
  if (!amv.path.empty()) {
    // drop the waypoints already reached, aim a few cells ahead
    while (!amv.path.empty()) {
      const int k = amv.path.back();
      const float wx = amv.ox + amv_ix(k) * kAmvStep, wz = amv.oz + amv_iz(k) * kAmvStep;
      if (std::fabs(wx - px) + std::fabs(wz - pz) < kAmvStep * 1.2f) {
        amv.path.pop_back();
      } else {
        break;
      }
    }
    if (!amv.path.empty()) {
      const int k = amv.path[amv.path.size() >= 3 ? amv.path.size() - 3 : 0];
      dx = amv.ox + amv_ix(k) * kAmvStep - px;
      dz = amv.oz + amv_iz(k) * kAmvStep - pz;
    }
  } else if (amv.target == -2) {
    if (amv.wander == 0) {
      amv.wander = 180;
      const float a = static_cast<float>(std::rand() % 628) / 100.f;
      amv.wanderX = std::cos(a);
      amv.wanderZ = std::sin(a);
    }
    --amv.wander;
    dx = amv.wanderX;
    dz = amv.wanderZ;
  }
  const float len = std::sqrt(dx * dx + dz * dz);
  if (len <= 0.01f && amv.target >= 0 && ++amv.still > 300) {  // at the end of the path and not in the place
    std::fprintf(stderr, "[auto] f%u amv: place %d is not where its cells are (at %.0f,%.0f, code %d): giving it up\n", frame,
                 amv.target, px, pz, code);
    tried.push_back(amv.target);
    amv.target = -1;
    amv.still = 0;
  }
  if (len > 0.01f) {
    float right[4] = {1, 0, 0, 0}, fwd[4] = {0, 0, 1, 0};
    AmvPuppet_GetCameraDir(host, right, fwd);
    dx /= len;
    dz /= len;
    in.stick = 1;
    in.sx = amv.sign * (dx * right[0] + dz * right[2]);
    in.sy = amv.sign * (dx * fwd[0] + dz * fwd[2]);
    // stuck (another puppet, a corner the grid misses): new path, and after a while give the target up
    const float moved = std::fabs(px - amv.lastX) + std::fabs(pz - amv.lastZ);
    if (moved < 0.02f) {
      if (++amv.still % 90 == 0) {
        amv.path.clear();
        amv.wander = 0;
        if (amv.still >= 360 && amv.target >= 0) {
          std::fprintf(stderr, "[auto] f%u amv: cannot reach place %d from %.0f,%.0f: giving it up\n", frame, amv.target, px, pz);
          tried.push_back(amv.target);
          amv.target = -1;
          amv.still = 0;
        }
      }
      if (amv.still % 90 >= 60) {  // sidestep
        const float t = in.sx;
        in.sx = -in.sy;
        in.sy = t;
      }
    } else {
      amv.still = 0;
    }
  }
  amv.lastX = px;
  amv.lastZ = pz;
  return true;
}

// ---- the intermission menu between two parts of an episode (game sequence 100, SysEyecatch: Save / Condition /
// Friendship / Option / Go to Title / Resume). SysEyecatch: +0x10 vtable, +0x34 state (pointer to member: the
// function is its third word, +0x3C), +0x4C sub-state, +0x68 cursor 0..5. The object is found by its vtable in
// the game's heaps (MEM1 / MEM2 at their Wii addresses; a deleted task's vtable is reset by its destructor).
// Up / Down to "Resume" (5), A.
void* find_eyecatch() {
  static void* cached = nullptr;
  auto ok = [](void* p) { return rd<void*>(p, 0x10) == static_cast<void*>(SysEyecatch_vtbl); };
  if (cached != nullptr && ok(cached)) {
    return cached;
  }
  cached = nullptr;
  static const struct { uintptr_t base, size; } kHeaps[2] = {{0x80000000u, 0x01800000u}, {0x90000000u, 0x04000000u}};
  for (const auto& h : kHeaps) {
    for (uintptr_t a = h.base; a + 0x70 < h.base + h.size; a += 4) {
      if (*reinterpret_cast<void**>(a + 0x10) == static_cast<void*>(SysEyecatch_vtbl)) {
        cached = reinterpret_cast<void*>(a);
        return cached;
      }
    }
  }
  return nullptr;
}
void* g_eyecatchSavedFor = nullptr;  // SWV_AUTO_SAVE: the menu the save was made for (reset outside sequence 100:
                                     // the next intermission's menu can be allocated at the same address)
bool eyecatch_step(unsigned frame) {
  static unsigned next = 0;
  if (frame < next) {
    return true;
  }
  next = frame + 30;
  void* e = find_eyecatch();
  if (e == nullptr) {
    return true;
  }
  // Its message window (SysCaution at +0x78; +0x3C state function, +0x4C sub-state 6 = waiting for a choice,
  // +0x68 the item list: +0x1C cursor, +0x34 count) asks "Play data has not yet been saved. Continue with the
  // game anyway?" after Resume, cursor on No: Up to the first item (Yes), A.
  if (void* cau = rd<void*>(e, 0x78); cau != nullptr && rd<void*>(cau, 0x3C) == reinterpret_cast<void*>(&SysCaution_StateCmdPrint) &&
                                      rd<int32_t>(cau, 0x4C) == 6 && rd<void*>(cau, 0x68) != nullptr) {
    const void* list = rd<void*>(cau, 0x68);
    g.pulse = 0;
    g.cooldown = 0;
    if (rd<int32_t>(list, 0x1C) > 0) {
      press(kUp, 4, 10);
    } else {
      std::fprintf(stderr, "[auto] f%u intermission menu: confirming (item 0 of %d)\n", frame, rd<int32_t>(list, 0x34));
      press(kA, 4, 10);
      next = frame + 90;
    }
    return true;
  }
  // SWV_AUTO_SAVE=1: save at every intermission before resuming: Save (item 0), then A through the slot list and
  // its windows (the slot under the cursor; "overwrite?" is answered by the block above) for 20 s of frames, then
  // B until the menu is back.
  static const bool wantSave = std::getenv("SWV_AUTO_SAVE") != nullptr;
  void*& savedFor = g_eyecatchSavedFor;
  static unsigned saveFrom = 0;      // frame the Save item was chosen at (0: not yet)
  static bool saveOpened = false;    // the save screen has been seen since then
  static int saveTries = 0;          // Save chosen without the save screen opening (the game disables Save at the
                                     // first intermission after Load Game; an early press can also be lost)
  const bool inMenu = rd<void*>(e, 0x3C) == reinterpret_cast<void*>(&SysEyecatch_State2) && rd<int32_t>(e, 0x4C) == 0;
  if (wantSave && saveFrom != 0 && savedFor == nullptr) {
    if (inMenu && frame - saveFrom > 300) {
      if (saveOpened || ++saveTries >= 4) {
        std::fprintf(stderr, "[auto] f%u intermission menu: %s\n", frame, saveOpened ? "back from Save" : "Save not available");
        savedFor = e;
        saveTries = 0;
      }
      saveFrom = 0;
      saveOpened = false;
    } else if (inMenu) {
      return true;  // Save chosen: waiting for the save screen
    } else {
      saveOpened = true;
      g.pulse = 0;
      g.cooldown = 0;
      press(frame - saveFrom < 1200 ? kA : kB, 4, 10);
      next = frame + 60;
      return true;
    }
  }
  if (!inMenu) {
    return true;  // loading, or in one of the sub-screens
  }
  const int cur = rd<int32_t>(e, 0x68);
  g.pulse = 0;
  g.cooldown = 0;
  if (wantSave && savedFor != e) {
    savedFor = nullptr;
    if (cur == 0) {
      std::fprintf(stderr, "[auto] f%u intermission menu: Save\n", frame);
      press(kA, 4, 10);
      saveFrom = frame;
      next = frame + 120;
    } else {
      press(kUp, 4, 10);
    }
    return true;
  }
  if (cur == 5) {
    std::fprintf(stderr, "[auto] f%u intermission menu: Resume\n", frame);
    press(kA, 4, 10);
    next = frame + 120;
  } else {
    press(cur == 0 ? kUp : kDown, 4, 10);
  }
  return true;
}

// ---- the main menu (game sequence 1, SysMainMenu, decomp text_800DCE94.cpp): New Game 0 / Load Game 1 /
// Continue 2 / Option 3 / The Free & Easy Day 4. +0x10 vtable, +0x3C state function, +0x4C sub-state (6 of
// SysMainMenu_State3 = reading input), +0x60 item list (+0x1C cursor index). SWV_AUTO_TITLE=N makes --autostart
// choose item N instead of pressing A on whatever the cursor is on.
void* find_main_menu() {
  static void* cached = nullptr;
  auto ok = [](void* p) { return rd<void*>(p, 0x10) == static_cast<void*>(SysMainMenu_vtbl); };
  if (cached != nullptr && ok(cached)) {
    return cached;
  }
  cached = nullptr;
  static const struct { uintptr_t base, size; } kHeaps[2] = {{0x80000000u, 0x01800000u}, {0x90000000u, 0x04000000u}};
  for (const auto& h : kHeaps) {
    for (uintptr_t a = h.base; a + 0x70 < h.base + h.size; a += 4) {
      if (*reinterpret_cast<void**>(a + 0x10) == static_cast<void*>(SysMainMenu_vtbl)) {
        cached = reinterpret_cast<void*>(a);
        return cached;
      }
    }
  }
  return nullptr;
}

// ---- ADV input units (decomp text_80200D74.cpp unit table) -------------------------------------------------
// MrsUnit: +0x04 flags (0x80000000 a command runs), +0x58 step of the command, +0x64 message (first word = command
// id, unit << 16 | 0x1000 for the interactive one), +0x80 result.
//  select 0x1007 (untimed choice) / nlips 0x1004 (timed choice): Up / Down, A. Waiting in step 11; rows / cursor /
//    text refs at +0x9C / +0xB8 / +0xA0 + 8 * row (select) and +0xB8 / +0xD4 / +0xBC + 8 * row (nlips).
//  alips 0x1005 (analog gauge): Up / Down held, A; step 11, level 1..5 at +0x1DC.
//  slips 0x100C (stick gestures: Nunchuk stick + D-pad as the second stick): step 13; not driven, it times out.
//  click 0x100A (point and click, command "cursor"): pointer + A; step 1, cursor +0x98/+0x9C, area under it +0xA8,
//    its value +0xAC (0: not clickable), lockout +0xC0, area table +0xE8 count, +0xEC {s16 id, s16 value, s32 n}.
// The same choice comes up again when a scene loops (a shop menu, a room to search), so what is picked rotates
// with the number of times that choice has been seen: nlips: time out, row 0, row 1, ...; select: row 0, 1, ...
bool unit_waiting(const void* u, uint32_t cmd, int st) {
  if (u == nullptr || !(rd<uint32_t>(u, 4) & 0x80000000u) || rd<int32_t>(u, 0x58) != st) {
    return false;
  }
  // the running command's name (refcounted string at +0x7C, characters at +0xC): "lips", or "cursor" for click
  const char* name = rd<const char*>(u, 0x7C);
  const uintptr_t a = reinterpret_cast<uintptr_t>(name);
  if (a < 0x80000000u || a >= 0x94000000u) {
    return false;
  }
  return std::strcmp(name + 0xC, (cmd >> 16) == 0x100A ? "cursor" : "lips") == 0;
}
struct AdvAuto {
  std::unordered_map<uint32_t, unsigned> seen;  // choice signature -> times answered
  uint32_t curSig = 0;
  int want = -2;          // row to confirm (-1: let it time out)
  unsigned frames = 0;
  std::unordered_map<int, unsigned> clicked;  // click: area id -> clicks made
  int clickArea = -1;
  float clickX = 0.f, clickY = 0.f;
  unsigned clickFrames = 0;
  bool ptrOn = false;
} adv;
uint32_t text_sig(const void* u, unsigned off, int rows) {
  uint32_t h = 2166136261u + static_cast<uint32_t>(rows);
  for (int r = 0; r < rows && r < 3; ++r) {
    const char* t = rd<const char*>(u, off + 8 * r);
    const uintptr_t a = reinterpret_cast<uintptr_t>(t);
    if (a < 0x80000000u || a >= 0x94000000u) {
      continue;
    }
    for (int i = 0; i < 64 && t[0xC + i]; ++i) {
      h = (h ^ static_cast<uint8_t>(t[0xC + i])) * 16777619u;
    }
  }
  return h;
}
bool adv_choice(unsigned frame, const void* u, const char* name, unsigned offRows, unsigned offCur, unsigned offText, bool timed) {
  const int rows = rd<int32_t>(u, offRows), cur = rd<int32_t>(u, offCur);
  const uint32_t sig = text_sig(u, offText, rows);
  if (adv.want == -2 || sig != adv.curSig) {
    adv.curSig = sig;
    // SWV_AUTO_CHOICE=N: the rotation starts at N (a first-seen untimed choice takes row N, a timed one N - 1)
    static const unsigned base = std::getenv("SWV_AUTO_CHOICE") ? std::atoi(std::getenv("SWV_AUTO_CHOICE")) : 0;
    const unsigned n = adv.seen[sig] + base;
    adv.want = timed ? static_cast<int>(n % (rows + 1)) - 1 : static_cast<int>(n % (rows > 0 ? rows : 1));
    adv.frames = 0;
    std::fprintf(stderr, "[auto] f%u %s: %d options, cursor %d, seen %u times: %s %d\n", frame, name, rows, cur, n,
                 adv.want < 0 ? "letting it time out" : "choosing row", adv.want);
  }
  ++adv.frames;
  if (adv.want < 0 && adv.frames < 6000) {
    return true;
  }
  if (adv.frames % 20 == 10) {
    g.pulse = 0;
    g.cooldown = 0;
    const int w = adv.want < 0 ? cur : adv.want;
    press(cur == w ? kA : cur < w ? kDown : kUp, 4, 8);
  }
  return true;
}
void adv_choice_done() {
  if (adv.want != -2) {
    ++adv.seen[adv.curSig];
    adv.want = -2;
  }
}
// ---- stick LIPS helpers (DEV) ---------------------------------------------------------------------------------
// keys held for one dial (0: W A S D, 1: arrows) to point in direction dir (0 right, 1 up-right, 2 up, ... 7
// down-right; -1: none), sent as SDL key events through aurora's keyboard bindings
void slips_keys(int dial, int dir) {
  // SDL scancodes: D 7, W 26, A 4, S 22; Right 79, Up 82, Left 80, Down 81
  static const int kKey[2][4] = {{7, 26, 4, 22}, {79, 82, 80, 81}};  // right, up, left, down
  static unsigned held[2] = {0, 0};
  static const unsigned kMask[8] = {1, 3, 2, 6, 4, 12, 8, 9};
  const unsigned want = dir < 0 ? 0 : kMask[dir & 7];
  for (int b = 0; b < 4; ++b) {
    const unsigned bit = 1u << b;
    if ((want ^ held[dial]) & bit) {
      swv_dev_key(kKey[dial][b], (want & bit) != 0);
    }
  }
  held[dial] = want;
}
// one line per scored pair: which dials were completed (flag 0x20000000) and what the gauge did
void slips_log(unsigned frame, const void* u) {
  static int lastStep = -1, tok[2] = {0, 0};
  static bool done[2] = {false, false};
  static float gauge = 0.f, gaugeAt13 = 0.f;
  static unsigned turns[2] = {0, 0};
  static uint32_t lastFl[2] = {0, 0};
  if (u == nullptr || !(rd<uint32_t>(u, 4) & 0x80000000u)) {
    lastStep = -1;
    return;
  }
  const int st = rd<int32_t>(u, 0x58);
  const float g = rd<float>(u, 0xB4);
  auto name = [](int t) { return t >= 0 && t < 33 ? rd<const char*>(lbl_803C5368 + t * 0x20, 8) : "?"; };
  if (st == 13) {
    if (lastStep != 13) {
      gaugeAt13 = g;
      done[0] = done[1] = false;
      turns[0] = turns[1] = 0;
    }
    for (int k = 0; k < 2; ++k) {
      const unsigned base = k == 0 ? 0xE4 : 0x150;
      tok[k] = rd<int32_t>(u, base);
      const uint32_t fl = rd<uint32_t>(u, base + 0x40);
      if ((fl & 0x20000000u) && !(fl & 0x00020000u)) {
        if (!done[k] || !(lastFl[k] & 0x20000000u)) {
          ++turns[k];
        }
        if (!done[k]) {
          std::fprintf(stderr, "[auto] f%u slips: %s dial completed '%s' (flags %08x)\n", frame, k == 0 ? "stick" : "d-pad", name(tok[k]), fl);
        }
        done[k] = true;
      }
      lastFl[k] = fl;
    }
    // free turns / wiggles score while the step stays 13
    if (g > gauge + 0.0005f && (turns[0] + turns[1]) % 4 == 1) {
      std::fprintf(stderr, "[auto] f%u slips: gauge %.3f -> %.3f during '%s.%s' (completions: stick %u, d-pad %u)\n", frame, gauge, g,
                   name(tok[0]), name(tok[1]), turns[0], turns[1]);
    }
  } else if (lastStep == 13 && (st == 30 || st == 31)) {
    std::fprintf(stderr, "[auto] f%u slips: pair '%s.%s' scored (stick dial %s, d-pad dial %s), gauge %.3f -> %.3f\n", frame, name(tok[0]),
                 name(tok[1]), tok[0] == 0 ? "none" : done[0] ? "completed" : "NOT completed", tok[1] == 0 ? "none" : done[1] ? "completed" : "NOT completed",
                 gaugeAt13, g);
  } else if (lastStep == 13 && st == 40) {
    std::fprintf(stderr, "[auto] f%u slips: ended during '%s.%s', gauge %.3f\n", frame, name(tok[0]), name(tok[1]), g);
  }
  gauge = g;
  lastStep = st;
}
// SWV_SLIPS_SELFTEST=1 (DEV): runs the game's own gesture recognizer (fn_801DD7E4) over every entry of the gesture
// table with three kinds of input and prints which complete:
//   analog   a full-deflection stick turned smoothly (gamepad left stick, Nunchuk stick)
//   8-way    45-degree steps held 6 frames each (keyboard W A S D or arrows rolled over neighbours; a D-pad)
//   4-way    90-degree steps held 8 frames, 3 frames of nothing in between (one key at a time)
// Holds and arcs must report "done" (0x20000000) and keep it for 30 frames in the end position (the game scores
// a pair when both dials are done in the same frame); wiggles and free turns must report it 3 times.
void slips_selftest() {
  static const char* kKind[3] = {"analog", "8-way", "4-way"};
  std::fprintf(stderr, "[slips-test] token name start arc flags : analog 8-way 4-way (frames until done, - = never)\n");
  int fails = 0;
  for (int t = 1; t < 33; ++t) {
    const unsigned char* e = lbl_803C5368 + t * 0x20;
    const int start = rd<int32_t>(e, 0xC), arc = rd<int32_t>(e, 0x10);
    const uint32_t tfl = rd<uint32_t>(e, 0x1C);
    int res[3];
    for (int kind = 0; kind < 3; ++kind) {
      alignas(8) unsigned char dial[0x80] = {};
      auto put = [&](unsigned off, uint32_t v) { std::memcpy(dial + off, &v, 4); };
      put(0x14, static_cast<uint32_t>(t));  // as fn_801DB44C sets a dial up
      put(0x18, static_cast<uint32_t>(start));
      put(0x1C, static_cast<uint32_t>(start + arc));
      put(0x54, (arc > 0 ? 0x80000000u : 0u) | tfl);
      put(0x58, 1);
      const bool wiggle = (tfl & 0x01000000u) != 0, freeTurn = (tfl & 0x04000000u) != 0;
      const int stepA = kind == 0 ? 0x500 : kind == 1 ? 0x2000 : 0x4000, dwell = kind == 0 ? 1 : kind == 1 ? 6 : 8;
      int sweep = arc < 0 ? -arc : arc;
      if (kind != 0) {
        sweep = (sweep + stepA - 1) / stepA * stepA;  // a digital direction cannot stop between its steps
      } else if (sweep != 0) {
        sweep += 0x800;  // a hand does not stop on the exact end angle: "done" is the end and up to 45 degrees past it
      }
      int prog = 0, firstDone = -1, hits = 0, keep = 0;
      bool was = false, ok = false;
      for (int f = 0; f < 900 && !ok; ++f) {
        int ang;
        bool neutral = false;
        if (wiggle) {
          ang = (f / 8) % 2 ? start : (start + 0x8000);
        } else {
          if (f >= 8 && f % dwell == 0 && (freeTurn || prog < sweep)) {
            prog += stepA;
          }
          neutral = kind == 2 && f >= 8 && f % dwell < 3 && (freeTurn || prog < sweep || f % dwell == 0);
          ang = start + (arc < 0 ? -prog : prog);
        }
        const float a = static_cast<float>(ang & 0xFFFF) * (6.2831853f / 65536.f);
        float x = neutral ? 0.f : std::cos(a), y = neutral ? 0.f : std::sin(a);
        if (kind != 0 && !neutral) {  // digital: each axis is -1, 0 or 1 (the game's own D-pad path uses 0.707 on diagonals)
          x = std::fabs(x) < 0.3f ? 0.f : (x > 0 ? 1.f : -1.f);
          y = std::fabs(y) < 0.3f ? 0.f : (y > 0 ? 1.f : -1.f);
          if (x != 0.f && y != 0.f) {
            x *= 0.707106769f;
            y *= 0.707106769f;
          }
        }
        fn_801DD7E4(nullptr, dial, 0, x, y);
        const bool d = (rd<uint32_t>(dial, 0x54) & 0x20000000u) != 0;
        if (d && !was) {
          ++hits;
          if (firstDone < 0) firstDone = f;
        }
        keep = d ? keep + 1 : 0;
        was = d;
        ok = (wiggle || freeTurn) ? hits >= 3 : keep >= 30;
      }
      res[kind] = ok ? firstDone : -1;
      fails += ok ? 0 : 1;
    }
    char cell[3][16];
    for (int k = 0; k < 3; ++k) {
      if (res[k] < 0) std::snprintf(cell[k], sizeof cell[k], "-");
      else std::snprintf(cell[k], sizeof cell[k], "%d", res[k]);
    }
    std::fprintf(stderr, "[slips-test] %2d %-3s %04x %+6d %08x : %6s %6s %6s\n", t, rd<const char*>(e, 8), start & 0xFFFF, arc, tfl, cell[0], cell[1], cell[2]);
  }
  std::fprintf(stderr, "[slips-test] %d of %d (token, input) combinations did not complete (%s / %s / %s)\n", fails, 32 * 3, kKind[0], kKind[1], kKind[2]);
}

bool adv_step(unsigned frame, SwvAutoInput& in) {
  auto unit = [](int id) { return reinterpret_cast<const void*>(static_cast<intptr_t>(MrsGetUnit(id))); };
  const void* u;
  static const bool dbg = std::getenv("SWV_AUTO_ADV_DEBUG") != nullptr;
  if (dbg && frame % 300 == 0) {
    for (int id = 0x1000; id <= 0x100C; ++id) {
      if (const void* x = unit(id); x != nullptr && (rd<uint32_t>(x, 4) & 0x80000000u)) {
        const void* msg = rd<const void*>(x, 0x64);
        const char* nm = rd<const char*>(x, 0x7C);
        const uintptr_t na = reinterpret_cast<uintptr_t>(nm);
        std::fprintf(stderr, "[auto] f%u unit %x busy: flags %08x step %d msg %p name %.12s\n", frame, id, rd<uint32_t>(x, 4), rd<int32_t>(x, 0x58),
                     msg, na >= 0x80000000u && na < 0x94000000u ? nm + 0xC : "?");
      }
    }
  }
  if (u = unit(0x1007); unit_waiting(u, 0x10071000u, 11)) {
    return adv_choice(frame, u, "select", 0x9C, 0xB8, 0xA0, false);
  }
  if (u = unit(0x1004); unit_waiting(u, 0x10041000u, 11)) {
    return adv_choice(frame, u, "nlips", 0xB8, 0xD4, 0xBC, true);
  }
  adv_choice_done();
  static unsigned alipsN = 0, alipsF = 0;
  if (u = unit(0x1005); unit_waiting(u, 0x10051000u, 11)) {
    if (alipsF == 0) {
      std::fprintf(stderr, "[auto] f%u alips (analog gauge): level %d, variant %u\n", frame, rd<int32_t>(u, 0x1DC), alipsN % 3);
    }
    ++alipsF;
    if (dbg && alipsF % 30 == 0) {
      const void* gauge = rd<const void*>(u, 0x9C);
      std::fprintf(stderr, "[auto] f%u alips: level %d flags %08x time %.0f/%.0f auto-stop %d at %.2f\n", frame, rd<int32_t>(u, 0x1DC),
                   rd<uint32_t>(u, 4), gauge ? rd<float>(gauge, 0x3C) : -1.f, rd<float>(u, 0x38), rd<int32_t>(u, 0x1EC), rd<float>(u, 0x1E8));
    }
    // variant 1: Up until the top level (or 15 s), variant 2: Down for 1.5 s, variant 0: as it stands
    const int level = rd<int32_t>(u, 0x1DC);
    if (alipsN % 3 == 1 && level > 1 && alipsF < 900) {
      in.buttons |= kUp;
    } else if (alipsN % 3 == 2 && alipsF < 90) {
      in.buttons |= kDown;
    } else if (alipsF % 30 == 0) {
      g.pulse = 0;
      g.cooldown = 0;
      press(kA, 4, 8);
    }
    return true;
  }
  if (alipsF) {
    alipsF = 0;
    ++alipsN;
  }
  if (u = unit(0x100C); unit_waiting(u, 0x100C1000u, 13)) {
    // Two gestures at once: the Nunchuk stick (+0xE4..) and the D-pad as an 8-way second stick (+0x150..). Each:
    // token index, +4 start angle, +8 end angle (16-bit, 0 = right, 0x4000 = up), +0x40 flags (0x20000 none,
    // 0x01000000 wiggle, 0x04000000 free turns, 0x80000000 counter-clockwise, 0x20000000 done, 0x10000000 wrong).
    struct Side { int token = -1; int prog = 0; unsigned frames = 0; };
    static Side sides[2];
    static unsigned f = 0;
    // SWV_AUTO_SLIPS=keys (DEV): both dials are driven with keyboard events instead of the injected stick / D-pad:
    // W A S D for the stick dial, the arrow keys for the D-pad dial, 8 directions each.
    static const char* slipsEnv = std::getenv("SWV_AUTO_SLIPS");
    static const bool keysMode = slipsEnv != nullptr && std::strcmp(slipsEnv, "keys") == 0;
    slips_log(frame, u);
    if (f++ % 120 == 0) {
      std::fprintf(stderr, "[auto] f%u slips (stick gestures): stick token %d (%04x->%04x flags %08x), d-pad token %d (%04x->%04x flags %08x), gauge %.2f\n",
                   frame, rd<int32_t>(u, 0xE4), rd<uint32_t>(u, 0xE8) & 0xFFFF, rd<uint32_t>(u, 0xEC) & 0xFFFF, rd<uint32_t>(u, 0x124),
                   rd<int32_t>(u, 0x150), rd<uint32_t>(u, 0x154) & 0xFFFF, rd<uint32_t>(u, 0x158) & 0xFFFF, rd<uint32_t>(u, 0x190), rd<float>(u, 0xB4));
    }
    for (int k = 0; k < 2; ++k) {
      const unsigned base = k == 0 ? 0xE4 : 0x150;
      const int token = rd<int32_t>(u, base);
      const int start = rd<int32_t>(u, base + 4) & 0xFFFF, end = rd<int32_t>(u, base + 8) & 0xFFFF;
      const uint32_t fl = rd<uint32_t>(u, base + 0x40);
      Side& sd = sides[k];
      if (token != sd.token || (fl & 0x10000000u)) {
        sd = Side{};
        sd.token = token;
      }
      ++sd.frames;
      if (fl & 0x00020000u) {
        continue;  // "n": nothing on this side
      }
      const bool ccw = (fl & 0x80000000u) != 0;
      int ang = start;
      if (fl & 0x01000000u) {  // wiggle across the start direction
        ang = (sd.frames / 8) % 2 ? start : (start + 0x8000) & 0xFFFF;
      } else {
        int sweep = ccw ? ((end - start) & 0xFFFF) : ((start - end) & 0xFFFF);
        if (fl & 0x04000000u) {
          sweep = 1 << 30;  // free turns
        } else if (sweep == 0 && start != end) {
          sweep = 0x10000;
        }
        if ((k == 1 || keysMode) && sweep < (1 << 29)) {
          sweep = (sweep + 0x1FFF) & ~0x1FFF;  // the D-pad has 45-degree steps: a 337.5-degree arc ends on the full turn
        } else if (sweep != 0 && sweep < (1 << 29)) {
          // analog: a little past the end. "Done" is the end angle and up to 45 degrees beyond; stopping on the
          // exact end left 'ard' / 'arl' one angle unit short after the float round trip (SWV_SLIPS_SELFTEST).
          sweep += 0x800;
        }
        if (sd.frames > 8 && sd.prog < sweep) {
          sd.prog += 0x500;
          if (sd.prog > sweep) sd.prog = sweep;
        }
        ang = (start + (ccw ? sd.prog : -sd.prog)) & 0xFFFF;
      }
      if (dbg && f % 10 == 0) {
        std::fprintf(stderr, "[auto] f%u slips side %d: want %04x game angle %04x progress %d flags %08x\n", frame, k, ang,
                     rd<uint32_t>(u, base + 0xC) & 0xFFFF, rd<int32_t>(u, base + 0x14), fl);
      }
      if (keysMode) {
        slips_keys(k, ((ang + 0x1000) & 0xFFFF) >> 13);
      } else if (k == 0) {
        const float a = static_cast<float>(ang) * (6.2831853f / 65536.f);
        in.stick = 1;
        in.sx = std::cos(a);
        in.sy = std::sin(a);
      } else {
        static const unsigned kDir[8] = {0x0002, 0x000A, 0x0008, 0x0009, 0x0001, 0x0005, 0x0004, 0x0006};  // right, up-right, up, ...
        in.buttons |= kDir[((ang + 0x1000) & 0xFFFF) >> 13];
      }
    }
    return true;
  }
  slips_keys(0, -1);
  slips_keys(1, -1);
  slips_log(frame, unit(0x100C));
  if (u = unit(0x100A); unit_waiting(u, 0x100A1000u, 1)) {
    void* layer = rd<void*>(u, 0x2F0);
    const int nArea = rd<int32_t>(u, 0xE8);
    if (adv.clickArea < 0 && layer != nullptr && adv.clickFrames % 240 == 0) {
      if (dbg) {
        std::fprintf(stderr, "[auto] f%u click table:", frame);
        for (int i = 0; i < nArea && i < 64; ++i) {
          std::fprintf(stderr, " {%d,%d,%d}", rd<int16_t>(u, 0xEC + 8 * i), rd<int16_t>(u, 0xEE + 8 * i), rd<int32_t>(u, 0xF0 + 8 * i));
        }
        std::unordered_map<int, int> hist;
        for (int y = 12; y < 480; y += 12) {
          for (int x = 12; x < 640; x += 12) {
            ++hist[MrsClickLayer_HitTestScene(layer, x, y)];
          }
        }
        std::fprintf(stderr, "; hits:");
        for (const auto& [a, n] : hist) {
          std::fprintf(stderr, " %d(x%d)", a, n);
        }
        std::fprintf(stderr, "; scene %.0f,%.0f scroll %.0f,%.0f home %.0f,%.0f\n", rd<float>(u, 0xB0), rd<float>(u, 0xB4), rd<float>(u, 0xB8),
                     rd<float>(u, 0xBC), rd<float>(u, 0xA0), rd<float>(u, 0xA4));
      }
      // clickable areas on screen: the one clicked least so far, at the centre of its sampled points
      struct Acc { float x = 0, y = 0; int n = 0; };
      std::unordered_map<int, Acc> found;
      for (int y = 12; y < 480; y += 12) {
        for (int x = 12; x < 640; x += 12) {
          const int a = MrsClickLayer_HitTestScene(layer, x, y);
          for (int i = 0; i < nArea && i < 64; ++i) {
            if (rd<int16_t>(u, 0xEC + 8 * i) == a && rd<int16_t>(u, 0xEE + 8 * i) != 0) {
              Acc& c = found[a];
              c.x += x; c.y += y; ++c.n;
            }
          }
        }
      }
      unsigned best = ~0u;
      for (const auto& [a, c] : found) {
        if (adv.clicked[a] < best) {
          best = adv.clicked[a];
          adv.clickArea = a;
          adv.clickX = c.x / c.n;
          adv.clickY = c.y / c.n;
        }
      }
      // the centroid of a concave area can lie outside it: take the sample nearest to it
      if (adv.clickArea >= 0 && MrsClickLayer_HitTestScene(layer, static_cast<int>(adv.clickX), static_cast<int>(adv.clickY)) != adv.clickArea) {
        float bd = 1e9f, bx = adv.clickX, by = adv.clickY;
        for (int y = 12; y < 480; y += 12) {
          for (int x = 12; x < 640; x += 12) {
            const float d = (x - adv.clickX) * (x - adv.clickX) + (y - adv.clickY) * (y - adv.clickY);
            if (d < bd && MrsClickLayer_HitTestScene(layer, x, y) == adv.clickArea) {
              bd = d; bx = x; by = y;
            }
          }
        }
        adv.clickX = bx; adv.clickY = by;
      }
      adv.clickFrames = adv.clickArea >= 0 ? 0 : adv.clickFrames;
      std::fprintf(stderr, "[auto] f%u click: %d areas in the table, %zu clickable on screen; pointer to area %d at %.0f,%.0f (clicked %u times)\n",
                   frame, nArea, found.size(), adv.clickArea, adv.clickX, adv.clickY, adv.clickArea >= 0 ? adv.clicked[adv.clickArea] : 0);
      if (adv.clickArea < 0) {  // nothing found: sweep the pointer (scrolls a scene larger than the screen)
        adv.clickX = static_cast<float>(60 + (frame / 240) % 5 * 130);
        adv.clickY = static_cast<float>(60 + (frame / 1200) % 3 * 180);
      }
    }
    swv_input_inject_pointer(1, adv.clickX / 320.f - 1.f, adv.clickY / 240.f - 1.f);
    adv.ptrOn = true;
    ++adv.clickFrames;
    if (adv.clickFrames % 60 == 59) {
      std::fprintf(stderr, "[auto] f%u click: cursor %.0f,%.0f area %d value %d lock %d\n", frame, rd<float>(u, 0x98), rd<float>(u, 0x9C),
                   rd<int32_t>(u, 0xA8), rd<int32_t>(u, 0xAC), static_cast<int>(rd<float>(u, 0xC0)));
    }
    if (adv.clickArea >= 0 && rd<int32_t>(u, 0xA8) == adv.clickArea && rd<int32_t>(u, 0xAC) != 0 && rd<float>(u, 0xC0) <= 0.f &&
        adv.clickFrames % 20 == 10) {
      g.pulse = 0;
      g.cooldown = 0;
      press(kA, 4, 8);
    }
    if (adv.clickFrames > 300 && adv.clickArea >= 0) {  // no reaction: next area
      if (adv.clickArea >= 0) {
        ++adv.clicked[adv.clickArea];
      }
      adv.clickArea = -1;
    }
    return true;
  }
  if (adv.clickArea >= 0) {  // the click was taken
    ++adv.clicked[adv.clickArea];
    adv.clickArea = -1;
  }
  if (adv.ptrOn) {
    adv.ptrOn = false;
    swv_input_inject_pointer(0, 0.f, 0.f);
  }
  return false;
}

// The button for a child window of the ARMS command menu (menu state > 4). A window the autoplay opened by
// mistake (Information, Situation) closes with B. One the game itself puts up wants A: the Stratagem choice of
// battle 2004 (state 9: B closes it and the game opens it again), a Situation screen shown by an event with its
// own message (battles 2006, 2010; B does nothing there). Which one it is cannot be read from the menu, so: B
// for the first three windows since the menu was last closed and for the first 900 frames of a window, then A
// for as long, and so on. menu_window_track runs every frame.
struct MenuWin {
  int last = 0;
  unsigned opens = 0, since = 0, closed = 0;
} mw;
void menu_window_track() {
  const void* menu = gSlgUnitSys ? rd<const void*>(gSlgUnitSys, 0x80) : nullptr;
  const int ms = (gSlgWork && menu) ? rd<int32_t>(menu, 0x4C) : 0;
  if (ms > 4) {
    if (mw.last <= 4) {
      ++mw.opens;
      mw.since = 0;
    }
    ++mw.since;
    mw.closed = 0;
  } else if (ms == 0 && ++mw.closed > 300) {
    mw.opens = 0;
  }
  mw.last = ms;
}
unsigned menu_window_button() { return ((mw.opens ? (mw.opens - 1) / 3 : 0) + mw.since / 900) % 2 ? kA : kB; }

SwvAutoInput step(unsigned frame) {
  {
    static bool tested = false;
    if (!tested && frame > 60 && std::getenv("SWV_SLIPS_SELFTEST") != nullptr) {
      tested = true;
      slips_selftest();
    }
  }
  SwvAutoInput in{0, 0, 0.f, 0.f};
  menu_window_track();
  if (g.cooldown) {
    --g.cooldown;
  }
  const int seq = gGnkSequenceId;
  static int lastSeq = -1;
  if (seq != lastSeq) {
    std::fprintf(stderr, "[auto] f%u game sequence %d -> %d\n", frame, lastSeq, seq);
    lastSeq = seq;
  }
  static Unit units[256];
  const int n = (seq >= 2000 && seq < 3000) ? read_units(units, 256) : 0;

  // camera calibration from the game's own stick -> world mapping of the previous frame
  // SlgPadSys_CalcStick re-derives the world direction from the camera only when the stick starts, stops or turns
  // by more than a threshold; otherwise +0x30AC keeps the previous (latched) direction. So only the frame after
  // the stick went from released to pushed is a valid sample. The stick is released for 2 frames every 45 to
  // get fresh samples.
  if (n && g.stickRun == 1) {
    const float* wd = reinterpret_cast<const float*>(static_cast<const uint8_t*>(gSlgWork) + 0x30AC);
    if (std::fabs(wd[0]) + std::fabs(wd[2]) > 0.05f) {
      const float obs = std::atan2(wd[2], wd[0]);
      const float base = std::atan2(-g.lastSy, g.lastSx);
      g.yaw = obs - base;
    }
  }

  if (seq != g.lastSeq) {
    g.lastSeq = seq;
    std::memset(g.dead, 0, sizeof g.dead);
  }
  if (n == 0) {
    std::memset(g.dead, 0, sizeof g.dead);
  }
  for (int i = 0; i < n; ++i) {
    if (units[i].state == ST_DESTROY && units[i].index >= 0 && units[i].index < 256) {
      g.dead[units[i].index] = units[i].p;
      g.deadChara[units[i].index] = units[i].chara;
    }
  }
  const Unit* me = nullptr;
  for (int i = 0; i < n; ++i) {
    const int s = units[i].state;
    if (units[i].chara < 100 && (s == ST_MYTURN_STAY || s == ST_MOVE || s == ST_LOCKON)) {
      me = &units[i];
      break;
    }
  }

  // A message window that is printing or waiting for A (the unit can already be back in MYTURN behind it, e.g. the
  // "Yeah! I did it!" line after a kill): then only A is wanted. Minus would open the message log instead.
  const void* mes = n ? reinterpret_cast<const void*>(static_cast<intptr_t>(MrsGetUnit(0x1000))) : nullptr;
  const bool mesBusy = mes != nullptr && (rd<uint32_t>(mes, 4) & 0x80000000u) != 0;
  if (mesBusy) {
    me = nullptr;
  }
  // --autobattle-until-myturn: hand over to the scripted input once a player unit is in control
  if (g_untilMyTurn && g_stopFrame == 0) {
    static int s_run = 0;
    s_run = me ? s_run + 1 : 0;
    if (s_run >= 20) {
      g_stopFrame = frame;
      g_until = frame;
      std::fprintf(stderr, "[auto] player unit in control (%s): automatic input stops at frame %u\n", sname(me->state), frame);
    }
  }

  // DEV SWV_DUMP_STATE=NAME:K[:CHARA[:TIMES[:FROM]]] (FROM: not before that frame): when a unit (of character id CHARA, default any player unit) has been
  // in state NAME for K frames in a row, dump 2 frames of GX state (swv_gfx_dump_request) and save their
  // screenshots as dump_NNNNN.png in the --screenshot-every directory; up to TIMES times (default 1).
  {
    static const char* spec = std::getenv("SWV_DUMP_STATE");
    static char name[32];
    static int need = 0, chara = -1, times = 1, run = 0, from = 0;
    if (spec && !need) {
      std::sscanf(spec, "%31[^:]:%d:%d:%d:%d", name, &need, &chara, &times, &from);
      need = need > 0 ? need : 1;
    }
    if (spec && times > 0 && frame >= static_cast<unsigned>(from)) {
      bool in = false;
      for (int i = 0; i < n; ++i) {
        if ((chara < 0 ? units[i].chara < 100 : units[i].chara == chara) && std::strcmp(sname(units[i].state), name) == 0) {
          in = true;
        }
      }
      run = in ? run + 1 : 0;
      if (run == need) {
        std::fprintf(stderr, "[auto] SWV_DUMP_STATE %s: dumping from frame %u\n", name, frame);
        swv_gfx_dump_request(2);
        --times;
        run = 0;
      }
    }
  }

  if (frame % 120 == 0 && n) {
    const void* menu = gSlgUnitSys ? rd<const void*>(gSlgUnitSys, 0x80) : nullptr;
    std::fprintf(stderr, "[auto] f%u seq %d yaw %.2f active %d mes %d menu %d/%d:", frame, seq, g.yaw, me ? me->index : -1,
                 mesBusy ? 1 : 0, menu ? rd<int32_t>(menu, 0x4C) : -1, menu ? rd<int32_t>(menu, 0x50) : -1);
    for (int i = 0; i < n; ++i) {
      // life / maximum are the s16 at +0x6E / +0x6C (what slgUnitGetLife / slgUnitGetLifeMax return); the eight words
      // from +0x70 follow as they are
      std::fprintf(stderr, " [%d c%d s%d a%d %s %.0f,%.0f life %d/%d st %d/%d/%d/%d|%d/%d/%d/%d]", units[i].index, units[i].chara, units[i].side, units[i].field,
                   sname(units[i].state), units[i].x, units[i].z, rd<int16_t>(units[i].p, 0x6E), rd<int16_t>(units[i].p, 0x6C), units[i].stats[0], units[i].stats[1], units[i].stats[2],
                   units[i].stats[3], units[i].stats[4], units[i].stats[5], units[i].stats[6], units[i].stats[7]);
    }
    std::fprintf(stderr, "\n");
  }

  if (me == nullptr) {
    // no player unit in control: events, messages, enemy turns, ADV text -> advance with A now and then
    g.target = -1;
    g.lastActive = -1;
    // a new turn starts with a clean slate -- but a hop of the unit in control (JUMP: a ledge, a stair it has no
    // move gauge left for) is still the same turn: resetting there let a unit hop at the foot of a staircase
    // for 30k frames without the 40 s limit ever running out
    bool hopping = false;
    for (int i = 0; i < n; ++i) {
      hopping = hopping || (units[i].index == g.turnUnit && units[i].chara < 100 && units[i].state == 8 /* JUMP */);
    }
    if (!hopping) {
      g.turnUnit = -1;
      g.giveUp = false;
    }
    if (seq != 100) {
      g_eyecatchSavedFor = nullptr;
    }
    if (seq == 100 && !(frame >= g_quietFrom && frame < g_quietTo)) {
      eyecatch_step(frame);
    } else if (seq >= 1000 && !(frame >= g_quietFrom && frame < g_quietTo)) {  // in a game sequence (not the title/menus, which --input drives)
      // A timed LIPS choice is up (the LIPS unit 0x1002 is busy): let it run out instead of confirming the first
      // option. Episode 2's first one, confirmed, starts the interactive Cameratron tutorial, which wants
      // specific stick / zoom / shot inputs. After 3000 frames A is pressed anyway (an untimed choice).
      const void* mesA = seq < 2000 ? reinterpret_cast<const void*>(static_cast<intptr_t>(MrsGetUnit(0x1000))) : nullptr;
      const bool mesBusyAdv = mesA != nullptr && (rd<uint32_t>(mesA, 4) & 0x80000000u) != 0;
      const void* lips = seq < 2000 ? reinterpret_cast<const void*>(static_cast<intptr_t>(MrsGetUnit(0x1002))) : nullptr;
      const bool lipsBusy = lips != nullptr && (rd<uint32_t>(lips, 4) & 0x80000000u) != 0;
      g.lipsFrames = lipsBusy ? g.lipsFrames + 1 : 0;
      // The Cameratron (camera unit 0x1009 busy; episode 2's tutorial asks for the stick, zoom, focus and a shot
      // in turn): cycle through its controls, one every 60 frames, with A in between for the tutor's lines.
      const void* cam = seq < 2000 ? reinterpret_cast<const void*>(static_cast<intptr_t>(MrsGetUnit(0x1009))) : nullptr;
      const bool camBusy = cam != nullptr && (rd<uint32_t>(cam, 4) & 0x80000000u) != 0;
      g.camFrames = camBusy ? g.camFrames + 1 : 0;
      // AdvCamera (decomp text_801D0128.cpp): +0x04 flags (0x8000 viewfinder open, 0x400 input off, and what the
      // current step refuses: 0x10 stick, 0x40 zoom, 0x80 focus, 0x20 shot; a refused input ends the step with
      // "that's a different button"), +0x94/+0x98/+0x9C position (x, y, zoom), +0xB4 focus ring (0 = sharp).
      // Do what is allowed, in the order stick -> zoom -> focus -> shot: bring the view to SWV_AUTO_CAM=X,Y,Z
      // (default -900,500: where Ratchet's face is in episode 2's tutorial, whose first step only ends with a
      // face in the frame; the later photo spots of the episode accept it too), make it sharp with + / -, then Z.
      const uint32_t cf = cam ? rd<uint32_t>(cam, 4) : 0;
      const bool camOpen = camBusy && (cf & 0x8000) != 0 && (cf & 0x400) == 0;
      if (adv_step(frame, in)) {
        // a choice, gauge or point-and-click screen has the input (battle events have them too: the analog
        // LIPS of slg_ev0810 in battle 2012 repeats until the gauge is pushed up)
      } else if (seq < 2000 && !mesBusyAdv && !lipsBusy && amv_step(frame, in)) {
        // the free-movement walker has the input
      } else if (camOpen && !mesBusyAdv) {
        static float tx = -900.f, ty = 500.f, tz = 1e9f;
        static bool init = false;
        if (!init) {
          init = true;
          if (const char* e = std::getenv("SWV_AUTO_CAM")) {
            std::sscanf(e, "%f,%f,%f", &tx, &ty, &tz);
          }
        }
        const float px = rd<float>(cam, 0x94), py = rd<float>(cam, 0x98), pz = rd<float>(cam, 0x9C), rot = rd<float>(cam, 0xB4);
        if (g.camFrames % 60 == 0) {
          std::fprintf(stderr, "[auto] f%u cam flags %08x pos %.0f,%.0f,%.0f focus %.3f\n", frame, cf, px, py, pz, rot);
        }
        const bool stickOk = !(cf & 0x10), zoomOk = !(cf & 0x40), focusOk = !(cf & 0x80), shotOk = !(cf & 0x20);
        const float dx = tx - px, dy = ty - py;
        const bool there = std::fabs(dx) < 12.f && std::fabs(dy) < 12.f;
        // no zoom target: sweep the whole range once (out, then in; 4 units a frame over -400..400), which passes
        // any "zoom until ..." check on the way
        static unsigned zoomRun = 0;
        const bool zoomed = tz > 1e8f ? zoomRun >= 480 : std::fabs(tz - pz) < 6.f;
        if (cf & 0x40) {
          zoomRun = 0;  // a step without zoom: the next zoom step sweeps again
        }
        unsigned hold = 0;
        if (stickOk && !there) {
          in.stick = 1;  // stick right moves the view right (x decreases), stick up raises y
          in.sx = std::fabs(dx) < 12.f ? 0.f : (dx > 0 ? -1.f : 1.f);
          in.sy = std::fabs(dy) < 12.f ? 0.f : (dy > 0 ? 1.f : -1.f);
        } else if (zoomOk && !zoomed) {
          // Up zooms in (z rises), Down out
          hold = tz > 1e8f ? (zoomRun < 240 ? kDown : kUp) : (tz > pz ? kUp : kDown);
          ++zoomRun;
        } else if (focusOk && std::fabs(rot) > 0.2f) {  // sharp is |ring| < 0.4, one frame of + / - turns it 0.06
          hold = rot < 0 ? kPlus : kMinus;  // + turns the ring up, - down
        } else if (shotOk && g.camFrames % 90 == 45) {
          g.pulse = 0;
          g.cooldown = 0;
          press(kZ, 6, 30);
          if (const char* e = std::getenv("SWV_AUTO_CAM_DUMP")) {  // GX dump + dump_NNNNN.png of the next N frames
            swv_gfx_dump_request(static_cast<unsigned>(std::atoi(e)));
          }
        }
        in.buttons |= hold;
      } else if (camBusy && !mesBusyAdv) {
        // the viewfinder is closed or locked (opening, a shot being developed): nothing to press
      } else if (seq >= 2000 && seq < 3000 && gSlgUnitSys != nullptr && rd<const void*>(gSlgUnitSys, 0x80) != nullptr &&
                 rd<int32_t>(rd<const void*>(gSlgUnitSys, 0x80), 0x4C) != 0) {
        // The ARMS command menu is up behind a message (its Information / Situation window counts as one): A
        // here re-opens the entry under the cursor as soon as the window closes, for ever (ASan run a3, flight
        // phase of battle 2002). B closes the window; the menu itself is driven when the unit is in control.
        // But a window the game itself has put up wants A: the Stratagem choice of battle 2004 (state 9; B only
        // makes the game open it again), the Situation screen an event shows with its own message (battles 2006,
        // 2010). So: A, and B only once the same menu has opened a window three times without closing.
        const int ms = rd<int32_t>(rd<const void*>(gSlgUnitSys, 0x80), 0x4C);
        if (ms > 4) {
          press(menu_window_button(), 4, 40);
        }
      } else if (!lipsBusy || g.lipsFrames > 3000) {
        press(kA, 4, 40);
      }
    }
  } else {
    if (me->index != g.lastActive || me->state != g.lastState) {
      g.lastActive = me->index;
      g.lastState = me->state;
      g.sinceChange = 0;
    } else {
      ++g.sinceChange;
    }
    // nearest living enemy
    const Unit* tgt = nullptr;
    bool anyHere = false;  // a living enemy in this field (even one skipped this turn)
    float best = 1e30f;
    bool tgtPrio = false;
    for (int i = 0; i < n; ++i) {
      const Unit& u = units[i];
      // enemies only (side 1; map objects and gimmicks such as battle 2002's thundercloud are units too), and
      // only those in the same field: the others are out of reach until an AreaMove
      if (u.side != 1 || u.field != me->field || u.state == ST_DESTROY || (u.index >= 0 && u.index < 256 && g.dead[u.index] == u.p && g.deadChara[u.index] == u.chara)) {
        continue;
      }
      anyHere = true;
      bool skipped = false;
      for (int k = 0; k < g.nSkip; ++k) {
        skipped = skipped || g.skip[k] == u.p;
      }
      if (skipped) {
        continue;
      }
      const float dx = u.x - me->x, dz = u.z - me->z, d = dx * dx + dz * dz;
      // SWV_AUTO_PRIORITY=CHAR[,CHAR...] (DEV): enemies of these character ids come first (battle 2010: 10023,
      // the bombs that walk to the engine of their area and blow up on it)
      static const char* prioEnv = std::getenv("SWV_AUTO_PRIORITY");
      bool prio = false;
      for (const char* q = prioEnv; q != nullptr && *q != 0;) {
        prio = prio || std::atoi(q) == u.chara;
        q = std::strchr(q, ',');
        q = q ? q + 1 : nullptr;
      }
      if ((prio && !tgtPrio) || (prio == tgtPrio && d < best)) {
        best = d;
        tgt = &u;
        tgtPrio = prio;
      }
    }
    // Objective missions (DEV, off unless asked for): SWV_AUTO_OBJECT=CHAR makes units of that character id
    // targets once no enemy is left in the field. Without a goal they are locked on to and attacked like enemies
    // (battle 2011: 20046, the barriers). With SWV_AUTO_GOAL=X,Z they are pushed to that point (battle 2006:
    // 20003, the stone bodies, to the deck entrance at 0,452); a unit that is being carried (flag +0xAC & 0x80,
    // enemy carriers do that) is left alone unless it is next to the unit in control, which then walks to the goal.
    Unit goalTgt{};
    bool toGoal = false, toObject = false, toPush = false;
    {
      static const char* objEnv = std::getenv("SWV_AUTO_OBJECT");
      static const char* goalEnv = std::getenv("SWV_AUTO_GOAL");
      if (objEnv != nullptr && tgt == nullptr && !anyHere) {
        const int objChar = std::atoi(objEnv);
        float gx = 0.f, gz = 0.f;
        const bool haveGoal = goalEnv != nullptr && std::sscanf(goalEnv, "%f,%f", &gx, &gz) == 2;
        for (int i = 0; i < n; ++i) {
          const Unit& u = units[i];
          const uint32_t fl = rd<uint32_t>(u.p, 0xAC);
          if (u.chara != objChar || u.field != me->field || u.state == ST_DESTROY || (fl & 0x40)) {
            continue;
          }
          const float dx = u.x - me->x, dz = u.z - me->z, d = dx * dx + dz * dz;
          if (fl & 0x80) {  // carried by somebody
            if (haveGoal && d < 900.f) {
              toGoal = true;
            }
            continue;
          }
          bool skipped = false;
          for (int k = 0; k < g.nSkip; ++k) {
            skipped = skipped || g.skip[k] == u.p;
          }
          if (!skipped && d < best) {
            best = d;
            tgt = &u;
            toObject = true;
          }
        }
        // Battle 2006's stone bodies are not picked up: a STAR pushes them (A does not lock on to one, contact
        // moves it). With a goal: stand behind the nearest one (seen from the goal), then walk at the goal.
        static Unit pushTgt;
        if (toObject && haveGoal && !toGoal) {
          const float sx = tgt->x, sz = tgt->z;
          float bx = sx - gx, bz = sz - gz;
          const float bl = std::sqrt(bx * bx + bz * bz) + 0.01f;
          bx /= bl;
          bz /= bl;
          const float px = sx + bx * 36.f, pz = sz + bz * 36.f;                    // the place behind it
          const float off = (me->x - sx) * -bz + (me->z - sz) * bx;                 // sideways offset from the line
          const float along = (me->x - sx) * bx + (me->z - sz) * bz;                // > 0: behind it
          pushTgt = *tgt;
          if (along > 20.f && std::fabs(off) < 14.f) {
            pushTgt.x = gx;  // in line: push
            pushTgt.z = gz;
          } else {
            pushTgt.x = px;
            pushTgt.z = pz;
          }
          tgt = &pushTgt;
          best = (pushTgt.x - me->x) * (pushTgt.x - me->x) + (pushTgt.z - me->z) * (pushTgt.z - me->z);
          toPush = true;
        }
        if (toGoal) {
          toObject = false;
          goalTgt.x = gx;
          goalTgt.z = gz;
          goalTgt.field = me->field;
          tgt = &goalTgt;
          best = (gx - me->x) * (gx - me->x) + (gz - me->z) * (gz - me->z);
          if (best < 64.f) {
            g.giveUp = true;  // there: the stage script takes it from here
          }
        }
        static unsigned s_told = 0;
        if (frame - s_told > 600) {
          s_told = frame;
          std::fprintf(stderr, "[auto] f%u objective: unit %d %s, %.0f away\n", frame, me->index,
                       toGoal ? "carries one to the goal" : tgt ? "goes for an object" : "has no object left", tgt ? std::sqrt(best) : 0.f);
        }
      }
    }
    // No enemy left in this field, but some in another: walk to the nearest exit that leads to one (any exit if
    // the attribute is not a field with enemies) and use AreaMove there.
    Unit exitTgt{};
    bool onExit = false;
    g.toExit = false;
    if (tgt == nullptr && !anyHere) {
      bool others = false;
      for (int i = 0; i < n; ++i) {
        others = others || (units[i].side == 1 && units[i].state != ST_DESTROY && units[i].field != me->field);
      }
      const bool moved = (rd<uint32_t>(me->p, 0xA4) & 0x20) != 0;  // already changed field this turn
      if (others && !moved) {
        const ExitMap& m = slg_exits(me->p, seq);
        float eb = 1e30f;
        bool ebGood = false;
        for (size_t k = 0; k < m.xs.size(); ++k) {
          bool good = false;
          for (int i = 0; i < n; ++i) {
            good = good || (units[i].side == 1 && units[i].state != ST_DESTROY && units[i].field == m.attr[k]);
          }
          const float dx = m.xs[k] - me->x, dz = m.zs[k] - me->z, d = dx * dx + dz * dz;
          if ((good && !ebGood) || (good == ebGood && d < eb)) {
            eb = d;
            ebGood = good;
            exitTgt.x = m.xs[k];
            exitTgt.z = m.zs[k];
            exitTgt.field = m.attr[k];
          }
        }
        if (eb < 1e29f) {
          const int here = slg_floor_attr(me->p, me->x, me->z);
          onExit = here == exitTgt.field;
          tgt = &exitTgt;
          best = eb;
          g.toExit = true;
        }
      }
    }
    const float dist = g.toExit ? (onExit ? 0.f : std::sqrt(best) + 40.f) : toGoal ? std::sqrt(best) + 40.f : std::sqrt(best);
    g.dbgDist = dist;
    if (me->index != g.turnUnit) {
      g.turnUnit = me->index;
      g.giveUp = false;
      g.turnFrames = 0;
      g.noMove = 0;
      g.retreat = 0;
      g.bestDist = 1e30f;
      g.improved = true;
      g.detourLen = 60;
      g.detour = 0;
      g.blocked = 0;
      g.stuck = 0;
      g.farLocks = 0;
      g.navStale = 0;
      g.navBest = 1e30f;
      g.navOff = false;
      g.nSkip = 0;
      g.turnX = me->x;
      g.turnZ = me->z;
    }
    if (++g.turnFrames > 2400 && me->state != ST_LOCKON) {
      g.giveUp = true;  // 40 s of this unit's turn without getting anywhere: end it
    }
    if (me->state == ST_LOCKON) {
      if (g.sinceChange < 240) {
        press(kA, 4, 30);  // confirm the attack
      } else {
        g.giveUp = true;   // the action does not go through (e.g. Recover on a full-HP target): end the turn
      }
    }
    if (me->state != ST_LOCKON || g.giveUp) {
      if (tgt == nullptr || g.giveUp || g.sinceChange > 900 || (g.toExit && onExit)) {
        // nothing to do, gave up, or stuck for 15 s: - opens the ARMS command menu (Return / End Turn /
        // Information / Situation; it also opens from LOCKON), Down + A picks "End Turn"
        // The menu's own state decides each press (a blind Minus / Down / A sequence once landed on "Information"
        // and stayed there): closed -> Minus; selecting -> move the cursor to "End Turn", then A; a child window
        // (Information, Situation, ...) -> B closes it.
        const void* menu = gSlgUnitSys ? rd<const void*>(gSlgUnitSys, 0x80) : nullptr;
        const int mstate = menu ? rd<int32_t>(menu, 0x4C) : 0;
        const int msel = menu ? rd<int32_t>(menu, 0x50) : 0;
        if (mstate != g.menuState) {
          g.menuState = mstate;
          g.menuSince = 0;
        } else {
          ++g.menuSince;
        }
        // "End Turn" is disabled (menu +0x194[2] != 0) while the unit stands where it may not stop (MOVE with
        // unit flag +0xAC & 0x400, e.g. overlapping another unit): close the menu and back away first.
        // on an exit: "AreaMove" (cursor 0) if it is enabled, else End Turn
        const int want = (menu != nullptr && g.toExit && onExit && !g.giveUp && rd<int32_t>(menu, 0x194) == 0) ? 0 : 2;
        const bool endDisabled = menu != nullptr && mstate == 4 && want == 2 && rd<int32_t>(menu, 0x194 + 2 * 4) != 0;
        if (g.retreat) {
          if (mstate == 0) {
            --g.retreat;  // counts only while the menu is closed (its closing animation takes a while)
            const Unit* near = nullptr;
            float nb = 1e30f;
            for (int i = 0; i < n; ++i) {
              if (units[i].p == me->p) continue;
              const float dx = units[i].x - me->x, dz = units[i].z - me->z, d = dx * dx + dz * dz;
              if (d < nb) {
                nb = d;
                near = &units[i];
              }
            }
            // Further than a step from where this turn began (a place it could stand): back there. On a
            // staircase "End Turn" stays disabled and backing away from the nearest unit leads nowhere.
            const float hx = g.turnX - me->x, hz = g.turnZ - me->z, hd = std::sqrt(hx * hx + hz * hz);
            if (g.retreatHome && hd <= 8.f) {
              g.retreat = 0;  // back where the turn began: try the menu again
            } else if (g.retreatHome) {
              float tx = hx / hd, tz = hz / hd;
              if (nav_build(me->p, g.turnX, g.turnZ, frame)) {
                nav_dir(me->x, me->z, &tx, &tz);
              }
              const float c = std::cos(-g.yaw), sn = std::sin(-g.yaw);
              in.stick = 1;
              in.sx = tx * c - tz * sn;
              in.sy = -(tx * sn + tz * c);
            } else if (near != nullptr && nb > 0.01f) {
              const float d = std::sqrt(nb), tx = (me->x - near->x) / d, tz = (me->z - near->z) / d;
              const float c = std::cos(-g.yaw), sn = std::sin(-g.yaw);
              in.stick = 1;
              in.sx = tx * c - tz * sn;
              in.sy = -(tx * sn + tz * c);
            }
          } else {
            press(kB, 4, 20);
          }
        } else if (endDisabled) {
          press(kB, 4, 20);
          {
            const float hx = g.turnX - me->x, hz = g.turnZ - me->z;
            g.retreatHome = hx * hx + hz * hz > 64.f;
            g.retreat = g.retreatHome ? 240 : 90;
          }
        } else if (mstate == 0) {
          if (g.menuSince > 20) press(kMinus, 4, 40);
        } else if (mstate == 4) {
          if (g.menuSince > 10) press(msel == want ? kA : (msel < want ? kDown : kUp), 4, 20);
        } else if (g.menuSince > 120) {
          press(menu_window_button(), 4, 40);
        }
        goto done;
      }
    } else {
      goto done;
    }
    {
      // The command menu is up although this unit still has a target (the game opens it by itself when the unit
      // can do nothing more, "Auto open"; or it was left open): the A of a lock-on would pick the entry under the
      // cursor (battles 2004 / 2006 / 2010: Situation and Stratagem opened over and over). Close it first; if the
      // game keeps opening it, the 40 s limit of the turn ends the turn through the menu.
      const void* menu = gSlgUnitSys ? rd<const void*>(gSlgUnitSys, 0x80) : nullptr;
      const int mstate = menu ? rd<int32_t>(menu, 0x4C) : 0;
      if (mstate != 0) {
        if (mstate == 4) {
          press(kB, 4, 30);
        } else if (mstate > 4) {
          press(menu_window_button(), 4, 40);
        }
        goto done;
      }
    }
    if (dist > (toPush ? 3.f : 32.f)) {  // pushing: walk to the point itself (A does not lock on to a stone body)
      float tx = (tgt->x - me->x) / dist, tz = (tgt->z - me->z) / dist;
      if (g.toExit || toGoal) {  // dist is padded there
        const float ex = tgt->x - me->x, ez = tgt->z - me->z, ed = std::sqrt(ex * ex + ez * ez) + 0.01f;
        tx = ex / ed;
        tz = ez / ed;
      }
      // the way round walls and up stairs, when the field has a grid and it connects the two
      // (the grid does not know railings and the like: 10 s on the path without getting closer, and the rest of
      // the turn is steered straight at the target with the detours below)
      if (dist < g.navBest - 2.f) {
        g.navBest = dist;
        g.navStale = 0;
      } else if (++g.navStale > 600) {
        g.navOff = true;
      }
      if (!g.navOff && nav_build(me->p, tgt->x, tgt->z, frame)) {
        nav_dir(me->x, me->z, &tx, &tz);
      }
      // stuck against something: steer 90 degrees off for a while
      const float moved = std::fabs(me->x - g.lastX) + std::fabs(me->z - g.lastZ);
      // Blocked (a wall, a platform edge, another unit; the unit can also be blocked before it ever leaves
      // MYTURN): steer off the target direction by a detour angle and follow the obstacle for a while. Blocked
      // again during a detour: turn 45 degrees further. If the last detour brought the unit no closer to its
      // target, the next one goes to the other side and lasts longer (60 -> 480 frames).
      if (dist < g.bestDist - 2.f) {
        g.bestDist = dist;
        g.improved = true;
      }
      if (g.stickRun > 2 && moved < 0.05f) {
        if (++g.stuck > 20) {
          g.stuck = 0;
          ++g.blocked;
          if (g.detour) {
            g.detourAngle += g.detourSign * 0.7854f;
          } else {
            if (!g.improved) {
              g.detourSign = -g.detourSign;
              g.detourLen = g.detourLen < 480 ? g.detourLen * 2 : 480;
            } else {
              g.detourLen = 60;
            }
            g.improved = false;
            g.detour = g.detourLen;
            g.detourAngle = g.detourSign * 1.5708f;
          }
        }
      } else if (moved >= 0.05f) {
        g.stuck = 0;
        g.blocked = 0;
      }
      if (g.detour) {
        --g.detour;
        const float ca = std::cos(g.detourAngle), sa = std::sin(g.detourAngle), ox = tx;
        tx = ox * ca - tz * sa;
        tz = ox * sa + tz * ca;
      }
      // world (tx, tz) = R(yaw) * (sx, -sy)  ->  (sx, -sy) = R(-yaw) * (tx, tz)
      const float c = std::cos(-g.yaw), s = std::sin(-g.yaw);
      const float bx = tx * c - tz * s, bz = tx * s + tz * c;
      if (frame % 45 >= 2) {
        in.stick = 1;
        in.sx = bx;
        in.sy = -bz;
      }
      g.lockTries = 0;
      // blocked in 8 successive directions without moving at all: the move gauge is empty (or the unit is boxed
      // in), nothing more to do this turn
      if (g.blocked >= 8) {
        g.giveUp = true;
        g.blocked = 0;
      }
      // Blocked twice in a row some way off the target (the aerial boss: its parts sit inside the hull, which
      // the STARs cannot enter): try a lock-on from here. The lock-on range is larger than the 32 units used
      // above; a LOCKON that turns out to be useless is given up by the LOCKON timeout.
      if (g.blocked >= 2 && g.blocked % 2 == 0 && g.stuck == 0 && g.farLocks < 3) {
        ++g.farLocks;
        in.stick = 0;
        g.pulse = 0;
        g.cooldown = 0;
        press(kA, 4, 50);
      }
    } else if (g.toExit || toGoal || toPush) {
      // (on the exit: handled by the menu branch above; at the goal: the turn is ended; pushing: nothing to press)
    } else {
      // in range: stop and lock on (A); after a few tries without LOCKON, end the turn instead
      if (g.lockTries < 4) {
        if (g.pulse == 0 && g.cooldown == 0) {
          ++g.lockTries;
        }
        press(kA, 4, 50);
      } else if (g.nSkip < 6) {
        // no lock-on on this one (the flight phase of battle 2002: an escort beside the STAR that A does not
        // take): leave it for this turn and go for the next nearest enemy
        g.skip[g.nSkip++] = tgt->p;
        g.lockTries = 0;
      } else {
        g.giveUp = true;
        g.lockTries = 0;
      }
    }
  done:
    g.lastX = me->x;
    g.lastZ = me->z;
  }

  if (g.pulse) {
    --g.pulse;
    in.buttons |= g.pulseMask;
  }
  static const bool verbose = std::getenv("SWV_AUTO_VERBOSE") != nullptr;
  if (verbose && me != nullptr && frame % 6 == 0) {
    std::fprintf(stderr, "[autov] f%u u%d %s %.1f,%.1f,%.1f btn %04x stick %d %.2f,%.2f yaw %.2f tgt-dist %.1f lockTries %u giveUp %d\n",
                 frame, me->index, sname(me->state), me->x, rd<float>(me->p, 0xC0), me->z, in.buttons, in.stick, in.sx,
                 in.sy, g.yaw, g.dbgDist, g.lockTries, g.giveUp ? 1 : 0);
  }
  g.stickWas = in.stick != 0;
  g.stickRun = in.stick ? g.stickRun + 1 : 0;
  g.lastSx = in.sx;
  g.lastSy = in.sy;
  return in;
}
}  // namespace

extern "C" void swv_autobattle_until(unsigned frame) { g_until = frame; }
extern "C" void swv_autobattle_until_myturn(void) { g_untilMyTurn = true; }
extern "C" unsigned swv_autobattle_stop_frame(void) { return g_stopFrame; }
extern "C" void swv_autobattle_quiet(unsigned from, unsigned len) {
  g_quietFrom = from;
  g_quietTo = from + len;
}

// Called once per presented frame from main.cpp (game thread, between frames).
extern "C" void swv_autobattle_step(unsigned frame, unsigned* buttons, int* stick, float* sx, float* sy) {
  SwvAutoInput in = step(frame);
  if (frame >= g_until) {
    in = SwvAutoInput{0, 0, 0.f, 0.f};
  }
  *buttons = in.buttons;
  *stick = in.stick;
  *sx = in.sx;
  *sy = in.sy;
}

// --autostart with SWV_AUTO_TITLE=N: returns 1 and the buttons to hold while the main menu is reading input
// (cursor to item N, then A); 0 while it is not (the caller's plain A presses apply).
extern "C" int swv_autotitle_step(unsigned frame, unsigned* buttons) {
  static const char* env = std::getenv("SWV_AUTO_TITLE");
  static unsigned holdUntil = 0, nextAt = 0, held = 0;
  static bool chosen = false;
  if (env == nullptr || chosen) {
    return 0;
  }
  void* m = find_main_menu();
  if (m == nullptr || rd<void*>(m, 0x3C) != reinterpret_cast<void*>(&SysMainMenu_State3)) {
    return 0;  // logos, "Press A button", the menu opening
  }
  if (rd<int32_t>(m, 0x4C) != 6 || rd<void*>(m, 0x60) == nullptr) {
    *buttons = 0;
    return 1;  // the menu is up but not reading input yet: no A either
  }
  if (std::strcmp(env, "hold") == 0) {
    *buttons = 0;  // SWV_AUTO_TITLE=hold: stay on the main menu (comparisons of the menu itself)
    return 1;
  }
  if (frame < holdUntil) {
    *buttons = held;
    return 1;
  }
  *buttons = 0;
  if (frame < nextAt) {
    return 1;
  }
  const int want = std::atoi(env), cur = rd<int32_t>(rd<void*>(m, 0x60), 0x1C);
  held = cur < want ? kDown : cur > want ? kUp : kA;
  if (held == kA) {
    std::fprintf(stderr, "[auto] f%u main menu: choosing item %d\n", frame, cur);
    chosen = true;
  }
  holdUntil = frame + 4;
  nextAt = frame + 30;
  *buttons = held;
  return 1;
}

// DEV: SWV_WALK_PROBE=log|inject (session 19, "walk"): on the free-movement map, log the host puppet and the
// stick as the game reads it, every frame:
//   [walk] f FRAME in SX SY axes RAW0 RAW1 (pad client axis 0 / 1 raw, after the game's dead zone) dir AC B0
//   (AmvPuppet +0xAC / +0xB0, the direction input the puppet uses) spd D8 pos X Z cam RX RZ FX FZ
// `inject` also plays a schedule with the injected stick (SWV_WALK_ANGLES, degrees, 0 = right, 90 = up;
// SWV_WALK_RADII; each vector is held SWV_WALK_HOLD frames (default 40), then its opposite as long, so the host
// comes back). `log` injects nothing (a real or virtual gamepad drives). Either way the autoplay's input is
// replaced on the map. Reads only.
// SWV_WALK_PROBE=vpad: the same schedule, played on an SDL virtual gamepad (vendor 1209, product 5753) inside the
// process, so the stick takes the real gamepad path (SDL, aurora's binding and dead zone, the bridge); nothing is
// created on the system. Run it with SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1 (headless: no focus) and
// SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x1209/0x5753 so that no connected controller takes part.
extern "C" void* gGnkPads[4];
namespace {
SDL_Joystick* walk_vpad() {
  static SDL_Joystick* j = nullptr;
  static bool tried = false;
  if (!tried) {
    tried = true;
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    d.vendor_id = 0x1209;
    d.product_id = 0x5753;
    d.naxes = SDL_GAMEPAD_AXIS_COUNT;
    d.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    d.name = "SWV walk probe pad";
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    j = id ? SDL_OpenJoystick(id) : nullptr;
    std::fprintf(stderr, "[walk] virtual gamepad %u %s\n", static_cast<unsigned>(id), j ? "attached" : SDL_GetError());
  }
  return j;
}
}  // namespace
extern "C" int swv_walk_probe_step(unsigned frame, unsigned* buttons, int* stick, float* sx, float* sy) {
  static const char* mode = std::getenv("SWV_WALK_PROBE");
  if (mode == nullptr) {
    return 0;
  }
  const bool vpad = std::strcmp(mode, "vpad") == 0;
  const bool inject = vpad || std::strcmp(mode, "inject") == 0;
  if (vpad) {
    walk_vpad();
  }
  void* c = reinterpret_cast<void*>(static_cast<intptr_t>(MrsGetUnit(0x1014)));
  if (c == nullptr || rd<int32_t>(c, 0x500) != 0x11 || !AmvConductor_IsControllable(c)) {
    return 0;
  }
  void* host = reinterpret_cast<void*>(static_cast<intptr_t>(AmvConductor_GetHostPuppet(c)));
  if (host == nullptr) {
    return 0;
  }
  static std::vector<float> angles, radii;
  static unsigned start = 0, hold = 40;
  static float isx = 0.f, isy = 0.f;
  if (start == 0) {
    start = frame + 60;
    auto parse = [](const char* s, std::vector<float>& v, const char* def) {
      std::string t = s ? s : def;
      for (size_t p = 0; p < t.size();) {
        size_t q = t.find(',', p);
        v.push_back(std::strtof(t.substr(p, q - p).c_str(), nullptr));
        p = q == std::string::npos ? t.size() : q + 1;
      }
    };
    parse(std::getenv("SWV_WALK_ANGLES"), angles, "0,15,30,45,60,75,90,100,135,180,225,270,315");
    parse(std::getenv("SWV_WALK_RADII"), radii, "1,0.5");
    if (const char* h = std::getenv("SWV_WALK_HOLD")) {
      hold = static_cast<unsigned>(std::atoi(h));
    }
    std::fprintf(stderr, "[walk] probe %s from frame %u: %zu angles x %zu radii, %u frames each way\n", mode, start,
                 angles.size(), radii.size(), hold);
  }
  // SWV_WALK_CIRCLE=FRAMES[:R[:SHOTEVERY]]: two turns of the stick (SWV_WALK_TOGGLE: flip map walking between them)
  static const char* circle = std::getenv("SWV_WALK_CIRCLE");
  if (inject && circle != nullptr) {
    const unsigned n = static_cast<unsigned>(std::atoi(circle));
    const char* c1 = std::strchr(circle, ':');
    const float r = c1 ? std::strtof(c1 + 1, nullptr) : 1.f;
    const char* c2 = c1 ? std::strchr(c1 + 1, ':') : nullptr;
    isx = isy = 0.f;
    if (frame >= start && n > 0 && frame < start + 2 * n) {
      if (frame == start) {
        std::fprintf(stderr, "[walk] circle: %u frames per turn, r %.2f\n", n, r);
        if (c2) {
          swv_dev_shot_burst(2 * n, static_cast<unsigned>(std::atoi(c2 + 1)));
        }
      }
      if (frame == start + n && std::getenv("SWV_WALK_TOGGLE")) {  // second turn with the other map walking
        swv_input_set_map_walk_free(!swv_input_map_walk_free());
      }
      const float a = 6.2831853f * static_cast<float>(frame - start) / static_cast<float>(n);
      isx = r * std::cos(a);
      isy = r * std::sin(a);
    } else if (frame == start + 2 * n) {
      std::fprintf(stderr, "[walk] schedule done\n");
    }
  } else if (inject) {
    isx = isy = 0.f;
    if (frame >= start) {
      const unsigned k = (frame - start) / (2 * hold + 20), ph = (frame - start) % (2 * hold + 20);
      if (k < angles.size() * radii.size()) {
        const float a = angles[k % angles.size()] * 3.14159265f / 180.f, r = radii[k / angles.size()];
        if (ph < 2 * hold) {
          const float s = ph < hold ? 1.f : -1.f;
          isx = s * r * std::cos(a);
          isy = s * r * std::sin(a);
        }
        if (ph == 0) {
          std::fprintf(stderr, "[walk] test %u angle %.1f r %.2f\n", k, angles[k % angles.size()], r);
        }
      } else if (ph == 0 && k == angles.size() * radii.size()) {
        std::fprintf(stderr, "[walk] schedule done\n");
      }
    }
  }
  const uint8_t* pad = static_cast<const uint8_t*>(gGnkPads[0]);
  const int16_t r0 = pad ? rd<int16_t>(pad, 0x70 + 0x18) : 0, r1 = pad ? rd<int16_t>(pad, 0x70 + 0x28 + 0x18) : 0;
  std::fprintf(stderr,
               "[walk] f %u in %.3f %.3f axes %d %d dir %.3f %.3f spd %.3f pos %.3f %.3f cam %.4f %.4f %.4f %.4f\n",
               frame, isx, isy, r0, r1, rd<float>(host, 0xAC), rd<float>(host, 0xB0), rd<float>(host, 0xD8),
               rd<float>(host, 0xE0), rd<float>(host, 0xE8), rd<float>(host, 0xF0), rd<float>(host, 0xF8),
               rd<float>(host, 0x100), rd<float>(host, 0x108));
  if (vpad) {
    if (SDL_Joystick* j = walk_vpad()) {
      auto ax = [](float v) { return static_cast<Sint16>(std::lround(std::fmax(-1.f, std::fmin(1.f, v)) * 32767.f)); };
      SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTX, ax(isx));
      SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTY, ax(-isy));  // SDL: down is positive
    }
  }
  *buttons = 0;  // the probe owns the input on the map (`log`, `vpad`: nothing injected, the stick is read)
  *stick = inject && !vpad ? 1 : 0;
  *sx = isx;
  *sy = isy;
  return 1;
}
