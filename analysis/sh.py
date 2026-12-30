"""sh.py <name>..: pictures side by side -> analysis/shots/s.png"""
import sys
from PIL import Image
n=sys.argv[1:]; c=3 if len(n)>4 else 2; w,h=(560,420) if c==3 else (760,570)
S=Image.new('RGB',(w*min(c,len(n)),h*((len(n)+c-1)//c)))
for i,f in enumerate(n): S.paste(Image.open('analysis/shots/%s.png'%f).resize((w,h)),(i%c*w,i//c*h))
S.save('analysis/shots/s.png')
