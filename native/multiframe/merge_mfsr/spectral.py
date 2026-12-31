"""Experimental 2x luminance residual from aligned RGGB bursts, host only."""
import os
os.environ['OPENBLAS_NUM_THREADS']='1'
import numpy as np
import sys,csv
N=24
T=2*np.pi
freq=np.fft.fftfreq(N)
fx,fy=np.meshgrid(freq,freq)
xx,yy=np.meshgrid(np.arange(-12,12),np.arange(-12,12))
window=np.cos(xx*np.pi/N)**2*np.cos(yy*np.pi/N)**2
X,Y=np.meshgrid(np.arange(38,128,12),[26,98,64])
X=X.ravel(); Y=Y.ravel()
u,v=np.meshgrid(np.arange(24)/2-6.25,np.arange(4)/2-.25)
correction=np.cos(u*np.pi/N)**2*np.cos(v*np.pi/N)**2
def residual(raw,delta,quality,iso,orig):
    # Local integer registration, with residual phase shifts retained.
    ix,iy=np.rint(delta).astype(int).transpose(2,0,1)
    x=ix+X; y=iy+Y
    valid=(x>=12)&(x<=148)&(y>=12)&(y<=116)&(quality[:,None]>0)
    p=raw[np.arange(12)[:,None,None,None],y.clip(12,116)[:,:,None,None]+yy,x.clip(12,148)[:,:,None,None]+xx]
    dx,dy=(delta-np.rint(delta)).transpose(2,0,1)
    mean=(p*window).sum((2,3))/window.sum()
    var=1.09*iso/4e6*mean.clip(.01)+11*(iso/4e6)**2
    ft=np.fft.fft2(np.fft.ifftshift((p-mean[:,:,None,None])*window,axes=(-2,-1)))
    ft*=np.exp(1j*T*(fx*dx[:,:,None,None]+fy*dy[:,:,None,None]))
    # Four possible sampling replicas per measured frequency. Fit them
    # jointly under a weak ridge penalty. No chart parameters enter here.
    power=np.mean((p-mean[:,:,None,None])**2,axis=(2,3))
    live=np.median((power-var)/var,axis=0)
    drift=np.max(np.where(valid,abs(mean-mean[:1]),0),axis=0)
    gate=np.clip((live-.35)/1.5,0,1)*np.clip((.05-drift)/.025,0,1)
    gate[~valid[0]]=0
    # Reject degenerate bursts with nearly identical fractional offsets.
    diversity=1-np.maximum(*(np.abs((valid*np.exp(1j*T*z)).sum(0))/np.maximum(valid.sum(0),1) for z in [dx,dy]))
    gate*=np.clip((diversity-.08)/.2,0,1)
    fields=np.zeros((5,24,48,48),complex)
    for sx in [-1,1]:
        for sy in [-1,1]:
            j,i=np.where((np.where(fx<0,1,-1)==sx)&(np.where(fy<0,1,-1)==sy))
            a=fx[j,i]; b=fy[j,i]
            ox=np.array([0,sx,0,sx]); oy=np.array([0,0,sy,sy])
            H=np.exp(-1j*T*(dx[:,:,None]*ox+dy[:,:,None]*oy)).transpose(1,0,2)
            obs=ft[:,:,j,i].transpose(1,0,2)
            def fit(mask):
                B=H.conj().transpose(0,2,1)*mask.T[:,None,:]
                L=np.linalg.solve(B@H+.55*np.eye(4),B)
                return L@obs,(abs(L)**2@var.T[:,:,None])*np.sum(window**2)
            base,n=fit(valid)
            halves=[fit(valid&(np.arange(12)[:,None]%2==k))[0] for k in range(2)]
            energy=abs(base)**2
            agree=(halves[0]*halves[1].conj()).real
            snr=np.maximum(0,1-2.5*n/(energy+1e-15))
            stable=np.clip(2*agree/(abs(halves[0])**2+abs(halves[1])**2+1e-15),0,1)
            strength=np.clip(abs(obs)/(np.sqrt(np.mean(abs(obs)**2,axis=1,keepdims=True))+1e-10),.4,2)**2
            lucky=(H.conj().transpose(0,2,1)@(strength*obs*valid.T[:,:,None]))/np.maximum(1,(strength*valid.T[:,:,None]).sum(axis=1,keepdims=True))
            signal=base*stable*snr
            gram=H.conj().transpose(0,2,1)@(H*valid.T[:,:,None])/np.maximum(1,valid.sum(0)[:,None,None])
            leakage=(gram-np.eye(4))@signal
            for k in range(4):
                f=a+ox[k]; g=b+oy[k]
                r=np.hypot(f,g)
                band=np.clip((r-.22)/.20,0,1)*np.clip((.82-r)/.14,0,1)
                phase=band*np.exp(-1j*T*.25*(f+g))
                for h,z in enumerate([base,lucky,base*stable,signal,signal-.70*leakage]):
                    fields[h][:,np.rint(g*24).astype(int)%48,np.rint(f*24).astype(int)%48]=z[:,k]*phase
    result=np.fft.ifft2(fields).real*4
    result=result[:,:,np.arange(4)[:,None],np.arange(-12,12)]/correction
    result[:,valid.sum(0)<6]=0
    result=np.concatenate([result[:4],result[3:]*gate[None,:,None,None]])
    # Independent flat-field trial. Learn a plane from registered tile means
    # and first moments, blend only where local variance matches sensor noise.
    def pool(z):
        return (z*valid).sum(0)/np.maximum(1,valid.sum(0))
    def slope(axis):
        return pool((p*axis*window).sum((2,3))/(window*axis**2).sum())
    ax,ay=slope(xx),slope(yy)
    plane=pool(mean+dx*ax+dy*ay)[:,None,None]+ax[:,None,None]*u+ay[:,None,None]*v
    quiet=np.clip((.22-live)/.16,0,1)*np.clip((.015-drift)/.01,0,1)*(valid.sum(0)>=6)*valid[0]
    luma=(orig@np.array([.25,.5,.25])).reshape(3,4,8,24).transpose(0,2,1,3).reshape(24,4,24)
    flat=(quiet[:,None,None]*(plane-luma)).reshape(3,8,4,24).transpose(0,2,1,3).reshape(3,4,192)
    return flat,result.reshape(6,3,8,4,24).transpose(0,1,3,2,4).reshape(6,3,4,192)
