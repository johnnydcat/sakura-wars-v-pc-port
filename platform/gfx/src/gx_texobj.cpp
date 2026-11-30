// GXTexObj / GXTlutObj bridge.
//
// The game embeds the Wii's 32-byte GXTexObj and 12-byte GXTlutObj in its own structs and stack frames;
// aurora's are 64 and 40 bytes under TARGET_PC. The game-side object keeps the Wii layout (so code that
// copies or peeks into it keeps working), and the aurora object lives in a side table keyed by the game
// object's address:
//
//   game GXTexObj (Wii __GXTexObjInt)          side entry
//   0x00 mode0   (wrap, filter, LOD bias, ...)  GXTexObj aurora object (64 bytes)
//   0x04 mode1   (min/max LOD)                  snapshot of the 32 game bytes it was built from
//   0x08 image0  (w-1 | h-1 << 10 | fmt << 20)  texture epoch it was last loaded in
//   0x0C image3  PC: the full data pointer (Wii: physical address >> 5)
//   0x10 userData
//   0x14 fmt, 0x18 tlut name, 0x1C loadCnt (u16), 0x1E loadFmt, 0x1F flags (1 = mipmap, 2 = not CI)
//
// If the game bytes no longer match the snapshot (the object was copied by value, reinitialised by hand,
// or the address was reused), the aurora object is rebuilt from the Wii fields. aurora caches GPU
// textures by object id + data version; the bridge bumps the version (GXInitTexObjData) whenever the
// texture memory may have changed: on GXInvalidateTexAll (the game calls it every frame in IzFrame_Begin)
// and on DC cache flushes that overlap the texture (swv_gfx_invalidate_range, called by the OS layer).
// aurora then re-hashes the texel data and re-uploads only if it really changed (movie frames).
#include "swv/u8path.h"
#include "bridge.hpp"
#include "swv/gfx.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <vector>

// DEV SWV_DUMP_TEX=DIR (UTF-8, swv/u8path.h), or nullptr
static const char* dump_tex_dir() {
  static const std::string dir = swv::upath::env("SWV_DUMP_TEX");
  return dir.empty() ? nullptr : dir.c_str();
}

