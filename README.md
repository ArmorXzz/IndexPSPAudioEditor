# IndexPSPAudioEditor

[![ci](https://github.com/ArmorXzz/IndexPSPAudioEditor/actions/workflows/ci.yml/badge.svg)](https://github.com/ArmorXzz/IndexPSPAudioEditor/actions/workflows/ci.yml)
[![release](https://img.shields.io/github/v/release/ArmorXzz/IndexPSPAudioEditor)](https://github.com/ArmorXzz/IndexPSPAudioEditor/releases)

**English** | [简体中文](README.zh-CN.md) | [日本語](README.ja.md)

Audio inspector / editor for *Toaru Majutsu no Index PSP*: **PSPSND** (`PSP SOUND`) sound effects
and voices, plus **PSPBGM** background music (ATRAC3plus inside RIFF, with loop points).
Single `.exe`, no runtime dependencies.

![PSPSND](docs/img/gui_snd_en.png)
![PSPBGM](docs/img/gui_bgm_en.png)
![A-B loop editor](docs/img/ab_editor_en.png)
![Loading window](docs/img/loading_en.png)
![Loudness matching](docs/img/loudness_en.png)
![Snapshots](docs/img/snapshots_en.png)
![Level meter](docs/img/meter_en.png)

## Features

- Parse the container by its real table (`count / chunk 2048 / shift 15`), not by hard-coded offsets
- Open a whole `PSPSND.BIN` / `PSPBGM.BIN`, **or** a bare single section / any renamed file — the
  format is recognised by content, not by name or extension
- **Two navigation tabs** (`PSPSND` / `PSPBGM`) at the top of the window: each side keeps its own
  document, selection and staged edits, so you can work on a sound file and a music file at the same
  time and switch back and forth without reopening anything
- List every section / sample / track with its **DAT12 name**, sample rate, size, duration and
  its **loop points**
- **Preview**: PS-ADPCM is decoded and played through a `waveOut` streaming backend; ATRAC3+ is
  decoded by an ATRAC3+ decoder compiled **into the editor** (~1.2 MB, FFmpeg 7.1 `atrac3p` only,
  embedded as a Win32 resource and extracted on first use) — nothing has to be installed
- **Player transport bar**: flat light UI, large rounded play/pause button, stop button, elapsed/total
  clock and one full-width seek bar; drag the bar to seek what is playing, or use the keyboard (below)
- **The bar follows the selection while idle**: when nothing is playing, the seek bar, the
  *elapsed / total* clock and the A–B region on the bar show the selected row (PSPSND sample, PSPBGM
  track or external file), so clicking through the list updates the transport immediately; *Play*
  hands the bar over to the clip, and stopping or reaching the end returns it to the selected row
- **A-B loop editor window** (*A/B 循环点…*): every sample and BGM track gets a dedicated loop-editing
  window — full waveform, draggable A/B handles, click-to-locate, numeric fields in samples, seconds
  or `m:ss.mmm`, **preview of just the A-B region before saving anything**, *Set A / Set B at the
  playhead*, *Reset* and *Clear loop*. It works on samples that had no loop at all (PSPSND flags are
  rewritten from scratch; BGM gets a `smpl` chunk inserted), and replacing a looping sample carries
  the old range over, scaled into the new length. This replaces the old inline loop fields and the
  "loop-point mode" on the seek bar, whose A/B edits were staged but never reached the audio
- **Responsive loading window**: *Replace WAV…*, *Append WAV…*, decoding a BGM waveform and *Save and
  export…* run on a worker thread and show an animated loading card (spinner, progress bar, current
  stage and percentage) instead of freezing the window
- **Automatic loudness matching**: *Loudness condition…* (next to the A/B loop button) defines an
  optional gain applied to every imported WAV so it lands on a target level — RMS or peak metric,
  target (`-18 dBFS` default), tolerance (`±1 dB`), max boost (`+12 dB`), max cut (`-24 dB`),
  optional peak ceiling (`-1 dBFS`), and four scope switches (PSPSND replace / append, PSPBGM
  replace / append). The gain is measured on the 16-bit source before resampling / ATRAC3+ encoding;
  the last measurement is shown in the dialog, appended to the status line and written to the log.
  Since v0.17.0 manual gain is per selected imported row (each row keeps its own) and PSPBGM
  replace / append accept any decodable audio format (MP3, MP4, FLAC, OGG, …)
- **Level meter**: the transport card shows *Peak* and *RMS* bars (green / yellow / red, -60…0 dBFS)
  with dBFS readouts while playing; after playback stops the bars fall back to `—`
- **Snapshots**: *Snapshot…* saves the whole in-memory working state (open file, page/selection,
  staged PSPSND samples + rates + appended records, staged PSPBGM tracks incl. appended, notes,
  marks, applied state, switches and loudness condition) to `snapshots\<name>.json` and restores it
  later without touching the audio file on disk
- **Fine tuning with the keyboard**: focus the seek bar and use ←/→ for ±1 frame, Shift for ±10,
  Ctrl for ±100
- **Play from the list**: **Space** pauses / resumes whatever is playing, **Enter** plays the selected
  row — no need to reach for the mouse
- **Loop-aware WAV export**: when the selection has loop points, *Export WAV…* asks
  *"repeat the loop body N times"* (default 0 = export once) and remembers the answer in the ini
  file; the CLI takes `--loop N` (`dump`, `bgmwav`)
- **Export defaults & companion AT3**: *Export WAV…* suggests the row's **note** as the file name,
  falling back to its **name** (first cue alias for SE, track title for BGM; illegal characters are
  replaced with `_`). On the PSPSND page it exports the **selected SE sample** (not a BGM track);
  on the PSPBGM page *Export WAV…* asks whether to **also keep the AT3** (default: no), and nothing
  is left behind in the output folder when you decline. CJK paths work too.
- **Export result prompts and UI fixes**: every successful WAV / AT3 / BIN export or save shows a
  dialog with the written path (failures explain why). The PSPSND page no longer shows a duplicate
  *Export WAV…* button, the Other-formats page is compact (no empty State/Action columns), the name
  column is wider, and the note row runs note → save note → A/B loop editor → rate. Samples without
  loop points can be given or cleared a loop in the A-B editor, and the per-row *Revert* only acts
  on rows that actually have edits.
- **The list keeps its scroll position**: saving a note/loop, replacing, appending, applying,
  saving, reverting or marking a row no longer jumps the list back to the top — the viewport and
  the selected row stay where they were. Each of the PSPSND / PSPBGM / Other-formats pages
  remembers its own scroll position and selection across tab switches; only opening new content
  starts at the top.
- **Per-sample rate choice, live**: the *Rate* dropdown on the PSPSND page switches between
  *Same as original* (default: keep the record's rate) and *Custom* (enter 4000–96000 Hz).
  With *Custom* selected, editing the number **immediately** re-encodes the selected sample at
  the new rate and stages it — the row shows the new rate/bytes/duration (loop points scaled)
  at once and carries `*`; *Apply* and *Save and export…* commit it, and switching back to
  *Same as original* cancels the pending change. Replace/append use the same dropdown and write
  the rate into the sample record as well; appending in *Same as original* keeps the WAV's own
  rate. `--keep-rate` remains available on the CLI, and `repl --rate R` without `--wav` changes
  the rate only.
- **Audio-base descriptor fix**: the sample area of a PSPSND section starts at the offset given by
  the entry header's desc2 descriptor, which is what the game's loader uses. Rebuilding now rewrites
  desc1/desc2 and lays the audio out on a 32-byte boundary; previously the descriptors were left
  stale, so other samples in the same group were mis-addressed in-game (noise / wrong sample).
  Details: `docs/PSPSND.md` section 13.
- Flicker-free drawing (the seek bar and the button row are double buffered; the clock label is not
  erased on every tick)
- **Import any WAV** (PSPSND): the editor reads the source format (8/16/24/32-bit PCM, 32/64-bit
  float, mono or stereo), down-mixes to **16-bit mono**, resamples to **the sample's own rate**, and
  encodes **PS-ADPCM** — only the raw audio stream is replaced
- **Apply and Save are separate**: *Replace* stages an edit, *Apply* only marks it (the row number
  turns **green**), and *Save and export* rebuilds the index once and writes the BIN. A modified but
  not yet applied row number is **red**; a staged row carries `*`. Per-row **Revert** (last column,
  also in the right-click menu) restores that single entry to its original state
- **Marks**: right-click a row number to colour it — **待更改** (to change), **待探明** (to
  investigate), **有意思** (interesting) — stored in a sidecar file so they survive restarts
- The selected row keeps its blue highlight even when the list loses focus
- `check` validates every section and sample (past-end detection, content-length/audio-base invariants)
- Runtime language switch: English / 简体中文 / 日本語, persisted in `IndexPSPAudioEditor.ini`
- Detailed run log next to the exe (`IndexPSPAudioEditor.log`), plus a `diag` command

### PSPBGM (background music)

The same window opens `PSPBGM.BIN` — recognised by content too — and the `PSPBGM` tab shows:

- 40 tracks, each a complete RIFF/WAVE ATRAC3plus file; per-track rate, duration, sample count,
  loop start, loop end and loop length are listed
- **Loop points can be edited** in the **A-B loop editor window** (in *music* coordinates, i.e. the
  numbers `at3tool -loop S E` takes). The editor writes them into the RIFF `smpl` chunk through
  `loop = music + fact[1]`, so the game's `sceAtracSetLoopNum(-1)` keeps working and loops the new
  region — no EBOOT change needed. Tracks that had no `smpl` chunk (play-once) get one inserted on
  the first apply
- **Preview** decodes the track with the built-in decoder and plays the WAV, trimmed to `fact[0]`
  samples so RIFF block padding never reaches the speaker. *Export AT3* writes the raw member,
  *Export WAV* writes a decoded WAV (and asks whether to keep the AT3 alongside)
- **Replace** an AT3 member (validated: RIFF/WAVE + ATRAC3plus GUID + `fact` + `data`), staged like
  PSPSND edits and written with a single rebuild of the container table
- **Replace from a WAV** as well: the editor resamples the file to the track's rate (44100 Hz),
  converts it to the 16-bit stereo pair `at3tool` wants, and encodes ATRAC3+ with **Sony's
  `at3tool -e`**, carrying the loop points over with `-loop S E`. ATRAC3+ has no free encoder, so
  `at3tool.exe` is required on this path (asked for once, then remembered in the ini file);
  `ffmpeg` can decode ATRAC3+ but cannot write it — see [docs/ENCODE.md](docs/ENCODE.md)
- The container is rebuilt with the original layout rules, so **an unedited file re-packs
  byte-identically** (`bgmrebuild` / `check` prove it)

### Loop points in PSPSND

The loop of a PS-ADPCM sample is not stored in the record table: it lives in the **flag byte of each
16-byte frame** (`frame[1]`). The retail file uses

| flag | meaning |
|---|---|
| `0x02` | inside the looping sample (from frame 0 up to the loop end) |
| `0x06` | **loop start** (exactly one per looping sample) |
| `0x03` | **loop end** (exactly one; 1–3 `0x00` padding frames follow) |
| `0x00` | outside the loop / padding |
| `0x07` | **one-shot terminator** (exactly one, on the last frame) |

`2923` samples total, `10` of them loop; the other `2913` carry a single `0x07`. The A-B loop editor
window shows the loop in musical time, accepts samples, seconds or `m:ss.mmm` (or drag the A/B handles
on the waveform) and writes the markers back into the flag bytes; replacing the audio of a looping
sample keeps the loop (the old range is scaled into the new frame count). *Clear loop* turns a sample
back into one-shot.

### Notes and marks (sidecar files)

Both a note (custom name) and a mark (colour state) are stored next to the data file, so they travel
with the container and stay editable in a text editor:

- `PSPSND.BIN.notes.txt` — `# IndexPSPAudioEditor notes v1`, then `kind <TAB> index <TAB> sub <TAB> text`
- `PSPSND.BIN.marks.txt` — `# IndexPSPAudioEditor marks v1`, then `kind <TAB> index <TAB> sub <TAB> value`
  (1 = 待更改, 2 = 待探明, 3 = 有意思)

```
indexpspaudio other-list "E:\path\to\vaw"        # a folder or a single file
  #  name          kind      rate   ch  bits   length      size
  0  ame.vaw       VAW      22050    1    16   6.555s    289228
  1  aruki1.vaw    VAW      22050    1    16   2.794s    123406
indexpspaudio other-wav "E:\path\to\vaw\ame.vaw" -o ame.wav
```
The same files can be previewed and decoded from the command line shown above.

### Edit records in the log (v0.16.6)

- **Every edit now leaves a record in the log.**  Each change appends one line to
  `IndexPSPAudioEditor.log` (next to the executable, UTF-8), e.g.
  `修改记录 | 何时=2026-12-19 23:53:08 | 何地=PSPSND · 文件 "PSPSND.BIN" · 段 5 #1 "SE_INDEX_PNOTE_SCOREUP" | 增改=设置循环：… | 删除=原循环点：…`
  — when, where (page · file · row / track / snapshot / loudness condition / staged edits), what was
  added or changed, and what was removed.
- **Covered channels**: Replace WAV and Append WAV on both pages (PSPSND accepts WAV / MP3 / FLAC /
  MP4 / …; PSPBGM handles WAV→ATRAC3+ and raw AT3 images; the chosen loudness handling is part of
  the record), sample-rate / resampling edits (live typing is coalesced into one
  `重采样：采样率 A → B Hz` line, switching back records `取消自定义采样率`), *Apply and save…*,
  *Save and export…*, *Discard edits* and the per-row revert, snapshot save / overwrite / delete /
  restore, loudness-condition changes (only changed fields), A-B loop apply and clear (an unchanged
  A/B range records nothing), opening a file (including the staged edits it discards), notes and marks.
- Dialog OK buttons only stage; the record is written when the change is applied (cancelling records
  nothing).  Read-only actions (Export WAV…, loop export, Log, Help, language switch) write no record.
- **Verified**: new probe `--edittest <PSPSND.BIN>` (21 checks, `build\edittest.txt`), `--abtest`
  changed vs. same-frame loop, and the regression probes (`RESULT pass=1` for
  `--v17test/--loudtest/--snaptest/--playtest`; real-file `tests.exe` and `bgm_test.exe` 70 checks pass).

### Re-apply gain after import (v0.16.7)

- **Imported audio is no longer frozen at its first gain.**  Every Replace / Append on the PSPSND and
  PSPBGM pages keeps the original source WAV under `gain_src\gNNN.wav` next to the executable.  When
  you change the loudness condition in *Loudness condition…* and press OK, every affected imported item
  is re-rendered with the new condition: manual gain = source level + that gain, loudness off = back to
  the source level, loudness on again = automatic matching again.  Since v0.17.0 the manual gain is
  per imported row and the automatic condition re-renders only rows without a manual gain.
- Replace and Append both work; PSPBGM keeps the track length and loop points, PSPSND keeps its sample
  rate and loop markers without adding or removing samples, and rows that were never imported are left
  alone.  Each re-render appends a `重新应用增益` edit record carrying the previous condition.
- *Discard edits*, the per-row revert and opening another file forget the tracked imports (so a
  later gain change cannot re-stage discarded audio).  Since v0.17.1 a snapshot restore re-tracks
  the restored audio and saves each row's gain state and pre-gain source, so restored rows can be
  re-gained as well (see the v0.17.1 section).
- **Verified**: new probe `--gaintest` (22 checks, `build\gaintest.txt`); real-file `tests.exe`,
  `bgm_test.exe` (70 checks) and the `--edittest / --loudtest / --snaptest / --v17test / --playtest`
  regressions pass.

### Restored snapshots keep their manual gain (v0.17.1)

- **Snapshot restore no longer loses manual gain.**  Restoring a snapshot re-tracks the staged
  rows as gain targets again, so *Loudness condition…* enables *Manual gain (selected row only)*
  for a restored row and re-renders it on OK — previously the restored row was not an imported
  item and the manual controls stayed disabled.
- **Snapshots save the gain state and the pre-gain source.**  Each staged row in a snapshot now
  stores `gain: {on, man, man_db, item, src}` (`src` is the source WAV before gain, base64).
  After a restore the row behaves exactly like a freshly imported one: its manual gain is
  restored and is the absolute gain relative to the source (e.g. source −15.26 dBFS, manual
  −12 dB → −27.27 dBFS), its automatic state is restored (an automatic row follows later
  automatic changes, a manual row is left untouched), and the loop markers / length are kept.
  Snapshots saved before v0.17.1 (no `gain` field) fall back to the decoded restored audio as
  the source and start without a manual gain.
- **Verified**: new probe `--resttest <PSPSND.BIN> <PSPBGM.BIN>` — 25 checks all PASS
  (`build\resttest.txt`): snapshot carries gain state + source, restored manual/auto state,
  manual −12 re-applies from the source (−23.27 → −27.27 dBFS) while the other row stays −17.99,
  automatic −24 re-renders only the automatic row, loop markers kept, BGM restore keeps total
  35280 / loop 1960..35279 and changes bytes on manual −14; `--gaintest` 32, `--edittest` 21,
  `tests.exe`, `bgm_test.exe` 70 checks and `--loudtest / --snaptest / --v17test / --playtest`
  regressions pass.

### Per-row manual gain and any-format PSPBGM imports (v0.17.0)

- **Manual gain is now per imported row.**  Tick *Manual gain (selected row only)* in *Loudness
  condition…*: the dB value applies only to the imported row currently selected in the list (replace
  or append).  Pressing OK re-renders that one row and leaves every other imported row untouched.
  Each imported row keeps its own manual gain — select a different row and the dialog shows and
  edits its value.  When the selection is not an imported row the manual controls are disabled and
  the target label reads *(no imported row selected)*.
- **The automatic loudness condition stays global.**  Target / tolerance / max boost / max cut /
  peak ceiling / scopes apply to every imported row without a manual gain, and changing them
  re-renders only those rows.  A manual gain still takes effect while automatic matching is switched
  off and is still capped by *Limit peaks to a ceiling*.
- **PSPBGM accepts any decodable audio.**  *Replace audio…* / *Append audio…* no longer require
  WAV / AT3 only: MP3, MP4, FLAC, OGG, AAC, M4A, WMA… are decoded to a temporary WAV and encoded to
  ATRAC3+ (PSPSND has used the same decoder path since v0.16.1).  Replace keeps the track length and
  loop points (the loop is scaled to the new length), append adds a new track, and both are tracked
  like WAV imports so the gain can be re-adjusted later.
- **Fixed**: loading a PSPBGM container prefers the embedded decoder (`ensureEmbeddedDecoder`) over
  an external `at3tool.exe` / `ffmpeg`, which fixes non-WAV decoding on the PSPBGM page.
- **Records**: replace / append log `替换音频（MP3→WAV）：…` / `追加音频（MP4→WAV）：…`, manual gain
  lines read `手动增益 -12.00 dB（优先于自动响度）`, re-apply records carry old and new conditions.
- **Verified**: `--gaintest <PSND> <PBGM> <mp3> <mp4>` — 49 checks all PASS (per-row manual gain only
  touches the selected row, automatic changes re-render non-manual rows only, loudness off keeps
  manual gains, non-WAV replace / append and re-gain); `--edittest` 21, `tests.exe`, `bgm_test.exe`
  70 checks and the `--loudtest / --snaptest / --v17test / --playtest` regressions pass.

### Sibling PSPBGM detection removed (v0.16.5)

- **Import always uses the audio file dialog**: *Replace WAV…* / *Append WAV…* on a PSPSND sample
  no longer looks for a `PSPBGM.BIN` next to the opened file and no longer opens a track picker;
  the dialog accepts WAV / MP3 / FLAC / MP4 / AT3 / … and decodes non-WAV sources automatically.
- The PSPBGM track-picker window, its track-decode helper and the related strings were removed.

### Silent page switches and direct PSPBGM picker (v0.16.4)

- **No prompt when leaving a page**: switching between `PSPSND` / `PSPBGM` / Other always keeps the
  staged edits in memory; the list, selection and applied state come back when you return, and
  *Save and export…* is still how edits are written to a mod file.
- **Sibling `PSPBGM.BIN` picker opened directly** (v0.16.4; removed in v0.16.5): *Replace WAV…* /
  *Append WAV…* on a PSPSND file with a `PSPBGM.BIN` beside it opened the track list right away.

### No flash when dialogs close, columns follow header drags (v0.16.3)

- **Closing a modal window no longer flashes the desktop for a frame**: the loudness-condition,
  A-B loop, snapshot, branch-pick and loop-export windows now re-enable, re-activate and repaint
  the editor window before they are destroyed (no more one-frame "another app on top" flash).
- **Dragging a column divider in the list header moves the cell contents with it**:
  `paint_row()` reads the live `ListView_GetColumnWidth()` instead of cached default widths.

### Seamless A-B loop preview (v0.16.2)

- **No more hesitation at the B->A wrap**: the preview player was rewritten to be event-driven
  (`CALLBACK_EVENT` + `WaitForSingleObject`, 10 ms buffers x 8, `timeBeginPeriod(1)`) and starts at
  A instead of sample 0 (`AudioClip::start_frame`); the loop wrap itself stays sample-accurate.
  `--ablat` measures a 1.500 s loop at 1500.9 ms mean (jitter 1.2 ms, rate error 0.01 %) and a
  0.550 s loop at 550.0 ms (jitter 2.1 ms).
- **`--ablat <file> <seg> <idx> <A> <B> [ms]`** headless probe writes `ablat.txt` (`wraps`,
  `mean_wrap_gap`, `min`/`max`, `jitter`, `eff_rate`, `max_pos_gap_ms`, `RESULT pass=`).

### Manual gain, page prompts, any-format import and folder memory (v0.16.1)

- **Manual gain**: tick *Manual gain (overrides automatic matching)* in *Loudness condition…* and
  enter a gain in dB — it takes priority over the target/tolerance, is still clamped by
  `max_cut` / `max_boost` and the peak ceiling, and is reported like the automatic result
  (`manual +3.00 dB`, stored as `loud_manual` / `loud_manual_db`).
- **Page switches never lose edits**: each of the three pages parks its own staged edits, list
  position, selection and applied marks; staged edits stay in memory when you switch (since
  v0.16.4 silently, without a prompt).  Opening an *Other* folder no longer clears PSPSND/PSPBGM
  pending edits; *Discard edits* only affects the current page (PSPSND reloads the original file).
- **PSPSND import accepts WAV / MP3 / FLAC / MP4(M4A) / OGG / WMA / AIFF / AAC / AT3 / AT9**; non-WAV
  sources are decoded to a temporary WAV under the loading overlay before staging.
- **Sibling `PSPBGM.BIN` picker** (v0.16.1–v0.16.4; **removed in v0.16.5**): imports once looked
  for a `PSPBGM.BIN` next to the opened `PSPSND.BIN` and opened a track picker.  Since v0.16.5 the
  audio file dialog always opens — no sibling detection and no picker.
- **Other page playback fixed** (MP3/FLAC/MP4 decode under the loading overlay, failures reported
  and logged); **all file dialogs remember their last folder** (`dir_open`, `dir_other`,
  `dir_import`, `dir_export`, `dir_save`), and snapshots now also store/restore the *Other* folder,
  the page/row, the loudness/meter settings and these folders (`audio.other_dir`, `other.root`,
  `other.dirs`).
- Headless checks: `--v17test <PSPSND.BIN> [extra-audio]`, `--playtest <file> <bmp>` (short clips
  pass once the position advanced and levels were captured).

### Loudness matching, level meter and snapshots (v0.16.0)

- **Loudness condition** settings live in `IndexPSPAudioEditor.ini` (`loud_enabled`, `loud_use_peak`,
  `loud_target_db`, `loud_tolerance_db`, `loud_max_boost_db`, `loud_max_cut_db`, `loud_ceiling`,
  `loud_ceiling_db`, `loud_snd_replace`, `loud_snd_append`, `loud_bgm_replace`, `loud_bgm_append`).
  The condition is measured per imported file: `loudness_apply()` in `src/loudness.{hpp,cpp}` computes
  peak/RMS on interleaved 16-bit PCM, clamps the gain to `[max_cut, max_boost]`, keeps the output peak
  under the ceiling, and reports the applied gain; the status line carries a suffix such as
  `loudness +3.20 dB` (or `loudness in range`) and the log records the detailed result.
- **Snapshots** are plain JSON (see `src/json.hpp`, a small dependency-free JSON + base64 helper):
  one file per snapshot in `snapshots\` next to the exe; `--snaptest <file>` verifies save → reload →
  restore in one go. Restoring requires the original audio file (the BIN on disk is never modified).
- **Headless checks**: `--loudtest <file>` (replaces one sample with a synthetic tone and reports the
  loudness result), `--snaptest <file>`, `--playtest <file> <bmp>`, `--loudshot <file> <bmp>`,
  `--snapshot <file> <bmp>`.

## Base files (original BINs)

The unmodified retail containers are published as **release assets** so you can start from a clean
base instead of a half-edited file (re-encoding the same sample repeatedly degrades it a little):

<https://github.com/ArmorXzz/IndexPSPAudioEditor/releases/latest>

Use them only with a copy of the game you legally own; they contain no code, only audio containers
from *Toaru Majutsu no Index PSP*.

## Appending new entries

Select a row, choose the target in the **Rate** dropdown (*Same as original* keeps the
WAV's own rate for appends, *Custom* uses the number you enter), then press **Append WAV…**:

* PSPSND — a new sample is encoded as PS-ADPCM and appended to the segment of the
  selected row;
* PSPBGM — the WAV is resampled to the requested rate and encoded with `at3tool`
  (ATRAC3+), then appended as a new track.

Appended entries start as one-shot: select the new row and use **A/B 循环点…** to give it a loop.
The new entry only lives in memory until you press **Save & export…**, which
rebuilds the container index once and writes the BIN.
## Cue names (DAT12)

The game stores the human readable name of every sound in **DAT12** (slot 12 of
`DAT.BIN`, 3013 strings + a 41 entry BGM table).  The editor embeds that table,
so every row shows its real name:

```
indexpspaudio PSPSND.BIN list --seg 0
  #0  off=0       rate=22050  size=528     0.04s  SE_SYS_CMN_CURSOR
  #2  off=528     rate=16000  size=12224   1.34s  SE_SYS_CMN_OK
indexpspaudio PSPSND.BIN sndnames --q BTLSPC      # 49 matches
indexpspaudio PSPBGM.BIN sndnames --bgm           # BGM_INDEX_TITLE ...
```

- **The 3013 names are NOT in the same order as the decoded samples.** A name is
  resolved the way the engine does it: DAT12 gives the name, **DAT10** gives the
  cue record (`u16 section_id` 1-based, `u16 kind`, `u16 note`), and the target
  section's **PPTN program table** (`note_lo <= note <= note_hi` -> PPVA record
  number) picks the sample. For `kind == 1` (voices) the `note` field *is* the
  record number. When several programs match one note the engine plays **all** of
  them, so the editor and `sndnames` report every match (record numbers are
  absolute); the PPVA header's `+0x10` field is the first record number (1 in four
  retail sections, 0 elsewhere).
- Resolution over the retail file: **2984 mapped**, 0 pointing at an empty
  record, 29 unresolvable (28 out-of-range notes + 1 invalid section id).
  2779 distinct samples are named; 22 samples are shared by several cues (shown
  as `A / B / C`); 144 samples have no name at all (blank in the list, `-` in `list`).
- The 41 entry BGM table does map **1:1** onto the 40 PSPBGM tracks.
- `sndnames --q <text>` searches both tables, `--limit N` caps the output.
- Chinese translations of all names, the full cross reference and the format
  description are in [docs/DAT12.md](docs/DAT12.md) and `docs/dat12/*.csv`.

## Other formats

The **Other** tab is the third page of the main window (next to PSPSND and
PSPBGM).  `Open…` on that page browses for a folder (or you can pass one on the
command line: `indexpspaudio-gui.exe "D:\music\se"`); every audio file found
under it is listed with name, format, sample rate, channels, bit depth and
duration.

Double-click / `Play` listens to the selected file: plain WAV and YuzuSoft-style
`.vaw` (a 64 byte ASCII letterhead followed by a complete RIFF/WAVE) are copied,
everything else goes through the embedded FFmpeg build (26 demuxers: OGG, MP3,
FLAC, M4A/AAC, WMA, AIFF, AU, CAF, ADX, VAG, HCA, TTA, APE, WV, DSF, raw
PS-ADPCM, ...).  `Export WAV…` writes a plain WAV and never touches the source.

Only audio is listed. Recognition is content-first: an MP3 must form a real MPEG
frame header (plus a second sync word one frame later), and an extension denylist
(`.txt`, `.log`, `.ini`, images, executables, archives, …) is consulted only when
the magic is inconclusive — so UTF-16 text files no longer appear as MP3.

Two more wrappers are supported out of the box:

* **`.vpk`** (`SDB\cdvaw\aa.vpk` …) — a concatenation of letterheaded Ogg Vorbis
  streams: each record is 108 bytes of header (64 bytes ASCII `IF PACKTYPE==2 …`
  plus a 44-byte *fake* RIFF whose `data` size is the decoded size) followed by a
  complete Ogg stream. Every record becomes one row (`aa.vpk#1`), and playback
  slices exactly that stream. The three packs of *狂之血* hold 856 + 501 + 401 =
  **1,758 tracks**.
* **`.wgq`** — 64 bytes of letterhead (`"OGG "`) followed by an Ogg stream;
  duration is read from the last page, without decoding.

When the chosen folder contains sub-folders, they appear as a row of **branch tabs** above the
list: the first one (`← parent`) goes up a level, the rest open that sub-folder, so a bank such as
`SDB\vaw` (`se/`, `sys/`) is navigable without going back to the file dialog.  `Open…` uses the
classic folder tree dialog.

This page is read-only on purpose: there is no container to rebuild, so notes,
marks, Apply and Save are hidden.

![Other formats page](docs/img/gui_other_en.png)

## Requirements

- No runtime dependencies: PSPSND editing, PSPBGM preview, WAV export, loop editing and container
  rebuild all work on a clean install — the ATRAC3+ decoder is embedded in both executables.
- Optional: `at3tool.exe` (Sony) for *Replace from a WAV* on PSPBGM, and optionally your own
  `ffmpeg.exe` instead of the built-in decoder (`--decoder <path>`, or pick it once in the Preview
  dialog; remembered as `decoder=<path>` in `IndexPSPAudioEditor.ini`).

## Fonts

The GUI uses **OPPO Sans 4.0** for Simplified Chinese and English, and a standard Japanese system
font (**Yu Gothic UI** → *Meiryo UI* → *MS Gothic* fallback) for Japanese, so CJK glyph shapes match
each language.

`OPPO Sans 4.0` is bundled **unmodified** in `fonts/` together with its license notice, as required by
the OPPO Sans license; the editor loads it privately at runtime (`AddFontResourceExW(FR_PRIVATE)`) and
never alters, instances or subsets it. If the font file is missing the editor falls back to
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
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav --keep-rate -o mod.BIN  :: store the WAV's own rate
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --rate 32000 -o mod.BIN              :: only change the rate
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --silence -o mod.BIN
indexpspaudio rebuild PSPSND.BIN -o canon.BIN       :: canonical relayout, no edits
indexpspaudio vag    PSPSND.BIN --seg 5 --idx 1 -o sample.vag
indexpspaudio diag   PSPSND.BIN                     :: diagnostics for a file that will not open

indexpspaudio info       PSPBGM.BIN                 :: container kind + track count
indexpspaudio bgmlist    PSPBGM.BIN [--json]        :: per-track rate / samples / loop points
indexpspaudio bgmcheck   PSPBGM.BIN
indexpspaudio bgmextract PSPBGM.BIN --idx 15 -o t15.at3
indexpspaudio bgmwav     PSPBGM.BIN --idx 15 -o t15.wav [--decoder ffmpeg.exe|at3tool.exe] [--loop N]
indexpspaudio bgmloop    PSPBGM.BIN --idx 15 --start 26473 --end 202871 -o mod.BIN
indexpspaudio bgmreplace PSPBGM.BIN --idx 15 --at3 new.at3 -o mod.BIN
indexpspaudio bgmreplace PSPBGM.BIN --idx 15 --wav in.wav --loop 26473 202871 -o mod.BIN
indexpspaudio bgmencode  --wav in.wav --loop 0 132299 --at3tool at3tool.exe -o out.at3
indexpspaudio bgmrebuild PSPBGM.BIN -o canon.BIN

indexpspaudio notes      PSPSND.BIN               :: list notes for a container
indexpspaudio note-set   PSPSND.BIN 5 1 "menu click"
indexpspaudio note-get   PSPSND.BIN 5 1
```

Headless checks used by the tests: `--uiprobe <file|folder>` writes `uiprobe.txt` next to the
executable with the active tab, row count, branch tabs and the visibility of every button;
`--abtest <file> <seg> <idx> <A> <B>` opens the A-B window with the two values pre-filled and lets
its timer press *OK*, writing the staged loop to `abtest.txt` (`--abshot <bmp>` saves the window
first; `--loadshot <bmp>` saves the loading overlay; `--shot <bmp> [file]` saves the main window);
`--wavcheck <file.wav>` prints rate / channels / frames / peak.

GUI: run `indexpspaudio-gui.exe`. *Replace* stages, *Apply* marks (green), *Save and export* rebuilds
the index and writes the file once, *Revert* (per row) or *Discard edits* (all) rolls back.

## Verified numbers

| item | value |
|---|---|
| real `PSPSND.BIN` | 149,792,768 bytes |
| sections / samples / problems | **2124 / 2923 / 0** |
| `seg 5 #1` | 22,045 Hz, 38,064 bytes → **66,612 samples** |
| `dump` WAV | 133,268 bytes, byte-identical across builds |
| canonical `rebuild` | 2923/2923 samples byte-identical, idempotent |
| 2× longer sample | 1 sample changed, 2922 untouched, `check` clean |
| real-audio import | 44.1 kHz stereo → 22.045 kHz PS-ADPCM, **14.0 dB** SNR vs source |
| encode→decode round-trip SNR | 21.2 dB fixed predictor, **46.9 dB** with per-frame search |
| looping samples | 10 of 2923 (all others carry a `0x07` terminator) |
| real `PSPBGM.BIN` | 22,953,984 bytes, **40 tracks**, `bgmcheck` clean |
| PSPBGM re-pack | unedited rebuild is **byte-identical** to the original |
| PSPBGM loop edit | diffs only the 2 loop fields; neighbours and size untouched |
| core + BGM tests | `test_core` all green, `bgm_test` **70 checks / 0 failed** on the real `PSPBGM.BIN` (33 off-file) |

## Format notes

- Header `0x14` bytes LE: `count / chunk(2048) / scale(64) / shift(15) / mask(0x7FFF)`
- Section table at `0x14`, `count * u32`, `section_start = (entry >> 15) * 2048`
- Section: 32-byte prefix, `PPHD` at `+0x20` (56 B), `+0x14`→`PPTN`, `+0x18`→`PPVA`
- `PPVA`: `+0x04` size, `+0x08` = 16 (record size), `+0x10` meta `(0, last, -1, -1)`,
  `+0x20` `(last+1)` records of 16 bytes `(off, rate, size, -1)`
- **Audio base = section start + (content_len − max(off+size))**, where `content_len` is the low bits
  of the table entry × 64. Verified on all **2124** sections: the base is always 16-byte aligned.
  Every record `off/size` is a multiple of 16, so a rebuild can pad the *gap* between the record table
  and the audio (0…63 bytes) to make `content_len` a multiple of 64 while keeping
  `content_len − maxend == audio_off`. That is what makes `rebuild` byte-idempotent and keeps
  untouched samples intact.
- Audio = raw PS-ADPCM: 16 bytes = head(shift/filter) + flag + 14 bytes = 28 samples
- A terminator frame `00 07` + 14 × `0x77` follows the audio of a sample; it is never decoded (it
  would be full-scale noise) and is regenerated on write

### PSPBGM format notes

- Header `0x14` bytes LE: `count / chunk(2048) / scale(16) / shift(18) / mask(0x3FFFF)`;
  `member_off = (entry >> 18) * 2048`, `member_cap = (entry & 0x3FFFF) * 16`
- Each member is a complete RIFF/WAVE file: `fmt ` (52 B, `0xFFFE` extensible, GUID
  `{E923AABF-CB58-4471-A119-FFFA01E4CE62}` = ATRAC3plus, block align 744 = 2048 samples) →
  `fact` → `smpl` → `data`
- `fact` = `(total_samples, bias)`; `smpl` loop is **(start, end) inclusive** in *decoded*
  coordinates: `start = music_start + bias`, `end = music_end + bias`. Hence **`music = smpl −
  fact[1]`** — the bias is inserted by the Sony encoder and varies per encode (2048…4042 on this
  game), so it must be subtracted when reading and added when writing
- 11 / 14 / 16 have no `smpl` (play once); the rest loop. Tracks 15/29/30/35–39 are the same BGM,
  12 ≡ 13 and 25 ≡ 34
- Layout rule (exact for all 40 tracks): first slot at `align2048(0x14 + 4*(count+1))`, next slot at
  `align2048(off + align16(riff_size+8))`, file length `align2048(last off + cap)` — this is what
  makes an unedited rebuild byte-identical

### Sample rates (what can actually be upgraded)

The rate is stored per sample (PSPSND `PPVA` entry) and per track (PSPBGM RIFF `fmt`), so the
container itself has no restriction.  The hardware and the codecs do:

| container | stored rate is free? | measured behaviour |
|---|---|---|
| PSPSND | yes — `u32` per sample | 44,100 and 96,000 Hz both rebuild with `problems 0`; the rest of the file is untouched |
| PSPBGM | yes — RIFF `fmt` per track | `at3tool` **always** writes 44,100 Hz: a 96 kHz WAV in, 44,100 Hz / 66,150 frames out (1.5 s), so the codec resamples rather than storing 96 kHz |

In practice: upgrading a 16 kHz / 22 kHz / 26 kHz effect to **44.1 kHz** is a real quality gain and
is fully supported (`--keep-rate`); going **above 44.1 kHz** gives no benefit on a PSP, whose audio
output tops out at 44.1 kHz.  PSPBGM tracks are ATRAC3+ and therefore 44.1 kHz by definition.

Since v0.14.0 the editor changes the rate in place: select a row, switch the *Rate* dropdown to
*Custom* and type the target — the sample is re-encoded and staged at once, and the list shows
the new rate/bytes/duration before you press *Apply* / *Save and export…*.

## Known limitations

1. Sections 2 and 4 contain records whose `off + size` slightly passes the section end; they are filtered
2. `frame[1] == 7` appears mid-stream (unlike plain VAG), so decoding stops only right before the
   terminator frame, never on a mid-stream flag
3. ADPCM rounding differs from MFAudio by ≤ 1 LSB (MFAudio uses float + 0.5)
4. `check` counts a sample as a *record*, so the GUI row count equals the record count
5. Re-encoding is lossy: every pass over the same sample degrades it slightly, so keep the original
   BIN around (see *Base files*) and re-edit from it rather than editing an edited file
6. The built-in ATRAC3+ decoder is FFmpeg 7.1 (LGPL-2.1-or-later); it runs as a separate process.
   `at3tool.exe` is **not** redistributed here (the Sony tool is not redistributable)
7. `fact[1]` (the loop bias) is produced inside the Sony encoder; the editor only reads it and
   applies `music = smpl − bias`. A replaced AT3 brings its own bias with it

An earlier Python prototype lives on the `python-legacy` branch (not used by the editor).

## Third-party

| Component | Version | Licence | How it is used |
| --- | --- | --- | --- |
| OPPO Sans 4.0 | 4.0 | OPPO Sans licence (bundled unmodified, see `fonts/`) | UI font for Chinese and English |
| Yu Gothic UI / Meiryo UI / MS Gothic | system | Microsoft | UI font for Japanese (system font, not bundled) |
| FFmpeg, as `at3dec.exe` | 7.1 | LGPL-2.1-or-later | ATRAC3+ decoder, embedded as a resource |

The FFmpeg build is deliberately minimal (`--disable-everything` plus the `atrac3p` decoder, the `wav`
demuxer, the `file` protocol and `swresample`) and runs as a **separate process**, so the editor stays
MIT-licensed while FFmpeg remains replaceable — LGPL section 6 is satisfied by stating where the
corresponding source lives and shipping the exact build recipe (`tools/build_at3dec.sh`). The licence
text ships as `licenses/FFMPEG_LGPLv2.1.txt`; FFmpeg sources are available from
<https://ffmpeg.org/download.html>. FFmpeg itself is unmodified.

## Credits

Format cross-checked against `MFAudio.exe` (UPX-unpacked; decoder at `0x402110`), `PSound.exe`, and
`at3tool.exe` (SCEI ATRAC3plus Codec Tool 2.0.0.0) for the ATRAC3plus loop/bias behaviour.