def score(file):
    with open(file,'rb') as f:
        while True:
            key=np.fromfile(f,np.float32,5).astype(int)
            if not key.size:break
            seed,mm,t,iso,scene=key
            data=np.fromfile(f,np.float32,12*(50+128*160)).reshape(12,-1)
            raw=data[:,50:].reshape(12,128,160)
            delta=data[:,2:50].reshape(12,24,2)
            rgb=np.fromfile(f,np.float32,3*4*192*6).reshape(3,4,192,6).astype(float)
            wx,wy,phase,amp=np.fromfile(f,np.float32,4).astype(float)
            orig=rgb[...,:3]; truth=rgb[...,3:]
            flat,err=residual(raw,delta,data[:,0],iso,orig)
            x=np.arange(192)*.5+31.75
            y=np.array([26,98])[:,None,None]+np.arange(4)[:,None]*.5-.25
            ph=np.exp(-1j*(T*(wx*x+wy*y)/96+phase))
            for name,d in zip(['base','fit','lucky','agree','joint','jointStrong','guard','cancel','dual','combined'],[0,.55*err[0],.55*err[1],.55*err[2],.55*err[3],err[3],.65*err[4],.65*err[5],.65*err[4]+.5*flat,.65*err[5]+.5*flat]):
                out=orig+np.asarray(d)[...,None]
                l=out@np.array([.25,.5,.25])
                z=2*(l[:2]-.5)*ph
                high=z.mean(); alias=abs((z*np.exp(1j*T*x)).mean())
                passed=int(abs(high)>=.15*amp and abs(high)>=2*alias and abs(np.angle(high))<=T/18) if scene in (0,1,4,5,6,7,8,9) else -1
                yield [*key,name,np.sqrt(np.mean((out[:2]-truth[:2])**2)),np.sqrt(np.mean((l[2]-truth[2,:,:,0])**2)),abs(high),alias,passed]
if __name__=='__main__':
    w=csv.writer(sys.stdout,lineterminator='\n')
    w.writerow('seed mm shutter iso scene method texture strip amplitude alias pass'.split())
    for path in sys.argv[1:]: w.writerows(score(path))
