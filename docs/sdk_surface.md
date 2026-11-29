# SDK surface inventory (workstream D)

This is what the game code calls in the Wii platform libraries, where aurora already covers it,
and what the platform layer (workstreams E, F, G) has to provide. The design decisions behind the
statuses are in [platform_spec.md](platform_spec.md).

**Later state (2026-11-27).** This inventory was made before the platform layer existed and is kept as
written; "implement" and "stub" are plans of that date. Everything listed is provided now and the game links
with no undefined symbol. Where the tables say `platform/rvl/`: OS, DVD, NAND, SC, MEM, the runtime and the HBM
stubs are there ([rvl_platform.md](rvl_platform.md)); GX, VI, WPAD/KPAD, TPL and MTX are in `platform/gfx/`
([gfx_bridge.md](gfx_bridge.md)); AX/AI/MIX and the nw4r::snd replacement (audio option B) are in
`platform/snd/` ([sound.md](sound.md)); CRI is `platform/cri/` ([cri.md](cri.md)). Two details differ from the
tables: `HBMGetSelectBtnNum` returns `HBM_SELECT_HOMEBTN` (0), not -1, and `GXEurgb60Hz480IntDf` is defined in
`platform/gfx/src/gx_bridge.cpp`.

## How this was built

- **Symbols.** Every function in `config/SAKENS/symbols.txt` was mapped to its translation unit
  through the `.text` ranges in `splits.txt`. Functions in `RVL_SDK/`, `MSL_C/`, `Runtime.PPCEABI.H/`
  and `MetroTRK/` form the SDK surface.
- **Callers**, in four groups:
  - **game**: `src/auto`, `src/auto_data` and `src/Izumi`, except the auto TUs listed next.
  - **nw4r**: `src/nw4r` plus the m2c-style auto TUs between 0x80293270 and 0x802B1800. Those
    are nw4r code too: `AxManager` (`text_80293760.c`), `SeqPlayer`, `SoundArchiveFileReader`
    (`text_802A2530.c`), `SoundHeap`, `SoundPlayer`, `SoundSystem`, `WaveFileReader`, and
    `nw4r::math` (`text_802932CC.c`, `text_80293300.c`, `text_802935B0.c`).
  - **HBM**: `src/HBM`.
  - **CRI**: `src/CRI`.
- **Counting.** A *call* is `name(` outside a declaration line. A *ref* is any other mention of the
  name, for example a function pointer passed as a callback. Comments are stripped first. "files"
  is the number of game files that mention the function.
- **Aurora status** comes from the function *definitions* in the aurora clone's `lib/` (commit
  `f77492f`), not from its headers. A function counts as **aurora-stub** when its body is empty or
  only returns a constant or logs. Functions that aurora's headers declare but `lib/` never defines
  are tagged *"[aurora declares it but has no implementation]"*.
- **Completeness.** The game makes no name-based calls into SDK prefixes (`OS*`, `GX*`, `VI*`,
  `DVD*`, `AX*`, `WPAD*`, `KPAD*`, `NAND*`, `SC*`, `TPL*`, `MEM*`, `PSMTX*`, ...) beyond this list,
  except `OSInitFastCast`, which is inline asm (`text_80372610.c`). It does call about 35 *unnamed*
  CRI functions (`fn_80229AA0` and others); those are workstream C's.
- **Snapshot.** The decomp is on branch `pc-port`, and workstream A was editing the working tree
  at the time. Line numbers below are from 2026-11-25 and will drift. Function names are stable. The
  link step of workstream A will give the final list of unresolved symbols, so treat the counts here as
  source-level.

### Status legend

| Status | Meaning |
|---|---|
| **aurora** | aurora's `lib/` implements it and the game can use it as is (or with the noted caveat) |
| **aurora (alias)** | aurora implements it under another name (`C_MTX*`). Add a one-line wrapper with the PS name the game links against |
| **aurora-stub** | aurora defines it as a no-op or constant, which is acceptable on PC |
| **implement** | we write it in `platform/rvl/`, either because aurora lacks it or because aurora's ABI does not match the game (struct sizes, signatures) |
| **stub** | a safe no-op on PC that we provide |
| **drop** | only HBM or CRI call it, and both are replaced, so nothing provides it |
| **host-libc** | MSL_C; use the host C library |

"nw4r only" notes mark functions that matter only if nw4r::snd is compiled from the decomp (audio
option A in platform_spec §5). The recommended option B replaces nw4r::snd, and these become dead.

## Summary

| Module | used | called by game | aurora | aurora (alias) | aurora-stub | implement | stub | drop | host-libc |
|---|---|---|---|---|---|---|---|---|---|
| OS | 54 | 31 | 4 |  |  | 38 | 4 | 8 |  |
| OS (cache) | 4 | 4 |  |  | 4 |  |  |  |  |
| GX | 95 | 78 | 65 |  | 6 | 10 |  | 14 |  |
| VI | 9 | 9 | 1 |  | 3 | 5 |  |  |  |
| DVD | 13 | 7 |  |  |  | 11 |  | 2 |  |
| AX | 31 | 9 |  |  |  | 3 | 22 | 6 |  |
| AXFX | 5 | 0 |  |  |  |  |  | 5 |  |
| AI | 3 | 2 |  |  |  |  | 3 |  |  |
| MIX | 9 | 2 |  |  |  |  | 2 | 7 |  |
| WPAD | 23 | 7 | 6 |  | 3 |  | 1 | 13 |  |
| KPAD | 10 | 10 | 5 |  |  | 5 |  |  |  |
| NAND | 12 | 12 |  |  |  | 12 |  |  |  |
| SC | 4 | 1 |  |  |  | 4 |  |  |  |
| TPL | 3 | 3 |  |  |  | 3 |  |  |  |
| MEM | 11 | 4 |  |  |  | 9 |  | 2 |  |
| MTX | 21 | 18 | 6 | 10 |  | 2 |  | 3 |  |
| ARC | 11 | 0 |  |  |  |  |  | 11 |  |
| WENC | 1 | 0 |  |  |  |  | 1 |  |  |
| MSL_C | 31 | 23 |  |  |  |  |  |  | 31 |
| Runtime | 13 | 11 |  |  |  | 12 |  |  | 1 |
| **total** | **363** | **231** | 87 | 10 | 16 | 114 | 33 | 71 | 32 |

Modules that nothing in game, nw4r, HBM or CRI calls: **PAD, SI, EXI, IPC/ES/FS, USB, WUD, BTE,
NWC24, ENC, CNT, VF, GD, DSP, DB, NDEV, EUART, MetroTRK**. They exist only inside the SDK, so they
need nothing: **drop**. `GD` is not used at all. `PAD` (GameCube pad) is not called, so input is
KPAD/WPAD only.

SDK **data** symbols that the game references: `GXNtsc480IntDf`, `GXPal528IntDf` and
`GXEurgb60Hz480IntDf`, 3 references each. aurora defines the first two
(`lib/dolphin/gx/GXFrameBuffer.cpp:90,120`). **`GXEurgb60Hz480IntDf` is missing: implement it.**

## Mismatches between aurora and the game's ABI

The decomp's game-facing headers, `include/revolution/*.h` (`os.h`, `dvd.h`, `nand.h`, `kpad.h`,
`gx.h`, ...), fix Wii layouts. The game embeds these objects inside its own structs and stack
frames. aurora is built with `TARGET_PC=1` (`extern/aurora/cmake/aurora_core.cmake:30`), and that
changes several of its layouts.

