// Vertex stream bridge: GXBegin with automatic GXEnd, the game's direct write-gather FIFO stores,
// the Wii 3-argument GXSetArray, and display lists.
//
// The Wii GX has no "end" command: GXBegin writes the draw opcode and vertex count, the CPU then pushes
// exactly count * vertexSize bytes through the write-gather pipe at 0xCC008000, and GXEnd is an empty
// inline. aurora needs GXEnd to close the draw, and its GXSetArray needs the array size up front (it copies
// the array into a GPU storage buffer). So the bridge
//   * shadows the VCD/VAT state and computes the vertex size at GXBegin,
//   * collects the primitive's vertex bytes (in GX big-endian order, as the hardware FIFO would see them),
//   * when the last byte arrives: computes the highest index of every indexed attribute, emits the
//     deferred GXSetArray calls with a size that covers it, then replays GXBegin + bytes + GXEnd to aurora.
// Inside a display list the arrays are bound later (at GXCallDisplayList), so the per-attribute maximum
// index is kept in a 32-byte trailer appended to the list; GXCallDisplayList strips it and sizes the arrays.
#include "bridge.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#ifdef __linux__
#include <execinfo.h>
#endif

namespace swv::gfx {
namespace {

constexpr int kNumAttr = 21;            // GX_VA_PNMTXIDX .. GX_VA_TEX7
constexpr int kFirstArray = GX_VA_POS;  // 9
constexpr int kNumArrays = 12;          // POS, NRM, CLR0, CLR1, TEX0..7

struct AttrFmt {
  u8 cnt, type, frac;
};

u8 s_vcd[kNumAttr];
bool s_nbtDesc;
AttrFmt s_vat[8][kNumAttr];

struct IndexedAttr {
  u8 arr;   // array slot (attr - GX_VA_POS)
  u8 size;  // 1 (INDEX8) or 2 (INDEX16)
  u16 off;  // byte offset inside the vertex
};

struct Prim {
  u8 opcode;  // primitive | vtxfmt
  u8 prim, fmt;
  u16 nverts;
  u32 vsize, total, pos;
  int nidx;
  IndexedAttr idx[16];
  std::vector<u8> buf;
} s_prim;

struct Array {
  const void* ptr = nullptr;
  u8 stride = 0;
  bool set = false;
  // what aurora currently has
  bool emitted = false;
  const void* emPtr = nullptr;
  u32 emSize = 0;
  u8 emStride = 0;
} s_arr[kNumArrays];

// display list recording
bool s_inDL = false;
u8* s_dlBase = nullptr;
u16 s_dlMax[kNumArrays];
constexpr u32 kTrailerMagic = 0x53575644;  // 'SWVD'
constexpr u32 kTrailerSize = 32;
struct DLTrailer {
  u32 magic;
  u32 dlSize;
  u16 maxIdx[kNumArrays];  // 0xFFFF: attribute not indexed in this list
};
static_assert(sizeof(DLTrailer) == kTrailerSize);

u32 comp_size(u8 type) {
  switch (type) {
  case GX_U8:
  case GX_S8:
    return 1;
  case GX_U16:
  case GX_S16:
    return 2;
  default:
    return 4;
  }
}

u32 clr_size(u8 type) {
  switch (type) {
  case GX_RGB565:
  case GX_RGBA4:
    return 2;
  case GX_RGB8:
  case GX_RGBA6:
    return 3;
  default:
    return 4;  // RGBX8, RGBA8
  }
}

// Vertex size in bytes for format `fmt` under the current VCD; fills the indexed-attribute table.
u32 vertex_layout(u8 fmt, IndexedAttr* idx, int* nidx) {
  u32 off = 0;
  *nidx = 0;
  for (int a = 0; a < kNumAttr; ++a) {
    const u8 t = s_vcd[a];
    if (t == GX_NONE) {
      continue;
    }
    if (a < GX_VA_POS) {  // matrix indices: always one direct byte
      off += 1;
      continue;
    }
    const AttrFmt& f = s_vat[fmt][a];
    u32 ncomp = 1;  // number of index values (NBT3 has three)
    u32 direct = 0;
    if (a == GX_VA_POS) {
      direct = (f.cnt == GX_POS_XY ? 2 : 3) * comp_size(f.type);
    } else if (a == GX_VA_NRM) {
      const bool nbt = s_nbtDesc || f.cnt != GX_NRM_XYZ;
      direct = (nbt ? 9 : 3) * comp_size(f.type);
      if (f.cnt == GX_NRM_NBT3) {
        ncomp = 3;
      }
    } else if (a == GX_VA_CLR0 || a == GX_VA_CLR1) {
      direct = clr_size(f.type);
    } else {  // TEX0..7
      direct = (f.cnt == GX_TEX_S ? 1 : 2) * comp_size(f.type);
    }
    if (t == GX_DIRECT) {
      off += direct;
    } else {
      const u8 isz = t == GX_INDEX8 ? 1 : 2;
      for (u32 c = 0; c < ncomp; ++c) {
        if (*nidx < 16) {
          idx[(*nidx)++] = {static_cast<u8>(a - kFirstArray), isz, static_cast<u16>(off)};
        }
        off += isz;
      }
    }
  }
  return off;
}

void scan_max_indices(u16* maxIdx /* kNumArrays, 0xFFFF = unused */) {
  for (int i = 0; i < kNumArrays; ++i) {
    maxIdx[i] = 0xFFFF;
  }
  for (int k = 0; k < s_prim.nidx; ++k) {
    const IndexedAttr& ia = s_prim.idx[k];
    u32 m = maxIdx[ia.arr] == 0xFFFF ? 0 : maxIdx[ia.arr];
    const u8* p = s_prim.buf.data() + ia.off;
    for (u32 v = 0; v < s_prim.nverts; ++v, p += s_prim.vsize) {
      const u32 i = ia.size == 1 ? p[0] : (u32(p[0]) << 8 | p[1]);
      m = std::max(m, i);
    }
    maxIdx[ia.arr] = static_cast<u16>(m);
  }
}

// Size to give aurora for an array whose extent is unknown: up to 64K entries, clipped to the end of the
// emulated MEM1/MEM2 region the array lives in (so aurora's copy never runs off mapped memory).
u32 fallback_size(const void* ptr, u32 stride) {
  const uintptr_t p = reinterpret_cast<uintptr_t>(ptr);
  u64 want = u64(stride ? stride : 4) * 0x10000;
  uintptr_t end = 0;
  if (p >= 0x80000000u && p < 0x81800000u) {
    end = 0x81800000u;
  } else if (p >= 0x90000000u && p < 0x94000000u) {
    end = 0x94000000u;
  }
  if (end != 0) {
    want = std::min<u64>(want, end - p);
  }
  return static_cast<u32>(want);
}

void emit_array(int slot, u32 needed) {
  Array& a = s_arr[slot];
  if (!a.set || a.ptr == nullptr) {
    SWV_LOG_LIMITED(8, "GX: indexed attribute %d drawn without GXSetArray", slot + kFirstArray);
    return;
  }
  const bool same = a.emitted && a.emPtr == a.ptr && a.emStride == a.stride;
  if (same && a.emSize >= needed) {
    return;
  }
  const u32 size = same ? std::max(a.emSize, needed) : needed;
  GXSetArray(static_cast<GXAttr>(slot + kFirstArray), a.ptr, size, a.stride, /*le*/ true);
  a.emitted = true;
  a.emPtr = a.ptr;
  a.emSize = size;
  a.emStride = a.stride;
}

void emit_arrays_for(const u16* maxIdx) {
  for (int i = 0; i < kNumArrays; ++i) {
    if (maxIdx[i] != 0xFFFF) {
      emit_array(i, (u32(maxIdx[i]) + 1) * s_arr[i].stride);
    }
  }
}

void replay_bytes(const u8* p, u32 n) {
  for (; n >= 4; n -= 4, p += 4) {
    GXCmd1u32(u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]);
  }
  for (; n; --n) {
    GXCmd1u8(*p++);
  }
}

} // namespace

