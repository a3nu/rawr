"""Send estimated translations into the native reference merge."""
from pathlib import Path
import sys,subprocess
import numpy as np
from phase_audit import read
from phase_fit import polish
from text_refine import refine
from text_chart import down
from temporal_guard import drift
from sweep_methods import candidates,L

def reconstruct(base,raw,flow,iso,z):
    trace={}
    out=refine(base,raw,flow,iso,z,True,True,True,trace)
    mask=drift(raw,flow,iso,z)
    checked=np.where(mask[...,None],trace['safe'],out)
    return next(im for n,im in candidates(checked,mask,iso,z,**trace) if n=='select_half')

def evaluate(folder):
    offsets=folder/'shift.bin'
    with offsets.open('wb') as f:
        for _,iso,_,raw,flow,_ in read(folder):
            phase=polish(raw,flow,iso)
            (phase[:,32,48,:2]-flow[:,32,48,:2]).astype('f').tofile(f)
    with (folder/'input.raw').open('rb') as src,(folder/'early.bin').open('wb') as dst:
        subprocess.run([folder.parent/'early',offsets],stdin=src,stdout=dst,check=True)
    target=np.load(folder/'target.npy')
    for old,new in zip(read(folder),read(folder,'early.bin'),strict=True):
        i,iso,mm,raw,flow,bases=old
        assert old[:3]==new[:3]
        corrected=new[4]
        np.testing.assert_allclose(corrected,polish(raw,flow,iso),atol=2e-6,rtol=1e-6)
        for z,base,early in zip((1.5,2.),bases,new[5],strict=True):
            a,b=(30,66) if folder.name[:-1] in ('motion','jitter') else (8,88)
            crop=np.s_[int(4*z):int(20*z),int(a*z):int(b*z)]
            truth=down(target,int(12/z))[crop].clip(0,1)
            for name,img in [('native',base),('native_phase',early),
                             ('stage12',reconstruct(base,raw,flow,iso,z)),
                             ('early',reconstruct(early,raw,corrected,iso,z))]:
                d=img[crop]-truth
                assert np.isfinite(d).all()
                grad=np.sqrt(sum(np.mean(np.diff(d@L,axis=k)**2) for k in (0,1)))
                print(folder.name,mm,iso,z,name,np.sqrt(np.mean(d*d)),grad,np.percentile(abs(d),99))
if __name__=='__main__':
    evaluate(Path(sys.argv[1]))