| Object | Wii / game size | aurora size (i686, TARGET_PC) | Evidence | Consequence |
|---|---|---|---|---|
| `GXTexObj` | 0x20 | 0x40 (`u32 dummy[16]`; internal `GXTexObj_` needs about 56 bytes) | aurora `include/dolphin/gx/GXStruct.h:66`, `lib/gfx/texture.hpp:67-116`. Game: `u32 tex[8]` on the stack in `WdcError_Draw` (`text_80019544.c`) | aurora would write 32 bytes past the object. **Shim needed** (platform_spec §4) |
| `GXTlutObj` | 0x0C | 0x28 | `GXStruct.h:74` | same |
| `DVDFileInfo` | 0x3C | 0x40 (`void* auroraHandle` at +0x3C) | aurora `include/dolphin/dvd.h:107`. Game: `IzfsFile` keeps a 0x3C DVDFileInfo at +0x84 with `fC0` right after it (`include/cls/IzFileBase.h:90-91`), and reads `length` at +0x34 (`fB8`; `GnkDebugHstFileLoad` reads `file[13]`) | own DVD implementation (also: `AURORA_ENABLE_DVD=OFF` in our build) |
| `KPADStatus` | 0xB0 | 0x84 | game SDK header `include/revolution/kpad.h:80`, game stride 0xB0 (`text_8037F9D0.c`, `S8037FB84`); aurora `include/revolution/kpad.h:42-64` | wrap `KPADReadEx`/`KPADRead` |
| `GXSetArray` | `(attr, data, stride)` | `(attr, data, size, stride, le)` | aurora `GXGeometry.h:36` | shim |
| `PSMTX*` | real symbols | `#define PSMTXIdentity MTXIdentity` etc. (`include/dolphin/mtx.h:52+`) | game code calls `PSMTXConcat` and others through its own prototypes | add wrappers |
| `GXEnd` | inline no-op | real function that closes the draw (`lib/dolphin/gx/GXVert.cpp:76`; the next `GXBegin` fails `CHECK(!sInBegin)`) | no game file calls `GXEnd` | auto-close (platform_spec §4) |
| `OSThread`/`OSMutex`/`OSMessageQueue`/`OSAlarm`/`OSThreadQueue` | 0x318 / 0x18 / 0x20 / 0x30 / 0x8 | not implemented by aurora | decomp `include/revolution/os.h`; the game allocates `GnkMalloc(0x318)` for each IzThread (`text_80381C84.cpp`, `IzThread_ctor`) and has `u8 gHyLoaderThread[792]` | our implementations must fit in these sizes (keep host state in a side table) |

Rule for E: **game-facing functions are compiled against the decomp's
`include/revolution/*.h` (Wii layouts), and they call aurora only through a few adapter TUs that
include aurora's `dolphin/*.h`.** Never let one TU see both sets of types.

## Per-module tables

