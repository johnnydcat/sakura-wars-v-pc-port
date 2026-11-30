// sakurawars5: the PC entry point (workstream G). See docs/bringup.md and platform_spec.md section 9.
//
// Boot order (swv/platform.h):
//   swv_mem_init (constructor(101) in platform/rvl; called again here, idempotent)
//   swv_os_init                      adopt this thread as the Wii main thread
//   data root                        --data DIR, $SWV_DATA, sakurawars5.ini (data=...), build default
//   graphics backend                 pc_backend.cpp: backend= (auto: Vulkan, D3D12, D3D11 on Windows; Vulkan on Linux)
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
// Options (docs/controls.md has the same list with the environment variables in one table):
//   --data DIR            data root: the disc's files/ directory (the one that contains DISK1/)
//   --config FILE         settings file to read and write instead of sakurawars5.ini (working directory, then
//                         next to the executable)
//   --fullscreen, --windowed, --window WxH, --game-version us|undub, --set KEY=VALUE
//                         override a setting of the file for this run (KEY: the file's keys, docs/options.md);
//                         not written back unless the value is then changed in the settings screen
//   --save DIR            save folder, the one that holds savefile.dat (as SWV_SAVE_DIR; default <user>/save)
//   --user-dir DIR        the per-user folder (as SWV_USER_DIR; default %APPDATA%\SakuraWarsV on Windows,
//                         $XDG_DATA_HOME/SakuraWarsV or ~/.local/share/SakuraWarsV on Linux) with save/, config/
//                         (aurora's input.json), cache/ (shader caches) and logs/ (docs/options.md, "Where the game
//                         keeps things")
//   --lang N              system language the game is told (Wii SC code; default 1 = English, as SWV_LANGUAGE)
//   --log FILE|off        the log file (default sakurawars5.log next to the settings file, else in <user>/logs;
//                         as SWV_LOG). Everything written to stderr also goes there; the previous run's
//                         file is kept as sakurawars5.1.log
//   --text-test PNG       write the start-up check's text test card (Original / Sharp / Outline) to PNG (as
//                         SWV_TEXT_TEST; SWV_TEXT_TEST=off skips the check)
//   -h, --help            print the option summary (usage() below)
// Options for automated runs:
//   --frames N            exit after N presented frames
//   --screenshot F:PATH   save presented frame F as a PNG (repeatable). Screenshots are the game picture at the
//                         internal render resolution (swv_gfx_screenshot: GPU readback, no external tool; the
//                         same on Linux and Windows), written a few frames later by a helper thread
//   --screenshot-every N:DIR[:FROM]  save DIR/frame_NNNNN.png every N frames (from frame FROM on)
//   --input F:BUTTONS[:LEN]  hold Wii Remote buttons (hex KPAD mask or names a,b,1,2,plus,minus,home,up,down,
//                         left,right,z,c joined with +) from frame F for LEN frames (default 6); repeatable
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
//   --win-battle [TURN]   DEV: win every battle by the game's own rules: whenever a player unit is in control,
//                         one enemy unit is destroyed the way the script instruction slgUnitDamageInstantDeath
//                         does it (src/main/dev_cheats.cpp); with TURN, only once the stage's global turn counter
//                         has reached TURN, so bosses and gimmicks act first. F9 arms / disarms it while playing
//   --sequence N          DEV: New Game starts game sequence N (e.g. 2001 = first SLG battle) instead of 1010
//   --window WxH          initial window size (default: from the display, see docs/options.md "Window"); the 4:3
//                         picture is letterboxed/pillarboxed
//   --mouse F:X,Y[:down|up|click]  DEV: mouse event at window position X,Y at frame F (default: move only)
//   --resize F:WxH        DEV: resize the window at frame F
//   --save-test pause|exit[:N]  DEV: open the PC settings while the game writes its N-th save of the run (default
//                         1, which is the creation of the save file at the first boot); close them again after
//                         3 s, or exit the game from there
//   --exec F:COMMAND      DEV: run a shell command at frame F and wait for it (e.g. a capture of the window, which
//                         unlike --screenshot shows the port's settings screen)
//   --null                Dawn Null backend (no window output)
//   --fast                no frame limiter (VIWaitForRetrace returns at once)
//   --fast-from F[:HZ]    DEV: from frame F on, run at HZ frames per second (default 0 = no limiter): a
//                         frame-scheduled --input start, then a faster state-driven --autobattle run. Movies and
//                         voices still take real time, so unlimited mostly spins; 300 works well.
//   --autostart [HZ]      DEV: New Game without frame-scheduled input: the logos/attract pass count as seen
//                         (lbl_8056FEE8), A every 90 frames until a game sequence (>= 1000) runs and --sequence
//                         has switched; from then on HZ frames per second (omitted: unchanged). With a save
//                         present the cursor starts on Load Game, so the same presses load slot 1 (ends at the
//                         intermission menu, sequence 100). SWV_AUTO_TITLE=N chooses main menu item N instead
//                         (0 New Game, 1 Load Game, 2 Continue, 3 Option, 4 The Free & Easy Day).
//                         SWV_AUTO_SAVE=1 (with --autobattle) saves to the slot under the cursor at every
//                         intermission menu before Resume
// Environment: SWV_DATA (data root), SWV_TRACE (comma list of trace channels: gx, input, audio, pso, or all; read in
// platform/gfx and platform/snd), SWV_BACKEND (auto|vulkan|d3d12|d3d11|null, as --set backend=; tests:
// SWV_BACKEND_TEST_FAIL=vulkan,d3d12 refuses those, SWV_BACKEND_TEST_LOST=F loses the device at frame F),
// SWV_SAVE_DIR (save folder, as --save), SWV_USER_DIR (as --user-dir), SWV_NO_DIALOG (Windows: no error dialog). The platform layers read more (SWV_RENDER_SCALE, SWV_LIGHTING (formerly SWV_SOFT_ADDITIVE),
// SWV_TEXT_EDGES, SWV_WPAD_DEVICE, SWV_LANGUAGE, logging and dump switches): the full table is in docs/controls.md.
// DEV: SWV_SCRIPT_LOG=1 prints the game's own script log (ADV / SLG event script instructions with arguments and
// result; seen to print the call text only for the outermost script level, nested calls show the result only).
// DEV autoplay switches (src/main/dev_autobattle.cpp): SWV_AUTO_CHOICE=N (story choices start at row N),
// SWV_AUTO_OBJECT=CHAR / SWV_AUTO_GOAL=X,Z (battle: go for map objects of that character id once the area has
// no enemy left, move them to the point; battle 2006), SWV_AUTO_PRIORITY=CHAR[,CHAR...] (battle: enemies of these
// character ids are attacked first; battle 2010), SWV_AUTO_SLIPS=keys (stick LIPS played with W A S D / arrow key
// events instead of the injected stick / D-pad), SWV_SLIPS_SELFTEST=1 (the game's gesture recognizer run over
// its whole gesture table with analog, 8-way and 4-way input), SWV_AUTO_CAM=X,Y,Z (Cameratron target), and the debug
// output switches SWV_AUTO_VERBOSE, SWV_AUTO_ADV_DEBUG, SWV_AUTO_GRID, SWV_AUTO_AMV_SHOTS=N[:EVERY],
// SWV_AUTO_CAM_DUMP=N, SWV_DUMP_STATE=NAME:K[:CHARA[:TIMES[:FROM]]] (docs/controls.md).
// DEV (not Windows): SIGUSR1 dumps the GX state of the next two presented frames (as SWV_DUMP_PRIMS does).
#include <aurora/aurora.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include "swv/cri.h"
#include "swv/gfx.h"
#include "swv/platform.h"
#include "swv/rvl.h"
#include "swv/snd.h"

