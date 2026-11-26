// sakurawars5: the PC entry point (workstream G). See docs/bringup.md and platform_spec.md section 9.
//
// Boot order (swv/platform.h):
//   swv_mem_init (constructor(101) in platform/rvl; called again here, idempotent)
//   swv_os_init                      adopt this thread as the Wii main thread
//   data root                        --data DIR, $SWV_DATA, sakurawars5.ini (data=...), build default
//   aurora_initialize                emulateXfb = true, vsync = false, GX worker thread, no aurora MEM1/MEM2
//   swv_gfx_init                     first frame, GX thread, VI clock
//   swv_set_dcflush_hook(swv_gfx_invalidate_range)
//   swv_audio_init                   SDL3 stream mixing nw4r::snd + CRI (swv_cri_audio_pull)
//   swv_game_main(1, {"main.dol"})   the game's own main (Wii-like argc: SysGetRootDir reads argv[2] if argc > 2)
//
// Shutdown: window close -> swv_gfx exit callback -> the game's power callback (swv_os_press_power) ->
// GnkCheckShutdown -> OSShutdownSystem -> our exit handler -> swv_cri_server_stop, swv_audio_shutdown,
// aurora_shutdown, exit.
//
// Options for automated runs:
//   --frames N            exit after N presented frames
//   --screenshot F:PATH   save the window after presented frame F (repeatable; ImageMagick `import`)
//   --screenshot-every N:DIR[:FROM]  save DIR/frame_NNNNN.png every N frames (from frame FROM on: a screenshot
//                         costs time, and scripted --input frames drift when a run is slowed down before them)
//   --input F:BUTTONS[:LEN]  hold Wii Remote buttons (hex KPAD mask or names a,b,1,2,plus,minus,home,up,down,
//                         left,right) from frame F for LEN frames (default 6); repeatable
//   --input-every F:N:BUTTONS[:LEN]  from frame F, hold BUTTONS for LEN frames every N frames; repeatable
//   --key F:NAME[:LEN]    press keyboard key NAME (SDL scancode name, e.g. W, A, S, D = Nunchuk stick) from frame F
//                         for LEN frames (default 6), sent as SDL key events through aurora's bindings; repeatable
//   --autobattle          DEV: play SLG battles (steer to the nearest enemy, attack, end turn) and press A through
//                         story text; input only, see src/main/dev_autobattle.cpp
//   --autobattle-until F  DEV: --autobattle stops feeding input from frame F
//   --autobattle-quiet F:N  DEV: no automatic A presses in frames [F, F+N)
//   --autobattle-until-myturn  DEV: --autobattle stops feeding input once a player unit is in control for the
//                         first time (MYTURN / MOVE / LOCKON, no message window). Frame numbers of 1000000 and
//                         more in --input, --key, --frames and the FROM of --screenshot-every then count from
//                         that frame (1000120 = 120 frames later), since its number differs from run to run.
//   --god                 DEV: player units take no damage in battles (F5 toggles while playing)
//   --attack MULT         DEV: damage dealt by player units is multiplied by MULT (F6 toggles x10)
//                         also: F7 toggles 4x fast-forward, F8 saves a screenshot to the current directory
//   --sequence N          DEV: New Game starts game sequence N (e.g. 2001 = first SLG battle) instead of 1010
//   --window WxH          DEV: initial window size (default 640x480); the 4:3 picture is letterboxed/pillarboxed
//   --null                Dawn Null backend (no window output)
//   --fast                no frame limiter (VIWaitForRetrace returns at once)
//   --fast-from F[:HZ]    DEV: from frame F on, run at HZ frames per second (default 0 = no limiter): a
//                         frame-scheduled --input start, then a faster state-driven --autobattle run. Movies and
//                         voices still take real time, so unlimited mostly spins; 300 works well.
//   --autostart [HZ]      DEV: New Game without frame-scheduled input: the logos/attract pass count as seen
//                         (lbl_8056FEE8), A every 90 frames until a game sequence (>= 1000) runs and --sequence
//                         has switched; from then on HZ frames per second (omitted: unchanged)
// Environment: SWV_DATA (data root), SWV_TRACE (comma list of trace channels, see swv_trace.h).
// DEV (not Windows): SIGUSR1 dumps the GX state of the next two presented frames (as SWV_DUMP_PRIMS does).
#include <aurora/aurora.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_video.h>