namespace swv::gfx {
namespace {

struct GameTexObj {
  u32 mode0, mode1, image0, image3;
  void* userData;
  u32 fmt, tlutName;
  u16 loadCnt;
  u8 loadFmt, flags;
};
static_assert(sizeof(GameTexObj) == 0x20);

struct GameTlutObj {
  u32 tlut;       // fmt << 10 (Wii: | TMEM address)
  u32 loadTlut0;  // PC: the full data pointer (Wii: physical address >> 5 | 0x64 << 24)
  u16 numEntries;
  u16 pad;
};
static_assert(sizeof(GameTlutObj) == 0x0C);

struct TexEntry {
  GXTexObj obj;
  GameTexObj snap;
  u32 epoch;
  uintptr_t lo, hi;  // data range, for range invalidation
  bool live;
};

struct TlutEntry {
  GXTlutObj obj;
  GameTlutObj snap;
  u32 epoch;
  uintptr_t lo, hi;
  bool live;
};

std::mutex s_mutex;
std::unordered_map<const void*, TexEntry> s_tex;
std::unordered_map<const void*, TlutEntry> s_tlut;
u32 s_epoch = 1;  // bumped by GXInvalidateTexAll
// aurora objects replaced by a rebuild. GXDestroyTexObj writes a FIFO command, so it must run on the GX
// thread inside a frame and outside display-list recording: retired objects are destroyed at present time.
std::vector<GXTexObj> s_retiredTex;
std::vector<GXTlutObj> s_retiredTlut;
// GXCopyTex destinations aurora serves from its GPU-side EFB copies (destination -> byte size), and the
// ones whose memory the CPU has rewritten since (a DC flush/store overlapped them). aurora never forgets a
// copy: when the game frees a copy buffer and its heap later hands the same address to a texture it builds
// on the CPU, every GXLoadTexObj of that texture would sample the old EFB copy instead (the ADV message
// window after the prologue's glare filter). On the Wii the CPU's writes simply replace the copied texels.
std::unordered_map<const void*, u32> s_copies;
std::vector<const void*> s_staleCopies;
std::atomic<bool> s_haveStaleCopies{false};

// caller holds s_mutex; GX thread, frame open, not recording a display list (GXDestroyCopyTex writes the FIFO)
void evict_stale_copies_locked() {
  for (const void* dest : s_staleCopies) {
    SWV_LOG_LIMITED(16, "GX: EFB copy at %p dropped: the CPU rewrote that memory", dest);
    GXDestroyCopyTex(const_cast<void*>(dest));
  }
  s_staleCopies.clear();
  s_haveStaleCopies.store(false, std::memory_order_relaxed);
}

constexpr GXTexFilter kHwToFilter[8] = {GX_NEAR,   GX_NEAR_MIP_NEAR, GX_NEAR_MIP_LIN, GX_NEAR,
                                        GX_LINEAR, GX_LIN_MIP_NEAR,  GX_LIN_MIP_LIN,  GX_NEAR};
constexpr u8 kFilterToHw[6] = {0, 4, 1, 5, 2, 6};

inline u32 bits(u32 v, u32 shift, u32 n) { return (v >> shift) & ((1u << n) - 1); }
inline void set_bits(u32& v, u32 shift, u32 n, u32 x) {
  const u32 m = ((1u << n) - 1) << shift;
  v = (v & ~m) | ((x << shift) & m);
}

bool is_ci(u32 fmt) { return fmt == GX_TF_C4 || fmt == GX_TF_C8 || fmt == GX_TF_C14X2; }

u32 tlut_bytes(u16 n) { return u32(n) * 2; }

// Wii register fields for an object as GXInitTexObj leaves it (same formulas as the SDK and aurora).
void wii_init_fields(GameTexObj& g, const void* data, u16 w, u16 h, u32 fmt, u32 ws, u32 wt, bool mip) {
  std::memset(&g, 0, sizeof(g));
  set_bits(g.mode0, 0, 2, ws);
  set_bits(g.mode0, 2, 2, wt);
  set_bits(g.mode0, 4, 1, 1);  // mag linear
  if (mip) {
    set_bits(g.mode0, 5, 3, 6);  // LIN_MIP_LIN
    u32 maxDim = std::max<u32>(w, h), lg = 0;
    while (maxDim > 1) {
      maxDim >>= 1;
      ++lg;
    }
    set_bits(g.mode1, 8, 8, 16 * lg);
  } else {
    set_bits(g.mode0, 5, 3, 4);  // LINEAR
  }
  set_bits(g.image0, 0, 10, w - 1u);
  set_bits(g.image0, 10, 10, h - 1u);
  set_bits(g.image0, 20, 4, fmt & 0xF);
  g.image3 = static_cast<u32>(reinterpret_cast<uintptr_t>(data));
  g.fmt = fmt;
  g.flags = (mip ? 1 : 0) | (is_ci(fmt) ? 0 : 2);
}

void set_range(TexEntry& e, const GameTexObj& g) {
  const u16 w = bits(g.image0, 0, 10) + 1, h = bits(g.image0, 10, 10) + 1;
  const bool mip = g.flags & 1;
  const u8 maxLod = mip ? static_cast<u8>(bits(g.mode1, 8, 8) / 16 + 1) : 0;
  e.lo = g.image3;
  e.hi = e.lo + GXGetTexBufferSize(w, h, g.fmt, mip, maxLod);
}

// Build the aurora object from the game's Wii fields.
void rebuild(TexEntry& e, const GameTexObj& g) {
  if (e.live) {
    s_retiredTex.push_back(e.obj);
  }
  const void* data = reinterpret_cast<const void*>(static_cast<uintptr_t>(g.image3));
  const u16 w = bits(g.image0, 0, 10) + 1, h = bits(g.image0, 10, 10) + 1;
  const auto ws = static_cast<GXTexWrapMode>(bits(g.mode0, 0, 2));
  const auto wt = static_cast<GXTexWrapMode>(bits(g.mode0, 2, 2));
  const bool mip = g.flags & 1;
  if (!(g.flags & 2)) {
    GXInitTexObjCI(&e.obj, data, w, h, static_cast<GXCITexFmt>(g.fmt), ws, wt, mip, g.tlutName);
  } else {
    GXInitTexObj(&e.obj, data, w, h, static_cast<GXTexFmt>(g.fmt), ws, wt, mip);
  }
  const auto minF = kHwToFilter[bits(g.mode0, 5, 3)];
  const auto magF = bits(g.mode0, 4, 1) ? GX_LINEAR : GX_NEAR;
  const f32 bias = static_cast<f32>(static_cast<int8_t>(bits(g.mode0, 9, 8))) / 32.0f;
  const bool edge = bits(g.mode0, 8, 1) == 0;
  const auto aniso = static_cast<GXAnisotropy>(bits(g.mode0, 19, 2));
  const bool clamp = bits(g.mode0, 21, 1);
  GXInitTexObjLOD(&e.obj, minF, magF, bits(g.mode1, 0, 8) / 16.0f, bits(g.mode1, 8, 8) / 16.0f, bias, clamp, edge,
                  aniso);
  if (g.userData) {
    GXInitTexObjUserData(&e.obj, g.userData);
  }
  e.snap = g;
  e.epoch = s_epoch;
  e.live = true;
  set_range(e, g);
}

// Entry for a game object, rebuilt if the game bytes changed behind our back.
TexEntry& entry(const void* gobj) {
  const auto& g = *static_cast<const GameTexObj*>(gobj);
  TexEntry& e = s_tex[gobj];
  if (!e.live || std::memcmp(&e.snap, &g, sizeof(g)) != 0) {
    if (e.live) {
      ++g_stats.texobjRebuilds;
    }
    rebuild(e, g);
  }
  return e;
}

void commit(TexEntry& e, void* gobj) {
  std::memcpy(gobj, &e.snap, sizeof(e.snap));
}

TlutEntry& tlut_entry(const void* gobj) {
  const auto& g = *static_cast<const GameTlutObj*>(gobj);
  TlutEntry& e = s_tlut[gobj];
  if (!e.live || std::memcmp(&e.snap, &g, sizeof(g)) != 0) {
    if (e.live) {
      s_retiredTlut.push_back(e.obj);
    }
    const void* data = reinterpret_cast<const void*>(static_cast<uintptr_t>(g.loadTlut0));
    GXInitTlutObj(&e.obj, data, static_cast<GXTlutFmt>(bits(g.tlut, 10, 2)), g.numEntries);
    e.snap = g;
    e.epoch = s_epoch;
    e.live = true;
    e.lo = g.loadTlut0;
    e.hi = e.lo + tlut_bytes(g.numEntries);
  }
  return e;
}

} // namespace

void tex_flush_retired() {
  std::lock_guard lk(s_mutex);
  if (!vtx_in_display_list()) {
    evict_stale_copies_locked();
  }
  for (auto& o : s_retiredTex) {
    GXDestroyTexObj(&o);
  }
  for (auto& o : s_retiredTlut) {
    GXDestroyTlutObj(&o);
  }
  s_retiredTex.clear();
  s_retiredTlut.clear();
}

void tex_invalidate_all() {
  std::lock_guard lk(s_mutex);
  ++s_epoch;
  ++g_stats.texInvalidations;
}

void tex_note_copy(const void* dest, u32 bytes) {
  std::lock_guard lk(s_mutex);
  s_copies[dest] = bytes ? bytes : 1;
  // a copy made after the CPU wrote the memory is the newer content
  std::erase(s_staleCopies, dest);
}

void tex_evict_stale_copies() {
  if (!s_haveStaleCopies.load(std::memory_order_relaxed) || vtx_in_display_list()) {
    return;
  }
  std::lock_guard lk(s_mutex);
  evict_stale_copies_locked();
}

void tex_invalidate_range(uintptr_t lo, uintptr_t hi) {
  std::lock_guard lk(s_mutex);
  for (auto it = s_copies.begin(); it != s_copies.end();) {
    const auto d = reinterpret_cast<uintptr_t>(it->first);
    if (d < hi && lo < d + it->second) {
      s_staleCopies.push_back(it->first);
      s_haveStaleCopies.store(true, std::memory_order_relaxed);
      it = s_copies.erase(it);
    } else {
      ++it;
    }
  }
  for (auto& [k, e] : s_tex) {
    if (e.live && e.lo < hi && lo < e.hi) {
      e.epoch = 0;  // stale: never equal to s_epoch
    }
  }
  for (auto& [k, e] : s_tlut) {
    if (e.live && e.lo < hi && lo < e.hi) {
      e.epoch = 0;
    }
  }
}

} // namespace swv::gfx

