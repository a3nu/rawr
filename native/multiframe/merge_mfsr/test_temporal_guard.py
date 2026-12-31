import unittest
import numpy as np
from temporal_guard import drift


class TemporalGuardTest(unittest.TestCase):
    def setUp(self):
        self.raw = np.full((12,64,96),.25)
        self.flow = np.zeros(self.raw.shape+(3,))
        self.flow[...,2] = 1

    def test_constant(self):
        for scale in (1.5,2):
            mask = drift(self.raw,self.flow,12800,scale)
            self.assertEqual(mask.shape,(int(24*scale),int(96*scale)))
            self.assertFalse(mask[:,8:-8].any())

    def test_transient_and_return(self):
        self.raw[4:8,26:38,40:56] += .4
        mask = drift(self.raw,self.flow,100,2)
        self.assertTrue(mask[20:28,90:102].all())
        self.assertFalse(mask[:,10:50].any())

    def test_missing_group(self):
        self.flow[8:,...,2] = 0
        self.assertTrue(drift(self.raw,self.flow,100,1.5).all())


if __name__ == '__main__':
    unittest.main()
