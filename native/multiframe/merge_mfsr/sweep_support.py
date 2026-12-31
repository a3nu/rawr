"""Measure veto coverage separately from the quality metrics."""
import numpy as np
from pathlib import Path
import sys
from sweep_methods import candidates
root=Path(sys.argv[1])
print('key outputs veto_percent max_change mean_abs_change')
for key in sorted({p.name.split('_')[0] for p in root.glob('*.npz')}):
    veto=[]
    mean=[]
    peak=[]
    for path in root.glob(key+'_*.npz'):
        with np.load(path) as f:
            inputs=dict(f)
        inputs.pop('truth')
        inputs.pop('mm')
        z=float(inputs['z'])
        a,b=(30,66) if key[:-1] in ('motion','jitter') else (8,88)
        crop=np.s_[int(4*z):int(20*z),int(a*z):int(b*z)]
        mask=inputs['mask'][crop]
        out=next(im for method,im in candidates(**inputs) if method=='select_half')
        delta=np.abs(out[crop]-inputs['im'][crop])
        assert np.all(delta[mask]==0)
        peak.append(delta.max())
        mean.append(delta.mean())
        veto.append(mask.mean())
    assert len(veto)==16
    print(key,len(veto),round(100*np.mean(veto),2),round(max(peak),7),round(np.mean(mean),7))
