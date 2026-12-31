"""Run with uv run --no-project python night_report.py RESULTS_DIRECTORY"""
from pathlib import Path
import csv,math,statistics as st,sys
root=Path(sys.argv[1])
raw={}
for plan in ['6-4','12-8','16-8','12-16','16-16','23-16','32-16','44-32']:
    n,t=map(int,plan.split('-'))
    group={}
    with (root/(plan+'.csv')).open() as f:
        for r in csv.DictReader(f):
            key=(r['method'],int(r['mm']),int(r['seed']),int(r['iso']))
            assert key not in group and int(r['shutter'])==t
            vals=[float(r[a]) for a in ['texture','strip','pass','alias']]
            assert all(map(math.isfinite,vals))
            group[key]=vals
    assert len(group)==(96 if t==4 else 128 if n in (32,44) else 224)
    raw[plan]=group
print('Method focal-mm ISO plan time-s detail-passes texture-gain% flat-error-gain% texture-wins joint-wins')
for method in ['combined','base']:
    for lens in [14,23,35,85,170,230,460,'wide','tele','long']:
        for iso in ['all',12800]:
            lenses={'wide':[14,23,35],'tele':[85,170,230,460],'long':[230,460]}.get(lens,[lens])
            reference=raw['12-8']
            keys=[k for k in reference if k[0]==method and k[1] in lenses and (iso=='all' or k[3]==iso)]
            for plan,g in raw.items():
                if not all(k in g for k in keys):continue
                def gains(j):return [100*(1-g[k][j]/reference[k][j]) for k in keys]
                n,t=map(int,plan.split('-'))
                tx,flat=gains(0),gains(1)
                print(method,lens,iso,plan,round(n/t+.003*(n-1),4),f'{int(sum(g[k][2] for k in keys))}/{len(keys)}',round(st.median(tx),2),round(st.median(flat),2),sum(x>0 for x in tx),sum(a>0 and b>0 for a,b in zip(tx,flat)))
print('Near 2 s comparison. 32 at 1/16 (2.093 s) against 16 at 1/8 (2.045 s).')
for method in ['base','combined']:
    for lens in [85,170,230,460,'tele']:
        a,b=raw['32-16'],raw['16-8']
        keys=[k for k in a if k[0]==method and (lens=='tele' or k[1]==lens)]
        print(method,lens,'passes',sum(int(a[k][2]) for k in keys),'vs',sum(int(b[k][2]) for k in keys),'of',len(keys),'texture and strip gains',*(round(st.median(100*(1-a[k][i]/b[k][i]) for k in keys),2) for i in [0,1]))
