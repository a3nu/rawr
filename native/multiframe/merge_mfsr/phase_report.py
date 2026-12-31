"""One alignment estimate per burst, paired image errors for each scale."""
import csv,sys
from pathlib import Path
import numpy as np

root=Path(sys.argv[1])
with (root/'results.csv').open('w') as out:
    out.write('scene,mm,iso,z,method,old_px,phase_px,rgb,gradient,chroma,p99\n')
    for path in sorted(root.glob('*4.csv')):
        out.write(path.read_text())
data={}
groups={}
with (root/'results.csv').open() as f:
    for row in csv.DictReader(f):
        key=tuple(row[k] for k in ('scene','mm','iso','z'))
        method=row['method']
        case=data.setdefault(key,{})
        assert method not in case
        case[method]=np.array([float(row[k]) for k in ('old_px','phase_px','rgb','gradient','chroma','p99')])
        if method!='stage11':
            continue
        scene,mm,iso,z=key
        labels=[scene]
        if scene not in ['motion','jitter','flat']:
            labels.extend(['texture','iso'+iso,'mm'+mm,z+'x'])
            if int(iso)>=6400:
                labels.append('high')
        for label in labels:
            groups.setdefault(label,[]).append(key)
assert len(data)==176 and all(len(x)==10 for x in data.values())
print('group bursts_valid median_old_px median_phase_px improved')
for name,keys in groups.items():
    if name in ('motion','jitter','flat','1.5x','2.0x'):
        continue
    unique=[k for k in keys if k[-1]=='2.0']
    a=np.array([data[k]['stage11'][:2] for k in unique])
    a=a[np.isfinite(a).all(axis=1)]
    if len(a):
        print(name,len(a),*np.median(a,axis=0).round(4),sum(a[:,1]<a[:,0]))
print('group reference method n RGB_gain_pct wins ties grad_gain_pct chroma_gain_pct p99_gain_pct worst_RGB_gain_pct')
for name,keys in groups.items():
    for ref in ('stage11','stage12'):
        for method in data[keys[0]]:
            if method==ref:
                continue
            scores=np.array([data[k][method][2:] for k in keys])
            base=np.array([data[k][ref][2:] for k in keys])
            gain=100*(base-scores)/np.maximum(base,1e-12)
            assert np.all(np.isfinite(gain))
            m=np.median(gain,0).round(3)
            rgb=gain[:,0]
            print(name,ref,method,len(keys),m[0],sum(rgb>1e-7),sum(abs(rgb)<=1e-7),*m[1:],round(rgb.min(),3))
