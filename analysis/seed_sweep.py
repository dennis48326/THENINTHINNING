"""Code addresses used as operands of really decoded instructions (or gap starts) that are no known function start."""
import json,struct,bisect,capstone,re,subprocess
x=open('game_files/default.xbe','rb').read(); n,sh=struct.unpack_from('<II',x,0x11c)
S=[struct.unpack_from('<5I',x,sh-0x10000+i*56) for i in range(n)]
def off(v):
    for f,a,vs,r,rs in S:
        if a<=v<a+rs: return r+v-a
iv=lambda v:int(v,16) if isinstance(v,str) else v
F=json.load(open('xboxrecomp/tools/disasm/output/functions.json'))
st=sorted((iv(f['start']),iv(f['end'])) for f in F); starts={a for a,_ in st}
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32); md.detail=True
use={}; insn=set(); targets=set(); tables=set()   # tables: jump / index tables inside the code
for a,b in st:
    o=off(a)
    if o is None: continue
    for i in md.disasm(x[o:o+b-a],a):
        insn.add(i.address)
        for q in i.operands:
            v=None
            if q.type==capstone.x86.X86_OP_MEM and 0x11000<=(q.mem.disp&0xffffffff)<0x408AA0 and q.mem.base|q.mem.index: tables.add(q.mem.disp&0xffffffff)
            if q.type==capstone.x86.X86_OP_IMM: v=q.imm&0xffffffff
            if v is None or not 0x11000<=v<0x408AA0: continue
            if i.group(capstone.x86.X86_GRP_JUMP) or i.group(capstone.x86.X86_GRP_CALL): targets.add(v); continue
            if i.mnemonic in('mov','push') and v not in starts: use.setdefault(v,[]).append(i.address)
def table_ends_at(v):
    """v follows a table: every byte from the last table base below v is an index byte or an address of the same function"""
    i=bisect.bisect(T,v-1)-1
    if i<0 or v-T[i]>1024 or v-T[i]<2: return 0
    b=x[off(T[i]):off(v)]
    if max(b)<0x60 or len(b)%4==0 and all(abs(q-v)<0x3000 for q in struct.unpack('<%dI'%(len(b)//4),b)): return 1
    while b and b[-1] in(0xCC,0x90): b=b[:-1]
    return len(b)%4==0 and bool(b) and all(abs(q-v)<0x3000 for q in struct.unpack('<%dI'%(len(b)//4),b))
T=sorted(tables)
def body(v):
    o=off(v)
    if o is None: return 0
    k=0
    for i in md.disasm(x[o:o+6000],v):
        k+=1
        if i.mnemonic in('ret','jmp'): return k
        if i.mnemonic in('int3','hlt','in','out','insb','outsb','insd','outsd','arpl','les','lds','salc','aaa','aas','daa','das','bound','into','iretd','retf'): return 0
    return 0
def show(v): 
    o=off(v); return '; '.join((i.mnemonic+' '+i.op_str).strip() for i in list(md.disasm(x[o:o+40],v))[:4])
for v in sorted(use):
    o=off(v)
    if o is None or not body(v): continue
    pre=x[o-1]; al=v%16==0
    ok = pre in(0xCC,0x90) or x[o-1]==0xC3 or x[o-3]==0xC2 or x[o-5]==0xE9 or x[o-2]==0xEB
    i=bisect.bisect(st,(v,1<<40))-1
    if ok or al and v not in insn and table_ends_at(v): print('%08X %s%s in %X used %s | %s'%(v,'pad ' if ok else 'after table ','A' if al else ' ',st[i][0],' '.join('%X'%q for q in use[v][:3]),show(v)))
print('gaps:')
for l in subprocess.run(['py','-3','analysis/scan_gaps.py'],capture_output=True,text=True).stdout.split('\n')[1:]:
    if l.strip():
        v=int(l.split()[0],16); print('%08X %s | %s'%(v,l.split()[1],show(v)))
print('data:')
for f,a,vs,r,rs in S:
    if not 0x408AA0<=a<0x9E34C0: continue
    for o in range(0,rs-3,4):
        v=struct.unpack_from('<I',x,r+o)[0]
        if 0x11000<=v<0x408AA0 and v%16==0 and v not in starts and v not in insn and off(v) and body(v) and table_ends_at(v): print('%08X from %X | %s'%(v,a+o,show(v)))