#include "pc_fs.h"
#include "pc_log.h"
#include "pc_backend.h"
#include "pc_options.h"
#include "pc_settings.h"

#include <algorithm>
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
#include <shellapi.h>  // CommandLineToArgvW
#include <process.h>  // _exit
#pragma comment(lib, "shell32.lib")
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#else
#include <unistd.h>
#endif

extern "C" int swv_game_main(int argc, char** argv);
// game data in the game objects (platform/compat/src/swv_snd_tables.c: an asset include from the player's main.dol)
extern "C" const unsigned char swv_snd_attack_table_be[0x200];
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
// DEV (dev_autobattle.cpp, SWV_AUTO_SLIPS=keys): one keyboard event, sent like those of --key
extern "C" void swv_dev_key(int scancode, int down);
std::vector<Shot> g_shots;
std::vector<Press> g_presses;
struct KeyPress {
  unsigned frame;
  SDL_Scancode code;
  unsigned len;
  unsigned mod = 0;  // SDL_KMOD_* ("alt+Return")
};
std::vector<KeyPress> g_keys;  // --key: keyboard events (the stick has no KPAD button mask)
struct MouseEv {
  unsigned frame;
  float x, y;
  int action;  // 0 move, 1 down, 2 up, 3 click (down, up two frames later)
};
std::vector<MouseEv> g_mouse;  // DEV --mouse
struct ExecAt {
  unsigned frame;
  std::string cmd;
};
std::vector<ExecAt> g_execs;  // DEV --exec
struct ResizeAt {
  unsigned frame;
  int w, h;
};
std::vector<ResizeAt> g_resizes;  // DEV --resize
// DEV --save-test pause|exit: when the game starts writing a save (its "no reset now" flag goes up), open the PC
// settings a few frames later; "pause" closes them again after 3 s, "exit" exits as the Exit game button does.
int g_saveTest = 0;
int g_saveTestNth = 1;  // which save of the run ("exit:2": the second; the first is the file's creation at boot)
unsigned g_shotEvery = 0, g_shotFrom = 0;
std::string g_shotDir;
unsigned g_maxFrames = 0;
bool g_null = false;
unsigned g_windowW = 640, g_windowH = 480;  // DEV --window WxH: initial window size
std::atomic<bool> g_shuttingDown{false};

bool is_dir(const std::string& p) { return swvpc::ufs::is_dir(p); }

// The folder of the program, UTF-8.
std::string exe_dir() {
#ifdef _WIN32
  std::wstring w(32768, L'\0');
  const DWORD n = GetModuleFileNameW(nullptr, w.data(), static_cast<DWORD>(w.size()));
  if (n == 0 || n >= w.size()) {
    return ".";
  }
  w.resize(n);
  const std::string s = swvpc::ufs::str(std::filesystem::path(w));
  const auto slash = s.find_last_of("/\\");
#else
  char buf[4096];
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

// sakurawars5.ini (working directory, then next to the executable; --config FILE names another file), lines
// `key=value`: data=DIR, backend_auto_avoid=..., and the settings of pc_settings.h. Read by swvpc::load.
std::string config_value(const char* key) { return swvpc::ini_value(key); }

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
  swvpc::backend_clean_exit();
  swvpc::save();  // the window size, and anything changed with a hotkey
  swv_cri_server_stop();
  swv_audio_shutdown();
  std::fprintf(stderr, "[boot] exit\n");
}

