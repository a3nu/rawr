"""Moving opaque objects on a textured backdrop. Masks for scoring only."""
import sys,subprocess
from pathlib import Path
import numpy as np
from scipy.ndimage import gaussian_filter,map_coordinates
from text_chart import down

S=6
def generate(folder):
    folder.mkdir(exist_ok=True)
    name=folder.name[:-1]
    seed=int(folder.name[-1])
    rng=np.random.default_rng(6100+seed)
    Y,X=(np.indices((64*S,96*S))+.5)/S
    grain=gaussian_filter(rng.normal(size=X.shape),.85*S)
    grain/=grain.std()
    p=rng.uniform(0,6)
    scene=.32+.075*grain+.06*np.sin(1.7*X+.6*Y+p)+.05*np.cos(.2*X+1.2*Y)
    bg=scene[...,None]*[.79,1,.66]
    bg[((X+.25*Y)%14<.95)|((Y-.21*X)%12<.8)]=[.65,.58,.48]
    moving=name not in ('still','roll')
    def render(i):
        u=(i/11)*(1 if seed==1 else -1)
        if name=='return':
            u=np.sin(i*np.pi/4)
        x=X-(43 if seed==1 else 55)-u*17
        y=Y-32-u*(6 if seed==1 else -7)
        mask=(x*x/100+y*y/72<1) if seed==1 else (np.abs(x+.25*y)<8)&(abs(y)<10)
        if name=='post':
            mask=(abs(x-.35*y)<2.1)&(abs(y)<19)
        if not moving:
            mask[:]=False
        obj=(.62+.19*np.sin(1.2*x-.7*y+p))[...,None]*[1,.51,.31]
        if seed==3:
            obj=.72*obj+.28*bg
        if name=='colour':
            obj=(.43+.09*np.cos(.6*x+y))[...,None]*[1,.73,.98]
        return gaussian_filter(np.where(mask[...,None],obj,bg),(.31*S,.31*S,0)).clip(0,1),mask
    frames=[render(i) for i in range(12)]
    np.savez(folder/'truth.npz',image=frames[0][0][20*S:44*S],
             masks=np.array([m[20*S:44*S] for _,m in frames]))
    y,x=np.indices((64,96))
    c=x%2+y%2
    with (folder/'input.raw').open('wb') as f:
        for mm in (35,230):
            rng=np.random.default_rng(50900+seed*753+mm)
            clean=[]
            for i,(rgb,_) in enumerate(frames):
                dx,dy=rng.normal(size=2)*(1 if mm==35 else 2.3) if i else (0,0)
                angle=rng.uniform(-.028,.028) if i else 0
                if name in ('still','cross','post'):
                    angle=0
                u,v=X-48-dx,Y-32-dy
                coords=[(32+v*np.cos(angle)-u*np.sin(angle))*S-.5,
                        (48+u*np.cos(angle)+v*np.sin(angle))*S-.5]
                blur=rng.uniform(.5,1.5)*(.1 if mm==35 else .27)
                a=gaussian_filter(rgb,(blur*S,blur*S,0))
                b=np.stack([map_coordinates(a[...,j],coords,order=1,mode='reflect')
                            for j in range(3)],axis=2)
                clean.append(down(b,S)[y,x,c])
            for iso in (50,800,3200,12800):
                shot=iso/4e6*np.array([1.1,1.,1.25])[c]
                raw=rng.poisson(clean/shot)*shot+rng.normal(size=(12,64,96))*3*shot
                np.array([iso,mm],'f').tofile(f)
                raw.clip(0,1).astype('f').tofile(f)
    with (folder/'input.raw').open('rb') as src,(folder/'output.bin').open('wb') as dst:
        subprocess.run([folder.parent/'gen'],stdin=src,stdout=dst,check=True)

if __name__=='__main__':
    generate(Path(sys.argv[1]))
