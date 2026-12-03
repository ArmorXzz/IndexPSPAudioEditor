# -*- coding: utf-8 -*-
"""VAG container helpers.

Wrapping raw PS-ADPCM frames in a ``VAGp`` header lets external tools
(PSound, MFAudio) decode them, which makes them usable as a third-party
reference decoder for tests.
"""

import struct

VAGP_HEADER_SIZE = 0x30


def wrap_vagp(frames, rate, name="sample", *, normalize_flags=False):
    """Build a VAGp blob from raw 16-byte PS-ADPCM frames.

    normalize_flags: set byte1 of every frame to 0 except the last one (7),
    which is what a strict VAG reader expects.
    """
    body = bytearray(frames)
    if normalize_flags and body:
        n = len(body) // 16
        for k in range(n):
            body[k * 16 + 1] = 7 if k == n - 1 else 0
    hdr = bytearray(VAGP_HEADER_SIZE)
    hdr[0:4] = b"VAGp"
    struct.pack_into("<I", hdr, 0x04, 0x20)
    struct.pack_into("<I", hdr, 0x08, 0)
    struct.pack_into("<I", hdr, 0x0C, len(body))
    struct.pack_into("<I", hdr, 0x10, int(rate))
    hdr[0x14:0x14 + len(name)] = name.encode("latin1")[:16]
    return bytes(hdr) + bytes(body)


def unwrap_vag(blob):
    """Return (frames, rate) from a VAG/VAGp blob; header size is detected."""
    if blob[0:4] not in (b"VAGp", b"VAGi", b"VAGe"):
        raise ValueError("not a VAGp container")
    size = struct.unpack_from("<I", blob, 0x0C)[0]
    rate = struct.unpack_from("<I", blob, 0x10)[0]
    return blob[VAGP_HEADER_SIZE:VAGP_HEADER_SIZE + size], rate
