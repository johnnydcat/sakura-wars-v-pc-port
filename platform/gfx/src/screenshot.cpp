// Screenshots (swv/gfx.h: swv_gfx_screenshot). Portable: no X11, no external program.
//
// The picture is the EFB at the moment the game copies it to the XFB (GXCopyDisp), i.e. the frame that is then
// presented, at the internal render resolution (N x 640x480, see update_render_scale in vi.cpp) and without the
// window's letterbox bars. aurora reads the colour target back asynchronously (AuroraReadbackCaptureColor: a
// texture -> buffer copy on the render worker, delivered a few frames later); the PNG is encoded and written on
// a helper thread so a screenshot does not stall the frame it is taken in.
#include "bridge.hpp"
#include "swv/gfx.h"
#include "swv/u8path.h"

#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
#include "../third_party/stb/stb_image_write.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace swv::gfx {
namespace {
// stbi_write_png with a UTF-8 file name (swv/u8path.h: Windows opens it with the wide functions)
int write_png_file(const std::string& path, int w, int h, const u8* rgb) {
  FILE* f = swv::upath::fopen(path, "wb");
  if (!f) {
    return 0;
  }
  const int ok = stbi_write_png_to_func([](void* ctx, void* data, int size) {
    std::fwrite(data, 1, static_cast<size_t>(size), static_cast<FILE*>(ctx));
  }, f, w, h, 3, rgb, w * 3);
  return std::fclose(f) == 0 && ok;
}

struct Shot {
  std::vector<std::string> paths;
  AuroraReadbackStream stream = 0;
  u64 key = 0;
  u32 w = 0, h = 0;
  unsigned polls = 0;
};
// GX thread only
std::vector<std::string> s_requests;  // waiting for the next GXCopyDisp
unsigned s_requestAge = 0;            // presented frames the oldest request has waited
std::vector<Shot> s_pending;          // captured, waiting for the GPU readback
bool s_capturedThisFrame = false;     // s_pending.back() was captured in the frame being built
u64 s_nextKey = 1;
std::atomic<int> s_encoding{0};       // PNGs being written by helper threads

bool capture_into(Shot& shot) {
  shot.stream = AuroraReadbackCreateStream();
  shot.key = s_nextKey++;
  shot.polls = 0;
  if (shot.stream == 0 || !AuroraReadbackCaptureColor(shot.stream, shot.key, &shot.w, &shot.h) || shot.w == 0 ||
      shot.h == 0) {
    if (shot.stream != 0) {
      AuroraReadbackDestroyStream(shot.stream);
      shot.stream = 0;
    }
    return false;
  }
  return true;
}

void write_png_async(std::vector<std::string> paths, std::unique_ptr<u8[]> rgba, u32 w, u32 h) {
  ++s_encoding;
  std::thread([paths = std::move(paths), rgba = std::move(rgba), w, h] {
    // RGBA -> RGB in place (the EFB's alpha channel is the game's working alpha, not coverage)
    u8* p = rgba.get();
    for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; ++i) {
      p[i * 3 + 0] = p[i * 4 + 0];
      p[i * 3 + 1] = p[i * 4 + 1];
      p[i * 3 + 2] = p[i * 4 + 2];
    }
    for (const std::string& path : paths) {
      const int ok = write_png_file(path, static_cast<int>(w), static_cast<int>(h), p);
      std::fprintf(stderr, "[swv_gfx] screenshot %s (%ux%u) %s\n", path.c_str(), w, h, ok ? "ok" : "FAILED");
    }
    --s_encoding;
  }).detach();
}
} // namespace

// An RGBA8 picture as an RGB PNG, written now (the start-up text check's card, text_test.cpp).
bool shot_write_png(const char* path, const u8* rgba, u32 w, u32 h) {
  std::vector<u8> rgb(static_cast<size_t>(w) * h * 3);
  for (size_t i = 0, n = static_cast<size_t>(w) * h; i < n; ++i) {
    rgb[i * 3 + 0] = rgba[i * 4 + 0];
    rgb[i * 3 + 1] = rgba[i * 4 + 1];
    rgb[i * 3 + 2] = rgba[i * 4 + 2];
  }
  return write_png_file(path, static_cast<int>(w), static_cast<int>(h), rgb.data()) != 0;
}

// GXCopyDisp (and VISetBlack's black frame): the EFB now holds the picture that will be presented.
void shot_capture() {
  if (s_requests.empty() && !s_capturedThisFrame) {
    return;
  }
  if (!on_gx_thread() || !frame_open() || vtx_in_display_list()) {
    return;
  }
  if (s_capturedThisFrame) {
    // a second copy in the same frame replaces the first: the later one is what the screen shows
    Shot& shot = s_pending.back();
    AuroraReadbackDestroyStream(shot.stream);
    for (auto& p : s_requests) {
      shot.paths.push_back(std::move(p));
    }
    s_requests.clear();
    if (!capture_into(shot)) {
      log("screenshot: capture failed");
      s_pending.pop_back();
      s_capturedThisFrame = false;
    }
    return;
  }
  Shot shot;
  shot.paths = std::move(s_requests);
  s_requests.clear();
  s_requestAge = 0;
  if (!capture_into(shot)) {
    log("screenshot: the colour target cannot be read back on this backend (%zu request(s) dropped)",
        shot.paths.size());
    return;
  }
  s_pending.push_back(std::move(shot));
  s_capturedThisFrame = true;
}

// Once per presented frame (GX thread): collect finished readbacks.
void shot_frame_presented() {
  s_capturedThisFrame = false;
  if (!s_requests.empty() && ++s_requestAge > 600) {
    log("screenshot: no GXCopyDisp in 600 frames (%zu request(s) dropped)", s_requests.size());
    s_requests.clear();
    s_requestAge = 0;
  }
  for (size_t i = 0; i < s_pending.size();) {
    Shot& shot = s_pending[i];
    const u32 bytes = shot.w * shot.h * 4;
    std::unique_ptr<u8[]> buf(new u8[bytes]);
    AuroraReadbackDest out{shot.key, buf.get(), bytes, GX_FALSE};
    if (AuroraReadbackGet(shot.stream, &out, 1) && out.found) {
      write_png_async(std::move(shot.paths), std::move(buf), shot.w, shot.h);
    } else if (++shot.polls <= 600) {
      ++i;
      continue;
    } else {
      log("screenshot: readback did not arrive (%s)", shot.paths.empty() ? "" : shot.paths[0].c_str());
    }
    AuroraReadbackDestroyStream(shot.stream);
    s_pending.erase(s_pending.begin() + static_cast<std::ptrdiff_t>(i));
  }
}
} // namespace swv::gfx

using namespace swv::gfx;

extern "C" int swv_gfx_screenshot(const char* path) {
  if (path == nullptr || !*path || !on_gx_thread()) {
    return -1;
  }
  s_requests.emplace_back(path);
  return 0;
}

extern "C" int swv_gfx_screenshots_pending(void) {
  return static_cast<int>(s_requests.size() + s_pending.size()) + s_encoding.load();
}
