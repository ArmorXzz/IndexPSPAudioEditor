# IndexPSPSNDEditor

PSPSND (`PSP SOUND`) inspector / editor for *Toaru Majutsu no Index PSP*.
Single `.exe`, no runtime dependencies.

![GUI](docs/img/gui_cpp.png)

## Features

- Parse the container by its real table (`count / chunk 2048 / shift 15`), not by hard-coded offsets
- List every section / sample with per-sample sample rate, byte size and duration
- **Preview (试听)**: decode PS-ADPCM and play it through `waveOut`/`PlaySound` — no temp files
- Export one sample to WAV (PS-ADPCM → 16-bit PCM)
- Replace a sample with **any length**: shorter/longer data triggers a full index rebuild
  (section table, per-record offsets, next-entry index) so nothing after it shifts; untouched
  samples stay byte-identical. `--same` keeps the old in-place behaviour.
- Save the modified container
- `VAGp` wrap/unwrap for cross-checking in MFAudio / PSound
- `check` validates every section and sample (past-end detection, content-length/audio-base invariants)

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
indexpspsnd repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav -o mod.BIN   :: rebuilds if length differs
indexpspsnd repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav --same -o mod.BIN   :: in place only
indexpspsnd repl   PSPSND.BIN --seg 5 --idx 1 --silence -o mod.BIN
indexpspsnd rebuild PSPSND.BIN -o canon.BIN      :: canonical relayout, no edits
indexpspsnd vag    PSPSND.BIN --seg 5 --idx 1 -o sample.vag
```

GUI: run `indexpspsnd-gui.exe` (double-click a sample row to preview).

## Verified numbers

| item | value |
|---|---|
| real `PSPSND.BIN` | 149,792,768 bytes |
| sections / samples / problems | **2124 / 2923 / 0** |
| `seg 5 #1` | 22,045 Hz, 38,064 bytes → **66,612 samples** |
| `dump` WAV | 133,268 bytes, byte-identical across builds |
| canonical `rebuild` | 2923/2923 samples byte-identical, idempotent |
| 2× longer sample | 1 sample changed, 2922 untouched, `check` clean |
| encode→decode round-trip SNR | 21.2 dB |

## Format notes

- Header `0x14` bytes LE: `count / chunk(2048) / scale(64) / shift(15) / mask(0x7FFF)`
- Section table at `0x14`, `count * u32`, `section_start = (entry >> 15) * 2048`
- Section: 32-byte prefix, `PPHD` at `+0x20` (56 B), `+0x14`→`PPTN`, `+0x18`→`PPVA`
- `PPVA`: `+0x04` size, `+0x08` = 16 (record size), `+0x10` meta `(0, last, -1, -1)`,
  `+0x20` `(last+1)` records of 16 bytes `(off, rate, size, -1)`
- **Audio base = section start + (content_len − max(off+size))**, where `content_len` is the low
  bits of the table entry × 64. Verified on all **2124** sections: the base is always 16-byte
  aligned. Every record `off/size` is a multiple of 16, so a rebuild can pad the *gap* between the
  record table and the audio (0…63 bytes) to make `content_len` a multiple of 64 while keeping
  `content_len − maxend == audio_off`. That is what makes `rebuild` byte-idempotent and keeps
  untouched samples intact.
- Audio = raw PS-ADPCM: 16 bytes = head(shift/filter) + flag + 14 bytes = 28 samples

## Known limitations

1. Sections 2 and 4 contain records whose `off + size` slightly passes the section end; they are filtered
2. `frame[1] == 7` appears mid-stream (unlike plain VAG), so decoding never stops early
3. ADPCM rounding differs from MFAudio by ≤ 1 LSB (MFAudio uses float + 0.5)
4. `check` counts a sample as a *record*, so the GUI row count equals the record count

An earlier Python prototype lives on the `python-legacy` branch (not used by the editor).

## Credits

Format cross-checked against `MFAudio.exe` (UPX-unpacked; decoder at `0x402110`) and `PSound.exe`.