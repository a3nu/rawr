"""Compare paired scores with Stage 11. Check all historic baseline rows."""
import sys,csv
from pathlib import Path
import numpy as np

root,prior,split = Path(sys.argv[1]),Path(sys.argv[2]),sys.argv[3]
dev = split=='dev'
textures = ['weave','hair','brick','leaves']
scenes = textures+['motion']
if not dev:
    scenes += ['colourgrid','night','flat','bark','chirp','jitter']
    textures += ['colourgrid','night','bark','chirp']
keys = ([str(i)+str(j) for i in [2,3] for j in range(5)] if dev else [])
keys += [s+str(i) for s in scenes for i in ([0,1] if dev else [2,3])]
dest=root/(split+'.csv')
with dest.open('w') as out:
    out.write('key,scene,mm,iso,scale,method,rgb,grad,chroma,false,lost,p99\n')
    for k in keys:
        out.write((root/(k+'.csv')).read_text())
def index(r):
    return tuple(r[k] for k in ('key','mm','iso','scale'))
methods={}
groups={}
with dest.open() as f:
    for r in csv.DictReader(f):
        method=methods.setdefault(r['method'],{})
        idx=index(r)
        assert idx not in method
        method[idx]=[float(r[k]) for k in ('rgb','grad','chroma','false','lost','p99')]
        if r['method']!='stage11':
            continue
        s=r['scene']
        labels=[s]
        if s in textures:
            labels+=['texture','iso'+r['iso'],r['scale']+'x','mm'+r['mm']]
            if int(r['iso'])>=6400:
                labels+=['high']
        if idx[0].isdigit() and s!='blank':
            labels+=['text']
        for label in labels:
            groups.setdefault(label,[]).append(idx)
assert all(len(v)==16*len(keys) for v in methods.values())
if dev:
    with (prior/'scores.csv').open() as f:
        count=0
        for r in csv.DictReader(f):
            if r['method']=='checked':
                a=methods['stage11'][index(r)]
                np.testing.assert_allclose([a[i] for i in [0,3,4,5]],
                    [float(r[k]) for k in ('rgb','false','lost','p99')],atol=1e-10)
                count+=1
        assert count==320
print('group method n RGBpct wins ties gradpct chromapct p99pct worstRGBpct false lost')
for group,ids in groups.items():
    for name,data in methods.items():
        scores=np.array([data[k] for k in ids])
        if name=='stage11':
            ref=scores
        gains=100*(ref-scores)/np.maximum(ref,1e-12)
        med=np.median(gains,0).round(3)
        rgb=gains[:,0]
        print(group,name,len(ids),med[0],sum(rgb>1e-7),sum(abs(rgb)<=1e-7),
              med[1],med[2],med[5],round(rgb.min(),3),*scores[:,3:5].sum(0).astype(int))
