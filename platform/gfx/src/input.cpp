// Input: KPAD/WPAD with the game's ABI on top of aurora's emulated Wii Remotes (SDL gamepads + keyboard).
//
// * KPADStatus: the game's is 0xB0 bytes (2009 KPAD: the extension union has a 0x50-byte balance-board
//   member), aurora's 0x84. Same offsets up to 0x84; the bridge reads into a temporary aurora array,
//   copies 0x84 bytes per sample and zeroes the rest.
// * KPADReadEx (chan, buf, count, &err) is missing in aurora; KPADSetControlDpdCallback and the stick
//   cross-clamp switches too.
// * Device policy (what the game sees in KPADStatus.dev_type): the game maps all three layouts
//   (IzPadServer_MapButtons, text_8037F9D0.c). With an SDL gamepad on channel 0 the remote is reported with
//   a Classic Controller (aurora's default gamepad bindings cover the whole classic layout: face buttons,
//   ZL/ZR on the shoulders, L/R on the triggers, both sticks). Keyboard-only: Wii Remote + Nunchuk (aurora's
//   keyboard bindings: arrows = D-pad, Space = A, WASD = stick, LShift = Z, E = C, Enter = +, Tab = -,
//   Backspace = HOME, 1/2; this bridge adds X = B, which aurora binds only to the right mouse button).
//   SWV_WPAD_DEVICE=core|nunchuk|classic forces one.
#include "bridge.hpp"

#include <atomic>

#include <SDL3/SDL_keyboard.h>

#include <cstdlib>
#include <cstdio>
#include <cstring>

namespace {
constexpr u32 kGameKpadSize = 0xB0;
constexpr u32 kAuroraKpadSize = sizeof(KPADStatus);
static_assert(sizeof(KPADStatus) == 0x84, "aurora KPADStatus layout changed");

KPADControlDpdCallback s_dpdCb[4];
bool s_crossClamp = false;
int s_forcedDevice = -2;  // -2: not read yet, -1: auto
u32 s_lastDevice[4] = {0xFF, 0xFF, 0xFF, 0xFF};
u32 s_overlayHold[4];

int forced_device() {
  if (s_forcedDevice == -2) {
    s_forcedDevice = -1;
    if (const char* e = std::getenv("SWV_WPAD_DEVICE")) {
      if (!std::strcmp(e, "core")) {
        s_forcedDevice = WPAD_DEV_CORE;
      } else if (!std::strcmp(e, "nunchuk") || !std::strcmp(e, "fs")) {
        s_forcedDevice = WPAD_DEV_FREESTYLE;
      } else if (!std::strcmp(e, "classic")) {
        s_forcedDevice = WPAD_DEV_CLASSIC;
      }
    }
  }
  return s_forcedDevice;
}

void apply_device_policy(s32 chan) {
  if (chan != 0) {
    return;
  }
  int dev = forced_device();
  if (dev < 0) {
    dev = PADCount() > 0 ? WPAD_DEV_CLASSIC : WPAD_DEV_FREESTYLE;
  }
  if (s_lastDevice[chan] != static_cast<u32>(dev)) {
    s_lastDevice[chan] = dev;
    aurora_wpad_set_device(chan, dev);
  }
}

std::atomic<u32> s_inject{0};  // swv_input_inject (boot --input): scripted buttons for automated runs
// swv_input_inject_stick (dev --autobattle): Nunchuk stick override on channel 0, x/y in [-1, 1]
std::atomic<bool> s_stickOn{false};
std::atomic<float> s_stickX{0.f}, s_stickY{0.f};

// Extra keyboard buttons for the remote (chan 0, core/nunchuk only).
u32 keyboard_overlay() {
  u32 hold = s_inject.load(std::memory_order_relaxed);
  const bool* keys = SDL_GetKeyboardState(nullptr);
  if (keys == nullptr) {
    return hold;
  }
  if (keys[SDL_SCANCODE_X]) {
    hold |= WPAD_BUTTON_B;
  }
  return hold;
}

void convert(s32 chan, u8* gameBuf, const KPADStatus* src, s32 n) {
  u32 overlay = 0;
  if (chan == 0) {
    overlay = keyboard_overlay();
  }
  for (s32 i = 0; i < n; ++i) {
    u8* dst = gameBuf + i * kGameKpadSize;
    std::memcpy(dst, &src[i], kAuroraKpadSize);
    std::memset(dst + kAuroraKpadSize, 0, kGameKpadSize - kAuroraKpadSize);
    if (chan == 0 && s_stickOn.load(std::memory_order_relaxed)) {
      auto* k = reinterpret_cast<KPADStatus*>(dst);
      if (k->dev_type == WPAD_DEV_FREESTYLE) {
        k->ex_status.fs.stick.x = s_stickX.load(std::memory_order_relaxed);
        k->ex_status.fs.stick.y = s_stickY.load(std::memory_order_relaxed);
      }
    }
    if (overlay || s_overlayHold[chan]) {
      auto* k = reinterpret_cast<KPADStatus*>(dst);
      if (k->dev_type != WPAD_DEV_CLASSIC) {
        const u32 prev = s_overlayHold[chan];
        k->hold |= overlay;
        // samples are newest first: edges belong to the newest one only
        if (i == 0) {
          k->trig |= overlay & ~prev;
          k->release |= prev & ~overlay;
        }
      }
    }
  }
  if (chan == 0) {
    s_overlayHold[chan] = overlay;
  }
}

s32 read_common(s32 chan, void* samples, u32 count, s32* err) {
  apply_device_policy(chan);
  if (count == 0) {
    if (err) {
      *err = 0;
    }
    return 0;
  }
  KPADStatus tmp[16];
  const u32 n0 = count < 16 ? count : 16;
  const s32 n = KPADRead(chan, tmp, n0);
  static const bool s_trace = [] {
    const char* t = std::getenv("SWV_TRACE");
    return t && (std::strstr(t, "input") || std::strstr(t, "all"));
  }();
  if (s_trace && chan == 0) {
    static u32 s_lastHold = ~0u;
    const u32 inj = s_inject.load(std::memory_order_relaxed);
    const u32 hold = n > 0 ? tmp[0].hold : 0;
    if ((hold | inj) != s_lastHold) {
      std::fprintf(stderr, "[input] KPADRead chan0 n=%d dev=%d hold=%04x inject=%04x\n", n, n > 0 ? tmp[0].dev_type : -1,
                   hold, inj);
      s_lastHold = hold | inj;
    }
  }
  if (n > 0) {
    convert(chan, static_cast<u8*>(samples), tmp, n);
  }
  if (err) {
    u32 type;
    if (n > 0) {
      *err = 0;  // KPAD_READ_ERR_NONE
    } else if (WPADProbe(chan, &type) == WPAD_ERR_NO_CONTROLLER) {
      *err = -2;  // KPAD_READ_ERR_NO_CONTROLLER
    } else {
      *err = -1;  // KPAD_READ_ERR_NO_DATA
    }
  }
  return n > 0 ? n : 0;
}
} // namespace

