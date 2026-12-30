"""Code addresses the XBE's data / immediates hold that functions.json has no entry for."""
import json,struct,re,bisect,capstone
x=open('game_files/default.xbe','rb').read(); base=0x10000
n,sh=struct.unpack_from('<II',x,0x11c)
S=[struct.unpack_from('<5I',x,sh-base+i*56) for i in range(n)]
EX=[s for s in S if s[1]<0x408AA0]; DA=[s for s in S if 0x408AA0<=s[1]<0x9E34C0]
def off(v):
    for f,a,vs,r,rs in S:
        if a<=v<a+rs: return r+v-a
iv=lambda v:int(v,16) if isinstance(v,str) else v
F=json.load(open('xboxrecomp/tools/disasm/output/functions.json'))
st=sorted((iv(f['start']),iv(f['end'])) for f in F); starts={a for a,_ in st}; keys=[a for a,_ in st]
print(len(F),'functions; keys',list(F[0])[:12])
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32)
def isfn(v):
    o=off(v); k=0
    p=x[o-1]
    if not(p in(0xCC,0x90,0xC3) or x[o-3]==0xC2 or x[o-5]==0xE9): return 0
    for i in md.disasm(x[o:o+4000],v):
        k+=1
        if i.mnemonic in('ret','jmp'): return k
        if i.mnemonic in('int3','hlt','in','out','insb','outsb','arpl','les','lds'): return 0
    return 0
inx=lambda v:any(s[1]<=v<s[1]+s[4] for s in EX)
miss={}
for f,a,vs,r,rs in DA:
    for o in range(0,rs-3,4):
        v=struct.unpack_from('<I',x,r+o)[0]
        if inx(v) and v not in starts and isfn(v): miss.setdefault(v,[]).append(a+o)
print('data pointers with no function:',len(miss))
for v in sorted(miss): print(' %08X from'%v,' '.join('%X'%q for q in miss[v][:4]))
im={}
for f,a,vs,r,rs in EX:
    t=x[r:r+rs]
    for m in re.finditer(rb'[\x68\xB8-\xBF]|\xC7[\x00-\x07\x40-\x47\x80-\x87\x05\x44\x84\x04]',t):
        for q in ([m.end()] if m.group()[0]!=0xC7 else range(m.end(),m.end()+7)):
            if q+4<=len(t):
                v=struct.unpack_from('<I',t,q)[0]
                if inx(v) and v not in starts and v not in miss and isfn(v): im.setdefault(v,[]).append(a+m.start())
print('immediates with no function:',len(im))
for v in sorted(im): print(' %08X at'%v,' '.join('%X'%q for q in im[v][:4]))
