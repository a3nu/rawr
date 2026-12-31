"""Evaluate Stage 9 and Stage 11 against the reference exposure."""
import csv
import sys
from pathlib import Path
import numpy as np
from text_chart import chart, down
from text_refine import refine
from temporal_guard import drift

def score(root, key, fixtures):
    text = key.isdigit()
    name = ['print','colour','shadow','bright','blank'][int(key[1])] if text else key[:-1]
    if text:
        seed,kind = map(int,key)
        target = chart(seed,kind)[240:528]
        src, result = fixtures/(key+'.raw'),fixtures/(key+'.bin')
        paper, ink = [(.79,.045), ((.77,.72,.52),(.08,.19,.65)),
                      (.085,.012), (.06,1.), (.45,.35)][kind]
        p = np.ones(3)*paper
        direction = np.ones(3)*ink-p
        def coverage(im):
            return (im-p)@direction/(direction@direction)
    else:
        target = np.load(root/key/'target.npy')
        src, result = root/key/'input.raw',root/key/'output.bin'
    with src.open('rb') as stream, result.open('rb') as f:
        for _ in range(8):
            iso,mm = np.fromfile(stream,'f',2).astype(int)
            raw = np.fromfile(stream,'f',12*64*96).reshape(12,64,96)
            flow = np.fromfile(f,'f',12*64*96*3).reshape(12,64,96,3)
            for z in [1.5,2.]:
                h,w = int(z*24),int(z*96)
                base = np.fromfile(f,'f',h*w*3).reshape(h,w,3).astype(float)
                bounds = (30,66) if name=='motion' else (8,88)
                crop = np.s_[int(z*4):int(z*20),int(z*bounds[0]):int(z*bounds[1])]
                truth = down(target,int(12/z))[crop].clip(0,1)
                for method in ['base','selective','consensus','checked']:
                    if method=='checked':
                        mask = drift(raw,flow,iso,z)[crop]
                        out = np.where(mask[...,None],safe,out)
                    else:
                        im = base if method=='base' else refine(base,raw,flow,iso,z,True,True,method=='consensus')
                        out = im[crop]
                    assert np.isfinite(out).all()
                    if method=='selective':
                        safe = out
                    if method=='consensus':
                        assert out.min()>=0 and out.max()<=1
                        assert np.max(np.ptp(out-safe,axis=2))<1e-12
                    dif = out-truth
                    err = np.sqrt(np.mean(dif**2))
                    tail = np.percentile(np.abs(dif),99)
                    false = lost = blank = 0
                    if text:
                        ref,cov = coverage(truth),coverage(out)
                        false = np.sum((ref<.25)&(cov>=.5))
                        lost = np.sum((ref>.75)&(cov<.5))
                        if kind==4:
                            blank = np.sum(abs(cov)>.5)
                    yield [key,name,mm,iso,z,method,err,tail,false,lost,blank]
        assert not f.read(1) and not stream.read(1)

if __name__=='__main__':
    root,fixtures,key = sys.argv[1:]
    writer = csv.writer(sys.stdout,lineterminator='\n')
    writer.writerows(score(Path(root),key,Path(fixtures)))
