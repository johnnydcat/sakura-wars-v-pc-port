// Sprites cut out of texture atlases, above 640x480 (docs/gfx_bridge.md, "Textures: sprite edges";
// docs/deviations/README.md entry 3).
//
// Most of the game's 2D parts (windows, gauges, buttons, portrait frames, font glyphs) are upright rectangles
// whose texture coordinates end on a texel border somewhere inside a texture that holds many of them. At
// 640x480 a pixel centre of such a rectangle is a texel centre and the linear filter has nothing to blend. When
// the picture is rendered larger, the pixels of the outer half texel blend with the texel beyond the
// rectangle's edge: whatever lies next to the sprite in the atlas (a line of another sprite along the edge), or
// the opposite edge of a repeating texture.
//
// Mostly that is harmless or right: the texel beyond is transparent, or it is the same drawing going on (the
// next rectangle on screen continues the texture from the same coordinate, as the slices of a window frame do, or
// the atlas was packed with a row of each piece's surroundings, as the portraits are). So an edge is only
// touched if it is magnified, sits on a whole texel, is not continued by a rectangle drawn so far in this frame
// or anywhere in the previous one, and the texels beyond it are another picture: the mean step from the edge row
// to the row beyond is large, and large against the step to the next row inside (foreign_beyond).
//
// The fix is geometry only: such a rectangle is drawn as up to 3x3 pieces. The middle piece keeps the mapping
// of the original; the pieces of the outer half texel get the texture coordinate of the edge texel's centre, so
// the filter never leaves the sprite there (the same result as a clamped texture of the sprite alone, and what
// 640x480 shows).
//
// Nothing is changed at 640x480, for stitched picture tiles (stitch.cpp gives them their real neighbours), for
// primitives that are not upright, evenly mapped rectangles, or with SWV_TILE_STITCH=0 / SWV_SPRITE_CLAMP=0.
#include "bridge.hpp"
#include "swv/gfx.h"

#include <algorithm>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" float swv_gfx_content_scale(void);  // vi.cpp: render width / 640

