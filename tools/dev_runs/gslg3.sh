#!/bin/bash
# gslg3.sh NAME FRAMES GDBSCRIPT ARGSFILE [extra args]: gdb run, fresh save, --sequence 2001
S=${SWV_RUN_DIR:-/tmp/swv_runs}; mkdir -p "$S"
N=$1; F=$2; G=$(readlink -f "$3"); A=$(readlink -f "$4"); shift 4
rm -rf $S/save_$N; mkdir -p $S/save_$N
ROOT=$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd); B=${SWV_BUILD_DIR:-build-g}
cd "$ROOT"
timeout 1800 gdb -q -batch -x "$G" --args "$B"/sakurawars5 --save $S/save_$N --frames $F $(cat "$A") --sequence 2001 "$@" > $S/$N.gout 2>&1
grep -a -A14 "^#0\|received signal" $S/$N.gout | cut -c1-230 | head -40
