#!/bin/bash
# tools/package_linux.sh [BUILD_DIR [OUT_DIR]]
# Assembles a distributable folder for the 32-bit Linux build:
#   dist/SakuraWarsV-linux-i686/    sakurawars5 (stripped), README.txt (incl. the 32-bit Vulkan driver and
#                                   library requirements), CONTROLS.md, DEVIATIONS.md, sakurawars5.ini.example
# No game data, no game art, and no system libraries: the 32-bit Vulkan driver, loader and SDL3 come from the
# user's distribution (the README says which packages). BUILD_DIR defaults to build in the port root; use a
# Release build (-DCMAKE_BUILD_TYPE=Release -DSWV_DEFAULT_DATA_ROOT=). dist/ is gitignored.
set -euo pipefail
. "$(dirname "$0")/package_common.sh"

BUILD=${1:-$PORT_ROOT/build}
OUT=${2:-$PORT_ROOT/dist/SakuraWarsV-linux-i686}
[ -f "$BUILD/sakurawars5" ] || die "no sakurawars5 in $BUILD (usage: $0 [BUILD_DIR [OUT_DIR]])"
file -b "$BUILD/sakurawars5" | grep -q "ELF 32-bit.*Intel" || die "$BUILD/sakurawars5 is not a 32-bit x86 ELF"

rm -rf "$OUT"; mkdir -p "$OUT"
cp "$BUILD/sakurawars5" "$OUT/sakurawars5"
strip --strip-all "$OUT/sakurawars5"
chmod 755 "$OUT/sakurawars5"

# Shared libraries the exe needs. Anything outside the usual system set, or recorded with an absolute path,
# would not be found on another machine.
needed=$(readelf -d "$OUT/sakurawars5" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')
for n in $needed; do
  case "$n" in
    /*) die "NEEDED entry with an absolute path: $n" ;;
    libSDL3.so.*|libc.so.*|libm.so.*|libstdc++.so.*|libgcc_s.so.*|libdl.so.*|libpthread.so.*|librt.so.*|ld-linux.so.*| \
    libX11.so.*|libX11-xcb.so.*|libxcb.so.*|libwayland-client.so.*|libatomic.so.*| \
    libz.so.1|libzstd.so.1|libpng16.so.16|libfreetype.so.6) ;;  # named in the README (package_common.sh)
    *) echo "package: NOTE: sakurawars5 needs $n: make sure the README names the package that provides it" >&2 ;;
  esac
done
if readelf -d "$OUT/sakurawars5" | grep -Eq 'RPATH|RUNPATH'; then
  echo "package: NOTE: the executable has an RPATH/RUNPATH: $(readelf -d "$OUT/sakurawars5" | grep -E 'RPATH|RUNPATH' | sed 's/.*\[\(.*\)\]/\1/')" >&2
fi

pkg_readme linux > "$OUT/README.txt"
{ echo; echo "Shared libraries this build was linked against (32-bit versions needed):"; for n in $needed; do echo "  $n"; done
  echo "The Vulkan loader (libvulkan.so.1, 32-bit) is opened at run time and is not in that list."; } >> "$OUT/README.txt"
printf '# Copy to sakurawars5.ini and set the path of the "files" folder extracted from your own disc\n# (the folder that contains DISK1). Lines that do not start with a known key are ignored.\ndata=/home/you/SakuraWarsV/DATA/files\n' > "$OUT/sakurawars5.ini.example"
pkg_docs "$OUT"
pkg_check_no_game_data "$OUT"
pkg_check_paths "$OUT/sakurawars5"

echo "package: $OUT"
( cd "$OUT" && ls -l )
( cd "$(dirname "$OUT")" && tar -czf "$(basename "$OUT").tar.gz" "$(basename "$OUT")" )
echo "package: $(dirname "$OUT")/$(basename "$OUT").tar.gz"
