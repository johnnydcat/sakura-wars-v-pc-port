#!/bin/bash
# tools/package_windows.sh [BUILD_DIR [OUT_DIR]]
#
# DEVELOPMENT ONLY: the folder contains the compiled game and is NOT a release artifact (see
# tools/package_common.sh). A release is the installer: installer/package.py.
#
# Assembles a test folder for the 32-bit Windows build (docs/windows_build.md):
#   dist/dev-only/SakuraWarsV-windows-x86/   sakurawars5.exe, the DLLs it imports that are not part of Windows,
#                                            README.txt, CONTROLS.md, DEVIATIONS.md, sakurawars5.ini.example,
#                                            NOT-FOR-RELEASE.txt
# No game data, no game art. BUILD_DIR defaults to build-release-windows in the port root
# (tools/build_release.sh windows); dist/ is gitignored.
# The DLL list is taken from the import tables (llvm-objdump -p), not from "every DLL in the build dir":
# anything imported that is neither next to the exe nor a Windows system DLL is an error.
set -euo pipefail
. "$(dirname "$0")/package_common.sh"

BUILD=${1:-$PORT_ROOT/build-release-windows}
OUT=${2:-$PORT_ROOT/dist/dev-only/SakuraWarsV-windows-x86}
[ -f "$BUILD/sakurawars5.exe" ] || die "no sakurawars5.exe in $BUILD (usage: $0 [BUILD_DIR [OUT_DIR]])"
OBJDUMP=$(command -v llvm-objdump || command -v objdump) || die "llvm-objdump not found"

# DLLs every supported Windows (10/11, x86 or WoW64) has in System32/SysWOW64
is_system_dll() {
  case "${1,,}" in
    kernel32.dll|user32.dll|gdi32.dll|advapi32.dll|shell32.dll|ole32.dll|oleaut32.dll|ntdll.dll|dxgi.dll|winmm.dll| \
    imm32.dll|version.dll|setupapi.dll|shlwapi.dll|ws2_32.dll|bcrypt.dll|crypt32.dll|cfgmgr32.dll|hid.dll|dbghelp.dll| \
    d3d11.dll|d3d12.dll|d3dcompiler_47.dll|dwmapi.dll|uxtheme.dll|comctl32.dll|comdlg32.dll|userenv.dll|powrprof.dll| \
    psapi.dll|iphlpapi.dll|wbemuuid.dll|rpcrt4.dll|secur32.dll|winhttp.dll|msvcrt.dll|api-ms-win-core-*.dll| \
    api-ms-win-crt-*.dll|ucrtbase.dll) return 0 ;;
  esac
  return 1
}
imports() { "$OBJDUMP" -p "$1" | sed -n 's/^[[:space:]]*DLL Name: //p' | sort -fu; }

rm -rf "$OUT"; mkdir -p "$OUT"
cp "$BUILD/sakurawars5.exe" "$OUT/"
# the pipeline pre-warm list (docs/gfx_bridge.md, "Pipelines and caches"), when the build made one
[ -f "$BUILD/initial_pipeline_cache.db" ] && cp "$BUILD/initial_pipeline_cache.db" "$OUT/"
queue=("$OUT/sakurawars5.exe"); shipped=()
while [ ${#queue[@]} -gt 0 ]; do
  f=${queue[0]}; queue=("${queue[@]:1}")
  while read -r dll; do
    [ -n "$dll" ] || continue
    is_system_dll "$dll" && continue
    case "${dll,,}" in
      vcruntime140*.dll|msvcp140*.dll|concrt140.dll|vcomp140.dll)
        die "$(basename "$f") imports $dll: that needs the Visual C++ redistributable. Build with the static CRT and static SDL3 (the defaults of cmake/toolchain-i686-windows-clangcl.cmake and cmake/aurora.cmake)." ;;
    esac
    src=$(find "$BUILD" -maxdepth 1 -iname "$dll" -print -quit)
    [ -n "$src" ] || die "$(basename "$f") imports $dll, which is neither a Windows system DLL nor in $BUILD"
    if [ ! -f "$OUT/$(basename "$src")" ]; then
      cp "$src" "$OUT/"; shipped+=("$(basename "$src")"); queue+=("$OUT/$(basename "$src")")
    fi
  done < <(imports "$f")
done

# sanity: 32-bit, large-address-aware (MEM1/MEM2 live at 0x80000000 / 0x90000000)
"$OBJDUMP" -p "$OUT/sakurawars5.exe" | grep -qi "large address aware" || die "sakurawars5.exe is not LARGEADDRESSAWARE"
"$OBJDUMP" -f "$OUT/sakurawars5.exe" | grep -qi "i386" || die "sakurawars5.exe is not a 32-bit x86 image"

pkg_readme windows | sed 's/$/\r/' > "$OUT/README.txt"
printf '; Copy to sakurawars5.ini and set the path of the "files" folder extracted from your own disc\r\n; (the folder that contains DISK1).\r\ndata=D:\\Games\\SakuraWarsV\\DATA\\files\r\n; Graphics backend, if the default (auto: Vulkan, else Direct3D 12, else Direct3D 11) gives trouble\r\n;backend=d3d12\r\n' > "$OUT/sakurawars5.ini.example"
pkg_docs "$OUT"
pkg_check_no_game_data "$OUT"
pkg_check_paths "$OUT"/*.exe "$OUT"/*.dll
pkg_dev_only "$OUT"

echo "package: $OUT"
echo "package: shipped DLLs: ${shipped[*]:-none}"
( cd "$OUT" && ls -l )
# no archive: this folder is for testing, not for distribution (NOT-FOR-RELEASE.txt)