using namespace swv::gfx;

// EFB copy -> main memory (swv/gfx.h). aurora keeps GXCopyTex results on the GPU; its readback service delivers
// the texels in the Wii's layout a few frames after a capture request.
namespace {
struct CopyReadback {
  AuroraReadbackStream stream;
  unsigned polls;
};
std::unordered_map<void*, CopyReadback> s_readbacks;  // GX thread only
}  // namespace

extern "C" int swv_gfx_copy_readback(void* dest) {
  u32 bytes = 0;
  {
    std::lock_guard lk(s_mutex);
    const auto c = s_copies.find(dest);
    if (c == s_copies.end()) {
      return -1;  // not (or no longer) an EFB copy: the memory is the CPU's
    }
    bytes = c->second;
  }
  const auto it = s_readbacks.find(dest);
  if (it == s_readbacks.end()) {
    if (!on_gx_thread() || !frame_open() || vtx_in_display_list()) {
      return 0;  // the request is a FIFO command: try again next frame
    }
    gx_pre("swv_gfx_copy_readback");
    const AuroraReadbackStream stream = AuroraReadbackCreateStream();
    const AuroraReadbackCopySrc src{1, dest};
    if (stream == 0 || !AuroraReadbackCaptureCopies(stream, &src, 1)) {
      if (stream != 0) {
        AuroraReadbackDestroyStream(stream);
      }
      SWV_LOG_LIMITED(4, "GX: EFB copy readback of %p refused", dest);
      return -1;
    }
    s_readbacks.emplace(dest, CopyReadback{stream, 0});
    return 0;
  }
  AuroraReadbackDest out{1, dest, bytes, GX_FALSE};
  if (AuroraReadbackGet(it->second.stream, &out, 1) && out.found) {
    AuroraReadbackDestroyStream(it->second.stream);
    s_readbacks.erase(it);
    return 1;
  }
  if (++it->second.polls > 240) {
    SWV_LOG_LIMITED(4, "GX: EFB copy readback of %p (%u bytes) did not arrive", dest, bytes);
    AuroraReadbackDestroyStream(it->second.stream);
    s_readbacks.erase(it);
    return -1;
  }
  return 0;
}

