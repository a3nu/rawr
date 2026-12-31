import csv
import sys
from statistics import median

with open(sys.argv[1]) as f:
    rows = list(csv.DictReader(f))
groups = {}
for row in rows:
    key = tuple(int(row[k]) for k in ('seed','mm','shutter','iso'))
    groups.setdefault(key,{})[int(row['captured'])] = row
counts = [12,16,24,30,32]
if len(groups)!=64 or len(rows)!=320 or any(sorted(g)!=counts for g in groups.values()):
    raise ValueError('Incomplete pairs')
for lens in [0,14,35,230,460]:
    pairs = [v for key,v in groups.items() if lens in (0,key[1])]
    print(lens or "all",len(pairs),"paired bursts")
    print('frames median_usable min_usable eligible pass eligible_and_pass texture_change_pct flat_change_pct')
    for n in counts:
        r = [p[n] for p in pairs]
        usable = [int(x['usable']) for x in r]
        def delta(metric, base=12):
            return round(100*median(float(p[n][metric])/float(p[base][metric])-1 for p in pairs),3)
        print(n,median(usable),min(usable),sum(int(x['eligible']) for x in r),sum(int(x['pass']) for x in r),
              sum(int(x['eligible'])*int(x['pass']) for x in r),delta('texture'),delta('flat'))
    print("32 relative to 30, texture and flat %",delta('texture',30),delta('flat',30))
