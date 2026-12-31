"""Host colour and detail research. No character recognition in the reconstruction."""
import numpy as np
from scipy.sparse import coo_matrix
from scipy.ndimage import gaussian_filter
def projection(base,raw,flow,iso,scale,confidence=None):
    h,w,_=base.shape
    f,y,x=np.indices(raw.shape)
    # Map each RGGB observation back to the reference. Refine the inverse
    # warp with a second lookup. Overlap weights integrate the sensor area.
    u=x-flow[...,0]
    v=y-flow[...,1]
    m=flow[f,v.round().astype(int).clip(0,63),u.round().astype(int).clip(0,95)]
    u=(x-m[...,0]+.5)*scale
    v=(y-m[...,1]-19.5)*scale
    valid=(m[...,2]>0)&(u>=1)&(u<=w-1)&(v>=1)&(v<=h-1)
    c=(x%2+y%2)[valid]
    u,v,r,idx=u[valid],v[valid],raw[valid],f[valid]
    support_weight=None
    if confidence is not None:
        if confidence.shape!=raw.shape or not np.isfinite(confidence).all() or np.any((confidence<0)|(confidence>1)):
            raise ValueError("Expected finite reference-grid weights in [0,1]")
        support_weight=confidence[idx,(v/scale+20).astype(int),(u/scale).astype(int)]
    shot=iso/4e6*np.array([1.1,1.,1.25])[c]
    matrices=[]
    for half in [0,1]:
        k=idx%2==half
        rows=[]; cols=[]; weights=[]
        for j in [-1,0,1]:
            for i in [-1,0,1]:
                a=u[k].astype(int)+i
                b=v[k].astype(int)+j
                def overlap(pos,z):
                    return np.maximum(0,np.minimum(pos+scale/2,z+1)-np.maximum(pos-scale/2,z))/scale
                weight=overlap(u[k],a)*overlap(v[k],b)
                keep=weight>1e-9
                rows.append(np.flatnonzero(keep)); cols.append(((b*w+a)*3+c[k])[keep]); weights.append(weight[keep])
        A=coo_matrix((np.concatenate(weights),(np.concatenate(rows),np.concatenate(cols))),shape=(sum(k),base.size)).tocsr()
        matrices.append((A,r[k],shot[k],None if support_weight is None else support_weight[k]))
    return matrices

def refine(base,raw,flow,iso,scale,guard=True,selective=False,consensus=False,trace=None,psf=0.,iterations=3,coverage=False,confidence=None,prepared=None):
    matrices=projection(base,raw,flow,iso,scale,confidence) if prepared is None else prepared
    if selective:
        # Estimate evidence for spatially varying colour independently
        # of luminance. Constant colour casts do not justify extra chroma.
        blur=lambda z:gaussian_filter(z,1.65*scale)
        luminance=base@np.array([.25,.5,.25])
        def spread(z):return np.sqrt(np.maximum(blur(z*z)-blur(z)**2,0))
        shot_level=iso/4e6
        sigma=np.sqrt(shot_level*np.maximum(.01,blur(luminance))+9*shot_level**2)
        colour=np.maximum(spread(base[:,:,0]-base[:,:,1]),spread(base[:,:,2]-base[:,:,1]))
        chroma_gate=np.clip((colour-.017-.55*sigma)/(.035+sigma),0,1)[:,:,None]
        detail_gate=np.clip((spread(luminance)-.005-1.1*sigma)/(.012+1.2*sigma),0,1)[:,:,None]
    out=base.copy()
    def optical(im):
        if not psf:
            return im
        from scipy.ndimage import convolve1d
        t=.5*(psf*scale)**2
        kernel=[t,1-2*t,t]
        return convolve1d(convolve1d(im,kernel,axis=0),kernel,axis=1)
    for _ in range(iterations):
        predicted=optical(out).ravel()
        halves=[]
        for A,obs,s,trust_map in matrices:
            pred=A@predicted
            sd=np.sqrt(s*np.maximum(.01,pred)+9*s*s)
            residual=obs-pred
            # White clipping provides a lower bound, never an estimate of
            # the intensity beyond white. No extrapolation above white.
            residual=np.where(obs>=.999,np.maximum(0,residual),residual)
            wt=np.minimum(1,(.09+3*sd)/(np.abs(residual)+1e-8))
            if trust_map is not None:
                wt*=trust_map
            denom=optical((A.T@wt).reshape(out.shape))
            update=optical((A.T@(wt*residual)).reshape(out.shape))/(denom+.12)
            if coverage:
                update*=np.clip(denom*scale**2,0,1)
            halves.append(update)
        a,b=halves
        d=(a+b)*.5
        if guard:
            noise=np.sqrt(iso/4e6*np.maximum(out,.01)+9*(iso/4e6)**2)
            # Suppress updates when alternate frames disagree.
            trust=np.clip(2*a*b/(a*a+b*b+(.35*noise)**2+1e-10),0,1)
            d*=trust
            light=(d[:,:,:1]+2*d[:,:,1:2]+d[:,:,2:])/4
            chroma=d-light
            d=light+.6*chroma+.4*gaussian_filter(chroma,(.85,.85,0))
            if selective:
                d=(light+chroma_gate*(d-light))*detail_gate/(1+noise.mean(axis=2,keepdims=True)*12)
                # Limit the common step at the first channel reaching a rail.
                lo=-np.min(out,axis=2,keepdims=True)
                hi=1-np.max(out,axis=2,keepdims=True)
                d=np.where(chroma_gate==0,np.clip(d,lo,hi),d)
            else:
                d*=1/(1+noise*12)
            d=np.where((out>=.995)&(d>0),0,d)
        out=np.clip(out+.85*d,0,1)
    if consensus:
        if not (guard and selective):
            raise ValueError("consensus requires selective refinement")
        # Reuse final projected residuals. Combine colours before checking
        # agreement to improve support on sparsely sampled Bayer channels.
        luma=np.array([.25,.5,.25])
        u,v=a@luma,b@luma
        agree=np.where(u*v>0,np.sign(u)*np.minimum(abs(u),abs(v)),0)
        contrast=spread(luminance)
        support=np.clip((contrast-.004-.65*sigma)/(.012+.75*sigma),0,1)
        step=np.clip(agree*support,-.3*contrast,.3*contrast)
        step=np.clip(step,-out.min(2),1-out.max(2))
        if trace is not None:
            trace.update(safe=out.copy(),u=u,v=v,step=step,sigma=sigma)
        out+=step[...,None]
    return out
