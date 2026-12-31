"""Replay a deterministic pre-merge route against exactly matched branches."""
import csv,sys
from pathlib import Path
import numpy as np
from motion_mesh import route
from phase_audit import read

root=Path(sys.argv[1])
split=sys.argv[2]
valid=split=='validation'
keys=[p.stem for p in sorted(root.glob('*[8].csv' if valid else '*[67].csv'))]
assert len(keys)==(8 if valid else 12)
data={}
groups={}
routes={}
with (root/(split+'.csv')).open('w') as f:
    writer=csv.writer(f,lineterminator='\n')
    writer.writerow('key mm iso scale region route stage12 stage13 confidence local selected grad13 grad_selected p9913 p99_selected'.split())
    for key in keys:
        prior={}
        for line in (root/(key+'.early')).read_text().splitlines():
            _,mm,iso,z,name,rgb,*_=line.split()
            prior[mm,iso,z,name]=float(rgb)
        assert len(prior)==64
        for i,iso,mm,raw,flow,_ in read(root/key):
            routes[key,str(mm),str(iso)]=route(raw,flow,iso)
        for r in csv.reader((root/(key+'.csv')).open()):
            idx=tuple(r[:5])
            if r[4]=="all" and r[5] in ("stage12","stage13"):
                assert abs(float(r[6])-prior[r[1],r[2],r[3],"early" if r[5]=="stage13" else "stage12"])<1e-10
            assert r[0]==key
            row=data.setdefault(idx,{})
            assert r[5] not in row
            row[r[5]]=np.array(list(map(float,r[6:9])))
    assert len(data)==(224 if valid else 384)
    for idx,row in data.items():
        key,mm,iso,z,region=idx
        scene=key[:-1]
        name=routes[key,mm,iso]
        row['selected']=row[name]
        writer.writerow([*idx,name,*[row[m][0] for m in ('stage12','stage13','confidence','local','selected')],
                         row['stage13'][1],row[name][1],row['stage13'][2],row[name][2]])
        if region=='all':
            labels=[scene]
            if scene in ('panels','slide'):
                labels+=['split']
            elif scene not in ('flat','jitter'):
                labels+=['texture','texture_iso'+iso]
        else:
            labels=['split_'+region,scene+'_'+region]
        for label in labels:
            groups.setdefault(label,[]).append(idx)
print('group reference method n RGB_gain_pct wins ties losses gradient_gain_pct p99_gain_pct worst_RGB_gain_pct')
for group,ids in groups.items():
    for ref,method in [('stage12','stage13'),('stage12','selected'),('stage13','local'),('stage13','selected')]:
        gain=np.array([100*(1-data[k][method]/data[k][ref]) for k in ids])
        rgb=gain[:,0]
        med=np.median(gain,0).round(3)
        print(group,ref,method,len(rgb),med[0],sum(rgb>1e-4),sum(abs(rgb)<=1e-4),
              sum(rgb< -1e-4),*med[1:],round(rgb.min(),3))