[[noreturn]] void exit_now(int code) {
  shutdown_platform();
  std::fflush(stdout);
  std::fflush(stderr);
  swvpc::log_finish();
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

// Saves the frame that is presented next (called from the present hook of frame `frame - 1`; see
// swv_gfx_screenshot). The file appears a few frames later.
void screenshot(unsigned frame, const std::string& path) {
  if (g_null) {
    return;
  }
  if (swv_gfx_screenshot(path.c_str()) != 0) {
    std::fprintf(stderr, "[boot] screenshot frame %u -> %s FAILED\n", frame, path.c_str());
  }
}

// DEV cheats (src/main/dev_cheats.cpp) and hotkeys: F5 god mode, F6 attack x10, F7 fast-forward, F8 screenshot
extern "C" int g_swvDevGod;
extern "C" float g_swvDevAttack;
extern "C" void swv_dev_cheat_toggle(int which);
extern "C" int g_swvDevWin, g_swvDevWinTurn;
extern "C" void swv_dev_win_toggle(void);
extern "C" void swv_dev_win_step(unsigned frame);
void dev_hotkeys() {
  static bool was[5] = {};
  static bool ff = false;
  static unsigned shotNo = 0;
  const bool* keys = g_null ? nullptr : SDL_GetKeyboardState(nullptr);
  if (keys == nullptr) {
    return;
  }
  const SDL_Scancode code[5] = {SDL_SCANCODE_F5, SDL_SCANCODE_F6, SDL_SCANCODE_F7, SDL_SCANCODE_F8, SDL_SCANCODE_F9};
  for (int i = 0; i < 5; ++i) {
    const bool down = keys[code[i]];
    if (down && !was[i]) {
      if (i == 4) {
        swv_dev_win_toggle();
      } else if (i < 2) {
        swv_dev_cheat_toggle(i);
      } else if (i == 2) {
        ff = !ff;
        swv_gfx_set_retrace_rate(ff ? 240.0 : 59.94);
        std::fprintf(stderr, "[cheat] fast-forward %s\n", ff ? "ON (4x)" : "off");
      } else {
        char p[64];
        for (;; ++shotNo) {  // do not overwrite the screenshots of an earlier session
          std::snprintf(p, sizeof p, "sakurawars5_%03u.png", shotNo);
          FILE* f = swvpc::ufs::fopen(p, "rb");
          if (!f) {
            break;
          }
          std::fclose(f);
        }
        ++shotNo;
        std::fprintf(stderr, "[boot] F8: screenshot %s\n", p);
        screenshot(0, p);
      }
    }
    was[i] = down;
  }
}

extern "C" int gGnkSequenceId;
extern "C" int lbl_8056FCE8;  // decomp text_800117D0.c: reset / shutdown not allowed now (a save is being written)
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
extern "C" int swv_autotitle_step(unsigned frame, unsigned* buttons);  // dev_autobattle.cpp
extern "C" int swv_walk_probe_step(unsigned frame, unsigned* buttons, int* stick, float* sx, float* sy);  // dev_autobattle.cpp
extern "C" int lbl_8056FEE8;   // decomp text_800DCA10.cpp: the logos have been shown once (A / + may skip)
// DEV SWV_SCRIPT_LOG=1: the game's own script log (instructions of the ADV / SLG event scripts with arguments and
// result, ScrInst_LogCall / ScrInst_LogResult -> GnkLogPuts channel 4), which the release build's channel table
// switches off. The table pointer is redirected to a copy with channel 4 on. Only calls of the outermost script
// level were seen with their call text (nested ones print " = result" alone; not understood).
extern "C" const unsigned char* gGnkLogChannels;  // decomp text_8000EBB0.c: 5 entries of {s32 print, s32 prefix}
void dev_script_log() {
  static int table[5][2];
  static bool done = false;
  if (done || gGnkLogChannels == nullptr || std::getenv("SWV_SCRIPT_LOG") == nullptr) {
    return;
  }
  done = true;
  std::memcpy(table, gGnkLogChannels, sizeof table);
  table[4][0] = 1;
  gGnkLogChannels = reinterpret_cast<const unsigned char*>(table);
}
}  // namespace
extern "C" void swv_dev_key(int scancode, int down) {
  if (g_null) {
    return;
  }
  SDL_Event e{};
  e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  e.key.scancode = static_cast<SDL_Scancode>(scancode);
  e.key.key = SDL_GetKeyFromScancode(e.key.scancode, SDL_KMOD_NONE, false);
  e.key.down = down != 0;
  e.key.windowID = SDL_GetWindowID(aurora_get_window());
  SDL_PushEvent(&e);
}
namespace {
void log_display_summary(const char* when);
void on_present(unsigned frame) {
  dev_script_log();
  swvpc::backend_frame(frame);
  if (frame == 120) {
    log_display_summary("frame 120");
  }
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
  dev_hotkeys();
  swv_dev_win_step(frame);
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
  const bool uiOpen = swvpc::ui_is_open();  // the dev autoplay does not operate the port's settings screen
  if (g_autobattle && !uiOpen) {
    unsigned b = 0;
    int st = 0;
    float sx = 0.f, sy = 0.f;
    swv_autobattle_step(frame, &b, &st, &sx, &sy);
    hold |= b;
    swv_input_inject_stick(st, sx, sy);
  }
  if (g_autostart && !uiOpen) {
    lbl_8056FEE8 = 1;
    unsigned tb = 0;
    if (gGnkSequenceId < 1000 && gGnkSequenceId != 100) {
      if (swv_autotitle_step(frame, &tb)) {  // SWV_AUTO_TITLE=N: main menu item N
        hold |= tb;
      } else if (frame > 300 && frame % 90 < 6) {
        hold |= 0x0800;  // A
      }
    } else if (!g_devSequence || gGnkSequenceId == 100) {
      g_autostart = false;
      std::fprintf(stderr, "[boot] dev --autostart: game sequence %d reached at frame %u\n", gGnkSequenceId, frame);
      if (g_autostartHz >= 0.0) {
        swv_gfx_set_retrace_rate(g_autostartHz);
      }
    }
  }
  if (!uiOpen) {  // DEV SWV_WALK_PROBE: on the free-movement map the probe replaces the automatic input
    unsigned pb = 0;
    int pst = 0;
    float px = 0.f, py = 0.f;
    if (swv_walk_probe_step(frame, &pb, &pst, &px, &py)) {
      hold = pb;
      swv_input_inject_stick(pst, px, py);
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
      e.key.mod = static_cast<SDL_Keymod>(k.mod);
      e.key.windowID = SDL_GetWindowID(aurora_get_window());
      SDL_PushEvent(&e);
    }
  }
  for (const auto& m : g_mouse) {  // DEV --mouse
    const unsigned mf = abs_frame(m.frame);
    if (frame == mf) {
      SDL_Event e{};
      e.type = SDL_EVENT_MOUSE_MOTION;
      e.motion.windowID = SDL_GetWindowID(aurora_get_window());
      e.motion.x = m.x;
      e.motion.y = m.y;
      SDL_PushEvent(&e);
    }
    const bool down = (m.action == 1 || m.action == 3) && frame == mf + 1;
    const bool up = (m.action == 2 && frame == mf + 1) || (m.action == 3 && frame == mf + 3);
    if (down || up) {
      SDL_Event e{};
      e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
      e.button.windowID = SDL_GetWindowID(aurora_get_window());
      e.button.button = SDL_BUTTON_LEFT;
      e.button.down = down;
      e.button.clicks = 1;
      e.button.x = m.x;
      e.button.y = m.y;
      SDL_PushEvent(&e);
    }
  }
  if (g_saveTest) {  // DEV --save-test
    static int state = 0, count = 0, seen = 0;
    static bool was = false;
    const bool rising = lbl_8056FCE8 != 0 && !was;
    was = lbl_8056FCE8 != 0;
    if (state == 0 && rising && ++seen == g_saveTestNth) {
      state = 1;
      count = 0;
      std::fprintf(stderr, "[boot] --save-test: a save started at frame %u\n", frame);
    } else if (state == 1 && ++count == 2) {
      std::fprintf(stderr, "[boot] --save-test: opening the PC settings at frame %u (save flag %d)\n", frame, lbl_8056FCE8);
      swvpc::ui_request_toggle();
      state = 2;
      count = 0;
    } else if (state == 2 && ++count == 180) {
      std::fprintf(stderr, "[boot] --save-test: %s at frame %u (save flag %d)\n", g_saveTest == 2 ? "exit" : "closing", frame,
                   lbl_8056FCE8);
      if (g_saveTest == 2) {
        swvpc::ui_dev_request_exit();
      } else {
        swvpc::ui_request_toggle();
      }
      state = 3;
    } else if (state == 3 && lbl_8056FCE8 == 0) {
      std::fprintf(stderr, "[boot] --save-test: the save finished at frame %u\n", frame);
      state = 4;
    }
  }
  for (const auto& r : g_resizes) {  // DEV --resize: what dragging the window's edge does
    if (frame == abs_frame(r.frame) && aurora_get_window()) {
      SDL_SetWindowSize(aurora_get_window(), r.w, r.h);
    }
  }
  for (const auto& x : g_execs) {  // DEV --exec
    if (frame == abs_frame(x.frame)) {
      std::fflush(stderr);
      const int rc = std::system(x.cmd.c_str());
      std::fprintf(stderr, "[boot] --exec at frame %u: rc %d: %s\n", frame, rc, x.cmd.c_str());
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
  // Screenshots. A request captures the frame presented next, so the files for frame N are requested here in
  // the hook of frame N - 1 (after the autoplay above: it may have asked for a GX dump / burst this frame).
  if (!(g_maxFrames && frame >= abs_frame(g_maxFrames))) {
    const unsigned next = frame + 1;
    for (const auto& s : g_shots) {
      if (s.frame == next) {
        screenshot(next, s.path);
      }
    }
    if (!g_shotDir.empty() && swv_gfx_dump_was_frame(next)) {  // DEV: frames dumped by swv_gfx_dump_request
      char p[64];
      std::snprintf(p, sizeof p, "/dump_%05u.png", next);
      screenshot(next, g_shotDir + p);
    }
    if (g_burstLeft && !g_shotDir.empty()) {
      if (--g_burstLeft % g_burstEvery == 0) {
        char p[64];
        std::snprintf(p, sizeof p, "/burst_%06u.png", next);
        screenshot(next, g_shotDir + p);
      }
    }
    if (g_shotEvery && next >= abs_frame(g_shotFrom) && next % g_shotEvery == 0) {
      char p[64];
      std::snprintf(p, sizeof p, "/frame_%05u.png", next);
      screenshot(next, g_shotDir + p);
    }
  }
  if (g_maxFrames && frame >= abs_frame(g_maxFrames)) {
    // screenshots are written asynchronously: give the last ones a few frames to reach the disk
    static unsigned s_exitWait = 0;
    if (!g_null && swv_gfx_screenshots_pending() > 0 && ++s_exitWait < 300) {
      return;
    }
    std::fprintf(stderr, "[boot] --frames %u reached: exiting\n", g_maxFrames);
    exit_now(0);
  }
}

// Keys of the port itself, taken from the event stream (an event watch sees scripted --key events too, which the
// keyboard state does not): F1 opens / closes the PC settings, Esc closes them, F11 and Alt+Enter switch between
// window and fullscreen. Called on whichever thread pumps or pushes events: only atomics are touched.
bool SDLCALL on_sdl_event(void*, SDL_Event* e) {
  // The Alt keys are followed by their position on the keyboard (scancode), not by the modifier bit of the key
  // event alone: on many layouts the right Alt key is "AltGr" and sets another bit, and a key event made for a
  // window that has just regained the focus can come without modifier bits.
  static std::atomic<bool> altL{false}, altR{false};
  if (e->type == SDL_EVENT_KEY_DOWN || e->type == SDL_EVENT_KEY_UP) {
    if (e->key.scancode == SDL_SCANCODE_LALT) {
      altL = e->type == SDL_EVENT_KEY_DOWN;
    } else if (e->key.scancode == SDL_SCANCODE_RALT) {
      altR = e->type == SDL_EVENT_KEY_DOWN;
    }
  } else if (e->type == SDL_EVENT_WINDOW_FOCUS_LOST) {
    altL = altR = false;
  }
  if (e->type != SDL_EVENT_KEY_DOWN || e->key.repeat) {
    return true;
  }
  switch (e->key.scancode) {
  case SDL_SCANCODE_F1:
    swvpc::ui_request_toggle();
    break;
  case SDL_SCANCODE_ESCAPE:
    swvpc::ui_request_close();
    break;
  case SDL_SCANCODE_F11:
    swvpc::request_fullscreen_toggle();
    break;
  case SDL_SCANCODE_RETURN:
  case SDL_SCANCODE_RETURN2:
  case SDL_SCANCODE_KP_ENTER: {
    bool alt = (e->key.mod & (SDL_KMOD_ALT | SDL_KMOD_MODE)) != 0 || altL.load() || altR.load();
    if (!alt) {  // the keyboard as it is now (not for scripted events, which do not change it)
      const bool* keys = SDL_GetKeyboardState(nullptr);
      alt = keys != nullptr && (keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT]);
    }
    if (alt) {
      // One switch per press. Changing the window's state can make the system take the keyboard focus away and
      // give it back; the Enter key that is still held then arrives as a new press and would switch straight
      // back. So a second Alt+Enter within 0.6 s of the last one is not taken.
      static std::atomic<Uint64> lastMs{0};
      const Uint64 now = SDL_GetTicks();
      const Uint64 last = lastMs.exchange(now);
      swv_input_suppress_until_release();  // Enter is also the game's Plus button: not this press
      if (last != 0 && now - last < 600) {
        std::fprintf(stderr, "[boot] Alt+Enter: repeated within %u ms, ignored\n", static_cast<unsigned>(now - last));
      } else {
        std::fprintf(stderr, "[boot] Alt+Enter: window / fullscreen\n");
        swvpc::request_fullscreen_toggle();
      }
    }
    break;
  }
  default:
    break;
  }
  return true;
}

// ---- log file (docs/options.md, "Log file")
// --log FILE / SWV_LOG=FILE; "off" for none. Default: sakurawars5.log in the folder of the settings file (an
// installed game: next to the program), or in <user>/logs when that one cannot be written.
void start_log_file(const std::string& opt, const std::string& iniPath) {
  std::string want = opt;
  if (want.empty()) {
    want = swvpc::ufs::env("SWV_LOG");
  }
  if (want == "off" || want == "0") {
    return;
  }
  if (!want.empty()) {
    swvpc::log_start(want);
    return;
  }
  const auto slash = iniPath.find_last_of("/\\");
  std::string dir = slash == std::string::npos ? std::string(".") : iniPath.substr(0, slash);
  {
    std::error_code ec;
    const auto abs = std::filesystem::weakly_canonical(swvpc::ufs::path(dir), ec);
    if (!ec && !abs.empty()) {
      dir = swvpc::ufs::str(abs);
    }
  }
#ifdef _WIN32
  const char* sep = "\\";
#else
  const char* sep = "/";
#endif
  if (!swvpc::log_start(dir + sep + "sakurawars5.log").empty()) {
    return;
  }
  char logs[4096];
  swv_user_subdir("logs", logs, sizeof logs);
  swvpc::log_start(std::string(logs) + sep + "sakurawars5.log");
}

// ---- window placement (docs/options.md, "Window")
// First start (no window= in the settings): the largest 4:3 size in steps of 160x120 that fits in 90 % of the
// primary display's usable area (the area without task bar / panels), at least 640x480 -- 1120x840 on a
// 1920x1080 desktop. Position: where the window was at the end of the last run (window_pos=), moved onto the
// usable area of the display it is closest to so that the title bar is visible; else centred in the primary
// display's usable area. Wayland does not let a program place its window: the compositor does.
struct WindowPlan {
  int w = 640, h = 480;
  bool placed = false;  // x / y hold a position (else the system places the window)
  int x = 0, y = 0;
};

WindowPlan plan_window() {
  swvpc::Settings& s = swvpc::get();
  WindowPlan p;
  const bool sizeSet = s.windowW > 0 && s.windowH > 0;
  if (sizeSet) {
    p.w = s.windowW;
    p.h = s.windowH;
  }
  // The video subsystem is started here so the displays can be asked; aurora starts it again (counted).
  if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "[boot] window: no display information (%s): %dx%d, placed by the system\n", SDL_GetError(),
                 p.w, p.h);
    s.windowW = p.w;
    s.windowH = p.h;
    return p;
  }
  const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
  SDL_Rect pub{0, 0, 0, 0};
  if (primary == 0 || !SDL_GetDisplayUsableBounds(primary, &pub) || pub.w < 320 || pub.h < 240) {
    if (primary == 0 || !SDL_GetDisplayBounds(primary, &pub)) {
      pub = SDL_Rect{0, 0, 1280, 960};
    }
  }
  if (!sizeSet) {
    const int k = std::max(4, std::min(pub.w * 9 / 10 / 160, pub.h * 9 / 10 / 120));
    p.w = 160 * k;
    p.h = 120 * k;
  }
  const char* driver = SDL_GetCurrentVideoDriver();
  const bool canPlace = driver == nullptr || std::strcmp(driver, "wayland") != 0;
  // Room above the client area for the title bar (SDL positions are those of the client area).
  auto title = [](SDL_DisplayID d) {
    const float sc = d != 0 ? SDL_GetDisplayContentScale(d) : 1.f;
    return static_cast<int>(40.f * (sc > 0.f ? sc : 1.f));
  };
  const char* how = "centred on the primary display";
  SDL_Rect ub = pub;
  SDL_DisplayID disp = primary;
  if (canPlace && s.windowPosSet) {
    const SDL_Rect r{s.windowX, s.windowY, p.w, p.h};
    const SDL_DisplayID d = SDL_GetDisplayForRect(&r);  // the display holding most of it, else the closest one
    SDL_Rect b{0, 0, 0, 0};
    if (d != 0 && SDL_GetDisplayUsableBounds(d, &b) && b.w >= 320 && b.h >= 240) {
      ub = b;
      disp = d;
      p.x = s.windowX;
      p.y = s.windowY;
      p.placed = true;
      how = "where it was last";
    }
  }
  const int t = title(disp);
  // never larger than the usable area (a window remembered from a bigger display)
  if (p.w > ub.w || p.h + t > ub.h) {
    const int k = std::max(4, std::min(ub.w / 160, (ub.h - t) / 120));
    p.w = std::min(p.w, std::max(640, 160 * k));
    p.h = std::min(p.h, std::max(480, 120 * k));
  }
  if (p.placed) {
    const int x0 = p.x, y0 = p.y;
    p.x = std::max(ub.x, std::min(p.x, ub.x + ub.w - p.w));
    p.y = std::max(ub.y + t, std::min(p.y, ub.y + ub.h - p.h));
    if (p.x != x0 || p.y != y0) {
      how = "where it was last, moved onto the usable area";
    }
  } else if (canPlace) {
    p.x = ub.x + (ub.w - p.w) / 2;
    p.y = ub.y + t + std::max(0, (ub.h - t - p.h) / 2);
    p.placed = true;
  } else {
    how = "placed by the compositor (Wayland)";
  }
  std::fprintf(stderr,
               "[boot] window: %dx%d%s, %s (%d,%d); display %u usable area %dx%d at %d,%d, scale %.2f; video driver %s\n",
               p.w, p.h, sizeSet ? "" : " (first start: chosen from the display)", how, p.x, p.y,
               static_cast<unsigned>(disp), ub.w, ub.h, ub.x, ub.y, disp != 0 ? SDL_GetDisplayContentScale(disp) : 0.f,
               driver ? driver : "?");
  // the size the window is created with is the running value (written to the file at exit like a resize)
  s.windowW = p.w;
  s.windowH = p.h;
  return p;
}

