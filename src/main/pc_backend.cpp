// The graphics backend: the order aurora tries, the reasons, the fallbacks. See pc_backend.h and docs/options.md,
// "Graphics backend".
//
// Order (Windows build): Vulkan, Direct3D 12, Direct3D 11. A backend chosen in the settings is tried first and the
// others follow (a start that fails is worse than one on another backend; the log and the screen say it). A backend
// listed in backend_auto_avoid= (it failed after start-up, or a start on it never got through its first 600
// frames) goes to the end of the automatic order. The Linux build has Vulkan only. Null is never in the order: it
// draws nothing, so "no backend works" is reported as such instead of a black window.
#include "pc_backend.h"
#include "pc_fs.h"

#include "pc_log.h"
#include "pc_settings.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <mutex>
#include <thread>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <io.h>
#define swv_exit _exit
#else
#include <unistd.h>
#define swv_exit _exit
#endif

namespace swvpc {
namespace {
constexpr unsigned kGoodFrames = 600;  // a start that presents this many frames counts as good (10 s)

struct Attempt {
  AuroraBackend backend;
  std::vector<std::string> messages;  // its warnings and errors
};

bool g_null = false;
int g_setting = BK_AUTO;               // the setting this run started with
int g_forced = BK_AUTO;                // the setting, if it named a backend of this build
std::vector<AuroraBackend> g_base;     // the backends of this build, in the automatic order
std::vector<AuroraBackend> g_order;    // what aurora is asked to try
std::vector<AuroraBackend> g_avoid;    // backend_auto_avoid=
std::vector<AuroraBackend> g_testFail; // SWV_BACKEND_TEST_FAIL
unsigned g_testLostFrame = 0;          // SWV_BACKEND_TEST_LOST
std::vector<Attempt> g_attempts;
std::vector<std::string> g_preMessages;  // warnings before the first attempt (window creation)
AuroraBackend g_used = BACKEND_AUTO;
std::string g_adapter;
std::string g_note;                    // for the screen: why the backend in use is not the first of the order
std::atomic<bool> g_running{false};
std::atomic<bool> g_dying{false};
std::atomic<unsigned> g_frame{0};
std::string g_markerPath;              // next to the ini: the backend of a start in progress
bool g_useMarker = false;

const char* display_name(AuroraBackend b) {
  switch (b) {
  case BACKEND_VULKAN: return "Vulkan";
  case BACKEND_D3D12: return "Direct3D 12";
  case BACKEND_D3D11: return "Direct3D 11";
  case BACKEND_NULL: return "Null";
  default: return "?";
  }
}
const char* ini_name(AuroraBackend b) {
  switch (b) {
  case BACKEND_VULKAN: return "vulkan";
  case BACKEND_D3D12: return "d3d12";
  case BACKEND_D3D11: return "d3d11";
  default: return "";
  }
}
AuroraBackend from_setting(int s) {
  switch (s) {
  case BK_VULKAN: return BACKEND_VULKAN;
  case BK_D3D12: return BACKEND_D3D12;
  case BK_D3D11: return BACKEND_D3D11;
  case BK_NULL: return BACKEND_NULL;
  default: return BACKEND_AUTO;
  }
}
// the same spellings as backend=
AuroraBackend from_name(const std::string& n) {
  Settings s;
  return !n.empty() && parse_setting("backend", n, &s) ? from_setting(s.backend) : BACKEND_AUTO;
}
bool has(const std::vector<AuroraBackend>& v, AuroraBackend b) { return std::find(v.begin(), v.end(), b) != v.end(); }

std::vector<AuroraBackend> parse_list(const std::string& s) {
  std::vector<AuroraBackend> out;
  size_t p = 0;
  while (p <= s.size()) {
    size_t q = s.find(',', p);
    if (q == std::string::npos) {
      q = s.size();
    }
    std::string t = s.substr(p, q - p);
    while (!t.empty() && t.front() == ' ') t.erase(t.begin());
    while (!t.empty() && t.back() == ' ') t.pop_back();
    const AuroraBackend b = from_name(t);
    if (b != BACKEND_AUTO && b != BACKEND_NULL && !has(out, b)) {
      out.push_back(b);
    }
    p = q + 1;
  }
  return out;
}
std::string list_text(const std::vector<AuroraBackend>& v, const char* sep, bool display) {
  std::string s;
  for (AuroraBackend b : v) {
    s += (s.empty() ? "" : sep);
    s += display ? display_name(b) : ini_name(b);
  }
  return s;
}

void save_avoid() {
  set_ini_value("backend_auto_avoid", list_text(g_avoid, ",", false));
}

void write_marker(AuroraBackend b) {
  if (!g_useMarker) {
    return;
  }
  if (FILE* f = ufs::fopen(g_markerPath, "w")) {
    std::fprintf(f, "%s\n", ini_name(b));
    std::fclose(f);
  }
}
void remove_marker() {
  if (g_useMarker) {
    ufs::remove(g_markerPath);
  }
}

// The first line of a message (Dawn appends " - While ..." context and "at function (file:line)" lines).
std::string one_line(std::string s) {
  const auto nl = s.find('\n');
  if (nl != std::string::npos) {
    s = s.substr(0, nl);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\r')) {
    s.pop_back();
  }
  if (s.find("vulkan-1.dll") != std::string::npos && s.find("Error: 126") != std::string::npos) {
    return "no Vulkan driver installed: vulkan-1.dll not found";
  }
  for (char& c : s) {
    if (c == '\n' || c == '\r' || c == '\t') {
      c = ' ';
    }
  }
  if (s.size() > 240) {
    s = s.substr(0, 237) + "...";
  }
  return s;
}

// The reason an attempt failed, from what aurora and Dawn logged during it.
std::string reason_of(const Attempt& a) {
  for (const std::string& m : a.messages) {
    if (m.rfind("Adapter refused: ", 0) == 0) {
      return m.substr(17);
    }
    if (m.rfind("Ignoring CPU adapter: ", 0) == 0) {
      return "only a software renderer (" + m.substr(22) + ")";
    }
  }
  // Dawn's own words (WebGPU message: ...) are the most specific, then aurora's
  for (const std::string& m : a.messages) {
    if (m.rfind("WebGPU message: ", 0) == 0) {
      return one_line(m.substr(16));
    }
  }
  for (const std::string& m : a.messages) {
    for (const char* p : {"Device request failed: ", "Adapter request failed: "}) {
      if (m.rfind(p, 0) == 0) {
        return one_line(m.substr(std::strlen(p)));
      }
    }
    if (m.rfind("WebGPU error", 0) == 0) {
      return one_line(m);
    }
  }
  if (!a.messages.empty()) {
    return one_line(a.messages.front());
  }
  return "it could not be started";
}

void show_dialog(const std::string& text) {
#ifdef _WIN32
  if (!std::getenv("SWV_NO_DIALOG")) {
    MessageBoxW(nullptr, swv::upath::widen(text).c_str(), L"Sakura Wars V", MB_OK | MB_ICONERROR);
  }
#else
  (void)text;
#endif
}

[[noreturn]] void die(int code) {
  std::fflush(stdout);
  std::fflush(stderr);
  log_finish();
  swv_exit(code);
}

#ifdef _WIN32
// A crash inside a backend's start (seen under Wine: Direct3D 11 device creation without Vulkan): the attempt cannot
// be continued in this process, but the program ends with a message instead of the system's crash handling, and
// Automatic tries that backend last from the next start on.
LPTOP_LEVEL_EXCEPTION_FILTER g_prevFilter = nullptr;
LONG WINAPI on_start_crash(EXCEPTION_POINTERS* ep) {
  if (g_prevFilter != nullptr) {
    g_prevFilter(ep);  // pc_log: drains the log pipe, "[log] unhandled exception ..."
  }
  if (g_running || g_dying.exchange(true)) {
    return EXCEPTION_CONTINUE_SEARCH;
  }
  const AuroraBackend b = g_attempts.empty() ? BACKEND_AUTO : g_attempts.back().backend;
  const unsigned long code = ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0ul;
  std::fprintf(stderr, "[display] backend: %s crashed while starting (exception 0x%08lx)\n", display_name(b), code);
  if (g_setting == BK_AUTO && g_base.size() > 1 && has(g_base, b) && !has(g_avoid, b)) {
    g_avoid.push_back(b);
    save_avoid();
    std::fprintf(stderr, "[display] backend: %s is tried last from the next start on (backend_auto_avoid=%s)\n",
                 display_name(b), list_text(g_avoid, ",", false).c_str());
  }
  remove_marker();
  std::vector<AuroraBackend> rest;
  for (AuroraBackend x : g_base) {
    if (!has(g_avoid, x) && x != b) {
      rest.push_back(x);
    }
  }
  std::string text = std::string("The graphics driver crashed while the game was starting ") + display_name(b) + ".\n\n";
  for (const Attempt& a : g_attempts) {
    if (&a != &g_attempts.back()) {
      text += std::string("  ") + display_name(a.backend) + " unavailable (" + reason_of(a) + ")\n";
    }
  }
  text += g_setting == BK_AUTO && !rest.empty() ? "\nThe next start will try " + list_text(rest, ", ", true) + " first."
                                                : "\nInstall or update the graphics driver of your GPU, or choose another "
                                                  "graphics backend (backend= in sakurawars5.ini).";
  text += "\n\nDetails are in sakurawars5.log.";
  show_dialog(text);
  die(4);
}
#endif

// Adapter filter (aurora calls it once the adapter of an attempt is known).
const char* adapter_filter(AuroraBackend backend, const char* device, const char* driver, int adapterType,
                           uint32_t vendorId) {
  (void)adapterType;
  if (has(g_testFail, backend)) {
    return "disabled for a test (SWV_BACKEND_TEST_FAIL)";
  }
  if (backend == BACKEND_VULKAN && g_setting == BK_AUTO && g_base.size() > 1) {
    // Microsoft's Vulkan-on-Direct3D-12 layer (Mesa "Dozen", from the OpenCL / OpenGL / Vulkan Compatibility
    // Pack): with it, Direct3D 12 itself is the better choice.
    std::string d = driver ? driver : "", n = device ? device : "";
    for (char& c : d) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    if (d.find("dozen") != std::string::npos || n.rfind("Microsoft Direct3D12", 0) == 0 || vendorId == 0x1414) {
      return "a Vulkan layer on Direct3D 12 (Microsoft Dozen), not a Vulkan driver of the GPU";
    }
  }
  return nullptr;
}
}  // namespace

void backend_prepare(AuroraConfig& cfg, bool nullBackend, const std::string& iniPath) {
  g_null = nullBackend || get().backend == BK_NULL;
  g_setting = get().backend;
  if (g_null) {
    cfg.desiredBackend = BACKEND_NULL;
    std::fprintf(stderr, "[display] backend: Null (no picture; development and the installer's test run)\n");
    return;
  }
  size_t n = 0;
  const AuroraBackend* avail = aurora_get_available_backends(&n);
  for (AuroraBackend b : {BACKEND_VULKAN, BACKEND_D3D12, BACKEND_D3D11}) {
    if (std::find(avail, avail + n, b) != avail + n) {
      g_base.push_back(b);
    }
  }
  if (const char* e = std::getenv("SWV_BACKEND_TEST_FAIL")) {
    g_testFail = parse_list(e);
  }
  if (const char* e = std::getenv("SWV_BACKEND_TEST_LOST")) {
    g_testLostFrame = static_cast<unsigned>(std::atoi(e));
  }
  g_avoid = parse_list(ini_value("backend_auto_avoid"));

  // A start marker left by the previous run: it ended (crash, hang, killed) before its first 600 frames on that
  // backend. Automatic: that backend goes to the end of the order from now on.
  std::string dir = iniPath;
  const auto slash = dir.find_last_of("/\\");
  dir = slash == std::string::npos ? std::string() : dir.substr(0, slash + 1);
  g_markerPath = dir + "sakurawars5.starting";
  g_useMarker = g_setting == BK_AUTO && g_base.size() > 1;
  if (g_useMarker) {
    if (FILE* f = ufs::fopen(g_markerPath, "r")) {
      char line[64] = "";
      if (!std::fgets(line, sizeof line, f)) {
        line[0] = 0;
      }
      std::fclose(f);
      std::string t = line;
      while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
      const AuroraBackend b = from_name(t);
      if (has(g_base, b) && !has(g_avoid, b)) {
        g_avoid.push_back(b);
        save_avoid();
        std::fprintf(stderr,
                     "[display] backend: the last start on %s ended before its first %u frames (crash, hang or "
                     "killed): %s is tried last from now on (backend_auto_avoid=%s; choosing a backend in PC "
                     "Settings tries it again)\n",
                     display_name(b), kGoodFrames, display_name(b), list_text(g_avoid, ",", false).c_str());
      }
      ufs::remove(g_markerPath);
    }
  }

  const AuroraBackend forced = from_setting(g_setting);
  if (forced != BACKEND_AUTO && !has(g_base, forced)) {
    std::fprintf(stderr, "[display] backend: %s is not part of this build: using the automatic order\n",
                 display_name(forced));
  } else if (forced != BACKEND_AUTO) {
    g_forced = g_setting;
    g_order.push_back(forced);
  }
  for (bool avoided : {false, true}) {
    for (AuroraBackend b : g_base) {
      if (!has(g_order, b) && has(g_avoid, b) == avoided) {
        g_order.push_back(b);
      }
    }
  }
  std::string extra;
  if (!g_avoid.empty()) {
    extra = "; tried last because they failed at an earlier start: " + list_text(g_avoid, ", ", true);
  }
  std::fprintf(stderr, "[display] backend setting: %s; order: %s%s\n",
               g_forced != BK_AUTO ? display_name(forced) : "automatic", list_text(g_order, ", ", true).c_str(),
               extra.c_str());
  cfg.desiredBackend = g_order.empty() ? BACKEND_AUTO : g_order.front();
  cfg.backendOrder = g_order.data();
  cfg.backendOrderCount = static_cast<uint32_t>(g_order.size());
  cfg.adapterFilter = adapter_filter;
  if (g_useMarker && !g_order.empty()) {
    write_marker(g_order.front());
  }
#ifdef _WIN32
  g_prevFilter = SetUnhandledExceptionFilter(on_start_crash);
#endif
}

void backend_on_log(AuroraLogLevel level, const char* module, const std::string& message) {
  const bool ours = module != nullptr && std::strncmp(module, "aurora", 6) == 0;
  if (!g_running && !g_null && ours) {
    static std::mutex m;
    std::lock_guard lock(m);
    if (message.rfind("Attempting to initialize ", 0) == 0) {
      const size_t k = g_attempts.size();
      const AuroraBackend b = k < g_order.size() ? g_order[k] : BACKEND_AUTO;
      g_attempts.push_back({b, {}});
      if (!g_preMessages.empty()) {
        g_attempts.back().messages = g_preMessages;
        g_preMessages.clear();
      }
      write_marker(b);
    } else if (level >= LOG_WARNING && level < LOG_FATAL) {
      (g_attempts.empty() ? g_preMessages : g_attempts.back().messages).push_back(message);
    }
  }
  if (level != LOG_FATAL || message.rfind("WebGPU message: ", 0) == 0) {
    return;
  }
  if (g_dying.exchange(true)) {
    // another thread is already ending the program: keep this one from aborting under its feet
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  }
  // aurora aborts right after this message: end the program cleanly instead.
  const bool gpu = message.rfind("Device lost", 0) == 0 || message.rfind("WebGPU error", 0) == 0;
  const unsigned frame = g_frame.load();
  std::string next;
  if (gpu && g_running && g_setting == BK_AUTO && g_base.size() > 1 && frame < kGoodFrames && !has(g_avoid, g_used)) {
    g_avoid.push_back(g_used);
    save_avoid();
    std::vector<AuroraBackend> rest;
    for (AuroraBackend b : g_base) {
      if (!has(g_avoid, b)) {
        rest.push_back(b);
      }
    }
    next = rest.empty() ? std::string() : display_name(rest.front());
    std::fprintf(stderr,
                 "[display] backend: %s failed at frame %u (%s): it is tried last from the next start on "
                 "(backend_auto_avoid=%s)\n",
                 display_name(g_used), frame, one_line(message).c_str(), list_text(g_avoid, ",", false).c_str());
  }
  remove_marker();
  std::fprintf(stderr, "[display] the game stops: %s\n", one_line(message).c_str());
  std::string text;
  if (gpu && g_running) {
    text = std::string("The graphics device stopped working (") + display_name(g_used) + ", " +
           (g_adapter.empty() ? "?" : g_adapter) + "):\n\n" + one_line(message) + "\n\n";
    text += next.empty() ? "Choose another graphics backend in PC Settings (F1), or update the graphics driver."
                         : "The next start will use " + next + ".";
  } else {
    text = "The game stopped because of an error in its graphics layer:\n\n" + one_line(message);
  }
  text += "\n\nDetails are in sakurawars5.log.";
  show_dialog(text);
  die(4);
}

void backend_started(const AuroraInfo& info, const std::string& adapter) {
  g_adapter = adapter;
  if (g_null) {
    g_used = info.backend;
    g_running = true;
    return;
  }
  std::vector<std::string> failed;
  for (const Attempt& a : g_attempts) {
    if (info.window != nullptr && &a == &g_attempts.back()) {
      break;  // the last attempt is the one that worked
    }
    failed.push_back(std::string(display_name(a.backend)) + " unavailable (" + reason_of(a) + ")");
  }
  if (info.window == nullptr || info.backend == BACKEND_AUTO) {
    std::string all;
    for (const std::string& f : failed) {
      all += (all.empty() ? "" : "; ") + f;
    }
    std::fprintf(stderr, "[display] backend: none could be started: %s\n", all.empty() ? "(no attempt)" : all.c_str());
    remove_marker();
    std::string text = "No graphics backend could be started";
    text += g_base.size() > 1 ? " (tried " + list_text(g_order, ", ", true) + "):\n\n" : ":\n\n";
    for (const std::string& f : failed) {
      text += "  " + f + "\n";
    }
    text += "\nThe game needs a GPU driver with ";
    text += g_base.size() > 1 ? "Vulkan, Direct3D 12 or Direct3D 11 support. Install or update the graphics "
                                "driver of your GPU (from its maker's site)."
                              : "32-bit Vulkan support (see README).";
    text += "\n\nDetails are in sakurawars5.log.";
    show_dialog(text);
    die(4);
  }
  g_used = info.backend;
  g_running = true;
#ifdef _WIN32
  SetUnhandledExceptionFilter(g_prevFilter);
#endif
  const AuroraBackend first = g_order.empty() ? BACKEND_AUTO : g_order.front();
  std::string line = "[display] backend: ";
  for (const std::string& f : failed) {
    line += f + ", ";
  }
  if (!failed.empty()) {
    line += std::string("using ") + display_name(g_used);
  } else {
    line += display_name(g_used);
  }
  if (has(g_avoid, g_used)) {
    line += " (it failed at an earlier start, but nothing before it in the order works)";
  } else if (failed.empty() && g_setting == BK_AUTO && !g_avoid.empty()) {
    line += std::string(" (") + list_text(g_avoid, ", ", true) + " tried last: failed at an earlier start)";
  }
  line += std::string(g_forced != BK_AUTO ? "; setting " : "; setting automatic") +
          (g_forced != BK_AUTO ? display_name(first) : "") + "; adapter " + (adapter.empty() ? "?" : adapter);
  std::fprintf(stderr, "%s\n", line.c_str());
  if (!failed.empty()) {
    g_note = failed.front();
    for (size_t i = 1; i < failed.size(); ++i) {
      g_note += "; " + failed[i];
    }
  } else if (g_setting == BK_AUTO && !g_avoid.empty() && g_used != g_base.front()) {
    g_note = list_text(g_avoid, ", ", true) + " failed at an earlier start and is tried last";
  }
  if (g_useMarker) {
    write_marker(g_used);
  }
}

void backend_frame(unsigned frame) {
  g_frame = frame;
  if (g_testLostFrame != 0 && frame == g_testLostFrame) {
    std::fprintf(stderr, "[display] SWV_BACKEND_TEST_LOST: forcing a device loss at frame %u\n", frame);
    aurora_test_force_device_loss();
  }
  if (frame == kGoodFrames && g_running && !g_null) {
    remove_marker();
    if (has(g_avoid, g_used)) {
      g_avoid.erase(std::find(g_avoid.begin(), g_avoid.end(), g_used));
      save_avoid();
      std::fprintf(stderr, "[display] backend: %s works again: no longer tried last\n", display_name(g_used));
    }
  }
}

void backend_clean_exit() { remove_marker(); }

bool backend_choosable() { return g_base.size() > 1; }

std::string backend_row_text() {
  const int s = get().backend;
  const char* setting = s == BK_AUTO ? "Automatic" : display_name(from_setting(s));
  if (g_null) {
    return setting;
  }
  if (!backend_choosable()) {
    return g_used != BACKEND_AUTO ? display_name(g_used) : "Vulkan";
  }
  const char* used = display_name(g_used);
  if (s != g_setting) {
    return std::string(setting) + (from_setting(s) == g_used ? "  (next start)" : std::string("  (next start; now ") + used + ")");
  }
  if (s == BK_AUTO) {
    return std::string("Automatic  (using ") + used + ")";
  }
  if (from_setting(s) != g_used) {
    return std::string(setting) + "  (failed; using " + used + ")";
  }
  return setting;
}

std::string backend_help() {
  if (!backend_choosable()) {
    return "The Linux version draws with Vulkan; it has no other graphics backend. In use: " +
           (g_adapter.empty() ? std::string("?") : g_adapter) + ".";
  }
  // three lines at most: what is in use, why (if it is not the first choice), what the setting does
  std::string adapter = g_adapter.empty() ? std::string("?") : g_adapter;
  const auto paren = adapter.rfind(" (");
  if (paren != std::string::npos && paren > 0 && adapter.back() == ')') {
    adapter = adapter.substr(0, paren);  // "... (DiscreteGPU)"
  }
  std::string h = std::string("In use: ") + display_name(g_used) + ", " + adapter + ". ";
  const bool changed = get().backend != g_setting;
  if (!g_note.empty() && !changed) {
    h += g_note + ". A change takes effect at the next start.";
  } else {
    h += "Automatic: Vulkan, else Direct3D 12, else Direct3D 11; a chosen backend is tried first. ";
    h += changed ? "The change takes effect at the next start." : "A change takes effect at the next start.";
  }
  return h;
}

void backend_change(int dir) {
  if (!backend_choosable()) {
    return;
  }
  static const int cycle[] = {BK_AUTO, BK_VULKAN, BK_D3D12, BK_D3D11};
  int i = 0;
  while (i < 4 && cycle[i] != get().backend) {
    ++i;
  }
  i = i == 4 ? 0 : (i + dir + 4) % 4;
  get().backend = cycle[i];
  if (!g_avoid.empty()) {
    std::fprintf(stderr, "[settings] graphics backend changed: backend_auto_avoid=%s forgotten\n",
                 list_text(g_avoid, ",", false).c_str());
    g_avoid.clear();
    save_avoid();
  }
}

}  // namespace swvpc