// SWV_DUMP_PRIMS=N: log every immediate-mode primitive of presented frame N (type, vertex count and size, and
// the first vertex's leading position floats and following bytes), for draw-order / geometry debugging; the
// GX entry points log their calls in that frame too (gx_trace_call).
// DEV: swv_gfx_dump_request(n) dumps the next n presented frames like SWV_DUMP_PRIMS (used by --autobattle's
// SWV_DUMP_STATE trigger); swv_gfx_dump_active() tells game-side temp traces and main's screenshot code.
static unsigned s_dumpReqFrom = ~0u, s_dumpReqTo = 0;
extern "C" void swv_gfx_dump_request(unsigned n) {
  s_dumpReqFrom = g_stats.frames;
  s_dumpReqTo = g_stats.frames + n - 1;
}
extern "C" int swv_gfx_dump_active(void) { return dump_prims_now() ? 1 : 0; }
extern "C" int swv_gfx_dump_was_frame(unsigned presented) {
  return presented - 1 >= s_dumpReqFrom && presented - 1 <= s_dumpReqTo;
}
bool dump_prims_now() {
  if (g_stats.frames >= s_dumpReqFrom && g_stats.frames <= s_dumpReqTo) [[unlikely]] {
    return true;
  }
  static long last = -1;  // SWV_DUMP_PRIMS=N or N-M (inclusive range of presented frames)
  static const long frame = [] {
    const char* v = std::getenv("SWV_DUMP_PRIMS");
    const char* dash = v ? std::strchr(v, '-') : nullptr;
    last = dash ? std::atol(dash + 1) : (v ? std::atol(v) : -1L);
    return v ? std::atol(v) : -1L;
  }();
  return frame >= 0 && g_stats.frames >= static_cast<unsigned>(frame) && g_stats.frames <= static_cast<unsigned>(last);
}

