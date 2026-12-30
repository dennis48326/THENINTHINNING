"""Find MLB 2K5 functions with the same code as NHL 2K5's (4-byte operands masked). twin.py [-nfl] <nhl va>.. | from another script: match(va)"""
import re,struct,sys,capstone
def load(p):
    x=open(p,'rb').read(); n,sh=struct.unpack_from('<II',x,0x11c)
    return x,[struct.unpack_from('<5I',x,sh-0x10000+i*56) for i in range(n)]
ROOT='Q:/Claude/'
SRC='2K' if '-nfl' in sys.argv else '2KHOCKEY'
A,SA=load(ROOT+SRC+'/game_files/default.xbe'); B,SB=load(ROOT+'THENINTHINNING/game_files/default.xbe')
CODE_END=0x408AA0
def off(S,v):
    for f,a,vs,r,rs in S:
        if a<=v<a+rs: return r+v-a
def va(S,o):
    for f,a,vs,r,rs in S:
        if r<=o<r+rs: return a+o-r
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32); md.detail=True
def pat(v,maxn=60,size=400,through=True):
    o=off(SA,v); p=b''
    for i in list(md.disasm(A[o:o+size],v))[:maxn]:
        m=[re.escape(bytes([q])) for q in i.bytes]
        for fo,fs in((i.disp_offset,i.disp_size),(i.imm_offset,i.imm_size)):
            if fs==4:
                for k in range(fo,fo+4): m[k]=b'[\\x00-\\xff]'
        p+=b''.join(m)
        if i.mnemonic=='ret' or (i.mnemonic=='jmp' and i.imm_size==4): break
    return p
def match(v,**k):
    h=[va(SB,m.start()) for m in re.finditer(pat(v,**k),B,re.S)]
    return [q for q in h if q and q<CODE_END]
if __name__=='__main__':
    for a in [q for q in sys.argv[1:] if q[0]!='-']:
        v=int(a,16); print('%08X ->'%v,' '.join('%08X'%q for q in match(v)[:8]) or '-')
