# IndexPSPSNDEditor

PSPSND (`PSP SOUND`) inspector / editor for *Toaru Majutsu no Index PSP*.
**100% C++17, no dependencies, single repository** — the editor ships as one `.exe`.

![GUI](docs/img/gui_cpp.png)

## Features

- Parse the container by its real table (`count / chunk 2048 / shift 15`), not by hard-coded offsets
- List every section / sample with per-sample sample rate, byte size and duration
- **Preview (试听)**: decode PS-ADPCM and play it through `waveOut`/`PlaySound` — no temp files
- Export one sample to WAV (PS-ADPCM → 16-bit PCM)
- Replace a sample in place (same length, zero padded; overflow is rejected, layout never changes)
- Save the modified container
- `VAGp` wrap/unwrap for cross-checking in MFAudio / PSound
- `check` validates every section and sample (past-end detection)

## Build

```bat
:: MinGW-w64 (w64devkit) — produces build\indexpspsnd.exe and build\indexpspsnd-gui.exe
build_mingw.bat

:: or MSVC
build_msvc.bat

:: or CMake (any generator)
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

## CLI

```
indexpspsnd check  PSPSND.BIN
indexpspsnd list   PSPSND.BIN
indexpspsnd dump   PSPSND.BIN --seg 5 --idx 1 -o out.wav
indexpspsnd repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav -o mod.BIN
indexpspsnd repl   PSPSND.BIN --seg 5 --idx 1 --silence -o mod.BIN
indexpspsnd vag    PSPSND.BIN --seg 5 --idx 1 -o sample.vag
```

GUI: run `indexpspsnd-gui.exe` (double-click a sample row to preview).

## Verified numbers

| item | value |
|---|---|
| real `PSPSND.BIN` | 149,792,768 bytes |
| sections / samples / problems | **2124 / 1301 / 0** |
| `seg 5 #1` | 22,045 Hz, 38,064 bytes → **66,612 samples** |
| `dump` WAV | 133,268 bytes, byte-identical across builds |
| encode→decode round-trip SNR | 21.2 dB |

## Format notes

- Header `0x14` bytes LE: `count / chunk(2048) / scale(64) / shift(15) / mask(0x7FFF)`
- Section table at `0x14`, `count * u32`, `section_start = (entry >> 15) * 2048`
- Section: 32-byte prefix, `PPHD` at `+0x20` (56 B), `+0x14`→`PPTN`, `+0x18`→`PPVA`
- `PPVA`: `+0x04` size, `+0x08` = 16 (record size), `+0x10` meta `(0, last, -1, -1)`,
  `+0x20` `(last+1)` records of 16 bytes `(off, rate, size, -1)`
- **Audio base = section start + 0x800** (verified on 2923 samples: ADPCM header legality
  98.8%, other candidates 27–60%)
- Audio = raw PS-ADPCM: 16 bytes = head(shift/filter) + flag + 14 bytes = 28 samples

## Known limitations

1. Same-length replacement only — no re-layout
2. Sections 2 and 4 contain records whose `off + size` slightly passes the section end; they are filtered
3. `frame[1] == 7` appears mid-stream (unlike plain VAG), so decoding never stops early
4. ADPCM rounding differs from MFAudio by ≤ 1 LSB (MFAudio uses float + 0.5)

An earlier Python prototype lives on the `python-legacy` branch (not used by the editor).

## Credits

Format cross-checked against `MFAudio.exe` (UPX-unpacked; decoder at `0x402110`) and `PSound.exe`.