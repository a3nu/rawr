import unittest
import numpy as np
from scipy.ndimage import gaussian_filter,shift
from phase_fit import polish
from text_refine import refine

class PhaseTests(unittest.TestCase):
    def setUp(self):
        scene=gaussian_filter(np.random.default_rng(132).uniform(size=(64,96)),1.3)
        self.raw=np.array([scene,shift(scene,(-.25,.31),mode='reflect')])
        self.flow=np.zeros((2,64,96,3))
        self.flow[...,2]=1

    def test_direction(self):
        updated=polish(self.raw,self.flow,100)
        self.assertLess(np.linalg.norm(updated[1,0,0,:2]-[.31,-.25]),.06)
        np.testing.assert_array_equal(updated[0],self.flow[0])
        np.testing.assert_array_equal(updated[...,2],self.flow[...,2])

    def test_flat_and_rejected(self):
        np.testing.assert_array_equal(polish(self.raw*0+.45,self.flow,100),self.flow)
        self.flow[1,...,2]=0
        np.testing.assert_array_equal(polish(self.raw,self.flow,100),self.flow)

    def test_no_evidence(self):
        base=np.full((48,192,3),.3)
        self.flow[...,2]=0
        out=refine(base,self.raw,self.flow,100,2,True,True,True,psf=.2,iterations=6,coverage=True)
        np.testing.assert_array_equal(out,base)

if __name__=='__main__':
    unittest.main()