### OS

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `OSCancelAlarm` | - | 9 | 18 | 1 | **implement** | nw4r only (needed for audio option A). alarm thread; handlers run under the interrupt lock; 0x30-byte OSAlarm [aurora declares it but has no implementation] |
| `OSCancelThread` | 1 / 1 | - | - | 3 | **implement** | sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSCreateAlarm` | - | 3 | 9 | 1 | **implement** | nw4r only (needed for audio option A). alarm thread; handlers run under the interrupt lock; 0x30-byte OSAlarm [aurora declares it but has no implementation] |
| `OSCreateThread` | 2 / 2 | 2 | 1 | 1 | **implement** | sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSDisableInterrupts` | 2 / 2 | 15 | 10 | 6 | **implement** | global recursive "interrupt lock"; released while blocked (§1) [aurora declares it but has no implementation] |
| `OSDisableScheduler` | - | - | - | 4 | **drop** | HBM/CRI only. sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSEnableScheduler` | - | - | - | 4 | **drop** | HBM/CRI only. sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSGetAlarmUserData` | - | 2 | 6 | - | **implement** | nw4r only (needed for audio option A). alarm thread; handlers run under the interrupt lock; 0x30-byte OSAlarm |
| `OSGetCurrentThread` | - | - | - | 3 | **drop** | HBM/CRI only. sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSGetFontEncode` | 1 / 1 | - | - | - | **stub** | IPL debug font, only used by HyDbgPrint (text_8039F0B8.c). OSGetFontEncode must return 0 (ANSI). Game calls OSInitFont() with no args (r3 passthrough, text_8039FE3C.c:335) [aurora declares it but has no implementation] |
| `OSGetFontTexture` | 1 / 1 | - | - | - | **stub** | IPL debug font, only used by HyDbgPrint (text_8039F0B8.c). OSGetFontEncode must return 0 (ANSI). Game calls OSInitFont() with no args (r3 passthrough, text_8039FE3C.c:335) [aurora declares it but has no implementation] |
| `OSGetIdleThread` | 3 / 1 | - | - | - | **implement** | sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes |
| `OSGetMEM1ArenaHi` | 1 / 1 | - | - | - | **implement** | memory: fixed host mappings at 0x80000000/0x90000000 (§2) |
| `OSGetMEM1ArenaLo` | 2 / 1 | - | - | - | **implement** | memory: fixed host mappings at 0x80000000/0x90000000 (§2) |
| `OSGetMEM2ArenaHi` | 2 / 1 | - | - | - | **implement** | memory: fixed host mappings at 0x80000000/0x90000000 (§2) |
| `OSGetMEM2ArenaLo` | 2 / 1 | - | - | - | **implement** | memory: fixed host mappings at 0x80000000/0x90000000 (§2) |
| `OSGetThreadPriority` | - | - | - | 2 | **drop** | HBM/CRI only. sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSGetTick` | - | 4 | - | 2 | **aurora** | nw4r only (needed for audio option A). build aurora with REVOLUTION so OS_TIMER_CLOCK = 243 MHz/4, matching *(u32*)0x800000F8 (§2) |
| `OSGetTime` | 1 / 1 | 2 | 5 | 2 | **aurora** | build aurora with REVOLUTION so OS_TIMER_CLOCK = 243 MHz/4, matching *(u32*)0x800000F8 (§2) |
| `OSInitFont` | 1 / 1 | - | - | - | **stub** | IPL debug font, only used by HyDbgPrint (text_8039F0B8.c). OSGetFontEncode must return 0 (ANSI). Game calls OSInitFont() with no args (r3 passthrough, text_8039FE3C.c:335) [aurora declares it but has no implementation] |
| `OSInitMessageQueue` | - | 1 | 1 | - | **implement** | nw4r only (needed for audio option A). sched: 0x20-byte OSMessageQueue [aurora declares it but has no implementation] |
| `OSInitMutex` | 1 / 1 | 5 | 1 | - | **implement** | sched: must fit in the 0x18-byte Wii OSMutex [aurora declares it but has no implementation] |
| `OSInitThreadQueue` | - | 4 | - | - | **implement** | nw4r only (needed for audio option A). sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSIsThreadTerminated` | 1 / 1 | - | - | - | **implement** | sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSJamMessage` | - | - | 1 | - | **drop** | HBM/CRI only. sched: 0x20-byte OSMessageQueue [aurora declares it but has no implementation] |
| `OSJoinThread` | - | 2 | 1 | - | **implement** | nw4r only (needed for audio option A). sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSLockMutex` | 1 / 1 | 48 | - | - | **implement** | sched: must fit in the 0x18-byte Wii OSMutex [aurora declares it but has no implementation] |
| `OSPanic` | 4 / 2 | - | - | - | **aurora** | or route to the port logger |
| `OSReceiveMessage` | - | 1 | 1 | - | **implement** | nw4r only (needed for audio option A). sched: 0x20-byte OSMessageQueue [aurora declares it but has no implementation] |
| `OSRegisterVersion` | - | 1 | 1 | - | **stub** | [aurora declares it but has no implementation] |
| `OSReport` | 24 / 8 | 2 | 1 | 2 | **aurora** | or route to the port logger |
| `OSRestart` | 1 / 1 | - | - | - | **implement** | exit or restart the process |
| `OSRestoreInterrupts` | 2 / 2 | 21 | 10 | 6 | **implement** | global recursive "interrupt lock"; released while blocked (§1) [aurora declares it but has no implementation] |
| `OSResumeThread` | 4 / 2 | 2 | 1 | 11 | **implement** | sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSReturnToDataManager` | 1 / 1 | - | - | - | **implement** | exit or restart the process |
| `OSReturnToMenu` | 1 / 1 | - | - | - | **implement** | exit or restart the process |
| `OSSendMessage` | - | - | 1 | - | **drop** | HBM/CRI only. sched: 0x20-byte OSMessageQueue [aurora declares it but has no implementation] |
| `OSSetAlarm` | - | 2 | 8 | 1 | **implement** | nw4r only (needed for audio option A). alarm thread; handlers run under the interrupt lock; 0x30-byte OSAlarm [aurora declares it but has no implementation] |
| `OSSetAlarmUserData` | - | 2 | 8 | - | **implement** | nw4r only (needed for audio option A). alarm thread; handlers run under the interrupt lock; 0x30-byte OSAlarm |
| `OSSetIdleFunction` | 3 / 1 | - | - | - | **implement** | sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSSetMEM1ArenaLo` | 1 / 1 | - | - | - | **implement** | memory: fixed host mappings at 0x80000000/0x90000000 (§2) |
| `OSSetMEM2ArenaLo` | 2 / 1 | - | - | - | **implement** | memory: fixed host mappings at 0x80000000/0x90000000 (§2) |
| `OSSetPeriodicAlarm` | - | 1 | 1 | - | **implement** | nw4r only (needed for audio option A). alarm thread; handlers run under the interrupt lock; 0x30-byte OSAlarm [aurora declares it but has no implementation] |
| `OSSetPowerCallback` | 1 / 1 | - | - | - | **implement** | store; call the power callback on window close so GnkCheckShutdown runs (text_800117D0.c) |
| `OSSetResetCallback` | 1 / 1 | - | - | - | **implement** | store; call the power callback on window close so GnkCheckShutdown runs (text_800117D0.c) [aurora declares it but has no implementation] |
| `OSSetThreadPriority` | - | - | - | 8 | **drop** | HBM/CRI only. sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSShutdownSystem` | 1 / 1 | - | - | - | **implement** | exit or restart the process |
| `OSSleepThread` | - | 4 | - | - | **implement** | nw4r only (needed for audio option A). sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSSleepTicks` | 56 / 27 | - | - | - | **implement** | sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes |
| `OSSuspendThread` | 1 / 1 | - | - | 2 | **implement** | sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |
| `OSTryLockMutex` | - | 1 | - | - | **implement** | nw4r only (needed for audio option A). sched: must fit in the 0x18-byte Wii OSMutex [aurora declares it but has no implementation] |
| `OSUnlockMutex` | 1 / 1 | 85 | - | - | **implement** | sched: must fit in the 0x18-byte Wii OSMutex [aurora declares it but has no implementation] |
| `OSVReport` | - | - | - | 1 | **drop** | HBM/CRI only. or route to the port logger |
| `OSWakeupThread` | - | 5 | - | - | **implement** | nw4r only (needed for audio option A). sched: Wii priority scheduler (see platform_spec §1); OSThread is game-allocated 0x318 bytes [aurora declares it but has no implementation] |

### OS (cache)

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `DCFlushRange` | 20 / 10 | 2 | - | 4 | **aurora-stub** | no-op on PC (correct) |
| `DCFlushRangeNoSync` | 1 / 1 | - | - | - | **aurora-stub** | no-op on PC (correct) |
| `DCInvalidateRange` | 2 / 2 | 1 | - | 4 | **aurora-stub** | no-op on PC (correct) |
| `DCStoreRange` | 4 / 3 | - | - | 1 | **aurora-stub** | no-op on PC (correct) |

### GX

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `GXAdjustForOverscan` | 1 / 1 | - | - | - | **aurora** |  |
| `GXBegin` | 16 / 10 | 1 | 5 | - | **aurora** | game never calls GXEnd (inline no-op on Wii); aurora requires it. Add GXEnd() at the 17 Begin sites (§4) |
| `GXBeginDisplayList` | 1 / 1 | - | - | - | **aurora** | display lists built at runtime (text_803AA360.c IzDList_BuildIndexed) and copied by memcpy; verify aurora DL size fits the game buffer |
| `GXCallDisplayList` | 1 / 1 | - | - | - | **aurora** | display lists built at runtime (text_803AA360.c IzDList_BuildIndexed) and copied by memcpy; verify aurora DL size fits the game buffer |
| `GXClearVtxDesc` | 14 / 9 | 1 | 5 | - | **aurora** |  |
| `GXCopyDisp` | 4 / 3 | - | - | - | **aurora** | EFB copies, handled GPU-side keyed by dest pointer |
| `GXCopyTex` | 9 / 4 | - | - | - | **aurora** | EFB copies, handled GPU-side keyed by dest pointer |
| `GXDrawDone` | 2 / 2 | - | - | - | **aurora** |  |
| `GXEndDisplayList` | 1 / 1 | - | - | - | **aurora** | display lists built at runtime (text_803AA360.c IzDList_BuildIndexed) and copied by memcpy; verify aurora DL size fits the game buffer |
| `GXGetDither` | 3 / 1 | - | - | - | **implement** | not in aurora; return the value last set by GXSetDither |
| `GXGetTexBufferSize` | 2 / 2 | - | - | - | **aurora** |  |
| `GXGetTexObjFmt` | - | - | 1 | - | **drop** | HBM/CRI only. shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXGetTexObjHeight` | - | - | 1 | - | **drop** | HBM/CRI only. shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXGetTexObjUserData` | - | - | 1 | - | **drop** | HBM/CRI only. shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXGetTexObjWidth` | - | - | 1 | - | **drop** | HBM/CRI only. shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXGetTexObjWrapS` | - | - | 1 | - | **drop** | HBM/CRI only. shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXGetTexObjWrapT` | - | - | 1 | - | **drop** | HBM/CRI only. shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXGetViewportv` | 3 / 3 | - | - | - | **aurora** |  |
| `GXInit` | 1 / 1 | - | - | - | **aurora** |  |
| `GXInitLightAttn` | 4 / 1 | - | - | - | **aurora** |  |
| `GXInitLightColor` | 4 / 1 | - | - | - | **aurora** |  |
| `GXInitLightDir` | 3 / 1 | - | - | - | **aurora** |  |
| `GXInitLightDistAttn` | 4 / 1 | - | - | - | **aurora** |  |
| `GXInitLightPos` | 4 / 1 | - | - | - | **aurora** |  |
| `GXInitTexObj` | 8 / 6 | 1 | 2 | - | **implement** | shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXInitTexObjCI` | 5 / 3 | - | 1 | - | **implement** | shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXInitTexObjFilter` | 1 / 1 | - | - | - | **implement** | shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXInitTexObjLOD` | 10 / 6 | 1 | 2 | - | **implement** | shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXInitTexObjTlut` | - | - | 1 | - | **drop** | HBM/CRI only. shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXInitTexObjUserData` | - | - | 2 | - | **drop** | HBM/CRI only. shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXInitTexObjWrapMode` | 1 / 1 | - | 2 | - | **implement** | shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXInitTlutObj` | 5 / 3 | - | 1 | - | **implement** | shim over aurora: aurora GXTlutObj is 40 bytes under TARGET_PC, Wii is 12 |
| `GXInvalidateTexAll` | 1 / 1 | - | - | - | **aurora-stub** | no-op is fine |
| `GXInvalidateVtxCache` | 5 / 2 | - | - | - | **aurora** |  |
| `GXLoadLightObjImm` | 1 / 1 | - | - | - | **aurora** |  |
| `GXLoadNrmMtxImm` | 4 / 1 | - | - | - | **aurora** |  |
| `GXLoadPosMtxImm` | 9 / 8 | - | 3 | - | **aurora** |  |
| `GXLoadTexMtxImm` | 8 / 4 | - | 1 | - | **aurora** |  |
| `GXLoadTexObj` | 24 / 8 | 1 | 2 | - | **implement** | shim over aurora: aurora GXTexObj is 64 bytes under TARGET_PC (GXStruct.h:66), the game embeds 32-byte ones (e.g. u32 tex[8] on the stack, text_80019544.c:233) |
| `GXLoadTlut` | 5 / 3 | - | 1 | - | **implement** | shim over aurora: aurora GXTlutObj is 40 bytes under TARGET_PC, Wii is 12 |
| `GXPixModeSync` | 9 / 4 | - | - | - | **aurora** |  |
| `GXSetAlphaCompare` | 12 (+1) / 4 | - | 4 | - | **aurora** |  |
| `GXSetAlphaUpdate` | 13 / 2 | - | 1 | - | **aurora** |  |
| `GXSetArray` | 5 / 1 | - | - | - | **implement** | shim: game calls the Wii 3-arg form; aurora wants (attr,data,size,stride,le). Pass le=true; size must come from the call site (5 sites in text_80388D7C.c IzMesh_Submit) |
| `GXSetBlendMode` | 34 / 9 | 1 | 6 | - | **aurora** |  |
| `GXSetChanAmbColor` | 2 / 1 | - | - | - | **aurora** |  |
| `GXSetChanCtrl` | 11 / 6 | 2 | 9 | - | **aurora** |  |
| `GXSetChanMatColor` | 5 / 3 | - | 2 | - | **aurora** |  |
| `GXSetColorUpdate` | 13 / 3 | - | - | - | **aurora** |  |
| `GXSetCopyClear` | 2 / 2 | - | - | - | **aurora** |  |
| `GXSetCopyFilter` | 1 / 1 | - | - | - | **aurora-stub** | no-op is fine |
| `GXSetCullMode` | 15 / 6 | - | 2 | - | **aurora** |  |
| `GXSetCurrentMtx` | 13 / 8 | - | 2 | - | **aurora** |  |
| `GXSetDispCopyDst` | 5 / 2 | - | - | - | **aurora-stub** | no-op is fine |
| `GXSetDispCopyGamma` | 1 / 1 | - | 1 | - | **aurora-stub** | no-op is fine |
| `GXSetDispCopySrc` | 1 / 1 | - | - | - | **aurora** | EFB copies, handled GPU-side keyed by dest pointer |
| `GXSetDispCopyYScale` | 1 / 1 | - | - | - | **aurora-stub** | no-op is fine |
| `GXSetDither` | 7 / 2 | - | - | - | **aurora** |  |
| `GXSetFieldMode` | 2 / 1 | - | - | - | **aurora** |  |
| `GXSetFog` | 5 / 2 | 1 | 1 | - | **aurora** |  |
| `GXSetIndTexCoordScale` | - | - | 1 | - | **drop** | HBM/CRI only. |
| `GXSetIndTexMtx` | - | - | 1 | - | **drop** | HBM/CRI only. |
| `GXSetIndTexOrder` | - | - | 1 | - | **drop** | HBM/CRI only. |
| `GXSetLineWidth` | - | - | 2 | - | **drop** | HBM/CRI only. |
| `GXSetNumChans` | 12 / 8 | 1 | 5 | - | **aurora** |  |
| `GXSetNumIndStages` | - | 1 | 4 | - | **aurora** | nw4r only (needed for audio option A). |
| `GXSetNumTevStages` | 14 / 8 | 3 | 8 | - | **aurora** |  |
| `GXSetNumTexGens` | 15 / 8 | 1 | 5 | - | **aurora** |  |
| `GXSetPixelFmt` | 2 / 1 | - | - | - | **aurora** |  |
| `GXSetProjection` | 8 / 7 | - | - | - | **aurora** |  |
| `GXSetScissor` | 4 / 3 | - | - | - | **aurora** |  |
| `GXSetTevAlphaIn` | 23 / 4 | 3 | 12 | - | **aurora** |  |
| `GXSetTevAlphaOp` | 22 / 4 | 3 | 6 | - | **aurora** |  |
| `GXSetTevColor` | 2 / 2 | 2 | 3 | - | **aurora** |  |
| `GXSetTevColorIn` | 21 / 4 | 3 | 12 | - | **aurora** |  |
| `GXSetTevColorOp` | 21 / 4 | 3 | 6 | - | **aurora** |  |
| `GXSetTevColorS10` | - | - | 3 | - | **drop** | HBM/CRI only. |
| `GXSetTevDirect` | - | 4 | 6 | - | **aurora** | nw4r only (needed for audio option A). |
| `GXSetTevIndirect` | - | - | 1 | - | **drop** | HBM/CRI only. |
| `GXSetTevKAlphaSel` | 1 / 1 | - | 3 | - | **aurora** |  |
| `GXSetTevKColor` | 3 / 1 | - | 4 | - | **aurora** |  |
| `GXSetTevKColorSel` | 3 / 1 | - | 3 | - | **aurora** |  |
| `GXSetTevOp` | 6 / 5 | 1 | 3 | - | **aurora** |  |
| `GXSetTevOrder` | 24 / 8 | 4 | 15 | - | **aurora** |  |
| `GXSetTevSwapMode` | 12 / 5 | 4 | 8 | - | **aurora** |  |
| `GXSetTevSwapModeTable` | 4 / 3 | 1 | 8 | - | **aurora** |  |
| `GXSetTexCoordGen2` | 9 / 7 | 1 | - | - | **aurora** |  |
| `GXSetTexCopyDst` | 9 / 4 | - | - | - | **aurora** | EFB copies, handled GPU-side keyed by dest pointer |
| `GXSetTexCopySrc` | 9 / 4 | - | - | - | **aurora** | EFB copies, handled GPU-side keyed by dest pointer |
| `GXSetViewport` | 6 / 3 | - | - | - | **aurora** |  |
| `GXSetVtxAttrFmt` | 41 / 9 | 3 | 10 | - | **aurora** |  |
| `GXSetVtxDesc` | 41 / 9 | 3 | 10 | - | **aurora** |  |
| `GXSetZCompLoc` | 12 / 4 | - | - | - | **aurora** |  |
| `GXSetZMode` | 24 / 10 | - | 1 | - | **aurora** |  |
| `GXSetZTexture` | - | 1 | 1 | - | **aurora-stub** | nw4r only (needed for audio option A). nw4r/HBM only |

