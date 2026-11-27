// DEV cheats for testing (--god, --attack N; F5 / F6 toggle them while playing).
//
// The game calls swv_dev_damage from SlgUnitSys_AddDamage / SlgUnitSys_AddKill (decomp text_801AF724.cpp,
// TARGET_PC only) for every queued hit. hpChange is the HP delta of the hit (negative = damage).
//   god:    hits on player-side units (character id < 100) do 0 damage, instant kills on them are dropped
//   attack: damage dealt by a player-side unit to an enemy is multiplied by N
// Unit layout as in dev_autobattle.cpp: gSlgWork +0x228 unit list, +0x3B4 count; unit +0x90 index, +0x94 char id.
//
// Win cheat (--win-battle [TURN], F9 arms / disarms it): ends the current battle as a win through the game's own
// rules. While armed, whenever a player unit has been in control for 90 frames (MYTURN / MOVE, no event running
// or being loaded, no damage review running) it
// does what the event-script instruction slgUnitDamageInstantDeath does (decomp text_8017EEB0.cpp) to ONE living
// enemy-side unit: SlgUnitSys_AddKill(unitSys, unit, unit, 0) and battle mode 2 (gSlgWork->f10, the damage
// review: camera on the unit, DESTROY, pull-out). The stage's event scripts then see the same state as after a
// kill by an attack and run their own phase changes and the ending. One unit per review: a boss's parts become
// targets one after the other as in play (its body joins the enemy side when the parts are gone), and several
// linked units in DESTROY at once is a state the game never produces. Only units in the area (field) the player's
// unit is in are destroyed; in a battle with several areas the player still has to AreaMove to the next one, as
// in play (the autoplay does). With TURN, nothing is done before the
// stage's global turn counter (gSlgFlag->f14, slgSysGetGlobalTurnNum) reaches TURN in the current phase.
#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" {
extern void* gSlgWork;
extern void* gSlgMain;
extern void* gSlgFlag;
extern void* gSlgUnitSys;
extern int gGnkSequenceId;
void* SlgUnitSys_AddKill(void* unitSys, int attacker, int target, float f);  // decomp text_801AF724.cpp
int MrsGetUnit(int id);
int g_swvDevWin = 0;      // armed
int g_swvDevWinTurn = 0;  // not before this global turn number
int g_swvDevGod = 0;
float g_swvDevAttack = 1.0f;

static int chara_of(int unitIndex) {
  const uint8_t* w = static_cast<const uint8_t*>(gSlgWork);
  if (w == nullptr) {
    return -1;
  }
  uint32_t n;
  std::memcpy(&n, w + 0x3B4, 4);
  if (n > 256) {
    return -1;
  }
  for (uint32_t i = 0; i < n; ++i) {
    const uint8_t* u;
    std::memcpy(&u, w + 0x228 + i * 4, 4);
    if (u == nullptr) {
      continue;
    }
    int32_t idx, chara;
    std::memcpy(&idx, u + 0x90, 4);
    std::memcpy(&chara, u + 0x94, 4);
    if (idx == unitIndex) {
      return chara;
    }
  }
  return -1;
}

float swv_dev_damage(int attacker, int target, float hpChange, int kill) {
  if (hpChange >= 0.0f || (!g_swvDevGod && g_swvDevAttack == 1.0f)) {
    return hpChange;
  }
  const int ca = chara_of(attacker), ct = chara_of(target);
  const bool playerTarget = ct >= 0 && ct < 100;
  const bool playerAttacker = ca >= 0 && ca < 100;
  float out = hpChange;
  if (playerTarget) {
    out = g_swvDevGod ? 0.0f : hpChange;
  } else if (!kill && playerAttacker && ct >= 100) {
    out = hpChange * g_swvDevAttack;
  }
  if (out != hpChange) {
    std::fprintf(stderr, "[cheat] %s: char %d -> char %d, HP change %g -> %g\n", kill ? "kill" : "hit", ca, ct, hpChange, out);
  }
  return out;
}

void swv_dev_cheat_toggle(int which) {
  if (which == 0) {
    g_swvDevGod = !g_swvDevGod;
    std::fprintf(stderr, "[cheat] god mode %s\n", g_swvDevGod ? "ON" : "off");
  } else {
    g_swvDevAttack = g_swvDevAttack == 1.0f ? 10.0f : 1.0f;
    std::fprintf(stderr, "[cheat] attack x%g\n", g_swvDevAttack);
  }
}

