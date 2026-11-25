# 32-bit Windows build (workstream H)

Status (2026-11-25): **the whole port builds for `i686-pc-windows-msvc` with clang-cl + lld-link, cross-compiled
from Linux against an xwin splat, and runs under wine 11.21.** `sakurawars5.exe` (PE32, i386,
`LARGE_ADDRESS_AWARE`, image base 0x400000) maps MEM1/MEM2 at 0x80000000/0x90000000, renders through Dawn's
Vulkan backend (winevulkan → RADV) at 59.9 fps, and with the bring-up input script reaches the same point as the
Linux build: wrist strap → save prompt (save created) → SEGA logo → opening movie (Sofdec, subtitles) → title
(BGM 28) → main menu (BGM 4) → New Game → first ADV scene with text (BGM 46). `tools/rvl_test`: 150 checks
passed, 0 failed under wine.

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

Output in `build-win32/`: `sakurawars5.exe` (7.8 MB), `webgpu_dawn.dll` (12.6 MB, Dawn is built shared on
Windows, aurora's default), `SDL3.dll` (2.4 MB, aurora's prebuilt `SDL3-windows-x86` package). The DLLs are
copied next to the exe by aurora's `aurora_copy_runtime_dlls()`. The CRT is linked statically (`/MT`), so no
VC++ redistributable is needed. Imports: SDL3, webgpu_dawn, KERNEL32, ole32, OLEAUT32, ntdll, dxgi, USER32,
SHELL32, IMM32.

Time and size: configure about 60 s the first time (Dawn fetch), a full build about 5 min on 16 threads
(2216 ninja steps); `build-win32/` is 1.8 GB.

### What the build needed (all Windows-specific or no-ops elsewhere)

