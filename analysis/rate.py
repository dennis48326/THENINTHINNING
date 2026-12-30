"""Functions that both compare or load 30 (0x1E) and store 1 / 2 near a divide: candidates for the frame rate switch."""
import json,struct,capstone
x=open('game_files/default.xbe','rb').read(); F=json.load(open('xboxrecomp/tools/disasm/output/functions.json'))
iv=lambda v:int(v,16) if isinstance(v,str) else v
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32)
for f in F:
    a,b=iv(f['start']),iv(f['end'])
    if a>=0x375840 or not 20<b-a<260: continue
    t=[i.mnemonic+' '+i.op_str for i in md.disasm(x[a-0x10000:b-0x10000],a)]
    j='\n'.join(t)
    if ', 0x1e' in j and ('fidiv' in j or 'divss' in j or 'fdivr' in j) and 'dword ptr [0x' in j and 'cvtsi2ss' in j+('cvtsi2ss' if 'fild' in j else ''): print('%X %d'%(a,b-a))
