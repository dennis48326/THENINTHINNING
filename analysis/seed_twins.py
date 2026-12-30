"""NHL 2K5's seed functions -> this game's (same code). Prints all; writes analysis/seed_functions.json."""
import json,os,sys
sys.path.insert(0,'analysis'); from twin import match,off,SA,SB,A,B
out=[];seen=set()
for e in json.load(open('Q:/Claude/2KHOCKEY/analysis/seed_functions.json')):
    v=int(e['start'],16); h=match(v)
    if len(h)>1 and len(h)>6: h=h[:6]
    print('%08X -> %s | %s'%(v,' '.join('%08X'%q for q in h) or '-',e['note'][:80]))
    if len(h)==1 and h[0] not in seen:
        seen.add(h[0]); out.append({"start":"0x%08X"%h[0],"note":e['note'][:90]+' (NHL 2K5 twin of 0x%X)'%v,"observed":True})
json.dump(out,open('analysis/seed_functions.json.tmp','w'),indent=1); os.replace('analysis/seed_functions.json.tmp','analysis/seed_functions.json')
print(len(out),'seeds')
