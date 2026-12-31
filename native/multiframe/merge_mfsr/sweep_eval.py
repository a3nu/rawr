from pathlib import Path
import csv
import sys
import numpy as np
from sweep_methods import candidates,L

def evaluate(path):
    key=path.stem.split('_')[0]
    scene = ['print','colour','shadow','bright','blank'][int(key[1])] if key.isdigit() else key[:-1]
    with np.load(path) as cache:
        inputs = dict(cache)
    target = inputs.pop('truth')
    mm = int(inputs.pop('mm'))
    iso,z = int(inputs['iso']),float(inputs['z'])
    left,right = (30,66) if scene in ('motion','jitter') else (8,88)
    crop=np.s_[int(4*z):int(20*z),int(left*z):int(right*z)]
    truth=target[crop]
    if key.isdigit():
        paper,ink=[(.79,.045),((.77,.72,.52),(.08,.19,.65)),(.085,.012),(.06,1.),(.45,.35)][int(key[1])]
        p=np.ones(3)*paper
        direction=np.ones(3)*ink-p
        def coverage(im):
            return (im-p)@direction/(direction@direction)
        ref=coverage(truth)
    for name,im in candidates(**inputs):
        out=im[crop]
        assert np.isfinite(out).all() and out.min()>=0 and out.max()<=1
        d=out-truth
        l=d@L
        grad=np.sqrt(sum(np.mean(np.diff(l,axis=k)**2) for k in (0,1)))
        rgb=np.sqrt(np.mean(d*d))
        chroma=np.sqrt(np.mean((d[:,:,[0,2]]-d[:,:,1:2])**2))
        false=lost=0
        if key.isdigit():
            cov=coverage(out)
            false=np.sum((ref<.25)&(cov>=.5))
            lost=np.sum((ref>.75)&(cov<.5))
        yield [key,scene,mm,iso,z,name,rgb,grad,chroma,false,lost,np.percentile(abs(d),99)]

if __name__=='__main__':
    root=Path(sys.argv[1])
    key=sys.argv[2]
    paths=sorted(root.glob(key+'_*.npz'))
    assert len(paths)==16
    with (root/(key+'.csv')).open('w') as f:
        writer=csv.writer(f,lineterminator='\n')
        for path in paths:
            writer.writerows(evaluate(path))