namespace {
void dump_prim(u8 prim, u8 fmt, u16 nverts, u32 vsize, const u8* b) {
  auto f32be = [](const u8* p) {
    const u32 u = u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3];
    f32 f;
    std::memcpy(&f, &u, 4);
    return f;
  };
  std::fprintf(stderr, "[prim]%s type %#x fmt %u n %u vsize %u", s_inDL ? " (DL)" : "", prim, fmt, nverts, vsize);
  for (u32 v = 0; v < nverts && v < 4; ++v) {
    const u8* q = b + v * vsize;
    if (vsize >= 12) {
      std::fprintf(stderr, " | %.1f %.1f %.3f", f32be(q), f32be(q + 4), f32be(q + 8));
    }
    for (u32 i = 12; i < vsize && i < 24; ++i) {
      std::fprintf(stderr, "%s%02x", i == 12 ? " :" : "", q[i]);
    }
  }
  std::fprintf(stderr, "\n");
  // SWV_DUMP_VERTS=1: every vertex of the primitive, for tools that need whole batches (tile-seam survey):
  // where the position and the first texture coordinate sit in a vertex (offset, GX component type, component
  // count, fraction bits; "i" + index size for an indexed attribute, "-" for none), then the raw bytes.
  static const bool verts = std::getenv("SWV_DUMP_VERTS") != nullptr;
  if (verts && !s_inDL && nverts <= 2048) {
    char desc[2][48] = {"-", "-"};
    u32 off = 0;
    for (int a = 0; a < kNumAttr; ++a) {
      const u8 t = s_vcd[a];
      if (t == GX_NONE) {
        continue;
      }
      const AttrFmt& f = s_vat[fmt][a];
      u32 size = 1, ncomp = 0;
      if (a == GX_VA_POS) {
        ncomp = f.cnt == GX_POS_XY ? 2 : 3;
        size = ncomp * comp_size(f.type);
      } else if (a == GX_VA_NRM) {
        size = ((s_nbtDesc || f.cnt != GX_NRM_XYZ) ? 9 : 3) * comp_size(f.type);
      } else if (a == GX_VA_CLR0 || a == GX_VA_CLR1) {
        size = clr_size(f.type);
      } else if (a >= GX_VA_TEX0) {
        ncomp = f.cnt == GX_TEX_S ? 1 : 2;
        size = ncomp * comp_size(f.type);
      }
      if (a >= GX_VA_POS && t != GX_DIRECT) {
        size = (t == GX_INDEX8 ? 1 : 2) * (a == GX_VA_NRM && f.cnt == GX_NRM_NBT3 ? 3 : 1);
      }
      if (a == GX_VA_POS || a == GX_VA_TEX0) {
        std::snprintf(desc[a == GX_VA_POS ? 0 : 1], sizeof desc[0], t == GX_DIRECT ? "%u:%u:%u:%u" : "i%u:%u", off,
                      t == GX_DIRECT ? unsigned(f.type) : size, ncomp, unsigned(f.frac));
      }
      off += size;
    }
#ifdef __linux__
    {  // who draws: return addresses (addr2line -f -e sakurawars5 ADDR...), to name the draw path of a texture
      void* bt[14];
      const int nbt = backtrace(bt, 14);
      std::fprintf(stderr, "[primbt]");
      for (int i = 2; i < nbt; ++i) {
        std::fprintf(stderr, " %p", bt[i]);
      }
      std::fprintf(stderr, "\n");
    }
#endif
    std::fprintf(stderr, "[primv] pos %s tex %s |", desc[0], desc[1]);
    for (u32 i = 0; i < u32(nverts) * vsize; ++i) {
      std::fprintf(stderr, "%02x", b[i]);
    }
    std::fprintf(stderr, "\n");
  }
}

