"""Exploratory post-validation veto. Uses registered green observations."""
import sys
from pathlib import Path
import numpy as np
from scipy.ndimage import gaussian_filter, maximum_filter
from sweep_methods import candidates,L

def transient(raw,flow,iso,strict):
    f,y,x=np.indices(raw.shape)
    u=x-flow[...,0]
    v=y-flow[...,1]
    m=flow[f,v.round().astype(int).clip(0,63),u.round().astype(int).clip(0,95)]
    u,v=x-m[...,0],y-m[...,1]
    ok=(m[...,2]>0)&(u>=0)&(v>=0)&(u<95)&(v<63)&((x+y)%2==1)
    a,b=u[ok].astype(int),v[ok].astype(int)
    dx,dy=u[ok]-a,v[ok]-b
    sums=np.zeros_like(raw,dtype=float)
    mass=np.zeros_like(sums)
    for i,wx in [(0,1-dx),(1,dx)]:
        for j,wy in [(0,1-dy),(1,dy)]:
            idx=f[ok],b+j,a+i
            np.add.at(sums,idx,wx*wy*raw[ok])
            np.add.at(mass,idx,wx*wy)
    radius=.68 if strict else 1.1
    blur=lambda x:gaussian_filter(x,(0,radius,radius))
    support=blur(mass)
    signal=blur(sums)/np.maximum(support,1e-8)
    center=np.sum(signal*support,0)/np.maximum(support.sum(0),1e-8)
    level=iso/4e6
    noise=np.sqrt(level*np.maximum(center,.01)+9*level**2)
    deviations=(abs(signal-center)>.036+1.4*noise)&(support>.26)
    return maximum_filter(deviations.sum(0)>=2,size=15 if strict else 9)

def protect(im,mask,z,sigma,strict):
    y=im@L
    c=im-y[...,None]
    def spread(a):
        blur=lambda x:gaussian_filter(x,z)
        return np.sqrt(np.maximum(0,blur(a*a)-blur(a)**2))
    colour=np.maximum(spread(c[...,0]),spread(c[...,2]))
    edge=colour>.55*spread(y)+.13*sigma+.001
    if strict:
        edge |= colour>.22*spread(y)+.05*sigma
    yy,xx=np.indices(y.shape)
    return mask[20+((yy+.5)/z).astype(int),((xx+.5)/z).astype(int)]|maximum_filter(edge,size=3)

def evaluate(root,old,text,key,strict):
    if key.isdigit():
        src,result=text/(key+'.raw'),text/(key+'.bin')
    else:
        folder=(old if int(key[-1])<2 else root)/key
        src,result=folder/'input.raw',folder/'output.bin'
    with src.open('rb') as stream,result.open('rb') as f:
        for i in range(8):
            iso,mm=np.fromfile(stream,'f',2).astype(int)
            raw=np.fromfile(stream,'f',12*64*96).reshape(12,64,96)
            flow=np.fromfile(f,'f',12*64*96*3).reshape(12,64,96,3)
            drift=transient(raw,flow,iso,strict)
            for z in (1.5,2.):
                f.seek(int(24*z)*int(96*z)*12,1)
                with np.load(root/f'{key}_{i}_{z}.npz') as fz:
                    inputs=dict(fz)
                truth=inputs.pop('truth')
                assert int(inputs.pop('mm'))==mm and inputs['iso']==iso
                ref=inputs['im']
                selected=next(a for n,a in candidates(**inputs) if n=='select_half')
                mask=protect(ref,drift,z,inputs["sigma"],strict)
                out=np.where(mask[...,None],ref,selected)
                a,b=(30,66) if key[:-1] in ('motion','jitter') else (8,88)
                crop=np.s_[int(4*z):int(20*z),int(a*z):int(b*z)]
                err=lambda x:np.sqrt(np.mean((x[crop]-truth[crop])**2))
                print(key,mm,iso,z,err(ref),err(selected),err(out),mask[crop].mean())
        assert not f.read(1)

if __name__=='__main__':
    root,old,text,key=sys.argv[1:5]
    evaluate(Path(root),Path(old),Path(text),key,"strict" in sys.argv[5:])
