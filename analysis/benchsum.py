"""benchsum.py <log>..: frame times, GPU ms, CPU ms of a bench run (frames after the match has begun)."""
import re,sys,numpy as np
for f in sys.argv[1:]:
    s=open(f,errors='replace').read()
    P=lambda r:{int(a[0]):[float(x) for x in a[1:]] for a in re.findall(r,s)}
    dt=P(r'\[GAMEF\] (\d+) dt ([\d.]+) wait ([\d.]+)'); g=P(r'\[GPUT\] (\d+) card ([\d.]+) ms, ([\d.]+) Mpixels, (\d+)')
    c=P(r'\[GPUF\] (\d+) span ([\d.]+) \(\d+\) clear [\d.]+ present ([\d.]+) other [\d.]+ idle ([\d.]+)')
    n=max(dt); r=lambda d,i,q:np.percentile([v[i] for k,v in d.items() if k>2600],q) if d else 0
    d=np.array([v[0] for k,v in dt.items() if k>2600])
    print(f,'frames',len(d),'avg fps %.1f'%(1000/d.mean()),'dt 50/90/99',*np.percentile(d,[50,90,99]).round(1),'>18ms %.1f%% >25ms %.1f%%'%((d>18).mean()*100,(d>25).mean()*100))
    print('  card ms 50/90/99',*[round(r(g,0,q),1) for q in(50,90,99)],'Mpx',*[round(r(g,1,q),1) for q in(50,90,99)],'draws',r(g,2,50),'| cpu span',*[round(r(c,0,q),1) for q in(50,90,99)],'present',*[round(r(c,1,q),1) for q in(50,90,99)],'idle',round(r(c,2,50),1))
    try:
        q=np.genfromtxt(f.replace('bench-','smi-').replace('.log','.csv'),delimiter=',')[80:]
        print('  card clock MHz %d, busy %d%%, %d W'%tuple(np.nanmedian(q,0)))
    except OSError: pass
