# Changelog

## v0.5.0
- GUI fonts: OPPO Sans 4.0 for Simplified Chinese and English (bundled unmodified in `fonts/`,
  loaded privately at runtime), Japanese system font (Yu Gothic UI / Meiryo UI / MS Gothic) for
  Japanese. Falls back to Microsoft YaHei UI / Segoe UI when the bundled font is absent.
- WAV import rewritten: accepts 8/16/24/32-bit PCM and 32/64-bit float, mono or stereo, in any
  chunk order and with `WAVE_FORMAT_EXTENSIBLE`; down-mixes to 16-bit mono by averaging channels,
  resamples to the target sample's own rate (windowed-sinc, low-pass on decimation) and encodes
  PS-ADPCM. Only the raw audio stream of that sample is replaced.
- Encoder now searches the predictor filter/shift per frame instead of using a fixed pair
  (round-trip SNR 1.4 dB -> 46.9 dB on a hard signal, 14.0 dB on a real 22 kHz sample).
- Delayed commit: replacements are staged in memory and shown with a dot marker; the container and
  its index are rebuilt exactly once by *Apply and save*, so edits can be made in any order and an
  earlier edit can never be invalidated by a later one. *Discard edits* clears them.
- Preview plays the staged audio, so a replacement can be checked before saving.
- 7th "State" column, `*` marker on staged rows, new toolbar buttons, window minimum size,
  `--fontcheck` diagnostics.
- Tests: WAV format matrix, down-mix correctness, resampling, per-frame encoder search,
  staging/commit semantics on the real container.

## v0.4.0
- GUI: runtime localisation (zh-Hans / en / ja). Language is detected from the Windows UI
  language on first run (unknown languages fall back to English), switchable from the toolbar,
  persisted in IndexPSPSNDEditor.ini next to the executable.
- All user-visible strings (buttons, columns, filters, dialogs, status lines) come from
  src/i18n.cpp; adding a language is one more table.
- Screenshots for the three languages in docs/img/gui_{zh,en,ja}.png.
## v0.3.5
- Audio: the 0x07 frame is a *marker*, not audio. On the retail file its payload is 0x77
  filler, which decodes to a full-scale burst (RMS ~28672 while the neighbouring frames
  are silent) - that was the click at the end of every preview. decode() now stops
  **before** the marker frame.
- Encoder appends the same terminator frame the retail samples use (header 00 07 +
  0x77 filler) instead of setting the flag on the last audio frame, so replaced samples
  keep the original shape and decode(encode(pcm)) returns exactly pcm.size() samples.
- Tests: round-trip size and the 2x-relayout assertions account for the terminator frame.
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