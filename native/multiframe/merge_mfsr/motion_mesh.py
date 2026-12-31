"""Confidence fallback and local RAW alignment for the 96 by 64 fixture."""
import numpy as np
from scipy.ndimage import gaussian_filter, map_coordinates
from phase_fit import polish

def patch_offset(a,b,start):
    # Iteratively fit a local translation to smoothed green samples.
    yy,xx=np.indices(a.shape)
    yy=yy[5:-5,5:-5]
    xx=xx[5:-5,5:-5]
    gy,gx=np.gradient(b)
    d=start.copy()
    for _ in range(5):
        coords=[yy+d[1],xx+d[0]]
        valid=(coords[0]>1)&(coords[0]<a.shape[0]-2)&(coords[1]>1)&(coords[1]<a.shape[1]-2)
        if valid.sum()<100:
            return start
        def sample(im):
            return map_coordinates(im,coords,order=1,mode='nearest')[valid]
        err=a[yy,xx][valid]-sample(b)
        G=np.stack([sample(gx),sample(gy)],axis=1)
        w=1/(1+(err/.09)**2)
        normal=(G.T*w)@G
        if np.linalg.det(normal)<1e-10:
            return start
        step=np.linalg.solve(normal+np.eye(2)*np.trace(normal)*.035,(G.T*w)@err)
        d+=step/max(1,np.linalg.norm(step)/.85)
        if np.linalg.norm(step)<.01:
            break
    return d

def proposals(raw,flow,iso,allow_local=True):
    n,h,w=raw.shape
    yy,xx=np.indices((h,w))
    g=gaussian_filter(raw*(2*((yy+xx)%2)),(0,1,1))
    ref=g[0,5:-5,5:-5]
    level=iso/4e6
    noise=np.sqrt(level*max(ref.mean(),.01)+9*level**2)
    snr=ref.std()/noise
    e=np.linalg.eigvalsh(np.cov(np.array(np.gradient(ref)).reshape(2,-1)))
    ratio=e[0]/max(e[1],1e-10)
    phase=polish(raw,flow,iso)
    delta=(phase-flow)[:,32,48,:2]
    # Original registration is the fallback on weak or one-dimensional scenes.
    weight=np.clip((snr-.8)/.55,0,1)*np.clip((ratio-.1)/.15,0,1)
    global_nodes=np.broadcast_to(delta[:,None,None,:]*weight,(n,2,3,2)).copy()
    nodes=global_nodes.copy()
    if weight==0 or not allow_local:
        return global_nodes,nodes
    for i in range(1,n):
        if flow[i,0,0,2]<=0:
            continue
        for col,x in enumerate((0,28,56)):
            base=flow[i,:,x:x+40,:2]
            start=np.median(base,axis=(0,1))+global_nodes[i,0,col]
            fits=np.array([patch_offset(g[0,y:y+40,x:x+40],g[i,y:y+40,x:x+40],start)
                           for y in [0,24]])
            mid=fits.mean(axis=0)
            if np.linalg.norm(fits[0]-fits[1])>.38 or np.linalg.norm(mid-start)>2.8:
                continue
            # Demand lower residuals in both vertical halves, including
            # pixels outside the two fitting interiors.
            Y,X=np.mgrid[6:58,x+5:x+35]
            def cost(vec):
                coords=[Y+vec[...,1],X+vec[...,0]]
                v=map_coordinates(g[i],coords,order=1,mode='nearest')
                return np.minimum((v-g[0,Y,X])**2,.02).reshape(2,-1).mean(1)
            current=flow[i,Y,X,:2]+global_nodes[i,0,col]
            if np.all(cost(mid)<.88*cost(current)):
                for row,y in enumerate([16,48]):
                    old=flow[i,y-1:y+1,16+32*col-1:16+32*col+1,:2].mean((0,1))
                    nodes[i,row,col]+=weight*(mid-old-global_nodes[i,row,col])
    return global_nodes,nodes

def route(raw,flow,iso):
    """Choose before merging, using measurements on original alignment only."""
    keep=flow[:,0,0,2]>0
    keep[0]=False
    if keep.sum()<3:
        return 'stage12'
    # Detect sustained differential motion across opposing mesh edges.
    # Compare both axes to avoid requiring a specific seam orientation.
    corners=np.stack([np.median(flow[:,y:y+12,x:x+12,:2],axis=(1,2))
                      for y in (10,42) for x in (10,74)],axis=1)
    left_right=corners[:,[0,2]]-corners[:,[1,3]]
    top_bottom=corners[:,[0,1]]-corners[:,[2,3]]
    split=False
    for pairs in (left_right,top_bottom):
        coherent=np.linalg.norm(pairs[:,0]-pairs[:,1],axis=1)<.65
        large=np.linalg.norm(pairs.mean(1),axis=1)>.9
        if np.count_nonzero(coherent & large & keep)>=3:
            split=True
    y,x=np.indices(raw.shape[1:])
    guide=gaussian_filter(raw[0]*(2*((x+y)%2)),1)[5:-5,5:-5]
    level=iso/4e6
    snr=guide.std()/np.sqrt(level*max(guide.mean(),.01)+9*level**2)
    if snr<.8:
        return 'stage12'
    if split:
        return 'local'
    return 'stage13' if snr>=1.35 else 'confidence'

def correction(raw,flow,iso):
    """Return one branch and its additive offsets, before reconstruction."""
    method=route(raw,flow,iso)
    if method=='stage12':
        return method,None
    if method=='stage13':
        return method,(polish(raw,flow,iso)-flow)[:,32,48,:2]
    global_nodes,nodes=proposals(raw,flow,iso,allow_local=method=='local')
    return method,nodes if method=='local' else global_nodes

def conservative(raw,flow,iso):
    """Only override Stage 13 when differential motion persists and
    the patch fits add material corrections on multiple exposures."""
    if route(raw,flow,iso)=='local':
        global_nodes,local=proposals(raw,flow,iso)
        size=np.linalg.norm(local-global_nodes,axis=-1)
        if np.count_nonzero(size.max(axis=(1,2))>.35)>=2:
            return 'local',local
    return 'stage13',(polish(raw,flow,iso)-flow)[:,32,48,:2]
