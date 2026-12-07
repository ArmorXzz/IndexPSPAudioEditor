# IndexPSPSNDEditor

PSPSND (`PSP SOUND`) inspector / editor for *Toaru Majutsu no Index PSP*.
Single `.exe`, no runtime dependencies.

![GUI](docs/img/gui_zh.png)

## Features

- Parse the container by its real table (`count / chunk 2048 / shift 15`), not by hard-coded offsets
- Open a whole `PSPSND.BIN`, **or** a bare single section / any renamed file — the format is
  recognised by content, not by name or extension
- List every section / sample with per-sample sample rate, byte size and duration
- **Preview (试听)**: decode PS-ADPCM and play it through `waveOut`/`PlaySound` — no temp files.
  A staged replacement is previewed as well, so you hear the edit before writing anything.
- Export one sample to WAV (PS-ADPCM → 16-bit PCM)
- **Import any WAV**: the editor reads the source format (8/16/24/32-bit PCM, 32/64-bit float,
  mono or stereo), down-mixes to **16-bit mono**, resamples to **the sample's own rate**, and
  encodes **PS-ADPCM** — only the raw audio stream is replaced, nothing else
- **Edits are staged, the index is rebuilt once**: every replacement is kept in memory and marked
  `●` in the list. *Apply and save* rebuilds the container a single time, so edits can be made in
  any order and no later edit can invalidate an earlier one. Anything not edited stays
  byte-identical.
- Save the modified container
- `VAGp` wrap/unwrap for cross-checking in MFAudio / PSound
- `check` validates every section and sample (past-end detection, content-length/audio-base invariants)
- Runtime language switch: 简体中文 / English / 日本語, persisted in `IndexPSPSNDEditor.ini`
- Detailed run log next to the exe (`IndexPSPSNDEditor.log`), plus a `diag` command

## Fonts

The GUI uses **OPPO Sans 4.0** for Simplified Chinese and English, and a standard Japanese system
font (**Yu Gothic UI** → *Meiryo UI* → *MS Gothic* fallback) for Japanese, so CJK glyph shapes
match each language.

`OPPO Sans 4.0` is bundled **unmodified** in `fonts/` together with its license notice, as required
by the OPPO Sans license; the editor loads it privately at runtime (`AddFontResourceExW(FR_PRIVATE)`)
and never alters, instances or subsets it. If the font file is missing the editor falls back to
`Microsoft YaHei UI` (zh) / `Segoe UI` (en) and records that in the log.

This software uses OPPO Sans. Copyright © OPPO. All rights reserved.
See `fonts/OPPO Sans 4.0 License Notice.txt`.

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
indexpspsnd rebuild PSPSND.BIN -o canon.BIN       :: canonical relayout, no edits
indexpspsnd vag    PSPSND.BIN --seg 5 --idx 1 -o sample.vag
indexpspsnd diag   PSPSND.BIN                     :: diagnostics for a file that will not open
```

GUI: run `indexpspsnd-gui.exe`. *Replace* stages the WAV, *Apply and save* writes the rebuilt
container once; *Discard edits* drops everything staged.

## Verified numbers

| item | value |
|---|---|
| real `PSPSND.BIN` | 149,792,768 bytes |
| sections / samples / problems | **2124 / 2923 / 0** |
| `seg 5 #1` | 22,045 Hz, 38,064 bytes → **66,612 samples** |
| `dump` WAV | 133,268 bytes, byte-identical across builds |
| canonical `rebuild` | 2923/2923 samples byte-identical, idempotent |
| 2× longer sample | 1 sample changed, 2922 untouched, `check` clean |
| staged edits | 44.1 kHz stereo WAV → same rate as target, original duration ±2% |
| real-audio import | 44.1 kHz stereo → 22.045 kHz PS-ADPCM, **14.0 dB** SNR vs source |
| encode→decode round-trip SNR | 21.2 dB fixed predictor, **46.9 dB** with per-frame search |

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
- A terminator frame `00 07` + 14 × `0x77` follows the audio of a sample; it is never decoded
  (it would be full-scale noise) and is regenerated on write

## Known limitations

1. Sections 2 and 4 contain records whose `off + size` slightly passes the section end; they are filtered
2. `frame[1] == 7` appears mid-stream (unlike plain VAG), so decoding stops only right before the
   terminator frame, never on a mid-stream flag
3. ADPCM rounding differs from MFAudio by ≤ 1 LSB (MFAudio uses float + 0.5)
4. `check` counts a sample as a *record*, so the GUI row count equals the record count
5. Re-encoding is lossy: every pass over the same sample degrades it slightly, so keep the original
   `PSPSND.BIN` around and re-edit from it rather than editing an edited file

An earlier Python prototype lives on the `python-legacy` branch (not used by the editor).

## Credits

Format cross-checked against `MFAudio.exe` (UPX-unpacked; decoder at `0x402110`) and `PSound.exe`.