// ---- Text edges (docs/deviations/README.md entry 11, docs/gfx_bridge.md "Textures: text edges")
// The game's font is two CI4 textures with an alpha ramp (HyFont: the ASCII atlas and the glyph cache), which
// the decomp registers here by their texel buffers. Above 640x480, a texture map that has one of them loaded
// is flagged to aurora (GXSetTexAlphaEdges), whose shader then draws the 0.5 crossing of the filtered alpha
// as an edge one output pixel wide instead of the magnified ramp; the outline copies of a glyph, which the game's
// text draw marks (swv_gfx_text_outline), are widened by half a texel first so that they join. Nothing else is
// ever flagged.
namespace {
struct GlyphBuf {
  uintptr_t lo, hi;
};
std::vector<GlyphBuf> s_glyphBufs;            // under s_mutex
std::atomic<int> s_textEdgesSetting{-1};      // swv_gfx_set_text_edges: -1 = unset (SWV_TEXT_EDGES decides)
u8 s_edgeMask = 0, s_edgeMode = 0;            // GX thread: what aurora was told last

bool glyph_texture_locked(uintptr_t data) {
  for (const GlyphBuf& b : s_glyphBufs) {
    if (data >= b.lo && data < b.hi) {
      return true;
    }
  }
  return false;
}

// The mode as aurora takes it (GX_AURORA_SET_TEX_ALPHA_EDGES): 0 = off, 1 = sharp, 2 = sharp for the outline
// copies of a glyph (swv_gfx_text_outline), 3 = point sampling (SWV_TEXT_EDGES=point, a dev comparison).
int text_edges_mode() {
  static const int env = [] {
    const char* v = std::getenv("SWV_TEXT_EDGES");
    if (!v || !*v) {
      return -1;
    }
    if (!std::strcmp(v, "0") || !std::strcmp(v, "original")) {
      return 0;
    }
    return std::strcmp(v, "point") == 0 ? 3 : 1;
  }();
  const int set = s_textEdgesSetting.load(std::memory_order_relaxed);
  if (set == 0 || (set < 0 && env == 0) || text_test_blocks_sharp()) {  // the start-up check (text_test.cpp)
    return 0;
  }
  return env > 0 ? env : 1;  // the dev comparison replaces "sharp"
}

bool s_edgeOutline = false;  // GX thread: the draws now are outline copies

// The TLUTs loaded into each slot (GX thread), for the palette check below.
struct TlutSlot {
  const u8* data;
  u16 n;
  u8 fmt;
};
TlutSlot s_tlutSlot[16] = {};

// A glyph texture is given the sharp edge only if the alpha of its palette reaches 3/4: the edge is drawn where the
// filtered alpha crosses 1/2, so a palette whose alpha stays below that would make the text vanish, where the Wii's
// filtering still shows it faintly. That is what happened on Windows before decomp HyPaletteUnit_SetColors was fixed
// (its alpha ramp stopped at 0x7F); the check stays as a guard. IA8 palettes only (the font's); others pass.
bool glyph_palette_ok(u32 tlutName) {
  if (tlutName >= 16) {
    return true;
  }
  const TlutSlot& t = s_tlutSlot[tlutName];
  if (t.data == nullptr || t.fmt != GX_TL_IA8 || t.n == 0) {
    return true;
  }
  u8 maxA = 0;
  for (u32 i = 0; i < t.n && i < 256; ++i) {
    maxA = std::max(maxA, t.data[2 * i]);  // big-endian IA8 entry: alpha, then intensity
  }
  if (maxA >= 0xC0) {
    return true;
  }
  SWV_LOG_LIMITED(4, "text edges: the font palette in TLUT %u reaches alpha %#x only: drawn as Original", tlutName,
                  maxA);
  return false;
}

void text_edges_send(u8 mask, u8 base) {
  u8 mode = mask != 0 ? base : 0;
  if (s_edgeOutline && mode == 1) {
    mode = 2;
  }
  if (mask != s_edgeMask || mode != s_edgeMode) {
    GXSetTexAlphaEdges(mask, mode);
    s_edgeMask = mask;
    s_edgeMode = mode;
    if (dump_prims_now()) [[unlikely]] {
      std::fprintf(stderr, "[gx] text edges: maps %#x mode %u\n", mask, mode);
    }
  }
}
u8 s_edgeBase = 0;  // GX thread: the mode of the flagged maps, outline copies aside

// GX thread, right before aurora's GXLoadTexObj of map `id`
void text_edges_load(GXTexMapID id, bool glyph) {
  if (id >= 8) {
    return;
  }
  const u8 bit = static_cast<u8>(1u << id);
  u8 mask = static_cast<u8>(s_edgeMask & ~bit);
  if (glyph) {
    const int m = text_edges_mode();
    u32 w = 0, h = 0;
    AuroraGetRenderSize(&w, &h);
    if (m > 0 && (w > 640 || h > 480)) {
      mask |= bit;
      s_edgeBase = static_cast<u8>(m);
    }
  }
  text_edges_send(mask, s_edgeBase);
}
}  // namespace

