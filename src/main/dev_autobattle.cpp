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
//   SlgUnit
//     +0x070..0x07E s16[8]      stat block (logged; HP candidates)
//     +0x0090  s32               unit index (the "Unit:%d" of the [SLG][State] log)
//     +0x0094  s32               character id (< 100: player side, >= 100: enemies)
//     +0x00BC  f32[4]            position (x, y, z, 1)
//     +0x0400  SlgUnitStateBase *current state task (+0x50 = state id, index into SlgUnitStateNames)
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

unsigned g_quietFrom = 0, g_quietTo = 0;
unsigned g_until = ~0u;  // --autobattle-until F: stop all automatic input from frame F  // --autobattle-quiet F:N: no automatic A presses in [F, F+N)

extern "C" {
extern int gGnkSequenceId;
extern void* gSlgWork;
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

constexpr unsigned kA = 0x0800, kB = 0x0400, kDown = 0x0004, kPlus = 0x0010, kMinus = 0x1000;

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
  bool dead[64] = {};       // unit indices seen in DESTROY (they stay in the list for a while)
  int lastSeq = -1;      // this turn: stop attacking and end the turn (a lock-on that does not resolve)
  int turnUnit = -1;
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
  if (n && g.stickWas) {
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
  for (int i = 0; i < n; ++i) {
    if (units[i].state == ST_DESTROY && units[i].index >= 0 && units[i].index < 64) {
      g.dead[units[i].index] = true;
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

  if (frame % 120 == 0 && n) {
    std::fprintf(stderr, "[auto] f%u seq %d yaw %.2f active %d:", frame, seq, g.yaw, me ? me->index : -1);
    for (int i = 0; i < n; ++i) {
      std::fprintf(stderr, " [%d c%d %s %.0f,%.0f hp?%d/%d/%d/%d]", units[i].index, units[i].chara, sname(units[i].state),
                   units[i].x, units[i].z, units[i].stats[0], units[i].stats[1], units[i].stats[2], units[i].stats[3]);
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
      press(kA, 4, 40);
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
      if (u.chara < 100 || u.state == ST_DESTROY || (u.index >= 0 && u.index < 64 && g.dead[u.index])) {
        continue;
      }
      const float dx = u.x - me->x, dz = u.z - me->z, d = dx * dx + dz * dz;
      if (d < best) {
        best = d;
        tgt = &u;
      }
    }
    const float dist = std::sqrt(best);
    if (me->index != g.turnUnit) {
      g.turnUnit = me->index;
      g.giveUp = false;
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
        const unsigned t = g.sinceChange % 150;
        if (t == 10) press(kMinus, 4, 10);
        else if (t == 70) press(kDown, 4, 10);
        else if (t == 100) press(kA, 4, 10);
        goto done;
      }
    } else {
      goto done;
    }
    if (dist > 32.f) {
      float tx = (tgt->x - me->x) / dist, tz = (tgt->z - me->z) / dist;
      // stuck against something: steer 90 degrees off for a while
      const float moved = std::fabs(me->x - g.lastX) + std::fabs(me->z - g.lastZ);
      if (me->state == ST_MOVE && moved < 0.05f) {
        if (++g.stuck > 20) {
          g.detour = 60;
          g.stuck = 0;
        }
      } else {
        g.stuck = 0;
      }
      if (g.detour) {
        --g.detour;
        const float ox = tx;
        tx = -tz;
        tz = ox;
      }
      // world (tx, tz) = R(yaw) * (sx, -sy)  ->  (sx, -sy) = R(-yaw) * (tx, tz)
      const float c = std::cos(-g.yaw), s = std::sin(-g.yaw);
      const float bx = tx * c - tz * s, bz = tx * s + tz * c;
      in.stick = 1;
      in.sx = bx;
      in.sy = -bz;
      g.lockTries = 0;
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
  g.stickWas = in.stick != 0;
  g.lastSx = in.sx;
  g.lastSy = in.sy;
  return in;
}
}  // namespace

extern "C" void swv_autobattle_until(unsigned frame) { g_until = frame; }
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
