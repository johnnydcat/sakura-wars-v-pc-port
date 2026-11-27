#!/bin/bash
# runheadless.sh NAME FRAMES SHOT_EVERY [extra args...]: like runlong.sh, but on a headless weston + Xwayland
# display, so the run neither shows up on the desktop nor depends on its window being visible (a minimised or
# covered window cannot be captured), and with SDL's dummy audio driver (no sound on the speakers).
#   weston --backend=headless --renderer=gl --socket=swvh --width=1024 --height=768 --xwayland --idle-time=0 &
# is started if no display is given; it prints "xserver listening on display :N" (here :1). Vulkan works there
# through Xwayland/DRI3; plain Xvfb does not (no DRI3: Dawn falls back and fails in shader translation).
# SWV_HEADLESS_DISPLAY=:N overrides the display; SWV_SAVE_FROM=DIR starts from a copy of that save dir.
# The port checkout is found from this script's location; SWV_BUILD_DIR (default build-g, relative to the
# checkout or absolute) is the build to run. The game data comes from SWV_DATA, which the game reads itself
# (else sakurawars5.ini or the build's default data root).
S=${SWV_RUN_DIR:-/tmp/swv_runs}; mkdir -p "$S"
N=$1; F=$2; E=$3; shift 3
D=${SWV_HEADLESS_DISPLAY:-:1}
if [ ! -e /tmp/.X11-unix/X${D#:} ]; then
  weston --backend=headless --renderer=gl --socket=swvh --width=1024 --height=768 --xwayland --idle-time=0 \
    > $S/weston.log 2>&1 &
  sleep 4
  D=$(sed -n 's/.*xserver listening on display \(:[0-9]*\).*/\1/p' $S/weston.log | tail -1)
fi
rm -rf $S/save_$N $S/shots_$N; mkdir -p $S/shots_$N
if [ -n "$SWV_SAVE_FROM" ]; then cp -r "$SWV_SAVE_FROM" $S/save_$N; else mkdir -p $S/save_$N; fi
ROOT=$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd); B=${SWV_BUILD_DIR:-build-g}
cd "$ROOT"
# run a private copy of the executable, so the build dir can be rebuilt while this run is going
cp "$B"/sakurawars5 $S/sakurawars5_$N
DISPLAY=$D SDL_AUDIODRIVER=dummy $S/sakurawars5_$N --save $S/save_$N --frames $F --screenshot-every $E:$S/shots_$N "$@" > $S/$N.log 2>&1
rc=$?; rm -f $S/sakurawars5_$N; echo "rc=$rc"
