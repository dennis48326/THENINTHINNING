#!/bin/bash
# run.sh <name> <seconds> [frame,frame..]: run the exe with a log and screenshots, then stop it (only our own process)
cd "$(dirname "$0")/.."; N=$1; S=$2; SH=
for f in ${3//,/ }; do SH="$SH,$f:analysis/shots/$N-$f.bmp"; done
rm -f analysis/shots/$N-*
MLB_SHOT=${SH#,} MLB_WINDOW=${MLB_WINDOW:-1280x960} timeout -k 5 $S mlb2k5/build/RelWithDebInfo/TheNinthInning.exe > analysis/$N.log 2>&1
echo "exit $?"
py -3 - $N <<'P'
import sys,glob
from PIL import Image
for f in glob.glob('analysis/shots/%s-*.bmp'%sys.argv[1]):
    Image.open(f).convert('RGB').save(f[:-3]+'png'); print(f[:-3]+'png')
P
rm -f analysis/shots/$N-*.bmp