#include "swv/cri.h"
#include "swv/gfx.h"
#include "swv/platform.h"
#include "swv/rvl.h"
#include "swv/snd.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>  // _exit
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#else
#include <unistd.h>
#endif

extern "C" int swv_game_main(int argc, char** argv);
extern "C" int swv_gfx_dump_was_frame(unsigned presented);  // platform/gfx/src/gx_vertex.cpp (DEV)
extern "C" void swv_gfx_dump_request(unsigned n);           // platform/gfx/src/gx_vertex.cpp (DEV)
extern "C" void swv_input_inject(unsigned hold_mask);  // platform/gfx/src/input.cpp

#ifndef SWV_DEFAULT_DATA_ROOT
#define SWV_DEFAULT_DATA_ROOT ""
#endif

namespace {
struct Shot {
  unsigned frame;
  std::string path;
};
struct Press {
  unsigned frame;
  unsigned mask;
  unsigned len;
};
struct Repeat {
  unsigned from, every, mask, len;
};
std::vector<Repeat> g_repeats;
// DEV OPTION --sequence N: after New Game has started the first ADV sequence (1010, "Adv # 1 - 0"), switch to game
// sequence N (GnkSequenceTable in the decomp's text_8000B448.c: 2001.. = SLG battles "Slg 00"..), as an ADV script
// does before a battle. New Game's initialisation (flags, trust, play time) has run by then.
int g_devSequence = 0;
// DEV --autobattle (src/main/dev_autobattle.cpp): input-only autoplay for automated bring-up runs
bool g_autobattle = false;
extern "C" void swv_autobattle_quiet(unsigned from, unsigned len);
extern "C" void swv_autobattle_until(unsigned frame);
extern "C" void swv_autobattle_until_myturn(void);
extern "C" unsigned swv_autobattle_stop_frame(void);
// Frame numbers >= kRelBase are relative to the frame --autobattle-until-myturn stopped at (never, before that).
constexpr unsigned kRelBase = 1000000;
unsigned abs_frame(unsigned f) {
  if (f < kRelBase) {
    return f;
  }
  const unsigned stop = swv_autobattle_stop_frame();
  return stop ? stop + (f - kRelBase) : ~0u - 100000;
}
extern "C" void swv_autobattle_step(unsigned frame, unsigned* buttons, int* stick, float* sx, float* sy);
extern "C" void swv_input_inject_stick(int active, float x, float y);  // platform/gfx/src/input.cpp
std::vector<Shot> g_shots;
std::vector<Press> g_presses;
struct KeyPress {
  unsigned frame;
  SDL_Scancode code;
  unsigned len;
};
std::vector<KeyPress> g_keys;  // --key: keyboard events (the stick has no KPAD button mask)
unsigned g_shotEvery = 0, g_shotFrom = 0;
std::string g_shotDir;
unsigned g_maxFrames = 0;
bool g_null = false;
unsigned g_windowW = 640, g_windowH = 480;  // DEV --window WxH: initial window size
std::atomic<bool> g_shuttingDown{false};

bool is_dir(const std::string& p) {
  struct stat st;
  return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::string exe_dir() {
  char buf[4096];
#ifdef _WIN32
  const DWORD n = GetModuleFileNameA(nullptr, buf, sizeof buf);
  if (n == 0 || n >= sizeof buf) {
    return ".";
  }
  buf[n] = 0;
  std::string s = buf;
  const auto slash = s.find_last_of("/\\");
#else
  const ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
  if (n <= 0) {
    return ".";
  }
  buf[n] = 0;
  std::string s = buf;
  const auto slash = s.rfind('/');
#endif
  return slash == std::string::npos ? "." : s.substr(0, slash);
}

// sakurawars5.ini next to the executable or in the working directory: `data=/path/to/files`
std::string config_data_root() {
  for (const std::string& path : {std::string("sakurawars5.ini"), exe_dir() + "/sakurawars5.ini"}) {
    FILE* f = std::fopen(path.c_str(), "r");
    if (!f) {
      continue;
    }
    char line[4096];
    std::string out;
    while (std::fgets(line, sizeof line, f)) {
      std::string l = line;
      while (!l.empty() && (l.back() == '\n' || l.back() == '\r' || l.back() == ' ')) {
        l.pop_back();
      }
      if (l.rfind("data=", 0) == 0) {
        out = l.substr(5);
      }
    }
    std::fclose(f);
    if (!out.empty()) {
      return out;
    }
  }
  return {};
}

unsigned parse_buttons(const std::string& s) {
  // KPAD (Wii Remote core) button bits
  struct {
    const char* n;
    unsigned m;
  } names[] = {{"left", 0x0001}, {"right", 0x0002}, {"down", 0x0004}, {"up", 0x0008}, {"plus", 0x0010},
               {"2", 0x0100},    {"1", 0x0200},     {"b", 0x0400},    {"a", 0x0800},  {"minus", 0x1000},
               {"z", 0x2000},    {"c", 0x4000},     {"home", 0x8000}};
  if (s.rfind("0x", 0) == 0) {
    return static_cast<unsigned>(std::strtoul(s.c_str(), nullptr, 16));
  }
  unsigned m = 0;
  size_t p = 0;
  while (p <= s.size()) {
    size_t q = s.find('+', p);
    if (q == std::string::npos) {
      q = s.size();
    }
    const std::string tok = s.substr(p, q - p);
    for (const auto& n : names) {
      if (tok == n.n) {
        m |= n.m;
      }
    }
    p = q + 1;
  }
  return m;
}

void shutdown_platform() {
  if (g_shuttingDown.exchange(true)) {
    return;
  }
  std::fflush(stdout);
  swv_cri_server_stop();
  swv_audio_shutdown();
}

[[noreturn]] void exit_now(int code) {
  shutdown_platform();
  std::fflush(stdout);
  std::fflush(stderr);
  // No aurora_shutdown / static destructors: other Wii threads may still be parked in the scheduler and the
  // game never returns from main on the Wii. _exit avoids running destructors under their feet.
  _exit(code);
}

void on_exit_handler(int kind, unsigned arg) {
  std::fprintf(stderr, "[boot] game exit request kind=%d arg=%u\n", kind, arg);
  exit_now(0);
}

void on_window_close() {
  std::fprintf(stderr, "[boot] window closed: pressing the power button\n");
  swv_os_press_power();
}

void screenshot(unsigned frame, const std::string& path) {
  if (g_null) {
    return;
  }
  SDL_Window* w = aurora_get_window();
  const Sint64 xid = SDL_GetNumberProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
  if (!xid) {
    std::fprintf(stderr, "[boot] screenshot: no X11 window\n");
    return;
  }
  char cmd[4096];
  std::snprintf(cmd, sizeof cmd, "import -window 0x%llx '%s' 2>/dev/null", (unsigned long long)xid, path.c_str());
  const int rc = std::system(cmd);
  std::fprintf(stderr, "[boot] screenshot frame %u -> %s (%s)\n", frame, path.c_str(), rc == 0 ? "ok" : "FAILED");
}

// DEV cheats (src/main/dev_cheats.cpp) and hotkeys: F5 god mode, F6 attack x10, F7 fast-forward, F8 screenshot
extern "C" int g_swvDevGod;
extern "C" float g_swvDevAttack;
extern "C" void swv_dev_cheat_toggle(int which);
void dev_hotkeys() {
  static bool was[4] = {};
  static bool ff = false;
  static unsigned shotNo = 0;
  const bool* keys = g_null ? nullptr : SDL_GetKeyboardState(nullptr);
  if (keys == nullptr) {
    return;
  }
  const SDL_Scancode code[4] = {SDL_SCANCODE_F5, SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F8};
  for (int i = 0; i < 4; ++i) {
    const bool down = keys[code[i]];
    if (down && !was[i]) {
      if (i < 2) {
        swv_dev_cheat_toggle(i);
      } else if (i == 2) {
        ff = !ff;
        swv_gfx_set_retrace_rate(ff ? 240.0 : 59.94);
        std::fprintf(stderr, "[cheat] fast-forward %s\n", ff ? "ON (4x)" : "off");
      } else {
        char p[64];
        std::snprintf(p, sizeof p, "sakurawars5_%03u.png", shotNo++);
        screenshot(0, p);
      }
    }
    was[i] = down;
  }
}

extern "C" int gGnkSequenceId;
extern "C" void GnkSetNextSequence(int);
extern "C" void GnkChangeSequence(void);
unsigned g_fastFrom = 0;  // DEV --fast-from F[:HZ]
double g_fastHz = 0.0;
#ifndef _WIN32
// DEV: `kill -USR1 PID` dumps the GX state of the next 2 presented frames (like SWV_DUMP_PRIMS) and, with
// --screenshot-every, saves them as dump_NNNNN.png: for scenes whose frame number is not known in advance.
volatile std::sig_atomic_t g_dumpSignal = 0;
void on_dump_signal(int) { g_dumpSignal = 1; }
#endif
// DEV: a burst of screenshots (DIR/burst_NNNNNN.png, every EVERY-th frame for N frames), requested by the autoplay
// at moments whose frame numbers are not known in advance (SWV_AUTO_AMV_SHOTS: the walks on the free-movement map)
unsigned g_burstLeft = 0, g_burstEvery = 1;
extern "C" void swv_dev_shot_burst(unsigned n, unsigned every) {
  g_burstLeft = n;
  g_burstEvery = every ? every : 1;
}
bool g_autostart = false;      // DEV --autostart [HZ]
double g_autostartHz = -1.0;
extern "C" int lbl_8056FEE8;   // decomp text_800DCA10.cpp: the logos have been shown once (A / + may skip)
void on_present(unsigned frame) {
#ifndef _WIN32
  if (g_dumpSignal) {
    g_dumpSignal = 0;
    std::fprintf(stderr, "[boot] SIGUSR1: dumping GX state from frame %u\n", frame);
    swv_gfx_dump_request(2);
  }
#endif
  // DEV --sequence: let New Game's first ADV sequence (1010) start, then switch from it the way an ADV script
  // hands over to a battle (soft change, the ADV memory layout stays: the SLG sequences carry none of their own).
  static unsigned s_advFrames = 0;
  if (g_devSequence && gGnkSequenceId == 1010 && ++s_advFrames == 120) {
    std::fprintf(stderr, "[boot] dev --sequence: switching from ADV 1010 to sequence %d\n", g_devSequence);
    GnkSetNextSequence(g_devSequence);
    GnkChangeSequence();
    g_devSequence = 0;
  }
  if (g_fastFrom && frame == g_fastFrom) {
    swv_gfx_set_retrace_rate(g_fastHz);  // DEV --fast-from: HZ frames per second (0: no limiter) from here on
  }
  for (const auto& s : g_shots) {
    if (s.frame == frame) {
      screenshot(frame, s.path);
    }
  }
  if (!g_shotDir.empty() && swv_gfx_dump_was_frame(frame)) {  // DEV: frames dumped by swv_gfx_dump_request
    char p[64];
    std::snprintf(p, sizeof p, "/dump_%05u.png", frame);
    screenshot(frame, g_shotDir + p);
  }
  if (g_burstLeft && !g_shotDir.empty()) {
    if (--g_burstLeft % g_burstEvery == 0) {
      char p[64];
      std::snprintf(p, sizeof p, "/burst_%06u.png", frame);
      screenshot(frame, g_shotDir + p);
    }
  }
  if (g_shotEvery && frame >= abs_frame(g_shotFrom) && frame % g_shotEvery == 0) {
    char p[64];
    std::snprintf(p, sizeof p, "/frame_%05u.png", frame);
    screenshot(frame, g_shotDir + p);
  }
  dev_hotkeys();
  unsigned hold = 0;
  for (const auto& p : g_presses) {
    if (frame >= abs_frame(p.frame) && frame < abs_frame(p.frame) + p.len) {
      hold |= p.mask;
    }
  }
  for (const auto& r : g_repeats) {
    if (frame >= r.from && (frame - r.from) % r.every < r.len) {
      hold |= r.mask;
    }
  }
  if (g_autobattle) {
    unsigned b = 0;
    int st = 0;
    float sx = 0.f, sy = 0.f;
    swv_autobattle_step(frame, &b, &st, &sx, &sy);
    hold |= b;
    swv_input_inject_stick(st, sx, sy);
  }
  if (g_autostart) {
    lbl_8056FEE8 = 1;
    if (gGnkSequenceId < 1000) {
      if (frame > 300 && frame % 90 < 6) {
        hold |= 0x0800;  // A
      }
    } else if (!g_devSequence) {
      g_autostart = false;
      std::fprintf(stderr, "[boot] dev --autostart: game sequence %d reached at frame %u\n", gGnkSequenceId, frame);
      if (g_autostartHz >= 0.0) {
        swv_gfx_set_retrace_rate(g_autostartHz);
      }
    }
  }
  swv_input_inject(hold);
  for (const auto& k : g_keys) {
    const unsigned kf = abs_frame(k.frame);
    if (frame == kf || frame == kf + k.len) {
      SDL_Event e{};
      e.type = frame == kf ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
      e.key.scancode = k.code;
      e.key.key = SDL_GetKeyFromScancode(k.code, SDL_KMOD_NONE, false);
      e.key.down = frame == kf;
      e.key.windowID = SDL_GetWindowID(aurora_get_window());
      SDL_PushEvent(&e);
    }
  }
  if (frame % 600 == 0) {
    SwvGfxStats st;
    swv_gfx_get_stats(&st);
    static auto t0 = std::chrono::steady_clock::now();
    static double last = 0;
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::fprintf(stderr, "[boot] frame %u (%.1f s, %.1f fps): prims %u (forced %u), fifo dropped %u\n", frame, now,
                 last > 0 ? 600.0 / (now - last) : 0.0, st.prims, st.prims_forced, st.fifo_dropped);
    last = now;
  }
  if (g_maxFrames && frame >= abs_frame(g_maxFrames)) {
    std::fprintf(stderr, "[boot] --frames %u reached: exiting\n", g_maxFrames);
    exit_now(0);
  }
}

void usage() {
  std::fprintf(stderr,
               "usage: sakurawars5 [--data DIR] [--frames N] [--screenshot F:PATH]... [--screenshot-every N:DIR[:FROM]]\n"
               "                   [--input F:BUTTONS[:LEN]]... [--input-every F:N:BUTTONS[:LEN]]... [--key F:NAME[:LEN]]... [--autobattle] [--autobattle-until-myturn] [--sequence N] [--god] [--attack MULT] [--window WxH] [--null] [--fast] [--fast-from F[:HZ]] [--lang N] [--save DIR]\n"
               "  DIR is the disc's files/ directory (the one that contains DISK1/).\n");
}
} // namespace

int main(int argc, char** argv) {
  // 1. memory map (normally already done by the constructor in platform/rvl/src/mem_map.cpp)
  if (swv_mem_init() != 0) {
    std::fprintf(stderr, "[boot] cannot map MEM1/MEM2 at 0x80000000/0x90000000\n");
    return 1;
  }
  // 2. OS: this thread becomes the Wii main thread
  swv_os_init();

  std::string data;
  bool fast = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) {
        usage();
        std::exit(2);
      }
      return argv[++i];
    };
    if (a == "--data") {
      data = next();
    } else if (a == "--frames") {
      g_maxFrames = static_cast<unsigned>(std::atoi(next().c_str()));
    } else if (a == "--screenshot") {
      const std::string v = next();
      const auto c = v.find(':');
      if (c == std::string::npos) {
        usage();
        return 2;
      }
      g_shots.push_back({static_cast<unsigned>(std::atoi(v.substr(0, c).c_str())), v.substr(c + 1)});
    } else if (a == "--screenshot-every") {
      const std::string v = next();
      const auto c = v.find(':');
      if (c == std::string::npos) {
        usage();
        return 2;
      }
      g_shotEvery = static_cast<unsigned>(std::atoi(v.substr(0, c).c_str()));
      g_shotDir = v.substr(c + 1);
      const auto c2 = g_shotDir.rfind(':');  // optional :FROM
      if (c2 != std::string::npos && c2 + 1 < g_shotDir.size() &&
          g_shotDir.find_first_not_of("0123456789", c2 + 1) == std::string::npos) {
        g_shotFrom = static_cast<unsigned>(std::atoi(g_shotDir.substr(c2 + 1).c_str()));
        g_shotDir.resize(c2);
      }
    } else if (a == "--input") {
      const std::string v = next();
      const auto c1 = v.find(':');
      if (c1 == std::string::npos) {
        usage();
        return 2;
      }
      const auto c2 = v.find(':', c1 + 1);
      Press p{static_cast<unsigned>(std::atoi(v.substr(0, c1).c_str())),
              parse_buttons(v.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1)),
              c2 == std::string::npos ? 6u : static_cast<unsigned>(std::atoi(v.substr(c2 + 1).c_str()))};
      g_presses.push_back(p);
    } else if (a == "--key") {
      const std::string v = next();
      const auto c1 = v.find(':');
      const auto c2 = c1 == std::string::npos ? std::string::npos : v.find(':', c1 + 1);
      const SDL_Scancode code =
          c1 == std::string::npos ? SDL_SCANCODE_UNKNOWN
                                  : SDL_GetScancodeFromName(v.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1).c_str());
      if (code == SDL_SCANCODE_UNKNOWN) {
        usage();
        return 2;
      }
      g_keys.push_back({static_cast<unsigned>(std::atoi(v.substr(0, c1).c_str())), code,
                        c2 == std::string::npos ? 6u : static_cast<unsigned>(std::atoi(v.substr(c2 + 1).c_str()))});
    } else if (a == "--input-every") {
      // --input-every F:N:BUTTONS[:LEN]: from frame F, press BUTTONS every N frames for LEN frames (default 6)
      const std::string v = next();
      const auto c1 = v.find(':');
      const auto c2 = c1 == std::string::npos ? std::string::npos : v.find(':', c1 + 1);
      if (c2 == std::string::npos) {
        usage();
        return 2;
      }
      const auto c3 = v.find(':', c2 + 1);
      Repeat r{static_cast<unsigned>(std::atoi(v.substr(0, c1).c_str())),
               static_cast<unsigned>(std::atoi(v.substr(c1 + 1, c2 - c1 - 1).c_str())),
               parse_buttons(v.substr(c2 + 1, c3 == std::string::npos ? std::string::npos : c3 - c2 - 1)),
               c3 == std::string::npos ? 6u : static_cast<unsigned>(std::atoi(v.substr(c3 + 1).c_str()))};
      if (r.every == 0) {
        usage();
        return 2;
      }
      g_repeats.push_back(r);
    } else if (a == "--sequence") {
      g_devSequence = std::atoi(next().c_str());
    } else if (a == "--window") {
      const std::string v = next();
      const auto x = v.find('x');
      if (x == std::string::npos || std::atoi(v.c_str()) <= 0 || std::atoi(v.substr(x + 1).c_str()) <= 0) {
        usage();
        return 2;
      }
      g_windowW = static_cast<unsigned>(std::atoi(v.c_str()));
      g_windowH = static_cast<unsigned>(std::atoi(v.substr(x + 1).c_str()));
    } else if (a == "--null") {
      g_null = true;
    } else if (a == "--autobattle") {
      g_autobattle = true;
    } else if (a == "--autobattle-until-myturn") {
      swv_autobattle_until_myturn();
    } else if (a == "--autobattle-until") {
      swv_autobattle_until(static_cast<unsigned>(std::atoi(next().c_str())));  // DEV: autoplay stops at frame F
    } else if (a == "--autobattle-quiet") {
      // F:N: no automatic A presses in frames [F, F+N) (for hand-scripted choices, e.g. skipping the tutorial)
      const std::string v = next();
      const auto c = v.find(':');
      swv_autobattle_quiet(static_cast<unsigned>(std::atoi(v.substr(0, c).c_str())),
                           c == std::string::npos ? 0u : static_cast<unsigned>(std::atoi(v.substr(c + 1).c_str())));
    } else if (a == "--god") {
      g_swvDevGod = 1;  // DEV: player units take no damage
    } else if (a == "--attack") {
      g_swvDevAttack = static_cast<float>(std::atof(next().c_str()));  // DEV: player damage multiplier
    } else if (a == "--fast") {
      fast = true;
    } else if (a == "--autostart") {
      g_autostart = true;
      if (i + 1 < argc && argv[i + 1][0] != '-') {
        g_autostartHz = std::atof(argv[++i]);
      }
    } else if (a == "--fast-from") {
      const std::string v = next();  // F[:HZ]
      const size_t c = v.find(':');
      g_fastFrom = static_cast<unsigned>(std::atoi(v.substr(0, c).c_str()));
      g_fastHz = c == std::string::npos ? 0.0 : std::atof(v.substr(c + 1).c_str());
    } else if (a == "--lang") {
      swv_sc_set_language(std::atoi(next().c_str()));
    } else if (a == "--save") {
      swv_nand_set_root(next().c_str());
    } else if (a == "-h" || a == "--help") {
      usage();
      return 0;
    } else {
      std::fprintf(stderr, "[boot] unknown option %s\n", a.c_str());
      usage();
      return 2;
    }
  }

  // 3. data root
  if (data.empty()) {
    if (const char* e = std::getenv("SWV_DATA")) {
      data = e;
    }
  }
  if (data.empty()) {
    data = config_data_root();
  }
  if (data.empty()) {
    data = SWV_DEFAULT_DATA_ROOT;
  }
  if (!is_dir(data + "/DISK1") && !is_dir(data + "/disk1")) {
    std::fprintf(stderr,
                 "[boot] data root '%s' does not contain DISK1/. Pass --data DIR, set SWV_DATA, or put "
                 "data=DIR in sakurawars5.ini\n",
                 data.c_str());
    return 1;
  }
  swv_set_data_root(data.c_str());
  swv_cri_set_root(data.c_str());
  std::fprintf(stderr, "[boot] data root: %s\n", data.c_str());

  swv_os_set_exit_handler(on_exit_handler);

  // 4. aurora
  AuroraConfig cfg{};
  cfg.appName = "Sakura Wars V";
  cfg.desiredBackend = g_null ? BACKEND_NULL : BACKEND_AUTO;
  // SWV_BACKEND=d3d11|d3d12|vulkan|null forces one Dawn backend (auto: D3D12, then Vulkan, ... on Windows)
  if (const char* b = std::getenv("SWV_BACKEND"); b && !g_null) {
    const std::string s = b;
    cfg.desiredBackend = s == "d3d11"    ? BACKEND_D3D11
                         : s == "d3d12"  ? BACKEND_D3D12
                         : s == "vulkan" ? BACKEND_VULKAN
                         : s == "null"   ? BACKEND_NULL
                                         : BACKEND_AUTO;
  }
  cfg.vsync = false;      // VIWaitForRetrace paces at 59.94 Hz
  cfg.emulateXfb = true;  // the game clears the EFB with a GXCopyTex right after GXCopyDisp
  cfg.windowWidth = g_windowW;
  cfg.windowHeight = g_windowH;
  cfg.logLevel = LOG_INFO;
  cfg.gxProcessingMode = GX_PROCESSING_THREAD;
  cfg.mem1Size = 0;  // MEM1/MEM2 are ours, at the Wii addresses
  cfg.mem2Size = 0;
  char* aargv[] = {argv[0], nullptr};
  const AuroraInfo info = aurora_initialize(1, aargv, &cfg);
  std::fprintf(stderr, "[boot] aurora backend %d, window %ux%u\n", (int)info.backend, info.windowSize.width,
               info.windowSize.height);
  if (info.window) {
    SDL_SetWindowTitle(info.window, "Sakura Wars V: So Long, My Love");
  }

  // 5. graphics bridge
  swv_gfx_init();
#ifndef _WIN32
  std::signal(SIGUSR1, on_dump_signal);
#endif
  swv_set_dcflush_hook(swv_gfx_invalidate_range);
  swv_gfx_set_exit_callback(on_window_close);
  swv_gfx_set_present_hook(on_present);
  if (fast) {
    swv_gfx_set_retrace_rate(0);
  }

  // 6. audio (nw4r::snd replacement + CRI mixed in); the CRI server starts on the game's first CRI call
  if (swv_audio_init() != 0) {
    std::fprintf(stderr, "[boot] no audio device: running silent\n");
  }

  // 7. the game, on the Wii main thread, with a Wii-like argv
  static char arg0[] = "main.dol";
  char* gargv[] = {arg0, nullptr};
  std::fprintf(stderr, "[boot] entering the game's main\n");
  const int rc = swv_game_main(1, gargv);
  std::fprintf(stderr, "[boot] the game's main returned %d\n", rc);
  exit_now(rc);
}
