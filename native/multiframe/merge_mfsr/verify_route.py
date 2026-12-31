"""Verify each selected offset against the branch used to score that burst."""
from pathlib import Path
import sys
import numpy as np
from phase_audit import read
from motion_mesh import correction

def verify(folder):
    global_offsets=np.fromfile(folder/'shift.bin','f').reshape(8,12,2)
    def nodes(name,default):
        p=folder/(name+'.nodes')
        return np.fromfile(p,'f').reshape(8,12,2,3,2) if p.exists() else default
    confidence=nodes('confidence',np.zeros((8,12,2,3,2)))
    local=nodes('local',confidence)
    for i,iso,mm,raw,flow,_ in read(folder):
        method,offsets=correction(raw,flow,iso)
        if method!='stage12':
            expected={'stage13':global_offsets,'local':local,'confidence':confidence}[method]
            np.testing.assert_array_equal(offsets.astype('f'),expected[i])
        else:
            assert offsets is None
        print(folder.name,mm,iso,method)
if __name__=='__main__':
    verify(Path(sys.argv[1]))
