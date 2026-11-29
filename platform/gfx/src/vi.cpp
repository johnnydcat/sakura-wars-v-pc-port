// VI: retrace emulation, frame presentation and pacing.
//
// aurora has no retrace. The retrace counter is derived from a monotonic clock started by swv_gfx_init:
// count = floor((now - t0) / period), period = 1001/60000 s (59.94 Hz). VIWaitForRetrace blocks until the
// counter passes its value at entry, exactly like the hardware (so the game's IzVIWaitRetraceCount loop and
// its 30/60 fps "interval" logic keep working). The first wait after VISetNextFrameBuffer/VIFlush presents
// the frame the game drew:
//
//   VIWaitForRetrace:
//     swv_sched_leave()            other Wii threads may run while we block
//     swv_frame_present()          aurora_end_frame, aurora_update (events), aurora_begin_frame
//     sleep until the next tick
//     swv_sched_enter()
//     pre/post retrace callbacks   under swv_irq_disable, once per elapsed tick (at most 4)
//
// Only the GX thread (the one that called GXInit / swv_gfx_init) presents and pumps events; a wait on any
// other thread only paces.
#include "bridge.hpp"
#include "swv/gfx.h"
#include "swv/platform.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <thread>

namespace swv::gfx {
namespace {
using Clock = std::chrono::steady_clock;

Clock::time_point s_t0 = Clock::now();
double s_period = 1001.0 / 60000.0;  // seconds per retrace; 0 = no limiter
u32 s_presentedCount = 0;            // retrace counter when the limiter is off
std::thread::id s_gxThread;
bool s_gxThreadSet = false;
bool s_frameOpen = false;
bool s_pendingPresent = false;
bool s_black = false;
bool s_paused = false;
void* s_nextFb = nullptr;
void* s_curFb = nullptr;
VIRetraceCallback s_preCb = nullptr;
VIRetraceCallback s_postCb = nullptr;
u32 s_lastCbCount = 0;
void (*s_exitCb)() = nullptr;
void (*s_presentHook)(unsigned) = nullptr;
int (*s_uiCb)(void) = nullptr;
std::atomic<bool> s_exitRequested{false};

u32 retrace_count() {
  if (s_period <= 0) {
    return s_presentedCount;
  }
  const double t = std::chrono::duration<double>(Clock::now() - s_t0).count();
  return static_cast<u32>(t / s_period);
}

void sleep_until_tick(u32 tick) {
  if (s_period <= 0) {
    return;
  }
  const auto deadline = s_t0 + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(tick * s_period));
  // coarse sleep, then a short spin for accuracy
  for (;;) {
    const auto now = Clock::now();
    if (now >= deadline) {
      return;
    }
    const auto left = deadline - now;
    if (left > std::chrono::microseconds(1500)) {
      std::this_thread::sleep_for(left - std::chrono::microseconds(1000));
    } else {
      std::this_thread::yield();
    }
  }
}

void handle_events() {
  for (const AuroraEvent* ev = aurora_update(); ev && ev->type != AURORA_NONE; ++ev) {
    switch (ev->type) {
    case AURORA_EXIT:
      s_exitRequested = true;
      break;
    case AURORA_PAUSED:
      s_paused = true;
      break;
    case AURORA_UNPAUSED:
      s_paused = false;
      break;
    case AURORA_WINDOW_RESIZED: {
      const AuroraWindowSize& w = ev->windowSize;
      u32 rw = 0, rh = 0;
      AuroraGetRenderSize(&rw, &rh);
      log("window resized: %ux%u (%ux%u pixels), frame buffer %ux%u, render size %ux%u", w.width, w.height,
          w.native_fb_width, w.native_fb_height, w.fb_width, w.fb_height, rw, rh);
      break;
    }
    default:
      break;
    }
  }
}

// Internal resolution. The game is written for a 640x480 EFB and uses it 1:1 in places: the previous frame is fed
// back through an EFB copy (ADV fades), event CGs are 64-texel tiles drawn edge to edge. At a content scale that
// is not an integer those effects resample on every frame / leave seams. So the EFB is rendered at an integer
// multiple N of 640x480 (the smallest that covers the 4:3 picture in the window) and aurora scales that once to
// the window at present. SWV_RENDER_SCALE=N fixes N; SWV_RENDER_SCALE=0 renders at the window's own size (as
// before; sharpest, but with the artefacts above when the window is not a multiple of 640x480).
std::atomic<int> s_scaleSetting{-2};  // swv_gfx_set_render_scale: -2 = not set, the environment decides
void update_render_scale() {
  static const int envFixed = [] {
    const char* v = std::getenv("SWV_RENDER_SCALE");
    return v ? std::atoi(v) : -1;
  }();
  static int applied = -1;
  const int set = s_scaleSetting.load(std::memory_order_relaxed);
  const int fixed = set == -2 ? envFixed : set;
  int n = fixed;
  if (fixed < 0) {
    const AuroraWindowSize ws = aurora_get_window_size();
    const u32 w = ws.native_fb_width, h = ws.native_fb_height;
    if (w == 0 || h == 0) {
      return;
    }
    const u32 pictureW = std::min<u32>(w, (h * 4 + 2) / 3);  // width of the 4:3 picture in the window
    n = static_cast<int>((pictureW + 639) / 640);
    n = std::clamp(n, 1, 6);
  }
  if (n != applied) {
    applied = n;
    VISetFrameBufferScale(static_cast<float>(n));  // 0: follow the window
  }
}

void begin_frame_blocking(bool held = false) {
  if (!held) {  // while the host's UI holds the game the frame buffer keeps its size: the picture must stay
    update_render_scale();
  }
  while (!aurora_begin_frame()) {  // minimized / surface lost: keep pumping
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    handle_events();
    if (s_exitRequested) {
      break;
    }
  }
  s_frameOpen = true;
  vtx_frame_begun();
}

void present_black() {
  // VISetBlack(TRUE): overwrite the EFB and the XFB copy with black before presenting.
  GXColor black{0, 0, 0, 255};
  GXClear(GX_TRUE, GX_TRUE, GX_FALSE, black, 0xFFFFFF);
  shot_capture();  // a screenshot of this frame is black too
  GXCopyDisp(s_nextFb, GX_FALSE);
}

void dispatch_exit() {
  if (!s_exitRequested) {
    return;
  }
  static bool dispatched = false;
  if (dispatched) {
    return;
  }
  dispatched = true;
  if (s_exitCb) {
    s_exitCb();
  } else {
    log("window closed: exiting");
    std::exit(0);
  }
}
} // namespace

