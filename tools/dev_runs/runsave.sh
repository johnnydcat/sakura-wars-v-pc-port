#!/bin/bash
# runsave.sh NAME FRAMES SHOT_EVERY [extra args...]: start from a copy of save_ep1, screenshots into shots_NAME/
S=${SWV_RUN_DIR:-/tmp/swv_runs}; mkdir -p "$S"
N=$1; F=$2; E=$3; shift 3
rm -rf $S/save_$N $S/shots_$N; cp -r $S/save_ep1 $S/save_$N; mkdir -p $S/shots_$N
cd "$SWV/Sakura Wars V port"
timeout $((F/40+300)) build-g/sakurawars5 --save $S/save_$N --frames $F --screenshot-every $E:$S/shots_$N "$@" > $S/$N.log 2>&1
echo "rc=$?"
