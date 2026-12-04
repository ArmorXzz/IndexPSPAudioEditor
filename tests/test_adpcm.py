# -*- coding: utf-8 -*-
import math, os, random, struct, unittest
from indexpspsnd.adpcm import decode_frames, decode_frames_float, encode_pcm


def _rnd_frames(n, seed=7):
    rnd = random.Random(seed)
    out = bytearray()
    for _ in range(n):
        b0 = (rnd.randint(0, 4) << 4) | rnd.randint(0, 12)
        out += bytes([b0, 0x00]) + bytes(rnd.randrange(256) for _ in range(14))
    return bytes(out)


class AdpcmTest(unittest.TestCase):
    def test_two_decoders_agree_without_prediction(self):
        # filter 0 => no prediction feedback, both decoders must be identical
        raw = bytearray()
        rnd = random.Random(3)
        for _ in range(100):
            raw += bytes([rnd.randint(0, 12)]) + bytes([0x00])
            raw += bytes(rnd.randrange(256) for _ in range(14))
        a = decode_frames(bytes(raw))
        b = decode_frames_float(bytes(raw))
        # 两者只差舍入方向（int 用算术右移，float 用 +0.5），逐样本误差 <= 1 LSB
        self.assertEqual(len(a), len(b))
        self.assertLessEqual(max(abs(x - y) for x, y in zip(a, b)), 1)

    def test_prediction_stays_bounded(self):
        raw = _rnd_frames(200)
        a = decode_frames(raw)
        b = decode_frames_float(raw)
        self.assertEqual(len(a), len(b))
        self.assertLessEqual(max(abs(x) for x in a), 32768)
        self.assertLessEqual(max(abs(y) for y in b), 32768)

    def test_roundtrip_snr(self):
        n = 28 * 64
        pcm = [int(12000 * math.sin(2 * math.pi * 440 * i / 22050)) for i in range(n)]
        enc = encode_pcm(pcm)
        dec = decode_frames(enc)
        m = min(len(pcm), len(dec))
        sig = sum(pcm[i] * pcm[i] for i in range(m))
        err = sum((pcm[i] - dec[i]) ** 2 for i in range(m))
        snr = 10 * math.log10(sig / err) if err else 99.0
        self.assertGreater(snr, 8.0)

    def test_silence(self):
        raw = bytes(16 * 4)
        self.assertEqual(set(decode_frames(raw)), {0})


if __name__ == "__main__":
    unittest.main()
