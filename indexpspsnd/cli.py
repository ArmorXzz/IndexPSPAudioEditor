# -*- coding: utf-8 -*-
"""Command line entry point: python -m indexpspsnd ..."""

import argparse
import json
import sys

from .pspsnd import Pspsnd
from .report import validate
from .vag import wrap_vagp


def cmd_check(ps, a):
    r = validate(ps)
    print(r.to_json() if a.json else r)
    return 0 if r.ok else 1


def cmd_list(ps, a):
    for sec in ps.sections:
        if a.seg is not None and sec.index != a.seg:
            continue
        print("section %4d  start=0x%07X  samples=%d" % (sec.index, sec.start, len(sec.samples)))
        for sp in sec.samples:
            print("    #%-2d off=%8d size=%7d rate=%5d abs=0x%07X" %
                  (sp.index, sp.off, sp.size, sp.rate, sp.abs_off))
    return 0


def cmd_dump(ps, a):
    sp = ps.find(a.seg, a.idx)
    pcm = ps.decode_frames(ps.data[sp.abs_off:sp.abs_off + sp.size])
    import io
    io.open(a.out, "wb").write(ps.wav_bytes(pcm, sp.rate))
    print("wrote %s  %d samples  %d Hz" % (a.out, len(pcm), sp.rate))
    return 0


def cmd_repl(ps, a):
    ps.replace_wav(a.seg, a.idx, a.wav, allow_resize=a.allow_resize)
    ps.save(a.out)
    back = Pspsnd(a.out)
    print("wrote %s  %d bytes  check=%s" % (a.out, len(ps.data), validate(back)))
    return 0


def cmd_vag(ps, a):
    sp = ps.find(a.seg, a.idx)
    frames = ps.data[sp.abs_off:sp.abs_off + sp.size]
    blob = wrap_vagp(frames, sp.rate, a.name, normalize_flags=a.normalize)
    import io
    io.open(a.out, "wb").write(blob)
    print("wrote %s  %d bytes  %d Hz  frames=%d" % (a.out, len(blob), sp.rate, len(frames) // 16))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(prog="indexpspsnd", description="PSPSND audio editor")
    ap.add_argument("file", help="path to PSPSND.BIN")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("check"); p.add_argument("--json", action="store_true"); p.set_defaults(fn=cmd_check)
    p = sub.add_parser("list"); p.add_argument("--seg", type=int); p.set_defaults(fn=cmd_list)
    p = sub.add_parser("dump"); p.add_argument("--seg", type=int, required=True)
    p.add_argument("--idx", type=int, required=True); p.add_argument("-o", "--out", required=True)
    p.set_defaults(fn=cmd_dump)
    p = sub.add_parser("repl"); p.add_argument("--seg", type=int, required=True)
    p.add_argument("--idx", type=int, required=True); p.add_argument("--wav", required=True)
    p.add_argument("-o", "--out", required=True); p.add_argument("--allow-resize", action="store_true")
    p.set_defaults(fn=cmd_repl)
    p = sub.add_parser("vag"); p.add_argument("--seg", type=int, required=True)
    p.add_argument("--idx", type=int, required=True); p.add_argument("-o", "--out", required=True)
    p.add_argument("--name", default="sample"); p.add_argument("--normalize", action="store_true")
    p.set_defaults(fn=cmd_vag)

    a = ap.parse_args(argv)
    ps = Pspsnd(a.file)
    return a.fn(ps, a)


if __name__ == "__main__":
    sys.exit(main())
