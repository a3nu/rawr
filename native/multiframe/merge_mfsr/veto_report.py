import sys
from pathlib import Path
import csv
from collections import defaultdict
import numpy as np

root=Path(sys.argv[1])
suffix=sys.argv[2] if len(sys.argv)>2 else "veto"
groups=defaultdict(list)
with (root/'fresh.csv').open() as f:
    check={(r['key'],r['mm'],r['iso'],r['scale'],r['method']):float(r['rgb'])
           for r in csv.DictReader(f) if r['method'] in ('stage11','select_half')}
count=0
with (root/(suffix+".csv")).open('w') as dest:
    dest.write('key,mm,iso,scale,stage11,selected,veto,veto_fraction\n')
    for path in sorted(root.glob("*."+suffix)):
        for line in path.read_text().splitlines():
            row=line.split()
            key=row[0][:-1]
            a,b,c,d=map(float,row[4:])
            for method,value in [('stage11',a),('select_half',b)]:
                assert abs(check.pop(tuple(row[:4]+[method]))-value)<1e-10
            dest.write(','.join(row)+'\n')
            stats=(100*(1-b/a),100*(1-c/a),100*d)
            groups[key].append(stats)
            if key not in ('flat','motion','jitter'):
                groups['texture'].append(stats)
            count+=1
assert count==352 and not check
print('scene n selected_gain_pct veto_gain_pct veto_wins veto_ties veto_losses avg_blocked_pct')
for name,values in groups.items():
    b,c,d=np.array(values).T
    print(name,len(c),round(np.median(b),3),round(np.median(c),3),sum(c>1e-7),
          sum(abs(c)<=1e-7),sum(c< -1e-7),round(d.mean(),2))
