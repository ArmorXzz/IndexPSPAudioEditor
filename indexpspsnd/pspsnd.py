# -*- coding: utf-8 -*-
"""PSPSND (PSP SOUND) container reader / editor for PS-ADPCM sound banks.

Structure (verified on PSP_GAME/USRDIR/PSPSND.BIN, 2125 table entries):
  header 0x14 bytes LE: count / chunk(2048) / scale(64) / shift(15) / mask(0x7FFF)
  table at 0x14, count * u32; section_start = (entry >> 15) * 2048
  section: +0x00 32-byte prefix; +0x20 "PPHD" (56 B), +0x14 -> PPTN, +0x18 -> PPVA
  PPVA: +0x00 "PPVA"; +0x04 u32 size; +0x08 = 16 (record size); +0x0C = -1
        +0x10 meta record (0, last_index, -1, -1); +0x20 (last_index+1) records of 16 bytes
        record = (off, rate, size, -1); off/size are relative to the audio base
        audio base = section_start + 0x800 (verified on 2923 samples:
        ADPCM header legality 98.8%, other candidates 27%-60%; see docs/PSPSND.md)
  audio is raw PS-ADPCM: 16 bytes = 1 head (shift/filter) + 1 flag + 14 bytes = 28 samples

Fixes over the old community script (snd-modifier 2.py):
  1) hardcoded 0x3110/0x32F0 as the first section -> now the container table
  2) splitting on a 0x20-byte separator -> now table offsets
  3) treating PPHD+0x14 as PPVA (it is PPTN) -> now +0x18
  4) record fields off@+0/rate@+4/size@+8 (was off@+0/size@+8)
  5) find(b'PPVA') fallback -> now strict header offsets
  6) stereo samples[0::2] -> mono 28 samples/frame, no channel dropping
  7) per-record rate was ignored -> now honoured (resampling on replace)
  8) appending 84 zero bytes -> now same-length in-place overwrite, overflow is an error
"""
import io
import os
import struct

COEFS = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))


# ---------------------------------------------------------------- container
class Sample(object):
    __slots__ = ("index", "off", "rate", "size", "abs_off", "seg")

    def __init__(self, seg, index, off, rate, size, abs_off):
        self.seg = seg
        self.index = index
        self.off = off
        self.rate = rate
        self.size = size
        self.abs_off = abs_off

    def __repr__(self):
        return "<Sample seg%d #%d off=%d rate=%d size=%d @0x%X>" % (
            self.seg, self.index, self.off, self.rate, self.size, self.abs_off)


class Section(object):
    __slots__ = ("index", "start", "end", "pphd", "pptn", "ppva",
                 "va_size", "last", "audio_base", "samples")

    def __init__(self):
        self.samples = []

    @property
    def audio_end(self):
        if not self.samples:
            return self.audio_base
        return max(s.abs_off + s.size for s in self.samples)


