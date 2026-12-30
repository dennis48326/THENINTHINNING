#!/bin/bash
# grid.sh: analysis/live/d1..d4.png in one picture, analysis/live/shot.png
py -3 -c "
from PIL import Image
o=Image.new('RGB',(1280,980))
for i in range(4): o.paste(Image.open(f'analysis/live/d{i+1}.png').crop((0,0,640,480)),(640*(i%2),500*(i//2)))
o.save('analysis/live/shot.png')"
