#!/bin/bash
# bench.sh <name> <scale> [ENV=v..]: play into a match with fixed random input, 75 s of it; analysis/bench-<name>.log
cd "$(dirname "$0")/.."; n=$1; s=$2; shift 2
env MLB_RENDER_SCALE=$s MLB_FRAME_LOG=1 "$@" bash analysis/tomatch.sh "random:7" >/dev/null 2>&1
nvidia-smi --query-gpu=clocks.gr,utilization.gpu,power.draw --format=csv,noheader,nounits -lms 500 > analysis/smi-$n.csv & SM=$!
for i in $(seq ${BSEC:-135}); do sleep 1; [ $(analysis/play.sh alive) = DEAD ] && break; done
kill $SM; analysis/play.sh stop; cp analysis/play.log analysis/bench-$n.log
