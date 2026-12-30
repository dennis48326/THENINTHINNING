"""xda.py [-hockey|-nfl] <va hex> [n]: n instructions from an address (no functions.json needed)"""
import struct,sys,capstone
g='THENINTHINNING'; a=sys.argv[1:]
if a[0][0]=='-': g={'-hockey':'2KHOCKEY','-nfl':'2K'}[a.pop(0)]
x=open('Q:/Claude/%s/game_files/default.xbe'%g,'rb').read(); n,sh=struct.unpack_from('<II',x,0x11c)
S=[struct.unpack_from('<5I',x,sh-0x10000+i*56) for i in range(n)]
v=int(a[0],16); k=int(a[1]) if len(a)>1 else 60
for f,b,vs,r,rs in S:
    if b<=v<b+rs:
        for i in list(capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32).disasm(x[r+v-b:r+v-b+k*16],v))[:k]: print('%X %s %s'%(i.address,i.mnemonic,i.op_str))