// aurora's log lines, as aurora prints them, plus what the start-up summary needs from them
std::string g_adapterName;
void on_aurora_log(AuroraLogLevel level, const char* module, const char* message, unsigned int len) {
  static const char* const names[] = {"debug", "info", "warning", "error", "fatal"};
  const int li = static_cast<int>(level);
  std::fprintf(stderr, "[%s] [%s] %.*s\n", li >= 0 && li < 5 ? names[li] : "unknown", module ? module : "",
               static_cast<int>(len), message);
  const std::string m(message, len);
  if (m.rfind("Graphics adapter information", 0) == 0) {
    const auto d = m.find("Device: ");
    if (d != std::string::npos) {
      g_adapterName = m.substr(d + 8, m.find('\n', d) == std::string::npos ? std::string::npos : m.find('\n', d) - d - 8);
    }
  }
  swvpc::backend_on_log(level, module, m);  // backend attempts; a fatal message ends the program there
}

const char* backend_name(AuroraBackend b) {
  switch (b) {
  case BACKEND_D3D11: return "Direct3D 11";
  case BACKEND_D3D12: return "Direct3D 12";
  case BACKEND_METAL: return "Metal";
  case BACKEND_VULKAN: return "Vulkan";
  case BACKEND_OPENGL: return "OpenGL";
  case BACKEND_OPENGLES: return "OpenGL ES";
  case BACKEND_WEBGPU: return "WebGPU";
  case BACKEND_NULL: return "Null";
  default: return "?";
  }
}

