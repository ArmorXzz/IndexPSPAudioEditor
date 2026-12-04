# Changelog

## v0.3.4
- **Fix: click/pop at the end of playback.** PS-ADPCM frames carry a VAG end marker
  (`flags == 0x07`). Measured on the retail file: 2088 of 2923 samples have exactly one such
  frame, 3-4 frames *before* the end of the record (the rest is padding); 825 have it on the
  last frame; 10 have none. We used to decode the padding too, which is what you heard. Decoding
  now stops right after the marked frame (same rule PSound uses for VAG).
- **Encoder now writes the end marker** on the last frame, so replaced samples are
  self-terminating exactly like the originals.
- **Untouched sections are copied through verbatim** during `rebuild` (only their offset in the
  container changes). Editing one sample no longer rewrites other sections' headers/padding.
- **New test: edit order does not matter** — the same two edits applied in opposite orders must
  produce a byte-identical file (index can no longer drift).

## v0.3.3
- **Fix: files with non-ASCII (Chinese/Japanese) paths could not be opened from the GUI.**
  The dialog returns a wide path, which was narrowed to UTF-8, while `std::ifstream` opens
  narrow paths with the ANSI code page — so `load()` reported `cannot open …` for a file that
  existed. All reads and writes now go through `_wfopen` (UTF-8 first, ANSI fallback), which also
  fixes exporting/replacing into a non-ASCII directory.

## v0.3.2
- **Run log**: every session appends to `IndexPSPSNDEditor.log` next to the exe (falls back to
  `%TEMP%`). The loader records file size, the first 32 bytes, the container header, and for each
  section `start/end/pphd/pptn/ppva/clen/last/audio_base/samples`, plus every rejection reason and
  the `PPHD`/`PPVA` sniff offsets. GUI failure dialogs now show the log path, and a new **日志**
  button opens it.
- **`diag` command** (CLI): `indexpspsnd <file> diag` prints the same report to stdout, so it can be
  pasted into an issue without opening the GUI.

## v0.3.1
- **Open by content, not by name/extension** (same idea as PSound): the dialog defaults to
  *所有文件 (\*.\*)*, and `load()` no longer trusts the header — if the container table cannot be
  walked it scans for `PPHD` / `PPVA` and opens the file as a **raw single section**.
  The title bar then shows 「裸单段，按内容识别」.
- Failure messages now include file size, the first 4 bytes and the parsed `count/chunk/shift`.

## v0.3.0
- **Equal-length limit removed**: replacing a sample with a different length now rebuilds the
  container index (section offsets, per-record `off/size`, next-entry index) so nothing after it
  shifts. Untouched samples stay byte-identical — verified on all **2923** samples of the retail file.
- **Audio base formula corrected**: `audio_base = section_start + (content_len - max(off+size))`
  instead of the previous `start + 0x800`. Sample count for the retail file went 1301 → **2923**.
  The rebuilt layout keeps `content_len % 64 == 0` and `audio_base % 16 == 0` by padding the gap
  between the record table and the audio (never the tail), which makes `rebuild` byte-idempotent.
- GUI: new **序** (row number) column, and a **允许变长（重建索引）** checkbox (on by default).
- CLI: `repl` rebuilds automatically when the length differs; `--same` forces in-place,
  `--relayout` forces a rebuild; new `rebuild` subcommand for a canonical relayout.
- `check` now also validates the content-length / audio-base invariants per section.

## v0.2.0
- **Repository is now 100% C++** (Python implementation moved to the `python-legacy` branch)
- New dark themed Win32 GUI: header strip, owner-drawn buttons, accent colour, per-row duration
- **Added audio preview** (试听 / 停止) via `PlaySoundW(SND_MEMORY)`
- `--shot out.bmp [file]` headless screenshot mode for docs/CI
- CI now builds and tests only the C++ target

## v0.1.0
- First public release: parser, PS-ADPCM codec, WAV export, in-place replace, VAG wrapper, CLI + GUI