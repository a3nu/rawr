import sys
from pathlib import Path
import numpy as np
from phase_fit import polish,known

def read(folder,filename='output.bin'):
    with (folder/'input.raw').open('rb') as stream,(folder/filename).open('rb') as f:
        for i in range(8):
            iso,mm=np.fromfile(stream,'f',2).astype(int)
            raw=np.fromfile(stream,'f',12*64*96).reshape(12,64,96)
            flow=np.fromfile(f,'f',12*64*96*3).reshape(12,64,96,3)
            bases=[]
            for z in [1.5,2.]:
                h,w=int(z*24),int(z*96)
                bases.append(np.fromfile(f,'f',h*w*3).reshape(h,w,3).astype(float))
            yield i,iso,mm,raw,flow,bases
        assert not f.read(1) and not stream.read(1)

def error(flow,truth):
    valid=flow[:,0,0,2]>0
    valid[0]=False
    if not valid.any():
        return np.nan
    return np.median(np.linalg.norm(flow[valid,20:44,8:88,:2]-truth[valid,None,None,:],axis=-1))

if __name__=='__main__':
    for key in sys.argv[2:]:
        for i,iso,mm,raw,flow,_ in read(Path(sys.argv[1])/key):
            truth=known(int(key[-1]),mm)
            phase=polish(raw,flow,iso)
            print(key,mm,iso,error(flow,truth),error(phase,truth),sum(flow[1:,0,0,2]>0))
