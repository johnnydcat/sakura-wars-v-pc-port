// The port's settings file and the installed-data description. See pc_settings.h and docs/options.md.
#include "pc_settings.h"
#include "pc_fs.h"

#include <aurora/gfx.h>

#include "swv/cri.h"
#include "swv/gfx.h"
#include "swv/snd.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <utility>
#include <vector>

namespace swvpc {
namespace {
Settings g_set;       // the running values
Settings g_file;      // what the file said (defaults where it said nothing)
DataInfo g_data;
bool g_overridden[F_COUNT] = {};
bool g_touched[F_COUNT] = {};
std::string g_path;
std::vector<std::string> g_lines;  // the file as read, line by line (unknown keys and comments survive a save)
bool g_saveFailed = false;

const char* const kKeys[] = {"fullscreen", "window",       "render_scale", "lighting",    "vsync",        "volume_master",
                             "volume_voice", "volume_music", "volume_sfx",  "volume_movie", "game_version",
                             "stick_deadzone", "text_edges",  "map_walk",    "window_pos", "backend"};

// The key of "Lighting" before it had that name (it was "Glow edges"). Read when lighting= is absent; a save
// writes lighting= in its place.
const char* const kLegacyGlowKey = "soft_glow";

int clamp_pct(int v) { return v < 0 ? 0 : (v > 100 ? 100 : v); }

bool parse_bool(const std::string& v, bool* out) {
  if (v == "1" || v == "on" || v == "true" || v == "yes") {
    *out = true;
    return true;
  }
  if (v == "0" || v == "off" || v == "false" || v == "no") {
    *out = false;
    return true;
  }
  return false;
}

bool parse_int(const std::string& v, int* out) {
  if (v.empty()) {
    return false;
  }
  char* end = nullptr;
  const long n = std::strtol(v.c_str(), &end, 10);
  if (*end != 0) {
    return false;
  }
  *out = static_cast<int>(n);
  return true;
}

// One key into a Settings. Returns the field, or -1 if the key is not a setting / the value is not valid.
int set_field(Settings& s, const std::string& key, const std::string& v) {
  int n = 0;
  bool b = false;
  if (key == "fullscreen") {
    return parse_bool(v, &b) ? (s.fullscreen = b, F_FULLSCREEN) : -1;
  }
  if (key == "window") {
    int w = 0, h = 0;
    if (std::sscanf(v.c_str(), "%dx%d", &w, &h) != 2 || w < 160 || h < 120 || w > 16384 || h > 16384) {
      return -1;
    }
    s.windowW = w;
    s.windowH = h;
    return F_WINDOW;
  }
  if (key == "window_pos") {
    int x = 0, y = 0;
    if (std::sscanf(v.c_str(), "%d,%d", &x, &y) != 2 || x < -32768 || y < -32768 || x > 32767 || y > 32767) {
      return -1;
    }
    s.windowX = x;
    s.windowY = y;
    s.windowPosSet = true;
    return F_WINDOW_POS;
  }
  if (key == "render_scale") {
    if (v == "auto") {
      s.renderScale = -1;
      return F_RENDER_SCALE;
    }
    return parse_int(v, &n) && n >= -1 && n <= 8 ? (s.renderScale = n, F_RENDER_SCALE) : -1;
  }
  if (key == "lighting") {
    if (v == "corrected" || v == "wii") {
      s.lighting = v == "corrected";
      return F_LIGHTING;
    }
    return parse_bool(v, &b) ? (s.lighting = b, F_LIGHTING) : -1;
  }
  if (key == kLegacyGlowKey) {  // before "Lighting": soft_glow=1|0 (read when the file has no lighting=)
    return parse_bool(v, &b) ? (s.lighting = b, F_LIGHTING) : -1;
  }
  if (key == "text_edges") {
    if (v == "sharp" || v == "original" || v == "solid") {
      s.textEdges = v == "solid" ? 2 : (v == "sharp" ? 1 : 0);
      return F_TEXT_EDGES;
    }
    return parse_bool(v, &b) ? (s.textEdges = b ? 1 : 0, F_TEXT_EDGES) : -1;
  }
  if (key == "map_walk") {
    if (v == "free" || v == "original") {
      s.mapWalkFree = v == "free";
      return F_MAP_WALK;
    }
    return parse_bool(v, &b) ? (s.mapWalkFree = b, F_MAP_WALK) : -1;
  }
  if (key == "vsync") {
    return parse_bool(v, &b) ? (s.vsync = b, F_VSYNC) : -1;
  }
  struct {
    const char* k;
    int Settings::*m;
    Field f;
  } vols[] = {{"volume_master", &Settings::volMaster, F_VOL_MASTER},
              {"volume_voice", &Settings::volVoice, F_VOL_VOICE},
              {"volume_music", &Settings::volMusic, F_VOL_MUSIC},
              {"volume_sfx", &Settings::volSfx, F_VOL_SFX},
              {"volume_movie", &Settings::volMovie, F_VOL_MOVIE}};
  for (const auto& e : vols) {
    if (key == e.k) {
      return parse_int(v, &n) ? (s.*e.m = clamp_pct(n), e.f) : -1;
    }
  }
  if (key == "stick_deadzone") {
    if (v == "standard") {
      s.stickDeadzone = -1;
      return F_STICK_DEADZONE;
    }
    return parse_int(v, &n) && n >= 0 && n <= 50 ? (s.stickDeadzone = n, F_STICK_DEADZONE) : -1;
  }
  if (key == "backend") {
    // auto | vulkan | d3d12 | d3d11 | null; the spellings of older notes and of SWV_BACKEND are accepted too
    std::string l;
    for (char c : v) {
      l += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    }
    const struct {
      const char* name;
      int value;
    } names[] = {{"auto", BK_AUTO},        {"automatic", BK_AUTO},   {"default", BK_AUTO},  {"vulkan", BK_VULKAN},
                 {"vk", BK_VULKAN},        {"d3d12", BK_D3D12},      {"dx12", BK_D3D12},    {"direct3d12", BK_D3D12},
                 {"direct3d 12", BK_D3D12}, {"d3d11", BK_D3D11},     {"dx11", BK_D3D11},    {"direct3d11", BK_D3D11},
                 {"direct3d 11", BK_D3D11}, {"null", BK_NULL}};
    for (const auto& n : names) {
      if (l == n.name) {
        s.backend = n.value;
        return F_BACKEND;
      }
    }
    return -1;
  }
  if (key == "game_version") {
    if (v == "us" || v == "undub") {
      s.gameVersion = v;
      return F_GAME_VERSION;
    }
    return -1;
  }
  return -1;
}

std::string field_text(const Settings& s, Field f) {
  char b[64];
  switch (f) {
  case F_FULLSCREEN: return s.fullscreen ? "1" : "0";
  case F_WINDOW:
    if (s.windowW <= 0 || s.windowH <= 0) {
      return "";
    }
    std::snprintf(b, sizeof b, "%dx%d", s.windowW, s.windowH);
    return b;
  case F_WINDOW_POS:
    if (!s.windowPosSet) {
      return "";
    }
    std::snprintf(b, sizeof b, "%d,%d", s.windowX, s.windowY);
    return b;
  case F_RENDER_SCALE:
    if (s.renderScale < 0) {
      return "auto";
    }
    std::snprintf(b, sizeof b, "%d", s.renderScale);
    return b;
  case F_LIGHTING: return s.lighting ? "corrected" : "wii";
  case F_VSYNC: return s.vsync ? "1" : "0";
  case F_VOL_MASTER: return std::to_string(s.volMaster);
  case F_VOL_VOICE: return std::to_string(s.volVoice);
  case F_VOL_MUSIC: return std::to_string(s.volMusic);
  case F_VOL_SFX: return std::to_string(s.volSfx);
  case F_VOL_MOVIE: return std::to_string(s.volMovie);
  case F_GAME_VERSION: return s.gameVersion;
  case F_STICK_DEADZONE: return s.stickDeadzone < 0 ? "standard" : std::to_string(s.stickDeadzone);
  case F_TEXT_EDGES: return s.textEdges == 2 ? "solid" : (s.textEdges ? "sharp" : "original");
  case F_MAP_WALK: return s.mapWalkFree ? "free" : "original";
  case F_BACKEND: {
    static const char* const names[] = {"auto", "vulkan", "d3d12", "d3d11", "null"};
    return s.backend >= 0 && s.backend <= BK_NULL ? names[s.backend] : "auto";
  }
  default: return "";
  }
}

bool split_line(const std::string& l, std::string* key, std::string* value) {
  if (l.empty() || l[0] == '#' || l[0] == ';') {
    return false;
  }
  const auto eq = l.find('=');
  if (eq == std::string::npos) {
    return false;
  }
  *key = l.substr(0, eq);
  *value = l.substr(eq + 1);
  return true;
}

bool file_exists(const std::string& p) { return ufs::exists(p); }

long long file_size(const std::string& p) {
  return ufs::file_size(p);
}

// The overlay's manifest, swv-overlay.txt in its root, as swv-install writes it:
//   version=undub          which game version the overlay turns the base tree into
//   base=us                the version of the base tree it was made against
//   F SIZE PATH            one line per file (PATH relative to the overlay root, '/' separators)
//   complete=N             last line, written when all N files are in place
// The overlay is offered only if this is all true and every file exists with its size: a partly copied or
// interrupted overlay must not be half applied.
void check_overlay(DataInfo& d) {
  d.overlayOk = false;
  d.overlayFiles = 0;
  if (d.overlayDir.empty()) {
    d.overlayWhy = "only one game version is installed";
    return;
  }
  FILE* f = ufs::fopen(d.overlayDir + "/swv-overlay.txt", "r");
  if (!f) {
    d.overlayWhy = "the folder of the other version has no file list (swv-overlay.txt)";
    return;
  }
  char line[2048];
  std::string version, base;
  int complete = -1, files = 0;
  bool sizesOk = true;
  std::string firstBad;
  while (std::fgets(line, sizeof line, f)) {
    std::string l = line;
    while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) {
      l.pop_back();
    }
    if (l.rfind("F ", 0) == 0) {
      const auto sp = l.find(' ', 2);
      if (sp == std::string::npos) {
        continue;
      }
      const long long want = std::atoll(l.substr(2, sp - 2).c_str());
      const std::string rel = l.substr(sp + 1);
      ++files;
      if (file_size(d.overlayDir + "/" + rel) != want && sizesOk) {
        sizesOk = false;
        firstBad = rel;
      }
    } else if (l.rfind("version=", 0) == 0) {
      version = l.substr(8);
    } else if (l.rfind("base=", 0) == 0) {
      base = l.substr(5);
    } else if (l.rfind("complete=", 0) == 0) {
      complete = std::atoi(l.c_str() + 9);
    }
  }
  std::fclose(f);
  d.overlayFiles = files;
  if (version != d.other() || base != d.base) {
    d.overlayWhy = "the folder of the other version does not belong to this installation (it holds '" + version +
                   "' made for '" + base + "')";
  } else if (complete != files || files == 0) {
    d.overlayWhy = "the files of the other version were not installed completely";
  } else if (!sizesOk) {
    d.overlayWhy = "a file of the other version is missing or has the wrong size (" + firstBad + ")";
  } else {
    d.overlayOk = true;
    d.overlayWhy.clear();
  }
}
}  // namespace