### VI

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `VIConfigure` | 1 / 1 | - | - | - | **aurora** |  |
| `VIFlush` | 4 / 4 | - | 1 | - | **aurora-stub** | VIFlush also marks "frame submitted" in our VI glue |
| `VIGetRetraceCount` | 4 / 2 | - | - | - | **implement** | frame pacing glue around aurora_begin/end_frame (§9) [aurora declares it but has no implementation] |
| `VIGetScanMode` | 1 / 1 | - | - | - | **implement** | return 0 (interlaced) or 2 (progressive); text_8039C770.c:76 picks the render mode from it |
| `VIGetTvFormat` | 8 / 6 | - | - | - | **aurora-stub** | returns 0 = NTSC; keep (PAL=1 scales by 1.2, text_800E0908.cpp:106) |
| `VIInit` | 1 / 1 | - | - | - | **aurora-stub** | VIFlush also marks "frame submitted" in our VI glue |
| `VISetBlack` | 3 / 3 | - | 1 | - | **implement** | frame pacing glue around aurora_begin/end_frame (§9) [aurora declares it but has no implementation] |
| `VISetNextFrameBuffer` | 2 / 2 | - | - | - | **implement** | frame pacing glue around aurora_begin/end_frame (§9) [aurora declares it but has no implementation] |
| `VIWaitForRetrace` | 6 / 3 | - | - | 3 | **implement** | frame pacing glue around aurora_begin/end_frame (§9) [aurora declares it but has no implementation] |

