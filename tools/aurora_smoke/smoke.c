/*
 * aurora i686 smoke test.
 *
 * Opens an aurora window (or runs on the Null backend with --null), draws a
 * colour-cycling clear plus one GX triangle, polls PAD and KPAD (WPAD), and
 * exits after N frames (default 300, --frames N; 0 = run until closed).
 *
 * Exit code 0 means aurora initialized, at least one frame was submitted, and
 * shutdown completed.
 */
#include <aurora/aurora.h>
#include <aurora/event.h>
#include <aurora/main.h>
#include <dolphin/gx.h>
#include <dolphin/mtx.h>
#include <dolphin/os.h>
#include <dolphin/pad.h>
#include <dolphin/vi.h>
#include <revolution/kpad.h>
#include <revolution/wpad.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef SMOKE_ALLOW_64BIT
_Static_assert(sizeof(void*) == 4, "smoke test must be built as 32-bit");
#endif

static void log_callback(AuroraLogLevel level, const char* module, const char* message, unsigned int len) {
  static const char* names[] = {"DEBUG", "INFO", "WARNING", "ERROR", "FATAL"};
  FILE* out = level >= LOG_ERROR ? stderr : stdout;
  fprintf(out, "[%s: %s] %.*s\n", names[level], module, (int)len, message);
  if (level == LOG_FATAL) {
    fflush(out);
    abort();
  }
}

static const char* backend_name(AuroraBackend b) {
  switch (b) {
  case BACKEND_D3D11: return "D3D11";
  case BACKEND_D3D12: return "D3D12";
  case BACKEND_METAL: return "Metal";
  case BACKEND_VULKAN: return "Vulkan";
  case BACKEND_OPENGL: return "OpenGL";
  case BACKEND_OPENGLES: return "OpenGLES";
  case BACKEND_WEBGPU: return "WebGPU";
  case BACKEND_NULL: return "Null";
  default: return "Auto";
  }
}

static void setup_gx(void) {
  Mtx44 proj;
  Mtx view;
  C_MTXOrtho(proj, 0.f, 480.f, 0.f, 640.f, 0.f, 1.f);
  GXSetProjection(proj, GX_ORTHOGRAPHIC);
  C_MTXIdentity(view);
  GXLoadPosMtxImm(view, GX_PNMTX0);
  GXSetCurrentMtx(GX_PNMTX0);

  GXClearVtxDesc();
  GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
  GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
  GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
  GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

  GXSetNumChans(1);
  GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
  GXSetNumTexGens(0);
  GXSetNumTevStages(1);
  GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
  GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
  GXSetCullMode(GX_CULL_NONE);
  GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
}

static void draw(unsigned frame) {
  const u8 c = (u8)(frame & 0xFF);
  GXSetCopyClear((GXColor){c / 4, 0, (u8)(100 + c / 4), 255}, GX_MAX_Z24);
  GXSetViewport(0.f, 0.f, 640.f, 480.f, 0.f, 1.f);
  setup_gx();
  GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
  GXPosition3f32(320.f, 60.f, 0.f);
  GXColor4u8(255, 0, 0, 255);
  GXPosition3f32(540.f, 420.f, 0.f);
  GXColor4u8(0, 255, 0, 255);
  GXPosition3f32(100.f, 420.f, 0.f);
  GXColor4u8(0, 0, 255, 255);
  GXEnd();
}

int main(int argc, char* argv[]) {
  unsigned maxFrames = 300;
  AuroraBackend backend = BACKEND_AUTO;
  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
      maxFrames = (unsigned)strtoul(argv[++i], NULL, 10);
    } else if (strcmp(argv[i], "--null") == 0) {
      backend = BACKEND_NULL;
    } else if (strcmp(argv[i], "--vulkan") == 0) {
      backend = BACKEND_VULKAN;
    }
  }

  const AuroraConfig config = {
      .appName = "aurora_smoke",
      .desiredBackend = backend,
      .logCallback = &log_callback,
      .logLevel = LOG_INFO,
      .vsync = true,
      .windowWidth = 640,
      .windowHeight = 480,
  };
  AuroraInfo info = aurora_initialize(argc, argv, &config);
  printf("smoke: sizeof(void*)=%u backend=%s window=%ux%u fb=%ux%u\n", (unsigned)sizeof(void*),
         backend_name(info.backend), info.windowSize.width, info.windowSize.height, info.windowSize.fb_width,
         info.windowSize.fb_height);

  /* aurora does not call GXInit itself; like a Wii game, the app must. Without
   * it the TEV/swap-table state is zeroed and everything renders black. */
  static u8 gxFifo[256 * 1024] __attribute__((aligned(32)));
  GXInit(gxFifo, sizeof(gxFifo));
  VIInit();
  PADInit();
  WPADInit();
  KPADInit();

  bool exiting = false;
  bool paused = false;
  unsigned frames = 0;
  const OSTime start = OSGetTime();
  while (!exiting) {
    const AuroraEvent* event = aurora_update();
    while (event != NULL && event->type != AURORA_NONE) {
      switch (event->type) {
      case AURORA_EXIT: exiting = true; break;
      case AURORA_PAUSED: paused = true; break;
      case AURORA_UNPAUSED: paused = false; break;
      default: break;
      }
      ++event;
    }
    if (exiting || paused || !aurora_begin_frame()) {
      continue;
    }

    PADStatus pads[PAD_MAX_CONTROLLERS];
    PADRead(pads);
    KPADStatus kpad;
    const s32 nk = KPADRead(0, &kpad, 1);
    if (frames % 60 == 0) {
      printf("smoke: frame %u pad0 err=%d buttons=%04x kpad0 n=%d\n", frames, pads[0].err, pads[0].button, nk);
    }

    draw(frames);
    aurora_end_frame();
    if (++frames == maxFrames && maxFrames != 0) {
      exiting = true;
    }
  }
  const OSTime elapsed = OSGetTime() - start;
  printf("smoke: %u frames in %llu ms\n", frames, (unsigned long long)OSTicksToMilliseconds(elapsed));

  aurora_shutdown();
  printf("smoke: OK\n");
  return frames > 0 ? 0 : 1;
}