Settings& get() { return g_set; }
DataInfo& data() { return g_data; }

std::string load(const std::string& path, const std::string& exeDir) {
  g_lines.clear();
  g_path.clear();
  std::vector<std::string> candidates;
  if (!path.empty()) {
    candidates.push_back(path);
  } else {
    candidates = {"sakurawars5.ini", exeDir + "/sakurawars5.ini"};
  }
  for (const std::string& p : candidates) {
    FILE* f = ufs::fopen(p, "r");
    if (!f) {
      continue;
    }
    char line[4096];
    while (std::fgets(line, sizeof line, f)) {
      std::string l = line;
      while (!l.empty() && (l.back() == '\n' || l.back() == '\r' || l.back() == ' ')) {
        l.pop_back();
      }
      g_lines.push_back(l);
    }
    std::fclose(f);
    g_path = p;
    break;
  }
  if (g_path.empty()) {
    g_path = candidates.back();  // a save creates the file next to the executable (or where --config says)
  }
  g_file = Settings{};
  for (const std::string& l : g_lines) {
    std::string k, v;
    if (split_line(l, &k, &v) && !v.empty() && set_field(g_file, k, v) < 0) {
      for (const char* known : kKeys) {
        if (k == known) {
          std::fprintf(stderr, "[settings] %s: '%s' is not a valid value for %s (ignored)\n", g_path.c_str(), v.c_str(),
                       k.c_str());
        }
      }
    }
  }
  {
    std::string light = ini_value("lighting");  // lighting= wins over the old soft_glow=, whatever their order
    if (!light.empty()) {
      set_field(g_file, "lighting", light);
    }
  }
  g_set = g_file;
  return g_path;
}