bool trace_gx() {
  static const bool on = [] {
    const char* t = std::getenv("SWV_TRACE");
    return t && (std::strstr(t, "gx") || std::strstr(t, "all"));
  }();
  return on;
}

bool on_gx_thread() { return !s_gxThreadSet || std::this_thread::get_id() == s_gxThread; }
void set_gx_thread() {
  s_gxThread = std::this_thread::get_id();
  s_gxThreadSet = true;
}
bool frame_open() { return s_frameOpen; }

} // namespace swv::gfx

using namespace swv::gfx;

extern "C" int swv_gfx_init(void) {
  set_gx_thread();
  s_t0 = Clock::now();
  vtx_init();
  // Keep the game's 4:3 picture (640x480 VI mode) when the window has another shape: aurora then renders into a
  // content framebuffer of the render mode's aspect, presents it centred (letterbox/pillarbox) and maps the
  // mouse pointer (IR) through the same rectangle. aurora only applies this once a policy has been set; without
  // it the picture is stretched to the window.
  AuroraSetViewportPolicy(AURORA_VIEWPORT_FIT);
  begin_frame_blocking();
  return 0;
}

// Game-side query (decomp DivCg_Draw): how much larger than the Wii's 640-wide EFB the picture is rendered.
extern "C" float swv_gfx_content_scale(void) {
  u32 w = 0, h = 0;
  AuroraGetRenderSize(&w, &h);
  return w > 640 ? static_cast<float>(w) / 640.0f : 1.0f;
}

