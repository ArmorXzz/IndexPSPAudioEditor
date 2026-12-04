# -*- coding: utf-8 -*-
import os, tempfile, unittest
from indexpspsnd import Pspsnd
from tests.fixtures import build


class ErrorTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.good = build(os.path.join(self.tmp, "t.BIN"))

    def test_truncated(self):
        bad = os.path.join(self.tmp, "bad.BIN")
        with open(self.good, "rb") as f:
            head = f.read(64)
        with open(bad, "wb") as f:
            f.write(head)
        with self.assertRaises(Exception):
            Pspsnd(bad)

    def test_empty_file(self):
        p = os.path.join(self.tmp, "empty.BIN")
        open(p, "wb").close()
        with self.assertRaises(Exception):
            Pspsnd(p)

    def test_sample_out_of_range(self):
        ps = Pspsnd(self.good)
        with self.assertRaises((IndexError, KeyError)):
            ps.find(0, 99)


if __name__ == "__main__":
    unittest.main()