// The game's text draw marks the outline copies of its glyphs (decomp: GnuText_AddQuads_PC, list node 0x59).
extern "C" void swv_gfx_text_outline(int outline) {
  if (s_edgeOutline != (outline != 0)) {
    s_edgeOutline = outline != 0;
    text_edges_send(s_edgeMask, s_edgeBase);
  }
}

extern "C" int swv_gfx_text_edges_active(void) {
  if (text_edges_mode() == 0) {
    return 0;
  }
  u32 w = 0, h = 0;
  AuroraGetRenderSize(&w, &h);
  return w > 640 || h > 480;
}

extern "C" void swv_gfx_glyph_texture(const void* data, unsigned int bytes) {
  const auto lo = reinterpret_cast<uintptr_t>(data);
  std::lock_guard lk(s_mutex);
  std::erase_if(s_glyphBufs, [lo](const GlyphBuf& b) { return b.lo == lo; });
  if (data && bytes) {
    s_glyphBufs.push_back({lo, lo + bytes});
  }
}

extern "C" void swv_gfx_set_text_edges(int on) { s_textEdgesSetting.store(on < 0 ? -1 : (on > 2 ? 1 : on)); }

// "Sharp, solid outline": asked by the game's text draw (decomp GnuTextBuf_DrawText), which then makes the copies of
// an outline opaque and puts them on a circle. Only while the sharp edges are drawn at all.
extern "C" int swv_gfx_text_outline_solid(void) {
  static const bool env = [] {
    const char* v = std::getenv("SWV_TEXT_EDGES");
    return v == nullptr || *v == 0 || std::strcmp(v, "solid") == 0;  // unset: the default
  }();
  const int set = s_textEdgesSetting.load(std::memory_order_relaxed);
  return (set == 2 || (set < 0 && env)) && swv_gfx_text_edges_active() ? 1 : 0;
}

