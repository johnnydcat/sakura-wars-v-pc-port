// Start-up check of the text-edge shader (docs/gfx_bridge.md, "Textures: text edges: start-up check").
//
// "Sharp" text edges (deviation 11) are computed in aurora's fragment shader (aurora-0005), on backends and drivers
// this port cannot test itself (Direct3D 12 / 11 on Windows above all). So that a shader that misbehaves somewhere
// can never leave the game's text unreadable, the bridge draws a test
// card through the very same path before the game draws anything: a CI4 texture with an IA8 palette like the
// game's font (2-bit glyph art: alpha levels 0, 1/3, 0.6, 1), magnified 4.5x and 1.5x (the game's text at 6x
// and 2x), once filtered as on the Wii (mode 0), once with the sharp edge (mode 1) and once as an outline copy
// (mode 2). The card is drawn into an offscreen target inside the game's GXInit and read back a few frames later.
//
// Pass: where the filtered alpha is clearly inside a shape (above 0.75) the sharp copy must be opaque (above
// 0.75), where it is clearly outside (below 0.25) the sharp copy must be clear (below 0.25), and the outline copy
// must cover at least the inside; at most 2 % of those pixels may disagree. Anything else -- a failure, a card
// that did not render, a readback that never arrives -- and the text is drawn as Original for the whole run
// (text_test_blocks_sharp), with a log line. Until the result is in (a few frames of start-up logos) text is
// drawn as Original too.
//
// SWV_TEXT_TEST=PATH.png (main: --text-test PATH.png) also writes the card: three columns Original / Sharp /
// Outline, the 4.5x row above the 1.5x row, white shapes on black. SWV_TEXT_TEST=off skips the check (Sharp is
// then used unchecked, as before the check existed).
#include "swv/u8path.h"
#include "bridge.hpp"
#include "swv/gfx.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace swv::gfx {
namespace {

constexpr u32 kTex = 32;                   // texels per side of the test texture
constexpr u32 kGap = 8;
constexpr u32 kCell0 = 144;                // 32 x 4.5
constexpr u32 kCell1 = 48;                 // 32 x 1.5
constexpr u32 kW = 3 * kCell0 + 4 * kGap;  // 464
constexpr u32 kH = kCell0 + kCell1 + 3 * kGap;  // 216

alignas(32) u8 s_texels[kTex * kTex / 2];  // CI4, 8x8 tiles of 32 bytes
alignas(32) u8 s_tlutData[16 * 2];         // IA8 entries, big-endian: alpha byte, intensity byte
GXTexObj s_texObj;
GXTlutObj s_tlutObj;

enum class State { NotRun, Pending, Passed, Failed, Skipped };
std::atomic<State> s_state{State::NotRun};
AuroraReadbackStream s_stream = 0;
u32 s_w = 0, s_h = 0;
unsigned s_polls = 0;
std::string s_png;

// Coverage of the test shapes at a texel-space point: a ring, a vertical and a horizontal stroke 1.5 texels wide
// (the width of the font's strokes), a diagonal and a 2x2 dot.
float shape(float x, float y) {
  const float r = std::sqrt((x - 17.f) * (x - 17.f) + (y - 15.f) * (y - 15.f));
  if (r >= 8.5f && r <= 10.f) {
    return 1.f;
  }
  if (x >= 3.f && x <= 4.5f && y >= 3.f && y <= 28.f) {
    return 1.f;
  }
  if (y >= 28.f && y <= 29.5f && x >= 7.f && x <= 29.f) {
    return 1.f;
  }
  const float d = std::fabs((x - y) - 2.f) * 0.70710678f;  // the line x - y = 2
  if (d <= 0.75f && x >= 12.f && x <= 22.f) {
    return 1.f;
  }
  if (x >= 26.f && x < 28.f && y >= 2.f && y < 4.f) {
    return 1.f;
  }
  return 0.f;
}

void build_texture() {
  // 4x4 supersampled coverage per texel, quantised to the font's four alpha levels
  static const u8 kLevels[4] = {0, 85, 153, 255};
  std::memset(s_texels, 0, sizeof s_texels);
  for (u32 ty = 0; ty < kTex; ++ty) {
    for (u32 tx = 0; tx < kTex; ++tx) {
      float c = 0.f;
      for (int sy = 0; sy < 4; ++sy) {
        for (int sx = 0; sx < 4; ++sx) {
          c += shape(static_cast<float>(tx) + (sx + 0.5f) / 4.f, static_cast<float>(ty) + (sy + 0.5f) / 4.f);
        }
      }
      c /= 16.f;
      int idx = 0;
      for (int k = 1; k < 4; ++k) {
        if (std::fabs(c * 255.f - kLevels[k]) < std::fabs(c * 255.f - kLevels[idx])) {
          idx = k;
        }
      }
      // CI4 layout: tiles of 8x8 texels, row-major tiles; in a tile 4 bytes per row, high nibble first
      const u32 tile = (ty / 8) * (kTex / 8) + tx / 8;
      const u32 off = tile * 32 + (ty % 8) * 4 + (tx % 8) / 2;
      s_texels[off] |= static_cast<u8>((tx % 2) == 0 ? idx << 4 : idx);
    }
  }
  for (u32 i = 0; i < 16; ++i) {
    s_tlutData[i * 2 + 0] = i < 4 ? kLevels[i] : 0;  // alpha
    s_tlutData[i * 2 + 1] = 0xFF;                    // intensity
  }
}

void quad(float x, float y, float size) {
  GXBegin(GX_QUADS, GX_VTXFMT0, 4);
  GXPosition3f32(x, y, -0.5f);
  GXTexCoord2f32(0.f, 0.f);
  GXPosition3f32(x + size, y, -0.5f);
  GXTexCoord2f32(1.f, 0.f);
  GXPosition3f32(x + size, y + size, -0.5f);
  GXTexCoord2f32(1.f, 1.f);
  GXPosition3f32(x, y + size, -0.5f);
  GXTexCoord2f32(0.f, 1.f);
  GXEnd();
}

// Cell (column, row) of the card in the readback: column 0 Original, 1 Sharp, 2 Outline.
struct Cell {
  u32 x, y, size;
};
Cell cell(int col, int row) {
  const u32 size = row == 0 ? kCell0 : kCell1;
  return {kGap + static_cast<u32>(col) * (kCell0 + kGap), row == 0 ? kGap : 2 * kGap + kCell0, size};
}

void finish(State st, const char* why) {
  s_state.store(st);
  if (s_stream != 0) {
    AuroraReadbackDestroyStream(s_stream);
    s_stream = 0;
  }
  if (st == State::Passed) {
    log("text edges: start-up check passed (%s): Sharp is available", why);
  } else {
    log("text edges: start-up check FAILED (%s): text is drawn as Original for this run", why);
  }
}

void evaluate(const u8* px) {
  if (!s_png.empty()) {
    const bool ok = shot_write_png(s_png.c_str(), px, s_w, s_h);
    log("text edges: test card %s (%ux%u) %s", s_png.c_str(), s_w, s_h, ok ? "written" : "NOT written");
  }
  char why[256];
  unsigned inside = 0, outside = 0, badSharp = 0, badOutline = 0, sharpMid = 0, origMid = 0;
  for (int row = 0; row < 2; ++row) {
    const Cell o = cell(0, row), s = cell(1, row), w = cell(2, row);
    for (u32 y = 0; y < o.size; ++y) {
      for (u32 x = 0; x < o.size; ++x) {
        const auto at = [&](const Cell& c) { return px[((c.y + y) * s_w + c.x + x) * 4]; };
        const int a = at(o), b = at(s), c = at(w);
        origMid += a > 25 && a < 230;
        sharpMid += b > 25 && b < 230;
        if (a > 191) {
          ++inside;
          badSharp += b <= 191;
          badOutline += c <= 191;
        } else if (a < 64) {
          ++outside;
          badSharp += b >= 64;
        }
      }
    }
  }
  std::snprintf(why, sizeof why,
                "inside %u, outside %u, sharp wrong %u, outline wrong %u, soft pixels: original %u, sharp %u", inside,
                outside, badSharp, badOutline, origMid, sharpMid);
  if (inside < 1500 || outside < 10000) {
    finish(State::Failed, (std::string("the card did not render: ") + why).c_str());
    return;
  }
  const bool ok = badSharp * 50 <= inside + outside && badOutline * 50 <= inside && sharpMid < origMid;
  finish(ok ? State::Passed : State::Failed, why);
}

}  // namespace

