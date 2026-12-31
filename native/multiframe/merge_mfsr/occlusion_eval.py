"""Use simulator geometry in the scorer only."""
import numpy as np
import csv,sys
from pathlib import Path
from scipy.ndimage import binary_dilation,binary_erosion
from phase_audit import read
from phase_early import reconstruct as previous
from occlusion import visibility,reconstruct
from sweep_methods import L
from text_chart import down

def regions(masks,z):
    h,w=int(z*24),int(z*96)
    n=int(6/z)
    frac=masks.reshape(12,h,n,w,n).mean((2,4))
    obj=frac[0]>=.5
    swept=frac.max(0)>.1
    whole=np.zeros((h,w),bool)
    whole[int(4*z):int(20*z),int(8*z):int(88*z)]=True
    result={'all':whole}
    if obj.any():
        border=binary_dilation(obj,iterations=2)&~binary_erosion(obj,iterations=2)
        result.update(subject=obj&whole,edge=border&whole,
                      trail=swept&~obj&whole,
                      background=~binary_dilation(swept,iterations=int(3*z))&whole)
    return result

def evaluate(folder):
    with np.load(folder/'truth.npz') as f:
        target,masks=f['image'],f['masks']
    for i,iso,mm,raw,flow,bases in read(folder,'aligned.bin'):
        weights,gate=visibility(raw,flow,iso,True)
        for z,base in zip([1.5,2.],bases):
            truth=down(target,int(6/z))
            areas=regions(masks,z)
            original=previous(base,raw,flow,iso,z)
            weighted=reconstruct(base,raw,flow,iso,z,weights)
            hard=reconstruct(base,raw,flow,iso,z,(weights>=.55).astype(float))
            yy,xx=np.indices(base.shape[:2])
            risk=(1-weights[1:]).mean(0)[20+((yy+.5)/z).astype(int),((xx+.5)/z).astype(int)]
            strength=gate[20+((yy+.5)/z).astype(int),((xx+.5)/z).astype(int)]
            gated=original+(weighted-original)*strength[...,None]
            alpha=np.clip((risk-.2)/.5,0,1)[...,None]
            fallback=weighted*(1-alpha)+base.clip(0,1)*alpha
            if mm==230 and iso in (800,12800) and z==2:
                np.savez(folder/f'example{iso}.npz',before=original,weighted=weighted,gated=gated,strength=strength,
                         fallback=fallback,hard=hard,truth=truth,risk=risk)
            for method,out in [('stage14',original),('weighted',weighted),('hard',hard),('fallback',fallback),('gated',gated)]:
                assert np.isfinite(out).all() and out.min()>=0 and out.max()<=1
                d=out-truth
                gy,gx=np.gradient(d@L)
                for region,keep in areas.items():
                    assert keep.any()
                    yield [folder.name,mm,iso,z,region,method,int(keep.sum()),
                           np.sqrt(np.mean(d[keep]**2)),np.sqrt(np.mean((gx*gx+gy*gy)[keep])),
                           np.percentile(abs(d[keep]),99),risk[keep].mean()]

if __name__=='__main__':
    csv.writer(sys.stdout,lineterminator='\n').writerows(evaluate(Path(sys.argv[1])))
