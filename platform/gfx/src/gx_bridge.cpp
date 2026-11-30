// Game-ABI GX entry points that map one-to-one onto aurora (plus GXInit, GXSetFog, GXGetDither and the
// render-mode data symbols). The vertex path is in gx_vertex.cpp, texture objects in gx_texobj.cpp.
//
// Every function that emits FIFO commands first calls gx_pre(), which closes a primitive whose vertex data
// is incomplete (the Wii has no GXEnd; an incomplete primitive here means the game wrote fewer bytes than
// GXBegin announced). Functions that do not touch the FIFO (GXInitLight*, GXGet*) skip it: they may be
// called from other threads.
#include "bridge.hpp"

#include <atomic>
#include "swv/gfx.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace swv::gfx {
void log(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  std::fputs("[swv_gfx] ", stderr);
  std::vfprintf(stderr, fmt, ap);
  std::fputc('\n', stderr);
  va_end(ap);
}
} // namespace swv::gfx

using namespace swv::gfx;

extern "C" void swv_gfx_get_stats(SwvGfxStats* out) {
  out->frames = g_stats.frames;
  out->prims = g_stats.prims;
  out->prims_forced = g_stats.primsForced;
  out->fifo_dropped = g_stats.fifoDropped;
  out->texobj_rebuilds = g_stats.texobjRebuilds;
  out->tex_invalidations = g_stats.texInvalidations;
}

