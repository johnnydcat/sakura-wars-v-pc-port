#!/bin/bash
# runredir.sh NAME FRAMES SHOT_EVERY [extra args...]: like runlong.sh, but keeps the window composite-redirected
# (redirect.py) so screenshots work while other windows cover it. SWV_SAVE_FROM=DIR starts from a copy of that save
# dir instead of a fresh one.
S=${SWV_RUN_DIR:-/tmp/swv_runs}; mkdir -p "$S"
N=$1; F=$2; E=$3; shift 3
rm -rf $S/save_$N $S/shots_$N; mkdir -p $S/shots_$N
if [ -n "$SWV_SAVE_FROM" ]; then cp -r "$SWV_SAVE_FROM" $S/save_$N; else mkdir -p $S/save_$N; fi
D=$(dirname "$(readlink -f "$0")")
cd "$SWV/Sakura Wars V port"
build-g/sakurawars5 --save $S/save_$N --frames $F --screenshot-every $E:$S/shots_$N "$@" > $S/$N.log 2>&1 &
P=$!
python3 "$D/redirect.py" $P > $S/$N.redir.log 2>&1 &
wait $P
echo "rc=$?"
