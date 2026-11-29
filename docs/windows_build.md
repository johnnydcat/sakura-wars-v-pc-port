# 32-bit Windows build (workstream H)

**Current state (2026-11-29):** the Windows build is cross-compiled from Linux (below) and has been run under Wine
and on real Windows on one PC (NVIDIA Quadro T2000): the installer works there and the game runs, on Vulkan (the
default, chosen automatically) and on Direct3D 11. Direct3D 12 ran the game there before the pipeline changes of
session 22 and has not been run since. Not tried on real Windows: an AMD or Intel GPU, another Windows
installation, a user profile with non-ASCII characters (only under Wine), and the automatic fallback on a machine
without a Vulkan driver. The rest of this section is the first state of the build and is kept as it was.

Status (2026-11-26, refreshed against main `0d28a0b` + working tree): **the whole port builds for
`i686-pc-windows-msvc` with clang-cl + lld-link, cross-compiled from Linux against an xwin splat, with no source
change needed since the first Windows build except the ones listed under "Refresh" below, and runs under wine
11.22.** `sakurawars5.exe` (PE32, i386, `LARGE_ADDRESS_AWARE`, image base 0x400000) maps MEM1/MEM2 at
0x80000000/0x90000000 and renders through Dawn's Vulkan backend (winevulkan → RADV). With
`--autostart 600 --autobattle --god --attack 10 --sequence 2001` it goes through the logos, title, New Game, the
first battle's story scenes (message windows, portraits, event CGs, LIPS choice) and into the battle tutorial
(3D mechs, HUD) in 9000 frames, the same scenes as the Linux build in a like-for-like run; the screenshots of
static screens are pixel-identical to the Linux build's (ImageMagick `compare -metric RMSE`: 0).

**First run on real Windows (session 21):** it installs, starts and plays. Two problems were reported
and fixed in session 21 (`docs/bringup.md`, "Session 21 — win2"): the window opened at the top left corner with its
title bar above the screen (aurora was given the position 0,0) and could not be moved; and the game's text was
broken with "Text edges: Sharp" and faint with "Original" (a float -> `s8` conversion in the decomp that the
Windows compiler vectorised with saturation; `docs/gfx_bridge.md`, "Textures: text edges"). Dawn picked Direct3D
12 there (Quadro T2000), and the game works on it. Since session 23 the default is **Vulkan, else Direct3D 12, else
Direct3D 11** (section "Graphics backend" below). See "Not verified without a real Windows machine" at the end.

## Cross build from Linux (the working steps)

