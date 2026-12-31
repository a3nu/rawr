import csv,sys
import numpy as np
from pathlib import Path
root=Path(sys.argv[1])
with (root/'results.csv').open() as f:
    previous={(r['scene'],r['mm'],r['iso'],r['z']):float(r['rgb'])
              for r in csv.DictReader(f) if r['method']=='stage12'}
cases={}
groups={}
with (root/'early.csv').open('w') as dest:
    dest.write('key,mm,iso,z,method,rgb,grad,p99\n')
    for p in sorted(root.glob('*.early')):
        for line in p.read_text().splitlines():
            r=line.split()
            dest.write(','.join(r)+'\n')
            key=tuple(r[:4])
            scene,seed=r[0][:-1],r[0][-1]
            row=cases.setdefault(key,{})
            assert r[4] not in row
            row[r[4]]=np.array(list(map(float,r[5:])))
            if r[4]=='stage12':
                if seed=='4':
                    assert abs(previous.pop((scene,*key[1:]))-row[r[4]][0])<1e-10
                labels=[scene]
                if scene not in ('motion','jitter','flat'):
                    labels+=['texture','iso'+r[2],r[3]+'x']
                for label in labels:
                    groups.setdefault((seed,label),[]).append(key)
assert not previous and len(cases)==272 and all(len(r)==4 for r in cases.values())
print('seed group method n RGB_gain_pct wins ties grad_gain_pct p99_gain_pct worst_RGB_gain_pct')
for (seed,label),keys in groups.items():
    for ref,method in [('native','native_phase'),('stage12','early')]:
        gain=100*(1-np.array([cases[k][method]/cases[k][ref] for k in keys]))
        med=np.median(gain,0).round(3)
        rgb=gain[:,0]
        print(seed,label,method,len(keys),med[0],sum(rgb>1e-7),sum(abs(rgb)<=1e-7),*med[1:],round(rgb.min(),3))
