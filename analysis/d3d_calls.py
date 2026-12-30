"""List library entry points that game .text calls (direct call/jmp rel32), with symbol names. argv: section name"""
import struct,re,sys,json,capstone
x=open('game_files/default.xbe','rb').read()
secs={}
n,sh=struct.unpack_from('<II',x,0x11c)
S=[]
for k in range(n):
    f,a,vs,r,rs,nm=struct.unpack_from('<6I',x,sh-0x10000+k*56); nm=x[nm-0x10000:nm-0x10000+16].split(b'\0')[0].decode('latin1'); S.append((nm,a,r,rs))
sym={}
for l in open('analysis/xbsymbols.txt'):
    m=re.match(r'(\w+?)__FUN__\w+?__(.*) = 0x([0-9a-f]+)',l.strip())
    if m: sym[int(m.group(3),16)]=m.group(2)
want=sys.argv[1]; tv,ts=[(s[1],s[1]+s[3]) for s in S if s[0]==want][0]
_,va,off,n=S[0]; t=x[off:off+n]; hits={}
for i in range(len(t)-5):
    if t[i] in(0xE8,0xE9):
        d=(va+i+5+struct.unpack_from('<i',t,i+1)[0])&0xffffffff
        if tv<=d<ts: hits.setdefault(d,[]).append(va+i)
for d in sorted(hits):
    print('%08X'%d,sym.get(d,'?'),len(hits[d]),' '.join('%X'%h for h in hits[d][:6]))
