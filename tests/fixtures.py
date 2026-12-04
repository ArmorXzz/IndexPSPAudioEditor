# -*- coding: utf-8 -*-
"""Synthetic PSPSND builder (no game data needed)."""

import io
import struct

CHUNK = 2048


def _entry(off, size):
    return ((off // CHUNK) << 15) | ((size + 63) // 64)


def _frame(byte0=0x00, byte1=0x00):
    return bytes([byte0, byte1]) + bytes(14)


def build(path, *, frames=2, rate=22050):
    """Minimal valid PSPSND: 2 sections, section 0 holds one sample."""
    seg0, seg1, total = 0x0800, 0x1800, 0x2000
    d = bytearray(total)
    struct.pack_into("<5I", d, 0, 3, CHUNK, 64, 15, 0x7FFF)
    struct.pack_into("<3I", d, 0x14, _entry(seg0, 0x800),
                     _entry(seg1, 0x800), _entry(total, 0))

    def section(seg, ppva_rel, last, records):
        p = seg + 0x20
        d[p:p + 4] = b"PPHD"
        struct.pack_into("<I", d, p + 0x04, 0x38)
        struct.pack_into("<I", d, p + 0x14, 0x100)
        struct.pack_into("<I", d, p + 0x18, ppva_rel)
        v = seg + 0x20 + ppva_rel
        d[v:v + 4] = b"PPVA"
        struct.pack_into("<I", d, v + 0x04, 16 + 16 * len(records))
        struct.pack_into("<I", d, v + 0x08, 16)
        struct.pack_into("<I", d, v + 0x0C, 0xFFFFFFFF)
        struct.pack_into("<4I", d, v + 0x10, 0, last, 0xFFFFFFFF, 0xFFFFFFFF)
        for k, rec in enumerate(records):
            struct.pack_into("<4I", d, v + 0x20 + 16 * k, *rec)

    body = b"".join(_frame() for _ in range(frames))
    d[seg0 + 0x800: seg0 + 0x800 + len(body)] = body
    section(seg0, 0x100, 0, [(0, rate, len(body), 0)])
    section(seg1, 0x100, 0xFFFFFFFF, [])
    with io.open(path, "wb") as f:
        f.write(bytes(d))
    return path