Prerequisites (user level, no root): `clang-cl lld-link llvm-lib llvm-rc llvm-mt llvm-objcopy llvm-nm` (LLVM 23
here), cmake ≥ 3.27, ninja, python3, git, network for the first configure (Dawn's third_party, SDL3 package).

```sh
cargo install xwin --locked
xwin --accept-license --arch x86 splat --output ~/.cache/xwin-x86     # crt/ + sdk/, about 1.5 GB

cmake -S . -B build-win32 -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-windows-clangcl.cmake \
      -DSWV_DECOMP_DIR=/path/to/sakura-wars-so-long-my-love-sakens \
      -DSWV_DEFAULT_DATA_ROOT=/path/to/SakuraWarsVWii/DATA/files
      # splat elsewhere: -DSWV_XWIN_DIR=/path (or env XWIN_DIR); the path must not contain spaces
ninja -C build-win32 sakurawars5        # or `all` (adds tools/rvl_test)
```

Output in `build-win32/`: `sakurawars5.exe` (10.5 MB) and `webgpu_dawn.dll` (12.6 MB, Dawn is built shared on
Windows, aurora's default; copied next to the exe by aurora's `aurora_copy_runtime_dlls()`). That is all that
has to be shipped. The CRT is linked statically (`/MT`) and so is SDL3 (built from source: `cmake/aurora.cmake`
sets `AURORA_SDL3_PROVIDER=vendor`, `AURORA_SDL3_LINKAGE=static` on Windows), so no VC++ redistributable is
needed. Imports of the exe (`llvm-objdump -p`): webgpu_dawn.dll, KERNEL32, USER32, GDI32, ADVAPI32, SHELL32,
ole32, OLEAUT32, ntdll, dxgi, WINMM, SETUPAPI, IMM32, VERSION; of webgpu_dawn.dll: KERNEL32/USER32 and
`api-ms-win-core-*` only. Loaded at run time by Dawn: `d3d12.dll`/`d3d11.dll`/`d3dcompiler_47.dll` (Windows) or
`vulkan-1.dll` (GPU driver).

(Until 2026-11-26 the build used aurora's prebuilt `SDL3-windows-x86` package. Its `SDL3.dll` imports
`VCRUNTIME140.dll`, which a clean Windows does not have: the earlier "no redistributable needed" was wrong for
that DLL. `-DAURORA_SDL3_PROVIDER=package -DAURORA_SDL3_LINKAGE=shared` still selects it; a build dir switched
from one to the other keeps a stale `SDL3.dll` / `libpng16.dll`, which is why `tools/package_windows.sh` ships
what the import tables name, not every DLL it finds.)

For a build meant for other people use the release configuration instead of the commands above:

```sh
tools/build_release.sh windows            # -> build-release-windows/
```

It configures the same cross build with `Release`, an empty default data root and `-DSWV_RELEASE_BUILD=ON`
(`cmake/release.cmake`): every C and C++ compile of the tree, Dawn / abseil / SDL included, gets
`/clang:-ffile-prefix-map=` for the checkout, the decomp, the xwin splat and the home directory, plus `/Brepro`
(compile and link: no time stamps in the objects and PE headers). A plain build embeds the full source path in
every `__FILE__`: 304 strings with the builder's home directory in `webgpu_dawn.dll` and 3 in `sakurawars5.exe`
before; none after (the script checks, and so does `installer/package.py`). There is no debug information and
no PDB in a `Release` build, so `/pathmap` and `/pdbaltpath` have nothing to act on. Details and measurements:
`docs/installer.md`, "Release builds".

Time and size: configure about 60 s the first time (Dawn fetch), a full build about 5 min on 16 threads
(2216 ninja steps); `build-win32/` is 1.8 GB.

### What the build needed (all Windows-specific or no-ops elsewhere)

| File | Change |
|---|---|
| `cmake/toolchain-i686-windows-clangcl.cmake` (new) | clang-cl/lld-link/llvm-lib/llvm-rc/llvm-mt, `--target=i686-pc-windows-msvc` (also inside `CMAKE_C_FLAGS`, because libpng's `genout.cmake` runs the compiler by hand without `CMAKE_C_COMPILER_TARGET`), `/imsvc` splat headers and `/libpath` splat libs **unquoted** (genout splits the flags as a list), static CRT (`MultiThreaded`, also for Debug: a splat has no debug CRT), `CMAKE_TRY_COMPILE_CONFIGURATION Release`, find-root on the splat so no Linux package or `.pc` file is picked up |
| `cmake/windows.cmake` (new, included by the top-level `CMakeLists.txt` on WIN32) | translates the GNU-driver options of the game/platform targets to clang-cl: `-include F` → `/FIF`, `-fno-exceptions` → `/EHs-c-`, `-fno-rtti` → `/GR-`, `-fno-strict-return` → `/clang:-fno-strict-return`, `-Wall/-Wextra` → `/clang:-Wall/-Wextra` (clang-cl's `-Wall` is `-Weverything`), **drops `-malign-double`**; adds `-Wno-error=c++11-narrowing` to the game's C++ (see below) and `_CRT_SECURE_NO_WARNINGS`/`NOMINMAX` to the platform layers |
| `CMakeLists.txt` | WIN32 branch for `sakurawars5`: `/LARGEADDRESSAWARE /DYNAMICBASE:NO`, `legacy_stdio_definitions` (the game declares `vsprintf` & co. itself; in the UCRT they are header inlines), `aurora_copy_runtime_dlls`. New option `SWV_WITH_GAME` (default ON; OFF builds aurora + platform layers only, for CI; with a decomp checkout also `swv_rvl`) |
| `platform/CMakeLists.txt` | skip `swv_rvl` when there is no decomp checkout (CI) |
| `platform/gfx/CMakeLists.txt` | renamed archive names from `CMAKE_STATIC_LIBRARY_PREFIX/SUFFIX` (`aurora_core.lib`, not `libaurora_core.a`); no `$<LINK_GROUP:RESCAN>` with MSVC-style linkers (unsupported, and not needed: link.exe/lld-link resolve across archives in any order); `--symbol-prefix _` to the rename tool on 32-bit Windows |
| `platform/gfx/tools/aurora_rename.py` | `--symbol-prefix`: on i686 COFF C symbols carry a leading `_` (`_GXBegin`); names are matched without it and renamed with it. **`llvm-objcopy --redefine-syms` works on COFF `.lib` archives** (the renamed `aurora_*.lib` link, and the bridge calls `_aurora_GX*`) |
| `cmake/patches/aurora-0002-windows-x86.patch` (new) | `lib/system_info.cpp`: `<Wbemidl.h>` → `<wbemidl.h>` (the SDK file is `WbemIdl.h`; only xwin's lowercase symlink matches on a case-sensitive file system; same file on Windows). `include/dolphin/ppc_math.h`: `ppc_clz64` used `_BitScanReverse64`, which does not exist on 32-bit x86: two `_BitScanReverse` |
| `platform/compat/pc_compat.h`, `tools/pc_xform.py` | the `.ctors` entries go to `SWV_CTORS_SECTION`: `.init_array` (ELF) or `.CRT$XCU` (COFF: the CRT's C++ initialiser table). 124 `.CRT$XCU` entries in the exe |
| `tools/ldscript_aliases.py` | the generated thunk asm starts with `.att_syntax`: clang-cl parses file-scope asm as Intel syntax by default |
| `platform/snd/src/snd_file.cpp` | `#ifdef _WIN32`: `std::filesystem` directory scan instead of `opendir/readdir`, `_stricmp`, `_fseeki64`, `S_ISDIR` |
| `platform/snd/src/snd_nw4r.cpp` | `#ifdef _WIN32`: `std::this_thread::sleep_for` instead of `nanosleep` |
| `src/main/main.cpp` | `#ifdef _WIN32`: `<windows.h>`/`<process.h>` instead of `<unistd.h>`, `GetModuleFileNameA` instead of `readlink("/proc/self/exe")` (session 24: `GetModuleFileNameW`, UTF-8), `S_ISDIR`; new env `SWV_BACKEND=d3d11\|d3d12\|vulkan\|null` (portable) |
| `tools/rvl_test/CMakeLists.txt`, `tools/rvl_test/win32_weak_stubs.c` | `/LARGEADDRESSAWARE`; a no-op `GnkDeleteArray` (ELF weak reference, COFF has none) |

Everything else (`swv_rvl`'s `VirtualAlloc`, Win32 threads/timers in `os_sched.cpp`, `%APPDATA%\SakuraWarsV`
NAND root, `_fseeki64` in `dvd.cpp`/`cri_core.cpp`, `fs_util.h`) was already written for Windows by
workstreams C/E and compiled unchanged.

## MSVC x86 ABI vs i386 SysV: what differs and how it was checked

The Linux build is the reference (its layouts are proven against mwcc by workstream A). Two tools compare the
Windows build with it:

- **`tools/layout_diff.py build-lnx build-win32`** (new): compiles every game TU with
  `-fdump-record-layouts-simple` using each build's own command line and compares size, alignment, base and field
  offsets (in bits) of every record clang lays out, per TU. **633 TUs, 11,244 record layouts, 0 differences.**
- **`tools/abi_check.py build-win32 --platform`** (now understands clang-cl command lines and quoted
  MSVC-mangled IR names): **0 mismatched calls, with and without `--O0`** (the Linux build: 0 too).

| Difference | Finding |
|---|---|
| `double`/`long long` struct alignment | MSVC x86 aligns them to 8, like PPC EABI: `-malign-double` is dropped on Windows. `pc_compat.h`'s probes, `swv_layout_check.c` (OSAlarm 0x30 etc.) and `swv_cxx_layout_check.cpp` (92 + 12 asserts) all compile into the build and pass |
| bitfields (MS layout: new unit when the declared type's size changes; a unit is never shared with a following non-bitfield) | `-mno-ms-bitfields` does **not** exist for the MSVC target (clang: "Itanium-compatible layout for the Microsoft C++ ABI is not yet supported"). Not needed: `tools/bitfield_reverse.py` already pads every PC bitfield group to whole units, and `layout_diff.py` finds 0 differences, including the 11 records with sub-byte field offsets |
| C++ layout (no tail-padding reuse, MS empty-base rules) | 0 differences (the game's classes have no C++ `virtual`, section 9 of `compat_notes.md`) |
| struct returns | MSVC returns POD structs of 1/2/4/8 bytes in EAX(:EDX); bigger ones through a hidden pointer that the **caller** pops (SysV: callee `ret $4`). The esp-drift bug class of `compat_notes.md` 4.3.3 therefore does not exist on Windows, and the opposite risk (a C++ TU declaring an `extern "C"` function returning a non-POD struct, which MSVC returns via sret while the C definition uses EDX:EAX) is what `abi_check.py`'s sret comparison catches: 0 |
| member functions are `__thiscall` | no game C function is called as a member: dispatch through the game's vtable arrays casts the slot to a cdecl pointer (`SWV_VFN`), `swv_pmf::call` calls cdecl, and the ldscript thunks tail-jump to C functions. MSVC-mangled names (`?f@C@@QAEXXZ`) would not link against C definitions, so the clean link confirms it |
| C symbol prefix `_` | `SWV_CSYM` and the generated thunks already use `__USER_LABEL_PREFIX__`; the aurora rename handles it (above) |
| `long double` | 8 bytes (= mwcc's) |
| `wchar_t` | 2 bytes; the game uses none (no `wchar_t`/`L""` in `src/auto`, `src/Izumi`) |
| plain `char` | signed (asserted in `pc_compat.h`) |
| `__declspec` | `pc_compat.h` defines `__declspec(x)` to nothing; harmless because the game TUs include no system headers |
| narrowing in braced initialisers | clang-cl emulates MSVC 19.x and makes it an error; the GNU driver's `-fms-compatibility` (MSVC version 0) warns. `-Wno-error=c++11-narrowing` on the game's C++ restores the Linux behaviour (same truncation) |
| `__attribute__((constructor(101)))` (`mem_map.cpp`) | becomes `.CRT$XCA00101`, which sorts before the CRT's `.CRT$XCAA`, so MEM1/MEM2 are mapped before every C++ initialiser, as on Linux. It only calls `getenv`/`VirtualAlloc`/`memcpy` (the C environment is set up earlier, in `.CRT$XI*`) |
| weak symbols | `SWV_WEAK` is empty on COFF (`rvl_internal.h`); no duplicate definitions in the game link |

## Running under wine (Linux host)

```sh
export WINEPREFIX=$PWD/wineprefix          # any fresh prefix
# This X server reports every XRandR output as "disconnected": wine then finds no display ("SDL: No displays
# available"). A wine virtual desktop avoids that:
wine reg add 'HKCU\Software\Wine\Explorer' /v Desktop /d Default /f
wine reg add 'HKCU\Software\Wine\Explorer\Desktops' /v Default /d 1280x960 /f
export SWV_USER_DIR='Z:\path\to\user'     # else %APPDATA%\SakuraWarsV in the prefix (SWV_SAVE_DIR: the saves only)
cd build-win32
script -qec "wine ./sakurawars5.exe --data /path/to/SakuraWarsVWii/DATA/files --frames 4200" /dev/null
```

`script` gives the program a pty: with a pipe the CRT fully buffers stdout and an `abort()` loses the log. Unix
paths work as data root (the CRT resolves `/home/...` on the current drive, `Z:`).

Results (wine 11.21, new WoW64 mode, RX 7900 GRE):

| Backend | Result |
|---|---|
| auto | D3D12 (vkd3d) is tried first and fails in device creation: `D3D12 create fence handle failed` (Dawn uses shared fence handles, which vkd3d does not implement). aurora falls back to **Vulkan: works** (winevulkan → RADV NAVI31), 59.9 fps |
| `--null` | works (120 frames, clean exit) |
| `SWV_BACKEND=d3d11` | wined3d: Dawn creates the adapter and device, then a page fault inside a wine DLL (read of `0x64657869`); not investigated. On real Windows D3D11/D3D12 are the normal path |
| `SWV_BACKEND=vulkan` | works, without the failed D3D12 attempt |

(Table: first Windows build, wine 11.21. The refresh below repeats it.)

Boot log: `[boot] aurora backend 4, window 640x480`, `Mem1:80760720 817E3840 1083120 16MB`,
`(CMLS)/GameFileCreate > Success`, `GnkMsPlayBGM Id[28]` (title), `Id[4]` (menu),
`MARS:Script :0x90020980-0x900a097f`, `GnkMsPlayBGM Id[46]` (first ADV scene). Same input script as
`docs/bringup.md` (`--input 2500:a:8 --input 3000:a:8`, then A every 400 frames from 9200), 15,600 frames.
Also logged (not compared with a Linux run): `ROFS work is not enough` (ROFS images are not used, `cri.md`)
and `[GnuFile][War]Cache write error`.

### Refresh of 2026-11-26

Wine 11.22, the headless weston + Xwayland display of `tools/dev_runs/runheadless.sh`, the virtual desktop as
above, `SWV_BACKEND=vulkan SDL_AUDIODRIVER=dummy`, exe copied out of the build dir:

```sh
script -qec "wine ./sakurawars5.exe --data /path/to/files --frames 9000 --screenshot-every 150:/path/shots \
             --autostart 600 --autobattle --god --attack 10 --sequence 2001" /dev/null
```

| Checked under wine | Result |
|---|---|
| battle + story rendering | 9000 frames, exit 0; contact sheet shows the same scenes as the Linux run (logos, title, New Game, Liberty Island intro, message windows with portraits, cockpit event CGs, LIPS choice, battle tutorial with HUD) |
| screenshots (`--screenshot`, `--screenshot-every`) | work (new portable implementation, below); frame 150/200 is byte-for-byte the Linux picture |
| audio init | with the real driver: `[snd] audio: Speakers (PulseAudio Output), device 48000 Hz 2 ch, buffer 480 frames (driver wasapi)`. Only device open + 240 silent frames were run with it; the long run used SDL's dummy driver |
| save data | `%APPDATA%\SakuraWarsV\savefile.dat` + `banner.bin` created (in the prefix: the Wine user's `AppData/Roaming/SakuraWarsV`; since session 24 in its `save` sub-folder) |
| data root | `--data /unix/path`, `sakurawars5.ini` next to the exe with `data=Z:\...` while started from another directory, and the "not found" path (exit 1; dialog suppressed with `SWV_NO_DIALOG=1`) |
| `backend=vulkan` in `sakurawars5.ini` | goes straight to Vulkan, no D3D12 attempt |
| gamepad code path | SDL's joystick subsystem starts and the bridge reports `[input] startup: gamepads: none`; no controller was attached |
| `SWV_BACKEND=d3d12` | as before: `D3D12 create fence handle failed with E_NOTIMPL` (vkd3d), aurora then falls back to Vulkan |
| `SWV_BACKEND=d3d11` | now gets further than before: device created, then `FXC compile failed with error: E_FAIL` (wine's built-in `d3dcompiler_47` cannot compile Tint's HLSL). Says nothing about real Windows, whose FXC is the real one |

### Screenshots

`--screenshot F:PATH`, `--screenshot-every N:DIR[:FROM]` and F8 no longer use ImageMagick `import` on an X11
window. `swv_gfx_screenshot()` (`platform/gfx/src/screenshot.cpp`) reads the frame back from the GPU: at the
game's `GXCopyDisp` (the EFB is then the picture about to be shown) it calls aurora's
`AuroraReadbackCaptureColor`, collects the RGBA8 result a few frames later and writes the PNG on a helper thread
with the vendored `stb_image_write.h` (public domain, `platform/gfx/third_party/stb/`, copied from Dawn's
`third_party/glfw3/src/deps`). The same code on Linux and Windows, every backend except Null. The picture is the
game's 4:3 frame at the internal render resolution (640x480 times the integer render scale), without window
borders or letterbox bars, and it no longer matters whether the window is covered or minimised. `--frames N`
waits for outstanding screenshots before exiting.

Compared with the old method on Linux (same binary before/after, headless display, 640x480 window): static
frames are pixel-identical (`compare -metric RMSE` = 0 for frames 150, 300, 450, 750); in a fade, the new
`frame_00600.png` equals the old method's frame 600 exactly, while the old method's own frame 599 was the
picture of frame 598, i.e. `import` lagged by up to a frame or two and the new files are the frame they are named
after. The `import` path was removed.

## File names (session 25)

**Convention:** a file name is a UTF-8 `std::string` / `const char*` everywhere in the port, on both systems. Linux
passes the bytes as they are. On Windows every file call converts to UTF-16 at the Win32 boundary, through
`platform/include/swv/u8path.h` (header only, C++17; namespace `swv::upath`: `path`, `str`, `open`, `fopen`,
`remove`, `rename`, `is_dir`, `exists`, `file_size`, `make_dirs`, `env`); `platform/rvl/src/fs_util.h` and
`src/main/pc_fs.h` are thin aliases of it. Names that enter the program are made UTF-8 once: the command line
(`CommandLineToArgvW`), environment variables (`GetEnvironmentVariableW`: the CRT's `getenv` is ANSI and its
`_wgetenv` converts the ANSI copy back in a program with a narrow `main`), the program's folder
(`GetModuleFileNameW`), directory listings (`std::filesystem` with wide paths); `sakurawars5.ini` is read and written
as UTF-8 (the installer writes `data=` / `overlay=` in UTF-8 too). The narrow CRT functions (`fopen`, `stat`,
`rename`, `getenv` for a path, `MessageBoxA`, a `std::filesystem::path` made from a narrow string) are not used
for file names any more. Users: DVD emulation and NAND (`platform/rvl`), the movie / ADX / AFS reader and its
case-insensitive lookup (`platform/cri/src/cri_core.cpp`), the sound archive (`platform/snd/src/snd_file.cpp`,
`snd_nw4r.cpp`), screenshots and the text test card (`stbi_write_png_to_func` into a wide-opened file,
`platform/gfx/src/screenshot.cpp`), the DEV texture dumps, and `src/main` (settings file, log, marker, data-root
check, F8 file probe, `--text-test` passed on with `SetEnvironmentVariableW`, error dialogs as `MessageBoxW`).
aurora and SDL take UTF-8 already (`SDL_IOFromFile`, SQLite). The installer (`installer/src/plat.c`) was UTF-8
with wide calls from the start (`wmain`, `widen`/`narrow`); clang and lld-link get UTF-8 response files, which
LLVM reads as UTF-8.

**Long paths:** `swv::upath::path` turns a path of 240 characters or more into the `\\?\` form (absolute,
backslashes; a `/name` joined to an already prefixed path is fixed up), so the game's own file opens are not limited
by MAX_PATH (260); `installer/src/plat.c` does the same (`widen_path`) for the installer's file calls, and the
setup program's unpack cache always used it. What still needs a short path: the working directory and the start of
a program (the compilers, the game, its DLLs). So `swv-install` refuses an installation folder longer than 150
characters (the deepest file is about 60 characters below it: `data\files\DISK1\SLG\UNIT\...` and the build
folder `.swv-install\build\...`); the default `%LOCALAPPDATA%\SakuraWarsV` is far below that even with a long
user name.

Tests: `installer/tests/u8path_test.cpp` (run on Linux by `installer/tests/selftest.py`; built with clang-cl it
passed under Wine with the profile `C:\users\Jörg桜`: non-ASCII names, rename, a 414-byte path, the environment).

## Where the Windows build keeps things

| What | Where | Override |
|---|---|---|
| game data (read only) | nowhere by default in a release build (`-DSWV_DEFAULT_DATA_ROOT=`) | `--data DIR`, `SWV_DATA`, `data=DIR` in `sakurawars5.ini` (working directory, then next to the exe) |
| per-user folder (session 24: one folder, with sub-folders) | `%APPDATA%\SakuraWarsV` (roaming profile; `platform/rvl/src/nand.cpp`, `swv_user_dir`) | `--user-dir DIR`, `SWV_USER_DIR` |
| save data (the Wii's NAND save: `savefile.dat`, `banner.bin`, `tmp/`) | `%APPDATA%\SakuraWarsV\save` | `--save DIR`, `SWV_SAVE_DIR` (the folder with `savefile.dat`) |
| aurora's settings (`input.json`; aurora's `userPath`) | `%APPDATA%\SakuraWarsV\config` | with the per-user folder |
| shader caches (`pipeline_cache.db`, `dawn_cache.db`, `dawn_cache_d3d12.db`, `dawn_cache_d3d11.db`; aurora's `cachePath`) | `%APPDATA%\SakuraWarsV\cache` | with the per-user folder |
| shipped pipeline pre-warm list `initial_pipeline_cache.db` | next to the exe (aurora: `SDL_GetBasePath`) | none (`docs/gfx_bridge.md`, "Pipelines and caches") |
| F8 screenshots | working directory (`sakurawars5_NNN.png`, never overwrites) | |
| log file `sakurawars5.log` (and the previous run's `sakurawars5.1.log`): everything the program prints | next to `sakurawars5.ini` (an installed game: the installation folder), else `%APPDATA%\SakuraWarsV\logs` | `--log FILE\|off`, `SWV_LOG` |
| the Windows installer's unpacked copy | `%LOCALAPPDATA%\SakuraWarsV-installer` | `--setup-clean` deletes it |

Linux: the same sub-folders in `$XDG_DATA_HOME/SakuraWarsV`, else `~/.local/share/SakuraWarsV` (caches included,
not in `$XDG_CACHE_HOME`). The full table: `docs/options.md`, "Where the game keeps things". Before session 24
aurora's files were in a second folder, `%APPDATA%\Sakura Wars V` (`SDL_GetPrefPath`), and the saves directly in
`%APPDATA%\SakuraWarsV`.

With no data root, the Windows exe shows a message box that says how to write `sakurawars5.ini` (started from
Explorer, the console closes before the log line can be read).

`sakurawars5.exe` is a console program: started from Explorer or the start menu, a console window opens next to the
game window and closes with it; started by the installer's "Start the game" it has none (`DETACHED_PROCESS`, the
output goes nowhere). Since session 21 everything it prints also goes to `sakurawars5.log` (`src/main/pc_log.cpp`:
stdout and stderr through one pipe, copied to the original stream and to the file by a thread; stdout and stderr
are made unbuffered, because the Windows CRT buffers both fully when they are not a console; an unhandled exception
or `abort()` drains the pipe into the file first), so a run without a console leaves its log behind.

## Packaging

What gets released is the installer: `installer/package.py windows` from `build-release-windows/`, one program
`dist/SakuraWarsV-setup-VERSION-windows-x64.exe` (`docs/installer.md`, `docs/release.md`).

For testing on your own machines only, **not for release** (the folders contain the compiled game):

```sh
tools/package_windows.sh [BUILD_DIR [OUT_DIR]]   # default build-release-windows -> dist/dev-only/SakuraWarsV-windows-x86/
tools/package_linux.sh   [BUILD_DIR [OUT_DIR]]   # default build-release-linux   -> dist/dev-only/SakuraWarsV-linux-i686/
```

`dist/` is gitignored. Each folder gets a `NOT-FOR-RELEASE.txt`, and no archive is made. Both write `README.txt`
(how to extract your own disc and point the program at it, where saves go, controls summary, options, pointer
to the deviations list), `CONTROLS.md`, `DEVIATIONS.md` (text of `docs/deviations/README.md` without its
picture), aurora's licence and `sakurawars5.ini.example`. No game data and no game art: the scripts refuse to
finish if a disc image, picture, save file or game asset is in the output. The Windows script follows the import
tables of the exe and of every DLL it copies: a DLL that is neither a Windows system DLL nor next to the exe is
an error, and so is any import of the VC++ runtime DLLs; it also checks `LARGE_ADDRESS_AWARE` and i386. The
Linux script ships the stripped executable only and lists the 32-bit libraries and the 32-bit Vulkan driver
packages the user needs. Both report strings in the binaries that contain the builder's home directory.

The packaged Windows folder was run under wine from its own directory with only a `sakurawars5.ini`
(`data=`, `backend=vulkan`): boots and renders (2026-11-26, a build before the release configuration).

## CI (`.gitlab-ci.yml`)

Session 20 replaced the earlier pipeline (platform layers only, no packages) with the release pipeline described in
[release.md](release.md): nothing on an ordinary push; `checks` on any tag or manual pipeline; on a protected `v*` tag or a web pipeline the jobs `linux` and
`windows` run `tools/ci_build.sh`, which builds the release configuration from a clean checkout with placeholder
asset includes (no disc) and packages it; the Windows job is the developers' cross build (clang-cl, xwin), and it
refuses to fetch Microsoft's CRT/SDK unless the project has set `ACCEPT_MICROSOFT_LICENCE=yes`. The Windows package
is one program, `SakuraWarsV-setup-VERSION-windows-x64.exe` ([installer.md](installer.md), "The Windows package:
one program"). The pipeline has run successfully on GitLab's runners (`checks`, `linux`, `windows`, `sums`, from a
manual run); `upload` and `release` have not run yet (no release tag). Details: release.md.

## Native Windows (not tried)

In an x86 developer prompt: `cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl
-DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_C_COMPILER_TARGET=i686-pc-windows-msvc
-DCMAKE_CXX_COMPILER_TARGET=i686-pc-windows-msvc -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
-DSWV_DECOMP_DIR=...`. `cmake/windows.cmake` refuses `cl.exe` (the game code needs GNU C extensions);
`llvm-objcopy`/`llvm-nm` must be on `PATH` (LLVM's `bin`).

## Background (research before the build)

- **Why not MinGW:** Dawn has no MinGW support (no `MINGW` handling in the pinned rev `1155e0ed`; its D3D backends
  use WRL `ComPtr`, `__uuidof` and D3D12/DXGI headers mingw-w64 only partly provides).
- **Dawn on x86:** D3D12 and D3D11 are supported upstream (32-bit Chrome ships Dawn); shader compilation uses FXC
  (`d3dcompiler_47.dll`, part of Windows) since aurora builds with `DAWN_USE_BUILT_DXC=OFF`. Vulkan needs a 32-bit
  loader/ICD, which desktop drivers install. The 32-bit Vulkan patch
  (`dawn-0001-vulkan-32bit-null-handle.patch`) applies on Windows too.
- **Other dependencies:** SDL3 came from `encounter/sdl3-build`'s `SDL3-windows-x86.tar.gz` at first (since
  2026-11-26 it is built from source and linked statically, see above); zlib-ng, libpng,
  freetype, sqlite, zstd, fmt, xxhash, abseil and imgui are built from source. `wbemuuid.lib`, `comsuppw.lib`,
  `ntdll.lib` and `DXGI.lib` (aurora's `system_info.cpp`) are all in the xwin splat.
- xwin's x86 support is "not fully tested" upstream; with the toolchain fixes above it worked as is.

## Refresh: what changed in the tree for Windows (2026-11-26)

Everything added to the port between the first Windows build and main `0d28a0b` (aurora patches 0003/0004,
viewport fit and integer render scale, EFB-copy readback, gamepad handling, cheats / hotkeys / autoplay, the
decomp fixes) compiled for `i686-pc-windows-msvc` unchanged: 0 errors in 941 ninja steps. POSIX-only pieces were
already guarded (`SIGUSR1` dump: `#ifndef _WIN32`). Changes made in the refresh:

| File | Change |
|---|---|
| `platform/gfx/src/screenshot.cpp` (new), `gx_bridge.cpp`, `vi.cpp`, `bridge.hpp`, `include/swv/gfx.h`, `CMakeLists.txt`, `third_party/stb/stb_image_write.h` | portable screenshots (above) |
| `src/main/main.cpp` | screenshots through `swv_gfx_screenshot` (requested one frame ahead so the file is the frame it is named after); `--frames` waits for pending screenshots; F8 does not overwrite existing files; `backend=` in `sakurawars5.ini`; Windows message box when the data root is missing (`SWV_NO_DIALOG` suppresses it) |
| `cmake/aurora.cmake` | Windows: SDL3 from source, static (no `SDL3.dll`, no `VCRUNTIME140.dll`) |
| `tools/package_windows.sh`, `tools/package_linux.sh`, `tools/package_common.sh` (new), `.gitignore` (`/dist/`) | packaging |

The existing build directory was reused by removing its `CMakeCache.txt` and configuring it with `-S` pointing at
the main tree: the FetchContent sources and Dawn's objects stay valid (same absolute paths), so only aurora, the
platform layers and the game were recompiled.

## Graphics backend (session 23)

Decision: "Make Vulkan the Windows default with the fallback and settings row." Vulkan was the backend almost all
testing used (Linux natively, the Windows build under Wine); on Direct3D 12 every new pipeline is two FXC compiles
(below), which made the first scenes slow on the test PC.

- **Default (Automatic):** Vulkan, else Direct3D 12, else Direct3D 11. aurora tries exactly this order (patch
  `aurora-0007-backend-order.patch`; before it, aurora tried D3D12, Vulkan, D3D11 and then its Null backend, a
  black window). The log line `[display] backend: ...` names the backend, the adapter, and every backend that was
  passed over with its reason, e.g. `Vulkan unavailable (no Vulkan driver installed: vulkan-1.dll not found),
  using Direct3D 12`.
- **Forcing one:** PC Settings → Display → Graphics backend (Automatic / Vulkan / Direct3D 12 / Direct3D 11,
  next start), `backend=vulkan|d3d12|d3d11` in `sakurawars5.ini`, `--set backend=...` or `SWV_BACKEND=...` for one
  run. A forced backend is tried first; if it cannot start, the others follow and the row and the log say so.
- **Why a missing Vulkan cannot hurt:** the exe does not import `vulkan-1.dll` (import table: KERNEL32, USER32, ...,
  dxgi, webgpu_dawn.dll; `webgpu_dawn.dll` imports only KERNEL32 / USER32 / `api-ms-win-core-*`). Dawn opens the
  loader with `LoadLibraryExA("vulkan-1.dll", LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)` at run time (`DynamicLib.cpp`); a
  missing one is `Windows Error: 126` in the log and the next backend is tried. The port also sets
  `SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX)` at start.
- **Adapters:** every backend asks for the high-performance adapter (Dawn sorts Vulkan adapters discrete >
  integrated > CPU; on D3D it uses `EnumAdapterByGpuPreference(HIGH_PERFORMANCE)`), so a laptop with integrated +
  discrete GPU gets the discrete one on Vulkan as on D3D12. A CPU adapter (WARP / "Microsoft Basic Render Driver",
  llvmpipe, SwiftShader) is refused (aurora's `allowCpuAdapter` is off), so it never wins over a hardware Direct3D
  12 adapter. Automatic also refuses Microsoft's Vulkan-on-D3D12 layer (Mesa "Dozen", vendor 0x1414): Direct3D
  12 is then used directly.
- **After start-up:** device lost or a WebGPU error in the first 600 frames on an automatically chosen backend, a
  crash inside a backend's start, or a start that never reaches frame 600 (marker file `sakurawars5.starting`):
  that backend is written to `backend_auto_avoid=` and tried last from the next start on. Nothing works at all:
  a dialog and exit status 4. Details: `docs/options.md`, "Graphics backend".
- **Caches:** one Dawn cache file per backend (`dawn_cache.db` for Vulkan, `dawn_cache_d3d12.db`,
  `dawn_cache_d3d11.db`), the pipeline list is shared (`docs/gfx_bridge.md`, "The caches").

Under Wine (11.22, private prefix, RX 7900 GRE through winevulkan): Automatic runs on Vulkan; `vulkan-1.dll`
disabled (`WINEDLLOVERRIDES=vulkan-1=d`): Vulkan `no Vulkan driver installed`, Direct3D 12 `D3D12CreateDevice
failed with E_FAIL` (vkd3d needs Vulkan), Direct3D 11 then either crashes inside wined3d's device creation or
starts and fails at the first FXC compile (Wine's `d3dcompiler_47`); both end with a message and exit status 4.
`backend=d3d12` with Vulkan present: `D3D12 create fence handle failed with E_NOTIMPL`, then Vulkan.

**Real Windows status:** on one NVIDIA machine (Quadro T2000): Vulkan (chosen by Automatic) and Direct3D 11
(chosen in the row) run the game; Direct3D 12 ran it in sessions 21 / 22, before the pipeline changes, and has not
been run since. The fallback has not been seen on a real machine without a Vulkan driver, and no AMD or Intel GPU
has been tried. What to look at: the `[display] backend` lines of `sakurawars5.log`.

## Direct3D 12 shader compiles (session 22)

On the first run on real Windows (Quadro T2000, Direct3D 12, 6x) the first battle stayed black for a few seconds: aurora
skipped every draw whose render pipeline was not compiled yet, and on Direct3D 12 each pipeline is an HLSL compile
with FXC (`d3dcompiler_47.dll` of Windows; the build has no DXC, `DAWN_USE_BUILT_DXC=OFF`). The port now ships a
pre-warm list compiled in the background from start-up, compiles on several threads and lets draws wait for their
pipeline instead of dropping them; details, measurements and the reasoning for D3D12 (which could not be run here:
under Wine D3D12 fails in device creation) in `docs/gfx_bridge.md`, "Pipelines and caches". To check on Windows:
the `[gfx] pipelines` / `[gfx] pipeline warm-up done` / `[gfx] frame F: waited ...` lines of `sakurawars5.log`.

## Not verified without a real Windows machine

This list was written while the build had run under Wine only. Since then the port has run on one real Windows PC
(NVIDIA Quadro T2000; see the top of this file); the notes in brackets say what that settled. Still open:

1. **That it starts at all** [settled for that one PC: it installs and starts]: the PE loader honouring the fixed image base with `/LARGEADDRESSAWARE`, and
   `VirtualAlloc` getting exactly 0x80000000 and 0x90000000 (MEM1/MEM2). On 64-bit Windows a large-address-aware
   32-bit process has 4 GB and these ranges are normally free, but injected DLLs (antivirus, overlays, GPU
   driver user-mode parts) can land there before the constructor in `mem_map.cpp` runs. On 32-bit Windows the
   addresses are kernel space unless booted with 3 GB user space, and even then 0x90000000 is tight: treat 32-bit
   Windows as unsupported until tried.
2. **Direct3D 12 and Direct3D 11** (the fallbacks since session 23): device creation, FXC (`d3dcompiler_47.dll`)
   compiling every shader Tint generates for the game's TEV configurations (compile time, stutter, FXC limits),
   presentation, the EFB-copy and screenshot readback paths. Under wine neither backend gets as far as drawing.
   On real Windows (NVIDIA Quadro T2000): Direct3D 11 runs the game; Direct3D 12 ran it before session 22's pipeline
   changes and has not been run since.
3. **Vulkan with Windows drivers** (NVIDIA / AMD / Intel 32-bit ICDs through `vulkan-1.dll`), the default since
   session 23: runs on the NVIDIA PC above; AMD and Intel drivers not tried. The automatic fallback on a machine
   without a Vulkan driver has been tested under wine only (by disabling `vulkan-1.dll`).
4. **Audio through real WASAPI**: device open works under wine; latency, sample-rate conversion, device changes
   and the sound of a whole session were not listened to on Windows (nor under wine: the long run was silent).
5. **Input**: gamepads through XInput / DirectInput / GameInput / HIDAPI (hot-plug, the B-on-East mapping), the
   mouse pointer mapping with Windows DPI scaling, IME / keyboard layouts. No device was attached under wine.
6. **Window behaviour**: high-DPI displays (aurora's framebuffer size against the window size and the integer
   render scale), resizing, fullscreen, minimise / restore (surface loss), focus loss, multiple monitors,
   closing the window (routes to the game's power callback). Session 21 checked under Wine (virtual desktop,
   100 % and 150 % via `LogPixels`): first start centred with its title bar, 1280x960 on the 1920x1080 desktop,
   restored size and position on the next start, the picture filling the window at both scales. On real Windows
   the first run (100 %, 1920x1080) showed the top-left bug that session 21 fixed; other scales and multiple
   monitors have not been tried there.
7. **Timing**: `VIWaitForRetrace` pacing with the Windows timer resolution (`sleep_for` of 1-15 ms granularity),
   Win32 thread scheduling of the emulated Wii threads (`os_sched.cpp`), frame pacing with a compositor.
8. **Files**: non-ASCII and long paths are handled since session 25 (section "File names"), checked under Wine
   only (Wine has no MAX_PATH limit of its own, so the `\\?\` handling is exercised but the limit it avoids is
   not). Also open: data on other drives / read-only media, antivirus slowing the many small reads.
9. **A clean machine**: that no DLL beyond Windows' own is needed. The import tables say so (checked by the
   packaging script), but only a Windows install without developer tools proves it.
10. **A native Windows build** (clang-cl in an x86 developer prompt, as described above). CI does not cover it.
11. Long play sessions: later episodes were played on Linux only.
