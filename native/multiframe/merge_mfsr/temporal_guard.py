"""Suppress detail updates where registered RAW values drift over time."""
import numpy as np
from scipy.ndimage import gaussian_filter, maximum_filter

def drift(raw, flow, iso, scale):
    f,y,x = np.indices(raw.shape)
    u = x-flow[...,0]
    v = y-flow[...,1]
    m = flow[f,v.round().astype(int).clip(0,63),u.round().astype(int).clip(0,95)]
    u,v = x-m[...,0],y-m[...,1]
    keep = (m[...,2]>0)&(u>=0)&(v>=0)&(u<96)&(v<64)
    # Compare three successive four-frame groups on the same reference grid.
    # Use only green sites so repeating CFA colour does not mimic movement.
    keep &= (x+y)%2==1
    a,b = np.floor(u[keep]).astype(int),np.floor(v[keep]).astype(int)
    dx,dy = u[keep]-a,v[keep]-b
    sums = np.zeros((3,64,96))
    mass = np.zeros_like(sums)
    for i,wx in [(0,1-dx),(1,dx)]:
        for j,wy in [(0,1-dy),(1,dy)]:
            idx = f[keep]//4,(b+j).clip(0,63),(a+i).clip(0,95)
            np.add.at(sums,idx,wx*wy*raw[keep])
            np.add.at(mass,idx,wx*wy)
    blur = lambda im: gaussian_filter(im,(0,1,1))
    support = blur(mass)
    means = blur(sums)/np.maximum(support,1e-8)
    level = iso/4e6
    noise = np.sqrt(level*np.maximum(means.mean(0),.01)+9*level**2)
    unstable = (np.ptp(means,axis=0)>.025+1.5*noise)|(support.min(0)<.5)
    mask = maximum_filter(unstable,size=7)
    yy,xx = np.indices((int(24*scale),int(96*scale)))
    return mask[20+((yy+.5)/scale).astype(int),((xx+.5)/scale).astype(int)]
