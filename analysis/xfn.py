"""xfn.py <va hex>..: disassemble whole functions (by functions.json), calls named"""
import json,struct,sys,capstone,bisect
x=open('game_files/default.xbe','rb').read(); n,sh=struct.unpack_from('<II',x,0x11c)
S=[struct.unpack_from('<5I',x,sh-0x10000+i*56) for i in range(n)]
def off(v):
    for f,a,vs,r,rs in S:
        if a<=v<a+rs: return r+v-a
iv=lambda v:int(v,16) if isinstance(v,str) else v
F=json.load(open('xboxrecomp/tools/disasm/output/functions.json'))
f=sorted((iv(q['start']),iv(q['end']),q['name']) for q in F); nm={a:c for a,b,c in f}
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32)
for a in sys.argv[1:]:
    a=int(a,16); i=bisect.bisect(f,(a,1<<40))-1; s,e,c=f[i]; print('== %s %X..%X'%(c,s,e))
    for q in md.disasm(x[off(s):off(s)+e-s],s):
        t=''
        if q.mnemonic=='call' and q.op_str.startswith('0x'): t='   ; '+nm.get(int(q.op_str,16),'?')
        print('%X %s %s%s'%(q.address,q.mnemonic,q.op_str,t))
