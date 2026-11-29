// Pipelines (aurora "pipeline state objects"): compile threads, the per-frame wait for pipelines that are not
// compiled yet, the stamp of the pipeline caches, and the log lines about them. docs/gfx_bridge.md, "Pipelines and
// caches".
//
// aurora compiles a render pipeline for every new combination of GX state on a worker thread and, by default,
// skips the draws whose pipeline is not ready yet. On a first run (no per-user cache) a new 3D scene then stays
// black or partly drawn until its pipelines are compiled: a few frames on Vulkan, seconds on Direct3D 12 (an HLSL
// compile per pipeline). Three measures (aurora-0006-pipeline-wait-stats.patch):
//   * draws wait for their pipeline, up to a budget per frame (SWV_PSO_WAIT, ms; default kDefaultWaitMs):
//     a short hitch with a complete picture instead of missing objects;
//   * more than one compile thread (SWV_PSO_THREADS; default: half the processors, 1..4);
//   * the pre-warm list shipped with the game (initial_pipeline_cache.db next to the program, made from
//     data/pipelines/pipelines.txt by tools/pso_list.py): aurora compiles it in the background from start-up,
//     before the game needs it; it is used only when its stamp equals this build's (SWV_PSO_STAMP).
#include "bridge.hpp"

#include <dolphin/gx/GXAurora.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>

#ifndef SWV_PSO_STAMP
#define SWV_PSO_STAMP ""
#endif

namespace {
constexpr unsigned kDefaultWaitMs = 1000;
constexpr int kMaxEventLines = 200;  // per-frame wait / skip lines before only the 600-frame summary remains

unsigned s_waitMs = kDefaultWaitMs;
unsigned s_threads = 1;
bool s_trace = false;

unsigned env_uint(const char* name, unsigned def, unsigned lo, unsigned hi) {
  const char* v = std::getenv(name);
  if (v == nullptr || *v == '\0') {
    return def;
  }
  char* end = nullptr;
  const long n = std::strtol(v, &end, 10);
  if (end == v || n < 0) {
    return def;
  }
  return std::clamp(static_cast<unsigned>(n), lo, hi);
}
}  // namespace

// Before aurora_initialize (main.cpp).
extern "C" void swv_gfx_pipeline_setup(void) {
  const char* t = std::getenv("SWV_TRACE");
  s_trace = t && (std::strstr(t, "pso") || std::strstr(t, "all"));
  const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
  s_threads = env_uint("SWV_PSO_THREADS", std::clamp(hw / 2, 1u, 4u), 1, 16);
  s_waitMs = env_uint("SWV_PSO_WAIT", kDefaultWaitMs, 0, 60000);
  AuroraSetPipelineThreads(s_threads);
  AuroraSetPipelineWaitBudget(s_waitMs);
  AuroraSetPipelineCacheStamp(SWV_PSO_STAMP);
}

namespace swv::gfx {

// After each presented frame (vi.cpp).
void pso_frame(unsigned frame) {
  using Clock = std::chrono::steady_clock;
  static const auto t0 = Clock::now();
  static AuroraPipelineStats prev{};
  static AuroraPipelineStats lastSummary{};
  static int eventLines = 0;
  static bool warmupSeen = false, warmupDone = false;
  AuroraPipelineStats st{};
  AuroraGetPipelineStats(&st);
  const double secs = std::chrono::duration<double>(Clock::now() - t0).count();

  if (frame == 1) {
    std::fprintf(stderr,
                 "[gfx] pipelines: %u known configurations (bundled list + per-user cache), %u queued for warm-up, "
                 "%u compile threads, wait budget %u ms per frame, stamp %s\n",
                 st.known, st.queuedBackground + st.queued, st.workers, s_waitMs,
                 SWV_PSO_STAMP[0] ? SWV_PSO_STAMP : "(none)");
    warmupSeen = st.known > 0;  // a warm-up that finished before the first frame is reported too
  }
  if (st.queuedBackground > 0) {
    warmupSeen = true;
  } else if (warmupSeen && !warmupDone) {
    warmupDone = true;
    std::fprintf(stderr,
                 "[gfx] pipeline warm-up done at frame %u (%.1f s): %u pipelines compiled, %.1f s compile time on %u "
                 "threads, slowest %u ms\n",
                 frame, secs, st.compiled, st.compileUs / 1e6, st.workers, st.compileMsMax);
  }

  const unsigned waited = st.waited - prev.waited;
  const unsigned waitMs = static_cast<unsigned>((st.waitUs - prev.waitUs + 500) / 1000);
  const unsigned timeouts = st.waitTimeouts - prev.waitTimeouts;
  const unsigned skipped = st.drawsSkipped - prev.drawsSkipped;
  if ((waitMs > 0 || skipped > 0 || timeouts > 0) && eventLines < kMaxEventLines) {
    ++eventLines;
    char extra[160] = "";
    if (timeouts > 0) {
      std::snprintf(extra, sizeof extra, ", budget used up (%u still compiling)", timeouts);
    }
    if (skipped > 0) {
      const size_t n = std::strlen(extra);
      std::snprintf(extra + n, sizeof extra - n, ", %u draws skipped (pipeline not ready)", skipped);
    }
    if (waited > 0 || waitMs > 0) {
      std::fprintf(stderr, "[gfx] frame %u: waited %u ms for %u pipelines%s\n", frame, waitMs, waited, extra);
    } else {
      std::fprintf(stderr, "[gfx] frame %u: %s\n", frame, extra + 2);
    }
    if (eventLines == kMaxEventLines) {
      std::fprintf(stderr, "[gfx] (no more per-frame pipeline lines: see the 600-frame summaries)\n");
    }
  }
  if (s_trace && (st.compiled != prev.compiled || st.missed != prev.missed || st.drawsSkipped != prev.drawsSkipped ||
                  st.queued != prev.queued)) {
    std::fprintf(stderr,
                 "[pso] f%u %.3f s: compiled %u (+%u, for draws %u) missed +%u waited +%u (%.1f ms) timeouts +%u "
                 "skipped +%u queue %u bg %u known %u compile %.1f ms total, max %u ms\n",
                 frame, secs, st.compiled, st.compiled - prev.compiled, st.compiledForDraws, st.missed - prev.missed,
                 waited, (st.waitUs - prev.waitUs) / 1000.0, timeouts, skipped, st.queued, st.queuedBackground,
                 st.known, st.compileUs / 1000.0, st.compileMsMax);
  }
  if (frame % 600 == 0 && (st.compiled != lastSummary.compiled || st.waitUs != lastSummary.waitUs ||
                           st.drawsSkipped != lastSummary.drawsSkipped)) {
    std::fprintf(stderr,
                 "[gfx] pipelines at frame %u: %u compiled (%u asked for by draws before they were ready), waited "
                 "%.0f ms in all (%u times, %u budget ends), %u draws skipped, %u known, queue %u + warm-up %u\n",
                 frame, st.compiled, st.compiledForDraws, st.waitUs / 1000.0, st.waited, st.waitTimeouts,
                 st.drawsSkipped, st.known, st.queued, st.queuedBackground);
    lastSummary = st;
  }
  prev = st;
}

}  // namespace swv::gfx