namespace swv::gfx {
namespace {

struct TlutInfo {
  const u8* data = nullptr;
  u8 fmt = 0;
  u16 n = 0;
};
struct TexInfo {
  const void* data = nullptr;
  u16 w = 0, h = 0;
  u8 wrapS = 0, wrapT = 0;
  bool magLinear = false;
  u8 fmt = 0xFF;
  TlutInfo tlut;
};
TexInfo s_tex[8];
TlutInfo s_tlut[32];

inline u32 be16(const u8* p) { return u32(p[0]) << 8 | p[1]; }
void rgb5a3(u32 v, f32* c) {
  if (v & 0x8000) {
    c[0] = ((v >> 10) & 31) * (255.0f / 31.0f);
    c[1] = ((v >> 5) & 31) * (255.0f / 31.0f);
    c[2] = (v & 31) * (255.0f / 31.0f);
    c[3] = 255.0f;
  } else {
    c[0] = ((v >> 8) & 15) * 17.0f;
    c[1] = ((v >> 4) & 15) * 17.0f;
    c[2] = (v & 15) * 17.0f;
    c[3] = ((v >> 12) & 7) * (255.0f / 7.0f);
  }
}
void rgb565(u32 v, f32* c) {
  c[0] = ((v >> 11) & 31) * (255.0f / 31.0f);
  c[1] = ((v >> 5) & 63) * (255.0f / 63.0f);
  c[2] = (v & 31) * (255.0f / 31.0f);
  c[3] = 255.0f;
}
bool tlut_colour(const TlutInfo& t, u32 idx, f32* c) {
  if (!t.data || idx >= t.n) {
    return false;
  }
  const u32 v = be16(t.data + 2 * idx);
  if (t.fmt == GX_TL_IA8) {
    c[0] = c[1] = c[2] = static_cast<f32>(v & 0xFF);
    c[3] = static_cast<f32>(v >> 8);
  } else if (t.fmt == GX_TL_RGB565) {
    rgb565(v, c);
  } else {
    rgb5a3(v, c);
  }
  return true;
}
// Texel (x, y) of a texture as the game's draw sees it, colour times alpha and alpha (0..255). `second`: the same
// image bound a second time with another palette (the game's 32-bit palettes are two IA8 tables: the second
// one's alpha is the picture's). false: a format this file does not read.
bool fetch_texel(const TexInfo& t, const TlutInfo* second, u32 x, u32 y, f32* out) {
  const u8* d = static_cast<const u8*>(t.data);
  f32 c[4];
  u32 idx = 0;
  bool indexed = false;
  switch (t.fmt) {
  case GX_TF_I4:
  case GX_TF_C4: {
    const u8 b = d[(((x >> 3) + (y >> 3) * ((t.w + 7u) >> 3)) << 5) + ((y & 7) << 2) + ((x & 7) >> 1)];
    idx = (x & 1) ? (b & 15) : (b >> 4);
    indexed = t.fmt == GX_TF_C4;
    c[0] = c[1] = c[2] = c[3] = idx * 17.0f;
    break;
  }
  case GX_TF_I8:
  case GX_TF_C8:
  case GX_TF_IA4: {
    const u8 b = d[(((x >> 3) + (y >> 2) * ((t.w + 7u) >> 3)) << 5) + ((y & 3) << 3) + (x & 7)];
    idx = b;
    indexed = t.fmt == GX_TF_C8;
    if (t.fmt == GX_TF_IA4) {
      c[0] = c[1] = c[2] = (b & 15) * 17.0f;
      c[3] = (b >> 4) * 17.0f;
    } else {
      c[0] = c[1] = c[2] = c[3] = static_cast<f32>(b);
    }
    break;
  }
  case GX_TF_IA8:
  case GX_TF_RGB565:
  case GX_TF_RGB5A3: {
    const u32 v = be16(d + ((((x >> 2) + (y >> 2) * ((t.w + 3u) >> 2)) << 5) + ((y & 3) << 3) + ((x & 3) << 1)));
    if (t.fmt == GX_TF_IA8) {
      c[0] = c[1] = c[2] = static_cast<f32>(v & 0xFF);
      c[3] = static_cast<f32>(v >> 8);
    } else if (t.fmt == GX_TF_RGB565) {
      rgb565(v, c);
    } else {
      rgb5a3(v, c);
    }
    break;
  }
  case GX_TF_RGBA8: {
    const u8* b = d + (((x >> 2) + (y >> 2) * ((t.w + 3u) >> 2)) << 6) + (((x & 3) + ((y & 3) << 2)) << 1);
    c[3] = b[0];
    c[0] = b[1];
    c[1] = b[32];
    c[2] = b[33];
    break;
  }
  default:
    return false;
  }
  if (indexed) {
    if (!tlut_colour(t.tlut, idx, c)) {
      return false;
    }
    if (second) {  // two tables: four values, the last one alpha
      f32 c2[4];
      if (!tlut_colour(*second, idx, c2)) {
        return false;
      }
      c[1] = c[3];
      c[2] = c2[0];
      c[3] = c2[3];
    }
  }
  const f32 a = c[3] / 255.0f;
  out[0] = c[0] * a;
  out[1] = c[1] * a;
  out[2] = c[2] * a;
  out[3] = c[3];
  return true;
}
struct {
  f32 pos[10][3][4];
  bool posSet[10];
  u32 cur;
  f32 proj[4][4];
  int projType;  // -1 unknown
  f32 vp[4];     // left, top, width, height
  u8 texgenSrc[8];
  u8 texgenFunc[8];
  u32 texgenMtx[8];
  u8 numTexGens;
  u8 numStages;
  u8 stageCoord[16], stageMap[16];
} s_st;
bool s_init = false;
void init() {
  if (s_init) {
    return;
  }
  s_init = true;
  std::memset(&s_st, 0, sizeof s_st);
  s_st.projType = -1;
  s_st.vp[2] = 640.0f;
  s_st.vp[3] = 480.0f;
  for (auto& c : s_st.stageCoord) {
    c = 0xFF;
  }
  for (auto& m : s_st.stageMap) {
    m = 0xFF;
  }
  for (int i = 0; i < 8; ++i) {
    s_st.texgenMtx[i] = GX_IDENTITY;
    s_st.texgenSrc[i] = static_cast<u8>(GX_TG_TEX0 + i);
    s_st.texgenFunc[i] = GX_TG_MTX2x4;
  }
}

// A rectangle that was drawn: where on screen (logical 640x480 pixels) and which texels (texel units).
struct Rec {
  const void* tex;
  f32 x0, y0, x1, y1;      // screen, ordered
  f32 uL, uR, vT, vB;      // texel coordinate at the left / right / top / bottom screen edge
};
std::vector<Rec> s_now, s_prev;
// "another picture beyond the edge": mean step outwards (premultiplied 8-bit levels) above s_foreignMin and above
// s_foreignRatio times the step inwards plus s_foreignMin
f32 s_foreignMin = 10.0f, s_foreignRatio = 2.5f;
bool s_alternate = false;
unsigned s_frame = ~0u;
// SWV_TRACE=gx: what happened to the textured primitives offered, summed over 120 frames
enum { kNotQuads, kState, kNoTexture, kNotRect, kNoEdge, kClamped, kEdges, kPersp, kStitch3D, kCounters };
unsigned s_count[kCounters];

bool enabled() {
  static const bool off = [] {
    const char* v = std::getenv("SWV_SPRITE_CLAMP");
    if (const char* t = std::getenv("SWV_SPRITE_CLAMP_TEST")) {  // DEV: "MIN,RATIO[,alt]" of foreign_beyond
      std::sscanf(t, "%f,%f", &s_foreignMin, &s_foreignRatio);
      s_alternate = std::strstr(t, "alt") != nullptr;  // only every second frame, to compare two dumped frames
    }
    return v && v[0] == '0';
  }();
  if (s_alternate && !(g_stats.frames & 1)) {
    return false;
  }
  return !off && swv_gfx_stitch_enabled() != 0;
}

inline f32 rd_f32(const u8* p) {
  const u32 u = u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3];
  f32 f;
  std::memcpy(&f, &u, 4);
  return f;
}
inline void wr_f32(u8* p, f32 f) {
  u32 u;
  std::memcpy(&u, &f, 4);
  p[0] = static_cast<u8>(u >> 24);
  p[1] = static_cast<u8>(u >> 16);
  p[2] = static_cast<u8>(u >> 8);
  p[3] = static_cast<u8>(u);
}
inline bool near(f32 a, f32 b, f32 eps) { return std::fabs(a - b) < eps; }

// Is the edge of `r` on side `side` (0 left, 1 right, 2 top, 3 bottom) continued by a rectangle of `list`?
// Returns the length of the edge along which it is.
f32 continued(const std::vector<Rec>& list, const Rec& r, int side, f32 texSize, bool repeat) {
  const bool horiz = side >= 2;  // the edge runs along x
  const f32 pos = side == 0 ? r.x0 : side == 1 ? r.x1 : side == 2 ? r.y0 : r.y1;
  const f32 lo = horiz ? r.x0 : r.y0, hi = horiz ? r.x1 : r.y1;
  const f32 e = side == 0 ? r.uL : side == 1 ? r.uR : side == 2 ? r.vT : r.vB;
  // texels per pixel across and along the edge (signed)
  const f32 kx = (r.uR - r.uL) / (r.x1 - r.x0), ky = (r.vB - r.vT) / (r.y1 - r.y0);
  f32 cov = 0.0f;
  for (const Rec& q : list) {
    if (q.tex != r.tex) {
      continue;
    }
    const f32 qpos = side == 0 ? q.x1 : side == 1 ? q.x0 : side == 2 ? q.y1 : q.y0;  // its opposite side
    if (!near(qpos, pos, 0.02f)) {
      continue;
    }
    const f32 qlo = horiz ? q.x0 : q.y0, qhi = horiz ? q.x1 : q.y1;
    const f32 a = std::max(lo, qlo), b = std::min(hi, qhi);
    if (b - a < 0.01f) {
      continue;
    }
    const f32 qkx = (q.uR - q.uL) / (q.x1 - q.x0), qky = (q.vB - q.vT) / (q.y1 - q.y0);
    if (!near(qkx, kx, 1e-3f * std::fabs(kx)) || !near(qky, ky, 1e-3f * std::fabs(ky))) {
      continue;
    }
    const f32 qe = side == 0 ? q.uR : side == 1 ? q.uL : side == 2 ? q.vB : q.vT;
    f32 d = std::fabs(qe - e);
    if (repeat && texSize > 0.0f) {
      d = std::fmod(d, texSize);
      d = std::min(d, texSize - d);
    }
    if (d > 0.01f) {
      continue;
    }
    // along the edge: the same texel at the same place
    const f32 mine = horiz ? r.uL + (a - r.x0) * kx : r.vT + (a - r.y0) * ky;
    const f32 its = horiz ? q.uL + (a - q.x0) * qkx : q.vT + (a - q.y0) * qky;
    if (!near(mine, its, 0.01f)) {
      continue;
    }
    cov += b - a;
  }
  return cov;
}

// Are the texels beyond edge `side` of `r` another picture? Compares the sprite's edge row with the row beyond it
// and with the next row inside: where the atlas continues the sprite (packed pieces of one picture carry a row of
// their surroundings) the step outwards is like the step inwards, and blending with it is right; next to another
// sprite or to nothing it is much larger.
bool foreign_beyond(const TexInfo& t, const TlutInfo* second, const Rec& r, int side) {
  const bool horiz = side >= 2;
  const f32 e = side == 0 ? r.uL : side == 1 ? r.uR : side == 2 ? r.vT : r.vB;
  const f32 other = side == 0 ? r.uR : side == 1 ? r.uL : side == 2 ? r.vB : r.vT;
  const int size = horiz ? t.h : t.w, along = horiz ? t.w : t.h;
  const bool grows = other < e;
  const int edge = grows ? static_cast<int>(std::lround(e)) - 1 : static_cast<int>(std::lround(e));
  int beyond = grows ? edge + 1 : edge - 1;
  const int inner = std::fabs(other - e) >= 1.99f ? (grows ? edge - 1 : edge + 1) : edge;
  const u8 wrap = horiz ? t.wrapT : t.wrapS;
  if (beyond < 0 || beyond >= size) {
    if (wrap != GX_REPEAT) {
      return false;
    }
    beyond = (beyond % size + size) % size;
  }
  if (edge < 0 || edge >= size || inner < 0 || inner >= size) {
    return false;
  }
  const f32 a0 = horiz ? r.uL : r.vT, a1 = horiz ? r.uR : r.vB;
  const int lo = static_cast<int>(std::floor(std::min(a0, a1) + 0.01f)), hi = static_cast<int>(std::ceil(std::max(a0, a1) - 0.01f));
  const int n = hi - lo;
  if (n < 1) {
    return false;
  }
  const int step = n > 96 ? n / 96 + 1 : 1;
  f32 dOut = 0.0f, dIn = 0.0f;
  int cnt = 0;
  for (int k = lo; k < hi; k += step) {
    int p = k;
    if (p < 0 || p >= along) {
      if ((horiz ? t.wrapS : t.wrapT) == GX_REPEAT) {
        p = (p % along + along) % along;
      } else {
        p = p < 0 ? 0 : along - 1;
      }
    }
    f32 ce[4], co[4], ci[4];
    const u32 x = static_cast<u32>(horiz ? p : edge), y = static_cast<u32>(horiz ? edge : p);
    const u32 xo = static_cast<u32>(horiz ? p : beyond), yo = static_cast<u32>(horiz ? beyond : p);
    const u32 xi = static_cast<u32>(horiz ? p : inner), yi = static_cast<u32>(horiz ? inner : p);
    if (!fetch_texel(t, second, x, y, ce) || !fetch_texel(t, second, xo, yo, co) || !fetch_texel(t, second, xi, yi, ci)) {
      return false;
    }
    for (int c = 0; c < 4; ++c) {
      dOut += std::fabs(co[c] - ce[c]);
      dIn += std::fabs(ci[c] - ce[c]);
    }
    ++cnt;
  }
  dOut /= 4.0f * cnt;
  dIn /= 4.0f * cnt;
  return dOut > s_foreignMin && dOut > s_foreignRatio * dIn + s_foreignMin;
}

}  // namespace

