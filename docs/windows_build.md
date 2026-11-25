# 32-bit Windows build: options and recommendation

Status: research only (2026-11-25). Nothing was installed. Workstream B.

## Recommendation

1. **Primary: clang-cl + lld-link targeting `i686-pc-windows-msvc`, using the
   MSVC CRT and Windows SDK.** Run it in two places:
   - **CI and release builds:** GitHub Actions `windows-latest`, either MSVC
     `cl.exe` x86 or the bundled clang-cl, through
     `ilammy/msvc-dev-cmd@v1` with `arch: x86`. aurora's own CI uses this same
     setup (x64), so it is the configuration aurora and Dawn are tested
     against.
   - **Local cross builds from this Linux box:** clang-cl with a Windows
     SDK/CRT splat downloaded by [xwin](https://github.com/Jake-Shadle/xwin)
     (`xwin --arch x86 --accept-license splat --output ~/.xwin`). The LLVM
     side (`clang-cl`, `lld-link`, `llvm-rc`, `llvm-mt`, `llvm-lib`) is
     already installed. `wine` is installed too, so the result can be
     smoke-tested locally.
2. **Not recommended: llvm-mingw i686 (or MinGW-w64 GCC).** Dawn has no MinGW
   support. Its source tree (rev `1155e0ed`, the one aurora pins) contains no
   `MINGW` handling at all. Its D3D backends use WRL `ComPtr`, `__uuidof` and
   newer D3D12/DXGI headers that mingw-w64 only partly provides, so we would
   own an unbounded patch set against Dawn. aurora only knows about MinGW for
   downloading the SDL3 MinGW package.

## Why MSVC-ABI x86 fits this port well

- **Struct layout matches the Wii.** On i686 Windows (MSVC ABI, and also
  mingw), `double` and `long long` struct members are 8-byte aligned, the same
  as PowerPC EABI / CodeWarrior. **i686 Linux (SysV) aligns them to 4 bytes.**
  Checked with clang `-fsyntax-only` on `struct{char c; double d;}` and
  `struct{char c; long long q;}`:

  | target | sizeof |
  |---|---|
  | `powerpc-eabi` | 16 / 16 |
  | `i686-windows-msvc` | 16 / 16 |
  | `i686-w64-windows-gnu` | 16 / 16 |
  | `i686-linux-gnu` | **12 / 12** |
  | `i686-linux-gnu -malign-double` | 16 / 16 |

  So Windows needs no special flag, while the **Linux build of game TUs needs
  `-malign-double`** (or explicit `alignas`) wherever the decomp has
  `f64`/`s64`/`OSTime` struct members. `-malign-double` changes the ABI, so
  apply it only to game and platform TUs, never to code that shares structs
  with glibc or libstdc++. Reported to workstream A.
- `long double` is 64-bit on MSVC, which matches CodeWarrior PPC.
- `wchar_t` is 16-bit on Windows and 32-bit on Linux. This matters only if the
  game uses `wchar_t` (the Wii uses `u16` for UTF-16).

## Dawn D3D12 / D3D11 on x86

- Both backends build and run on 32-bit Windows. Chromium ships Dawn
  (WebGPU) in 32-bit Windows Chrome, so x86 is a supported configuration
  upstream. The Dawn sources aurora pins have no x86 exclusions in
  `src/dawn/native/d3d*`. The only architecture checks are in
  `src/utils/platform.h` and test helpers.
- Shader compilation: by default Dawn's D3D12 backend uses **FXC**
  (`d3dcompiler_47.dll`, which ships with Windows 10/11 for x86 and x64).
  `UseDXC` is off unless the platform enables it, and aurora builds with
  `DAWN_USE_BUILT_DXC=OFF`. That means no DXC x86 binaries are needed. If DXC
  is ever wanted, the Windows SDK ships `bin\x86\dxcompiler.dll`.
- The Vulkan backend also works on x86 Windows, given a 32-bit Vulkan loader
  and ICD, which all desktop GPU drivers install.
- aurora's `_aurora_dawn_set_platform_backends()` already enables
  D3D12+D3D11+Vulkan+Null on `WIN32`. With `AURORA_DAWN_PROVIDER=vendor` (no
  x86 prebuilt) those come from Dawn's own CMake defaults on Windows.
- The 32-bit Vulkan fix (`cmake/patches/dawn-0001-vulkan-32bit-null-handle.patch`)
  applies on Windows x86 as well.

## Other dependencies on Windows x86

- **SDL3:** aurora's `AuroraSDL3Provider.cmake` already downloads
  `SDL3-windows-x86.tar.gz` from `encounter/sdl3-build` (verified: the release
  asset for 3.4.20 exists). No work needed.
- zlib-ng, libpng, freetype, sqlite, zstd, fmt, xxhash, abseil and imgui are
  all fetched and built from source by aurora/Dawn. None of them has x86
  problems with MSVC.
- nod (DVD) needs Rust `i686-pc-windows-msvc`, which only matters if we
  enable `AURORA_ENABLE_DVD`. We don't need it.
- aurora links `wbemuuid.lib comsuppw.lib ntdll.lib DXGI.lib` on Windows. All
  of them are in the Windows SDK / MSVC for x86 and in an xwin splat
  (`comsuppw.lib` comes from the MSVC ATL/CRT side; check that xwin includes
  it, and if not, patch `system_info.cpp` to drop the WMI/COM dependency).

## Option comparison

| | MSVC x86 (Windows / CI) | clang-cl + xwin (Linux cross) | llvm-mingw i686 |
|---|---|---|---|
| Dawn D3D12/D3D11 | supported upstream | same headers and libs as MSVC; works in practice for x64, x86 "not fully tested" by xwin | unsupported; patches needed |
| aurora | CI-tested (x64) | same ABI as CI | untested |
| Game code (GCC-isms) | `cl.exe` rejects GNU `asm`, attributes and statement exprs; **use clang-cl** | clang front end, accepts GNU extensions (`-Xclang` or `/clang:` for odd flags) | clang/GCC native |
| Struct layout vs. Wii | matches | matches | matches |
| Needs a Windows machine | yes (or CI) | no | no |
| Install cost | VS Build Tools | `cargo install xwin` (user-level) plus about 1.5 GB SDK splat | about 400 MB toolchain tarball |

Use **clang-cl** even on Windows rather than `cl.exe`: workstream A's
`pc_compat.h` targets GCC/Clang syntax, and clang-cl keeps a single C/C++
dialect across Linux and Windows. In CMake that is `-T ClangCL` with the VS
generator, or `CC=clang-cl CXX=clang-cl` with Ninja.

## Sketch: local cross build (not yet tried)

```sh
# one-time, user-level (reported, not yet done)
cargo install xwin --locked
xwin --accept-license --arch x86 splat --output ~/.xwin --include-debug-libs   # check for comsuppw.lib
# toolchain file cmake/toolchain-i686-windows-clangcl.cmake (to be written in workstream H):
#   CMAKE_SYSTEM_NAME Windows, CMAKE_SYSTEM_PROCESSOR x86
#   CMAKE_C_COMPILER clang-cl, CMAKE_CXX_COMPILER clang-cl, CMAKE_LINKER lld-link
#   CMAKE_RC_COMPILER llvm-rc, CMAKE_MT llvm-mt, CMAKE_AR llvm-lib
#   flags: --target=i686-pc-windows-msvc -fuse-ld=lld /imsvc ~/.xwin/crt/include
#          /imsvc ~/.xwin/sdk/include/{ucrt,um,shared,winrt}
#   link:  /libpath:~/.xwin/crt/lib/x86 /libpath:~/.xwin/sdk/lib/{um,ucrt}/x86
cmake -S tools/aurora_smoke -B build-aurora-win32 -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-windows-clangcl.cmake -DCMAKE_BUILD_TYPE=Release
ninja -C build-aurora-win32 aurora_smoke
wine build-aurora-win32/aurora_smoke.exe --null --frames 60   # D3D via wined3d/vkd3d is optional
```

Known cross-build pitfalls:
- The Windows SDK headers are mixed-case and xwin creates lowercase symlinks.
  Dawn includes `<d3d12.h>`, `<dxgi1_6.h>` and `<windows.h>`, all of which
  are covered.
- Dawn's `fetch_dawn_dependencies.py` and Tint codegen run Python on the host.
  That is fine.
- When cross-compiling, Dawn asks for a host `protoc` unless
  `DAWN_BUILD_PROTOBUF=OFF`. `cmake/aurora.cmake` already sets that (and
  `TINT_BUILD_IR_BINARY=OFF`).

## Sources

- [Building Dawn](https://dawn.googlesource.com/dawn/+/HEAD/docs/building.md) (CMake standalone builds; no MinGW section)
- [xwin](https://github.com/Jake-Shadle/xwin) (`--arch x86|x86_64|aarch|aarch64`, x86 "not fully tested")
- aurora `.github/workflows/build.yml` (MSVC via `ilammy/msvc-dev-cmd`), `cmake/AuroraSDL3Provider.cmake` (SDL3 x86 package)
- Dawn `src/dawn/native/d3d/PlatformFunctions.cpp` (loads `d3dcompiler_47.dll`) and `d3d12/PhysicalDeviceD3D12.cpp` (`UseDXC` default)
