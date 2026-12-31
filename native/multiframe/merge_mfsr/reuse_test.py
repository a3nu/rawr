"""Keep shared geometry only for the lifetime of one tile and one scale."""
import sys
from pathlib import Path
import numpy as np
from phase_audit import read
from phase_early import reconstruct
from occlusion import visibility,reconstruct as weighted
from temporal_guard import drift
from text_refine import refine,projection
from sweep_methods import candidates

def reuse(base,raw,flow,iso,z,weights,strength):
    matrices=projection(base,raw,flow,iso,z,weights)
    mask=drift(raw,flow,iso,z)
    def render(prepared):
        trace={}
        out=refine(base,raw,flow,iso,z,True,True,True,trace,prepared=prepared)
        checked=np.where(mask[...,None],trace['safe'],out)
        return next(im for n,im in candidates(checked,mask,iso,z,**trace) if n=='select_half')
    original=render([(a,b,c,None) for a,b,c,_ in matrices])
    if not strength.any():
        return original,1
    return original+(render(matrices)-original)*strength[...,None],2

def check(folder):
    for i,iso,mm,raw,flow,bases in read(folder,'aligned.bin'):
        weights,gate=visibility(raw,flow,iso,True)
        for z,base in zip((1.5,2.),bases):
            yy,xx=np.indices(base.shape[:2])
            strength=gate[20+((yy+.5)/z).astype(int),((xx+.5)/z).astype(int)]
            original=reconstruct(base,raw,flow,iso,z)
            changed=weighted(base,raw,flow,iso,z,weights)
            target=original+(changed-original)*strength[...,None]
            out,passes=reuse(base,raw,flow,iso,z,weights,strength)
            np.testing.assert_array_equal(out,target)
            print(folder.name,iso,mm,z,passes)
if __name__=='__main__':
    check(Path(sys.argv[1]))