void clamp_note_pos_mtx(const void* mtx, u32 id) {
  init();
  const u32 slot = id / 3;
  if (mtx && id % 3 == 0 && slot < 10) {
    std::memcpy(s_st.pos[slot], mtx, sizeof s_st.pos[slot]);
    s_st.posSet[slot] = true;
  }
}
void clamp_note_current_mtx(u32 id) {
  init();
  s_st.cur = id / 3;
}
void clamp_note_projection(const void* mtx, int type) {
  init();
  if (mtx) {
    std::memcpy(s_st.proj, mtx, sizeof s_st.proj);
    s_st.projType = type;
  }
}
void clamp_note_viewport(f32 l, f32 t, f32 w, f32 h) {
  init();
  s_st.vp[0] = l;
  s_st.vp[1] = t;
  s_st.vp[2] = w;
  s_st.vp[3] = h;
}
void clamp_note_texgen(u32 dst, u32 func, u32 src, u32 mtx) {
  init();
  if (dst < 8) {
    s_st.texgenFunc[dst] = static_cast<u8>(func);
    s_st.texgenSrc[dst] = static_cast<u8>(src);
    s_st.texgenMtx[dst] = mtx;
  }
}
void clamp_note_num_texgens(u8 n) {
  init();
  s_st.numTexGens = n;
}
void clamp_note_num_stages(u8 n) {
  init();
  s_st.numStages = n;
}
void clamp_note_tev_order(u32 stage, u32 coord, u32 map) {
  init();
  if (stage < 16) {
    s_st.stageCoord[stage] = static_cast<u8>(coord);
    s_st.stageMap[stage] = static_cast<u8>(map);
  }
}
void clamp_note_texture(u32 map, const void* data, u16 w, u16 h, u8 wrapS, u8 wrapT, bool magLinear, u8 fmt,
                        u32 tlutName) {
  init();
  if (map < 8) {
    s_tex[map] = {data, w, h, wrapS, wrapT, magLinear, fmt, tlutName < 32 ? s_tlut[tlutName] : TlutInfo{}};
  }
}
void clamp_note_tlut(u32 name, const void* data, u8 fmt, u16 n) {
  init();
  if (name < 32) {
    s_tlut[name] = {static_cast<const u8*>(data), fmt, n};
  }
}

