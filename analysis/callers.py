"""callers.py <va hex>..: direct calls/jumps to these functions, and data words that point at them"""
import json,struct,sys,capstone
x=open('game_files/default.xbe','rb').read(); n,sh=struct.unpack_from('<II',x,0x11c)
S=[struct.unpack_from('<5I',x,sh-0x10000+i*56) for i in range(n)]
def off(v):
    for f,a,vs,r,rs in S:
        if a<=v<a+rs: return r+v-a
iv=lambda v:int(v,16) if isinstance(v,str) else v
F=sorted((iv(q['start']),iv(q['end']),q['name']) for q in json.load(open('xboxrecomp/tools/disasm/output/functions.json')))
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32); W={int(a,16):[] for a in sys.argv[1:]}
for a,b,nm in F:
    o=off(a)
    if o is None or a>0x39EE00: continue
    c=x[o:o+b-a]; i=0; hit=False
    for op in (b'\xe8',b'\xe9'):
        i=c.find(op)
        while i>=0 and i+5<=len(c):
            t=(a+i+5+struct.unpack_from('<i',c,i+1)[0])&0xffffffff
            if t in W and '%s@%X'%(nm,a+i) not in W[t]: W[t].append('%s@%X'%(nm,a+i))
            i=c.find(op,i+1)
for w,l in W.items():
    q=struct.pack('<I',w)
    for f,a,vs,r,rs in S:
        o=x.find(q,r,r+rs)
        while o>=0: l.append('data@%X'%(a+o-r)); o=x.find(q,o+1,r+rs)
    print('%X <- %s'%(w,' '.join(l)))
