# -*- coding: utf-8 -*-
"""PS-ADPCM codec.

Two decoders are provided:

* ``decode_frames``       integer predictor, ``(h1*c1 + h2*c2) >> 6``
* ``decode_frames_float`` float predictor with ``+0.5`` rounding
  (the exact math used by MFAudio, verified by disassembly)

Both must agree within 1 LSB; tests/test_adpcm.py enforces that.
"""

from .pspsnd import Pspsnd

COEFS = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))

decode_frames = Pspsnd.decode_frames
encode_pcm = Pspsnd.encode_pcm


def decode_frames_float(raw):
    """Decode 16-byte PS-ADPCM frames with float prediction (+0.5 round)."""
    out = []
    h1 = h2 = 0
    for p in range(0, len(raw) - 15, 16):
        head = raw[p]
        shift = head & 0x0F
        filt = (head >> 4) & 0x0F
        if filt > 4:
            filt = 0
        c1, c2 = COEFS[filt]
        c1 /= 64.0
        c2 /= 64.0
        for byte in raw[p + 2:p + 16]:
            for nib in (byte & 0x0F, (byte >> 4) & 0x0F):
                s = nib << 12
                if s & 0x8000:
                    s -= 0x10000
                s >>= shift
                y = int(s + c1 * h1 + c2 * h2 + 0.5)
                y = max(-32768, min(32767, y))
                h2, h1 = h1, y
                out.append(y)
    return out