class Pspsnd(object):
    def __init__(self, path=None):
        self.path = path
        self.data = None
        self.count = 0
        self.chunk = self.scale = self.shift = self.mask = 0
        self.sections = []
        if path:
            self.load(path)

    # -- read ----------------------------------------------------------
    def load(self, path):
        self.path = path
        self.data = bytearray(io.open(path, "rb").read())
        d = self.data
        if len(d) < 0x18:
            raise ValueError("file too small to be PSPSND")
        self.count, self.chunk, self.scale, self.shift, self.mask = \
            struct.unpack_from("<5I", d, 0)
        if self.chunk != 2048 or self.shift != 15:
            raise ValueError("unexpected container header: chunk=%d shift=%d"
                             % (self.chunk, self.shift))
        if 0x14 + 4 * self.count > len(d):
            raise ValueError("container table out of bounds: count=%d, file=%d bytes"
                             % (self.count, len(d)))
        offs = [((struct.unpack_from("<I", d, 0x14 + 4 * i)[0]) >> self.shift) * self.chunk
                for i in range(self.count)]
        offs.append(len(d))
        self.sections = []
        for i in range(self.count):
            s = offs[i]
            e = offs[i + 1]
            if s + 0x38 > len(d):
                continue
            sec = Section()
            sec.index = i
            sec.start = s
            sec.end = e
            sec.pphd = s + 0x20
            if bytes(d[sec.pphd:sec.pphd + 4]) != b"PPHD":
                continue  # the trailing entry is PPEF
            sec.pptn = sec.pphd + struct.unpack_from("<I", d, sec.pphd + 0x14)[0]
            sec.ppva = sec.pphd + struct.unpack_from("<I", d, sec.pphd + 0x18)[0]
            if bytes(d[sec.ppva:sec.ppva + 4]) != b"PPVA":
                continue
            sec.va_size = struct.unpack_from("<I", d, sec.ppva + 4)[0]
            sec.last = struct.unpack_from("<I", d, sec.ppva + 0x14)[0]
            # audio base: section start + 0x800 (98.8% legal ADPCM headers over
            # 2923 samples, versus 27%-60% for the naive va+size guesses)
            sec.audio_base = sec.start + 0x800
            n = sec.last + 1
            # records must not run past the audio base
            limit = (sec.audio_base - (sec.ppva + 0x20)) // 16
            if n > limit:
                n = max(0, limit)
            for k in range(n):
                o, r, sz, _u = struct.unpack_from("<4I", d, sec.ppva + 0x20 + 16 * k)
                if o == 0xFFFFFFFF or sz in (0, 0xFFFFFFFF):
                    continue
                if o + sz > sec.end - sec.audio_base:
                    continue
                sec.samples.append(Sample(i, k, o, r, sz, sec.audio_base + o))
            self.sections.append(sec)
        if not self.sections:
            raise ValueError("no parsable section (PPHD/PPVA mismatch)")
        return self

    def save(self, path=None):
        out = path or self.path
        io.open(out, "wb").write(bytes(self.data))
        return out

    # -- query ---------------------------------------------------------
    def section(self, seg):
        return self.sections[seg]

    def find(self, seg, index):
        for s in self.sections[seg].samples:
            if s.index == index:
                return s
        raise KeyError((seg, index))

    def frames(self, sample):
        return bytes(self.data[sample.abs_off:sample.abs_off + sample.size])

    # -- ADPCM ---------------------------------------------------------
    @staticmethod
    def decode_frames(raw):
        out = []
        hist1 = hist2 = 0
        for p in range(0, len(raw) - 15, 16):
            head = raw[p]
            shift = head & 0x0F
            filt = (head >> 4) & 0x0F
            if filt > 4:
                filt = 0
            c1, c2 = COEFS[filt]
            for byte in raw[p + 2:p + 16]:
                for nib in (byte & 0x0F, (byte >> 4) & 0x0F):
                    s = (nib << 12)
                    if s & 0x8000:
                        s -= 0x10000
                    s >>= shift
                    s += (hist1 * c1 + hist2 * c2) >> 6
                    s = max(-32768, min(32767, s))
                    hist2 = hist1
                    hist1 = s
                    out.append(s)
            # flags == 7 occurs mid-stream in PSPSND (not only at the end),
            # so decoding must not stop early: always decode size/16 frames.
        return out

    @staticmethod
    def encode_pcm(pcm, filt=4, shift=8):
        """Minimal fixed filter/shift encoder (stability over bit-rate)."""
        c1, c2 = COEFS[filt]
        out = bytearray()
        hist1 = hist2 = 0
        pcm = list(pcm) + [0] * ((-len(pcm)) % 28)
        for p in range(0, len(pcm), 28):
            block = pcm[p:p + 28]
            nibbles = []
            for s in block:
                pred = (hist1 * c1 + hist2 * c2) >> 6
                diff = s - pred
                v = diff << shift
                v = max(-32768, min(32767, v))
                nib = (v >> 12) & 0x0F
                sv = (nib << 12)
                if sv & 0x8000:
                    sv -= 0x10000
                sv >>= shift
                sv += pred
                sv = max(-32768, min(32767, sv))
                hist2 = hist1
                hist1 = sv
                nibbles.append(nib)
            out.append((filt << 4) | shift)
            out.append(0)
            for k in range(0, 28, 2):
                out.append((nibbles[k] & 0x0F) | ((nibbles[k + 1] & 0x0F) << 4))
        return bytes(out)

    # -- WAV -----------------------------------------------------------
    @staticmethod
    def wav_bytes(pcm, rate):
        data = struct.pack("<%dh" % len(pcm), *pcm)
        hdr = b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + \
              struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + \
              b"data" + struct.pack("<I", len(data))
        return hdr + data

    def extract_wav(self, seg, index, path):
        s = self.find(seg, index)
        pcm = self.decode_frames(self.frames(s))
        io.open(path, "wb").write(self.wav_bytes(pcm, s.rate))
        return len(pcm)

    @staticmethod
    def read_wav(path):
        b = io.open(path, "rb").read()
        if b[:4] != b"RIFF" or b[8:12] != b"WAVE":
            raise ValueError("not a WAV file")
        pos = 12
        rate = 44100
        ch = 1
        bits = 16
        body = None
        while pos + 8 <= len(b):
            cid = b[pos:pos + 4]
            sz = struct.unpack_from("<I", b, pos + 4)[0]
            chunk = b[pos + 8:pos + 8 + sz]
            if cid == b"fmt ":
                _fmt, ch, rate, _br, _ba, bits = struct.unpack_from("<HHIIHH", chunk, 0)
            elif cid == b"data":
                body = chunk
            pos += 8 + sz + (sz & 1)
        if body is None:
            raise ValueError("WAV has no data chunk")
        if bits != 16:
            raise ValueError("only 16-bit PCM is supported")
        pcm = list(struct.unpack("<%dh" % (len(body) // 2), body[:len(body) // 2 * 2]))
        if ch >= 2:
            pcm = [pcm[i] for i in range(0, len(pcm), ch)]
        return pcm, rate

    @staticmethod
    def resample(pcm, src, dst):
        if src == dst or not pcm:
            return pcm
        n = int(len(pcm) * float(dst) / src)
        out = []
        for i in range(n):
            x = i * src / float(dst)
            i0 = int(x)
            f = x - i0
            a = pcm[min(i0, len(pcm) - 1)]
            b = pcm[min(i0 + 1, len(pcm) - 1)]
            out.append(int(a + (b - a) * f))
        return out

    def replace_wav(self, seg, index, wav_path, allow_resize=False):
        """Encode a WAV into one sample slot.

        The encoded size must not exceed the original slot (zero padded),
        so the container layout is never changed.  Re-layout is not implemented.
        """
        s = self.find(seg, index)
        pcm, rate = self.read_wav(wav_path)
        pcm = self.resample(pcm, rate, s.rate)
        raw = self.encode_pcm(pcm)
        if len(raw) > s.size:
            raise ValueError("encoded %d bytes > slot %d bytes; shorten the source "
                             "(re-layout is not implemented)" % (len(raw), s.size))
        raw = raw + b"\x00" * (s.size - len(raw))
        self.data[s.abs_off:s.abs_off + s.size] = raw
        return len(raw)

    def replace_silence(self, seg, index):
        s = self.find(seg, index)
        self.data[s.abs_off:s.abs_off + s.size] = b"\x00" * s.size
        return s.size

    # -- validation ----------------------------------------------------
    def check(self):
        report = []
        total = 0
        for sec in self.sections:
            total += len(sec.samples)
            if sec.audio_base > sec.end:
                report.append("section %d: audio base 0x%X past section end 0x%X"
                              % (sec.index, sec.audio_base, sec.end))
            for s in sec.samples:
                if s.abs_off + s.size > sec.end:
                    report.append("section %d #%d: sample past section end"
                                  % (sec.index, s.index))
        return {"sections": len(self.sections), "samples": total, "problems": report}

    def stats(self):
        by_rate = {}
        for sec in self.sections:
            for s in sec.samples:
                by_rate[s.rate] = by_rate.get(s.rate, 0) + 1
        return by_rate
