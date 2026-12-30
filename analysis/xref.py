"""xref.py <va hex>..: instructions whose operands hold this address (decoded functions) + data words; -c: direct callers"""
import json,struct,sys,capstone,pickle,os
x=open('game_files/default.xbe','rb').read(); n,sh=struct.unpack_from('<II',x,0x11c)
S=[struct.unpack_from('<5I',x,sh-0x10000+i*56) for i in range(n)]
def off(v):
    for f,a,vs,r,rs in S:
        if a<=v<a+rs: return r+v-a
iv=lambda v:int(v,16) if isinstance(v,str) else v
F=json.load(open('xboxrecomp/tools/disasm/output/functions.json'))
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32)
W=[int(a,16) for a in sys.argv[1:]]
import re
B=[struct.pack('<I',w) for w in W]
for f in F:
    a,b=iv(f['start']),iv(f['end']); o=off(a)
    if o is None: continue
    c=x[o:o+b-a]
    if any(q in c for q in B) or b'\xe8' in c or b'\xe9' in c:
        for i in md.disasm_lite(c,a):
            for w in W:
                if '0x%x'%w in re.findall('0x[0-9a-f]+',i[3]): print('%X in %s: %s %s'%(i[0],f['name'],i[2],i[3]))
for w,q in zip(W,B):
    for f,a,vs,r,rs in S:
        if a>=0x408AA0:
            o=x.find(q,r,r+rs)
            while o>=0: print('data %X -> %X'%(a+o-r,w)); o=x.find(q,o+1,r+rs)
