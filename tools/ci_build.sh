#!/bin/bash
# tools/ci_build.sh linux|windows [--release VERSION]
#
# A release package from a clean checkout, with no disc and no file of the game: what the release pipeline runs
# (.gitlab-ci.yml) and what a developer can run to reproduce it (docs/release.md). Everything is fetched by the pins
# of installer/pins.py (and the port's own CMake pins for aurora's dependencies) into $CI_WORK (default .ci/):
#
#   1. the decompilation at DECOMP_COMMIT_FULL, and placeholder asset includes for it (installer/placeholder_assets.py:
#      zeros of the right names and sizes; the real ones come from the player's dol at install time)
#   2. the undub repository at UNDUB_COMMIT_FULL (its patcher is vendored into the package)
#   3. the downloads of installer/fetch_deps.py (Python with Tk, AppImage tools, LLVM for Windows), checked by SHA-256
#   4. tools/build_release.sh TARGET (a release build of the platform part; CMake fetches Dawn, SDL3 and the rest)
#   5. installer/package.py TARGET: the package in dist/, with every content check (no game data or code, no Wii
#      common key, no home path) on what it contains
#
# Windows also needs Microsoft's CRT and Windows SDK, which xwin downloads from Microsoft; that is accepting
# Microsoft's licence, which this script does only with ACCEPT_MICROSOFT_LICENCE=yes (the project owner's decision,
# set in the pipeline's variables). XWIN_DIR names an existing splat instead (a developer's ~/.cache/xwin-x86).
#
# Variables: CI_WORK (default ROOT/.ci), XWIN_DIR, ACCEPT_MICROSOFT_LICENCE, JOBS, DOWNLOADS (default CI_WORK/dl:
# a folder of earlier downloads can be named; each file is checked), DECOMP_SOURCE / UNDUB_SOURCE (a local clone to
# fetch the pinned commits from instead of the URL in installer/pins.py; the commit must be the pinned one either way).
# The decomp and the undub repositories are public. In the pipeline DECOMP_SOURCE is still the decomp's URL with
# the job token (https://gitlab-ci-token:$CI_JOB_TOKEN@gitlab.com/..., from the time the decomp was private); it
# works for a public project too, and without it the URL of installer/pins.py is used (docs/release.md).
set -euo pipefail
ROOT=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)
TARGET=${1:?linux or windows}; shift
RELEASE=
while [ $# -gt 0 ]; do
  case "$1" in
    --release) RELEASE=$2; shift 2 ;;
    *) echo "ci_build: unknown argument $1" >&2; exit 2 ;;
  esac
done
CI_WORK=${CI_WORK:-$ROOT/.ci}
XWIN_DIR=${XWIN_DIR:-}
DOWNLOADS=${DOWNLOADS:-$CI_WORK/dl}
mkdir -p "$CI_WORK" "$DOWNLOADS"
pin() { python3 -c "import sys; sys.path.insert(0, '$ROOT/installer'); import pins; print(pins.$1)"; }
t0=$(date +%s)
step() { echo; echo "== ci_build $TARGET: $* ($(( $(date +%s) - t0 )) s)"; }

checkout() {  # checkout DIR URL COMMIT: DIR holds exactly COMMIT (fetched shallow)
  local dir=$1 url=$2 commit=$3
  if [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null)" != "$commit" ]; then
    rm -rf "$dir"
    git init -q "$dir"
    git -C "$dir" fetch -q --depth 1 "$url" "$commit"
    git -C "$dir" checkout -q FETCH_HEAD
  fi
  [ "$(git -C "$dir" rev-parse HEAD)" = "$commit" ] || { echo "ci_build: $dir is not at $commit" >&2; exit 1; }
}

step "sources"
DECOMP=$CI_WORK/decomp
checkout "$DECOMP" "${DECOMP_SOURCE:-$(pin DECOMP_URL)}" "$(pin DECOMP_COMMIT_FULL)"
python3 "$ROOT/installer/placeholder_assets.py" "$DECOMP"
UNDUB=$CI_WORK/undub
checkout "$UNDUB" "${UNDUB_SOURCE:-$(pin UNDUB_URL)}" "$(pin UNDUB_COMMIT_FULL)"

