import csv,sys,statistics as st,math
rows=list(csv.DictReader(open(sys.argv[1])))
methods=list(dict.fromkeys(r['method'] for r in rows))
assert len(methods)==10 and len(rows)==6400
assert len({tuple(r.values())[:6] for r in rows})==6400
assert all(math.isfinite(float(v)) for r in rows for k,v in r.items() if k!="method")
print('set method texture_gain% wins strip_gain% strip_worst% passes amplitude alias')
for group,select in [('edge',lambda r:r['scene']=='8'),('static',lambda r:r['scene']=='9'),('normal',lambda r:r['scene'] in '0157'),('long',lambda r:r['scene'] in '0157' and r['mm'] in ('230','460')),('highISO',lambda r:r['scene'] in '0157' and r['iso']=='12800'),('extreme',lambda r:r['scene'] in '0157' and r['mm']=='460' and r['shutter']=='4'),('diagonal',lambda r:r['scene']=='5'),('weak',lambda r:r['scene']=='6'),('shift',lambda r:r['scene']=='7'),('chart',lambda r:r['scene']=='0'),('fresh',lambda r:r['scene']=='1'),('absent',lambda r:r['scene']=='2'),('colour',lambda r:r['scene']=='3'),('motion',lambda r:r['scene']=='4'),('tele',lambda r:r['scene'] in '01' and r['mm'] in ('230','460')),('slow460',lambda r:r['scene'] in '01' and r['mm']=='460' and r['shutter']=='4'),('iso12800',lambda r:r['scene'] in '01' and r['iso']=='12800')]:
    for m in methods:
        a=[r for r in rows if select(r) and r['method']==m]
        if not a:continue
        if m=='base':base=a
        assert all(list(x.values())[:5]==list(y.values())[:5] for x,y in zip(a,base,strict=True))
        def gain(k):return [100*(1-float(x[k])/float(y[k])) for x,y in zip(a,base)]
        p=sum(int(x['pass']) for x in a)
        print(group,m,round(st.median(gain('texture')),2),sum(v>0 for v in gain('texture')),round(st.median(gain('strip')),2),round(min(gain('strip')),2),f'{p}/{len(a)}' if p>=0 else '-',*(round(st.median(float(r[k]) for r in a),6) for k in ['amplitude','alias']))
