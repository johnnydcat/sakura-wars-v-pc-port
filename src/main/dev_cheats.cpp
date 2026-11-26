// DEV cheats for testing (--god, --attack N; F5 / F6 toggle them while playing).
//
// The game calls swv_dev_damage from SlgUnitSys_AddDamage / SlgUnitSys_AddKill (decomp text_801AF724.cpp,
// TARGET_PC only) for every queued hit. hpChange is the HP delta of the hit (negative = damage).
//   god:    hits on player-side units (character id < 100) do 0 damage, instant kills on them are dropped
//   attack: damage dealt by a player-side unit to an enemy is multiplied by N
// Unit layout as in dev_autobattle.cpp: gSlgWork +0x228 unit list, +0x3B4 count; unit +0x90 index, +0x94 char id.
#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" {
extern void* gSlgWork;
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
}
