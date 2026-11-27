#!/bin/bash
# tools/build_release.sh linux|windows [--deps-from BUILD_DIR] [--jobs N] [-- extra cmake arguments]
#
# The one command for a release build of the port (docs/installer.md, "Release builds"):
#   build-release-linux/     i686 Linux, clang -m32            (cmake/toolchain-i686-linux.cmake)
#   build-release-windows/   i686 Windows, clang-cl + lld-link cross build against the xwin splat
#                            (cmake/toolchain-i686-windows-clangcl.cmake, docs/windows_build.md)
# Both: CMAKE_BUILD_TYPE=Release (no debug information), no default data root, SWV_RELEASE_BUILD=ON
# (cmake/release.cmake: no absolute path of this machine in any object, /Brepro on Windows), __DATE__/__TIME__
# pinned to the last commit (SOURCE_DATE_EPOCH). The script ends by searching what it built for the home
# directory and the user name of whoever runs it, and fails if either is found.
#
# These directories are the input of installer/package.py, which makes the release archives:
#   tools/build_release.sh linux   && python3 installer/package.py linux
#   tools/build_release.sh windows && python3 installer/package.py windows --llvm-win DIR
#
# --deps-from BUILD_DIR: do not download the dependencies again; copy the already fetched (and patched) source
#   trees BUILD_DIR/_deps/*-src of another build directory of the same platform into the release directory and
#   configure with FETCHCONTENT_FULLY_DISCONNECTED=ON. The sources then sit where a fresh build has them, so the
#   result does not depend on where they came from. Without it the first configure fetches Dawn (and its
#   third_party), fmt, xxHash, Tracy, Dear ImGui, SQLite, on Windows also SDL3, zlib-ng, libpng, FreeType, zstd.
# The game is part of the build (the decomp checkout with its extracted asset includes is needed, README.md):
# package.py takes the game's compile commands and the link line from it. The game objects themselves are never
# shipped.
set -euo pipefail
ROOT=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)

usage() { sed -n '2,4p' "$0" | sed 's/^# \{0,1\}//' >&2; exit 2; }
[ $# -ge 1 ] || usage
TARGET=$1; shift
DEPS_FROM=; JOBS=; EXTRA=()
while [ $# -gt 0 ]; do
  case "$1" in
    --deps-from) DEPS_FROM=$2; shift 2 ;;
    --jobs) JOBS=$2; shift 2 ;;
    --) shift; EXTRA=("$@"); break ;;
    *) usage ;;
  esac
done
case "$TARGET" in
  linux)   TOOLCHAIN=$ROOT/cmake/toolchain-i686-linux.cmake;           OUTPUTS=(sakurawars5) ;;
  windows) TOOLCHAIN=$ROOT/cmake/toolchain-i686-windows-clangcl.cmake; OUTPUTS=(sakurawars5.exe webgpu_dawn.dll) ;;
  *) usage ;;
esac
B=$ROOT/build-release-$TARGET

if [ -n "$DEPS_FROM" ]; then
  [ -d "$DEPS_FROM/_deps" ] || { echo "build_release: $DEPS_FROM/_deps not found" >&2; exit 1; }
  mkdir -p "$B/_deps"
  for src in "$DEPS_FROM"/_deps/*-src; do
    name=$(basename "$src")
    case "$name" in *_prebuilt-src) continue ;; esac   # prebuilt packages of other configurations
    if [ ! -d "$B/_deps/$name" ]; then
      echo "build_release: copying $name from $DEPS_FROM"
      cp -a --reflink=auto "$src" "$B/_deps/$name.tmp" && mv "$B/_deps/$name.tmp" "$B/_deps/$name"
    fi
  done
  EXTRA=(-DFETCHCONTENT_FULLY_DISCONNECTED=ON "${EXTRA[@]}")
fi

# __DATE__ / __TIME__ (and anything else that asks the clock through the compiler): the last commit, not now
if [ -z "${SOURCE_DATE_EPOCH:-}" ]; then
  SOURCE_DATE_EPOCH=$(git -C "$ROOT" log -1 --format=%ct 2>/dev/null || echo 0)
fi
export SOURCE_DATE_EPOCH

cmake -S "$ROOT" -B "$B" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
  -DSWV_RELEASE_BUILD=ON \
  -DSWV_DEFAULT_DATA_ROOT= \
  "${EXTRA[@]}"
ninja -C "$B" ${JOBS:+-j "$JOBS"} sakurawars5

# ---- what was built must not name this machine's user
me=$(id -un)
home=${HOME%/}
fail=0
scan() {  # scan NAME < data: count lines with the home directory or "/USER/" (also with backslashes)
  local n
  n=$(LC_ALL=C grep -a -c -F -e "$home" -e "/$me/" -e "\\$me\\" || true)
  if [ "${n:-0}" -gt 0 ]; then
    echo "build_release: $1 names this machine's user ($n line(s) with the home directory or /$me/)" >&2
    fail=1
  fi
}
for o in "${OUTPUTS[@]}"; do
  [ -f "$B/$o" ] || { echo "build_release: $B/$o was not built" >&2; exit 1; }
  scan "${B##*/}/$o" < "$B/$o"
done
# The static libraries are what installer/package.py links the shipped platform part from. Their members'
# contents are searched, not the archive's own member table: llvm-lib records each member's object path there
# (for the decomp's sources an absolute one), and that table is not part of anything linked from the library.
AR=$(command -v llvm-ar || command -v ar)
while IFS= read -r -d '' lib; do
  case "$lib" in */libswv_game.a|*/swv_game.lib) continue ;; esac
  scan "${lib#"$ROOT"/} (members)" < <("$AR" p "$lib")
done < <(find "$B" \( -name '*.a' -o -name '*.lib' \) -type f -print0)
[ $fail = 0 ] || { echo "build_release: FAILED: build paths in the outputs (see above)" >&2; exit 1; }
echo "build_release: $B: ${OUTPUTS[*]} built; no home directory and no user name in the outputs or the libraries"
