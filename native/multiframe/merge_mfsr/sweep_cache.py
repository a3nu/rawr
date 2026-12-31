"""Cache Stage 11 intermediate arrays once per burst and scale."""
import sys
from pathlib import Path
import numpy as np
from text_chart import chart, down
from text_refine import refine
from temporal_guard import drift

def cache(root,key,old,text):
    if key.isdigit():
        target = chart(*map(int,key))[240:528]
        src,result = text/(key+'.raw'),text/(key+'.bin')
    else:
        folder = (old if int(key[-1])<2 else root)/key
        target = np.load(folder/'target.npy')
        src,result = folder/'input.raw',folder/'output.bin'
    with src.open('rb') as stream, result.open('rb') as f:
        for i in range(8):
            iso,mm = np.fromfile(stream,'f',2).astype(int)
            raw = np.fromfile(stream,'f',12*64*96).reshape(12,64,96)
            flow = np.fromfile(f,'f',12*64*96*3).reshape(12,64,96,3)
            for z in [1.5,2.]:
                h,w = int(z*24),int(z*96)
                base = np.fromfile(f,'f',h*w*3).reshape(h,w,3).astype(float)
                trace = {}
                merged = refine(base,raw,flow,iso,z,True,True,True,trace)
                mask = drift(raw,flow,iso,z)
                checked = np.where(mask[...,None],trace['safe'],merged)
                np.savez(root/f'{key}_{i}_{z}.npz',im=checked,mask=mask,iso=iso,mm=mm,
                         truth=down(target,int(12/z)).clip(0,1),z=z,**trace)
        assert not f.read(1) and not stream.read(1)

if __name__=='__main__':
    root,old,text,key=sys.argv[1:]
    cache(Path(root),key,Path(old),Path(text))