AuroraBackend g_backend = BACKEND_AUTO;
// One line with what a report about the picture needs (also at frame 120, when the window has settled and the
// render scale has been applied, and after each change of the window's size or display mode).
void log_display_summary(const char* when) {
  SDL_Window* w = aurora_get_window();
  int ww = 0, wh = 0, pw = 0, ph = 0, x = 0, y = 0;
  float scale = 0.f;
  bool fs = false;
  if (w) {
    SDL_GetWindowSize(w, &ww, &wh);
    SDL_GetWindowSizeInPixels(w, &pw, &ph);
    SDL_GetWindowPosition(w, &x, &y);
    scale = SDL_GetWindowDisplayScale(w);
    fs = (SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN) != 0;
  }
  const AuroraWindowSize as = aurora_get_window_size();
  const swvpc::Settings& s = swvpc::get();
  std::fprintf(stderr,
               "[display] %s: backend %s, adapter %s; window %dx%d (%dx%d pixels, display scale %.2f) at %d,%d, %s; "
               "render %ux%u (setting %s), text edges %s (check: %s)\n",
               when, backend_name(g_backend), g_adapterName.empty() ? "?" : g_adapterName.c_str(), ww, wh, pw, ph,
               scale, x, y, fs ? "fullscreen" : "windowed", as.fb_width, as.fb_height,
               s.renderScale < 0 ? "automatic" : (s.renderScale == 0 ? "window" : std::to_string(s.renderScale).c_str()),
               s.textEdges == 2 ? "sharp, solid outline" : (s.textEdges ? "sharp" : "original"),
               [] {
                 switch (swv_gfx_text_edges_check()) {
                 case 1: return "passed";
                 case -1: return "FAILED, drawn as original";
                 case 2: return "skipped";
                 default: return "pending";
                 }
               }());
}

