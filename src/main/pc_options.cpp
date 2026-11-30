// The port's settings screen ("PC Settings"): docs/options.md.
//
// The game's own Options screen is an animation of pre-rendered rows (IF/ECATCH/option.dia), so the port's
// settings cannot be added to it as rows. They are a screen of their own, drawn here with aurora's Dear ImGui
// (draw lists only: no ImGui windows, no ImGui navigation) and opened from the game's Options screen (Minus, or a
// click on the "PC settings" label this file draws there) or with F1 from anywhere. While it is open the game is
// held (platform/gfx: swv_gfx_set_ui_callback) and movies are held with it.
//
// Input comes from the same emulated Wii Remote the game reads (swv_input_poll), so every device that works in
// the game works here with the same buttons: D-pad / stick = move and change, A = confirm, B = close; plus the
// mouse, and Esc / F1 on the keyboard.
#include "pc_options.h"
#include "pc_backend.h"
#include "pc_settings.h"

#include <aurora/aurora.h>
#include <aurora/imgui.h>
#include <imgui_internal.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>

#include "swv/cri.h"
#include "swv/gfx.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

extern "C" int gGnkSequenceId;  // the game's current sequence (title and menus are below 1000)

namespace swvpc {
namespace {
// Wii Remote button bits (KPAD hold)
constexpr unsigned kLeft = 0x0001, kRight = 0x0002, kDown = 0x0004, kUp = 0x0008, kPlus = 0x0010, kB = 0x0400,
                   kA = 0x0800, kMinus = 0x1000, kHome = 0x8000;

ImFont* g_fonts[4] = {};
bool g_enabled = true;
bool g_open = false;
bool g_justOpened = false;
bool g_dirty = false;
std::atomic<bool> g_reqToggle{false}, g_reqClose{false}, g_reqFullscreen{false};
bool g_optScreenSeen = false;   // the game's Options screen ran its input state this frame
bool g_pillClicked = false;
unsigned g_optPrevHold = ~0u;
int g_sel = 0;
unsigned g_prevHold = 0;
bool g_waitRelease = false;
int g_repeat = 0;
int g_dragRow = -1;
int g_mouseA = 0, g_releaseCount = 0;
bool g_confirmExit = false;  // the "Exit the game?" question is showing
bool g_confirmYes = false;   // its cursor: No (default) or Yes
bool g_exitNow = false;      // Yes was chosen
bool g_devClose = false;     // DEV: close at the next pass
void (*g_exitCb)() = nullptr;
ImVec2 g_lastMouse{-1, -1};
std::string g_runningVersion;   // the version this run started with

enum RowKind { CHOICE, SLIDER, BUTTON };
struct Row {
  const char* section;  // caption drawn above the row, or nullptr
  const char* label;
  RowKind kind;
  int id;
  const char* help;
};
enum {
  R_MODE, R_SCALE, R_LIGHTING, R_TEXT, R_VSYNC, R_BACKEND, R_MASTER, R_VOICE, R_MUSIC, R_SFX, R_MOVIE, R_DEADZONE, R_MAPWALK, R_VERSION, R_DEFAULTS,
  R_CLOSE, R_EXIT, R_COUNT
};
const Row kRows[R_COUNT] = {
    {"Display", "Display mode", CHOICE, R_MODE,
     "Fullscreen uses the whole desktop without changing its resolution; the picture keeps its 4:3 shape. "
     "Also F11 or Alt+Enter at any time."},
    {nullptr, "Internal resolution", CHOICE, R_SCALE,
     "Resolution the game is rendered at before it is scaled to the window. Automatic: the smallest multiple of "
     "640x480 that covers the picture. 1x is the Wii's own resolution."},
    {nullptr, "Lighting", CHOICE, R_LIGHTING,
     "Corrected: additive glows fade out to nothing, and the glare of the PS2 version is drawn where the Wii "
     "version leaves it out (the main menu's ring of lights). Wii original: as the Wii draws it; the faint outer "
     "part of glows is cut off, which leaves a thin outline around some of them."},
    {nullptr, "Text edges", CHOICE, R_TEXT,
     "Above 1x. Sharp: the game's text and its outline keep crisp edges at any resolution. Sharp, solid outline: "
     "also, the outline of outlined text (movie subtitles) is one even, opaque border instead of translucent "
     "overlapping copies. Original: the font is magnified with the soft edges of the Wii's filtering. Sharp is "
     "checked at every start; if the check fails, the text is drawn as Original (see sakurawars5.log)."},
    {nullptr, "VSync", CHOICE, R_VSYNC,
     "Off: the game paces itself at 59.94 frames per second. On: frames are also synchronised with the display."},
    {nullptr, "Graphics backend", CHOICE, R_BACKEND, ""},  // help: backend_help()
    {"Volume", "Master", SLIDER, R_MASTER, "Everything. 100 % is the game's original level."},
    {nullptr, "Voices", SLIDER, R_VOICE, "Spoken lines in story scenes and battles (the game's voice players)."},
    {nullptr, "Music", SLIDER, R_MUSIC, "Background music (the game's music player)."},
    {nullptr, "Sound effects", SLIDER, R_SFX, "Menu and battle sounds, jingles (everything from the game's sound archive)."},
    {nullptr, "Movies", SLIDER, R_MOVIE,
     "Sound of the animated movies. A movie carries voices, music and effects in one track, so it has its own setting."},
    {"Controller", "Stick deadzone", SLIDER, R_DEADZONE,
     "How far a gamepad stick must move before it counts. Standard: the stick ignores its first 24 %, all around. "
     "0-50 %: a round dead zone, the rest of the travel rescaled. Raise it until the cross stays in the centre."},
    {nullptr, "Map walking", CHOICE, R_MAPWALK,
     "Walking around on the maps (the theatre, the city). Free: the stick moves in every direction. Original (Wii): "
     "the game snaps the stick towards the four axes, which makes the walk feel like eight directions."},
    {"Game", "Game version", CHOICE, R_VERSION, ""},
    {nullptr, "Defaults", BUTTON, R_DEFAULTS,
     "Windowed, automatic resolution, corrected lighting, sharp text edges, VSync off, every volume at 100 %, standard stick deadzone, free map walking. "
     "The graphics backend and the game version are not changed."},
    {nullptr, "Close", BUTTON, R_CLOSE, "Back to the game. Settings are saved in sakurawars5.ini."},
    {nullptr, "Exit game", BUTTON, R_EXIT,
     "Quits the game, after asking. Progress since the last save is lost; a save that is being written is finished "
     "first."},
};

ImU32 rgba(int r, int g, int b, int a = 255) { return IM_COL32(r, g, b, a); }
const ImU32 kPanel = rgba(14, 22, 44, 242), kPanelEdge = rgba(214, 178, 92), kText = rgba(232, 232, 224),
            kDim = rgba(128, 134, 150), kAccent = rgba(255, 220, 130), kSel = rgba(60, 86, 150, 235),
            kBarBg = rgba(40, 50, 78), kBarFill = rgba(214, 178, 92), kCaption = rgba(150, 190, 235);

int* volume_of(int id) {
  Settings& s = get();
  switch (id) {
  case R_MASTER: return &s.volMaster;
  case R_VOICE: return &s.volVoice;
  case R_MUSIC: return &s.volMusic;
  case R_SFX: return &s.volSfx;
  case R_MOVIE: return &s.volMovie;
  default: return nullptr;
  }
}
Field field_of(int id) {
  switch (id) {
  case R_MODE: return F_FULLSCREEN;
  case R_SCALE: return F_RENDER_SCALE;
  case R_LIGHTING: return F_LIGHTING;
  case R_TEXT: return F_TEXT_EDGES;
  case R_VSYNC: return F_VSYNC;
  case R_MASTER: return F_VOL_MASTER;
  case R_VOICE: return F_VOL_VOICE;
  case R_MUSIC: return F_VOL_MUSIC;
  case R_SFX: return F_VOL_SFX;
  case R_MOVIE: return F_VOL_MOVIE;
  case R_DEADZONE: return F_STICK_DEADZONE;
  case R_MAPWALK: return F_MAP_WALK;
  case R_BACKEND: return F_BACKEND;
  default: return F_GAME_VERSION;
  }
}

void track_window_size() {
  SDL_Window* w = aurora_get_window();
  if (!w) {
    return;
  }
  const SDL_WindowFlags fl = SDL_GetWindowFlags(w);
  const bool fs = (fl & SDL_WINDOW_FULLSCREEN) != 0;
  Settings& s = get();
  if (!fs && !s.fullscreen && !(fl & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED))) {
    int ww = 0, hh = 0;
    if (SDL_GetWindowSize(w, &ww, &hh) && ww >= 160 && hh >= 120 && (ww != s.windowW || hh != s.windowH)) {
      s.windowW = ww;
      s.windowH = hh;
      if (!overridden(F_WINDOW)) {
        touch(F_WINDOW);
      }
    }
    // where the window is, for the next start (docs/options.md, "Window"). Wayland does not tell a window its
    // position (SDL reports 0,0 there), so nothing is recorded there.
    static const bool positions = [] {
      const char* d = SDL_GetCurrentVideoDriver();
      return d == nullptr || std::strcmp(d, "wayland") != 0;
    }();
    int x = 0, y = 0;
    if (positions && SDL_GetWindowPosition(w, &x, &y) && (!s.windowPosSet || x != s.windowX || y != s.windowY)) {
      s.windowX = x;
      s.windowY = y;
      s.windowPosSet = true;
      if (!overridden(F_WINDOW_POS)) {
        touch(F_WINDOW_POS);
      }
    }
  }
}

void apply_fullscreen(bool on) {
  Settings& s = get();
  SDL_Window* w = aurora_get_window();
  if (!w) {
    return;
  }
  if (on) {
    track_window_size();  // remember the window's size before it becomes the desktop's
  }
  s.fullscreen = on;
  touch(F_FULLSCREEN);
  // No fullscreen mode is set on the window, so SDL makes it a borderless window of the desktop's size.
  if (!SDL_SetWindowFullscreen(w, on)) {
    std::fprintf(stderr, "[settings] fullscreen %s failed: %s\n", on ? "on" : "off", SDL_GetError());
  }
  if (!on) {
    SDL_SetWindowSize(w, s.windowW, s.windowH);
  }
  SDL_SyncWindow(w);
  int ww = 0, hh = 0, pw = 0, ph = 0;
  SDL_GetWindowSize(w, &ww, &hh);
  SDL_GetWindowSizeInPixels(w, &pw, &ph);
  std::fprintf(stderr, "[settings] display mode: %s (window %dx%d, %dx%d pixels)\n", on ? "fullscreen" : "windowed", ww, hh,
               pw, ph);
}

bool version_available() { return data().overlayOk; }
std::string pending_version() {
  const std::string& v = get().gameVersion;
  return v.empty() || (v != data().base && !data().overlayOk) ? data().base : v;
}

std::string choice_text(int id) {
  const Settings& s = get();
  char b[64];
  switch (id) {
  case R_MODE: return s.fullscreen ? "Fullscreen" : "Windowed";
  case R_SCALE:
    if (s.renderScale < 0) {
      return "Automatic";
    }
    if (s.renderScale == 0) {
      return "Window size";
    }
    std::snprintf(b, sizeof b, "%dx  (%dx%d)", s.renderScale, 640 * s.renderScale, 480 * s.renderScale);
    return b;
  case R_LIGHTING: return s.lighting ? "Corrected" : "Wii original";
  case R_TEXT:  // the start-up check (docs/options.md) failed: the text is drawn as Original whatever the setting
    if (s.textEdges == 0) {
      return "Original";
    }
    if (swv_gfx_text_edges_check() < 0) {
      return s.textEdges == 2 ? "Sharp, solid outline (failed check: Original)" : "Sharp (failed check: Original)";
    }
    return s.textEdges == 2 ? "Sharp, solid outline" : "Sharp";
  case R_VSYNC: return s.vsync ? "On" : "Off";
  case R_MAPWALK: return s.mapWalkFree ? "Free (360\xc2\xb0)" : "Original (Wii)";
  case R_VERSION:
    return pending_version() == "undub" ? "Undub (Japanese voices)" : "US Wii release (English voices)";
  case R_BACKEND: return backend_row_text();
  default: return "";
  }
}

std::string version_help() {
  std::string h = "US Wii release: the disc as sold. Undub: Japanese voices, the characters' original names, and "
                  "subtitled movies, as one package. ";
  if (!version_available()) {
    h += std::string("Not selectable: ") + data().overlayWhy +
         ". Run swv-install with the other disc image to add it.";
  } else if (pending_version() != g_runningVersion) {
    h += "The change takes effect the next time the game is started.";
  } else {
    h += "A change takes effect the next time the game is started.";
  }
  return h;
}

bool row_enabled(int id) {
  return (id != R_VERSION || version_available()) && (id != R_BACKEND || backend_choosable());
}

void change(int id, int dir) {
  Settings& s = get();
  if (!row_enabled(id)) {
    return;
  }
  switch (id) {
  case R_MODE: apply_fullscreen(!s.fullscreen); break;
  case R_SCALE: {
    // Automatic, 1x .. 6x. "Window size" (0) is only reachable through the ini / SWV_RENDER_SCALE.
    int v = s.renderScale < 0 ? 0 : s.renderScale;
    v = (v + dir + 7) % 7;
    s.renderScale = v == 0 ? -1 : v;
    break;
  }
  case R_LIGHTING: s.lighting = !s.lighting; break;
  case R_TEXT: s.textEdges = (s.textEdges + dir + 3) % 3; break;
  case R_VSYNC: s.vsync = !s.vsync; break;
  case R_MAPWALK: s.mapWalkFree = !s.mapWalkFree; break;
  case R_VERSION: s.gameVersion = pending_version() == "undub" ? "us" : "undub"; break;
  case R_BACKEND: backend_change(dir); break;
  case R_DEADZONE:
    // Standard, then 0 % to 50 % in steps of 5
    if (s.stickDeadzone < 0) {
      s.stickDeadzone = dir > 0 ? 0 : -1;
    } else if (s.stickDeadzone == 0 && dir < 0) {
      s.stickDeadzone = -1;
    } else {
      s.stickDeadzone = std::clamp((s.stickDeadzone / 5) * 5 + dir * 5, 0, 50);
    }
    break;
  default:
    if (int* v = volume_of(id)) {
      *v = std::clamp((*v / 5) * 5 + dir * 5, 0, 100);
    }
    break;
  }
  touch(field_of(id));
  g_dirty = true;
  apply_runtime();
}

void defaults() {
  Settings& s = get();
  const Settings d{};
  if (s.fullscreen) {
    apply_fullscreen(false);
  }
  s.renderScale = d.renderScale;
  s.lighting = d.lighting;
  s.textEdges = d.textEdges;
  s.vsync = d.vsync;
  s.volMaster = s.volVoice = s.volMusic = s.volSfx = s.volMovie = 100;
  s.stickDeadzone = d.stickDeadzone;
  s.mapWalkFree = d.mapWalkFree;
  for (int f : {F_FULLSCREEN, F_RENDER_SCALE, F_LIGHTING, F_TEXT_EDGES, F_VSYNC, F_VOL_MASTER, F_VOL_VOICE, F_VOL_MUSIC, F_VOL_SFX,
                F_VOL_MOVIE, F_STICK_DEADZONE, F_MAP_WALK}) {
    touch(static_cast<Field>(f));
  }
  g_dirty = true;
  apply_runtime();
}

struct Layout {
  ImFont* font;
  float fs, lh, pad;
  ImVec2 pic0, pic1;       // the 4:3 picture inside the window
  ImVec2 p0, p1;           // panel
  float labelX, valX0, valX1;
  float rowY[R_COUNT];
  float helpY, hintY;
};

float text_w(const Layout& L, const char* t) { return L.font->CalcTextSizeA(L.fs, FLT_MAX, 0.0f, t).x; }

void picture_rect(ImVec2* a, ImVec2* b) {
  const ImVec2 d = ImGui::GetIO().DisplaySize;
  const float pw = std::min(d.x, d.y * 4.0f / 3.0f), ph = std::min(d.y, d.x * 3.0f / 4.0f);
  *a = ImVec2(std::floor((d.x - pw) * 0.5f), std::floor((d.y - ph) * 0.5f));
  *b = ImVec2(a->x + pw, a->y + ph);
}

// Line units of the panel: title 1.6, a caption costs 1.1, a row 1, the buttons 1.5, help 3, hint 1.2.
Layout make_layout() {
  Layout L{};
  picture_rect(&L.pic0, &L.pic1);
  const float pw = L.pic1.x - L.pic0.x, ph = L.pic1.y - L.pic0.y;
  float units = 1.6f + 1.5f + 3.2f + 1.2f;
  for (const Row& r : kRows) {
    if (r.kind != BUTTON) {
      units += 1.0f + (r.section ? 1.1f : 0.0f);
    }
  }
  int k = 4;
  for (; k > 1; --k) {  // the largest whole multiple of the 13-pixel font that fits
    const float fs = 13.0f * k, lh = std::round(fs * 1.42f);
    if (units * lh + 2.0f * fs <= ph * 0.97f && 46.0f * fs <= pw * 0.97f) {
      break;
    }
  }
  L.font = g_fonts[k - 1] ? g_fonts[k - 1] : ImGui::GetFont();
  L.fs = 13.0f * k;
  L.lh = std::round(L.fs * 1.42f);
  if (k == 1 && units * L.lh + 2.0f * L.fs > ph) {  // a 640x480 window: closer lines rather than a cut-off panel
    L.lh = std::max(L.fs + 2.0f, std::floor((ph - 2.0f * L.fs) / units));
  }
  L.pad = L.fs;
  const float w = std::min(46.0f * L.fs, pw * 0.97f), h = units * L.lh + 2.0f * L.pad;
  L.p0 = ImVec2(std::floor(L.pic0.x + (pw - w) * 0.5f), std::floor(L.pic0.y + std::max(0.0f, (ph - h) * 0.5f)));
  L.p1 = ImVec2(L.p0.x + w, L.p0.y + h);
  L.labelX = L.p0.x + L.pad * 1.6f;
  L.valX0 = L.p0.x + w * 0.40f;
  L.valX1 = L.p1.x - L.pad;
  float y = L.p0.y + L.pad + 1.6f * L.lh;
  for (int i = 0; i < R_COUNT; ++i) {
    if (kRows[i].kind == BUTTON) {
      continue;
    }
    if (kRows[i].section) {
      y += 1.1f * L.lh;
    }
    L.rowY[i] = y;
    y += L.lh;
  }
  y += 0.25f * L.lh;
  L.rowY[R_DEFAULTS] = L.rowY[R_CLOSE] = L.rowY[R_EXIT] = y;
  y += 1.25f * L.lh;
  L.helpY = y;
  L.hintY = y + 3.2f * L.lh;
  return L;
}

void button_rect(const Layout& L, int id, ImVec2* a, ImVec2* b) {
  // three buttons side by side, centred: Defaults, Close, Exit game
  const float bw = 10.0f * L.fs * 0.6f + L.pad, gap = L.pad;
  const float x0 = (L.p0.x + L.p1.x) * 0.5f - (3.0f * bw + 2.0f * gap) * 0.5f;
  const float x = x0 + static_cast<float>(id - R_DEFAULTS) * (bw + gap);
  *a = ImVec2(x, L.rowY[id]);
  *b = ImVec2(x + bw, L.rowY[id] + L.lh);
}

// The exit question: a box over the middle of the panel with No and Yes.
void confirm_rects(const Layout& L, ImVec2* box0, ImVec2* box1, ImVec2* no0, ImVec2* no1, ImVec2* yes0, ImVec2* yes1) {
  const float w = 30.0f * L.fs * 0.6f + 2.0f * L.pad, h = 5.2f * L.lh;
  const ImVec2 c((L.p0.x + L.p1.x) * 0.5f, (L.p0.y + L.p1.y) * 0.5f);
  *box0 = ImVec2(std::floor(c.x - w * 0.5f), std::floor(c.y - h * 0.5f));
  *box1 = ImVec2(box0->x + w, box0->y + h);
  const float bw = 6.0f * L.fs * 0.6f + L.pad, gap = 2.0f * L.pad, y = box1->y - L.pad - L.lh;
  *no0 = ImVec2(c.x - gap * 0.5f - bw, y);
  *no1 = ImVec2(no0->x + bw, y + L.lh);
  *yes0 = ImVec2(c.x + gap * 0.5f, y);
  *yes1 = ImVec2(yes0->x + bw, y + L.lh);
}

void draw_confirm(const Layout& L) {
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  ImVec2 b0, b1, n0, n1, y0, y1;
  confirm_rects(L, &b0, &b1, &n0, &n1, &y0, &y1);
  dl->AddRectFilled(L.p0, L.p1, rgba(0, 0, 0, 140), L.fs * 0.5f);
  dl->AddRectFilled(b0, b1, kPanel, L.fs * 0.5f);
  dl->AddRect(b0, b1, kAccent, L.fs * 0.5f, 0, std::max(1.0f, L.fs / 13.0f));
  auto centred = [&](float y, ImU32 col, const char* t) {
    dl->AddText(L.font, L.fs, ImVec2(std::floor((b0.x + b1.x - text_w(L, t)) * 0.5f), std::floor(y)), col, t);
  };
  centred(b0.y + L.pad, kAccent, "Exit the game?");
  centred(b0.y + L.pad + 1.3f * L.lh, kText, "Unsaved progress will be lost.");
  auto button = [&](const ImVec2& a, const ImVec2& b, const char* t, bool sel) {
    dl->AddRectFilled(a, b, sel ? kSel : kBarBg, L.fs * 0.3f);
    dl->AddRect(a, b, sel ? kAccent : kDim, L.fs * 0.3f);
    dl->AddText(L.font, L.fs, ImVec2(std::floor((a.x + b.x - text_w(L, t)) * 0.5f), std::floor(a.y + (L.lh - L.fs) * 0.5f)),
                sel ? kAccent : kText, t);
  };
  button(n0, n1, "No", !g_confirmYes);
  button(y0, y1, "Yes", g_confirmYes);
}

void row_rect(const Layout& L, int id, ImVec2* a, ImVec2* b) {
  if (kRows[id].kind == BUTTON) {
    button_rect(L, id, a, b);
    return;
  }
  *a = ImVec2(L.p0.x + L.pad * 0.6f, L.rowY[id]);
  *b = ImVec2(L.p1.x - L.pad * 0.6f, L.rowY[id] + L.lh);
}

bool inside(const ImVec2& p, const ImVec2& a, const ImVec2& b) { return p.x >= a.x && p.x < b.x && p.y >= a.y && p.y < b.y; }

void slider_bar(const Layout& L, float* x0, float* x1) {
  *x0 = L.valX0;
  *x1 = L.valX1 - 7.0f * L.fs * 0.55f;  // room for "100 %" to the right of the knob
}

void draw(const Layout& L) {
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  const ImVec2 d = ImGui::GetIO().DisplaySize;
  dl->AddRectFilled(ImVec2(0, 0), d, rgba(0, 0, 0, 150));
  const float r = L.fs * 0.5f;
  dl->AddRectFilled(L.p0, L.p1, kPanel, r);
  dl->AddRect(L.p0, L.p1, kPanelEdge, r, 0, std::max(1.0f, L.fs / 13.0f));
  auto text = [&](float x, float y, ImU32 col, const char* t) {
    dl->AddText(L.font, L.fs, ImVec2(std::floor(x), std::floor(y + (L.lh - L.fs) * 0.5f)), col, t);
  };
  const char* title = "PC Settings";
  text((L.p0.x + L.p1.x - text_w(L, title)) * 0.5f, L.p0.y + L.pad * 0.6f, kAccent, title);
  const float ty = L.p0.y + L.pad * 0.6f + L.lh * 1.15f;
  dl->AddLine(ImVec2(L.p0.x + L.pad, ty), ImVec2(L.p1.x - L.pad, ty), kPanelEdge, 1.0f);

  for (int i = 0; i < R_COUNT; ++i) {
    const Row& row = kRows[i];
    const bool sel = i == g_sel, en = row_enabled(i);
    ImVec2 a, b;
    row_rect(L, i, &a, &b);
    if (row.section) {
      text(L.p0.x + L.pad, L.rowY[i] - 1.02f * L.lh, kCaption, row.section);
    }
    if (row.kind == BUTTON) {
      dl->AddRectFilled(a, b, sel ? kSel : kBarBg, r * 0.6f);
      dl->AddRect(a, b, sel ? kAccent : kDim, r * 0.6f);
      text((a.x + b.x - text_w(L, row.label)) * 0.5f, a.y, sel ? kAccent : kText, row.label);
      continue;
    }
    if (sel) {
      dl->AddRectFilled(a, b, kSel, r * 0.5f);
      dl->AddRectFilled(a, ImVec2(a.x + std::max(2.0f, L.fs * 0.22f), b.y), kAccent, r * 0.5f);
    }
    const ImU32 col = !en ? kDim : (sel ? kAccent : kText);
    text(L.labelX, L.rowY[i], col, row.label);
    if (row.kind == CHOICE) {
      const std::string v = choice_text(i);
      const float mid = (L.valX0 + L.valX1) * 0.5f;
      text(mid - text_w(L, v.c_str()) * 0.5f, L.rowY[i], col, v.c_str());
      if (en) {
        text(L.valX0, L.rowY[i], sel ? kAccent : kDim, "<");
        text(L.valX1 - text_w(L, ">"), L.rowY[i], sel ? kAccent : kDim, ">");
      }
    } else {
      float x0, x1;
      slider_bar(L, &x0, &x1);
      const bool dzRow = i == R_DEADZONE;
      const int v = dzRow ? get().stickDeadzone : *volume_of(i);
      const float full = dzRow ? 50.0f : 100.0f;
      const float cy = L.rowY[i] + L.lh * 0.5f, hh = std::max(2.0f, L.fs * 0.22f);
      dl->AddRectFilled(ImVec2(x0, cy - hh), ImVec2(x1, cy + hh), kBarBg, hh);
      char pct[16];
      if (v < 0) {  // the dead zone's "standard": no position on the bar
        std::snprintf(pct, sizeof pct, "Std");
      } else {
        const float xv = x0 + (x1 - x0) * static_cast<float>(v) / full;
        if (v > 0) {
          dl->AddRectFilled(ImVec2(x0, cy - hh), ImVec2(xv, cy + hh), sel ? kAccent : kBarFill, hh);
        }
        dl->AddCircleFilled(ImVec2(xv, cy), hh * 2.2f, sel ? kAccent : kText);
        std::snprintf(pct, sizeof pct, "%d %%", v);
      }
      text(L.valX1 - text_w(L, pct), L.rowY[i], col, pct);
    }
  }
  const std::string help = g_sel == R_VERSION ? version_help() : g_sel == R_BACKEND ? backend_help() : kRows[g_sel].help;
  float helpW = L.p1.x - L.p0.x - 2.0f * L.pad;
  if (g_sel == R_DEADZONE) {
    // Live view of the left stick: the ring is the dead zone, the dot is the stick as the controller reports it,
    // the cross is what the game is given.
    const float size = 3.0f * L.lh, rad = size * 0.5f - 1.0f;
    const ImVec2 c(L.p1.x - L.pad - size * 0.5f, L.helpY + size * 0.5f);
    helpW -= size + 12.0f * L.fs * 0.55f + L.pad;
    float hw[2] = {0, 0}, raw[2] = {0, 0}, out[2] = {0, 0};
    swv_input_stick_monitor(raw, out);
    if (!swv_input_stick_hw(hw)) {
      hw[0] = raw[0];
      hw[1] = raw[1];
    }
    const float m = std::sqrt(hw[0] * hw[0] + hw[1] * hw[1]);
    if (m > 1.0f) {
      hw[0] /= m;
      hw[1] /= m;
    }
    dl->AddCircleFilled(c, rad, kBarBg, 48);
    dl->AddCircle(c, rad, kDim, 48);
    const int dz = get().stickDeadzone;
    if (dz > 0) {
      dl->AddCircle(c, rad * static_cast<float>(dz) / 100.0f, kPanelEdge, 32);
    } else if (dz < 0) {  // standard: a round zone of 24.4 %, not rescaled (platform/gfx/src/input.cpp)
      dl->AddCircle(c, rad * 8000.0f / 32767.0f, kPanelEdge, 32);
    }
    dl->AddCircleFilled(ImVec2(c.x + hw[0] * rad, c.y - hw[1] * rad), std::max(2.0f, L.fs * 0.2f), kText);
    const ImVec2 o(c.x + out[0] * rad, c.y - out[1] * rad);
    const float a = std::max(3.0f, L.fs * 0.35f);
    dl->AddLine(ImVec2(o.x - a, o.y), ImVec2(o.x + a + 1, o.y), kAccent, std::max(1.0f, L.fs / 13.0f));
    dl->AddLine(ImVec2(o.x, o.y - a), ImVec2(o.x, o.y + a + 1), kAccent, std::max(1.0f, L.fs / 13.0f));
    char num[96];
    const float nx = c.x - size * 0.5f - 12.0f * L.fs * 0.55f;
    std::snprintf(num, sizeof num, "stick\n%+.2f\n%+.2f", hw[0], hw[1]);
    dl->AddText(L.font, L.fs, ImVec2(std::floor(nx), std::floor(L.helpY)), kText, num);
    std::snprintf(num, sizeof num, "game\n%+.2f\n%+.2f", out[0], out[1]);
    dl->AddText(L.font, L.fs, ImVec2(std::floor(nx + 6.5f * L.fs * 0.55f), std::floor(L.helpY)), kAccent, num);
  }
  dl->AddText(L.font, L.fs, ImVec2(std::floor(L.p0.x + L.pad), std::floor(L.helpY)), kText, help.c_str(), nullptr, helpW);
  const char* hint = "Up/Down: select   Left/Right: change   A: confirm   B / HOME / F1: close";
  text((L.p0.x + L.p1.x - text_w(L, hint)) * 0.5f, L.hintY, kDim, hint);
}

// The label on the game's own Options screen (lower left, where that screen is empty).
void pill_rect(const Layout& L, const char* t, ImVec2* a, ImVec2* b) {
  const float pw = L.pic1.x - L.pic0.x, ph = L.pic1.y - L.pic0.y;
  const float w = text_w(L, t) + 2.0f * L.pad, h = L.lh * 1.3f;
  *a = ImVec2(std::floor(L.pic0.x + pw * 0.075f), std::floor(L.pic0.y + ph * 0.86f - h * 0.5f));
  *b = ImVec2(a->x + w, a->y + h);
}

const char* const kPillText = "PC settings:   HOME  /  F1";

bool pill_hovered() {
  ImGuiContext* ctx = ImGui::GetCurrentContext();
  if (ctx == nullptr || !ctx->WithinFrameScope) {
    return false;
  }
  const Layout L = make_layout();
  ImVec2 a, b;
  pill_rect(L, kPillText, &a, &b);
  return inside(ImGui::GetIO().MousePos, a, b);
}

void draw_pill() {
  const Layout L = make_layout();
  ImVec2 a, b;
  pill_rect(L, kPillText, &a, &b);
  const ImGuiIO& io = ImGui::GetIO();
  const bool hover = inside(io.MousePos, a, b);
  ImDrawList* dl = ImGui::GetForegroundDrawList();
  dl->AddRectFilled(a, b, hover ? kSel : kPanel, L.fs * 0.5f);
  dl->AddRect(a, b, hover ? kAccent : kPanelEdge, L.fs * 0.5f);
  dl->AddText(L.font, L.fs, ImVec2(std::floor(a.x + L.pad), std::floor(a.y + (b.y - a.y - L.fs) * 0.5f)),
              hover ? kAccent : kText, kPillText);
  if (hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    g_pillClicked = true;
  }
}

void open_now() {
  g_open = true;
  g_justOpened = true;
  g_waitRelease = true;
  g_releaseCount = 0;
  g_dragRow = -1;
  g_prevHold = 0;
  g_repeat = 0;
  g_lastMouse = ImGui::GetIO().MousePos;  // a pointer that rests over the panel selects nothing until it moves
  g_confirmExit = false;
  swv_cri_hold_movies(1);
  std::fprintf(stderr, "[settings] PC settings opened\n");
}

void close_now() {
  g_open = false;
  swv_cri_hold_movies(0);
  swv_input_suppress_until_release();
  if (g_dirty) {
    save();
    g_dirty = false;
  }
  std::fprintf(stderr, "[settings] PC settings closed\n");
}

// One pass of the open screen: input, then drawing. Returns false when it closed.
bool run_open() {
  const Layout L = make_layout();
  ImGuiIO& io = ImGui::GetIO();
  float sx = 0, sy = 0;
  unsigned hold = swv_input_poll(&sx, &sy);
  if (sy > 0.6f) hold |= kUp;
  if (sy < -0.6f) hold |= kDown;
  if (sx > 0.6f) hold |= kRight;
  if (sx < -0.6f) hold |= kLeft;
  if (g_sel == R_DEADZONE && kRows[g_sel].kind == SLIDER) {
    // On this row the stick is being tuned: it does not move the selection (the D-pad and the keys still do).
    hold = swv_input_poll(nullptr, nullptr);
  }
  hold &= kUp | kDown | kLeft | kRight | kA | kB | kPlus | kMinus | kHome;
  // The mouse buttons are A and B of the emulated remote as well. Here the left button acts through the
  // pointer only (a click on what it points at), not as "confirm the selected row".
  if (io.MouseDown[0] || (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK)) {
    g_mouseA = 3;
  } else if (g_mouseA > 0) {
    --g_mouseA;
  }
  if (g_mouseA > 0) {
    hold &= ~kA;
  }
  if (g_waitRelease) {  // the press that opened the screen: wait until nothing has been held for a moment
    g_releaseCount = hold == 0 ? g_releaseCount + 1 : 0;
    if (g_releaseCount >= 3) {
      g_waitRelease = false;
    }
    hold = 0;
    g_prevHold = 0;
  }
  unsigned trig = hold & ~g_prevHold;
  const unsigned dirs = hold & (kUp | kDown | kLeft | kRight);
  if (dirs && dirs == (g_prevHold & (kUp | kDown | kLeft | kRight))) {
    if (++g_repeat >= 24 && (g_repeat - 24) % 5 == 0) {  // auto-repeat: 0.4 s, then 12 per second
      trig |= dirs;
    }
  } else {
    g_repeat = 0;
  }
  g_prevHold = hold;

  if (g_confirmExit) {
    // The exit question takes all input: Left / Right choose, A answers, anything that closes means No.
    ImVec2 b0, b1, n0, n1, y0, y1;
    confirm_rects(L, &b0, &b1, &n0, &n1, &y0, &y1);
    const ImVec2 mp = io.MousePos;
    const bool mMoved = mp.x != g_lastMouse.x || mp.y != g_lastMouse.y;
    g_lastMouse = mp;
    const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (trig & (kLeft | kRight | kUp | kDown)) g_confirmYes = !g_confirmYes;
    if ((mMoved || click) && inside(mp, n0, n1)) g_confirmYes = false;
    if ((mMoved || click) && inside(mp, y0, y1)) g_confirmYes = true;
    const bool answer = (trig & kA) || (click && (inside(mp, n0, n1) || inside(mp, y0, y1)));
    const bool cancel = (trig & (kB | kMinus | kPlus | kHome)) || (click && !inside(mp, b0, b1));
    g_justOpened = false;
    draw(L);
    draw_confirm(L);
    if (cancel || (answer && !g_confirmYes)) {
      g_confirmExit = false;
      return true;
    }
    if (answer) {
      g_exitNow = true;
      return false;  // closes the screen; ui_frame then asks the game to shut down
    }
    return true;
  }
  bool close = false;
  if (trig & kUp) g_sel = (g_sel + R_COUNT - 1) % R_COUNT;
  if (trig & kDown) g_sel = (g_sel + 1) % R_COUNT;
  if (trig & (kLeft | kRight)) {
    const int dir = (trig & kRight) ? 1 : -1;
    if (kRows[g_sel].kind == BUTTON) {
      g_sel = R_DEFAULTS + (g_sel - R_DEFAULTS + dir + 3) % 3;
    } else {
      change(g_sel, dir);
    }
  }
  if (trig & kA) {
    if (g_sel == R_CLOSE) {
      close = true;
    } else if (g_sel == R_EXIT) {
      g_confirmExit = true;
      g_confirmYes = false;
    } else if (g_sel == R_DEFAULTS) {
      defaults();
    } else if (kRows[g_sel].kind == CHOICE) {
      change(g_sel, 1);
    }
  }
  if (trig & (kB | kMinus | kPlus | kHome)) {
    close = true;
  }

  // Mouse: moving over a row selects it; a click changes it; the volume bars can be dragged.
  const ImVec2 m = io.MousePos;
  const bool moved = m.x != g_lastMouse.x || m.y != g_lastMouse.y;
  g_lastMouse = m;
  const bool clicked = !g_justOpened && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
  if (!io.MouseDown[0]) {
    g_dragRow = -1;
  }
  for (int i = 0; i < R_COUNT; ++i) {
    ImVec2 a, b;
    row_rect(L, i, &a, &b);
    if (!inside(m, a, b)) {
      continue;
    }
    if (moved || clicked) {
      g_sel = i;
    }
    if (!clicked) {
      continue;
    }
    if (i == R_CLOSE) {
      close = true;
    } else if (i == R_EXIT) {
      g_confirmExit = true;
      g_confirmYes = false;
    } else if (i == R_DEFAULTS) {
      defaults();
    } else if (kRows[i].kind == CHOICE) {
      change(i, m.x < L.valX0 + (L.valX1 - L.valX0) * 0.25f ? -1 : 1);
    } else {
      g_dragRow = i;
    }
  }
  if (g_dragRow >= 0 && io.MouseDown[0]) {
    float x0, x1;
    slider_bar(L, &x0, &x1);
    const float full = g_dragRow == R_DEADZONE ? 50.0f : 100.0f;
    const int v = std::clamp(static_cast<int>(std::lround((m.x - x0) / (x1 - x0) * full)), 0, static_cast<int>(full));
    int* cur = g_dragRow == R_DEADZONE ? &get().stickDeadzone : volume_of(g_dragRow);
    if (cur && *cur != v) {
      *cur = v;
      touch(field_of(g_dragRow));
      g_dirty = true;
      apply_runtime();
    }
  }
  if (clicked && !inside(m, L.p0, L.p1)) {
    close = true;  // a click outside the panel
  }
  g_justOpened = false;
  draw(L);
  if (g_confirmExit) {
    draw_confirm(L);
    return true;
  }
  return !close;
}
}  // namespace