### DVD

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `DVDCancel` | - | 1 | - | 3 | **implement** | nw4r only (needed for audio option A). DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDCancelAll` | 1 / 1 | - | - | - | **implement** | DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDCancelAsync` | - | 1 | - | - | **implement** | nw4r only (needed for audio option A). DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDClose` | 2 / 2 | 2 | - | 2 | **implement** | DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDConvertPathToEntrynum` | - | 2 | - | 1 | **implement** | nw4r only (needed for audio option A). DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDFastOpen` | - | 2 | - | - | **implement** | nw4r only (needed for audio option A). DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDGetCommandBlockStatus` | - | - | - | 4 | **drop** | HBM/CRI only. DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDGetDriveStatus` | 1 / 1 | 1 | - | 2 | **implement** | DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDGetTransferredSize` | - | - | - | 1 | **drop** | HBM/CRI only. DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDInit` | 1 / 1 | - | - | - | **implement** | DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDOpen` | 2 / 2 | - | - | 3 | **implement** | DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDReadAsyncPrio` | 1 / 1 | 1 | - | 1 | **implement** | DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |
| `DVDReadPrio` | 1 / 1 | 4 | - | 1 | **implement** | DVD-on-files (§3). aurora has these but its DVDFileInfo gains auroraHandle at +0x3C under TARGET_PC (dvd.h:107); IzfsFile embeds a 0x3C DVDFileInfo with fC0 right after (IzFileBase.h:90) |

### AX

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `AXAcquireVoice` | - | 1 | 1 | 1 | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXFreeVoice` | - | 1 | 4 | 1 | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXGetAuxACallback` | - | 1 | 1 | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXGetAuxAReturnVolume` | 1 / 1 | - | 1 | - | **stub** | store/return a value (game only saves/restores them around HBM, homebutton.cpp:455-503) |
| `AXGetAuxBCallback` | - | 1 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXGetAuxBReturnVolume` | 2 / 1 | - | 2 | - | **stub** | store/return a value (game only saves/restores them around HBM, homebutton.cpp:455-503) |
| `AXGetAuxCCallback` | - | 1 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXGetAuxCReturnVolume` | 2 / 1 | - | 2 | - | **stub** | store/return a value (game only saves/restores them around HBM, homebutton.cpp:455-503) |
| `AXGetLpfCoefs` | - | 2 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXGetMaxVoices` | - | 1 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXInit` | 2 / 1 | - | 1 | - | **implement** | software AX: call the registered callback once per 5 ms audio frame |
| `AXIsInit` | - | - | 2 | - | **drop** | HBM only (HBM is replaced) |
| `AXQuit` | 1 / 1 | - | - | - | **implement** | software AX: call the registered callback once per 5 ms audio frame |
| `AXRegisterAuxACallback` | - | 2 | 3 | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXRegisterAuxBCallback` | - | 2 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXRegisterAuxCCallback` | - | 2 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXRegisterCallback` | 1 / 1 | 2 | 2 | - | **implement** | software AX: call the registered callback once per 5 ms audio frame |
| `AXRmtAdvancePtr` | - | 1 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXRmtGetSamples` | - | 1 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXRmtGetSamplesLeft` | - | 1 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXSetAuxAReturnVolume` | 1 / 1 | 2 | 4 | - | **stub** | store/return a value (game only saves/restores them around HBM, homebutton.cpp:455-503) |
| `AXSetAuxBReturnVolume` | 2 / 1 | 2 | 3 | - | **stub** | store/return a value (game only saves/restores them around HBM, homebutton.cpp:455-503) |
| `AXSetAuxCReturnVolume` | 2 / 1 | 2 | 3 | - | **stub** | store/return a value (game only saves/restores them around HBM, homebutton.cpp:455-503) |
| `AXSetMasterVolume` | - | 1 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXSetMaxDspCycles` | - | 1 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXSetMode` | - | 4 | - | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |
| `AXSetVoiceAddr` | - | - | - | 1 | **drop** | CRI only (CRI is replaced by workstream C) |
| `AXSetVoiceRmtOn` | - | - | - | 2 | **drop** | CRI only (CRI is replaced by workstream C) |
| `AXSetVoiceSrc` | - | - | - | 1 | **drop** | CRI only (CRI is replaced by workstream C) |
| `AXSetVoiceSrcType` | - | - | - | 1 | **drop** | CRI only (CRI is replaced by workstream C) |
| `AXSetVoiceState` | - | - | - | 2 | **drop** | CRI only (CRI is replaced by workstream C) |

### AXFX

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `AXFXGetHooks` | - | - | 1 | - | **drop** | HBM only (HBM is replaced) |
| `AXFXReverbHiCallback` | - | - | 1 | - | **drop** | HBM only (HBM is replaced) |
| `AXFXReverbHiInit` | - | - | 1 | - | **drop** | HBM only (HBM is replaced) |
| `AXFXReverbHiShutdown` | - | - | 2 | - | **drop** | HBM only (HBM is replaced) |
| `AXFXSetHooks` | - | - | 3 | - | **drop** | HBM only (HBM is replaced) |

### AI

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `AICheckInit` | - | - | 1 | - | **stub** | [aurora declares it but has no implementation] |
| `AIInit` | 1 / 1 | - | 1 | - | **stub** | [aurora declares it but has no implementation] |
| `AIRegisterDMACallback` | 1 / 1 | 2 | - | - | **stub** | [aurora declares it but has no implementation] |

### MIX

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `MIXInit` | 2 / 1 | - | - | - | **stub** | game only calls them as part of sound init/AX callback (gnk_ms_manager.cpp:1170, :228) |
| `MIXInitChannel` | - | - | - | 1 | **drop** | CRI only (CRI is replaced by workstream C) |
| `MIXReleaseChannel` | - | - | - | 2 | **drop** | CRI only (CRI is replaced by workstream C) |
| `MIXRmtSetFader` | - | - | - | 1 | **drop** | CRI only (CRI is replaced by workstream C) |
| `MIXRmtSetVolumes` | - | - | - | 1 | **drop** | CRI only (CRI is replaced by workstream C) |
| `MIXSetFader` | - | - | - | 1 | **drop** | CRI only (CRI is replaced by workstream C) |
| `MIXSetInput` | - | - | - | 1 | **drop** | CRI only (CRI is replaced by workstream C) |
| `MIXSetPan` | - | - | - | 4 | **drop** | CRI only (CRI is replaced by workstream C) |
| `MIXUpdateSettings` | 1 / 1 | - | - | - | **stub** | game only calls them as part of sound init/AX callback (gnk_ms_manager.cpp:1170, :228) |

