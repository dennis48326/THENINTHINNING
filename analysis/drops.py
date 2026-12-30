"""drops.py <log>: slow game frames, split into runs of 30 fps (the game's own lock) and single drops, with what each thread did."""
import re,sys
for f in sys.argv[1:]:
    s=open(f,errors='replace').read()
    G=[(int(a),float(b),float(c)) for a,b,c in re.findall(r'\[GAMEF\] (\d+) dt ([\d.]+) wait ([\d.]+)',s)]
    C={int(a):(float(b),float(c),float(d),int(e),int(g)) for a,b,c,d,e,g in re.findall(r'\[GPUF\] (\d+) span ([\d.]+) \(\d+\) clear [\d.]+ present ([\d.]+) other [\d.]+ idle ([\d.]+) batches (\d+) verts (\d+)',s)}
    G=[g for g in G if g[0]>2600]; slow=[g[1]>22 for g in G]; lock=drops=0; out=[]; i=0
    while i<len(G):
        if slow[i]:
            j=i
            while j<len(G) and slow[j]: j+=1
            if j-i>=8: lock+=j-i; out.append('locked run %d..%d (%d) wait %.1f span %.1f'%(G[i][0],G[j-1][0],j-i,sum(g[2] for g in G[i:j])/(j-i),sum(C.get(g[0],(0,))[0] for g in G[i:j])/(j-i)))
            else:
                drops+=j-i
                for g in G[i:j]: out.append('  drop %d dt %.1f wait %.1f | '%g+' '.join('%s'%(C.get(g[0]+k),) for k in(-1,0,1)))
            i=j
        else: i+=1
    n60=len(G)-lock
    print(f,'frames',len(G),'in 30fps runs',lock,'drops in 60fps play',drops,'(%.2f%%)'%(100*drops/n60)); print('\n'.join(out[:int(__import__("os").environ.get("N","40"))]))