void finish_prim() {
  g_inPrim = false;
  u16 maxIdx[kNumArrays];
  scan_max_indices(maxIdx);
  if (s_inDL) {
    for (int i = 0; i < kNumArrays; ++i) {
      if (maxIdx[i] != 0xFFFF && (s_dlMax[i] == 0xFFFF || maxIdx[i] > s_dlMax[i])) {
        s_dlMax[i] = maxIdx[i];
      }
    }
  } else {
    emit_arrays_for(maxIdx);
  }
  // Above 640x480: upright sprites cut out of an atlas are drawn so that the filter stays inside the sprite
  // (sprite_clamp.cpp). Only plain vertices: a direct f32 position, an optional direct RGBA8 colour, a direct f32
  // texture coordinate.
  static std::vector<u8> s_clamped;
  u32 clampedVerts = 0;
  bool replaced = false;
  if (!s_inDL && s_prim.nidx == 0 && s_prim.nverts >= 4) {
    int posOff = -1, clrOff = -1, texOff = -1;
    bool plain = true, posXY = false;
    u32 off = 0;
    for (int a = 0; a < kNumAttr && plain; ++a) {
      if (s_vcd[a] == GX_NONE) {
        continue;
      }
      const AttrFmt& f = s_vat[s_prim.fmt][a];
      if (s_vcd[a] != GX_DIRECT) {
        plain = false;
      } else if (a == GX_VA_POS && f.type == GX_F32) {
        posOff = static_cast<int>(off);
        posXY = f.cnt == GX_POS_XY;
        off += posXY ? 8 : 12;
      } else if (a == GX_VA_CLR0 && f.type == GX_RGBA8) {
        clrOff = static_cast<int>(off);
        off += 4;
      } else if (a == GX_VA_TEX0 && f.type == GX_F32 && f.cnt != GX_TEX_S) {
        texOff = static_cast<int>(off);
        off += 8;
      } else {
        plain = false;
      }
    }
    if (plain && posOff >= 0 && texOff >= 0 && off == s_prim.vsize) {
      replaced = clamp_sprite_prim(s_prim.prim, s_prim.nverts, s_prim.vsize, posOff, posXY, clrOff, texOff,
                                   s_prim.buf.data(), s_clamped, &clampedVerts);
    }
  }
  static const bool s_audit = trace_gx();
  if (s_audit) [[unlikely]] {
    clamp_audit_prim(s_prim.prim, s_prim.nverts, s_inDL, s_prim.nidx != 0);
  }
  if (dump_prims_now()) [[unlikely]] {  // what is drawn
    if (replaced) {
      dump_prim(GX_QUADS, s_prim.fmt, static_cast<u16>(clampedVerts), s_prim.vsize, s_clamped.data());
    } else {
      dump_prim(s_prim.prim, s_prim.fmt, s_prim.nverts, s_prim.vsize, s_prim.buf.data());
    }
  }
  if (replaced) {
    GXBegin(GX_QUADS, static_cast<GXVtxFmt>(s_prim.fmt), static_cast<u16>(clampedVerts));
    replay_bytes(s_clamped.data(), clampedVerts * s_prim.vsize);
  } else {
    GXBegin(static_cast<GXPrimitive>(s_prim.prim), static_cast<GXVtxFmt>(s_prim.fmt), s_prim.nverts);
    replay_bytes(s_prim.buf.data(), s_prim.total);
  }
  GXEnd();
  ++g_stats.prims;
  ++g_trace.primsByFmt[s_prim.fmt & 7];
  ++g_trace.primsByType[(s_prim.prim >> 3) & 7];
}