std::string ini_value(const char* key) {
  std::string out;
  for (const std::string& l : g_lines) {
    std::string k, v;
    if (split_line(l, &k, &v) && k == key) {
      out = v;
    }
  }
  return out;
}

bool override_value(const std::string& key, const std::string& value) {
  const int f = set_field(g_set, key, value);
  if (f < 0) {
    return false;
  }
  g_overridden[f] = true;
  return true;
}

bool overridden(Field f) { return g_overridden[f]; }
bool parse_setting(const std::string& key, const std::string& value, Settings* s) { return set_field(*s, key, value) >= 0; }
void touch(Field f) { g_touched[f] = true; }

// Writes `lines` as the whole file (through NAME.tmp). Returns false (logged once) if that fails.
static bool write_lines(const std::vector<std::string>& lines) {
  const std::string tmp = g_path + ".tmp";
  FILE* f = ufs::fopen(tmp, "w");
  if (f) {
    for (const std::string& l : lines) {
      std::fprintf(f, "%s\n", l.c_str());
    }
  }
  if (!f || std::fclose(f) != 0 || (ufs::remove(g_path), ufs::rename(tmp, g_path)) != 0) {
    if (!g_saveFailed) {
      std::fprintf(stderr, "[settings] cannot write %s: the settings last for this run only\n", g_path.c_str());
    }
    g_saveFailed = true;
    ufs::remove(tmp);
    return false;
  }
  g_saveFailed = false;
  g_lines = lines;
  return true;
}

