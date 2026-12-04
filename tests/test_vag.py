# -*- coding: utf-8 -*-
import struct, unittest
from indexpspsnd.vag import wrap_vagp, unwrap_vag


class VagTest(unittest.TestCase):
    def test_wrap_unwrap(self):
        frames = bytes(16 * 3)
        blob = wrap_vagp(frames, 22050, "abc")
        self.assertEqual(blob[0:4], b"VAGp")
        self.assertEqual(struct.unpack_from("<I", blob, 0x0C)[0], 48)
        self.assertEqual(struct.unpack_from("<I", blob, 0x10)[0], 22050)
        f2, rate = unwrap_vag(blob)
        self.assertEqual(f2, frames)
        self.assertEqual(rate, 22050)

    def test_normalize_flags(self):
        blob = wrap_vagp(bytes(16 * 3), 8000, "x", normalize_flags=True)
        body = blob[0x30:]
        self.assertEqual([body[1], body[17], body[33]], [0, 0, 7])


if __name__ == "__main__":
    unittest.main()