void text_test_draw() {
  if (s_state.load() != State::NotRun) {
    return;
  }
  const std::string envValue = swv::upath::env("SWV_TEXT_TEST");  // UTF-8 (swv/u8path.h)
  const char* env = envValue.empty() ? nullptr : envValue.c_str();
  if (env && (!std::strcmp(env, "off") || !std::strcmp(env, "0"))) {
    s_state.store(State::Skipped);
    log("text edges: start-up check skipped (SWV_TEXT_TEST=off)");
    return;
  }
  if (env && *env) {
    s_png = env;
  }
  if (!frame_open() || vtx_in_display_list()) {
    finish(State::Failed, "no frame open at GXInit");
    return;
  }
  s_state.store(State::Pending);
  build_texture();

  AuroraSetDrawsBlocking(true);  // the card's pipelines are compiled now, not skipped
  GXCreateFrameBuffer(kW, kH);
  GXClear(GX_TRUE, GX_TRUE, GX_TRUE, GXColor{0, 0, 0, 255}, 0xFFFFFF);
  GXSetViewportRender(0.f, 0.f, static_cast<f32>(kW), static_cast<f32>(kH), 0.f, 1.f);
  GXSetScissorRender(0, 0, kW, kH);
  f32 proj[4][4] = {};
  proj[0][0] = 2.f / kW;
  proj[0][3] = -1.f;
  proj[1][1] = -2.f / kH;
  proj[1][3] = 1.f;
  proj[2][2] = -1.f;
  proj[2][3] = -1.f;
  proj[3][3] = 1.f;
  GXSetProjection(proj, GX_ORTHOGRAPHIC);
  f32 ident[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
  GXLoadPosMtxImm(ident, GX_PNMTX0);
  GXSetCurrentMtx(GX_PNMTX0);
  GXClearVtxDesc();
  GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
  GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
  GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
  GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
  GXSetNumChans(0);
  GXSetNumTexGens(1);
  GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
  GXSetNumIndStages(0);
  GXSetNumTevStages(1);
  GXSetTevDirect(GX_TEVSTAGE0);
  GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
  GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_TEXA);  // grey = the alpha
  GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
  GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
  GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);
  GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
  GXSetCullMode(GX_CULL_NONE);
  GXSetColorUpdate(GX_TRUE);
  GXSetAlphaUpdate(GX_TRUE);
  GXSetFog(GX_FOG_NONE, 0.f, 0.f, 0.f, 0.f, GXColor{0, 0, 0, 0});

  GXInitTlutObj(&s_tlutObj, s_tlutData, GX_TL_IA8, 16);
  GXLoadTlut(&s_tlutObj, GX_TLUT0);
  GXInitTexObjCI(&s_texObj, s_texels, kTex, kTex, static_cast<GXCITexFmt>(GX_TF_C4), GX_CLAMP, GX_CLAMP, GX_FALSE,
                 GX_TLUT0);
  GXInitTexObjLOD(&s_texObj, GX_LINEAR, GX_LINEAR, 0.f, 0.f, 0.f, GX_FALSE, GX_FALSE, GX_ANISO_1);
  GXLoadTexObj(&s_texObj, GX_TEXMAP0);

  for (int row = 0; row < 2; ++row) {
    for (int col = 0; col < 3; ++col) {
      GXSetTexAlphaEdges(col == 0 ? 0 : 1, static_cast<u8>(col));
      const Cell c = cell(col, row);
      quad(static_cast<float>(c.x), static_cast<float>(c.y), static_cast<float>(c.size));
    }
  }
  GXSetTexAlphaEdges(0, 0);

  s_stream = AuroraReadbackCreateStream();
  if (s_stream == 0 || !AuroraReadbackCaptureColor(s_stream, 0x5457, &s_w, &s_h) || s_w != kW || s_h != kH) {
    GXRestoreFrameBuffer();
    AuroraSetDrawsBlocking(false);
    finish(State::Failed, "the test card cannot be read back on this backend");
    return;
  }
  GXRestoreFrameBuffer();
  AuroraSetDrawsBlocking(false);
}

void text_test_poll() {
  if (s_state.load() != State::Pending || s_stream == 0) {
    return;
  }
  std::vector<u8> buf(static_cast<size_t>(s_w) * s_h * 4);
  AuroraReadbackDest out{0x5457, buf.data(), static_cast<u32>(buf.size()), GX_FALSE};
  if (AuroraReadbackGet(s_stream, &out, 1) && out.found) {
    evaluate(buf.data());
  } else if (++s_polls > 300) {
    finish(State::Failed, "the test card's readback did not arrive");
  }
}

bool text_test_blocks_sharp() {
  const State st = s_state.load(std::memory_order_relaxed);
  return st == State::Pending || st == State::Failed;
}

}  // namespace swv::gfx

// 1 passed, 0 pending or not run, -1 failed (Sharp unavailable this run), 2 skipped
extern "C" int swv_gfx_text_edges_check(void) {
  switch (swv::gfx::s_state.load()) {
  case swv::gfx::State::Passed: return 1;
  case swv::gfx::State::Failed: return -1;
  case swv::gfx::State::Skipped: return 2;
  default: return 0;
  }
}
