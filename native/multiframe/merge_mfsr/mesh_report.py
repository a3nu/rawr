"""Paired Stage 14 statistics and validation against the Stage 13 runner."""
import csv,sys
from pathlib import Path
import numpy as np

root=Path(sys.argv[1])
prior={}
for path in root.glob('*[67].early'):
    for line in path.read_text().splitlines():
        key,mm,iso,z,method,rgb,grad,p99=line.split()
        if method in ('stage12','early'):
            prior[key,mm,iso,z,'stage12' if method=='stage12' else 'stage13']=[float(rgb),float(grad),float(p99)]
assert len(prior)==384
data={}
groups={}
with (root/'results.csv').open('w') as f:
    f.write('key,mm,iso,scale,region,method,rgb,gradient,p99,changed_nodes,accepted_frames\n')
    for path in sorted(root.glob('*[67].csv')):
        for r in csv.reader(path.open()):
            key,mm,iso,z,region,method=r[:6]
            idx=tuple(r[:5])
            score=np.array(list(map(float,r[6:9])))
            if region=='all' and method in ('stage12','stage13'):
                np.testing.assert_allclose(score,prior.pop((key,mm,iso,z,method)),rtol=1e-7,atol=1e-10)
            row=data.setdefault(idx,{})
            assert method not in row
            row[method]=score
            f.write(','.join(r)+'\n')
            if method!='stage12':
                continue
            scene=key[:-1]
            if region!='all':
                labels=[scene+'_'+region,'split_'+region]
            else:
                labels=[scene]
                if scene in ('panels','slide'):
                    labels+=['split','split_'+key[-1],'split_iso'+iso,'split_'+z+'x']
                elif scene not in ('flat','jitter'):
                    labels+=['texture','texture_iso'+iso,'texture_'+z+'x']
            for label in labels:
                groups.setdefault(label,[]).append(idx)
assert not prior and len(data)==384 and all(len(v)==4 for v in data.values())
print('group reference method n RGB_gain_pct wins ties losses gradient_gain_pct p99_gain_pct worst_RGB_gain_pct')
for group,keys in groups.items():
    for ref,method in [('stage12','stage13'),('stage12','confidence'),('stage12','local'),
                       ('stage13','confidence'),('stage13','local'),('confidence','local')]:
        gain=np.array([100*(1-data[k][method]/data[k][ref]) for k in keys])
        rgb=gain[:,0]
        med=np.median(gain,0).round(3)
        print(group,ref,method,len(rgb),med[0],sum(rgb>1e-6),sum(abs(rgb)<=1e-6),
              sum(rgb< -1e-6),*med[1:],round(rgb.min(),3))