// Called once per presented frame on the game thread (main.cpp on_present), i.e. between two game frames.
void swv_dev_win_step(unsigned frame) {
  static unsigned s_next = 0;
  static int s_seq = 0, s_kills = 0;
  if (!g_swvDevWin || gSlgWork == nullptr || gSlgMain == nullptr || gSlgFlag == nullptr || frame < s_next) {
    return;
  }
  const uint8_t* w = static_cast<const uint8_t*>(gSlgWork);
  int32_t ev, ev2, mode, turn;
  uint32_t n;
  std::memcpy(&ev, w + 4, 4);
  std::memcpy(&ev2, w + 8, 4);
  std::memcpy(&mode, w + 0x10, 4);
  std::memcpy(&n, w + 0x3B4, 4);
  std::memcpy(&turn, static_cast<const uint8_t*>(gSlgFlag) + 0x14, 4);
  // gSlgMain->f98 is the event system; its f64 is set from slgSysExecEvent until that event has ended, which
  // includes the time its script and cut-in files load (gSlgWork->f4 is only set once the event runs).
  const uint8_t* event;
  std::memcpy(&event, static_cast<const uint8_t*>(gSlgMain) + 0x98, 4);
  int32_t evExec = 0;
  if (event != nullptr) {
    std::memcpy(&evExec, event + 0x64, 4);
  }
  static unsigned s_idle = 0;  // frames in a row the battle has been waiting for the player
  if (ev || ev2 || evExec || mode || n > 256) {
    s_idle = 0;
    return;
  }
  if (turn < g_swvDevWinTurn) {
    return;
  }
  if (const int msg = MrsGetUnit(0x1000)) {  // a message window is printing / waiting for A
    uint32_t fl;
    std::memcpy(&fl, reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(msg)) + 4, 4);
    if (fl & 0x80000000u) {
      return;
    }
  }
  bool control = false;
  int field = -1, target = -1, targetChar = 0, left = 0;
  const uint8_t* units[256];
  for (uint32_t i = 0; i < n; ++i) {
    std::memcpy(&units[i], w + 0x228 + i * 4, 4);
    const uint8_t* u = units[i];
    if (u == nullptr) {
      continue;
    }
    int32_t side, st = -1;
    const uint8_t* state;
    std::memcpy(&side, u + 0x48, 4);
    std::memcpy(&state, u + 0x400, 4);
    if (state) {
      std::memcpy(&st, state + 0x50, 4);
    }
    if (side == 0 && (st == 6 || st == 7)) {  // MYTURN_STAY / MOVE
      control = true;
      std::memcpy(&field, u + 0x454, 4);
    }
  }
  if (!control) {
    s_idle = 0;
    return;
  }
  if (++s_idle < 90) {  // the stage script gets time to start the event a kill has triggered
    return;
  }
  // The turn menu (gSlgUnitSys->f80, state +0x4C) must be closed: an event that starts behind an open menu
  // cannot be answered (seen: battle 2012 sat on a message window with the menu up).
  if (gSlgUnitSys != nullptr) {
    const uint8_t* menu;
    std::memcpy(&menu, static_cast<const uint8_t*>(gSlgUnitSys) + 0x80, 4);
    int32_t mstate = 0;
    if (menu != nullptr) {
      std::memcpy(&mstate, menu + 0x4C, 4);
    }
    if (mstate != 0) {
      s_idle = 0;
      return;
    }
  }
  {
    left = 0;
    for (uint32_t i = 0; i < n; ++i) {
      const uint8_t* u = units[i];
      if (u == nullptr) {
        continue;
      }
      int32_t side, idx, chara, f;
      uint32_t ac, a4;
      std::memcpy(&side, u + 0x48, 4);
      std::memcpy(&idx, u + 0x90, 4);
      std::memcpy(&chara, u + 0x94, 4);
      std::memcpy(&f, u + 0x454, 4);
      std::memcpy(&ac, u + 0xAC, 4);
      std::memcpy(&a4, u + 0xA4, 4);
      if (side != 1 || (ac & 0x40) || (a4 & 0x8000)) {  // not an enemy / destroyed / a hit already queued
        continue;
      }
      ++left;
      // Only in the field the player's unit is in: a unit destroyed in another field never leaves DESTROY (the
      // review waits for ever; seen in battles 2002, 2004, 2005). Play cannot do that either: move to the next
      // area (AreaMove), the cheat goes on there.
      if (target < 0 && f == field) {
        target = idx;
        targetChar = chara;
      }
    }
  }
  if (target < 0) {
    static int s_toldField = -1, s_toldLeft = -1;
    if (left > 0 && (field != s_toldField || left != s_toldLeft)) {
      s_toldField = field;
      s_toldLeft = left;
      std::fprintf(stderr, "[cheat] win: no enemy in area %d, %d in other areas: move there (AreaMove)\n", field, left);
    }
    return;
  }
  if (gGnkSequenceId != s_seq) {
    s_seq = gGnkSequenceId;
    s_kills = 0;
  }
  void* unitSys;
  std::memcpy(&unitSys, static_cast<const uint8_t*>(gSlgMain) + 0x88, 4);
  if (unitSys == nullptr || SlgUnitSys_AddKill(unitSys, target, target, 0.0f) == nullptr) {
    return;
  }
  const int32_t two = 2;
  std::memcpy(static_cast<uint8_t*>(gSlgWork) + 0x10, &two, 4);
  std::fprintf(stderr, "[cheat] win: f%u battle %d turn %d: destroying unit %d (char %d), kill %d, %d enemies were left\n",
               frame, gGnkSequenceId, turn, target, targetChar, ++s_kills, left);
  s_next = frame + 30;
  s_idle = 0;
}

void swv_dev_win_toggle(void) {
  g_swvDevWin = !g_swvDevWin;
  g_swvDevWinTurn = 0;
  std::fprintf(stderr, "[cheat] win battle %s\n", g_swvDevWin ? "ARMED: enemies are destroyed one by one while you are in control" : "off");
}
}
