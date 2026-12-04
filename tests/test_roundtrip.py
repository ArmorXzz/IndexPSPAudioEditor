# -*- coding: utf-8 -*-
import os, tempfile, unittest
from indexpspsnd import Pspsnd, validate
from tests.fixtures import build


class ReplaceTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.path = build(os.path.join(self.tmp, "t.BIN"))
        self.ps = Pspsnd(self.path)

    def test_silence_replace_is_local(self):
        sp = self.ps.sections[0].samples[0]
        before = bytes(self.ps.data)
        self.ps.replace_silence(0, sp.index)
        after = bytes(self.ps.data)
        self.assertEqual(len(before), len(after))
        self.assertEqual(before[:sp.abs_off], after[:sp.abs_off])
        self.assertEqual(before[sp.abs_off + sp.size:], after[sp.abs_off + sp.size:])
        self.assertEqual(after[sp.abs_off:sp.abs_off + sp.size], bytes(sp.size))

    def test_save_after_replace(self):
        out = os.path.join(self.tmp, "m.BIN")
        self.ps.replace_silence(0, 0)
        self.ps.save(out)
        back = Pspsnd(out)
        r = validate(back)
        self.assertTrue(r.ok, r.problems)
        self.assertEqual(len(back.data), len(self.ps.data))


if __name__ == "__main__":
    unittest.main()