### WPAD

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `WPADCanSendStreamData` | - | 1 | 1 | - | **aurora-stub** | nw4r only (needed for audio option A). |
| `WPADControlMotor` | 4 / 2 | - | 2 | - | **aurora** | rumble via SDL |
| `WPADControlSpeaker` | - | 3 | 6 | - | **aurora** | nw4r only (needed for audio option A). |
| `WPADDisconnect` | 1 / 1 | - | 1 | - | **aurora** | rumble via SDL |
| `WPADEnableMotor` | - | - | 2 | - | **drop** | HBM/CRI only. |
| `WPADGetInfoAsync` | - | - | 1 | - | **drop** | HBM/CRI only. |
| `WPADGetRadioSensitivity` | - | - | 1 | - | **drop** | HBM/CRI only. |
| `WPADGetSpeakerVolume` | - | - | 1 | - | **drop** | HBM/CRI only. |
| `WPADGetWorkMemorySize` | 1 / 1 | - | - | - | **aurora-stub** | fine |
| `WPADIsMotorEnabled` | 1 / 1 | - | 1 | - | **aurora** | rumble via SDL |
| `WPADIsSpeakerEnabled` | - | - | 3 | - | **drop** | HBM/CRI only. |
| `WPADProbe` | 4 / 3 | - | 3 | - | **aurora** | rumble via SDL |
| `WPADRegisterAllocator` | 1 / 1 | - | - | - | **aurora-stub** | fine |
| `WPADRegisterBLCWorkarea` | 1 / 1 | - | - | - | **stub** | balance-board work area; not in aurora |
| `WPADSaveConfig` | - | - | 1 | - | **drop** | HBM only (HBM is replaced) |
| `WPADSendStreamData` | - | 1 | 1 | - | **aurora** | nw4r only (needed for audio option A). |
| `WPADSetCallbackByKPAD` | - | - | 4 | - | **drop** | HBM only (HBM is replaced) |
| `WPADSetConnectCallback` | - | - | 2 | - | **drop** | HBM/CRI only. |
| `WPADSetExtensionCallback` | - | - | 4 | - | **drop** | HBM/CRI only. |
| `WPADSetSimpleSyncCallback` | - | - | 6 | - | **drop** | HBM only (HBM is replaced) |
| `WPADSetSpeakerVolume` | - | - | 2 | - | **drop** | HBM/CRI only. |
| `WPADStartFastSimpleSync` | - | - | 2 | - | **drop** | HBM only (HBM is replaced) |
| `WPADStopSimpleSync` | - | - | 5 | - | **drop** | HBM only (HBM is replaced) |

### KPAD

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `KPADDisableDPD` | 2 / 1 | - | - | - | **aurora** |  |
| `KPADDisableStickCrossClamp` | 1 / 1 | - | - | - | **implement** | flag only |
| `KPADEnableDPD` | 1 / 1 | - | - | - | **aurora** |  |
| `KPADEnableStickCrossClamp` | 1 / 1 | - | - | - | **implement** | flag only |
| `KPADInit` | 1 / 1 | - | - | - | **aurora** |  |
| `KPADRead` | 1 / 1 | - | - | - | **implement** | wrap aurora KPADRead: aurora KPADStatus is 0x84 bytes, the game SDK one is 0xB0 (include/revolution/kpad.h:80; game stride 0xB0, text_8037F9D0.c:26) |
| `KPADReadEx` | 1 / 1 | - | - | - | **implement** | wrap aurora KPADRead: aurora KPADStatus is 0x84 bytes, the game SDK one is 0xB0 (include/revolution/kpad.h:80; game stride 0xB0, text_8037F9D0.c:26) |
| `KPADSetControlDpdCallback` | 1 / 1 | - | - | - | **implement** | store and call back immediately with success |
| `KPADSetFSStickClamp` | 2 / 1 | - | - | - | **aurora** |  |
| `KPADSetPosParam` | 1 / 1 | - | - | - | **aurora** |  |

### NAND

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `NANDCheckAsync` | 1 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDCloseAsync` | 9 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDCreateAsync` | 2 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDDeleteAsync` | 4 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDGetHomeDir` | 6 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDGetStatusAsync` | 2 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDInit` | 1 (+1) / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDInitBanner` | 1 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDMoveAsync` | 2 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDOpenAsync` | 4 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDReadAsync` | 3 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |
| `NANDWriteAsync` | 3 / 1 | - | - | - | **implement** | NAND to a save directory (§7) |

### SC

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `SCCheckStatus` | - | 1 | - | - | **implement** | nw4r only (needed for audio option A). SCGetSoundMode: 1 = stereo; SCCheckStatus: 0 = done (nw4r only) |
| `SCGetLanguage` | 3 / 3 | - | - | - | **implement** | config value, default 1 (English) |
| `SCGetSoundMode` | - | 1 | 1 | - | **implement** | nw4r only (needed for audio option A). SCGetSoundMode: 1 = stereo; SCCheckStatus: 0 = done (nw4r only) |
| `SCInit` | - | 1 | - | - | **implement** | nw4r only (needed for audio option A). SCGetSoundMode: 1 = stereo; SCCheckStatus: 0 = done (nw4r only) |

### TPL

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `TPLBind` | 6 / 4 | - | 1 | - | **implement** | TPL headers are big-endian: byteswap the headers in place, keep texel data BE for aurora (§4) |
| `TPLGet` | 3 / 3 | - | 1 | - | **implement** | TPL headers are big-endian: byteswap the headers in place, keep texel data BE for aurora (§4) |
| `TPLGetGXTexObjFromPalette` | 1 / 1 | - | - | - | **implement** | TPL headers are big-endian: byteswap the headers in place, keep texel data BE for aurora (§4) |

