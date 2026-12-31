import csv,sys
from pathlib import Path
import numpy as np
root=Path(sys.argv[1])
validation=len(sys.argv)>2 and sys.argv[2]=="validation"
data={}
groups={}
with (root/("validation.csv" if validation else "results.csv")).open('w') as out:
    out.write('key,mm,iso,scale,region,method,pixels,rgb,gradient,p99,risk\n')
    for path in sorted(root.glob("*3.csv" if validation else "*[12].csv")):
        for row in csv.reader(path.open()):
            key,mm,iso,z,area,method=row[:6]
            idx=tuple(row[:5])
            case=data.setdefault(idx,{})
            assert method not in case
            case[method]=np.array(row[7:10],float)
            out.write(','.join(row)+'\n')
            if method!='stage14':
                continue
            scene=key[:-1]
            labels=[scene+'_'+area]
            if scene not in ('still','roll'):
                labels.extend(['moving_'+area,'seed'+key[-1]+'_'+area])
                if area in ('all','trail','background'):
                    labels.extend(['iso'+iso+'_'+area,z+'x_'+area,mm+'mm_'+area])
            for label in labels:
                groups.setdefault(label,[]).append(idx)
assert len(data)==(432 if validation else 864) and all(len(v)==5 for v in data.values())
print('group method n RGB_gain_pct wins ties losses gradient_gain_pct p99_gain_pct worst_RGB_gain_pct')
for label,keys in groups.items():
    ref=np.array([data[k]['stage14'] for k in keys])
    for method in ('weighted','hard','fallback','gated'):
        gain=100*(1-np.array([data[k][method] for k in keys])/ref)
        assert np.isfinite(gain).all()
        m=np.median(gain,axis=0).round(3)
        rgb=gain[:,0]
        print(label,method,len(keys),m[0],sum(rgb>1e-5),sum(abs(rgb)<=1e-5),
              sum(rgb< -1e-5),*m[1:],round(min(rgb),3))
