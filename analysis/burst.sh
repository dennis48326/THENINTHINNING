#!/bin/bash
# burst.sh <name> <count> <seconds between>: pictures of the running game in one sheet (analysis/shots/<name>.png)
cd "$(dirname "$0")/.."; rm -f analysis/shots/$1-*
for i in $(seq $2); do echo "shot:analysis/shots/$1-$i.bmp" >> analysis/pad.txt; sleep $3; done; sleep 1
py -3 - $1 <<'P'
import glob,re,sys,os
from PIL import Image
F=sorted(glob.glob('analysis/shots/%s-*.bmp'%sys.argv[1]),key=lambda f:int(re.findall(r'(\d+)\.bmp',f)[0]))
c=3; S=Image.new('RGB',(640*c,480*((len(F)+c-1)//c)))
for i,f in enumerate(F):
    S.paste(Image.open(f).convert('RGB').resize((640,480)),(i%c*640,i//c*480)); os.remove(f)
S.save('analysis/shots/%s.png'%sys.argv[1])
P