### MEM

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `MEMAllocFromAllocator` | 2 / 1 | - | 4 | - | **implement** | compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMAllocFromFrmHeapEx` | - | 1 | - | - | **implement** | nw4r only (needed for audio option A). compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMCreateExpHeapEx` | 2 / 1 | - | 1 | - | **implement** | compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMDestroyExpHeap` | - | - | 1 | - | **drop** | HBM/CRI only. compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMDestroyFrmHeap` | - | 1 | - | - | **implement** | nw4r only (needed for audio option A). compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMFreeByStateToFrmHeap` | - | 2 | - | - | **implement** | nw4r only (needed for audio option A). compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMFreeToAllocator` | - | - | 8 | - | **drop** | HBM/CRI only. compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMFreeToFrmHeap` | - | 2 | - | - | **implement** | nw4r only (needed for audio option A). compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMGetAllocatableSizeForExpHeapEx` | 2 / 1 | - | - | - | **implement** | compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMInitAllocatorForExpHeap` | 2 / 1 | - | 1 | - | **implement** | compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |
| `MEMRecordStateForFrmHeap` | - | 2 | - | - | **implement** | nw4r only (needed for audio option A). compile src/RVL_SDK/mem from the decomp unchanged (pure C, endian-neutral), or a simple bump allocator: the game takes one block per arena (text_8039FE3C.c:306-321) |

### MTX

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `C_MTX44Inverse` | 1 / 1 | - | - | - | **implement** | declared in aurora mtx.h but not implemented |
| `C_MTXLightOrtho` | 1 / 1 | - | - | - | **aurora** |  |
| `C_MTXLightPerspective` | 1 / 1 | - | - | - | **aurora** |  |
| `C_MTXOrtho` | 7 / 7 | - | - | - | **aurora** |  |
| `C_MTXPerspective` | 1 / 1 | - | - | - | **aurora** |  |
| `PSMTX44Scale` | 2 / 1 | - | - | - | **implement** | declared in aurora mtx.h but not implemented |
| `PSMTXConcat` | 9 / 3 | - | 3 | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXCopy` | 1 / 1 | - | - | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXIdentity` | 9 / 7 | - | 5 | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXInverse` | 1 / 1 | - | 1 | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXMultVec` | - | - | 1 | - | **drop** | HBM/CRI only. aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXRotRad` | 3 / 1 | - | 3 | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXScale` | 4 / 4 | - | 1 | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXTrans` | - | - | 1 | - | **drop** | HBM/CRI only. aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXTransApply` | - | - | 1 | - | **drop** | HBM/CRI only. aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSMTXTranspose` | 2 / 1 | - | - | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSQUATNormalize` | 1 / 1 | - | - | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSVECCrossProduct` | 2 / 1 | - | - | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSVECDotProduct` | 1 / 1 | - | - | - | **aurora (alias)** | aurora implements C_MTX*/C_VEC*/C_QUAT*; PSMTX* are only #defines in its mtx.h, but the game calls the PS symbols directly, so add one-line wrappers [aurora declares it but has no implementation] |
| `PSVECMag` | 1 / 1 | - | - | - | **aurora** |  |
| `PSVECNormalize` | 1 / 1 | - | - | - | **aurora** |  |

### ARC

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `ARCChangeDir` | - | - | 6 | - | **drop** | HBM only (HBM is replaced) |
| `ARCClose` | - | - | 2 | - | **drop** | HBM only (HBM is replaced) |
| `ARCCloseDir` | - | - | 1 | - | **drop** | HBM only (HBM is replaced) |
| `ARCConvertPathToEntrynum` | - | - | 3 | - | **drop** | HBM only (HBM is replaced) |
| `ARCFastOpen` | - | - | 2 | - | **drop** | HBM only (HBM is replaced) |
| `ARCGetLength` | - | - | 2 | - | **drop** | HBM only (HBM is replaced) |
| `ARCGetStartAddrInMem` | - | - | 5 | - | **drop** | HBM only (HBM is replaced) |
| `ARCInitHandle` | - | - | 3 | - | **drop** | HBM only (HBM is replaced) |
| `ARCOpen` | - | - | 3 | - | **drop** | HBM only (HBM is replaced) |
| `ARCOpenDir` | - | - | 1 | - | **drop** | HBM only (HBM is replaced) |
| `ARCReadDir` | - | - | 1 | - | **drop** | HBM only (HBM is replaced) |

### WENC

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `WENCGetEncodeData` | - | 1 | 1 | - | **stub** | nw4r only: needed only if nw4r::snd is compiled (audio option A) |

### MSL_C

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `acos` | 8 / 6 | - | - | - | **host-libc** |  |
| `asin` | 15 (+1) / 11 | - | - | - | **host-libc** |  |
| `atan` | 2 / 2 | - | - | - | **host-libc** |  |
| `atan2` | 19 (+2) / 20 | - | - | - | **host-libc** |  |
| `atof` | 4 / 3 | - | - | - | **host-libc** |  |
| `atoi` | 4 / 3 | - | - | 4 | **host-libc** |  |
| `ceil` | 14 / 5 | - | - | - | **host-libc** |  |
| `cos` | - | - | - | 2 | **host-libc** |  |
| `floor` | 32 / 8 | - | - | - | **host-libc** |  |
| `fmod` | - | - | - | 1 | **host-libc** |  |
| `log10` | - | - | 1 | - | **host-libc** |  |
| `memcmp` | 20 / 4 | - | - | 18 | **host-libc** |  |
| `memmove` | 2 / 1 | - | - | - | **host-libc** |  |
| `pow` | 5 (+9) / 5 | - | 2 | - | **host-libc** |  |
| `printf` | 6 / 3 | - | - | - | **host-libc** |  |
| `snprintf` | 27 / 8 | - | - | - | **host-libc** |  |
| `sprintf` | 26 / 7 | - | - | 13 | **host-libc** |  |
| `sqrt` | 1 / 1 | - | - | 3 | **host-libc** |  |
| `sscanf` | 6 / 2 | - | - | 2 | **host-libc** |  |
| `strcat` | 18 / 4 | - | 3 | 3 | **host-libc** |  |
| `strcmp` | 46 / 15 | 1 | 4 | 24 | **host-libc** |  |
| `strcpy` | 25 / 13 | - | 3 | 8 | **host-libc** |  |
| `stricmp` | - | - | 3 | - | **host-libc** |  |
| `strncat` | 1 / 1 | 4 | - | 1 | **host-libc** |  |
| `strncmp` | - | 1 | 2 | 25 | **host-libc** |  |
| `strncpy` | 12 / 7 | 6 | 6 | 4 | **host-libc** |  |
| `strstr` | - | - | - | 3 | **host-libc** |  |
| `strtoul` | - | - | - | 3 | **host-libc** |  |
| `vsnprintf` | 6 / 5 | - | - | - | **host-libc** |  |
| `vsprintf` | 8 / 4 | - | - | 3 | **host-libc** |  |
| `wcslen` | - | - | 1 | - | **host-libc** |  |

### Runtime

| Function | Game calls (+refs) / files | nw4r | HBM | CRI | Status | Notes |
|---|---|---|---|---|---|---|
| `__construct_array` | 25 / 22 | 2 | 1 | - | **implement** | CW array new/delete helpers with the CW 16-byte header (element size, count) before the array |
| `__construct_new_array` | 11 / 7 | - | - | - | **implement** | CW array new/delete helpers with the CW 16-byte header (element size, count) before the array |
| `__cvt_fp2unsigned` | 97 / 31 | - | - | 4 | **implement** | CW runtime helpers called explicitly by m2c code; trivial C (pc_compat) |
| `__cvt_sll_flt` | - | - | - | 3 | **implement** | CW runtime helpers called explicitly by m2c code; trivial C (pc_compat) |
| `__cvt_ull_flt` | 1 / 1 | - | - | - | **implement** | CW runtime helpers called explicitly by m2c code; trivial C (pc_compat) |
| `__destroy_arr` | 29 / 22 | 3 | 1 | - | **implement** | CW array new/delete helpers with the CW 16-byte header (element size, count) before the array |
| `__destroy_new_array` | 9 / 5 | - | - | - | **implement** | CW array new/delete helpers with the CW 16-byte header (element size, count) before the array |
| `__mod2i` | - | - | - | 1 | **implement** | CW runtime helpers called explicitly by m2c code; trivial C (pc_compat) |
| `__ptmf_test` | 19 / 5 | - | - | - | **implement** | CW pointer-to-member layout {s32 this_delta; s32 vtbl_off; void* fn}: returns nonzero if any field is set |
| `__register_global_object` | 3 / 2 | 4 | - | - | **implement** | static destructor chain; atexit-style |
| `__shl2i` | 1 / 1 | - | - | - | **implement** | CW runtime helpers called explicitly by m2c code; trivial C (pc_compat) |
| `__va_arg` | 1 / 1 | - | - | - | **implement** | single site auto/text_8008EE00.cpp:118 uses the PPC va_list; rewrite that site to va_arg |
| `strlen` | 180 / 61 | 12 | - | 44 | **host-libc** |  |
## nw4r usage by the game

The game reaches nw4r::snd through a narrow API. `GnkMsManager` in `auto/gnk_ms_manager.cpp`
calls nearly all of it, and a few other files call `DetachSound`, `Pause` or the master volume.
The game embeds nw4r objects in `GnkMsManager`: `DvdSoundArchive` at +0x154,
`SoundArchivePlayer` at +0x2E0, `SoundHeap` at +0x3CC (`gnk_ms_manager.cpp`, around line 1137).
The game's `SoundHandle`s are 4-byte members of many game objects. Any replacement has to keep
these sizes, or keep only a pointer in the embedded space.

nw4r::ut: the game never calls it directly. `LinkList`, `DvdFileStream`, `DvdLockedFileStream`,
`CharWriter`, `TextWriterBase` and `TagProcessorBase` are used only inside nw4r::snd (ut streams
for `DvdSoundArchive`) or not at all (the text writer, whose GX calls appear in the nw4r column
above). The game uses **nw4r::math**: `SinFIdx`, `CosFIdx`, the misnamed `Lock__Q34nw4r2ut2LCFv`
(really SinCosFIdx), `MTX34RotXYZFIdx`, `MTX44Identity`, `fn_80293440` (an AtanFIdx-style helper)
and the data table `nw4r::math::detail::gSinCosTbl`. These are plain math. Compile them from the
decomp: workstream A has already put `#ifdef TARGET_PC` C versions next to the paired-single asm in
`text_802932CC.c`, `text_80293300.c` and `text_802935B0.c`.

