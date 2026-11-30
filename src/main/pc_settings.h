// The port's own settings (docs/options.md): display, volumes, which installed game version is used.
// They belong to the installation, not to a save: they are kept in sakurawars5.ini and applied at start-up;
// command-line options and environment variables override the file for one run without being written back.
#pragma once

#include <string>

namespace swvpc {

struct Settings {
  bool fullscreen = false;        // borderless desktop fullscreen
  int windowW = 0, windowH = 0;   // size of the window when not fullscreen; 0 = chosen from the display at start-up
  bool windowPosSet = false;      // windowX/Y hold where the window was last (client area, desktop coordinates)
  int windowX = 0, windowY = 0;
  int renderScale = -1;           // internal resolution: -1 automatic, N = N x 640x480, 0 = the window's own size
  bool lighting = true;           // "Lighting" (deviations 1 and 14): true = Corrected (soft edges on additive
                                  // glows, the PS2's glare); false = Wii original. Key lighting=, formerly soft_glow=
  int textEdges = 2;              // the game's text above 640x480 (deviation 11): 0 = original, 1 = sharp edges,
                                  // 2 = sharp edges and a solid outline (the default)
  bool vsync = false;
  int volMaster = 100, volVoice = 100, volMusic = 100, volSfx = 100, volMovie = 100;  // per cent
  std::string gameVersion;        // "us" | "undub"; empty = the version of the base data tree
  int stickDeadzone = -1;         // per cent 0..50 (radial, rescaled); -1 = standard (aurora's own handling)
  bool mapWalkFree = true;        // free-movement maps: 360-degree walking (deviation 12); false = as on the Wii
  int backend = 0;                // graphics backend (pc_backend.h): 0 automatic, then BK_VULKAN, BK_D3D12, ...
};

// Values of Settings::backend (key backend=: auto, vulkan, d3d12, d3d11, null)
enum BackendSetting { BK_AUTO, BK_VULKAN, BK_D3D12, BK_D3D11, BK_NULL };

// What is installed (written by swv-install into the ini and the overlay's manifest).
struct DataInfo {
  std::string base = "us";        // version of the data root: "us" (retail disc) or "undub"
  std::string overlayDir;         // tree with the files of the other version that differ ("" = none)
  bool overlayOk = false;         // the overlay is complete (manifest present, every file there with its size)
  std::string overlayWhy;         // if not: the reason, for the log and the settings screen
  int overlayFiles = 0;
  std::string other() const { return base == "undub" ? "us" : "undub"; }
};

// Field ids for the override / touched bookkeeping.
enum Field {
  F_FULLSCREEN, F_WINDOW, F_RENDER_SCALE, F_LIGHTING, F_VSYNC, F_VOL_MASTER, F_VOL_VOICE, F_VOL_MUSIC, F_VOL_SFX,
  F_VOL_MOVIE, F_GAME_VERSION, F_STICK_DEADZONE, F_TEXT_EDGES, F_MAP_WALK, F_WINDOW_POS, F_BACKEND, F_COUNT
};

// Reads the ini (path "" = sakurawars5.ini in the working directory, then next to the executable). Unknown
// lines are kept and written back unchanged. Returns the path that was read, or the path a save will create.
std::string load(const std::string& path, const std::string& exeDir);
// Any value of the file by key ("" if absent): data=, backend_auto_avoid=, ...
std::string ini_value(const char* key);
// Sets a key that is not a setting of the screen (value "" removes the line) and writes the file at once.
// Returns false if the file cannot be written.
bool set_ini_value(const char* key, const std::string& value);
// `key=value` from the command line (--set) or a derived override: changes the running value only.
// Returns false for an unknown key or a value that does not parse.
bool override_value(const std::string& key, const std::string& value);
bool overridden(Field f);
// Parses one key into `s` without touching the running values. False for an unknown key or an invalid value.
bool parse_setting(const std::string& key, const std::string& value, Settings* s);
// The user changed this field in the settings screen: from now on it is written to the file.
void touch(Field f);
// Writes the file if something a save would write differs from what is on disk. Returns false if the file
// cannot be written (logged once).
bool save();

Settings& get();
DataInfo& data();
// Reads data_version= / overlay= from the ini and checks the overlay's manifest.
void detect_data(const std::string& dataRoot);
// The version this run uses: the setting if that version is installed, else the base version.
std::string active_version();
const char* version_label(const std::string& v);  // "US Wii release" / "Undub"

// Pushes the values into the platform layers (volumes, render scale, glow and text edges, VSync, stick
// dead zone, map walking). Safe to call often.
void apply_runtime();

}  // namespace swvpc
