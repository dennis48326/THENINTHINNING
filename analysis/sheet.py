"""sheet.py <name>: all screenshots of a run in one contact sheet."""
import sys,glob,re
from PIL import Image,ImageDraw
F=sorted(glob.glob('analysis/shots/%s-*.png'%sys.argv[1]),key=lambda f:int(re.search(r'-(\d+)\.png',f)[1]))
F=[f for f in F if 'sheet' not in f]; n=len(F); c=min(3,n) or 1; W,H=600,400
S=Image.new('RGB',(W*c,H*((n+c-1)//c)))
for i,f in enumerate(F):
    m=Image.open(f).resize((W,H)); ImageDraw.Draw(m).text((6,6),re.search(r'-(\d+)\.png',f)[1],fill=(255,255,0)); S.paste(m,(i%c*W,i//c*H))
S.save('analysis/shots/%s_sheet.png'%sys.argv[1])