// Boot (--input): hold these Wii Remote buttons on channel 0 until the next call (0 = release).
extern "C" void swv_input_inject(unsigned hold_mask) { s_inject.store(hold_mask, std::memory_order_relaxed); }
// Dev (--autobattle): override the Nunchuk stick on channel 0 (active = 0 gives the real stick back).
extern "C" void swv_input_inject_stick(int active, float x, float y) {
  s_stickX.store(x, std::memory_order_relaxed);
  s_stickY.store(y, std::memory_order_relaxed);
  s_stickOn.store(active != 0, std::memory_order_relaxed);
}

// ---- KPAD
SWV_GAME(void, KPADInit, (void)) {
  KPADInit();
  apply_device_policy(0);
}
SWV_GAME(void, KPADReset, (void)) { KPADReset(); }
SWV_GAME(s32, KPADRead, (s32 chan, void* samples, u32 count)) { return read_common(chan, samples, count, nullptr); }
SWV_GAME(s32, KPADReadEx, (s32 chan, void* samples, u32 count, s32* err)) {
  return read_common(chan, samples, count, err);
}
SWV_GAME(void, KPADSetControlDpdCallback, (s32 chan, KPADControlDpdCallback cb)) {
  if (chan >= 0 && chan < 4) {
    s_dpdCb[chan] = cb;
  }
}
SWV_GAME(void, KPADEnableDPD, (s32 chan)) {
  KPADEnableDPD(chan);
  if (chan >= 0 && chan < 4 && s_dpdCb[chan]) {
    s_dpdCb[chan](chan, 1);  // KPAD_STATE_CTRL_DPD_FINISHED: aurora's pointer is ready at once
  }
}
SWV_GAME(void, KPADDisableDPD, (s32 chan)) {
  KPADDisableDPD(chan);
  if (chan >= 0 && chan < 4 && s_dpdCb[chan]) {
    s_dpdCb[chan](chan, 1);
  }
}
SWV_GAME(void, KPADEnableStickCrossClamp, (void)) { s_crossClamp = true; }
SWV_GAME(void, KPADDisableStickCrossClamp, (void)) { s_crossClamp = false; }
SWV_GAME(void, KPADSetFSStickClamp, (s8 min, s8 max)) { KPADSetFSStickClamp(min, max); }
SWV_GAME(void, KPADSetPosParam, (s32 chan, f32 r, f32 s)) { KPADSetPosParam(chan, r, s); }
SWV_GAME(void, KPADSetHoriParam, (s32 chan, f32 r, f32 s)) { KPADSetHoriParam(chan, r, s); }
SWV_GAME(void, KPADSetDistParam, (s32 chan, f32 r, f32 s)) { KPADSetDistParam(chan, r, s); }
SWV_GAME(void, KPADSetAccParam, (s32 chan, f32 r, f32 s)) { KPADSetAccParam(chan, r, s); }
SWV_GAME(void, KPADSetBtnRepeat, (s32 chan, f32 d, f32 p)) { KPADSetBtnRepeat(chan, d, p); }
SWV_GAME(void, KPADSetSensorHeight, (s32 chan, f32 h)) { KPADSetSensorHeight(chan, h); }
SWV_GAME(void, KPADDisableAimingMode, (s32 chan)) { KPADDisableAimingMode(chan); }

