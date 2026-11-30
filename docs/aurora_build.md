# aurora + Dawn, 32-bit (i686) Linux build

Workstream B. Status (2026-11-25): **aurora builds and runs as an ELF 32-bit
i386 binary.** It renders through Dawn's Vulkan backend on 32-bit RADV (Mesa
26.2.6, RX 7900 GRE). PAD and KPAD/WPAD initialize and poll, and shutdown is
clean.

Later state (2026-11-27): this is the build the game uses (`build-g`, see `docs/bringup.md`); the statements
below about what aurora lacks describe aurora itself, and the gaps are filled by `platform/gfx` (VI, the
`GXWGFifo` redirection: `docs/gfx_bridge.md`), `platform/rvl` (OS threads, NAND, SC, DVD-on-files:
`docs/rvl_platform.md`) and `platform/snd` (AX: `docs/sound.md`). There are seven aurora patches and one Dawn
patch now, see "Patches needed for 32-bit". The same aurora and Dawn are built for Windows with clang-cl
(`docs/windows_build.md`).

![smoke test, i686, Vulkan](img/aurora_smoke_i686.png)

## Layout

| Path | What |
|---|---|
| `extern/aurora` | git submodule, https://github.com/encounter/aurora @ `f77492f` (no nested submodules) |
| `cmake/aurora.cmake` | the one entry point: sets options, applies patches, `add_subdirectory(extern/aurora)` |
| `cmake/patches/aurora-*.patch` | applied in place to the submodule at configure time (idempotent) |
| `cmake/patches/dawn-*.patch` | applied to the FetchContent Dawn source via `PATCH_COMMAND` |
| `cmake/patches/apply_patches.cmake` | helper used by that `PATCH_COMMAND` |
| `cmake/toolchain-i686-linux.cmake` | clang `-m32 -msse2 -mfpmath=sse`, lib32 search paths |
| `tools/aurora_smoke/` | standalone smoke test project (`smoke.c`) |

The top-level `CMakeLists.txt` now calls `include(cmake/aurora.cmake)` instead
of `add_subdirectory(extern/aurora ...)`, so the game build gets the same
options and patches.

## Commands

```sh
cd "Sakura Wars V port"
git submodule update --init --recursive          # extern/aurora

cmake -S tools/aurora_smoke -B build-aurora32 -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake \
      -DCMAKE_BUILD_TYPE=Release
ninja -C build-aurora32 -j14 aurora_smoke

file build-aurora32/aurora_smoke   # ELF 32-bit LSB pie executable, Intel i386
build-aurora32/aurora_smoke                 # 300 frames on the default backend (Vulkan), then exits 0
build-aurora32/aurora_smoke --null          # Dawn Null backend (no GPU output)
build-aurora32/aurora_smoke --frames 0      # run until the window is closed
```

Configure takes about 45 s. Most of that is Dawn's `fetch_dawn_dependencies.py`
shallow-cloning its third_party repos, so network access is needed on the
first configure. The build is **3 min 53 s wall** on `-j14` (49 CPU-minutes,
1164 ninja steps), with no memory pressure.

### CMake options (set in `cmake/aurora.cmake`)

| Option | Value | Why |
|---|---|---|
| `AURORA_RVL` | ON | Wii behaviour; adds `REVOLUTION=1` publicly |
| `AURORA_DAWN_PROVIDER` | `vendor` (forced when 32-bit) | prebuilt Dawn exists only for 64-bit |
| `AURORA_SDL3_PROVIDER` / `_LINKAGE` | `system` / `shared` (Linux development builds), `vendor` / `static` (Linux release builds, `SWV_RELEASE_BUILD`, and Windows) | lib32-sdl3 is shared only, and several distributions have no 32-bit SDL3 at all, so release builds link SDL3 from source statically (`docs/release.md`); on Windows the prebuilt `SDL3.dll` would need the VC++ redistributable |
| `AURORA_ENABLE_DVD` | OFF | needs nod (Rust). `rustup target list --installed` shows only `x86_64-unknown-linux-gnu`, so **i686 is not installed** and nothing was installed. Not needed: workstream E does DVD-on-files |
| `AURORA_ENABLE_CARD` | ON | builds cheaply (GameCube memory card / kabufuda; not Wii NAND) |
| `AURORA_ENABLE_THP` | OFF | the game uses Sofdec, not THP |
| `AURORA_ENABLE_RMLUI`, `_EXAMPLES`, `_TESTS` | OFF | |
| `DAWN_BUILD_PROTOBUF`, `TINT_BUILD_IR_BINARY` | OFF | see "Dawn configure fixes" below |
| `DAWN_ENABLE_DESKTOP_GL`, `DAWN_ENABLE_OPENGLES` | OFF | not needed (Vulkan on Linux, D3D12/11 on Windows); saves build time. Turn back on if a GL fallback is wanted for machines without lib32 Vulkan |
| SQLite | static amalgamation | Arch's `lib32-sqlite` has **no SONAME**, so linking it records `NEEDED /usr/lib32/libsqlite3.so` (an absolute path). `aurora.cmake` builds the amalgamation itself and exposes it as `SQLite3::SQLite3` |

