# -*- coding: utf-8 -*-
import os, tempfile, unittest
from indexpspsnd import Pspsnd, validate
from tests.fixtures import build


class ContainerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.path = build(os.path.join(self.tmp, "t.BIN"))
        self.ps = Pspsnd(self.path)

    def test_sections(self):
        self.assertEqual(len(self.ps.sections), 2)
        self.assertEqual(self.ps.sections[0].start, 0x800)
        self.assertEqual(self.ps.sections[1].start, 0x1800)

    def test_audio_base(self):
        self.assertEqual(self.ps.sections[0].audio_base, 0x800 + 0x800)

    def test_sample_fields(self):
        sp = self.ps.sections[0].samples[0]
        self.assertEqual(sp.off, 0)
        self.assertEqual(sp.rate, 22050)
        self.assertEqual(sp.size, 32)
        self.assertEqual(sp.abs_off, 0x800 + 0x800)

    def test_validate_ok(self):
        r = validate(self.ps)
        self.assertTrue(r.ok, r.problems)
        self.assertEqual(r.sections, 2)
        self.assertEqual(r.samples, 1)

    def test_save_roundtrip(self):
        out = os.path.join(self.tmp, "o.BIN")
        self.ps.save(out)
        back = Pspsnd(out)
        self.assertTrue(validate(back).ok)
        self.assertEqual(len(back.data), len(self.ps.data))


if __name__ == "__main__":
    unittest.main()
