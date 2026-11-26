#!/bin/bash
# run.sh LOG ARGS... : run build-w1/sakurawars5 with ARGS, composite-redirect its window so screenshots work
S=${SWV_RUN_DIR:-/tmp/swv_runs}/w1
LOG=$1; shift
cd "$SWV/Sakura Wars V port"
${SWV_RUN_PREFIX} build-w1/sakurawars5 "$@" > "$LOG" 2>&1 &
P=$!
if [ -n "$SWV_RUN_PREFIX" ]; then sleep 3; P=$(pgrep -n -f "^build-w1/sakurawars5|/build-w1/sakurawars5" ); fi
python3 $S/redirect.py $P >> "$LOG.redir" 2>&1 &
wait
echo "exit"
