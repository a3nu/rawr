import csv,sys,statistics as st,math
data=[{k:float(v) for k,v in row.items()} for row in csv.DictReader(open(sys.argv[1]))]
assert len(data)==len({(x['seed'],x['mm'],x['iso'],x['n']) for x in data})==128
assert all(r['samples']>0 and all(map(math.isfinite,r.values())) for r in data)
for name,rows in [('all',data)]+[(str(k)+'='+str(v),[x for x in data if x[k]==v]) for k in ('seed','mm','iso','n') for v in sorted({x[k] for x in data})]:
    print(name,len(rows),'valid',sum(int(r['valid']) for r in rows))
    def gains(prefix):return [100*(1-r[prefix+'corrected']/r[prefix+'base']) for r in rows]
    a,b=gains(''),gains('hold_')
    for key,vals in [('target',a),('held',b)]:
        print(key,'wins',sum(v>0 for v in vals),'median%',round(st.median(vals),3),'worst%',round(min(vals),3))
    print('held improves while target worsens',sum(x<0 and y>0 for x,y in zip(a,b)))