step "downloads"
only=python-$TARGET,pbs-licence
[ "$TARGET" = linux ] && only=$only,appimagetool,appimage-runtime,appimage-runtime-licence
[ "$TARGET" = windows ] && only=$only,llvm-windows,llvm-licence
python3 "$ROOT/installer/fetch_deps.py" --dir "$DOWNLOADS" --only "$only"

if [ "$TARGET" = windows ]; then
  step "Microsoft CRT and Windows SDK (xwin)"
  if [ -z "${XWIN_DIR:-}" ]; then
    if [ "${ACCEPT_MICROSOFT_LICENCE:-}" != yes ]; then
      echo "ci_build: the Windows build needs Microsoft's CRT and Windows SDK, which xwin downloads under Microsoft's" >&2
      echo "          licence (https://go.microsoft.com/fwlink/?LinkId=2086102). Set ACCEPT_MICROSOFT_LICENCE=yes if you" >&2
      echo "          accept it, or XWIN_DIR to an existing splat." >&2
      exit 1
    fi
    python3 "$ROOT/installer/fetch_deps.py" --dir "$DOWNLOADS" --only xwin
    XWIN_DIR=$CI_WORK/xwin-x86
    if [ ! -f "$XWIN_DIR/crt/include/vcruntime.h" ]; then
      tar -xzf "$DOWNLOADS/$(python3 -c "import sys; sys.path.insert(0, '$ROOT/installer'); import pins; print(pins.FILES['xwin'][0])")" -C "$CI_WORK"
      "$CI_WORK"/xwin-*/xwin --accept-license --arch x86 --cache-dir "$CI_WORK/xwin-cache" splat --output "$XWIN_DIR"
    fi
  fi
  export XWIN_DIR
fi

# The build prints several MB of compiler warnings (Dawn), more than a job log may hold (4 MB): the full output goes
# to a file under .ci/logs (kept as a job artifact), the job log gets a progress line a minute and, on failure, the
# lines around every error and the end of the file.
LOGS=$CI_WORK/logs
mkdir -p "$LOGS"
quiet() {  # quiet NAME COMMAND...: run with the output in LOGS/NAME.log
  local name=$1 log=$LOGS/$1.log rc=0; shift
  ( while sleep 60; do echo "   ... $(grep -a -E '^\[[0-9]+/[0-9]+\]|^package:|^build_release:' "$log" 2>/dev/null | tail -1 | cut -c1-150)"; done ) &
  local ticker=$!
  "$@" > "$log" 2>&1 || rc=$?
  kill "$ticker" 2>/dev/null || true
  wait "$ticker" 2>/dev/null || true
  if [ "$rc" != 0 ]; then
    echo "ci_build: $name FAILED (exit $rc); errors in $log:"
    grep -a -n -E -B3 -A25 '(^|[^-a-zA-Z_])(error|fatal error)( [A-Z]+[0-9]+)?:|^FAILED:|ninja: build stopped|lld-link: error|undefined symbol|Traceback|package: .*(fail|refus)' "$log" | grep -a -v 'warning:' | tail -400 | cut -c1-400 || true
    echo "ci_build: last lines of $log:"
    tail -80 "$log" | cut -c1-400
    exit "$rc"
  fi
  echo "ci_build: $name ok ($(wc -l < "$log") lines in logs/$name.log; $(grep -a -c 'warning:' "$log" || true) warnings)"
  tail -6 "$log" | cut -c1-300
}

step "release build (tools/build_release.sh $TARGET)"
quiet build-$TARGET "$ROOT/tools/build_release.sh" "$TARGET" ${JOBS:+--jobs "$JOBS"} -- -DSWV_DECOMP_DIR="$DECOMP" ${XWIN_DIR:+-DSWV_XWIN_DIR="$XWIN_DIR"}

step "package (installer/package.py $TARGET)"
quiet package-$TARGET python3 "$ROOT/installer/package.py" "$TARGET" --downloads "$DOWNLOADS" --undub-repo "$UNDUB" \
  ${XWIN_DIR:+--xwin "$XWIN_DIR"} ${RELEASE:+--release "$RELEASE"}
step "done"
ls -l "$ROOT/dist"
