// gfx_test host side: what workstream G's boot code does (aurora_initialize, swv_gfx_init), then the
// "game" (game_side.c). Options:
//   --disc DIR      DISK1 directory (default: $SWV_DISC or ../SakuraWarsVWii/DATA/files/DISK1)
//   --frames N      frames to run (default 240; 0 = until the window is closed)
//   --shot F:PATH   after frame F, save a screenshot of the window to PATH (ImageMagick `import`); repeatable
//   --synthetic     generated textures only (no game art; for screenshots kept in the repo)
//   --null          Dawn Null backend (no window output)
#include <aurora/aurora.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_video.h>

#include "swv/gfx.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

extern "C" int game_main(void);

namespace {
std::string g_disc;
int g_frames = 240;
bool g_null = false;
bool g_synth = false;
struct Shot {
  unsigned frame;
  std::string path;
};
std::vector<Shot> g_shots;
std::chrono::steady_clock::time_point g_t0;

void log_cb(AuroraLogLevel level, const char* module, const char* msg, unsigned int len) {
  if (level < LOG_WARNING) {
    return;
  }
  static const char* names[] = {"DEBUG", "INFO", "WARNING", "ERROR", "FATAL"};
  std::fprintf(stderr, "[%s: %s] %.*s\n", names[level], module, (int)len, msg);
  if (level == LOG_FATAL) {
    std::abort();
  }
}
} // namespace

extern "C" const char* host_disc_root(void) { return g_disc.c_str(); }
extern "C" int host_frames(void) { return g_frames; }
extern "C" int host_synthetic(void) { return g_synth ? 1 : 0; }

extern "C" void host_after_present(unsigned frame) {
  if (frame == 0) {
    g_t0 = std::chrono::steady_clock::now();
  }
  if (frame == 120 || (g_frames > 0 && frame + 1 == static_cast<unsigned>(g_frames))) {
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_t0).count();
    SwvGfxStats st;
    swv_gfx_get_stats(&st);
    std::printf("gfx_test: frame %u: %.2f fps over %u frames; prims %u (forced %u), fifo dropped %u, "
                "texobj rebuilds %u\n",
                frame, frame / s, frame, st.prims, st.prims_forced, st.fifo_dropped, st.texobj_rebuilds);
  }
  for (const auto& s : g_shots) {
    if (s.frame == frame && !g_null) {
      SDL_Window* w = aurora_get_window();
      const Sint64 xid = SDL_GetNumberProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
      char cmd[1024];
      std::snprintf(cmd, sizeof cmd, "import -window 0x%llx '%s'", (unsigned long long)xid, s.path.c_str());
      const int rc = std::system(cmd);
      std::printf("gfx_test: screenshot frame %u -> %s (%s)\n", frame, s.path.c_str(), rc == 0 ? "ok" : "FAILED");
    }
  }
}

int main(int argc, char** argv) {
  if (const char* e = std::getenv("SWV_DISC")) {
    g_disc = e;
  } else {
    g_disc = "../SakuraWarsVWii/DATA/files/DISK1";
  }
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--disc") && i + 1 < argc) {
      g_disc = argv[++i];
    } else if (!std::strcmp(argv[i], "--frames") && i + 1 < argc) {
      g_frames = std::atoi(argv[++i]);
    } else if (!std::strcmp(argv[i], "--shot") && i + 1 < argc) {
      std::string a = argv[++i];
      const auto c = a.find(':');
      g_shots.push_back({static_cast<unsigned>(std::atoi(a.substr(0, c).c_str())), a.substr(c + 1)});
    } else if (!std::strcmp(argv[i], "--synthetic")) {
      g_synth = true;
    } else if (!std::strcmp(argv[i], "--null")) {
      g_null = true;
    }
  }

  AuroraConfig cfg{};
  cfg.appName = "swv_gfx_test";
  cfg.desiredBackend = g_null ? BACKEND_NULL : BACKEND_AUTO;
  cfg.vsync = false;       // VIWaitForRetrace paces
  cfg.emulateXfb = true;   // required: the game clears the EFB right after GXCopyDisp
  cfg.windowWidth = 640;
  cfg.windowHeight = 480;
  cfg.logCallback = log_cb;
  cfg.logLevel = LOG_INFO;
  cfg.gxProcessingMode = GX_PROCESSING_THREAD;
  cfg.mem1Size = 0;
  cfg.mem2Size = 0;
  const AuroraInfo info = aurora_initialize(argc, argv, &cfg);
  std::printf("gfx_test: sizeof(void*)=%zu backend=%d window=%ux%u\n", sizeof(void*), (int)info.backend,
              info.windowSize.width, info.windowSize.height);
  swv_gfx_init();
  const int rc = game_main();
  aurora_shutdown();
  std::printf("gfx_test: %s\n", rc == 0 ? "OK" : "FAILED");
  return rc;
}
