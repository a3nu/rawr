"""Procedural texture and local-motion controls for the Stage 9 fixture."""
from pathlib import Path
from subprocess import run
import numpy as np
from scipy.ndimage import gaussian_filter, shift
from text_chart import down, S
import sys

def scene(name, seed):
    rng = np.random.default_rng(7100+seed)
    y, x = np.indices((64*S, 96*S))/S
    phase = rng.uniform(0, 6)
    weave = np.sin(2.6*x+.4*y+phase)*np.cos(2.8*y-.2*x)
    field = gaussian_filter(rng.normal(size=x.shape), 1.15*S)
    field /= field.std()
    bg = .36+.09*field+.05*weave
    if name == 'weave':
        lum = .38+.23*weave+.04*field
    elif name == 'hair':
        lum = .19+.12*np.sin(3.6*x+6*np.sin(.12*y+phase)+field*.35)+.03*field
    elif name == 'brick':
        line = ((y+phase)%6 < .85) | ((x+8*((y+phase)//6)+phase)%16 < .8)
        lum = np.where(line,.67,.23+.05*field)
    elif name == 'leaves':
        lum = .095+.035*field
        for _ in range(190):
            a,b,t = rng.uniform([0,0,0],[96,64,np.pi])
            u,v = x-a,y-b
            mask = ((u*np.cos(t)+v*np.sin(t))/3)**2+((v*np.cos(t)-u*np.sin(t))/1.1)**2 < 1
            lum[mask] = rng.uniform(.02,.23)
    else:
        lum = bg
    rgb = lum[...,None]*np.array([.85,1.1,.68])
    if name == "colourgrid":
        stripes = .15*np.sin(1.9*x+.6*y+phase)
        rgb = .36+stripes[...,None]*[1,-.65,.3]+.03*field[...,None]
    elif name == "night":
        rgb = (.055+.019*field+.014*weave)[...,None]*[1,.73,.43]
    elif name == "flat":
        rgb = np.full_like(rgb,.035 if seed%2 else .53)
    elif name == "bark":
        grain = gaussian_filter(rng.normal(size=x.shape),(.8*S,.12*S))
        rgb = (.2+.05*field+.035*grain/grain.std())[...,None]*[1,.76,.51]
    elif name == "chirp":
        rgb = (.4+.25*np.cos(.032*x*x+phase+.43*y))[...,None]*[.9,1,.95]
    if name in ("panels","slide"):
        # Two textured surfaces with a stationary vertical seam.
        texture = .39+.105*field+.07*np.sin(1.3*x+.5*y+phase)+.035*weave
        tex = gaussian_filter(texture,.31*S)
        for delta in [0,1,-1,.5,-.5,0]:
            dy = delta*(1.25 if name=="panels" else 2.5)
            left = shift(tex,(dy*S,0),order=1,mode="reflect")
            right = shift(tex,(-dy*S,0),order=1,mode="reflect") if name=="panels" else tex
            yield (np.where(x<(48 if seed<8 else 40),left,right)[...,None]*[.88,1,.78]).clip(0,1)
        return
    if name in ('motion','jitter'):
        for dx in ([0,5,-4] if name=='motion' else [0,2,-2]):
            box = (np.abs(x-48-dx)<11)&(np.abs(y-32)<8)
            obj = (.5+.29*np.cos(1.7*(x-dx)+phase))[...,None]*[1,.75,.55]
            yield gaussian_filter(np.where(box[...,None],obj,rgb),(.31*S,.31*S,0)).clip(0,1)
    else:
        yield gaussian_filter(rgb,(.31*S,.31*S,0)).clip(0,1)

def generate(root,name,seed):
    images = list(scene(name,seed))
    target = images[0]
    np.save(root/'target.npy', target[240:528])
    y,x = np.indices((64,96))
    channel = x%2+y%2
    with (root/'input.raw').open('wb') as f:
        for mm in [35,230]:
            rng = np.random.default_rng(5560+seed*71+mm)
            clean = []
            for i in range(12):
                dx,dy = rng.normal(size=2)*(1 if mm==35 else 2.3) if i else (0,0)
                blur = rng.uniform(.5,1.5)*(.1 if mm==35 else .27)
                src = images[(i if name in ('jitter','panels','slide') else i//4)%len(images)]
                a = gaussian_filter(src,(blur*S,blur*S,0))
                b = shift(a,(dy*S,dx*S,0),order=1,mode='nearest')
                clean.append(down(b,S)[y,x,channel])
            for iso in ([100,1600,6400,12800] if seed<2 else [100,6400,12800,25600]):
                shot = iso/4e6*np.array([1.1,1,1.25])[channel]
                raw = rng.poisson(clean/shot)*shot+rng.normal(size=(12,64,96))*3*shot
                np.array([iso,mm],'f').tofile(f)
                raw.clip(0,1).astype('f').tofile(f)
    with (root/'input.raw').open('rb') as src, (root/'output.bin').open('wb') as dst:
        run([root.parent/'gen'],stdin=src,stdout=dst,check=True)

if __name__=='__main__':
    root = Path(sys.argv[1]).resolve()/sys.argv[2]
    root.mkdir(exist_ok=True)
    generate(root, root.name[:-1], int(root.name[-1]))
