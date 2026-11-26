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
//     +0x0090  s32               unit index (the "Unit:%d" of the [SLG][State] log)
//     +0x0094  s32               character id (< 100: player side, >= 100: enemies)
//     +0x00BC  f32[4]            position (x, y, z, 1)
//     +0x0400  SlgUnitStateBase *current state task (+0x50 = state id, index into SlgUnitStateNames)
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

unsigned g_quietFrom = 0, g_quietTo = 0;
bool g_untilMyTurn = false;  // --autobattle-until-myturn: stop when a player unit is first in control ...
unsigned g_stopFrame = 0;    // ... which happened at this frame (0: not yet)
unsigned g_until = ~0u;  // --autobattle-until F: stop all automatic input from frame F  // --autobattle-quiet F:N: no automatic A presses in [F, F+N)

extern "C" {
void swv_gfx_dump_request(unsigned n);  // platform/gfx/src/gx_vertex.cpp (DEV)
extern int gGnkSequenceId;
extern void* gSlgWork;
extern void* gSlgUnitSys;
int MrsGetUnit(int id);  // the game's own unit lookup (a pure search of gMrsUnitManager)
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
  float x, z;
  short stats[8];
};

int read_units(Unit* out, int max) {
  const void* w = gSlgWork;
  if (w == nullptr) {
    return 0;
  }
  const unsigned n = rd<uint32_t>(w, 0x3B4);
  if (n > 64) {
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
  const void* dead[64] = {};  // per unit index: the unit object last seen in DESTROY (it stays in the list for a
                              // while). Events release and re-create units, and the indices are reused, so the
                              // object pointer and the character id are part of the key and an empty list clears it.
  int deadChara[64] = {};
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

}  // namespace

struct SwvAutoInput {
  unsigned buttons;
  int stick;
  float sx, sy;
};

namespace {
SwvAutoInput step(unsigned frame) {
  SwvAutoInput in{0, 0, 0.f, 0.f};
  if (g.cooldown) {
    --g.cooldown;
  }
  const int seq = gGnkSequenceId;
  Unit units[64];
  const int n = (seq >= 2000 && seq < 3000) ? read_units(units, 64) : 0;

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
    if (units[i].state == ST_DESTROY && units[i].index >= 0 && units[i].index < 64) {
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
      std::fprintf(stderr, " [%d c%d %s %.0f,%.0f hp?%d/%d/%d/%d|%d/%d/%d/%d]", units[i].index, units[i].chara,
                   sname(units[i].state), units[i].x, units[i].z, units[i].stats[0], units[i].stats[1], units[i].stats[2],
                   units[i].stats[3], units[i].stats[4], units[i].stats[5], units[i].stats[6], units[i].stats[7]);
    }
    std::fprintf(stderr, "\n");
  }

  if (me == nullptr) {
    // no player unit in control: events, messages, enemy turns, ADV text -> advance with A now and then
    g.target = -1;
    g.lastActive = -1;
    g.turnUnit = -1;  // a new turn starts with a clean slate
    g.giveUp = false;
    if (seq >= 1000 && !(frame >= g_quietFrom && frame < g_quietTo)) {  // in a game sequence (not the title/menus, which --input drives)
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
      if (camBusy && !mesBusyAdv) {
        const unsigned step = (g.camFrames / 60) % 8, t = g.camFrames % 60;
        static const unsigned kBtn[8] = {0, 0, kUp, kDown, kMinus, kPlus, kZ, kA};
        if (step < 2 && t < 30) {
          in.stick = 1;
          in.sx = step == 0 ? 1.f : 0.f;
          in.sy = step == 0 ? 0.f : 1.f;
        } else if (step >= 2 && t == 0) {
          g.pulse = 0;
          g.cooldown = 0;
          press(kBtn[step], 6, 20);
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
    float best = 1e30f;
    for (int i = 0; i < n; ++i) {
      const Unit& u = units[i];
      if (u.chara < 100 || u.state == ST_DESTROY || (u.index >= 0 && u.index < 64 && g.dead[u.index] == u.p && g.deadChara[u.index] == u.chara)) {
        continue;
      }
      const float dx = u.x - me->x, dz = u.z - me->z, d = dx * dx + dz * dz;
      if (d < best) {
        best = d;
        tgt = &u;
      }
    }
    const float dist = std::sqrt(best);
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
      if (tgt == nullptr || g.giveUp || g.sinceChange > 900) {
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
        const bool endDisabled = menu != nullptr && mstate == 4 && rd<int32_t>(menu, 0x194 + 2 * 4) != 0;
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
            if (near != nullptr && nb > 0.01f) {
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
          g.retreat = 90;
        } else if (mstate == 0) {
          if (g.menuSince > 20) press(kMinus, 4, 40);
        } else if (mstate == 4) {
          if (g.menuSince > 10) press(msel == 2 ? kA : (msel < 2 ? kDown : kUp), 4, 20);
        } else if (g.menuSince > 120) {
          press(kB, 4, 40);
        }
        goto done;
      }
    } else {
      goto done;
    }
    if (dist > 32.f) {
      float tx = (tgt->x - me->x) / dist, tz = (tgt->z - me->z) / dist;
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
    } else {
      // in range: stop and lock on (A); after a few tries without LOCKON, end the turn instead
      if (g.lockTries < 4) {
        if (g.pulse == 0 && g.cooldown == 0) {
          ++g.lockTries;
        }
        press(kA, 4, 50);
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
