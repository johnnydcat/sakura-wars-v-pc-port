#!/bin/bash
# pso_coverage.sh [NAME...]: the coverage runs for the pipeline pre-warm list (docs/release.md, "Pipeline pre-warm
# list"; docs/gfx_bridge.md, "Pipelines and caches"). Each run starts the game from empty caches with its own home
# and XDG folders (aurora writes the configurations it uses to $SWV_RUN_DIR/pso/NAME/data/Sakura Wars V/
# pipeline_cache.db), its own settings file and save folder, on a headless display, autoplay and win cheat on.
# Then:
#   tools/pso_list.py collect platform/gfx/pso_list.txt "$SWV_RUN_DIR"/pso/*/data/"Sakura Wars V"/pipeline_cache.db \
#       --stamp-file build-g/pso_stamp.txt
# Environment: SWV_BUILD_DIR (default build-g), SWV_RUN_DIR (default /tmp/swv_runs), SWV_DATA (the game's files/
# directory; needed), SWV_HEADLESS_DISPLAY (an X display :N, else a headless weston is started and stopped again),
# PSO_JOBS (runs at once, default 4), PSO_FRAMES (frame limit per run, default 60000).
# Without NAMEs every run of the table below is made. Runs at render scale 2 (text edges active) and, for the
# opening, at 1 (the font's pipelines without the edge, as with "Text edges: Original").
set -u
ROOT=$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd)
B=${SWV_BUILD_DIR:-build-g}; case $B in /*) ;; *) B=$ROOT/$B ;; esac
S=${SWV_RUN_DIR:-/tmp/swv_runs}/pso; mkdir -p "$S"
: "${SWV_DATA:?SWV_DATA must name the files directory of the game data}"
JOBS=${PSO_JOBS:-4}; FRAMES=${PSO_FRAMES:-60000}
CHEAT="--autostart 600 --autobattle --god --attack 10 --win-battle"
# NAME SCALE EXTRA-ENV ARGS
RUNS=(
  "title1 1 - --frames 2400"
  "ng1 1 - --autostart 600 --autobattle"
  "ng2 2 - --autostart 600 --autobattle"
  "b2001s1 1 - $CHEAT --sequence 2001"
  "free 2 SWV_AUTO_TITLE=4 --autostart 600 --autobattle"
)
for q in 2001 2002 2003 2004 2005 2006 2007 2008 2009 2010 2011 2012 2013 2014; do
  RUNS+=("b$q 2 - $CHEAT --sequence $q")
done
for q in 1013 1020 1030 1034 1040 1043 1050 1054 1060 1063 1070 1074 1076 1080 1081; do
  RUNS+=("a$q 2 - $CHEAT --sequence $q")
done

D=${SWV_HEADLESS_DISPLAY:-}
WPID=
if [ -z "$D" ]; then
  weston --backend=headless --renderer=gl --socket=swvpsocov --width=1280 --height=1024 --xwayland --idle-time=0 \
    > "$S/weston.log" 2>&1 &
  WPID=$!
  sleep 5
  D=$(sed -n 's/.*xserver listening on display \(:[0-9]*\).*/\1/p' "$S/weston.log" | tail -1)
  [ -n "$D" ] || { echo "no display"; kill $WPID; exit 1; }
fi

one() {
  local name=$1 scale=$2 env=$3; shift 3
  local W=$S/$name
  rm -rf "$W"; mkdir -p "$W/data" "$W/cache" "$W/config" "$W/save"
  printf 'data=%s\nrender_scale=%s\nvsync=0\nfullscreen=0\nwindow=640x480\n' "$SWV_DATA" "$scale" > "$W/sakurawars5.ini"
  # a link or copy in the run folder: the program's folder must not hold an initial_pipeline_cache.db (the bundled
  # list would be merged into the run's cache and come back into the new list)
  ln -f "$B/sakurawars5" "$W/sakurawars5" 2>/dev/null || cp "$B/sakurawars5" "$W/sakurawars5"
  local extra=()
  [ "$env" != - ] && extra=("$env")
  ( cd "$W" && env HOME="$W" XDG_DATA_HOME="$W/data" XDG_CACHE_HOME="$W/cache" XDG_CONFIG_HOME="$W/config" \
      MESA_SHADER_CACHE_DIR="$W/cache/mesa" DISPLAY="$D" SDL_AUDIODRIVER=dummy "${extra[@]}" \
      ./sakurawars5 --config "$W/sakurawars5.ini" --save "$W/save" --log "$W/game.log" --frames "$FRAMES" "$@" \
      > "$W/out.log" 2>&1 )
  echo "$name: rc=$? $(grep -c . "$W/game.log") log lines"
  # only the configurations are needed: drop the compiled-shader caches (Dawn's and the driver's), tens of MB a run
  rm -rf "$W/sakurawars5" "$W/cache" "$W/data/Sakura Wars V"/dawn_cache.db*
}

want=("$@")
pids=()
running() { local n=0 p; for p in "${pids[@]}"; do kill -0 "$p" 2>/dev/null && n=$((n + 1)); done; echo $n; }
for r in "${RUNS[@]}"; do
  read -r name scale env args <<< "$r"
  if [ ${#want[@]} -gt 0 ] && ! printf '%s\n' "${want[@]}" | grep -qx "$name"; then continue; fi
  while [ "$(running)" -ge "$JOBS" ]; do sleep 2; done
  # shellcheck disable=SC2086
  one "$name" "$scale" "$env" $args &
  pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
[ -n "$WPID" ] && kill "$WPID"
ls "$S"/*/data/"Sakura Wars V"/pipeline_cache.db
