# IndexPSPSNDEditor

[![ci](https://github.com/ArmorXzz/IndexPSPSNDEditor/actions/workflows/ci.yml/badge.svg)](https://github.com/ArmorXzz/IndexPSPSNDEditor/actions/workflows/ci.yml)

PSPSND (`PSP SOUND` container used by *Toaru Majutsu no Index PSP*) inspector / editor.

* Read container, sections (`PPHD` / `PPPG` / `PPTN` / `PPVA`) and samples.
* Decode PS-ADPCM to WAV, encode WAV back, **same-length** replacement only (v0.1).
* Wrap any sample as `.vag` (VAGp) for cross-checking with MFAudio / PSound.
* Structural report + JSON output for CI / bug reports.

## C++ version (100% C++17, no dependencies)

A dependency-free C++17 implementation lives in [`cpp/`](cpp/): same parser, same PS-ADPCM codec,
plus a Win32 GUI and a CLI with no Python involved.

```bat
cd cpp
build_mingw.bat     :: or: cmake -S . -B build && cmake --build build
```

```text
indexpspsnd PSPSND.BIN check
indexpspsnd PSPSND.BIN dump --seg 5 --idx 1 -o seg5_1.wav
indexpspsnd-gui.exe
```

Verified against the same real file: `sections 2124 / samples 1301 / problems 0`, sample `seg 5 #1`
decodes to 66,612 samples and the exported WAV is **byte-identical** to the Python output
(133,268 bytes, SHA-256 `B3F114636898F065…`). See [`cpp/README.md`](cpp/README.md) for details.

## Install

```bash
python -m pip install -e .
# or just run in place
python -m indexpspsnd PSPSND.BIN check
```

Python 3.9+. No third-party runtime dependency (GUI uses tkinter).

## CLI

```bash
python -m indexpspsnd PSPSND.BIN check                        # structure report
python -m indexpspsnd PSPSND.BIN list                         # sections / samples
python -m indexpspsnd PSPSND.BIN dump --seg 5 --idx 1 -o out.wav
python -m indexpspsnd PSPSND.BIN repl --seg 5 --idx 1 --wav new.wav -o PSPSND_mod.BIN
python -m indexpspsnd PSPSND.BIN vag  --seg 5 --idx 1 -o out.vag
python -m indexpspsnd.gui PSPSND.BIN                          # tkinter GUI
```

Verified on the shipped file (149,792,768 B):

```
$ python -m indexpspsnd PSPSND.BIN check
Report(ok=True, sections=2124, samples=1301, problems=0)

$ python -m indexpspsnd PSPSND.BIN dump --seg 5 --idx 1 -o seg5_1.wav
wrote seg5_1.wav  66612 samples  22045 Hz

$ python -m indexpspsnd PSPSND.BIN repl --seg 5 --idx 1 --wav seg5_1.wav -o mod.BIN
wrote mod.BIN  149792768 bytes  check=Report(ok=True, sections=2124, samples=1301, problems=0)
```

`repl` writes a copy (`*_mod.BIN` by default) and re-reads it to verify. In v0.1 the new
audio must encode to **the same byte length** as the original sample; otherwise the tool
refuses instead of relocating data.

## Layout

```
offset  size  field
0x00    0x04  count       number of table entries (sections + 1 sentinel)
0x04    0x04  chunk       2048
0x08    0x04  scale       64
0x0C    0x04  shift       15
0x10    0x04  mask        0x7FFF
0x14    n*4   table       section_start = (entry >> shift) * chunk
```

Section: 0x20-byte prefix, `PPHD` (56 B) at +0x20, `PPPG`, `PPTN`, `PPVA` directory header,
then the 16-byte sample records at `section + 0x800`, and **audio starts at `section + 0x800`**.
Record: `off, rate, size, unk` (relative to the audio base). Verified on 2923 samples:
header legality 98.8% vs 27-60% for naive `va+size` guesses.

## Tests

```bash
python -m unittest discover -s tests -t .
# real file integration (optional)
PSPSND_PATH=/path/to/PSPSND.BIN python -m unittest discover -s tests -t .
```

Synthetic fixtures cover container parsing, ADPCM, VAG, round-trip and error paths.
The integration test asserts the shipped file parses to 2124 sections / 1301 samples / 0 problems.

## Known uncertainties

* PS-ADPCM integer rounding differs from MFAudio's double math by <=1 LSB per sample
  (feedback can accumulate); `decode_frames_float` mirrors MFAudio.
* A few records (sections 2 and 4) declare `off+size` slightly past the section end;
  the parser clips them.
* `frame[1] == 7` appears mid-stream in PSPSND, so it is **not** a VAG end flag there.
* Only same-length replacement is supported; re-layout is future work.

## Credits

Reverse-engineering notes: `docs/PSPSND.md`, `docs/MFAUDIO_REVERSE.md`, `docs/PSOUND_REVERSE.md`.
MFAudio / PSound are third-party tools used only as reference implementations.

MIT licensed.