// The primitive (`n` vertices of `vsize` bytes, big-endian, as the game wrote them) is replaced by GX_QUADS in
// `out` if any of its rectangles needs an edge kept inside its sprite. posOff / clrOff / texOff: where the
// position (three f32, or two with posXY), the RGBA8 colour (-1: none) and the texture coordinate (two f32) sit
// in a vertex; the caller has checked that the vertex holds nothing else.
bool clamp_sprite_prim(u8 prim, u32 n, u32 vsize, int posOff, bool posXY, int clrOff, int texOff, const u8* in,
                       std::vector<u8>& out, u32* outVerts) {
  init();
  if (!enabled()) {
    return false;
  }
  if (s_frame != g_stats.frames) {  // a new frame: what was drawn becomes "the previous frame"
    s_frame = g_stats.frames;
    s_prev.swap(s_now);
    s_now.clear();
    if (trace_gx() && s_frame % 120 == 0) {
      log("sprite clamp, 120 frames: %u quads with %u edges kept inside; untouched: %u quads without such an edge, "
          "%u not upright rectangles, %u primitives of another kind, %u with other texture coordinate state, %u "
          "without a linear-filtered texture, %u in a perspective projection; %u primitives with a stitched copy in "
          "a perspective projection, a display list or indexed (none expected)",
          s_count[kClamped], s_count[kEdges], s_count[kNoEdge], s_count[kNotRect], s_count[kNotQuads], s_count[kState],
          s_count[kNoTexture], s_count[kPersp], s_count[kStitch3D]);
      std::memset(s_count, 0, sizeof s_count);
    }
  }
  const u8 type = prim & 0xF8;
  u32 nquads = 0;
  if (type == GX_QUADS && n >= 4 && n % 4 == 0) {
    nquads = n / 4;
  } else if ((type == GX_TRIANGLESTRIP || type == GX_TRIANGLEFAN) && n == 4) {
    nquads = 1;
  } else {
    ++s_count[kNotQuads];
    return false;
  }
  // which texture the first texture coordinate samples: every TEV stage that uses coordinate 0 must agree
  if (s_st.numTexGens < 1 || s_st.texgenSrc[0] != GX_TG_TEX0 || s_st.texgenFunc[0] != GX_TG_MTX2x4 ||
      s_st.texgenMtx[0] != GX_IDENTITY || s_st.projType < 0 || s_st.cur >= 10 || !s_st.posSet[s_st.cur]) {
    ++s_count[kState];
    return false;
  }
  const TexInfo* tex = nullptr;
  const TlutInfo* second = nullptr;
  for (u32 s = 0; s < s_st.numStages && s < 16; ++s) {
    if (s_st.stageCoord[s] != 0 || s_st.stageMap[s] >= 8) {
      if (s_st.stageCoord[s] < 8 && s_st.stageMap[s] < 8) {
        ++s_count[kState];
        return false;  // a second coordinate set in use
      }
      continue;
    }
    const TexInfo* t = &s_tex[s_st.stageMap[s]];
    if (tex && (t->data != tex->data || t->w != tex->w || t->h != tex->h)) {
      ++s_count[kState];
      return false;
    }
    if (tex && t->tlut.data != tex->tlut.data) {
      second = &t->tlut;
    } else {
      tex = t;
    }
  }
  if (!tex || !tex->data || tex->w == 0 || tex->h == 0 || !tex->magLinear) {
    ++s_count[kNoTexture];
    return false;
  }
  // 2D only: a quad in a perspective projection is part of a 3D scene (effect cards, billboards), even when it
  // happens to face the camera; its texture is the model's business, as on the Wii and at 640x480
  if (s_st.projType != GX_ORTHOGRAPHIC) {
    ++s_count[kPersp];
    return false;
  }
  const f32 scale = swv_gfx_content_scale();
  const f32(*M)[4] = s_st.pos[s_st.cur];
  const f32(*P)[4] = s_st.proj;
  const bool isStitch = swv_gfx_stitch_owns(tex->data) != 0;

  static const int stripOrder[4] = {0, 1, 3, 2};  // a strip's vertices in perimeter order
  bool any = false;
  out.clear();
  u32 count = 0;
  const auto copy_quad = [&](const u8* v[4]) {
    for (int k = 0; k < 4; ++k) {
      out.insert(out.end(), v[k], v[k] + vsize);
    }
    count += 4;
  };
  for (u32 qi = 0; qi < nquads; ++qi) {
    const u8* v[4];
    for (int k = 0; k < 4; ++k) {
      const int idx = type == GX_TRIANGLESTRIP ? stripOrder[k] : k;
      v[k] = in + (qi * 4 + idx) * vsize;
    }
    f32 px[4], py[4], pz[4], sx[4], sy[4], tu[4], tv[4];
    bool ok = true;
    for (int k = 0; k < 4 && ok; ++k) {
      px[k] = rd_f32(v[k] + posOff);
      py[k] = rd_f32(v[k] + posOff + 4);
      pz[k] = posXY ? 0.0f : rd_f32(v[k] + posOff + 8);
      const f32 ex = M[0][0] * px[k] + M[0][1] * py[k] + M[0][2] * pz[k] + M[0][3];
      const f32 ey = M[1][0] * px[k] + M[1][1] * py[k] + M[1][2] * pz[k] + M[1][3];
      // orthographic (checked above): depth does not move the vertex on screen
      const f32 cx = P[0][0] * ex + P[0][3];
      const f32 cy = P[1][1] * ey + P[1][3];
      sx[k] = s_st.vp[0] + (cx + 1.0f) * 0.5f * s_st.vp[2];
      sy[k] = s_st.vp[1] + (1.0f - cy) * 0.5f * s_st.vp[3];
      tu[k] = rd_f32(v[k] + texOff) * tex->w;
      tv[k] = rd_f32(v[k] + texOff + 4) * tex->h;
    }
    // an upright rectangle with the texture coordinates following the screen axes
    Rec r{};
    int ax[4] = {0, 0, 0, 0}, ay[4] = {0, 0, 0, 0};  // is corner k on the right / bottom side
    if (ok) {
      f32 x0 = sx[0], x1 = sx[0], y0 = sy[0], y1 = sy[0];
      for (int k = 1; k < 4; ++k) {
        x0 = std::min(x0, sx[k]);
        x1 = std::max(x1, sx[k]);
        y0 = std::min(y0, sy[k]);
        y1 = std::max(y1, sy[k]);
      }
      ok = x1 - x0 > 0.05f && y1 - y0 > 0.05f;
      f32 u[2] = {0, 0}, t[2] = {0, 0};
      int nu[2] = {0, 0}, nt[2] = {0, 0};
      for (int k = 0; k < 4 && ok; ++k) {
        if (near(sx[k], x0, 0.01f)) {
          ax[k] = 0;
        } else if (near(sx[k], x1, 0.01f)) {
          ax[k] = 1;
        } else {
          ok = false;
        }
        if (near(sy[k], y0, 0.01f)) {
          ay[k] = 0;
        } else if (near(sy[k], y1, 0.01f)) {
          ay[k] = 1;
        } else {
          ok = false;
        }
        if (ok) {
          if (nu[ax[k]] && !near(u[ax[k]], tu[k], 1e-3f)) {
            ok = false;
          }
          if (nt[ay[k]] && !near(t[ay[k]], tv[k], 1e-3f)) {
            ok = false;
          }
          u[ax[k]] = tu[k];
          t[ay[k]] = tv[k];
          ++nu[ax[k]];
          ++nt[ay[k]];
        }
      }
      // the four corners are four different ones, going round
      ok = ok && nu[0] == 2 && nu[1] == 2 && nt[0] == 2 && nt[1] == 2;
      for (int k = 0; k < 4 && ok; ++k) {
        const int j = (k + 1) & 3;
        if ((ax[k] != ax[j]) == (ay[k] != ay[j])) {
          ok = false;
        }
      }
      ok = ok && std::fabs(u[1] - u[0]) > 1e-4f && std::fabs(t[1] - t[0]) > 1e-4f;
      r = {tex->data, x0, y0, x1, y1, u[0], u[1], t[0], t[1]};
    }
    if (!ok) {
      ++s_count[kNotRect];
      copy_quad(v);
      continue;
    }
    // which edges are kept inside the sprite
    bool clampSide[4] = {false, false, false, false};
    if (!isStitch) {
      for (int side = 0; side < 4; ++side) {
        const bool horiz = side >= 2;
        const f32 e = side == 0 ? r.uL : side == 1 ? r.uR : side == 2 ? r.vT : r.vB;
        const f32 other = side == 0 ? r.uR : side == 1 ? r.uL : side == 2 ? r.vB : r.vT;
        const f32 size = horiz ? tex->h : tex->w;
        const u8 wrap = horiz ? tex->wrapT : tex->wrapS;
        const f32 texels = std::fabs(other - e);
        const f32 S = (horiz ? r.y1 - r.y0 : r.x1 - r.x0) / texels * scale;  // render pixels per texel
        if (!(S > 1.001f) || texels < 1.0f || !near(e, std::round(e), 0.01f)) {
          continue;
        }
        const bool outward = (other < e);  // the texel coordinate grows towards this edge
        const bool atBorder = outward ? e > size - 0.01f : e < 0.01f;
        if (e < -0.01f || e > size + 0.01f || (atBorder && wrap != GX_REPEAT)) {
          continue;  // beyond the texture, or on its own clamped / mirrored edge: nothing foreign next to it
        }
        const f32 len = horiz ? r.x1 - r.x0 : r.y1 - r.y0;
        const bool rep = wrap == GX_REPEAT;
        if (continued(s_now, r, side, size, rep) + continued(s_prev, r, side, size, rep) > 0.5f * len) {
          continue;
        }
        if (!foreign_beyond(*tex, second, r, side)) {
          continue;
        }
        clampSide[side] = true;
        ++s_count[kEdges];
      }
    }
    if (s_now.size() < 8192) {
      s_now.push_back(r);
    }
    if (!clampSide[0] && !clampSide[1] && !clampSide[2] && !clampSide[3]) {
      ++s_count[kNoEdge];
      copy_quad(v);
      continue;
    }
    any = true;
    ++s_count[kClamped];
    // break points along x and y: (parameter 0..1 from the left / top edge, texel coordinate)
    f32 bx[4], bu[4], by[4], bv[4];
    int nx = 0, ny = 0;
    {
      const f32 du = r.uR - r.uL, half = 0.5f / std::fabs(du), dir = du > 0.0f ? 0.5f : -0.5f;
      bx[nx] = 0.0f;
      bu[nx++] = clampSide[0] ? r.uL + dir : r.uL;
      if (clampSide[0]) {
        bx[nx] = half;
        bu[nx++] = r.uL + dir;
      }
      if (clampSide[1]) {
        bx[nx] = 1.0f - half;
        bu[nx++] = r.uR - dir;
      }
      bx[nx] = 1.0f;
      bu[nx++] = clampSide[1] ? r.uR - dir : r.uR;
    }
    {
      const f32 dv = r.vB - r.vT, half = 0.5f / std::fabs(dv), dir = dv > 0.0f ? 0.5f : -0.5f;
      by[ny] = 0.0f;
      bv[ny++] = clampSide[2] ? r.vT + dir : r.vT;
      if (clampSide[2]) {
        by[ny] = half;
        bv[ny++] = r.vT + dir;
      }
      if (clampSide[3]) {
        by[ny] = 1.0f - half;
        bv[ny++] = r.vB - dir;
      }
      by[ny] = 1.0f;
      bv[ny++] = clampSide[3] ? r.vB - dir : r.vB;
    }
    // the corner vertex for each (right?, bottom?)
    const u8* corner[2][2] = {{nullptr, nullptr}, {nullptr, nullptr}};
    for (int k = 0; k < 4; ++k) {
      corner[ax[k]][ay[k]] = v[k];
    }
    bool sameColour = true;
    if (clrOff >= 0) {
      for (int k = 1; k < 4; ++k) {
        sameColour = sameColour && std::memcmp(v[0] + clrOff, v[k] + clrOff, 4) == 0;
      }
    }
    const auto emit = [&](f32 fx, f32 fy, f32 uu, f32 vv) {
      const size_t at = out.size();
      out.insert(out.end(), v[0], v[0] + vsize);
      u8* d = out.data() + at;
      const f32 w00 = (1.0f - fx) * (1.0f - fy), w10 = fx * (1.0f - fy), w01 = (1.0f - fx) * fy, w11 = fx * fy;
      for (int c = 0; c < (posXY ? 2 : 3); ++c) {
        const int o = posOff + 4 * c;
        // exact at the corners (weights 0 and 1), so the outline of the sprite does not move
        wr_f32(d + o, w00 * rd_f32(corner[0][0] + o) + w10 * rd_f32(corner[1][0] + o) +
                          w01 * rd_f32(corner[0][1] + o) + w11 * rd_f32(corner[1][1] + o));
      }
      if (clrOff >= 0 && !sameColour) {
        for (int c = 0; c < 4; ++c) {
          const int o = clrOff + c;
          const f32 cc = w00 * corner[0][0][o] + w10 * corner[1][0][o] + w01 * corner[0][1][o] + w11 * corner[1][1][o];
          d[o] = static_cast<u8>(std::lround(std::clamp(cc, 0.0f, 255.0f)));
        }
      }
      wr_f32(d + texOff, uu / tex->w);
      wr_f32(d + texOff + 4, vv / tex->h);
    };
    for (int j = 0; j + 1 < ny; ++j) {
      for (int i = 0; i + 1 < nx; ++i) {
        if (bx[i + 1] - bx[i] <= 0.0f || by[j + 1] - by[j] <= 0.0f) {
          continue;
        }
        for (int k = 0; k < 4; ++k) {  // the corners in the original's order
          const int ii = i + ax[k], jj = j + ay[k];
          emit(bx[ii], by[jj], bu[ii], bv[jj]);
        }
        count += 4;
      }
    }
  }
  if (!any || count > 0xFFFF) {
    return false;
  }
  *outVerts = count;
  return true;
}

// SWV_TRACE=gx, above 640x480: every primitive that samples one of stitch.cpp's copies while it is not a plain 2D
// draw (perspective projection, display list, indexed vertices) is counted and the first ones logged. The copies
// are meant for upright 2D picture tiles only; none is expected.
void clamp_audit_prim(u8 prim, u32 n, bool inDL, bool indexed) {
  init();
  if (!trace_gx() || !swv_gfx_stitch_enabled()) {
    return;
  }
  const bool persp = s_st.projType >= 0 && s_st.projType != GX_ORTHOGRAPHIC;
  if (!persp && !inDL && !indexed) {
    return;
  }
  for (u32 s = 0; s < s_st.numStages && s < 16; ++s) {
    const u8 m = s_st.stageMap[s];
    if (m >= 8 || !s_tex[m].data || !swv_gfx_stitch_owns(s_tex[m].data)) {
      continue;
    }
    ++s_count[kStitch3D];
    SWV_LOG_LIMITED(16, "stitched copy in a 3D draw: frame %u, primitive %#x of %u vertices, %s%s%s", g_stats.frames,
                    unsigned(prim), n, persp ? "perspective " : "", inDL ? "display list " : "", indexed ? "indexed" : "");
    return;
  }
}

}  // namespace swv::gfx