void ui_init_fonts() {
  ImGuiIO& io = ImGui::GetIO();
  // Dear ImGui's built-in 13-pixel font at whole multiples: sharp at every size the panel uses.
  for (int k = 1; k <= 4; ++k) {
    ImFontConfig cfg;
    cfg.SizePixels = 13.0f * static_cast<float>(k);
    cfg.OversampleH = cfg.OversampleV = 1;
    cfg.PixelSnapH = true;
    g_fonts[k - 1] = io.Fonts->AddFontDefault(&cfg);
  }
  io.IniFilename = nullptr;  // no imgui.ini: the port keeps its settings in sakurawars5.ini
  io.LogFilename = nullptr;
}

void ui_set_enabled(bool on) { g_enabled = on; }
void ui_set_running_version(const std::string& v) { g_runningVersion = v; }
bool ui_is_open() { return g_open; }
void ui_request_toggle() { g_reqToggle = true; }
void ui_set_exit_callback(void (*fn)()) { g_exitCb = fn; }
void ui_dev_request_exit() {  // DEV (--save-test exit): as "Exit game" answered with Yes
  if (g_open) {
    g_exitNow = true;
    g_devClose = true;
  }
}
void ui_request_close() { g_reqClose = true; }
void request_fullscreen_toggle() { g_reqFullscreen = true; }

