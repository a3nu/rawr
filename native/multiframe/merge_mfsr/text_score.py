from text_chart import chart,down
from text_refine import refine
import numpy as np
import csv,sys
from pathlib import Path
root=Path(sys.argv[1])
key=sys.argv[2]
seed,kind=map(int,key)
target=chart(seed,kind)
paper,ink=[(.79,.045),((.77,.72,.52),(.08,.19,.65)),(.085,.012),(.06,1.),(.45,.35)][kind]
p=np.ones(3)*paper
direction=np.ones(3)*ink-p
def coverage(im):return (im-p)@direction/(direction@direction)
def rms(a):return np.sqrt(np.mean(a*a))
w=csv.writer(sys.stdout,lineterminator='\n')
w.writerow('seed kind mm iso scale method rgb chroma false lost blank excursion'.split())
with open(root/(key+'.raw'),'rb') as src,open(root/(key+'.bin'),'rb') as f:
    for _ in range(8):
        iso,mm=np.fromfile(src,'f',2).astype(int)
        raw=np.fromfile(src,'f',12*64*96).reshape(12,64,96)
        flow=np.fromfile(f,'f',12*64*96*3).reshape(12,64,96,3)
        for z in [1.5,2.]:
            h,b=int(z*24),int(z*96)
            base=np.fromfile(f,'f',h*b*3).reshape(h,b,3).astype(float)
            crop=np.s_[int(z*4):int(z*20),int(z*8):int(z*88)]
            truth=down(target[240:528],int(12/z))[crop].clip(0,1)
            ref=coverage(truth)
            for method in ['base','plain','guard','selective']:
                im=base if method=='base' else refine(base,raw,flow,iso,z,method!='plain',method=='selective')
                out=im[crop]
                dif=out-truth
                cov=coverage(out)
                w.writerow([seed,kind,mm,iso,z,method,rms(dif),rms(dif[:,:,[0,2]]-dif[:,:,1:2]),int(np.sum((ref<.25)&(cov>=.5))),int(np.sum((ref>.75)&(cov<.5))),int(np.sum(abs(cov)>.5)) if kind==4 else 0,int(np.sum((out<0)|(out>1)))])
    assert not f.read(1) and not src.read(1)