inline void put_bytes(const u8* b, u32 n) {
  if (!g_inPrim) [[unlikely]] {
    g_stats.fifoDropped += n;
    SWV_LOG_LIMITED(16, "GX: %u FIFO byte(s) written outside GXBegin (dropped)", n);
    return;
  }
  const u32 room = s_prim.total - s_prim.pos;
  if (n > room) [[unlikely]] {
    SWV_LOG_LIMITED(16, "GX: FIFO write of %u bytes crosses the end of a primitive (%u left)", n, room);
    n = room;
  }
  std::memcpy(s_prim.buf.data() + s_prim.pos, b, n);
  s_prim.pos += n;
  if (s_prim.pos == s_prim.total) {
    finish_prim();
  }
}

} // namespace

bool vtx_in_display_list() { return s_inDL; }

void vtx_init() {
  std::memset(s_vcd, 0, sizeof(s_vcd));
  s_nbtDesc = false;
  for (auto& fmt : s_vat) {
    for (int a = 0; a < kNumAttr; ++a) {
      fmt[a] = {1, GX_F32, 0};  // POS_XYZ / NRM_XYZ(0 below) / CLR_RGBA / TEX_ST
    }
    fmt[GX_VA_NRM] = {GX_NRM_XYZ, GX_F32, 0};
    fmt[GX_VA_CLR0] = {GX_CLR_RGBA, GX_RGBA8, 0};
    fmt[GX_VA_CLR1] = {GX_CLR_RGBA, GX_RGBA8, 0};
  }
  for (auto& a : s_arr) {
    a = {};
  }
  g_inPrim = false;
  s_inDL = false;
}

void vtx_close_pending(const char* who) {
  SWV_LOG_LIMITED(16, "GX: %s called with %u of %u vertex bytes of a primitive missing; padding with zeros",
                  who, s_prim.total - s_prim.pos, s_prim.total);
  ++g_stats.primsForced;
  std::memset(s_prim.buf.data() + s_prim.pos, 0, s_prim.total - s_prim.pos);
  s_prim.pos = s_prim.total;
  finish_prim();
}

void vtx_frame_begun() {
  for (auto& a : s_arr) {
    a.emitted = false;
  }
}

} // namespace swv::gfx

using namespace swv::gfx;

// ---- write-gather pipe (the game's `*(volatile T *)0xCC008000 = v` stores, see include/revolution/gx_wgpipe.h)
extern "C" void swv_wgp_u8(u8 v) { put_bytes(&v, 1); }
extern "C" void swv_wgp_u16(u16 v) {
  const u8 b[2] = {u8(v >> 8), u8(v)};
  put_bytes(b, 2);
}
extern "C" void swv_wgp_u32(u32 v) {
  const u8 b[4] = {u8(v >> 24), u8(v >> 16), u8(v >> 8), u8(v)};
  put_bytes(b, 4);
}
extern "C" void swv_wgp_f32(f32 f) {
  u32 v;
  std::memcpy(&v, &f, 4);
  swv_wgp_u32(v);
}