// `(a, b)` -> `, a, b` (and `()` -> nothing) for gx_trace_call
#define SWV_TRACE_ARGS(...) __VA_OPT__(, ) __VA_ARGS__
// FIFO-writing pass-through. (These macros must not forward `name` to SWV_GAME: a forwarded parameter is
// macro-expanded, i.e. renamed to aurora_<name>; see bridge.hpp.)
#define PASS(ret, name, params, args)                                                                          \
  extern "C" ret swvg_##name params __asm__(SWV_LABEL_PREFIX #name);                                           \
  extern "C" ret swvg_##name params {                                                                          \
    gx_pre(#name);                                                                                             \
    gx_trace_call(#name SWV_TRACE_ARGS args);                                                                  \
    return name args;                                                                                          \
  }
// no FIFO traffic (pure computation / object setup / queries)
#define NOPRE(ret, name, params, args)                                                                         \
  extern "C" ret swvg_##name params __asm__(SWV_LABEL_PREFIX #name);                                           \
  extern "C" ret swvg_##name params { return name args; }

// ---- init / sync
SWV_GAME(GXFifoObj*, GXInit, (void* base, u32 size)) {
  set_gx_thread();
  vtx_init();
  static bool s_textTestDone = false;
  if (!s_textTestDone) {
    // the start-up check of the text-edge shader (text_test.cpp) draws its card between a GXInit and the game's
    // own: everything it set is back at the GXInit defaults before the game draws
    s_textTestDone = true;
    GXInit(base, size);
    text_test_draw();
    vtx_init();
  }
  return GXInit(base, size);
}
PASS(void, GXDrawDone, (void), ())
PASS(void, GXSetDrawDone, (void), ())
PASS(void, GXFlush, (void), ())
PASS(void, GXPixModeSync, (void), ())
PASS(void, GXTexModeSync, (void), ())
PASS(void, GXSetDrawSync, (u16 token), (token))
NOPRE(u16, GXReadDrawSync, (void), ())
NOPRE(GXDrawDoneCallback, GXSetDrawDoneCallback, (GXDrawDoneCallback cb), (cb))
PASS(void, GXSetMisc, (GXMiscToken token, u32 val), (token, val))
NOPRE(GXFifoObj*, GXGetCPUFifo, (void), ())
NOPRE(GXFifoObj*, GXGetGPFifo, (void), ())

// ---- frame buffer / copies
PASS(void, GXSetCopyClear, (GXColor color, u32 z), (color, z))
NOPRE(void, GXAdjustForOverscan, (GXRenderModeObj * rmin, GXRenderModeObj* rmout, u16 hor, u16 ver),
      (rmin, rmout, hor, ver))
SWV_GAME(void, GXCopyDisp, (void* dest, GXBool clear)) {
  gx_pre("GXCopyDisp");
  gx_trace_call("GXCopyDisp", dest, clear);
  shot_capture();  // swv_gfx_screenshot: the EFB is the frame about to be shown
  GXCopyDisp(dest, clear);
}
PASS(void, GXSetDispCopyGamma, (GXGamma gamma), (gamma))
PASS(void, GXSetDispCopySrc, (u16 l, u16 t, u16 w, u16 h), (l, t, w, h))
PASS(void, GXSetDispCopyDst, (u16 w, u16 h), (w, h))
PASS(u32, GXSetDispCopyYScale, (f32 scale), (scale))
PASS(void, GXSetDispCopyFrame2Field, (GXCopyMode mode), (mode))
PASS(void, GXSetCopyClamp, (GXFBClamp clamp), (clamp))
PASS(void, GXSetCopyFilter, (GXBool aa, const u8 pattern[12][2], GXBool vf, const u8 vfilter[7]),
     (aa, pattern, vf, vfilter))
PASS(void, GXSetPixelFmt, (GXPixelFmt pix, GXZFmt16 z), (pix, z))
PASS(void, GXSetTexCopySrc, (u16 l, u16 t, u16 w, u16 h), (l, t, w, h))
// EFB -> texture copies. aurora keeps each copy on the GPU keyed by its destination pointer and serves any
// later GXLoadTexObj of that pointer from it, for as long as the program runs. The bridge records the
// destinations so that a copy can be dropped once the CPU rewrites that memory (gx_texobj.cpp).
static u32 s_copyDstBytes;
SWV_GAME(void, GXSetTexCopyDst, (u16 w, u16 h, GXTexFmt fmt, GXBool mip)) {
  gx_pre("GXSetTexCopyDst");
  gx_trace_call("GXSetTexCopyDst", w, h, fmt, mip);
  s_copyDstBytes = GXGetTexBufferSize(w, h, fmt, GX_FALSE, 0);
  GXSetTexCopyDst(w, h, fmt, mip);
}
SWV_GAME(void, GXCopyTex, (void* dest, GXBool clear)) {
  gx_pre("GXCopyTex");
  gx_trace_call("GXCopyTex", dest, clear);
  tex_note_copy(dest, s_copyDstBytes);
  GXCopyTex(dest, clear);
}
NOPRE(u16, GXGetNumXfbLines, (u16 efbHeight, f32 yScale), (efbHeight, yScale))
NOPRE(f32, GXGetYScaleFactor, (u16 efbHeight, u16 xfbHeight), (efbHeight, xfbHeight))

// ---- pixel engine
// SWV_SOFT_ADDITIVE (on by default; =0 restores what the Wii draws; see docs/deviations/README.md). The game draws every blended object with the alpha
// test "alpha > 8". On an additive glow (SRCALPHA, ONE) whose material alpha is low, that test cuts the soft
// falloff of the glow texture off where texture alpha x material alpha drops to 8/255: a contour with a step of
// about 3.5 % of the glow colour, which moves as the material alpha pulses (the cockpit CGs of sequence 2001; the
// same on the Wii, it is just easy to see on a sharp, enlarged picture). With the option, that test is dropped for
// additive draws that do not write depth, so the glow fades out to nothing.
namespace {
struct SoftAdditive {
  GXBlendMode type = GX_BM_NONE;
  GXBlendFactor src = GX_BL_ONE, dst = GX_BL_ZERO;
  GXBool zUpdate = GX_TRUE;
  GXCompare c0 = GX_ALWAYS, c1 = GX_ALWAYS;
  u8 r0 = 0, r1 = 0;
  GXAlphaOp op = GX_AOP_AND;
  bool relaxed = false;
} s_soft;
// "Lighting" (docs/deviations/README.md entries 1 and 14): 1 = Corrected (soft glow edges and the PS2's glare
// below), 0 = Wii original. swv_gfx_set_lighting / swv_gfx_set_soft_additive: -1 = not set, the environment
// decides (SWV_LIGHTING=corrected|wii|1|0, else SWV_SOFT_ADDITIVE=1|0, else Corrected).
std::atomic<int> s_softSetting{-1};
bool lighting_env_on() {
  static const bool envOn = [] {
    if (const char* v = std::getenv("SWV_LIGHTING")) {
      return !(std::strcmp(v, "wii") == 0 || std::strcmp(v, "0") == 0);
    }
    const char* v = std::getenv("SWV_SOFT_ADDITIVE");
    return !v || std::atoi(v) != 0;
  }();
  return envOn;
}
bool soft_additive_on() {
  const int set = s_softSetting.load(std::memory_order_relaxed);
  return set < 0 ? lighting_env_on() : set != 0;
}
// Re-send the alpha test when the blend / depth state changes whether it is relaxed.
void soft_additive_sync(bool force) {
  const bool relax = soft_additive_on() && s_soft.type == GX_BM_BLEND && s_soft.src == GX_BL_SRCALPHA &&
                     s_soft.dst == GX_BL_ONE && !s_soft.zUpdate && s_soft.c0 == GX_GREATER && s_soft.r0 <= 16 &&
                     s_soft.op == GX_AOP_AND && s_soft.c1 == GX_ALWAYS;
  if (!force && relax == s_soft.relaxed) {
    return;
  }
  s_soft.relaxed = relax;
  if (relax) {
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
  } else {
    GXSetAlphaCompare(s_soft.c0, s_soft.r0, s_soft.op, s_soft.c1, s_soft.r1);
  }
}
} // namespace
SWV_GAME(void, GXSetBlendMode, (GXBlendMode t, GXBlendFactor s, GXBlendFactor d, GXLogicOp op)) {
  gx_pre("GXSetBlendMode");
  gx_trace_call("GXSetBlendMode", t, s, d, op);
  GXSetBlendMode(t, s, d, op);
  s_soft.type = t;
  s_soft.src = s;
  s_soft.dst = d;
  soft_additive_sync(false);
}
PASS(void, GXSetColorUpdate, (GXBool on), (on))
PASS(void, GXSetAlphaUpdate, (GXBool on), (on))
SWV_GAME(void, GXSetZMode, (GXBool cmp, GXCompare fn, GXBool upd)) {
  gx_pre("GXSetZMode");
  gx_trace_call("GXSetZMode", cmp, fn, upd);
  GXSetZMode(cmp, fn, upd);
  s_soft.zUpdate = upd;
  soft_additive_sync(false);
}
PASS(void, GXSetZCompLoc, (GXBool before), (before))
PASS(void, GXSetDstAlpha, (GXBool on, u8 a), (on, a))
PASS(void, GXSetFieldMask, (GXBool odd, GXBool even), (odd, even))
PASS(void, GXSetFieldMode, (GXBool field, GXBool half), (field, half))
PASS(void, GXSetFogColor, (GXColor c), (c))

static GXBool s_dither = GX_TRUE;
SWV_GAME(void, GXSetDither, (GXBool on)) {
  gx_pre("GXSetDither");
  s_dither = on;
  GXSetDither(on);
}
// Not a Wii SDK export: the game's own helper reads the dither flag the SDK keeps in __GXData
// (`GXGetDither(&flag)`, text_803866D0.c). aurora has no getter, so track the last GXSetDither.
SWV_GAME(void, GXGetDither, (u32 * out)) { *out = s_dither; }

// GXSetFog: the game declares it `(s32 type, Color4b color, f32 startz, f32 endz, f32 nearz, f32 farz)`
// (text_8039CDAC.c, text_80388D7C.c). On the Wii the colour went in a GPR and the floats in FPRs, so the
// declaration order did not matter; on i386 the arguments arrive in that order, colour second.
SWV_GAME(void, GXSetFog, (GXFogType type, GXColor color, f32 startz, f32 endz, f32 nearz, f32 farz)) {
  gx_pre("GXSetFog");
  GXSetFog(type, startz, endz, nearz, farz, color);
}

// ---- transform
// SWV_DUMP_PRIMS: the matrix calls also log the matrix contents (rows x 4 floats)
static void gx_trace_mtx(const char* name, const void* mtx, int rows) {
  if (!dump_prims_now()) [[likely]] {
    return;
  }
  const f32* m = static_cast<const f32*>(mtx);
  char buf[512], *p = buf, *e = buf + sizeof buf;
  for (int i = 0; i < rows * 4 && p < e; ++i) {
    p += std::snprintf(p, e - p, "%s%g", i % 4 ? " " : " |", m[i]);
  }
  std::fprintf(stderr, "[gx] %s mtx%s\n", name, buf);
}
SWV_GAME(void, GXSetProjection, (const void* mtx, GXProjectionType type)) {
  gx_pre("GXSetProjection");
  gx_trace_call("GXSetProjection", mtx, type);
  gx_trace_mtx("GXSetProjection", mtx, 4);
  clamp_note_projection(mtx, type);
  GXSetProjection(mtx, type);
}
PASS(void, GXSetProjectionv, (const f32* p), (p))
SWV_GAME(void, GXLoadPosMtxImm, (const void* mtx, u32 id)) {
  gx_pre("GXLoadPosMtxImm");
  gx_trace_call("GXLoadPosMtxImm", mtx, id);
  gx_trace_mtx("GXLoadPosMtxImm", mtx, 3);
  clamp_note_pos_mtx(mtx, id);
  GXLoadPosMtxImm(mtx, id);
}
PASS(void, GXLoadNrmMtxImm, (const void* mtx, u32 id), (mtx, id))
SWV_GAME(void, GXLoadTexMtxImm, (const void* mtx, u32 id, GXTexMtxType type)) {
  gx_pre("GXLoadTexMtxImm");
  gx_trace_call("GXLoadTexMtxImm", mtx, id, type);
  gx_trace_mtx("GXLoadTexMtxImm", mtx, type == GX_MTX2x4 ? 2 : 3);
  GXLoadTexMtxImm(mtx, id, type);
}
PASS(void, GXLoadPosMtxIndx, (u16 idx, u32 id), (idx, id))
PASS(void, GXLoadNrmMtxIndx3x3, (u16 idx, u32 id), (idx, id))
SWV_GAME(void, GXSetViewport, (f32 l, f32 t, f32 w, f32 h, f32 n, f32 f)) {
  gx_pre("GXSetViewport");
  gx_trace_call("GXSetViewport", l, t, w, h, n, f);
  clamp_note_viewport(l, t, w, h);
  GXSetViewport(l, t, w, h, n, f);
}
SWV_GAME(void, GXSetViewportJitter, (f32 l, f32 t, f32 w, f32 h, f32 n, f32 f, u32 field)) {
  gx_pre("GXSetViewportJitter");
  gx_trace_call("GXSetViewportJitter", l, t, w, h, n, f, field);
  clamp_note_viewport(l, t, w, h);
  GXSetViewportJitter(l, t, w, h, n, f, field);
}
SWV_GAME(void, GXSetCurrentMtx, (u32 id)) {
  gx_pre("GXSetCurrentMtx");
  gx_trace_call("GXSetCurrentMtx", id);
  clamp_note_current_mtx(id);
  GXSetCurrentMtx(id);
}
PASS(void, GXSetZScaleOffset, (f32 s, f32 o), (s, o))
PASS(void, GXSetScissorBoxOffset, (s32 x, s32 y), (x, y))
PASS(void, GXSetClipMode, (GXClipMode m), (m))
NOPRE(void, GXGetViewportv, (f32 * vp), (vp))
NOPRE(void, GXGetProjectionv, (f32 * p), (p))
NOPRE(void, GXGetScissor, (u32 * l, u32* t, u32* w, u32* h), (l, t, w, h))
NOPRE(void, GXGetCullMode, (GXCullMode * m), (m))
NOPRE(void, GXProject,
      (f32 x, f32 y, f32 z, const f32 mtx[3][4], const f32* pm, const f32* vp, f32* sx, f32* sy, f32* sz),
      (x, y, z, mtx, pm, vp, sx, sy, sz))

// ---- cull
PASS(void, GXSetScissor, (u32 l, u32 t, u32 w, u32 h), (l, t, w, h))
PASS(void, GXSetCullMode, (GXCullMode m), (m))
PASS(void, GXSetCoPlanar, (GXBool on), (on))

// ---- lighting
PASS(void, GXSetNumChans, (u8 n), (n))
PASS(void, GXSetChanCtrl,
     (GXChannelID c, GXBool en, GXColorSrc amb, GXColorSrc mat, u32 mask, GXDiffuseFn d, GXAttnFn a),
     (c, en, amb, mat, mask, d, a))
PASS(void, GXSetChanAmbColor, (GXChannelID c, GXColor col), (c, col))
PASS(void, GXSetChanMatColor, (GXChannelID c, GXColor col), (c, col))
PASS(void, GXLoadLightObjImm, (GXLightObj * lt, GXLightID id), (lt, id))
NOPRE(void, GXInitLightSpot, (GXLightObj * lt, f32 cutoff, GXSpotFn fn), (lt, cutoff, fn))
// Game ABI: the game declares `GXInitLightDistAttn(void *, s32 fn, f32 dist, f32 bright)` (HyLoadLights,
// text_80388D7C.c, all 4 calls); on the Wii the int and the floats used separate registers.
SWV_GAME(void, GXInitLightDistAttn, (GXLightObj * lt, GXDistAttnFn fn, f32 refDist, f32 refBright)) {
  GXInitLightDistAttn(lt, refDist, refBright, fn);
}
NOPRE(void, GXInitLightPos, (GXLightObj * lt, f32 x, f32 y, f32 z), (lt, x, y, z))
NOPRE(void, GXInitLightDir, (GXLightObj * lt, f32 x, f32 y, f32 z), (lt, x, y, z))
NOPRE(void, GXInitSpecularDir, (GXLightObj * lt, f32 x, f32 y, f32 z), (lt, x, y, z))
NOPRE(void, GXInitSpecularDirHA, (GXLightObj * lt, f32 nx, f32 ny, f32 nz, f32 hx, f32 hy, f32 hz),
      (lt, nx, ny, nz, hx, hy, hz))
NOPRE(void, GXInitLightColor, (GXLightObj * lt, GXColor c), (lt, c))
NOPRE(void, GXInitLightAttn, (GXLightObj * lt, f32 a0, f32 a1, f32 a2, f32 k0, f32 k1, f32 k2),
      (lt, a0, a1, a2, k0, k1, k2))
NOPRE(void, GXInitLightAttnA, (GXLightObj * lt, f32 a0, f32 a1, f32 a2), (lt, a0, a1, a2))
NOPRE(void, GXInitLightAttnK, (GXLightObj * lt, f32 k0, f32 k1, f32 k2), (lt, k0, k1, k2))

// ---- TEV
PASS(void, GXSetTevOp, (GXTevStageID s, GXTevMode m), (s, m))
PASS(void, GXSetTevColorIn, (GXTevStageID s, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d),
     (s, a, b, c, d))
PASS(void, GXSetTevAlphaIn, (GXTevStageID s, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d),
     (s, a, b, c, d))
PASS(void, GXSetTevColorOp, (GXTevStageID s, GXTevOp op, GXTevBias b, GXTevScale sc, GXBool cl, GXTevRegID r),
     (s, op, b, sc, cl, r))
PASS(void, GXSetTevAlphaOp, (GXTevStageID s, GXTevOp op, GXTevBias b, GXTevScale sc, GXBool cl, GXTevRegID r),
     (s, op, b, sc, cl, r))
PASS(void, GXSetTevColor, (GXTevRegID id, GXColor c), (id, c))
PASS(void, GXSetTevColorS10, (GXTevRegID id, GXColorS10 c), (id, c))
PASS(void, GXSetTevKColor, (GXTevKColorID id, GXColor c), (id, c))
PASS(void, GXSetTevKColorSel, (GXTevStageID s, GXTevKColorSel k), (s, k))
PASS(void, GXSetTevKAlphaSel, (GXTevStageID s, GXTevKAlphaSel k), (s, k))
PASS(void, GXSetTevSwapMode, (GXTevStageID s, GXTevSwapSel ras, GXTevSwapSel tex), (s, ras, tex))
PASS(void, GXSetTevSwapModeTable,
     (GXTevSwapSel t, GXTevColorChan r, GXTevColorChan g, GXTevColorChan b, GXTevColorChan a), (t, r, g, b, a))
SWV_GAME(void, GXSetAlphaCompare, (GXCompare c0, u8 r0, GXAlphaOp op, GXCompare c1, u8 r1)) {
  gx_pre("GXSetAlphaCompare");
  gx_trace_call("GXSetAlphaCompare", c0, r0, op, c1, r1);
  s_soft.c0 = c0;
  s_soft.r0 = r0;
  s_soft.op = op;
  s_soft.c1 = c1;
  s_soft.r1 = r1;
  soft_additive_sync(true);
}
PASS(void, GXSetZTexture, (GXZTexOp op, GXTexFmt fmt, u32 bias), (op, fmt, bias))
SWV_GAME(void, GXSetTevOrder, (GXTevStageID s, GXTexCoordID c, GXTexMapID m, GXChannelID ch)) {
  gx_pre("GXSetTevOrder");
  gx_trace_call("GXSetTevOrder", s, c, m, ch);
  clamp_note_tev_order(s, c, m);
  GXSetTevOrder(s, c, m, ch);
}
SWV_GAME(void, GXSetNumTevStages, (u8 n)) {
  gx_pre("GXSetNumTevStages");
  gx_trace_call("GXSetNumTevStages", n);
  clamp_note_num_stages(n);
  GXSetNumTevStages(n);
}

// ---- indirect (HBM / nw4r only)
PASS(void, GXSetTevDirect, (GXTevStageID s), (s))
PASS(void, GXSetNumIndStages, (u8 n), (n))
PASS(void, GXSetIndTexMtx, (GXIndTexMtxID id, const void* m, s8 e), (id, m, e))
PASS(void, GXSetIndTexOrder, (GXIndTexStageID s, GXTexCoordID c, GXTexMapID m), (s, c, m))
PASS(void, GXSetIndTexCoordScale, (GXIndTexStageID s, GXIndTexScale ss, GXIndTexScale ts), (s, ss, ts))
PASS(void, GXSetTevIndirect,
     (GXTevStageID ts, GXIndTexStageID is, GXIndTexFormat f, GXIndTexBiasSel b, GXIndTexMtxID m,
      GXIndTexWrap ws, GXIndTexWrap wt, GXBool addPrev, GXBool utcLod, GXIndTexAlphaSel a),
     (ts, is, f, b, m, ws, wt, addPrev, utcLod, a))
PASS(void, GXSetTevIndWarp, (GXTevStageID ts, GXIndTexStageID is, GXBool sgn, GXBool rep, GXIndTexMtxID m),
     (ts, is, sgn, rep, m))

// ---- texture coordinates / misc geometry
SWV_GAME(void, GXSetNumTexGens, (u8 n)) {
  gx_pre("GXSetNumTexGens");
  gx_trace_call("GXSetNumTexGens", n);
  clamp_note_num_texgens(n);
  GXSetNumTexGens(n);
}
SWV_GAME(void, GXSetTexCoordGen2, (GXTexCoordID dst, GXTexGenType f, GXTexGenSrc src, u32 mtx, GXBool nrm, u32 pt)) {
  gx_pre("GXSetTexCoordGen2");
  gx_trace_call("GXSetTexCoordGen2", dst, f, src, mtx, nrm, pt);
  clamp_note_texgen(dst, f, src, mtx);
  GXSetTexCoordGen2(dst, f, src, mtx, nrm, pt);
}
PASS(void, GXSetLineWidth, (u8 w, GXTexOffset o), (w, o))
PASS(void, GXSetPointSize, (u8 s, GXTexOffset o), (s, o))
PASS(void, GXEnableTexOffsets, (GXTexCoordID c, GXBool l, GXBool p), (c, l, p))
PASS(void, GXSetTexCoordScaleManually, (GXTexCoordID c, GXBool en, u16 ss, u16 ts), (c, en, ss, ts))
NOPRE(u32, GXGetTexBufferSize, (u16 w, u16 h, u32 fmt, GXBool mip, u8 maxLod), (w, h, fmt, mip, maxLod))
NOPRE(void, GXInitTexCacheRegion,
      (GXTexRegion * r, GXBool is32b, u32 te, GXTexCacheSize se, u32 to, GXTexCacheSize so), (r, is32b, te, se, to, so))

// ---- render modes (data). Same values as the RVL SDK (aurora defines the first two identically, but its
// symbols are renamed; GXEurgb60Hz480IntDf is missing there).
#define RM_AA_OFF {{6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}}
#define RM_DEFLICKER {8, 8, 10, 12, 10, 8, 8}
#define RM_NOFILTER {0, 0, 21, 22, 21, 0, 0}
#define SWV_RENDER_MODE(name, ...)                                                                             \
  extern "C" GXRenderModeObj swvg_##name __asm__(SWV_LABEL_PREFIX #name);                                     \
  GXRenderModeObj swvg_##name = __VA_ARGS__;
SWV_RENDER_MODE(GXNtsc480IntDf, {VI_TVMODE_NTSC_INT, 640, 480, 480, 40, 0, 640, 480, VI_XFBMODE_DF, GX_FALSE,
                                 GX_FALSE, RM_AA_OFF, RM_DEFLICKER})
SWV_RENDER_MODE(GXNtsc480Int, {VI_TVMODE_NTSC_INT, 640, 480, 480, 40, 0, 640, 480, VI_XFBMODE_DF, GX_FALSE,
                               GX_FALSE, RM_AA_OFF, RM_NOFILTER})
SWV_RENDER_MODE(GXMpal480IntDf, {VI_TVMODE_MPAL_INT, 640, 480, 480, 40, 0, 640, 480, VI_XFBMODE_DF, GX_FALSE,
                                 GX_FALSE, RM_AA_OFF, RM_DEFLICKER})
SWV_RENDER_MODE(GXPal528IntDf, {VI_TVMODE_PAL_INT, 640, 528, 574, 40, 0, 640, 574, VI_XFBMODE_DF, GX_FALSE,
                                GX_FALSE, RM_AA_OFF, RM_DEFLICKER})
SWV_RENDER_MODE(GXEurgb60Hz480IntDf, {VI_TVMODE_EURGB60_INT, 640, 480, 480, 40, 0, 640, 480, VI_XFBMODE_DF,
                                      GX_FALSE, GX_FALSE, RM_AA_OFF, RM_DEFLICKER})
SWV_RENDER_MODE(GXNtsc480Prog, {VI_TVMODE_NTSC_PROG, 640, 480, 480, 40, 0, 640, 480, VI_XFBMODE_SF, GX_FALSE,
                                GX_FALSE, RM_AA_OFF, RM_NOFILTER})
SWV_RENDER_MODE(GXEurgb60Hz480Prog, {static_cast<VITVMode>(VI_TVMODE(VI_EURGB60, VI_PROGRESSIVE)), 640, 480, 480,
                                     40, 0, 640, 480, VI_XFBMODE_SF, GX_FALSE, GX_FALSE, RM_AA_OFF, RM_NOFILTER})

// Host setting (the port's options, docs/options.md, "Lighting"): 1 = Corrected, 0 = Wii original, -1 = back to the
// default (SWV_LIGHTING, else SWV_SOFT_ADDITIVE, else on). Takes effect with the next blend / alpha-test state the
// game sets; the glare with the next frame that asks for it.
extern "C" void swv_gfx_set_soft_additive(int on) { s_softSetting.store(on < 0 ? -1 : (on ? 1 : 0)); }
extern "C" void swv_gfx_set_lighting(int on) { swv_gfx_set_soft_additive(on); }
extern "C" int swv_gfx_lighting(void) { return soft_additive_on() ? 1 : 0; }

// ---- PS2 glare (docs/deviations/README.md entry 14; "Lighting: Corrected")
// The game's glare filter (IzGlare_Draw, ported from the PS2) has a mode 0 that takes as glow sources the pixels
// whose frame alpha is below a threshold. On the PS2 that alpha is what the last draw wrote there: its source
// alpha, or at least 0x80 when the draw had FBA set (the PS2 clears it to 0x80 too). The Wii's EFB has no alpha
// (GX_PF_RGB8_Z24) and nothing like FBA, so the Wii build returns from mode 0 at once (the main menu's ring of
// lights loses its glow). With the setting, for a frame in which the game asks for a mode-0 glare
// (swv_gfx_ps2_glare_request, from HyEnv_AddGlareFilterEntry), aurora records that alpha in the otherwise unused
// alpha channel of the EFB (GX_AURORA_SET_PS2_FRAME_ALPHA); the game code says per draw whether FBA was set
// (swv_gfx_ps2_fba, from the attribute word's bit 18) and asks for the glare's capture of the EFB to keep the
// alpha (swv_gfx_ps2_copy_alpha). Frames without such a request are drawn exactly as before.
namespace {
bool s_ps2Active = false;       // aurora's PS2 frame alpha is on
bool s_ps2Fba = true;           // last FBA sent
bool s_ps2FbaWanted = true;     // FBA of the current draws
unsigned s_ps2ReqFrame = 0;     // g_stats.frames at the last request
void ps2_send(u8 extra) {
  GXSetPs2FrameAlpha(static_cast<u8>((s_ps2Active ? 1 : 0) | (s_ps2Active && s_ps2Fba ? 2 : 0) | extra));
}
// called on the GX thread from the game's draws: ends the frame alpha once frames go by without a request
void ps2_check_stale() {
  if (s_ps2Active && g_stats.frames > s_ps2ReqFrame + 1) {
    s_ps2Active = false;
    ps2_send(0);
  }
}
// Where the glare of mode 0 is restored: in every scene that asks for it (owner's decision, 2026-11-30; only the
// main menu was compared with the PS2, docs/deviations/README.md entry 14). SWV_PS2_GLARE=menu (dev): only in the
// scenes that say they were compared (the main menu, which allows it while it exists).
int s_ps2Allow = 0;
bool ps2_glare_everywhere() {
  static const bool all = [] {
    const char* v = std::getenv("SWV_PS2_GLARE");
    return v == nullptr || std::strcmp(v, "menu") != 0;
  }();
  return all;
}
} // namespace
extern "C" void swv_gfx_ps2_glare_allow(int on) { s_ps2Allow = on != 0 ? 1 : 0; }
extern "C" void swv_gfx_ps2_glare_request(void) {
  if (!soft_additive_on() || (s_ps2Allow == 0 && !ps2_glare_everywhere())) {
    return;
  }
  s_ps2ReqFrame = g_stats.frames;
  if (!s_ps2Active) {
    gx_pre("swv_gfx_ps2_glare_request");
    s_ps2Active = true;
    s_ps2Fba = s_ps2FbaWanted;
    ps2_send(0);
  }
}
extern "C" int swv_gfx_ps2_glare_active(void) {
  ps2_check_stale();
  return s_ps2Active && soft_additive_on() ? 1 : 0;
}
extern "C" void swv_gfx_ps2_fba(int fba) {
  if (trace_gx() && s_ps2Active) {
    static unsigned n[2], lastFrame;
    ++n[fba != 0];
    if (g_stats.frames != lastFrame && g_stats.frames % 60 == 0) {
      log("ps2 glare: frame %u, fba 0: %u calls, fba 1: %u calls", g_stats.frames, n[0], n[1]);
      n[0] = n[1] = 0;
    }
    lastFrame = g_stats.frames;
  }
  s_ps2FbaWanted = fba != 0;
  ps2_check_stale();
  if (s_ps2Active && s_ps2Fba != s_ps2FbaWanted) {
    gx_pre("swv_gfx_ps2_fba");
    s_ps2Fba = s_ps2FbaWanted;
    ps2_send(0);
  }
}
extern "C" void swv_gfx_ps2_copy_alpha(void) {
  if (s_ps2Active) {
    gx_pre("swv_gfx_ps2_copy_alpha");
    ps2_send(4);
  }
}
