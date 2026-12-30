#!/bin/bash
# see.sh <name>: picture of the running game -> analysis/shots/<name>.png
cd "$(dirname "$0")/.."; f=analysis/shots/$1.bmp; rm -f $f; echo "shot:$f" >> analysis/pad.txt
for i in $(seq 60); do sleep .5; [ -s $f ] && break; done; sleep .5
py -3 -c "from PIL import Image,sys;im=Image.open(sys.argv[1]).convert('RGB');im.thumbnail((960,720));im.save(sys.argv[1][:-3]+'png')" $f 2>/dev/null || py -3 -c "
import sys
from PIL import Image
im=Image.open(sys.argv[1]).convert('RGB');im.thumbnail((960,720));im.save(sys.argv[1][:-3]+'png')" $f; rm -f $f
