"""Isolate modifications to the iterative stage with fixed native base."""
from pathlib import Path
import sys,csv
import numpy as np
from phase_audit import read,error
from phase_fit import polish,known
from temporal_guard import drift
from text_refine import refine
from text_chart import down
from sweep_methods import L,candidates

def run(folder):
    target=np.load(folder/'target.npy')
    name=folder.name[:-1]
    for i,iso,mm,raw,flow,bases in read(folder):
        exact=known(int(folder.name[-1]),mm)
        phase=polish(raw,flow,iso)
        oracle=flow.copy()
        oracle[...,:2]=exact[:,None,None,:]
        e0,e1=error(flow,exact),error(phase,exact)
        for z,base in zip((1.5,2.),bases):
            a,b=(30,66) if name in ('jitter','motion') else (8,88)
            crop=np.s_[int(4*z):int(20*z),int(a*z):int(b*z)]
            truth=down(target,int(12/z))[crop].clip(0,1)
            def score(method,image):
                out=image[crop]
                assert np.isfinite(out).all() and out.min()>=0 and out.max()<=1
                d=out-truth
                grad=np.sqrt(sum(np.mean(np.diff(d@L,axis=k)**2) for k in (0,1)))
                return [name,mm,iso,z,method,e0,e1,np.sqrt(np.mean(d*d)),grad,
                        np.sqrt(np.mean((d[:,:,[0,2]]-d[:,:,1:2])**2)),np.percentile(abs(d),99)]
            mask=drift(raw,flow,iso,z)
            for method,warp,psf,it,cov in [
                ('stage11',flow,0,3,False),('phase',phase,0,3,False),
                ('blur',flow,.2,3,False),('coverage',flow,0,3,True),
                ('long',flow,0,6,False),('joint',phase,.2,6,True),
                ('oracle',oracle,0,3,False)]:
                trace={}
                image=refine(base,raw,warp,iso,z,True,True,True,trace,psf,it,cov)
                checked=np.where(mask[...,None],trace['safe'],image)
                yield score(method,checked)
                if method in ('stage11','phase','joint'):
                    selected=next(im for n,im in candidates(checked,mask,iso,z,**trace) if n=='select_half')
                    yield score('stage12' if method=='stage11' else method+'_12',selected)
if __name__=='__main__':
    writer=csv.writer(sys.stdout,lineterminator='\n')
    writer.writerows(run(Path(sys.argv[1])))
