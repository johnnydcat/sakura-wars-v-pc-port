// Tile stitching for pictures the game draws as a mosaic of small textures (swv/gfx.h, swv_gfx_stitch_*).
//
// The game's 2D pictures (story backgrounds, event CGs, character sprites: DivCg) are cut into tiles of at most
// 64x64 texels, each drawn as its own clamped, linearly filtered texture. At the Wii's resolution every screen
// pixel samples a texel centre, so the cut is invisible. Rendered larger, the filter has nothing to blend with
// across a tile border: the outer half texel of every tile is flat and the picture steps from one tile's last
// texel to the next tile's first one, a visible grid.
//
// swv_gfx_stitch_build makes, for every tile, a copy with a one-texel border taken from the tiles that lie next
// to it in the picture (found by position; the tile's own edge texel where there is none). Drawn with texture
// coordinates 1/(w+2) .. (w+1)/(w+2), the filter then sees the true neighbour across each border and the
// mosaic samples like one texture. Pictures can also continue each other: an event CG has holes where the
// faces are, and each face is a picture of its own (one per expression) set into the hole. The tiles of such
// other pictures are passed as "backdrop" tiles: they lend their texels where both the edge texel and the
// lent texel are opaque (a transparent edge keeps the clamp, so that nothing shows through a soft edge twice).
// Which pictures are on screen changes all the time (lip movement), so the border texels that have no
// neighbour in the picture itself are remembered and swv_gfx_stitch_refresh redoes only those.
// Texels stay palette indices (GX CI8, 8x4 blocks), so the game's own palettes, TEV setup and blending apply.
#include "bridge.hpp"
#include "swv/gfx.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <vector>

