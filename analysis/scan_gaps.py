# Code the recompiler did not cover: gaps between generated functions in the
# executable sections that begin, after padding, with bytes that decode to a
# function ending in ret, and whose start address appears somewhere in the XBE
# as a 32-bit value (an immediate or a table entry).
import re, glob, struct, sys
from capstone import Cs, CS_ARCH_X86, CS_MODE_32
d = open('game_files/default.xbe', 'rb').read()
base = struct.unpack_from('<I', d, 0x104)[0]
nsec = struct.unpack_from('<I', d, 0x11C)[0]; sh = struct.unpack_from('<I', d, 0x120)[0] - base
secs = [struct.unpack_from('<5I', d, sh + i*56) for i in range(nsec)]
exe = [(va0, va0 + rs, ro) for fl, va0, vs, ro, rs in secs if fl & 4]
def off(va):
    for a, b, ro in exe:
        if a <= va < b: return ro + va - a
cov = []
for f in glob.glob('mlb2k5/src/recomp/gen/*.c'):
    for m in re.finditer(r'Original: 0x([0-9A-F]+) - 0x([0-9A-F]+)', open(f).read()):
        cov.append((int(m.group(1), 16), int(m.group(2), 16)))
cov.sort()
vals = set(struct.unpack_from('<%dI' % (len(d) // 4), d, 0))
for k in range(1, 4):
    vals |= set(struct.unpack_from('<%dI' % ((len(d) - k) // 4), d, k))
md = Cs(CS_ARCH_X86, CS_MODE_32)
merged = []
for a, b in cov:
    if merged and a <= merged[-1][1]: merged[-1][1] = max(merged[-1][1], b)
    else: merged.append([a, b])
out = []
for (a0, b0), (a1, b1) in zip(merged, merged[1:]):
    g, e = b0, a1
    if off(g) is None or off(e - 1) is None: continue
    while g < e and off(g) is not None and d[off(g)] in (0x90, 0xCC, 0x00): g += 1
    if off(g) is None: continue
    if g >= e or g not in vals: continue
    n = 0; ok = False
    for ins in md.disasm(d[off(g):off(e)], g):
        n += 1
        if ins.mnemonic in ('ret', 'jmp') and n >= 2: ok = True; break
    if ok: out.append((g, e - g))
for g, n in out: print(hex(g), n)
print(len(out), 'gaps', file=sys.stderr)