extern "C" void swv_gfx_invalidate_range(const void* addr, unsigned int len) {
  const auto lo = reinterpret_cast<uintptr_t>(addr);
  tex_invalidate_range(lo, lo + len);
}

// ---- texture objects (no FIFO traffic: may be called from any thread)
SWV_GAME(void, GXInitTexObj, (void* obj, const void* data, u16 w, u16 h, GXTexFmt fmt, GXTexWrapMode ws,
                              GXTexWrapMode wt, GXBool mip)) {
  GameTexObj g;
  wii_init_fields(g, data, w, h, fmt, ws, wt, mip);
  std::memcpy(obj, &g, sizeof(g));
  std::lock_guard lk(s_mutex);
  commit(entry(obj), obj);
}

SWV_GAME(void, GXInitTexObjCI, (void* obj, const void* data, u16 w, u16 h, GXCITexFmt fmt, GXTexWrapMode ws,
                                GXTexWrapMode wt, GXBool mip, u32 tlut)) {
  GameTexObj g;
  wii_init_fields(g, data, w, h, fmt, ws, wt, mip);
  g.flags &= ~2;
  g.tlutName = tlut;
  std::memcpy(obj, &g, sizeof(g));
  std::lock_guard lk(s_mutex);
  commit(entry(obj), obj);
}

SWV_GAME(void, GXInitTexObjLOD, (void* obj, GXTexFilter minF, GXTexFilter magF, f32 minLod, f32 maxLod, f32 bias,
                                 GXBool clamp, GXBool edge, GXAnisotropy aniso)) {
  auto& g = *static_cast<GameTexObj*>(obj);
  const f32 b = std::clamp(bias, -4.0f, 3.99f);
  set_bits(g.mode0, 9, 8, static_cast<u8>(static_cast<int>(32.0f * b)));
  set_bits(g.mode0, 4, 1, magF == GX_LINEAR);
  set_bits(g.mode0, 5, 3, kFilterToHw[minF < 6 ? minF : 0]);
  set_bits(g.mode0, 8, 1, edge ? 0 : 1);
  set_bits(g.mode0, 17, 2, 0);
  set_bits(g.mode0, 19, 2, aniso);
  set_bits(g.mode0, 21, 1, clamp ? 1 : 0);
  set_bits(g.mode1, 0, 8, static_cast<u8>(16.0f * std::clamp(minLod, 0.0f, 10.0f)));
  set_bits(g.mode1, 8, 8, static_cast<u8>(16.0f * std::clamp(maxLod, 0.0f, 10.0f)));
  std::lock_guard lk(s_mutex);
  entry(obj);  // rebuilds from the updated fields (filters/LOD are part of the snapshot)
}

SWV_GAME(void, GXInitTexObjFilter, (void* obj, GXTexFilter minF, GXTexFilter magF)) {
  auto& g = *static_cast<GameTexObj*>(obj);
  set_bits(g.mode0, 5, 3, kFilterToHw[minF < 6 ? minF : 0]);
  set_bits(g.mode0, 4, 1, magF == GX_LINEAR);
  std::lock_guard lk(s_mutex);
  entry(obj);
}

SWV_GAME(void, GXInitTexObjWrapMode, (void* obj, GXTexWrapMode ws, GXTexWrapMode wt)) {
  auto& g = *static_cast<GameTexObj*>(obj);
  set_bits(g.mode0, 0, 2, ws);
  set_bits(g.mode0, 2, 2, wt);
  std::lock_guard lk(s_mutex);
  entry(obj);
}

SWV_GAME(void, GXInitTexObjTlut, (void* obj, u32 tlut)) {
  static_cast<GameTexObj*>(obj)->tlutName = tlut;
  std::lock_guard lk(s_mutex);
  entry(obj);
}

SWV_GAME(void, GXInitTexObjData, (void* obj, const void* data)) {
  static_cast<GameTexObj*>(obj)->image3 = static_cast<u32>(reinterpret_cast<uintptr_t>(data));
  std::lock_guard lk(s_mutex);
  entry(obj);
}