extern "C" void swv_gfx_set_exit_callback(void (*cb)(void)) { s_exitCb = cb; }
extern "C" void swv_gfx_set_present_hook(void (*fn)(unsigned frame)) { s_presentHook = fn; }
extern "C" void swv_gfx_set_ui_callback(int (*fn)(void)) { s_uiCb = fn; }
// Host setting (the port's options): internal resolution as SWV_RENDER_SCALE (N = N x 640x480, 0 = the window's
// own size, -1 = automatic); -2 = back to the default (the environment variable, else automatic).
extern "C" void swv_gfx_set_render_scale(int n) { s_scaleSetting.store(n < -2 ? -2 : (n > 8 ? 8 : n)); }
extern "C" int swv_gfx_exit_requested(void) { return s_exitRequested ? 1 : 0; }
extern "C" void swv_gfx_set_retrace_rate(double hz) {
  const u32 now = retrace_count();
  s_period = hz > 0 ? 1.0 / hz : 0.0;
  s_presentedCount = now;
  if (s_period > 0) {  // keep the counter continuous
    s_t0 = Clock::now() - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(now * s_period));
  }
}

// Contract (platform.h): present the frame the game drew and open the next one. GX thread only.
extern "C" void swv_frame_present(void) {
  if (!on_gx_thread()) {
    return;
  }
  int hold = 0;
  if (s_frameOpen) {
    gx_pre("swv_frame_present");
    if (s_black) {
      present_black();
    }
    tex_flush_retired();
    if (s_uiCb) {
      hold = s_uiCb();  // the host's Dear ImGui drawing for this frame; non-zero: hold the game (see below)
    }
    aurora_end_frame();
    s_frameOpen = false;
    ++g_stats.frames;
    shot_frame_presented();
    text_test_poll();
    pso_frame(g_stats.frames);
    if (s_presentHook) {
      s_presentHook(g_stats.frames);
    }
    if (trace_gx()) {
      static Trace acc{};
      for (int i = 0; i < 8; ++i) {
        acc.primsByFmt[i] += g_trace.primsByFmt[i];
        acc.primsByType[i] += g_trace.primsByType[i];
      }
      for (int i = 0; i < 16; ++i) {
        acc.texLoads[i] += g_trace.texLoads[i];
      }
      acc.dlCalls += g_trace.dlCalls;
      g_trace = Trace{};
      if (g_stats.frames % 120 == 0) {
        std::fprintf(stderr,
                     "[gx] frame %u, per 120 frames: prims by fmt %u/%u/%u/%u/%u/%u/%u/%u, by type quads %u tris %u "
                     "strip %u fan %u lines %u strip %u pts %u, DL calls %u, tex loads I4 %u I8 %u IA4 %u IA8 %u 565 %u "
                     "5A3 %u RGBA8 %u CI4 %u CI8 %u CI14 %u CMPR %u\n",
                     g_stats.frames, acc.primsByFmt[0], acc.primsByFmt[1], acc.primsByFmt[2], acc.primsByFmt[3],
                     acc.primsByFmt[4], acc.primsByFmt[5], acc.primsByFmt[6], acc.primsByFmt[7], acc.primsByType[0],
                     acc.primsByType[2], acc.primsByType[3], acc.primsByType[4], acc.primsByType[5],
                     acc.primsByType[6], acc.primsByType[7], acc.dlCalls, acc.texLoads[0], acc.texLoads[1],
                     acc.texLoads[2], acc.texLoads[3], acc.texLoads[4], acc.texLoads[5], acc.texLoads[6],
                     acc.texLoads[8], acc.texLoads[9], acc.texLoads[10], acc.texLoads[14]);
        acc = Trace{};
      }
    }
  }
  handle_events();
  while (s_paused && !s_exitRequested) {  // focus lost with pauseOnFocusLost: hold the game here
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
    handle_events();
  }
  // The host's UI holds the game (the port's settings screen): the game thread stays here and the picture the
  // game showed last is presented again every 1/60 s with the UI on top (aurora keeps the XFB). Each of these
  // passes counts as a presented frame for the present hook, so that scripted input still arrives. The VI clock
  // is moved on by the time spent here: the game sees no jump in its retrace counter.
  if (hold && s_uiCb && !s_exitRequested) {
    const auto heldFrom = Clock::now();
    while (hold && !s_exitRequested) {
      begin_frame_blocking(true);
      if (s_exitRequested) {
        break;
      }
      hold = s_uiCb();
      aurora_end_frame();
      s_frameOpen = false;
      ++g_stats.frames;
      if (s_presentHook) {
        s_presentHook(g_stats.frames);
      }
      handle_events();
      std::this_thread::sleep_for(std::chrono::microseconds(16000));
    }
    s_t0 += Clock::now() - heldFrom;
  }
  begin_frame_blocking();
}

