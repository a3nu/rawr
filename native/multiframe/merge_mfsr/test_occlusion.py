import unittest
import numpy as np
from occlusion import visibility,reconstruct
from text_refine import refine
from phase_early import reconstruct as baseline

class OcclusionTests(unittest.TestCase):
    def setUp(self):
        self.raw=np.full((12,64,96),.3)
        self.flow=np.zeros((12,64,96,3))
        self.flow[...,2]=1
    def test_agreement(self):
        w,g=visibility(self.raw,self.flow,800,True)
        self.assertTrue((w[:,:-1,:-1]==1).all() and (g==0).all())
    def test_transient(self):
        self.raw[2:4,20:40,32:64]=.75
        w,g=visibility(self.raw,self.flow,50,True)
        self.assertEqual(w[2,32,45],0)
        self.assertEqual(g[32,45],0)
        self.raw[4,20:40,32:64]=.75
        w,g=visibility(self.raw,self.flow,50,True)
        self.assertGreater(g[32,45],.99)
        self.assertTrue((w[0]==1).all())
        self.assertEqual(g[32,10],0)
    def test_invalid_frames(self):
        self.flow[4:,...,2]=0
        self.raw[4:]=1
        w,g=visibility(self.raw,self.flow,100,True)
        self.assertTrue((w[4:]==0).all() and (g==0).all())
    def test_unit_weights(self):
        rng=np.random.default_rng(12)
        self.raw+=rng.uniform(-.15,.15,self.raw.shape)
        base=rng.uniform(.05,.8,(36,144,3))
        args=base,self.raw,self.flow,800,1.5
        np.testing.assert_array_equal(reconstruct(*args,np.ones_like(self.raw)),baseline(*args))
        with self.assertRaises(ValueError):
            refine(*args,confidence=np.full_like(self.raw,np.nan))

if __name__=='__main__':
    unittest.main()
