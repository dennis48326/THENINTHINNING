"""heavy.py <log>..: the GPU thread's frame by how many vertices the game sent (frames after 2600)."""
import re,sys,numpy as np
for f in sys.argv[1:]:
    s=open(f,errors='replace').read(); print(f)
    r=np.array([tuple(map(float,m)) for m in re.findall(r'\[GPUF\] (\d+) span ([\d.]+) .*?present ([\d.]+) .*?batches (\d+) verts (\d+) tris (\d+) \| xf ([\d.]+) asm ([\d.]+) be ([\d.]+) \(first ([\d.]+) small ([\d.]+) dedup ([\d.]+)',s)])
    for lo,hi in((1e5,2e5),(2e5,3e5),(3e5,4e5),(4e5,1e6)):
        a=r[(r[:,0]>2600)&(r[:,4]>=lo)&(r[:,4]<hi)]
        if len(a): print('  %3dk verts, %4d frames: span %.1f (90%% %.1f, 99%% %.1f)  xf %.1f asm %.1f be %.1f wait %.1f'%(lo/1e3,len(a),np.median(a[:,1]),*np.percentile(a[:,1],[90,99]),*np.median(a[:,[6,7,8,10]],0)))