// The SDK's own vertex functions (real functions under TARGET_PC in aurora, inlines on the Wii). The game
// itself only uses the raw pipe, but nw4r/HBM-style code may call these.
SWV_GAME(void, GXPosition3f32, (f32 x, f32 y, f32 z)) { swv_wgp_f32(x), swv_wgp_f32(y), swv_wgp_f32(z); }
SWV_GAME(void, GXPosition3s16, (s16 x, s16 y, s16 z)) { swv_wgp_u16(x), swv_wgp_u16(y), swv_wgp_u16(z); }
SWV_GAME(void, GXPosition2f32, (f32 x, f32 y)) { swv_wgp_f32(x), swv_wgp_f32(y); }
SWV_GAME(void, GXPosition2s16, (s16 x, s16 y)) { swv_wgp_u16(x), swv_wgp_u16(y); }
SWV_GAME(void, GXPosition1x16, (u16 i)) { swv_wgp_u16(i); }
SWV_GAME(void, GXPosition1x8, (u8 i)) { swv_wgp_u8(i); }
SWV_GAME(void, GXNormal3f32, (f32 x, f32 y, f32 z)) { swv_wgp_f32(x), swv_wgp_f32(y), swv_wgp_f32(z); }
SWV_GAME(void, GXNormal1x16, (u16 i)) { swv_wgp_u16(i); }
SWV_GAME(void, GXNormal1x8, (u8 i)) { swv_wgp_u8(i); }
SWV_GAME(void, GXColor4u8, (u8 r, u8 g, u8 b, u8 a)) { swv_wgp_u8(r), swv_wgp_u8(g), swv_wgp_u8(b), swv_wgp_u8(a); }
SWV_GAME(void, GXColor3u8, (u8 r, u8 g, u8 b)) { swv_wgp_u8(r), swv_wgp_u8(g), swv_wgp_u8(b); }
SWV_GAME(void, GXColor1u32, (u32 c)) { swv_wgp_u32(c); }
SWV_GAME(void, GXColor1x16, (u16 i)) { swv_wgp_u16(i); }
SWV_GAME(void, GXColor1x8, (u8 i)) { swv_wgp_u8(i); }
SWV_GAME(void, GXTexCoord2f32, (f32 s, f32 t)) { swv_wgp_f32(s), swv_wgp_f32(t); }
SWV_GAME(void, GXTexCoord2s16, (s16 s, s16 t)) { swv_wgp_u16(s), swv_wgp_u16(t); }
SWV_GAME(void, GXTexCoord2u16, (u16 s, u16 t)) { swv_wgp_u16(s), swv_wgp_u16(t); }
SWV_GAME(void, GXTexCoord1x16, (u16 i)) { swv_wgp_u16(i); }
SWV_GAME(void, GXTexCoord1x8, (u8 i)) { swv_wgp_u8(i); }
SWV_GAME(void, GXEnd, (void)) {
  // An explicit GXEnd (aurora-style code) before the data is complete is an error; after it, a no-op.
  if (g_inPrim) {
    vtx_close_pending("GXEnd");
  }
}

// ---- vertex descriptors (shadowed for the vertex size)
SWV_GAME(void, GXClearVtxDesc, (void)) {
  gx_pre("GXClearVtxDesc");
  std::memset(s_vcd, 0, sizeof(s_vcd));
  s_nbtDesc = false;
  GXClearVtxDesc();
}

SWV_GAME(void, GXSetVtxDesc, (GXAttr attr, GXAttrType type)) {
  gx_pre("GXSetVtxDesc");
  if (attr == GX_VA_NBT) {
    s_vcd[GX_VA_NRM] = static_cast<u8>(type);
    s_nbtDesc = type != GX_NONE;
  } else if (attr < kNumAttr) {
    s_vcd[attr] = static_cast<u8>(type);
    if (attr == GX_VA_NRM) {
      s_nbtDesc = false;
    }
  }
  GXSetVtxDesc(attr, type);
}

SWV_GAME(void, GXSetVtxDescv, (GXVtxDescList * list)) {
  for (; list && list->attr != GX_VA_NULL; ++list) {
    swvg_GXSetVtxDesc(list->attr, list->type);
  }
}

SWV_GAME(void, GXSetVtxAttrFmt, (GXVtxFmt fmt, GXAttr attr, GXCompCnt cnt, GXCompType type, u8 frac)) {
  gx_pre("GXSetVtxAttrFmt");
  const int a = attr == GX_VA_NBT ? GX_VA_NRM : attr;
  if (fmt < 8 && a < kNumAttr) {
    s_vat[fmt][a] = {static_cast<u8>(cnt), static_cast<u8>(type), frac};
  }
  GXSetVtxAttrFmt(fmt, attr, cnt, type, frac);
}

SWV_GAME(void, GXSetVtxAttrFmtv, (GXVtxFmt fmt, const GXVtxAttrFmtList* list)) {
  for (; list && list->attr != GX_VA_NULL; ++list) {
    swvg_GXSetVtxAttrFmt(fmt, list->attr, list->cnt, list->type, list->frac);
  }
}