// ---- WPAD (same ABI as aurora's)
SWV_GAME(void, WPADInit, (void)) { WPADInit(); }
SWV_GAME(s32, WPADGetStatus, (void)) { return WPADGetStatus(); }
SWV_GAME(s32, WPADProbe, (s32 chan, u32* type)) { return WPADProbe(chan, type); }
SWV_GAME(void, WPADDisconnect, (s32 chan)) { WPADDisconnect(chan); }
SWV_GAME(void, WPADControlMotor, (s32 chan, u32 cmd)) { WPADControlMotor(chan, cmd); }
SWV_GAME(void, WPADEnableMotor, (BOOL en)) { WPADEnableMotor(en); }
SWV_GAME(BOOL, WPADIsMotorEnabled, (void)) { return WPADIsMotorEnabled(); }
SWV_GAME(u32, WPADGetWorkMemorySize, (void)) { return WPADGetWorkMemorySize(); }
SWV_GAME(void, WPADRegisterAllocator, (WPADAlloc a, WPADFree f)) { WPADRegisterAllocator(a, f); }
SWV_GAME(BOOL, WPADIsSpeakerEnabled, (s32 chan)) { return WPADIsSpeakerEnabled(chan); }
SWV_GAME(s32, WPADControlSpeaker, (s32 chan, u32 cmd, WPADCallback cb)) { return WPADControlSpeaker(chan, cmd, cb); }
SWV_GAME(BOOL, WPADCanSendStreamData, (s32 chan)) { return WPADCanSendStreamData(chan); }
SWV_GAME(s32, WPADSendStreamData, (s32 chan, void* data, u16 len)) { return WPADSendStreamData(chan, data, len); }
SWV_GAME(u8, WPADGetSpeakerVolume, (void)) { return WPADGetSpeakerVolume(); }
SWV_GAME(void, WPADSetSpeakerVolume, (u8 v)) { WPADSetSpeakerVolume(v); }
SWV_GAME(u8, WPADGetRadioSensitivity, (s32 chan)) { return WPADGetRadioSensitivity(chan); }
SWV_GAME(s32, WPADGetInfoAsync, (s32 chan, WPADInfo* info, WPADCallback cb)) { return WPADGetInfoAsync(chan, info, cb); }
SWV_GAME(BOOL, WPADIsDpdEnabled, (s32 chan)) { return WPADIsDpdEnabled(chan); }
SWV_GAME(u32, WPADGetDataFormat, (s32 chan)) { return WPADGetDataFormat(chan); }
SWV_GAME(WPADConnectCallback, WPADSetConnectCallback, (s32 chan, WPADConnectCallback cb)) {
  return WPADSetConnectCallback(chan, cb);
}
SWV_GAME(WPADExtensionCallback, WPADSetExtensionCallback, (s32 chan, WPADExtensionCallback cb)) {
  return WPADSetExtensionCallback(chan, cb);
}
SWV_GAME(void, WPADSetAutoSleepTime, (u8 m)) { WPADSetAutoSleepTime(m); }
// Balance-board work area (2009 SDK): nothing to do.
SWV_GAME(void, WPADRegisterBLCWorkarea, (void* work)) { (void)work; }

// ---- WENC (speaker ADPCM encoder, nw4r RemoteSpeaker): silence
SWV_GAME(s32, WENCGetEncodeData, (void* info, u32 flag, const s16* pcm, s32 samples, u8* out)) {
  (void)info, (void)flag, (void)pcm;
  if (out && samples > 0) {
    std::memset(out, 0, (samples + 1) / 2);
  }
  return samples > 0 ? (samples + 1) / 2 : 0;
}

// ---- WUD (Bluetooth device manager): nothing in the game calls it; stubs for completeness
SWV_GAME(BOOL, WUDIsBusy, (void)) { return FALSE; }
SWV_GAME(s32, WUDGetStatus, (void)) { return 2; }  // WUD_STATE_INIT_DONE-ish: "ready"
SWV_GAME(void, WUDSetSniffMode, (void* addr, s32 interval)) { (void)addr, (void)interval; }

// ---- PAD (GameCube pad; not used by the game): pass-through
SWV_GAME(BOOL, PADInit, (void)) { return PADInit(); }
SWV_GAME(u32, PADRead, (PADStatus * status)) { return PADRead(status); }
SWV_GAME(BOOL, PADReset, (u32 mask)) { return PADReset(mask); }
SWV_GAME(void, PADControlMotor, (s32 chan, u32 cmd)) { PADControlMotor(chan, cmd); }
SWV_GAME(void, PADClamp, (PADStatus * status)) { PADClamp(status); }