Status of nw4r::snd as a whole: **replace** (recommended option B, platform_spec §5) or **compile
from the decomp with big-endian-aware file access** (option A). With option B, every
"nw4r only" row above is dead.

| nw4r entry point (demangled) | game calls | refs | files | where |
|---|---|---|---|---|
| `nw4r::snd::DvdSoundArchive::DvdSoundArchive()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchivePlayer::SoundArchivePlayer()` | 2 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundHeap::SoundHeap()` | 2 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::DvdSoundArchive::~DvdSoundArchive()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchivePlayer::~SoundArchivePlayer()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundHeap::~SoundHeap()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `fn_802932D0` (nw4r::math helper, text_802932CC.c) | 1 | 0 | 1 | text_8039DF18.c |
| `fn_80293440` (nw4r::math AtanFIdx-style helper, text_80293300.c) | 7 | 0 | 6 | text_80038B54.cpp, text_8009253C.cpp, text_801045C4.c |
| `nw4r::math::CosFIdx()` | 1 | 0 | 1 | text_8039DF18.c |
| `nw4r::math::MTX34RotXYZFIdx()` | 3 | 0 | 1 | text_8039E270.c |
| `nw4r::math::MTX44Identity()` | 7 | 0 | 1 | text_800B3900.c |
| `nw4r::math::SinFIdx()` | 1 | 0 | 1 | text_8039DF18.c |
| `nw4r::snd::DvdSoundArchive::LoadHeader()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::DvdSoundArchive::Open()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchive::IsAvailable() const` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchivePlayer::GetRequiredMemSize()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchivePlayer::GetRequiredStrmBufferSize()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchivePlayer::IsLoadedGroup() const` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchivePlayer::LoadGroup()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchivePlayer::Setup()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundArchivePlayer::Update()` | 2 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundHandle::DetachSound()` | 13 | 0 | 10 | gnk_ms_manager.cpp, text_800D7E74.cpp, text_801A0478.cpp |
| `nw4r::snd::SoundHeap::Create()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundHeap::LoadState()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundHeap::SaveState()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundStartable::detail_StartSound()` | 2 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundSystem::InitSoundSystem()` | 2 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::SoundSystem::WaitForResetReady()` | 1 | 0 | 1 | text_800117D0.c |
| `nw4r::snd::detail::AxManager::ClearEffect()` | 4 | 0 | 1 | homebutton.cpp |
| `nw4r::snd::detail::AxManager::GetInstance()` | 16 | 0 | 5 | gnk_ms_manager.cpp, homebutton.cpp, text_800067A0.cpp |
| `nw4r::snd::detail::AxManager::GetOutputMode()` | 3 | 0 | 2 | gnk_ms_manager.cpp, text_800067A0.cpp |
| `nw4r::snd::detail::AxManager::PrepareReset()` | 1 | 0 | 1 | text_800117D0.c |
| `nw4r::snd::detail::AxManager::SetMasterVolume()` | 6 | 0 | 2 | homebutton.cpp, text_800E15CC.cpp |
| `nw4r::snd::detail::AxManager::SetOutputMode()` | 4 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::detail::BasicSound::IsPause() const` | 1 | 0 | 1 | text_801A0478.cpp |
| `nw4r::snd::detail::BasicSound::Pause()` | 4 | 0 | 2 | gnk_ms_manager.cpp, text_801A0478.cpp |
| `nw4r::snd::detail::BasicSound::SetVolume()` | 2 | 0 | 1 | gnk_ms_manager.cpp |
| `nw4r::snd::detail::BasicSound::Stop()` | 1 | 0 | 1 | gnk_ms_manager.cpp |
| `Lock__Q34nw4r2ut2LCFv` (misnamed: really nw4r::math SinCosFIdx, text_80293300.c) | 1 | 0 | 1 | text_8039DF18.c |

## HBM (Home Button Menu) entry points

The game uses HBM through `auto/homebutton.cpp`, the game-side wrapper `GnkHbm*` that
`GnkMainLoop` calls, and through `HBMStartBlackOut` in the reset callback
(`text_800117D0.c`, `GnkResetCallback`).

| HBM function | game calls | where | PC status |
|---|---|---|---|
| `HBMCreate` | 1 | homebutton.cpp | **stub** |
| `HBMInit` | 1 | homebutton.cpp | **stub** |
| `HBMCalc` | 1 | homebutton.cpp | **stub** (returns "no selection") |
| `HBMDraw` | 1 | homebutton.cpp | **stub** |
| `HBMGetSelectBtnNum` | 3 | homebutton.cpp | **stub**: return `HBM_SELECT_NULL` (-1) |
| `HBMIsReassignedControllers` | 2 | homebutton.cpp | **stub**: 0 |
| `HBMSetAdjustFlag` | 1 | homebutton.cpp | **stub** |
| `HBMCreateSound` / `HBMDeleteSound` / `HBMUpdateSound` | 1 / 2 / 2 | homebutton.cpp | **stub** |
| `HBMDelete` | 2 | homebutton.cpp | **stub** |
| `HBMStartBlackOut` | 1 | text_800117D0.c | **stub** |

The simplest PC behaviour is to never open the HBM, so that `GnkHbmIsActive()` stays 0. A PC pause
or quit menu (workstream I) can be added later. HBM's own disc data is `hbm/HomeButton2/*.arc`
(U8 archives, big-endian) and the UTF-16BE `home.csv`. It is not needed if HBM is stubbed.
`homebutton.cpp` also contains 16 raw FIFO writes and `TPLGetGXTexObjFromPalette`. These are dead
code if HBM never opens, but they still have to compile and link.

## CRI

CRI is replaced (workstream C). For C's benefit, the SDK calls CRI makes are listed in the CRI
column above: AX voices (`AXAcquireVoice`, `AXSetVoice*`), `MIX*`, `DVD*`, and thread control
(`OSCreateThread` with up to 8 `OSSetThreadPriority` calls, `OSDisableScheduler`). Note that the
game's **file** layer also goes through CRI ADXF/AFS: `IzAdxFile` (`text_8037A0D0.cpp`, the file
factory picks `IzAdxFile_ctor` for modes 1 and 2) and `gIzAfsPartitionList`
(`text_803815AC.cpp`). C's ADXF replacement therefore has to serve general file reads, not only
audio.
