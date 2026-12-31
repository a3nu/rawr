"""Exploratory policy. Separate from preselected validation results."""
import sys,csv
from pathlib import Path
import numpy as np
from phase_audit import read
from motion_mesh import conservative
root=Path(sys.argv[1])
keys=sorted(p.stem for p in root.glob('*[678].early'))
assert len(keys)==20
choices={}
for key in keys:
    p=root/key
    for i,iso,mm,raw,flow,_ in read(p):
        branch,d=conservative(raw,flow,iso)
        if branch=='local':
            expected=np.fromfile(p/'local.nodes','f').reshape(8,12,2,3,2)[i]
        else:
            expected=np.fromfile(p/'shift.bin','f').reshape(8,12,2)[i]
        np.testing.assert_array_equal(d.astype('f'),expected)
        choices[key,str(mm),str(iso)]=branch
groups={}
with (root/'exploratory.csv').open('w') as out:
    w=csv.writer(out,lineterminator='\n')
    w.writerow('key mm iso scale region branch gain_pct'.split())
    for split in ('development','validation'):
        for row in csv.DictReader((root/(split+'.csv')).open()):
            key,mm,iso,z,r=[row[k] for k in ('key','mm','iso','scale','region')]
            method=choices[key,mm,iso]
            gain=100*(1-float(row[method])/float(row['stage13']))
            w.writerow([key,mm,iso,z,r,method,gain])
            if r!='all':
                label=r
            elif key[:-1] in ('slide','panels'):
                label='split'
            elif key[:-1] in ('flat','jitter'):
                label=key[:-1]
            else:
                label='texture'
            groups.setdefault((split,label),[]).append(gain)
print('split region n RGB_gain_vs_stage13_pct wins ties losses worst_pct')
for k,v in groups.items():
    a=np.array(v)
    print(*k,len(a),round(np.median(a),3),sum(a>1e-4),sum(abs(a)<=1e-4),sum(a< -1e-4),round(min(a),3))