void usage() {
  std::fprintf(stderr,
               "usage: sakurawars5 [options]\n"
               "  --data DIR              the game data: the disc's files/ folder (the one that contains DISK1/)\n"
               "  --config FILE           settings file instead of sakurawars5.ini\n"
               "  --fullscreen | --windowed, --window WxH, --game-version us|undub, --set KEY=VALUE...\n"
               "                          a setting for this run only\n"
               "  --save DIR              save folder (the one with savefile.dat)\n"
               "  --user-dir DIR          per-user folder (save/, config/, cache/, logs/)\n"
               "  --log FILE|off          log file (default sakurawars5.log next to sakurawars5.ini)\n"
               "  --lang N                system language the game is told (default 1 = English)\n"
               "  --text-test PNG         save the start-up check's text test card\n"
               "  -h, --help              this summary\n"
               "Testing aids (dev):\n"
               "  [--frames N] [--screenshot F:PATH]... [--screenshot-every N:DIR[:FROM]] [--input F:BUTTONS[:LEN]]...\n"
               "  [--input-every F:N:BUTTONS[:LEN]]... [--key F:NAME[:LEN]]... [--mouse F:X,Y[:down|up|click]]...\n"
               "  [--resize F:WxH] [--exec F:COMMAND] [--save-test pause|exit[:N]] [--autobattle] [--autobattle-until F]\n"
               "  [--autobattle-quiet F:N] [--autobattle-until-myturn] [--autostart [HZ]] [--sequence N] [--god]\n"
               "  [--attack MULT] [--win-battle [TURN]] [--null] [--fast] [--fast-from F[:HZ]]\n"
               "What each option does, and the environment variables: docs/controls.md (CONTROLS.md in an installed\n"
               "game), \"Reference: options, hotkeys, environment variables\".\n");
}
} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  // The arguments as UTF-8 (the narrow argv is in the ANSI code page): file names are UTF-8 throughout (pc_fs.h).
  static std::vector<std::string> u8args;
  static std::vector<char*> u8argv;
  {
    int wn = 0;
    if (LPWSTR* wa = CommandLineToArgvW(GetCommandLineW(), &wn)) {
      for (int i = 0; i < wn; ++i) {
        u8args.push_back(swvpc::ufs::str(std::filesystem::path(wa[i])));
      }
      LocalFree(wa);
      for (std::string& a : u8args) {
        u8argv.push_back(a.data());
      }
      u8argv.push_back(nullptr);
      argc = wn;
      argv = u8argv.data();
    }
  }
  // No system dialog for a missing DLL or drive (Dawn loads vulkan-1.dll, d3d12.dll, ... at run time and reports a
  // missing one as an error; the port then tries the next backend: docs/options.md, "Graphics backend").
  SetErrorMode(GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
#endif
  // 1. memory map (normally already done by the constructor in platform/rvl/src/mem_map.cpp)
  if (swv_mem_init() != 0) {
    std::fprintf(stderr, "[boot] cannot map MEM1/MEM2 at 0x80000000/0x90000000\n");
    return 1;
  }
  // 2. OS: this thread becomes the Wii main thread
  swv_os_init();

  std::string data, configPath, logPath;
  std::vector<std::pair<std::string, std::string>> overrides;  // settings named on the command line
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
    } else if (a == "--config") {
      configPath = next();
    } else if (a == "--fullscreen" || a == "--windowed") {
      overrides.emplace_back("fullscreen", a == "--fullscreen" ? "1" : "0");
    } else if (a == "--game-version") {
      overrides.emplace_back("game_version", next());
    } else if (a == "--set") {
      const std::string v = next();
      const auto eq = v.find('=');
      if (eq == std::string::npos) {
        usage();
        return 2;
      }
      overrides.emplace_back(v.substr(0, eq), v.substr(eq + 1));
    } else if (a == "--mouse") {
      const std::string v = next();  // F:X,Y[:down|up|click]
      const auto c1 = v.find(':');
      const auto cm = v.find(',');
      const auto c2 = c1 == std::string::npos ? std::string::npos : v.find(':', c1 + 1);
      if (c1 == std::string::npos || cm == std::string::npos) {
        usage();
        return 2;
      }
      const std::string act = c2 == std::string::npos ? "" : v.substr(c2 + 1);
      g_mouse.push_back({static_cast<unsigned>(std::atoi(v.c_str())), static_cast<float>(std::atof(v.c_str() + c1 + 1)),
                         static_cast<float>(std::atof(v.c_str() + cm + 1)),
                         act == "down" ? 1 : act == "up" ? 2 : act == "click" ? 3 : 0});
    } else if (a == "--save-test") {
      const std::string v = next();  // pause|exit[:N]
      g_saveTest = v.rfind("exit", 0) == 0 ? 2 : 1;
      const auto c = v.find(':');
      g_saveTestNth = c == std::string::npos ? 1 : std::atoi(v.c_str() + c + 1);
    } else if (a == "--resize") {
      const std::string v = next();  // F:WxH
      const auto c = v.find(':');
      const auto x = v.find('x');
      if (c == std::string::npos || x == std::string::npos) {
        usage();
        return 2;
      }
      g_resizes.push_back({static_cast<unsigned>(std::atoi(v.c_str())), std::atoi(v.c_str() + c + 1), std::atoi(v.c_str() + x + 1)});
    } else if (a == "--exec") {
      const std::string v = next();
      const auto c = v.find(':');
      if (c == std::string::npos) {
        usage();
        return 2;
      }
      g_execs.push_back({static_cast<unsigned>(std::atoi(v.c_str())), v.substr(c + 1)});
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
      std::string name = c1 == std::string::npos ? "" : v.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1);
      unsigned mod = 0;
      if (name.rfind("alt+", 0) == 0) {  // "alt+Return": the key with Alt held
        mod = SDL_KMOD_LALT;
        name.erase(0, 4);
      }
      const SDL_Scancode code = name.empty() ? SDL_SCANCODE_UNKNOWN : SDL_GetScancodeFromName(name.c_str());
      if (code == SDL_SCANCODE_UNKNOWN) {
        usage();
        return 2;
      }
      g_keys.push_back({static_cast<unsigned>(std::atoi(v.substr(0, c1).c_str())), code,
                        c2 == std::string::npos ? 6u : static_cast<unsigned>(std::atoi(v.substr(c2 + 1).c_str())), mod});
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
      overrides.emplace_back("window", v);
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
    } else if (a == "--win-battle") {
      g_swvDevWin = 1;  // DEV: destroy the enemies one by one whenever a player unit is in control
      if (i + 1 < argc && argv[i + 1][0] != '-') {
        g_swvDevWinTurn = std::atoi(argv[++i]);
      }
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
    } else if (a == "--user-dir") {
      swv_user_set_dir(next().c_str());
    } else if (a == "--log") {
      logPath = next();
    } else if (a == "--text-test") {
#ifdef _WIN32
      SetEnvironmentVariableW(L"SWV_TEXT_TEST", swv::upath::widen(next()).c_str());  // UTF-8 path: the wide environment
#else
      setenv("SWV_TEXT_TEST", next().c_str(), 1);
#endif
    } else if (a == "-h" || a == "--help") {
      usage();
      return 0;
    } else {
      std::fprintf(stderr, "[boot] unknown option %s\n", a.c_str());
      usage();
      return 2;
    }
  }

  // 3. settings file, then what the command line and the environment override for this run
  const std::string iniPath = swvpc::load(configPath, exe_dir());
  start_log_file(logPath, iniPath);
  if (const char* e = std::getenv("SWV_RENDER_SCALE")) {
    swvpc::override_value("render_scale", e);
  }
  if (const char* e = std::getenv("SWV_LIGHTING")) {
    swvpc::override_value("lighting", std::strcmp(e, "wii") == 0 || std::strcmp(e, "0") == 0 ? "wii" : "corrected");
  } else if (const char* e2 = std::getenv("SWV_SOFT_ADDITIVE")) {  // the variable's older name
    swvpc::override_value("lighting", std::atoi(e2) != 0 ? "corrected" : "wii");
  }
  if (const char* e = std::getenv("SWV_TEXT_EDGES")) {
    swvpc::override_value("text_edges", std::strcmp(e, "0") == 0 || std::strcmp(e, "original") == 0
                                            ? "original"
                                            : (std::strcmp(e, "solid") == 0 ? "solid" : "sharp"));
  }
  if (const char* e = std::getenv("SWV_MAP_WALK")) {
    swvpc::override_value("map_walk", std::strcmp(e, "0") == 0 || std::strcmp(e, "original") == 0 ? "original" : "free");
  }
  if (const char* e = std::getenv("SWV_GAME_VERSION")) {
    overrides.insert(overrides.begin(), {"game_version", e});
  }
  if (const char* e = std::getenv("SWV_BACKEND")) {  // auto|vulkan|d3d12|d3d11|null, for this run
    if (*e && !swvpc::override_value("backend", e)) {
      std::fprintf(stderr, "[boot] SWV_BACKEND=%s is not a backend (auto, vulkan, d3d12, d3d11, null): ignored\n", e);
    }
  }
  for (const auto& o : overrides) {
    if (!swvpc::override_value(o.first, o.second)) {
      std::fprintf(stderr, "[boot] '%s=%s' is not a setting with a valid value (keys and values: docs/options.md)\n",
                   o.first.c_str(), o.second.c_str());
      return 2;
    }
  }
  const WindowPlan wplan = plan_window();
  g_windowW = static_cast<unsigned>(wplan.w);
  g_windowH = static_cast<unsigned>(wplan.h);

  // 4. data root
  if (data.empty()) {
    data = swvpc::ufs::env("SWV_DATA");
  }
  if (data.empty()) {
    data = config_value("data");
  }
  if (data.empty()) {
    data = SWV_DEFAULT_DATA_ROOT;
  }
  if (!is_dir(data + "/DISK1") && !is_dir(data + "/disk1")) {
    std::fprintf(stderr,
                 "[boot] data root '%s' does not contain DISK1/. Pass --data DIR, set SWV_DATA, or put "
                 "data=DIR in sakurawars5.ini\n",
                 data.c_str());
#ifdef _WIN32
    // Started from Explorer the console closes at once: say it in a dialog too (SWV_NO_DIALOG=1: scripted runs)
    if (!std::getenv("SWV_NO_DIALOG")) {
      const std::string msg = "The game data was not found" + (data.empty() ? std::string() : " in\n" + data) +
                              ".\n\nCreate sakurawars5.ini next to sakurawars5.exe with the line\n\n    data=C:\\path\\to\\files\n\n"
                              "where 'files' is the folder of your own extracted disc that contains DISK1 "
                              "(or start with --data DIR, or set SWV_DATA). See README.txt.";
      MessageBoxW(nullptr, swv::upath::widen(msg).c_str(), L"Sakura Wars V", MB_OK | MB_ICONERROR);
    }
#endif
    return 1;
  }
  // The sound player's envelope table comes from the game objects (docs/sound.md, "Envelope tables"); zeros there
  // mean a build made with placeholder asset includes (installer/placeholder_assets.py), which is not a game to run.
  if (swv_snd_set_attack_table(swv_snd_attack_table_be) != 0) {
    std::fprintf(stderr,
                 "[boot] the sound envelope table in the game objects is not the one of main.dol (built with "
                 "placeholder asset includes?): this build cannot run. Build the game from your own disc "
                 "(docs/installer.md).\n");
#ifdef _WIN32
    if (!std::getenv("SWV_NO_DIALOG")) {
      MessageBoxW(nullptr,
                  L"This build of the game was made without the game's main.dol (placeholder asset includes) and "
                  L"cannot run. Install the game from your own disc with the installer.",
                  L"Sakura Wars V", MB_OK | MB_ICONERROR);
    }
#endif
    return 1;
  }
  swv_set_data_root(data.c_str());
  swv_cri_set_root(data.c_str());
  std::fprintf(stderr, "[boot] data root: %s\n", data.c_str());
  // Which game version: the base tree as it is, or the base tree with the complete set of the other version's
  // files laid over it (docs/options.md). Fixed for the whole run.
  swvpc::detect_data(data);
  {
    const swvpc::DataInfo& di = swvpc::data();
    const std::string want = swvpc::get().gameVersion;
    const std::string active = swvpc::active_version();
    if (active != di.base) {
      swv_set_data_overlay(di.overlayDir.c_str());
      swv_cri_set_overlay_root(di.overlayDir.c_str());
    }
    swvpc::ui_set_running_version(active);
    std::fprintf(stderr, "[boot] game version: %s (data root: %s; other version: %s)\n", swvpc::version_label(active),
                 swvpc::version_label(di.base),
                 di.overlayOk ? ("installed, " + std::to_string(di.overlayFiles) + " files in " + di.overlayDir).c_str()
                              : di.overlayWhy.c_str());
    if (!want.empty() && want != active) {
      std::fprintf(stderr, "[boot] game_version=%s is not available (%s): using %s\n", want.c_str(),
                   di.overlayWhy.c_str(), swvpc::version_label(active));
    }
  }

  swv_os_set_exit_handler(on_exit_handler);

  // 5. aurora
  AuroraConfig cfg{};
  cfg.appName = "Sakura Wars V";
  // aurora's own files go to sub-folders of the per-user folder (docs/options.md, "Where the game keeps things"):
  // config/ input.json (no imgui.ini: pc_options.cpp turns it off), cache/ pipeline_cache.db and dawn_cache*.db.
  // aurora copies both strings; it does not create the folders (SDL_GetPrefPath, its default, would).
  char userPath[4096], cachePath[4096];
  swv_user_subdir("config", userPath, sizeof userPath);
  swv_user_subdir("cache", cachePath, sizeof cachePath);
  cfg.userPath = userPath;
  cfg.cachePath = cachePath;
  // The graphics backend (docs/options.md, "Graphics backend"): backend= / --set backend= / SWV_BACKEND; Windows:
  // Vulkan, else Direct3D 12, else Direct3D 11; Linux: Vulkan. --null: Dawn's Null backend.
  swvpc::backend_prepare(cfg, g_null, iniPath);
  cfg.vsync = swvpc::get().vsync;  // default off: VIWaitForRetrace paces at 59.94 Hz
  cfg.startFullscreen = swvpc::get().fullscreen;
  cfg.imGuiInitCallback = [](const AuroraWindowSize*) { swvpc::ui_init_fonts(); };
  cfg.emulateXfb = true;  // the game clears the EFB with a GXCopyTex right after GXCopyDisp
  cfg.windowWidth = g_windowW;
  cfg.windowHeight = g_windowH;
  // aurora takes a position only when both coordinates are >= 0 (else the system places the window): a window
  // restored onto a display left of or above the primary one is moved there right after it is created
  cfg.windowPosX = wplan.placed && wplan.x >= 0 && wplan.y >= 0 ? wplan.x : -1;
  cfg.windowPosY = wplan.placed && wplan.x >= 0 && wplan.y >= 0 ? wplan.y : -1;
  cfg.logCallback = on_aurora_log;
  cfg.logLevel = LOG_INFO;
  cfg.gxProcessingMode = GX_PROCESSING_THREAD;
  cfg.mem1Size = 0;  // MEM1/MEM2 are ours, at the Wii addresses
  cfg.mem2Size = 0;
  swv_gfx_pipeline_setup();  // compile threads, wait budget, cache stamp (platform/gfx/src/pso.cpp)
  char* aargv[] = {argv[0], nullptr};
  const AuroraInfo info = aurora_initialize(1, aargv, &cfg);
  std::fprintf(stderr, "[boot] aurora backend %d, window %ux%u\n", (int)info.backend, info.windowSize.width,
               info.windowSize.height);
  if (info.window) {
    SDL_SetWindowTitle(info.window, "Sakura Wars V: So Long, My Love");
    if (wplan.placed && (wplan.x < 0 || wplan.y < 0)) {
      SDL_SetWindowPosition(info.window, wplan.x, wplan.y);
    }
  }
  swvpc::backend_started(info, g_adapterName);  // no backend at all: says so and exits (status 4)
  g_backend = info.backend;
  log_display_summary("start");

  if (info.window) {
    SDL_AddEventWatch(on_sdl_event, nullptr);
  }
  swvpc::ui_set_enabled(!g_null && info.window != nullptr);
  swvpc::ui_set_exit_callback(on_window_close);
  swv_gfx_set_ui_callback(swvpc::ui_frame);

  // 6. graphics bridge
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

  // 7. audio (nw4r::snd replacement + CRI mixed in); the CRI server starts on the game's first CRI call
  if (swv_audio_init() != 0) {
    std::fprintf(stderr, "[boot] no audio device: running silent\n");
  }
  swvpc::apply_runtime();  // volumes, internal resolution, lighting
  std::fprintf(stderr, "[boot] settings: %s\n", iniPath.c_str());
  std::fprintf(stderr, "[boot] per-user folder: %s (saves: %s)\n", swv_user_dir(), swv_nand_root());

  // 8. the game, on the Wii main thread, with a Wii-like argv
  static char arg0[] = "main.dol";
  char* gargv[] = {arg0, nullptr};
  std::fprintf(stderr, "[boot] entering the game's main\n");
  const int rc = swv_game_main(1, gargv);
  std::fprintf(stderr, "[boot] the game's main returned %d\n", rc);
  exit_now(rc);
}

// The game's wrist-strap screen (SysStrap, decomp text_800E0908.cpp) asks this once it has loaded its pictures.
// The port does not show the screen (docs/deviations/README.md); SWV_STRAP_SCREEN=1 shows it as the Wii does.
extern "C" int swv_pc_skip_strap_screen(void) {
  static const int skip = [] {
    const char* e = std::getenv("SWV_STRAP_SCREEN");
    return (e != nullptr && std::atoi(e) != 0) ? 0 : 1;
  }();
  return skip;
}