SWV_GAME(void, GXInitTexObjUserData, (void* obj, void* ud)) { static_cast<GameTexObj*>(obj)->userData = ud; }
SWV_GAME(void*, GXGetTexObjUserData, (const void* obj)) { return static_cast<const GameTexObj*>(obj)->userData; }
SWV_GAME(void*, GXGetTexObjData, (const void* obj)) {
  return reinterpret_cast<void*>(static_cast<uintptr_t>(static_cast<const GameTexObj*>(obj)->image3));
}
SWV_GAME(u16, GXGetTexObjWidth, (const void* obj)) { return bits(static_cast<const GameTexObj*>(obj)->image0, 0, 10) + 1; }
SWV_GAME(u16, GXGetTexObjHeight, (const void* obj)) { return bits(static_cast<const GameTexObj*>(obj)->image0, 10, 10) + 1; }
SWV_GAME(GXTexFmt, GXGetTexObjFmt, (const void* obj)) { return static_cast<GXTexFmt>(static_cast<const GameTexObj*>(obj)->fmt); }
SWV_GAME(GXTexWrapMode, GXGetTexObjWrapS, (const void* obj)) {
  return static_cast<GXTexWrapMode>(bits(static_cast<const GameTexObj*>(obj)->mode0, 0, 2));
}
SWV_GAME(GXTexWrapMode, GXGetTexObjWrapT, (const void* obj)) {
  return static_cast<GXTexWrapMode>(bits(static_cast<const GameTexObj*>(obj)->mode0, 2, 2));
}
SWV_GAME(GXBool, GXGetTexObjMipMap, (const void* obj)) { return static_cast<const GameTexObj*>(obj)->flags & 1; }
SWV_GAME(u32, GXGetTexObjTlut, (const void* obj)) { return static_cast<const GameTexObj*>(obj)->tlutName; }

SWV_GAME(void, GXLoadTexObj, (void* obj, GXTexMapID id)) {
  gx_pre("GXLoadTexObj");
  tex_evict_stale_copies();  // before this load can resolve to a stale copy
  std::unique_lock lk(s_mutex);
  TexEntry& e = entry(obj);
  if (e.epoch != s_epoch) {
    // memory may have changed: new data version -> aurora re-hashes on next use
    GXInitTexObjData(&e.obj, reinterpret_cast<const void*>(static_cast<uintptr_t>(e.snap.image3)));
    e.epoch = s_epoch;
  }
  GXTexObj copy = e.obj;
  if (dump_prims_now()) [[unlikely]] {
    const GameTexObj& g = e.snap;
    std::fprintf(stderr, "[gx] GXLoadTexObj %p map %u: data %#x %ux%u fmt %u tlut %u mode0 %#x mode1 %#x flags %u\n", obj,
                 unsigned(id), g.image3, bits(g.image0, 0, 10) + 1, bits(g.image0, 10, 10) + 1, g.fmt, g.tlutName,
                 g.mode0, g.mode1, g.flags);
    if (const char* dir = dump_tex_dir(); dir && g.image3) {  // raw texel data, for offline decoding
      const unsigned w = bits(g.image0, 0, 10) + 1, h = bits(g.image0, 10, 10) + 1;
      char path[512];
      std::snprintf(path, sizeof path, "%s/tex_%08x_%ux%u_f%u_t%u.bin", dir, g.image3, w, h, g.fmt, g.tlutName);
      if (FILE* f = swv::upath::fopen(path, "wb")) {
        std::fwrite(reinterpret_cast<const void*>(static_cast<uintptr_t>(g.image3)), 1,
                    GXGetTexBufferSize(w, h, g.fmt, GX_FALSE, 0), f);
        std::fclose(f);
      }
    }
    if (g.fmt == GX_TF_C4 && bits(g.image0, 0, 10) + 1 <= 32 && g.image3) {  // small C4 textures: the first 8x8 tile
      const u8* t = reinterpret_cast<const u8*>(static_cast<uintptr_t>(g.image3));
      char buf[32 * 3 + 1], *p = buf;
      for (unsigned i = 0; i < 32; ++i) {
        p += std::snprintf(p, 4, "%02x%s", t[i], i % 4 == 3 ? " " : "");
      }
      std::fprintf(stderr, "[gx]   c4 texels (tile 0): %s\n", buf);
    }
  }
  ++g_trace.texLoads[GXGetTexObjFmt(&copy) & 15];
  {
    const GameTexObj& g = e.snap;
    clamp_note_texture(id, reinterpret_cast<const void*>(static_cast<uintptr_t>(g.image3)),
                       static_cast<u16>(bits(g.image0, 0, 10) + 1), static_cast<u16>(bits(g.image0, 10, 10) + 1),
                       static_cast<u8>(bits(g.mode0, 0, 2)), static_cast<u8>(bits(g.mode0, 2, 2)), bits(g.mode0, 4, 1) != 0,
                       static_cast<u8>(g.fmt), g.tlutName);
  }
  const bool glyph = !s_glyphBufs.empty() && glyph_texture_locked(e.snap.image3) && glyph_palette_ok(e.snap.tlutName);
  lk.unlock();
  text_edges_load(id, glyph);
  GXLoadTexObj(&copy, id);
}

