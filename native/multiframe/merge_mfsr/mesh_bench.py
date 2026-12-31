"""Run host alignment variants on identical bursts and crops."""
import sys,subprocess,csv
from pathlib import Path
import numpy as np
from phase_audit import read
from phase_early import reconstruct
from motion_mesh import proposals
from text_chart import down
from sweep_methods import L

def benchmark(folder):
    key=folder.name
    motions=key[:-1] in ('panels','slide')
    variants=['stage12','stage13','confidence','local']
    paths=['output.bin','early.bin']
    nodes=np.array([proposals(raw,flow,iso) for _,iso,_,raw,flow,_ in read(folder)])
    assert np.isfinite(nodes).all() and not nodes[:,:,0].any()
    for j,name in enumerate(variants[2:]):
        if not nodes[:,j].any():
            paths.append(paths[0])
            continue
        if j and np.array_equal(nodes[:,0],nodes[:,1]):
            paths.append(paths[2])
            continue
        offsets=folder/(name+'.nodes')
        nodes[:,j].astype('f').tofile(offsets)
        paths.append(name+'.bin')
        with (folder/'input.raw').open('rb') as src,(folder/paths[-1]).open('wb') as dst:
            subprocess.run([folder.parent/'mesh',offsets,'grid'],stdin=src,stdout=dst,check=True)
    target=np.load(folder/'target.npy')
    for group in zip(*(read(folder,p) for p in paths),strict=True):
        i,iso,mm,raw,flow,_=group[0]
        valid=flow[:,0,0,2]>0
        assert not nodes[i,:,~valid].any()
        changed=np.linalg.norm(nodes[i,1]-nodes[i,0],axis=-1)>1e-6
        for idx,z in enumerate((1.5,2.)):
            truth=down(target,int(12/z)).clip(0,1)
            cached=[]
            for method,record in zip(variants,group,strict=True):
                assert record[:3]==group[0][:3]
                warped,base=record[4],record[5][idx]
                assert np.array_equal(warped[...,2],flow[...,2])
                for prev,other,img in cached:
                    if np.array_equal(prev,warped) and np.array_equal(other,base):
                        out=img
                        break
                else:
                    out=reconstruct(base,raw,warped,iso,z)
                    cached.append((warped,base,out))
                assert np.isfinite(out).all() and out.min()>=0 and out.max()<=1
                regions=[('all',30,66)] if key[:-1]=='jitter' else [('all',8,88)]
                if motions:
                    boundary=48 if int(key[-1])<8 else 40
                    regions.extend([('left',8,boundary-6),('seam',boundary-6,boundary+6),('right',boundary+6,88)])
                for region,x1,x2 in regions:
                    d=(out-truth)[int(4*z):int(20*z),int(x1*z):int(x2*z)]
                    grad=np.sqrt(sum(np.mean(np.diff(d@L,axis=k)**2) for k in (0,1)))
                    yield [key,mm,iso,z,region,method,np.sqrt(np.mean(d*d)),grad,
                           np.percentile(abs(d),99),changed.sum(),np.count_nonzero(valid)-1]
if __name__=='__main__':
    csv.writer(sys.stdout,lineterminator='\n').writerows(benchmark(Path(sys.argv[1])))