bool set_ini_value(const char* key, const std::string& value) {
  std::vector<std::string> lines;
  bool done = false;
  for (const std::string& l : g_lines) {
    std::string k, v;
    if (split_line(l, &k, &v) && k == key) {
      if (!done && !value.empty()) {
        lines.push_back(k + "=" + value);
      }
      done = true;
      continue;
    }
    lines.push_back(l);
  }
  if (!done && !value.empty()) {
    lines.push_back(std::string(key) + "=" + value);
  }
  return lines == g_lines || write_lines(lines);
}

bool save() {
  // What goes to the file: the running value, except for a field that an option or the environment overrode
  // for this run and that the user did not change in the settings screen: that one keeps the file's value.
  Settings out = g_set;
  for (int f = 0; f < F_COUNT; ++f) {
    if (g_overridden[f] && !g_touched[f]) {
      std::string k = kKeys[f];
      set_field(out, k, field_text(g_file, static_cast<Field>(f)));
      if (f == F_GAME_VERSION) {
        out.gameVersion = g_file.gameVersion;
      }
      if (f == F_WINDOW) {  // the file may have had none (its text is then empty and set_field did nothing)
        out.windowW = g_file.windowW;
        out.windowH = g_file.windowH;
      }
    }
  }
  const Settings def{};
  std::vector<std::string> lines;
  bool seen[F_COUNT] = {};
  for (const std::string& l : g_lines) {
    std::string k, v;
    int field = -1;
    if (split_line(l, &k, &v)) {
      for (int f = 0; f < F_COUNT; ++f) {
        if (k == kKeys[f]) {
          field = f;
        }
      }
      if (k == kLegacyGlowKey) {
        field = F_LIGHTING;
      }
    }
    if (field < 0) {
      lines.push_back(l);
    } else if (!seen[field]) {
      seen[field] = true;
      const std::string t = field_text(out, static_cast<Field>(field));
      if (!t.empty()) {
        lines.push_back(std::string(kKeys[field]) + "=" + t);
      }
    }
  }
  for (int f = 0; f < F_COUNT; ++f) {
    // a key the file does not have yet is added once its value is not the default
    const std::string t = field_text(out, static_cast<Field>(f));
    if (!seen[f] && !t.empty() && t != field_text(def, static_cast<Field>(f))) {
      lines.push_back(std::string(kKeys[f]) + "=" + t);
    }
  }
  if (lines == g_lines) {
    return true;
  }
  if (!write_lines(lines)) {
    return false;
  }
  g_file = out;
  std::fprintf(stderr, "[settings] saved %s\n", g_path.c_str());
  return true;
}

