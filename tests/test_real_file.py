# -*- coding: utf-8 -*-
"""Integration test: set PSPSND_PATH to a real PSPSND.BIN to enable."""

import os, unittest
from indexpspsnd import Pspsnd, validate

PATH = os.environ.get("PSPSND_PATH")


@unittest.skipUnless(PATH, "PSPSND_PATH not set")
class RealFileTest(unittest.TestCase):
    def test_structure(self):
        ps = Pspsnd(PATH)
        r = validate(ps)
        self.assertGreater(r.sections, 2000)
        self.assertGreater(r.samples, 1000)
        self.assertEqual(r.problems, [])

    def test_decode_first_sample(self):
        ps = Pspsnd(PATH)
        sp = ps.sections[0].samples[0]
        pcm = ps.decode_frames(ps.data[sp.abs_off:sp.abs_off + sp.size])
        self.assertGreater(len(pcm), 0)


if __name__ == "__main__":
    unittest.main()