int ui_frame() {
  if (g_reqFullscreen.exchange(false)) {
    apply_fullscreen(!get().fullscreen);
    save();
  }
  ImGuiContext* ctx = ImGui::GetCurrentContext();
  if (!g_enabled || ctx == nullptr || !ctx->WithinFrameScope) {
    if (!g_open) {
      track_window_size();  // the window is remembered also without the screen (Null backend)
    }
    g_reqToggle = false;
    g_reqClose = false;
    return g_open ? 1 : 0;
  }
  // Second gamepad way in and out, for systems that keep the Guide button to themselves: both stick buttons held
  // for half a second.
  static int chord = 0;
  if (swv_input_stick_clicks_held()) {
    if (++chord == 30) {
      g_reqToggle = true;
    }
  } else {
    chord = 0;
  }
  // HOME (a gamepad's Guide button, Backspace): the game never acts on it on the PC (decomp GnkHbm_Calc), the port
  // opens its settings with it, wherever the game reads the pad. (While the screen is open it closes it: run_open.)
  static bool homeWas = false;
  const bool homeNow = (swv_input_last_hold() & kHome) != 0;
  if (!g_open && homeNow && !homeWas) {
    g_reqToggle = true;
  }
  homeWas = homeNow;
  const bool toggle = g_reqToggle.exchange(false), esc = g_reqClose.exchange(false);
  if (!g_open) {
    track_window_size();
    if (toggle || g_pillClicked) {
      g_pillClicked = false;
      open_now();
    } else if (g_optScreenSeen) {
      draw_pill();
    }
    g_optScreenSeen = false;
    if (!g_open) {
      return 0;
    }
  } else if (g_confirmExit && (toggle || esc)) {
    g_confirmExit = false;  // Esc / F1 on the exit question: No
  } else if ((toggle || esc) && !g_devClose) {
    close_now();
    return 0;
  }
  if (g_devClose) {
    g_devClose = false;
    close_now();
    if (g_exitNow) {
      g_exitNow = false;
      save();
      std::fprintf(stderr, "[settings] Exit game: asking the game to shut down\n");
      if (g_exitCb) {
        g_exitCb();
      }
    }
    return 0;
  }
  if (!run_open()) {
    close_now();
    if (g_exitNow) {
      g_exitNow = false;
      save();
      std::fprintf(stderr, "[settings] Exit game: asking the game to shut down\n");
      if (g_exitCb) {
        g_exitCb();  // the window-close path: the game's power callback, its own shutdown, then the port's
      }
    }
    return 0;
  }
  return 1;
}

}  // namespace swvpc

// Called by the game's Options screen (decomp SysOption_State3, TARGET_PC) every frame it accepts input.
// Returns 1 when the PC settings were asked for: the screen then skips its own input for that frame.
extern "C" int swv_pc_options_screen(void) {
  using namespace swvpc;
  if (!g_enabled) {
    return 0;
  }
  g_optScreenSeen = true;
  const unsigned hold = swv_input_last_hold();
  const bool minus = (hold & kMinus) && !(g_optPrevHold & kMinus);
  g_optPrevHold = hold;
  if (minus) {
    ui_request_toggle();
    return 1;
  }
  // A click on the port's label is also the remote's A button: while the left button is down on the label the
  // game's screen takes no input, so that the click does not confirm whatever the game's cursor is on.
  if (g_pillClicked) {
    return 1;
  }
  const bool down = ImGui::GetCurrentContext() != nullptr &&
                    (ImGui::GetIO().MouseDown[0] || (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK));
  return down && pill_hovered() ? 1 : 0;
}