void detect_data(const std::string& dataRoot) {
  DataInfo d;
  // data_version= and overlay= describe the tree that data= names. When another data root is in use (--data,
  // SWV_DATA, the build's default), they say nothing about it: that tree is used as it is, with no overlay.
  const std::string iniData = ini_value("data");
  auto trimmed = [](std::string p) {
    while (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) {
      p.pop_back();
    }
    return p;
  };
  if (iniData.empty() || trimmed(iniData) != trimmed(dataRoot)) {
    d.overlayWhy = iniData.empty() ? "only one game version is installed"
                                   : "the data folder in use is not the one sakurawars5.ini describes";
    g_data = d;
    return;
  }
  const std::string base = ini_value("data_version");
  d.base = base == "undub" ? "undub" : "us";
  d.overlayDir = ini_value("overlay");
  check_overlay(d);
  g_data = d;
}

std::string active_version() {
  const std::string& want = g_set.gameVersion;
  if (!want.empty() && want != g_data.base && g_data.overlayOk) {
    return want;
  }
  return g_data.base;
}

const char* version_label(const std::string& v) { return v == "undub" ? "Undub" : "US Wii release"; }

void apply_runtime() {
  static Settings applied;
  static bool first = true;
  const Settings& s = g_set;
  if (first || s.volMaster != applied.volMaster) {
    swv_audio_set_master_gain(static_cast<float>(s.volMaster) / 100.0f);
  }
  if (first || s.volVoice != applied.volVoice) {
    swv_cri_audio_set_category_gain(SWV_CRI_CAT_VOICE, static_cast<float>(s.volVoice) / 100.0f);
  }
  if (first || s.volMusic != applied.volMusic) {
    swv_cri_audio_set_category_gain(SWV_CRI_CAT_MUSIC, static_cast<float>(s.volMusic) / 100.0f);
  }
  if (first || s.volMovie != applied.volMovie) {
    swv_cri_audio_set_category_gain(SWV_CRI_CAT_MOVIE, static_cast<float>(s.volMovie) / 100.0f);
  }
  if (first || s.volSfx != applied.volSfx) {
    swv_snd_set_gain(static_cast<float>(s.volSfx) / 100.0f);
  }
  // (SWV_RENDER_SCALE / SWV_LIGHTING / SWV_SOFT_ADDITIVE / SWV_TEXT_EDGES in the environment arrive here as
  // overrides: main.cpp)
  if (first || s.renderScale != applied.renderScale) {
    swv_gfx_set_render_scale(s.renderScale);
  }
  if (first || s.lighting != applied.lighting) {
    swv_gfx_set_lighting(s.lighting ? 1 : 0);
  }
  if (first || s.textEdges != applied.textEdges) {
    swv_gfx_set_text_edges(s.textEdges);
  }
  if (first || s.stickDeadzone != applied.stickDeadzone) {
    swv_input_set_stick_deadzone(s.stickDeadzone < 0 ? -1.0f : static_cast<float>(s.stickDeadzone) / 100.0f);
  }
  if (first || s.mapWalkFree != applied.mapWalkFree) {
    swv_input_set_map_walk_free(s.mapWalkFree ? 1 : 0);
  }
  if (!first && s.vsync != applied.vsync) {  // the start-up value went into aurora's configuration
    aurora_enable_vsync(s.vsync);
  }
  applied = s;
  first = false;
}

}  // namespace swvpc