### Toolchain file fixes (`cmake/toolchain-i686-linux.cmake`)

- Removed `CMAKE_FIND_ROOT_PATH /usr/lib32`. It re-rooted searches to
  `/usr/lib32/usr/...` and did nothing useful.
- Added `CMAKE_LIBRARY_PATH /usr/lib32` and `CMAKE_PREFIX_PATH /usr/lib32/cmake`.
  lib32 SDL3 and zstd ship 32-bit CMake configs there.
- **`CMAKE_DISABLE_FIND_PACKAGE_{absl,fmt,xxHash,Tracy}=ON`.** `/usr/lib/cmake`
  holds 64-bit-only configs for these, which aurora's `find_package` would
  pick up, and the build would then fail at link time. With them disabled,
  aurora fetches and builds the libraries from source (abseil comes from
  Dawn's tree).
- `PKG_CONFIG_LIBDIR=/usr/lib32/pkgconfig:/usr/share/pkgconfig` and an
  empty `PKG_CONFIG_PATH`.
- Added `CMAKE_ASM_*` and `CMAKE_MODULE_LINKER_FLAGS_INIT` `-m32`.

zlib, libpng, freetype and zstd resolve to `/usr/lib32` (checked in
`CMakeCache.txt`). The resulting NEEDED list is `libpng16.so.16 libz.so.1
libzstd.so.1 libfreetype.so.6 libSDL3.so.0 libstdc++.so.6 libm libgcc_s libc`.
(That list is for a development build. Release builds link SDL3 statically, see the option table; the installed
game still uses the distribution's 32-bit zlib, zstd, libpng and FreeType, which the installer checks for.)

## Patches needed for 32-bit

1. **`cmake/patches/dawn-0001-vulkan-32bit-null-handle.patch`** (Dawn
   `src/dawn/native/vulkan/ResourceMemoryAllocatorVk.cpp`). On 32-bit targets,
   Vulkan non-dispatchable handles are `uint64_t`, so Dawn wraps them in
   `detail::VkHandle` and redefines `VK_NULL_HANDLE` as `nullptr`
   (`src/dawn/common/vulkan_platform.h`). Raw `Vk*` structs keep plain
   `uint64_t` fields, so `dedicatedInfo.buffer = VK_NULL_HANDLE` does not
   compile. The patch assigns `VkBuffer{}` instead, which is correct on both
   32-bit and 64-bit. This was the only Dawn compile error. It is worth
   sending upstream (encounter/dawn, or Dawn itself).
2. **`cmake/patches/aurora-0001-32bit-fixes.patch`**:
   - `lib/gfx/texture_replacement.cpp`: `ByteBuffer data{size}` with a
     `uint64_t` size is a narrowing error inside braces when `size_t` is 32
     bits. The patch adds an explicit `static_cast<size_t>` (two places).
     Required.
   - `lib/system_info.cpp`: `sysinfo().totalram` must be multiplied by
     `mem_unit`. A 32-bit process on a 64 GiB box logged "Memory: 15 MiB".
     The patch also logs "Architecture: x86" instead of "Unknown". Cosmetic.
3. Added later, not 32-bit specific: `aurora-0002-windows-x86.patch` (`docs/windows_build.md`),
   `aurora-0003-exact-efb-copy-rect.patch` (EFB copies of a sub-rectangle, story-scene transitions) and
   `aurora-0004-gamepad-b-on-east.patch` (`docs/controls.md`); see `docs/bringup.md`, Session 8.
   `aurora-0005-text-alpha-edges.patch` (session 18): the `GX_AURORA_SET_TEX_ALPHA_EDGES` command and its shader
   code, used for the game's font above 640x480 (`docs/gfx_bridge.md`, "Textures: text edges").
   `aurora-0006-pipeline-wait-stats.patch` (session 22): draws wait for their pipeline within a per-frame budget
   instead of being skipped (per render pass), several compile threads, statistics, and the pipeline-cache stamp
   (`AuroraSetPipelineWaitBudget`, `AuroraSetPipelineThreads`, `AuroraGetPipelineStats`,
   `AuroraSetPipelineCacheStamp`; `docs/gfx_bridge.md`, "Pipelines and caches").
   `aurora-0007-backend-order.patch` (session 23): the port's backend order instead of aurora's list ending in
   Null (`AuroraConfig::backendOrder` / `backendOrderCount`; nothing works: `aurora_initialize` returns
   `BACKEND_AUTO` and no window instead of aborting), an adapter filter, a WebGPU error during an attempt's
   set-up fails that attempt, one Dawn cache file per backend, and a test hook for a device loss
   (`src/main/pc_backend.cpp`; `docs/options.md`, "Graphics backend").
   `aurora-0008-ps2-frame-alpha.patch`: the `GX_AURORA_SET_PS2_FRAME_ALPHA` command. While it is on, draws
   record the PS2's frame alpha in the unused alpha of an RGB8 EFB, and one texture copy can keep it. It is used
   for the glare of "Lighting: Corrected" (`docs/gfx_bridge.md`, "The PS2 frame alpha and the glare of mode 0";
   `docs/deviations/README.md` entry 14).

Dawn configure fixes (options, not patches): with the toolchain file,
`CMAKE_CROSSCOMPILING` is true, and Dawn's `third_party/protobuf.cmake`
then hard-errors unless it gets a host `protoc`. Protobuf only feeds Tint's
IR binary format (fuzzers and tools), so it is turned off together with
`TINT_BUILD_IR_BINARY` (Tint errors if one is on without the other).

How patches are applied: aurora patches are applied in place to the
submodule by `swv_apply_patch()` during configure, using
`git apply --check --reverse` first so the step is idempotent. As a result
`git status` in `extern/aurora` shows the patched files as modified (22
with the seven patches); that is expected. Dawn patches are applied by pre-declaring
`FetchContent_Declare(dawn ... PATCH_COMMAND ...)` before aurora's own
declaration (the first declaration wins; URL and ref come from aurora's
`AuroraDependencyVersions.cmake`). One gotcha: the FetchContent source dir is
inside the port's git work tree, so plain `git apply` treats paths as
relative to the port repo root and **silently skips** every hunk.
`apply_patches.cmake` sets `GIT_CEILING_DIRECTORIES` to prevent that.

If an aurora update makes a patch stop applying, configure fails with
`Failed to apply ...`. Refresh the patch at that point.

## Size and disk

| | |
|---|---|
| `build-aurora32/` total | 1.6 GB |
| of which Dawn source plus fetched third_party | 1.3 GB |
| Dawn build objects | 110 MB (`libwebgpu_dawn.a` is 35 MB) |
| `aurora_smoke` (Release) | 20 MB, 17 MB stripped |
| Free space on `/` after everything | about 41 GB |

## Run results

```
[INFO: aurora::system_info] Architecture: x86
  Device: AMD Radeon RX 7900 GRE (RADV NAVI31) (DiscreteGPU)
smoke: sizeof(void*)=4 backend=Vulkan window=640x480 fb=640x480
smoke: frame 0 pad0 err=0 buttons=0000 kpad0 n=1
smoke: 300 frames in 2140 ms          # vsync on a ~144 Hz display, see "frame pacing"
smoke: OK                              # exit code 0
--null: smoke: 120 frames in 100 ms ... OK
```

The run used X11 (`DISPLAY=:0.0`). The screenshot above was taken from the
i686 binary with ImageMagick `import` (at the time; the game itself now saves
screenshots by GPU readback, `--screenshot`, `docs/controls.md`). Nothing was tried on Wayland or
headless: `AURORA_SURFACE_HEADLESS` plus `--null` should work without a
display, but this was not tested without one. (Later, with the game:
`--null` still needs a window system, aurora rejects SDL's dummy video
driver; automated runs use a headless weston, `tools/dev_runs/runheadless.sh`.)
A 64-bit build of the same
smoke test (using the prebuilt Dawn package) rendered identically.

Harmless log line: `Device lost: Device was destroyed.` is logged as a
WARNING during `aurora_shutdown()`.

## aurora modules and APIs

| Module (target) | State | Notes |
|---|---|---|
| GX (`aurora::gx`) | full | WebGPU renderer; `GXInit`, FIFO objects, display lists (`GXCallDisplayList`), EFB copies/readback, texture formats, TLUTs, indirect, fog, ... Inline vertex functions (`GXPosition3f32`, ...) are real functions under `TARGET_PC`. `GXWGFifo` is still `#define`d to `*(PPCWGPipe*)0xCC008000`, so the game's direct FIFO writes must be redirected (workstream F) |
| GD (`aurora::gd`) | yes | GD display-list building |
| VI (`aurora::vi`) | **partial** | implemented: `VIInit` (no-op), `VIConfigure`, `VIConfigurePan`, `VIFlush` (no-op), `VIGetTvFormat` (returns 0), plus PC extras `VISetWindowTitle`/`Fullscreen`/`Size`/`Position`, `VICenterWindow`, `VISetFrameBufferScale`. **Declared but not implemented:** `VIWaitForRetrace`, `VIGetRetraceCount`, `VIGetNextField`, `VIGetDTVStatus`, `VIGet/SetNextFrameBuffer`, `VIGetCurrentFrameBuffer`, `VISetBlack`, `VISetPre/PostRetraceCallback` (workstream E/G must provide them) |
| PAD (`aurora::pad`) | yes | `PADInit`, `PADRead`, ...; SDL gamepads plus keyboard bindings and profiles |
| WPAD / KPAD (`aurora::wpad`, `aurora::kpad`) | yes | `WPADInit/Probe/Read/...`, `KPADInit/Read/...`; Wii Remote emulated from SDL input |
| SI (`aurora::si`), MS (`aurora::ms`, mouse) | yes | |
| CARD (`aurora::card`) | yes | GameCube memory card (GCI folder / raw). Not Wii NAND |
| DVD (`aurora::dvd`) | off | needs nod (Rust) and reads disc images; not built |
| OS (`aurora::os`) | **partial** | arena (`OSGet/SetArenaLo/Hi`), heaps (`OSCreateHeap`, `OSAllocFromHeap`, ...), time (`OSGetTime/Tick`, `OSTicksToCalendarTime`), cache ops (no-ops), stopwatch, `OSReport/OSPanic/OSFatal`, address conversion, ARAM (`AR*`). **No threads, mutexes, conds, message queues, alarms or interrupts.** `OSThread.h`/`OSMutex.h` declare them, but nothing implements them (workstream E) |
| MTX (`aurora::mtx`) | yes | C implementations (`C_MTX*`; `PSMTX*` map to them) |
| THP | off | |
| AI / AX / DSP / AXFX | **none** | `dolphin/ai.h` and `dsp.h` are headers only; no AX at all |
| NAND, SC, TPL, ARC, HBM, ENC | **none** | `include/revolution/` contains only `kpad.h` and `wpad.h` |

`aurora::core` adds `AURORA` and `TARGET_PC=1` as **public** compile
definitions, plus `REVOLUTION=1` when `AURORA_RVL` is on. Every TU that
links aurora therefore sees `TARGET_PC`, the same guard PLAN.md uses for the
decomp's `#ifdef TARGET_PC`.

## How an app hands its main loop to aurora (for workstream G)

**Entry point.** `aurora::main` (`lib/main.cpp`) owns the real `main()`. It
includes `<SDL3/SDL_main.h>` and calls `aurora_main(argc, argv)`. The header
`<aurora/main.h>` does `#define main aurora_main`, so the app's `main` becomes
`aurora_main` when it includes that header. For the game: compile the TU that
defines the game's `main` with `-include aurora/main.h`, or rename it.
Alternatively, skip linking `aurora::main` and write our own `main()`; on
Linux SDL3 doesn't need `SDL_main`, while Windows/WinMain does.

**Init order.**
1. `aurora_initialize(argc, argv, &AuroraConfig)` creates the window, the
   WebGPU device and the GX worker. It must come before any GX/VI/PAD call.
   Useful fields: `appName`, `userPath` (aurora's own settings, `input.json`; the port: `<per-user folder>/config`), `cachePath` (the
   pipeline and Dawn caches; the port: `<per-user folder>/cache`), `desiredBackend` (the port also sets
   `backendOrder` of aurora-0007: `src/main/pc_backend.cpp`),
   `vsync`, `windowWidth/Height`, `emulateXfb` (present a persistent XFB
   texture updated by `GXCopyDisp`, instead of the EFB at end of frame),
   `gxProcessingMode` (worker thread by default), and `mem1Size`/`mem2Size`
   (aurora allocates MEM1, 24 MiB by default, and ARAM/MEM2, 16 MiB, at an
   arbitrary host address, **not** 0x80000000; the arena functions hand that
   memory out).
2. **aurora does not call `GXInit`.** The game's own
   `GXInit(fifoBase, fifoSize)` must run, as on the Wii. Without it, TEV
   state is zeroed and everything renders black (seen in the smoke test).
   `VIInit/VIConfigure`, `PADInit` and `WPADInit/KPADInit` are the game's
   calls too.

**Per-frame protocol** (see `examples/simple.c` and `tools/aurora_smoke/smoke.c`):

```c
for (;;) {
  const AuroraEvent* ev = aurora_update();              // pump SDL; array terminated by AURORA_NONE
  for (; ev && ev->type != AURORA_NONE; ++ev) { /* AURORA_EXIT, AURORA_PAUSED/UNPAUSED, WINDOW_RESIZED, ... */ }
  if (paused || !aurora_begin_frame()) continue;         // false while minimized, or surface lost
  /* game logic + all GX for one frame (GXCopyDisp, GXDrawDone, ...) */
  aurora_end_frame();                                    // drains the GX FIFO, submits, presents (vsync)
}
aurora_shutdown();
```

GX calls are only valid between `aurora_begin_frame()` and
`aurora_end_frame()`. aurora has no VI retrace, no retrace callbacks and no
frame limiter of its own. Presentation pacing is the swapchain's vsync, so
on a 144 Hz display the smoke test ran at about 140 fps.

**Mapping a Wii game loop onto this.** A Wii frame typically ends with
`GXCopyDisp; GXDrawDone; VISetNextFrameBuffer; VIFlush; VIWaitForRetrace()`,
and retrace callbacks drive pad sampling and audio. The suggested shape for
workstream E/G is to make `VIWaitForRetrace()` the frame boundary:

```c
void VIWaitForRetrace(void) {
  aurora_end_frame();                 // present what the game drew
  pace_to_59_94_hz();                 // our own limiter (OSGetTime-based); do not rely on display Hz
  handle(aurora_update());            // AURORA_EXIT -> request game exit
  if (preCb)  preCb(retraceCount);    // VISetPreRetraceCallback
  ++retraceCount;                     // VIGetRetraceCount
  if (postCb) postCb(retraceCount);   // VISetPostRetraceCallback
  while (!aurora_begin_frame()) { handle(aurora_update()); }  // minimized: keep pumping
}
```

Call `aurora_begin_frame()` once before the game's main loop starts (right
after `aurora_initialize`). If the game waits for more than one retrace per
frame (30 fps titles call `VIWaitForRetrace` twice), only the first wait
after a `GXCopyDisp`/`VISetNextFrameBuffer` should present. Track a "new
frame pending" flag and let the other waits only pace and run the
callbacks. `VISetBlack(TRUE)` can be emulated by clearing to black before
present. All GX/aurora calls must stay on the thread that called
`aurora_initialize` (the main thread); game threads that touch GX need
care in workstream E.

## Missing or not installed

- Nothing was needed for the Linux build beyond what was already installed
  (clang 23, cmake 4.4, ninja, python3, git, lib32-sdl3/vulkan/mesa/glibc/gcc-libs
  plus the lib32 zlib/libpng/freetype/zstd/X11/wayland/xkbcommon already present).
- Rust `i686-unknown-linux-gnu` is not installed. It is only needed for
  `AURORA_ENABLE_DVD`.
- Windows: see `docs/windows_build.md`.

## Heads-up for workstream A (struct layout)

On i686 **Linux** (SysV ABI), `double` and `long long` members in structs are
**4-byte aligned**. CodeWarrior/PPC, MSVC x86 and mingw x86 all align them
to 8. Decomp structs with `f64`/`s64`/`OSTime` members will be laid out
differently on Linux unless game TUs are built with `-malign-double` (or the
members get `alignas(8)`). Do not apply that flag to aurora or anything that
shares structs with glibc or libstdc++. Shared aurora/game structs with
64-bit members (for example in `dolphin/os` or the `card` headers) need a
`static_assert` check. See `docs/windows_build.md` for the measurements.