// ---- VI API (game ABI = SDK ABI)
SWV_GAME(void, VIInit, (void)) {
  VIInit();
  if (!s_gxThreadSet) {
    set_gx_thread();
  }
}
SWV_GAME(void, VIConfigure, (const GXRenderModeObj* rm)) { VIConfigure(rm); }
SWV_GAME(void, VIConfigurePan, (u16 x, u16 y, u16 w, u16 h)) { VIConfigurePan(x, y, w, h); }
SWV_GAME(void, VIFlush, (void)) {
  s_pendingPresent = true;
  VIFlush();
}
SWV_GAME(void, VISetNextFrameBuffer, (void* fb)) {
  s_nextFb = fb;
  s_pendingPresent = true;
}
SWV_GAME(void*, VIGetNextFrameBuffer, (void)) { return s_nextFb; }
SWV_GAME(void*, VIGetCurrentFrameBuffer, (void)) { return s_curFb; }
SWV_GAME(void, VISetBlack, (BOOL black)) { s_black = black != 0; }
SWV_GAME(u32, VIGetRetraceCount, (void)) { return retrace_count(); }
SWV_GAME(u32, VIGetTvFormat, (void)) { return 0; }  // NTSC (the game scales by 1.2 for PAL)
SWV_GAME(u32, VIGetScanMode, (void)) { return 2; }  // progressive (both branches pick the same render mode)
SWV_GAME(u32, VIGetNextField, (void)) { return 1; }
SWV_GAME(u32, VIGetDTVStatus, (void)) { return 1; }
SWV_GAME(VIRetraceCallback, VISetPreRetraceCallback, (VIRetraceCallback cb)) {
  const int lv = swv_irq_disable();
  VIRetraceCallback old = s_preCb;
  s_preCb = cb;
  swv_irq_restore(lv);
  return old;
}
SWV_GAME(VIRetraceCallback, VISetPostRetraceCallback, (VIRetraceCallback cb)) {
  const int lv = swv_irq_disable();
  VIRetraceCallback old = s_postCb;
  s_postCb = cb;
  swv_irq_restore(lv);
  return old;
}

SWV_GAME(void, VIWaitForRetrace, (void)) {
  const u32 start = retrace_count();
  const bool present = s_pendingPresent && on_gx_thread();
  swv_sched_leave();
  if (present) {
    s_pendingPresent = false;
    swv_frame_present();
    s_curFb = s_nextFb;
    ++s_presentedCount;
  }
  sleep_until_tick(start + 1);
  swv_sched_enter();
  if (on_gx_thread()) {
    dispatch_exit();
  }
  // retrace "interrupts" that elapsed while we waited
  const u32 now = retrace_count();
  if ((s_preCb || s_postCb) && now != s_lastCbCount) {
    u32 n = now - s_lastCbCount;
    if (n > 4) {
      n = 4;
    }
    for (u32 c = now - n + 1; c <= now; ++c) {
      const int lv = swv_irq_disable();
      if (s_preCb) {
        s_preCb(c - 1);
      }
      if (s_postCb) {
        s_postCb(c);
      }
      swv_irq_restore(lv);
    }
  }
  s_lastCbCount = now;
}
