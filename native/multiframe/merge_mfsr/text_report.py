import csv,sys,statistics as st
rows=list(csv.DictReader(open(sys.argv[1])))
assert len(rows)==640
for name,sel in [('text',lambda x:x['kind']!='4')]+[(k+v,lambda x,k=k,v=v:x[k]==v and (k=='kind' or x['kind']!='4')) for k in ('kind','iso','scale') for v in sorted({row[k] for row in rows})]:
    for m in ('base','plain','guard','selective'):
        a=[r for r in rows if r['method']==m and sel(r)]
        if m=='base': b=a
        def gains(k):return [100*(1-float(r[k])/float(s[k])) for r,s in zip(a,b,strict=True)]
        print(name,m,len(a),*[round(st.median(gains(k)),2) for k in ('rgb','chroma')],sum(v>0 for v in gains('rgb')),*[sum(int(r[k]) for r in a) for k in ('false','lost','blank','excursion')])
