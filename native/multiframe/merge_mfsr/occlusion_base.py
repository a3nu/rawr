"""Apply the Stage 14 conservative policy using the native host fixture."""
import subprocess,sys
from pathlib import Path
from phase_audit import read
from motion_mesh import conservative

def replay(folder):
    gen=folder.parent/'gen'
    with (folder/'aligned.bin').open('wb') as out:
        for i,iso,mm,raw,flow,bases in read(folder):
            _,delta=conservative(raw,flow,iso)
            path=folder/'offsets.bin'
            delta.astype('f').tofile(path)
            args=[gen,path]+(['grid'] if delta.ndim==4 else [])
            with (folder/'input.raw').open('rb') as f:
                size=8+raw.nbytes
                f.seek(i*size)
                subprocess.run(args,input=f.read(size),stdout=out,check=True)
    assert sum(1 for _ in read(folder,'aligned.bin'))==8

if __name__=='__main__':
    replay(Path(sys.argv[1]))