SWV_GAME(void, GXInvalidateTexAll, (void)) {
  gx_pre("GXInvalidateTexAll");
  tex_invalidate_all();
  GXInvalidateTexAll();
}

// ---- TLUTs
SWV_GAME(void, GXInitTlutObj, (void* obj, const void* data, GXTlutFmt fmt, u16 n)) {
  GameTlutObj g{};
  g.tlut = (static_cast<u32>(fmt) & 3) << 10;
  g.loadTlut0 = static_cast<u32>(reinterpret_cast<uintptr_t>(data));
  g.numEntries = n;
  std::memcpy(obj, &g, sizeof(g));
  std::lock_guard lk(s_mutex);
  tlut_entry(obj);
}

SWV_GAME(void, GXLoadTlut, (const void* obj, u32 idx)) {
  gx_pre("GXLoadTlut");
  std::unique_lock lk(s_mutex);
  TlutEntry& e = tlut_entry(obj);
  if (e.epoch != s_epoch) {
    GXInitTlutObjData(&e.obj, reinterpret_cast<const void*>(static_cast<uintptr_t>(e.snap.loadTlut0)));
    e.epoch = s_epoch;
  }
  GXTlutObj copy = e.obj;
  if (idx < 16) {
    s_tlutSlot[idx] = {reinterpret_cast<const u8*>(static_cast<uintptr_t>(e.snap.loadTlut0)), e.snap.numEntries,
                       static_cast<u8>(bits(e.snap.tlut, 10, 2))};
  }
  clamp_note_tlut(idx, reinterpret_cast<const void*>(static_cast<uintptr_t>(e.snap.loadTlut0)),
                  static_cast<u8>(bits(e.snap.tlut, 10, 2)), e.snap.numEntries);
  if (dump_prims_now()) [[unlikely]] {
    const u8* d = reinterpret_cast<const u8*>(static_cast<uintptr_t>(e.snap.loadTlut0));
    std::fprintf(stderr, "[gx] GXLoadTlut %p -> %u: data %p fmt %u n %u first %02x%02x %02x%02x\n", obj, idx, d,
                 bits(e.snap.tlut, 10, 2), e.snap.numEntries, d ? d[0] : 0, d ? d[1] : 0, d ? d[2] : 0, d ? d[3] : 0);
    if (const char* dir = dump_tex_dir(); dir && d) {
      char path[512];
      std::snprintf(path, sizeof path, "%s/tlut_%08x_f%u_n%u_slot%u.bin", dir, e.snap.loadTlut0, bits(e.snap.tlut, 10, 2),
                    e.snap.numEntries, idx);
      if (FILE* f = swv::upath::fopen(path, "wb")) {
        std::fwrite(d, 2, e.snap.numEntries, f);
        std::fclose(f);
      }
    }
    if (d && bits(e.snap.tlut, 10, 2) != 0) {  // 16-bit colour TLUTs: more entries, to judge their byte order
      std::fprintf(stderr, "[gx]   tlut entries:");
      for (u32 i = 0; i < 24 && i < e.snap.numEntries; ++i) {
        std::fprintf(stderr, " %02x%02x", d[2 * i], d[2 * i + 1]);
      }
      std::fprintf(stderr, "\n");
    }
    if (d && e.snap.numEntries <= 16) {  // small palettes in full (big-endian u16 entries)
      char buf[16 * 5 + 1], *p = buf;
      for (unsigned i = 0; i < e.snap.numEntries; ++i) {
        p += std::snprintf(p, 6, " %02x%02x", d[2 * i], d[2 * i + 1]);
      }
      std::fprintf(stderr, "[gx]   tlut entries:%s\n", buf);
    }
  }
  lk.unlock();
  GXLoadTlut(&copy, idx);
}