// ---- GXBegin: start collecting a primitive (aurora's GXBegin/GXEnd are issued when it is complete)
SWV_GAME(void, GXBegin, (GXPrimitive prim, GXVtxFmt fmt, u16 nverts)) {
  gx_pre("GXBegin");
  if (nverts == 0) {
    return;  // the hardware draws nothing; aurora skips empty draws too
  }
  const u8 f = static_cast<u8>(fmt) & 7;
  const u32 vsize = vertex_layout(f, s_prim.idx, &s_prim.nidx);
  if (vsize == 0) {
    SWV_LOG_LIMITED(8, "GX: GXBegin(%#x, %u, %u) with no vertex attributes enabled", prim, fmt, nverts);
    return;
  }
  s_prim.prim = static_cast<u8>(prim);
  s_prim.fmt = f;
  s_prim.nverts = nverts;
  s_prim.vsize = vsize;
  s_prim.total = vsize * nverts;
  s_prim.pos = 0;
  if (s_prim.buf.size() < s_prim.total) {
    s_prim.buf.resize(std::max<size_t>(s_prim.total, s_prim.buf.size() * 2));
  }
  g_inPrim = true;
}

// ---- arrays: Wii signature (attr, data, stride); sized lazily from the indices actually drawn
SWV_GAME(void, GXSetArray, (GXAttr attr, const void* data, u8 stride)) {
  gx_pre("GXSetArray");
  const int a = attr == GX_VA_NBT ? GX_VA_NRM : attr;
  if (a >= kFirstArray && a < kFirstArray + kNumArrays && !s_inDL) {
    Array& arr = s_arr[a - kFirstArray];
    arr.ptr = data;
    arr.stride = stride;
    arr.set = true;
    return;
  }
  // matrix/light arrays (indexed XF loads) or arrays set inside a display list: emit now
  GXSetArray(attr, data, fallback_size(data, stride), stride, true);
}

SWV_GAME(void, GXInvalidateVtxCache, (void)) {
  gx_pre("GXInvalidateVtxCache");
  GXInvalidateVtxCache();
}

// ---- display lists
SWV_GAME(void, GXBeginDisplayList, (void* list, u32 size)) {
  gx_pre("GXBeginDisplayList");
  s_inDL = true;
  s_dlBase = static_cast<u8*>(list);
  for (auto& m : s_dlMax) {
    m = 0xFFFF;
  }
  // keep room for the trailer
  GXBeginDisplayList(list, size > kTrailerSize ? size - kTrailerSize : 0);
}

SWV_GAME(u32, GXEndDisplayList, (void)) {
  gx_pre("GXEndDisplayList");
  const u32 n = GXEndDisplayList();
  s_inDL = false;
  DLTrailer t{kTrailerMagic, n, {}};
  std::memcpy(t.maxIdx, s_dlMax, sizeof(t.maxIdx));
  std::memcpy(s_dlBase + n, &t, sizeof(t));
  return n + kTrailerSize;
}

SWV_GAME(void, GXCallDisplayList, (const void* list, u32 nbytes)) {
  gx_pre("GXCallDisplayList");
  u32 n = nbytes;
  DLTrailer t;
  if (nbytes >= kTrailerSize) {
    std::memcpy(&t, static_cast<const u8*>(list) + nbytes - kTrailerSize, sizeof(t));
  }
  if (nbytes >= kTrailerSize && t.magic == kTrailerMagic && t.dlSize == nbytes - kTrailerSize) {
    n = t.dlSize;
    emit_arrays_for(t.maxIdx);
  } else {
    // not built by this bridge: size the set arrays conservatively
    SWV_LOG_LIMITED(4, "GX: GXCallDisplayList(%p, %u) without bridge trailer", list, nbytes);
    for (int i = 0; i < kNumArrays; ++i) {
      if (s_arr[i].set) {
        emit_array(i, fallback_size(s_arr[i].ptr, s_arr[i].stride));
      }
    }
  }
  ++g_trace.dlCalls;
  if (dump_prims_now()) [[unlikely]] {
    std::fprintf(stderr, "[gx] GXCallDisplayList %p %u\n", list, n);
  }
  GXCallDisplayList(list, n);
}