namespace swv::gfx {
namespace {

struct OpenTexel {  // a border texel without a neighbour in the picture itself
  s16 x, y;         // -1 .. w, -1 .. h
};
struct Block {
  std::vector<const unsigned char*> images;  // one per tile of the picture, nullptr = no stitched copy
  std::vector<std::vector<OpenTexel>> open;  // per tile
  std::vector<u32> sizes;                    // per tile: w << 16 | h it was built with
  unsigned char* texels = nullptr;
  u32 bytes = 0;
};
struct Retired {
  Block* block;
  unsigned frame;
};
std::mutex s_stitchMutex;
std::vector<Retired> s_retired;

inline u32 ci8_offset(u32 x, u32 y, u32 blocksPerRow) {
  return (((x >> 3) + (y >> 2) * blocksPerRow) << 5) + (x & 7) + ((y & 3) << 3);
}
inline u32 ci8_size(u32 w, u32 h) { return ((w + 7) >> 3) * ((h + 3) >> 2) * 32; }

bool usable(const swv_stitch_tile& t) {
  return t.group >= 0 && t.data && t.w >= 4 && t.h >= 4 && t.w <= 1022 && t.h <= 1022 && t.sx + t.w <= t.sw &&
         t.x0 != t.x1 && t.y0 != t.y1;
}
// Texel (x, y) of the tile: the tile is the part at (sx, sy) of an image sw texels wide.
inline unsigned char texel(const swv_stitch_tile& t, u32 x, u32 y) {
  return t.data[ci8_offset(t.sx + x, t.sy + y, (t.sw + 7u) >> 3)];
}

struct Box {
  float x0, y0, x1, y1;  // ordered
};
Box box_of(const swv_stitch_tile& t) {
  return {std::min(t.x0, t.x1), std::min(t.y0, t.y1), std::max(t.x0, t.x1), std::max(t.y0, t.y1)};
}

// A tile can be a part of its rectangle: a triangle fan round its first corner (the game's strips). It only shows,
// and lends, the texels inside.
bool in_polygon(const swv_stitch_tile& t, float px, float py) {
  if (!t.poly || t.npoly < 3) {
    return true;
  }
  const float* o = t.poly;
  for (int i = 1; i + 1 < t.npoly; ++i) {
    const float* a = t.poly + 2 * i;
    const float* b = a + 2;
    const float c0 = (a[0] - o[0]) * (py - o[1]) - (a[1] - o[1]) * (px - o[0]);
    const float c1 = (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
    const float c2 = (o[0] - b[0]) * (py - b[1]) - (o[1] - b[1]) * (px - b[0]);
    if ((c0 >= 0.0f && c1 >= 0.0f && c2 >= 0.0f) || (c0 <= 0.0f && c1 <= 0.0f && c2 <= 0.0f)) {
      return true;
    }
  }
  return false;
}

// The tiles (own or backdrop, as asked) that reach into the one-texel surround of tile i.
void tiles_near(const swv_stitch_tile* tiles, const Box* boxes, int n, int i, bool backdrop, std::vector<int>& out) {
  const swv_stitch_tile& t = tiles[i];
  const Box& b = boxes[i];
  const float mx = std::fabs((t.x1 - t.x0) / t.w), my = std::fabs((t.y1 - t.y0) / t.h);
  out.clear();
  for (int j = 0; j < n; ++j) {
    const Box& o = boxes[j];
    if (j != i && (tiles[j].backdrop != 0) == backdrop && usable(tiles[j]) && o.x0 < b.x1 + mx &&
        o.x1 > b.x0 - mx && o.y0 < b.y1 + my && o.y1 > b.y0 - my) {
      out.push_back(j);
    }
  }
}

// The texel of one of the tiles `near` that lies at picture position (px, py), if that tile continues tile
// `self` there: same palette group, same texel pitch and orientation, texel grids aligned. `out` holds the tile's
// own edge texel on entry. A backdrop tile only counts where both texels are opaque.
bool neighbour_texel(const swv_stitch_tile* tiles, const Box* boxes, const std::vector<int>& near, int self,
                     int& hint, float px, float py, unsigned char& out) {
  const swv_stitch_tile& s = tiles[self];
  const float pitchX = (s.x1 - s.x0) / s.w, pitchY = (s.y1 - s.y0) / s.h;
  const bool ownOpaque = s.opaque && s.opaque[out];
  const auto test = [&](int j) {
    const Box& b = boxes[j];
    if (!(px > b.x0 && px < b.x1 && py > b.y0 && py < b.y1)) {
      return false;
    }
    const swv_stitch_tile& t = tiles[j];
    const bool across = t.backdrop != s.backdrop;  // from the other picture
    if (t.group != s.group || (across && (!ownOpaque || !t.opaque)) || !in_polygon(t, px, py)) {
      return false;
    }
    const float jx = (t.x1 - t.x0) / t.w, jy = (t.y1 - t.y0) / t.h;
    if (std::fabs(jx - pitchX) > 1e-3f * std::fabs(pitchX) || std::fabs(jy - pitchY) > 1e-3f * std::fabs(pitchY)) {
      return false;
    }
    const float tx = (px - t.x0) / jx, ty = (py - t.y0) / jy;
    if (!(tx > 0.0f && tx < t.w && ty > 0.0f && ty < t.h)) {
      return false;
    }
    const float fx = tx - std::floor(tx), fy = ty - std::floor(ty);
    if (std::fabs(fx - 0.5f) > 0.05f || std::fabs(fy - 0.5f) > 0.05f) {
      return false;  // the grids are offset against each other: not a continuation
    }
    const unsigned char v = texel(t, static_cast<u32>(tx), static_cast<u32>(ty));
    if (across && !t.opaque[v]) {
      return false;
    }
    out = v;
    hint = j;
    return true;
  };
  if (hint >= 0 && test(hint)) {  // the tile that served the previous texel of this border
    return true;
  }
  for (const int j : near) {
    if (j != hint && test(j)) {
      return true;
    }
  }
  return false;
}

inline unsigned char edge_texel(const swv_stitch_tile& t, int x, int y) {
  const int cx = x < 0 ? 0 : x >= static_cast<int>(t.w) ? t.w - 1 : x;
  const int cy = y < 0 ? 0 : y >= static_cast<int>(t.h) ? t.h - 1 : y;
  return texel(t, static_cast<u32>(cx), static_cast<u32>(cy));
}

// The border texels of tile i that the picture itself does not provide: from the backdrop, else the clamp.
void fill_open(const swv_stitch_tile* tiles, const Box* boxes, int n, int i, const std::vector<OpenTexel>& open,
               unsigned char* img, std::vector<int>& near) {
  if (open.empty()) {
    return;
  }
  const swv_stitch_tile& t = tiles[i];
  const u32 dstRow = (t.w + 2u + 7u) >> 3;
  const float pitchX = (t.x1 - t.x0) / t.w, pitchY = (t.y1 - t.y0) / t.h;
  tiles_near(tiles, boxes, n, i, true, near);
  int hint = -1;
  for (const OpenTexel& o : open) {
    unsigned char v = edge_texel(t, o.x, o.y);
    if (!near.empty()) {
      neighbour_texel(tiles, boxes, near, i, hint, t.x0 + (o.x + 0.5f) * pitchX, t.y0 + (o.y + 0.5f) * pitchY, v);
    }
    img[ci8_offset(static_cast<u32>(o.x + 1), static_cast<u32>(o.y + 1), dstRow)] = v;
  }
}

std::vector<Box> boxes_of(const swv_stitch_tile* tiles, int n) {
  std::vector<Box> boxes(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) {
    boxes[static_cast<size_t>(i)] = box_of(tiles[i]);
  }
  return boxes;
}

void purge_locked() {
  const unsigned now = g_stats.frames;
  for (auto it = s_retired.begin(); it != s_retired.end();) {
    if (now - it->frame >= 3) {  // prim lists that referenced the images have long been drawn
      std::free(it->block->texels);
      delete it->block;
      it = s_retired.erase(it);
    } else {
      ++it;
    }
  }
}

void trace(const char* what, int n, const Block& block, std::chrono::steady_clock::time_point t0) {
  if (trace_gx()) {  // SWV_TRACE=gx
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    log("stitch %s: %d tiles (%zu of the picture, %u bytes of copies) in %.2f ms, frame %u", what, n,
        block.images.size(), block.bytes, ms, g_stats.frames);
  }
}

}  // namespace
}  // namespace swv::gfx

using namespace swv::gfx;

// Stitched tiles are for pictures rendered larger than on the Wii; at 640x480 the game's own tiles are drawn, so
// that picture stays what the console shows. SWV_TILE_STITCH=0 turns the copies off at every resolution.
extern "C" int swv_gfx_stitch_enabled(void) {
  static const bool off = [] {
    const char* v = std::getenv("SWV_TILE_STITCH");
    return v && v[0] == '0';
  }();
  if (off) {
    return 0;
  }
  u32 w = 0, h = 0;
  AuroraGetRenderSize(&w, &h);
  return w > 640 || h > 480;
}

extern "C" unsigned swv_gfx_stitch_frame(void) { return g_stats.frames; }

extern "C" void* swv_gfx_stitch_build(const swv_stitch_tile* tiles, int n) {
  if (!tiles || n <= 0) {
    return nullptr;
  }
  const auto t0 = std::chrono::steady_clock::now();
  int own = 0;  // the picture's tiles come first
  while (own < n && !tiles[own].backdrop) {
    ++own;
  }
  u32 total = 0;
  for (int i = 0; i < own; ++i) {
    if (usable(tiles[i])) {
      total += ci8_size(tiles[i].w + 2u, tiles[i].h + 2u);
    }
  }
  if (total == 0) {
    return nullptr;
  }
  auto* block = new Block;
  block->texels = static_cast<unsigned char*>(std::calloc(total, 1));
  if (!block->texels) {
    delete block;
    return nullptr;
  }
  block->bytes = total;
  block->images.assign(static_cast<size_t>(own), nullptr);
  block->open.resize(static_cast<size_t>(own));
  block->sizes.assign(static_cast<size_t>(own), 0);
  const std::vector<Box> boxes = boxes_of(tiles, n);
  std::vector<int> near;
  u32 at = 0;
  for (int i = 0; i < own; ++i) {
    const swv_stitch_tile& t = tiles[i];
    if (!usable(t)) {
      continue;
    }
    unsigned char* img = block->texels + at;
    at += ci8_size(t.w + 2u, t.h + 2u);
    block->images[static_cast<size_t>(i)] = img;
    block->sizes[static_cast<size_t>(i)] = static_cast<u32>(t.w) << 16 | t.h;
    std::vector<OpenTexel>& open = block->open[static_cast<size_t>(i)];
    const u32 dstRow = (t.w + 2u + 7u) >> 3;
    const float pitchX = (t.x1 - t.x0) / t.w, pitchY = (t.y1 - t.y0) / t.h;
    const int w = t.w, h = t.h;
    for (int y = 0; y < h; ++y) {  // the tile itself
      for (int x = 0; x < w; ++x) {
        img[ci8_offset(static_cast<u32>(x + 1), static_cast<u32>(y + 1), dstRow)] =
            texel(t, static_cast<u32>(x), static_cast<u32>(y));
      }
    }
    tiles_near(tiles, boxes.data(), n, i, false, near);
    int hint = -1;
    const auto border = [&](int x, int y) {
      unsigned char v = edge_texel(t, x, y);
      if (neighbour_texel(tiles, boxes.data(), near, i, hint, t.x0 + (x + 0.5f) * pitchX,
                          t.y0 + (y + 0.5f) * pitchY, v)) {
        img[ci8_offset(static_cast<u32>(x + 1), static_cast<u32>(y + 1), dstRow)] = v;
      } else {
        open.push_back({static_cast<s16>(x), static_cast<s16>(y)});
      }
    };
    for (int x = -1; x <= w; ++x) {
      border(x, -1);
    }
    for (int x = -1; x <= w; ++x) {
      border(x, h);
    }
    for (int y = 0; y < h; ++y) {
      border(-1, y);
    }
    for (int y = 0; y < h; ++y) {
      border(w, y);
    }
    fill_open(tiles, boxes.data(), n, i, open, img, near);
  }
  swv_gfx_invalidate_range(block->texels, block->bytes);  // the allocator may have handed out a known address
  trace("build", n, *block, t0);
  std::lock_guard lk(s_stitchMutex);
  purge_locked();
  return block;
}

// The backdrop changed: redo the border texels that depend on it. `tiles` as for the build (the same picture
// tiles in the same order, then the backdrop tiles of now). Returns 0 if the picture's tiles are not the ones
// the copies were built from (build again).
extern "C" int swv_gfx_stitch_refresh(void* handle, const swv_stitch_tile* tiles, int n) {
  auto* block = static_cast<Block*>(handle);
  if (!block || !tiles || n <= 0) {
    return 0;
  }
  const auto t0 = std::chrono::steady_clock::now();
  int own = 0;
  while (own < n && !tiles[own].backdrop) {
    ++own;
  }
  if (static_cast<size_t>(own) != block->images.size()) {
    return 0;
  }
  for (int i = 0; i < own; ++i) {
    const u32 size = usable(tiles[i]) ? static_cast<u32>(tiles[i].w) << 16 | tiles[i].h : 0;
    if (size != block->sizes[static_cast<size_t>(i)]) {
      return 0;
    }
  }
  const std::vector<Box> boxes = boxes_of(tiles, n);
  std::vector<int> near;
  for (int i = 0; i < own; ++i) {
    if (block->images[static_cast<size_t>(i)]) {
      fill_open(tiles, boxes.data(), n, i, block->open[static_cast<size_t>(i)],
                const_cast<unsigned char*>(block->images[static_cast<size_t>(i)]), near);
    }
  }
  swv_gfx_invalidate_range(block->texels, block->bytes);
  trace("refresh", n, *block, t0);
  return 1;
}

extern "C" const unsigned char* const* swv_gfx_stitch_images(void* handle) {
  return handle ? static_cast<Block*>(handle)->images.data() : nullptr;
}

extern "C" void swv_gfx_stitch_free(void* handle) {
  if (!handle) {
    return;
  }
  std::lock_guard lk(s_stitchMutex);
  purge_locked();
  s_retired.push_back({static_cast<Block*>(handle), g_stats.frames});
}