| File | Change |
|---|---|
| `cmake/toolchain-i686-windows-clangcl.cmake` (new) | clang-cl/lld-link/llvm-lib/llvm-rc/llvm-mt, `--target=i686-pc-windows-msvc` (also inside `CMAKE_C_FLAGS`, because libpng's `genout.cmake` runs the compiler by hand without `CMAKE_C_COMPILER_TARGET`), `/imsvc` splat headers and `/libpath` splat libs **unquoted** (genout splits the flags as a list), static CRT (`MultiThreaded`, also for Debug: a splat has no debug CRT), `CMAKE_TRY_COMPILE_CONFIGURATION Release`, find-root on the splat so no Linux package or `.pc` file is picked up |
| `cmake/windows.cmake` (new, included by the top-level `CMakeLists.txt` on WIN32) | translates the GNU-driver options of the game/platform targets to clang-cl: `-include F` → `/FIF`, `-fno-exceptions` → `/EHs-c-`, `-fno-rtti` → `/GR-`, `-fno-strict-return` → `/clang:-fno-strict-return`, `-Wall/-Wextra` → `/clang:-Wall/-Wextra` (clang-cl's `-Wall` is `-Weverything`), **drops `-malign-double`**; adds `-Wno-error=c++11-narrowing` to the game's C++ (see below) and `_CRT_SECURE_NO_WARNINGS`/`NOMINMAX` to the platform layers |
| `CMakeLists.txt` | WIN32 branch for `sakurawars5`: `/LARGEADDRESSAWARE /DYNAMICBASE:NO`, `legacy_stdio_definitions` (the game declares `vsprintf` & co. itself; in the UCRT they are header inlines), `aurora_copy_runtime_dlls`. New option `SWV_WITH_GAME` (default ON; OFF builds aurora + platform layers only, for CI) |
| `platform/CMakeLists.txt` | skip `swv_rvl` when there is no decomp checkout (CI) |
| `platform/gfx/CMakeLists.txt` | renamed archive names from `CMAKE_STATIC_LIBRARY_PREFIX/SUFFIX` (`aurora_core.lib`, not `libaurora_core.a`); no `$<LINK_GROUP:RESCAN>` with MSVC-style linkers (unsupported, and not needed: link.exe/lld-link resolve across archives in any order); `--symbol-prefix _` to the rename tool on 32-bit Windows |
| `platform/gfx/tools/aurora_rename.py` | `--symbol-prefix`: on i686 COFF C symbols carry a leading `_` (`_GXBegin`); names are matched without it and renamed with it. **`llvm-objcopy --redefine-syms` works on COFF `.lib` archives** (the renamed `aurora_*.lib` link, and the bridge calls `_aurora_GX*`) |
| `cmake/patches/aurora-0002-windows-x86.patch` (new) | `lib/system_info.cpp`: `<Wbemidl.h>` → `<wbemidl.h>` (the SDK file is `WbemIdl.h`; only xwin's lowercase symlink matches on a case-sensitive file system; same file on Windows). `include/dolphin/ppc_math.h`: `ppc_clz64` used `_BitScanReverse64`, which does not exist on 32-bit x86: two `_BitScanReverse` |
| `platform/compat/pc_compat.h`, `tools/pc_xform.py` | the `.ctors` entries go to `SWV_CTORS_SECTION`: `.init_array` (ELF) or `.CRT$XCU` (COFF: the CRT's C++ initialiser table). 124 `.CRT$XCU` entries in the exe |
| `tools/ldscript_aliases.py` | the generated thunk asm starts with `.att_syntax`: clang-cl parses file-scope asm as Intel syntax by default |
| `platform/snd/src/snd_file.cpp` | `#ifdef _WIN32`: `std::filesystem` directory scan instead of `opendir/readdir`, `_stricmp`, `_fseeki64`, `S_ISDIR` |
| `platform/snd/src/snd_nw4r.cpp` | `#ifdef _WIN32`: `std::this_thread::sleep_for` instead of `nanosleep` |
| `src/main/main.cpp` | `#ifdef _WIN32`: `<windows.h>`/`<process.h>` instead of `<unistd.h>`, `GetModuleFileNameA` instead of `readlink("/proc/self/exe")`, `S_ISDIR`; new env `SWV_BACKEND=d3d11\|d3d12\|vulkan\|null` (portable) |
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
export SWV_SAVE_DIR='Z:\path\to\save'      # else %APPDATA%\SakuraWarsV in the prefix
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

Boot log: `[boot] aurora backend 4, window 640x480`, `Mem1:80760720 817E3840 1083120 16MB`,
`(CMLS)/GameFileCreate > Success`, `GnkMsPlayBGM Id[28]` (title), `Id[4]` (menu),
`MARS:Script :0x90020980-0x900a097f`, `GnkMsPlayBGM Id[46]` (first ADV scene). Same input script as
`docs/bringup.md` (`--input 2500:a:8 --input 3000:a:8`, then A every 400 frames from 9200), 15,600 frames.
Also logged (not compared with a Linux run): `ROFS work is not enough` (ROFS images are not used, `cri.md`)
and `[GnuFile][War]Cache write error`.

`--screenshot` uses ImageMagick `import` on the SDL X11 window and does not work for a Windows build; capture the
wine desktop window from the host instead (`xprop -root _NET_CLIENT_LIST`, then `import -window <id>`).

## CI (`.github/workflows/build.yml`, untested until pushed)

The game TUs cannot be built in CI: they come from the decomp checkout and `#include` assets its build extracts
from the disc. Both jobs configure with `-DSWV_WITH_GAME=OFF` (aurora + Dawn from source, the renamed aurora
archives and `swv_gfx`, `swv_cri`, `swv_snd`; `swv_rvl` is skipped without the decomp) and build the aurora smoke
test:
- **windows-x86**: `windows-latest`, `ilammy/msvc-dev-cmd@v1` with `arch: x86`, clang-cl from the runner's LLVM
  with `-DCMAKE_C(XX)_COMPILER_TARGET=i686-pc-windows-msvc`, Ninja, static CRT. Runs `aurora_smoke.exe --null`
  (allowed to fail: needs a desktop session) and uploads the exe + DLLs.
- **linux-i686**: `archlinux:latest` container with `[multilib]`, the lib32 packages of the dev host, the existing
  `cmake/toolchain-i686-linux.cmake`.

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
- **Other dependencies:** SDL3 comes from `encounter/sdl3-build`'s `SDL3-windows-x86.tar.gz`; zlib-ng, libpng,
  freetype, sqlite, zstd, fmt, xxhash, abseil and imgui are built from source. `wbemuuid.lib`, `comsuppw.lib`,
  `ntdll.lib` and `DXGI.lib` (aurora's `system_info.cpp`) are all in the xwin splat.
- xwin's x86 support is "not fully tested" upstream; with the toolchain fixes above it worked as is.
