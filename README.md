# IndexPSPAudioEditor

[![ci](https://github.com/ArmorXzz/IndexPSPAudioEditor/actions/workflows/ci.yml/badge.svg)](https://github.com/ArmorXzz/IndexPSPAudioEditor/actions/workflows/ci.yml)
[![release](https://img.shields.io/github/v/release/ArmorXzz/IndexPSPAudioEditor)](https://github.com/ArmorXzz/IndexPSPAudioEditor/releases)

Audio inspector / editor for *Toaru Majutsu no Index PSP*: **PSPSND** (`PSP SOUND`) sound effects
and voices, plus **PSPBGM** background music (ATRAC3plus inside RIFF, with loop points).
Single `.exe`, no runtime dependencies.

![PSPSND](docs/img/gui_snd_zh.png)
![PSPBGM](docs/img/gui_bgm_zh.png)

## Features

- Parse the container by its real table (`count / chunk 2048 / shift 15`), not by hard-coded offsets
- Open a whole `PSPSND.BIN`, **or** a bare single section / any renamed file — the format is
  recognised by content, not by name or extension
- List every section / sample with per-sample sample rate, byte size, duration and its **loop
  points** (`循环起点` / `循环终点`, taken from the PS-ADPCM frame flags)
- **Preview (试听)**: decode PS-ADPCM and play it through a `waveOut` streaming backend — the
  editor loops the sample between its own loop markers when **循环播放** is checked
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
- **Player style transport bar**: flat, light UI with a large play/pause button, a stop button, the
  elapsed/total clock and one full width seek bar. Dragging the bar seeks the playing audio, and
  **loop-point mode** lets you place the A and B marks directly on the bar (click A, click B, the
  numbers appear in the loop editors and in the list)
- Runtime language switch: 简体中文 / English / 日本語, persisted in `IndexPSPAudioEditor.ini`
- Detailed run log next to the exe (`IndexPSPAudioEditor.log`), plus a `diag` command

### PSPBGM (background music)

The same window opens `PSPBGM.BIN` — recognised by content as well — and switches to a music view:

- 40 tracks, each a complete RIFF/WAVE ATRAC3plus file; per-track sample rate, duration, sample
  count, loop start and loop length are listed
- **Loop points can be edited** (`循环起点` / `循环终点`, in *music* coordinates, i.e. the same numbers
  `at3tool -loop S E` takes). The editor writes them into the RIFF `smpl` chunk through
  `loop = music + fact[1]`, so the game's `sceAtracSetLoopNum(-1)` keeps working and loops the new
  region — no EBOOT change needed
- **Preview** decodes the track with the ATRAC3+ decoder **compiled into the editor** (FFmpeg 7.1,
  `atrac3p` only, ~1.2 MB, embedded as a Win32 resource and extracted on first use) and plays the
  WAV; nothing has to be installed. The preview is trimmed to `fact[0]` samples so RIFF block
  padding never reaches the speaker. *Export AT3* writes the raw member, *Export WAV* writes a
  decoded WAV
- **Replace** an AT3/AT9 member (it is validated: RIFF/WAVE + ATRAC3plus GUID + `fact` + `data`),
  staged like PSPSND edits and written with a single rebuild of the container table
- **Replace from a WAV** as well: the editor resamples the file to the track's rate (44100 Hz),
  converts it to the 16-bit stereo pair `at3tool` wants, and encodes ATRAC3+ with **Sony's
  `at3tool -e`**, carrying the loop points over with `-loop S E`.  ATRAC3+ has no free encoder, so
  `at3tool.exe` is required for this path (the editor asks for it once and remembers it in the ini
  file).  `ffmpeg` can decode ATRAC3+ but cannot write it — see [docs/ENCODE.md](docs/ENCODE.md)
- The container is rebuilt with the original layout rules, so **an unedited file re-packs
  byte-identically** (`bgmrebuild` / `check` prove it)

### Loop points in PSPSND

The loop of a PS-ADPCM sample is not stored in the record table: it lives in the **flag byte of
each 16-byte frame** (`frame[1]`).  The retail file uses

| flag | meaning |
|---|---|
| `0x02` | inside the looping sample (from frame 0 up to the loop end) |
| `0x06` | **loop start** (exactly one per looping sample) |
| `0x03` | **loop end** (exactly one; 1–3 `0x00` padding frames follow) |
| `0x00` | outside the loop / padding |
| `0x07` | **one-shot terminator** (exactly one, on the last frame) |

`2923` samples total, `10` of them loop; the other `2913` carry a single `0x07`.  The editor shows
the loop in musical time, lets you edit it (samples, seconds or `m:ss.mmm`), writes the markers back
into the flag bytes, and keeps the loop when you replace the audio of a looping sample (the old
range is scaled into the new frame count).  Clear both fields to turn a sample back into one-shot.

### Notes (备注)

Every row — a PSPSND sample or a PSPBGM track — can carry a custom name. Notes are stored in a
sidecar file next to the data file (`PSPSND.BIN.notes.txt`, UTF-8, tab separated), so they travel
with the container and stay editable in a text editor. Notes are only written when changed.

## Requirements

- No runtime dependencies: PSPSND editing, PSPBGM preview, WAV export, loop editing and container
  rebuild all work on a clean install — the ATRAC3+ decoder is embedded in both executables.
- Optional: if you prefer your own decoder, drop `ffmpeg.exe` **or** `at3tool.exe` next to the exe
  (or into `tools\`), pass `--decoder <path>`, or pick it once in the Preview dialog — the choice is
  remembered as `decoder=<path>` in `IndexPSPAudioEditor.ini`.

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
:: MinGW-w64 (w64devkit) — produces build\indexpspaudio.exe and build\indexpspaudio-gui.exe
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
indexpspaudio check  PSPSND.BIN
indexpspaudio list   PSPSND.BIN
indexpspaudio dump   PSPSND.BIN --seg 5 --idx 1 -o out.wav
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav -o mod.BIN   :: rebuilds if length differs
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav --same -o mod.BIN   :: in place only
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --silence -o mod.BIN
indexpspaudio rebuild PSPSND.BIN -o canon.BIN       :: canonical relayout, no edits
indexpspaudio vag    PSPSND.BIN --seg 5 --idx 1 -o sample.vag
indexpspaudio diag   PSPSND.BIN                     :: diagnostics for a file that will not open

indexpspaudio info       PSPBGM.BIN                 :: container kind + track count
indexpspaudio bgmlist    PSPBGM.BIN [--json]        :: per-track rate / samples / loop points
indexpspaudio bgmcheck   PSPBGM.BIN
indexpspaudio bgmextract PSPBGM.BIN --idx 15 -o t15.at3
indexpspaudio bgmwav     PSPBGM.BIN --idx 15 -o t15.wav [--decoder ffmpeg.exe|at3tool.exe]  (optional; built-in decoder by default)
indexpspaudio bgmloop    PSPBGM.BIN --idx 15 --start 26473 --end 202871 -o mod.BIN
indexpspaudio bgmreplace PSPBGM.BIN --idx 15 --at3 new.at3 -o mod.BIN
indexpspaudio bgmrebuild PSPBGM.BIN -o canon.BIN

indexpspaudio notes      PSPSND.BIN               :: list notes for a container
indexpspaudio note-set   PSPSND.BIN 5 1 "menu click"
indexpspaudio note-get   PSPSND.BIN 5 1
indexpspaudio note-set   PSPBGM.BIN 15 "battle theme"
```

GUI: run `indexpspaudio-gui.exe`. *Replace* stages the WAV/AT3, *Apply and save* writes the rebuilt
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
| real `PSPBGM.BIN` | 22,953,984 bytes, **40 tracks**, `bgmcheck` clean |
| PSPBGM re-pack | unedited rebuild is **byte-identical** to the original |
| PSPBGM loop edit | diffs only the 2 loop fields; neighbours and size untouched |
| PSPBGM AT3 replace | identical image → byte-identical output |
| core + BGM tests | `test_core` all green, `bgm_test` **55 checks / 0 failed** |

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

### PSPBGM format notes

- Header `0x14` bytes LE: `count / chunk(2048) / scale(16) / shift(18) / mask(0x3FFFF)`;
  `member_off = (entry >> 18) * 2048`, `member_cap = (entry & 0x3FFFF) * 16`
- Each member is a complete RIFF/WAVE file: `fmt ` (52 B, `0xFFFE` extensible, GUID
  `{E923AABF-CB58-4471-A119-FFFA01E4CE62}` = ATRAC3plus, block align 744 = 2048 samples) →
  `fact` → `smpl` → `data`
- `fact` = `(total_samples, bias)`; `smpl` loop is **(start, end) inclusive** in *decoded* coordinates:
  `start = music_start + bias`, `end = music_end + bias`. Hence
  **`music = smpl − fact[1]`** — the bias is inserted by the Sony encoder and varies per encode
  (2048…4042 on this game), so it must be subtracted when reading and added when writing
- 11 / 14 / 16 have no `smpl` (play once); the rest loop. Tracks 15/29/30/35–39 are the same BGM,
  12 ≡ 13 and 25 ≡ 34
- Layout rule (exact for all 40 tracks): first slot at `align2048(0x14 + 4*(count+1))`, next slot at
  `align2048(off + align16(riff_size+8))`, file length `align2048(last off + cap)` — this is what
  makes an unedited rebuild byte-identical

## Known limitations

1. Sections 2 and 4 contain records whose `off + size` slightly passes the section end; they are filtered
2. `frame[1] == 7` appears mid-stream (unlike plain VAG), so decoding stops only right before the
   terminator frame, never on a mid-stream flag
3. ADPCM rounding differs from MFAudio by ≤ 1 LSB (MFAudio uses float + 0.5)
4. `check` counts a sample as a *record*, so the GUI row count equals the record count
5. Re-encoding is lossy: every pass over the same sample degrades it slightly, so keep the original
   `PSPSND.BIN` around and re-edit from it rather than editing an edited file
6. The built-in ATRAC3+ decoder is FFmpeg 7.1 (LGPL-2.1-or-later); it runs as a separate process
   is redistributed here (the Sony tool is not redistributable)
7. `fact[1]` (the loop bias) is produced inside the Sony encoder; the editor only reads it and
   applies `music = smpl − bias`. A replaced AT3 brings its own bias with it

An earlier Python prototype lives on the `python-legacy` branch (not used by the editor).

## Third-party

| Component | Version | Licence | How it is used |
| --- | --- | --- | --- |
| OPPO Sans 4.0 | 4.0 | OPPO Sans licence (bundled unmodified, see `fonts/`) | UI font for Chinese and English |
| Yu Gothic UI / Meiryo UI / MS Gothic | system | Microsoft | UI font for Japanese (system font, not bundled) |
| FFmpeg, as `at3dec.exe` | 7.1 | LGPL-2.1-or-later | ATRAC3+ decoder, embedded as a resource |

The FFmpeg build is deliberately minimal (`--disable-everything` plus the `atrac3p` decoder, the
`wav` demuxer, the `file` protocol and `swresample`) and runs as a **separate process**, so the
editor stays MIT-licensed while FFmpeg remains replaceable — LGPL section 6 is satisfied by stating
where the corresponding source lives and shipping the exact build recipe
(`tools/build_at3dec.sh`). The licence text ships as `licenses/FFMPEG_LGPLv2.1.txt`; FFmpeg sources
are available from <https://ffmpeg.org/download.html>. FFmpeg itself is unmodified.

## Credits

Format cross-checked against `MFAudio.exe` (UPX-unpacked; decoder at `0x402110`), `PSound.exe`, and
`at3tool.exe` (SCEI ATRAC3plus Codec Tool 2.0.0.0) for the ATRAC3plus loop/bias behaviour.
