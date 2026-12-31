import unittest
import numpy as np
from scipy.ndimage import gaussian_filter,shift
from motion_mesh import proposals,patch_offset

class MeshTests(unittest.TestCase):
    def test_pair(self):
        ref=gaussian_filter(np.random.default_rng(52).normal(size=(40,40)),1.4)
        other=shift(ref,(-1.2,.3),mode='reflect')
        answer=patch_offset(ref,other,np.zeros(2))
        self.assertLess(np.linalg.norm(answer-[.3,-1.2]),.09)

    def test_flat(self):
        raw=np.ones((12,64,96))*.32
        flow=np.zeros(raw.shape+(3,))
        flow[...,2]=1
        for nodes in proposals(raw,flow,6400):
            self.assertFalse(nodes.any())

    def test_opposite(self):
        ref=gaussian_filter(np.random.default_rng(42).normal(size=(64,96)),1.2)*.35+.5
        other=np.column_stack([np.roll(ref[:,:48],1,axis=0),np.roll(ref[:,48:],-1,axis=0)])
        raw=np.array([ref,other,other])
        flow=np.zeros(raw.shape+(3,))
        flow[:2,...,2]=1
        _,nodes=proposals(raw,flow,100)
        self.assertFalse(nodes[[0,2]].any())
        self.assertTrue((nodes[1,:,0,1]>.6).all())
        self.assertTrue((nodes[1,:,2,1]<-.6).all())

    def test_route(self):
        from motion_mesh import route
        ref=gaussian_filter(np.random.default_rng(5).normal(size=(64,96)),1.1)*.3+.45
        raw=np.repeat(ref[None],12,axis=0)
        flow=np.zeros(raw.shape+(3,))
        flow[...,2]=1
        self.assertEqual(route(raw,flow,100),'stage13')
        flow[1:4,:,:48,1]=1.5
        self.assertEqual(route(raw,flow,100),'local')
        flow[2:,...,2]=0
        self.assertEqual(route(raw,flow,100),'stage12')
