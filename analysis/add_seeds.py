"""add_seeds.py <va>=<note>..: add function starts to seed_functions.json (then regen.sh)."""
import json,os,sys
p='analysis/seed_functions.json'; s=json.load(open(p)); have={int(q['start'],16) for q in s}
for a in sys.argv[1:]:
    v,_,n=a.partition('='); v=int(v,16)
    if v not in have: s.append({'start':'0x%08X'%v,'note':n or 'found by hand','observed':True}); print('added %X'%v)
s.sort(key=lambda q:int(q['start'],16))
json.dump(s,open(p+'.tmp','w'),indent=1); os.replace(p+'.tmp',p)
