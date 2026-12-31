import csv
from pathlib import Path
import sys
import numpy as np

root = Path(sys.argv[1])
fixtures = Path(sys.argv[2])
keys = [str(i)+str(j) for i in [2,3] for j in range(5)]
keys += [s+str(i) for s in ['weave','hair','brick','leaves','motion'] for i in range(2)]
with (root/'scores.csv').open('w') as out:
    out.write('key,scene,mm,iso,scale,method,rgb,p99,false,lost,blank\n')
    for key in keys:
        out.write((root/(key+'.csv')).read_text())
with (root/'scores.csv').open() as f:
    rows = list(csv.DictReader(f))
def identity(r):
    return tuple(r[k] for k in ('key','mm','iso','scale','method'))
data = {identity(r):r for r in rows}
assert len(data)==len(rows)==1280
with (fixtures/'hold.csv').open() as f:
    verified = 0
    for r in csv.DictReader(f):
        if r['method'] in ('base','selective'):
            r['key'] = r['seed']+r['kind']
            v = data[identity(r)]
            for k in ('rgb','false','lost','blank'):
                np.testing.assert_allclose(float(v[k]),float(r[k]),atol=1e-10,rtol=1e-7)
            verified += 1
    assert verified==320
print('group n RGB_gain_vs_S9_pct wins ties p99_gain_vs_S9_pct RGB_gain_vs_base_pct S9_false new_false S9_lost new_lost S9_blank new_blank')
groups = {}
for r in rows:
    if r['method']!='base':
        continue
    scene = r['scene']
    labels = [scene]
    if scene not in ['blank','motion']:
        group = 'text' if r['key'].isdigit() else 'texture'
        labels.extend([group,group+'_'+r['iso'],group+'_'+r['scale']+'x'])
    for label in labels:
        groups.setdefault(label,[]).append(identity(r)[:-1])
method = sys.argv[3] if len(sys.argv)>3 else 'checked'
for label,ids in groups.items():
    def values(method,field):
        return np.array([float(data[k+(method,)][field]) for k in ids])
    def gains(field,ref='selective'):
        return 100*(1-values(method,field)/values(ref,field))
    delta = gains('rgb')
    print(label,len(ids),round(np.median(delta),3),sum(delta>1e-8),sum(abs(delta)<=1e-8),
          round(np.median(gains('p99')),3),round(np.median(gains('rgb','base')),3),
          *[int(values(m,k).sum()) for k in ('false','lost','blank') for m in ('selective',method)])
