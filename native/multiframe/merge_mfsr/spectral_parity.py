import spectral as s
import subprocess,sys
np=s.np
for path in sys.argv[2:]:
    with open(path,'rb') as f:
        data=np.fromfile(f,np.float32).reshape(-1,5+12*(50+160*128)+3*4*192*6+4)
        f.seek(0)
        out=np.frombuffer(subprocess.check_output([sys.argv[1]],stdin=f),float).reshape(len(data),3,4,192)
    errors=[]
    for row,actual in zip(data,out):
        p=row[5:-13828].reshape(12,-1)
        orig=row[-13828:-4].reshape(3,4,192,6)[...,:3].astype(float)
        flat,err=s.residual(p[:,50:].reshape(12,128,160),p[:,2:50].reshape(12,24,2),p[:,0],int(row[3]),orig)
        errors.append(abs(actual-(.65*err[5]+.5*flat)))
    print('scene',int(data[0,4]),'pixels',np.size(errors),'maximum',np.max(errors),'mean',np.mean(errors),flush=True)
    assert np.max(errors)<1e-6
