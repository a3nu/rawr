import numpy as np
from PIL import Image,ImageDraw,ImageFont
from scipy.ndimage import gaussian_filter,shift
import sys
S=12
def chart(seed,kind):
    paper,ink=[(.79,.045),((.77,.72,.52),(.08,.19,.65)),(.085,.012),(.06,1.35),(.45,.45)][kind]
    a=Image.new('L',(96*S,64*S))
    draw=ImageDraw.Draw(a)
    for j,txt in enumerate(['K6 4F 2R 19','R8B 0O 5S rn' if not seed else 'E3F 6G Il1 C','b84 T5 27W']):
        if seed>=2 and j==1: txt='B8A 9g 5S Z2' if seed==2 else 'QO0 E8 11ij'
        family='DejaVuSerif' if seed>=2 else 'DejaVuSans'
        font=ImageFont.truetype('/usr/share/fonts/truetype/dejavu/'+family+'.ttf',S*(9+seed if seed>=2 else 10+seed))
        draw.text((48*S,(12+20*j)*S),txt,fill=255,font=font,anchor='mm')
    mask=gaussian_filter(np.asarray(a)/255.,.31*S)
    # Surrounding registration texture also supports the blank control.
    y,x=np.indices(mask.shape)/S
    border=(np.abs(y-32)>11)*(.04*np.sin(x*.71+y*.4)+.05*np.cos(x*.28-y*.91))
    rgb=np.ones((1,1,3))*paper+mask[:,:,None]*(np.array(ink)-paper)+border[:,:,None]
    return np.maximum(rgb,0)
def down(a,n):
    return a.reshape(a.shape[0]//n,n,a.shape[1]//n,n,3).mean((1,3))
def generate(seed,kind):
    rgb=chart(seed,kind)
    y,x=np.indices((64,96))
    c=x%2+y%2
    for mm in [35,230]:
        rng=np.random.default_rng(928+seed*55+mm)
        signals=[]
        for j in range(12):
            dx,dy=rng.normal(size=2)*(1 if mm==35 else 2.3) if j else (0,0)
            # Approximate residual blur within each exposure.
            blur=(.1 if mm==35 else .27)*rng.uniform(.5,1.5)
            a=gaussian_filter(rgb,(blur*S,blur*S,0))
            b=shift(a,(dy*S,dx*S,0),order=1,mode='nearest')
            signals.append(down(b,S)[y,x,c])
        for iso in [100,1600,6400,12800]:
            shot=iso/4e6*np.array([1.1,1,1.25])[c]
            raw=rng.poisson(signals/shot)*shot+rng.normal(size=(12,64,96))*3*shot
            yield iso,mm,raw.clip(0,1).astype('f')
if __name__=='__main__':
    for iso,mm,raw in generate(int(sys.argv[1]),int(sys.argv[2])):
        sys.stdout.buffer.write(np.array([iso,mm],'f').tobytes()+raw.tobytes())
