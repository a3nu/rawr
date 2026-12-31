"""Anchor-relative visibility estimated from aligned CFA measurements."""
import numpy as np
from scipy.ndimage import gaussian_filter, map_coordinates, maximum_filter
from text_refine import refine
from temporal_guard import drift
from sweep_methods import candidates

def visibility(raw,flow,iso,return_gate=False):
    n,h,w=raw.shape
    y,x=np.indices((h,w))
    cfa=x%2+y%2
    # Smooth each colour separately before comparing warped Bayer data.
    planes=[]
    for c in range(3):
        mask=(cfa==c).astype(float)
        planes.append(gaussian_filter(raw*mask,(0,1.15,1.15))/gaussian_filter(mask,1.15))
    guide=np.stack(planes,axis=-1)
    ref=guide[0]
    level=iso/4e6
    sd=np.sqrt(level*np.maximum(ref,.01)+9*level**2)
    gy,gx=np.gradient(ref,axis=(0,1))
    tolerance=.026+1.6*sd+.55*np.hypot(gx,gy)
    weights=np.ones(raw.shape,dtype=float)
    evidence=np.zeros_like(weights)
    for i in range(1,n):
        u=x+flow[i,:,:,0]
        v=y+flow[i,:,:,1]
        warped=np.stack([map_coordinates(guide[i,...,c],[v,u],order=1,mode='nearest')
                         for c in range(3)],axis=2)
        # Test for spatially coherent signed changes. Fine registration
        # errors often have cancelling signs across neighbouring edges.
        diff=gaussian_filter(warped-ref,(1.05,1.05,0))
        score=np.max(abs(diff)/(.066+1.4*sd+.4*np.hypot(gx,gy)),axis=2)
        evidence[i]=np.where((flow[i,...,2]>0)&(u>=2)&(u<w-3)&(v>=2)&(v<h-3),score,0)
        discrepancy=np.max(abs(warped-ref)/tolerance,axis=2)
        core=np.clip((discrepancy-1)/.9,0,1)
        risk=gaussian_filter(maximum_filter(core,3),.65)
        weights[i]=np.where((flow[i,...,2]>0)&(u>=0)&(u<w-1)&(v>=0)&(v<h-1),1-risk,0)
    if return_gate:
        supported=np.partition(evidence,-3,axis=0)[-3]
        gate=np.clip((gaussian_filter(supported,.85)-1.0)/.45,0,1)
        return weights,gaussian_filter(maximum_filter(gate,3),.65)
    return weights

def reconstruct(base,raw,flow,iso,z,weights):
    trace={}
    out=refine(base,raw,flow,iso,z,True,True,True,trace,confidence=weights)
    mask=drift(raw,flow,iso,z)
    checked=np.where(mask[...,None],trace['safe'],out)
    return next(im for n,im in candidates(checked,mask,iso,z,**trace) if n=='select_half')
