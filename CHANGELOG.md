## v0.17.1 - 2026-12-21

### 恢复快照后仍可手动调节增益

* **修复恢复暂存音频 / 音乐后不能再手动调节增益。** 快照恢复会把恢复出来的暂存条目重新登记为增益跟踪项，
  选中恢复行后打开「响度条件…」即可勾选「手动增益（仅对选中条目）」并填写 dB，点「确定」只重新渲染这一行
  （此前恢复行不是已导入条目，手动增益控件处于禁用状态）。
* **快照保存增益状态与加增益前的源文件。** 每个暂存条目新增 `gain: {on, man, man_db, item, src}`（`src`
  为加增益前的源 WAV，base64）；恢复后该行与刚导入时一致——手动增益状态保留、按源文件绝对电平重算
  （源 −15.26 dBFS + 手动 −12 dB → −27.27 dBFS）、自动状态保留（自动行跟随之后的自动条件变化，手动行不受
  影响）、循环标记与时长保持。v0.17.1 之前的快照（无 `gain` 字段）回退为「恢复后的音频作源、无手动增益」。
* **验证**：新增 `--resttest <PSPSND.BIN> <PSPBGM.BIN>` 探针 25 项全 PASS（`build\resttest.txt`）；
  `--gaintest` 32、`--edittest` 21、`tests.exe`、`bgm_test.exe`（70 checks）与
  `--loudtest / --snaptest / --v17test / --playtest` 回归全过。

## v0.17.0 - 2026-12-20

### 手动增益按条目独立 + PSPBGM 支持任意可解码音频

* **手动增益只对单条音频生效。** 在「响度条件…」里勾选「手动增益（仅对选中条目）」并填写 dB 后，
  增益只作用于当前选中的那条已导入音频（替换 / 追加均可）；点「确定」只重新渲染这一条，其它已导入
  条目保持不变。每条导入的音频各自保存自己的手动增益——换一行选中再打开窗口即可单独调节；当前选中
  的不是已导入条目时手动增益控件禁用，并显示「（未选中已导入条目）」。
* **自动响度条件仍是全局的。** 目标值 / 允许范围 / 最大提升 / 最大衰减 / 峰值上限 / 应用范围 对所有
  未设手动增益的已导入条目生效，修改后只重算这些条目；带手动增益的条目不受影响。手动增益在自动
  响度关闭时同样生效，并仍受「限制峰值不超过上限」约束。
* **PSPBGM 接受任意可解码音频。** *替换音频…* / *追加音频…* 不再只认 WAV / AT3：MP3、MP4、FLAC、
  OGG、AAC、M4A、WMA 等先解码为临时 WAV 再编码为 ATRAC3+（PSPSND 页自 v0.16.1 起已走同一条解码
  路径）。替换保持总时长与循环点（循环按新时长缩放），追加作为新轨道加入；两者都会被跟踪来源，
  之后仍可重新调整增益。
* **修复**：加载 PSPBGM 容器时优先使用内置解码器（`ensureEmbeddedDecoder`），不再先选中外部
  `at3tool.exe` / `ffmpeg`，修复 PSPBGM 页非 WAV 音频解码失败的问题。
* **记录**：替换 / 追加写 `替换音频（MP3→WAV）：…` / `追加音频（MP4→WAV）：…`；手动增益记录为
  `手动增益 -12.00 dB（优先于自动响度）`；重算记录带新旧条件。
* **验证**：`--gaintest <PSND> <PBGM> <mp3> <mp4>` 49 项全 PASS（逐行手动增益只影响选中行、自动
  条件只重算非手动行、自动关闭保留手动增益、非 WAV 替换 / 追加及再次调增益）；`--edittest` 21、
  `tests.exe`、`bgm_test.exe`（70 checks）、`--loudtest / --snaptest / --v17test / --playtest` 全过。

## v0.16.7 - 2026-12-20

### 导入音频后可反复调整增益

* **导入的音频不再被「定型」。** 每次在 PSPSND / PSPBGM 页替换或追加音频（WAV 或任意可解码格式）时，
  原始源文件会另存一份到程序目录的 `gain_src\gNNN.wav`；之后在「响度条件…」里修改条件（自动响度匹配的
  目标值/允许范围/最大提升/最大衰减/上限、手动增益及其开关、关闭响度条件、或 PSPSND/PSPBGM × 替换/追加
  的应用范围）并点「确定」后，所有受影响的已导入条目会按新条件重新生成，音量立刻变成新条件的结果。
* **语义**：手动增益 = 源文件原始电平 + 手动增益值；关闭响度条件 = 回到源文件原始电平；再次开启 = 重新
  按自动响度匹配。替换与追加都支持；PSPBGM 重编码后保持总时长与循环点，PSPSND 保持采样率、循环标记且
  不新增/删除样本；未导入过的原版行完全不受影响。
* **边界**：放弃修改 / 还原该行 / 打开其它文件 / 恢复快照会丢弃对应条目的来源跟踪（不会再把音频偷偷暂存
  回去）；快照里恢复的待应用音频不保留源文件，因此不会参与后续重算；应用并保存后仍可继续调增益（会重新
  暂存并再次保存）。
* **记录**：每次重算写一条 `修改记录 | … | 增改=重新应用增益：<条目>；<新条件> | 删除=上一版：<旧条件>`；
  条件未变化、无来源或范围被关闭时不会产生多余记录。
* **实现**：`src/pspsnd.{hpp,cpp}` 新增 `Pspsnd::restage_appended()` 并把 `stage_wav()` 的循环缩放改为读取
  当前待应用音频的 0x06/0x03 标记（多轮重算后循环仍准）；`src/gui_win32.cpp` 新增 `GainItem` / `gain_track()` /
  `gain_apply_all()` / `gain_forget()` / `gain_forget_kind()` / `gain_where_row()` / `--gaintest` 探针；
  `src/i18n.{hpp,cpp}` 新增 3 条字符串；响度窗口「确定」后、`--loudshot` 探针后自动触发重算；PSPSND 追加改用
  真实 `Sample::index` 做跟踪/记录（追加条目的 `#号` 与跟踪目标随之为真实索引）。
* **验证**：新增 `--gaintest <PSPSND.BIN> [PSPBGM.BIN]` 探针（`build\gaintest.txt`，22 项全 PASS：自动 -18 dBFS、
  手动 -12/+6、关闭恢复源电平、再开自动、追加条目重算不新增样本、循环标记保持、放弃修改清除跟踪、PSPBGM
  重编码保持时长与循环点、日志记录）；`tests.exe` 真实 PSPSND.BIN 全过；`bgm_test.exe` 70 checks / 0 failed；
  `--edittest`（21 项）、`--loudtest / --snaptest / --v17test / --playtest` 回归全部通过。

## v0.16.6 - 2026-12-19

### 修改记录：每次修改写入日志

* **每次修改都会在日志里留下一条「修改记录」。** 日志与程序同目录（`IndexPSPAudioEditor.log`，UTF-8），
  每条形如
  `修改记录 | 何时=2026-12-19 23:53:08 | 何地=PSPSND · 文件 "PSPSND.BIN" · 段 5 #1 "SE_INDEX_PNOTE_SCOREUP" | 增改=设置循环：0:01.522–0:03.022（1198–2378 帧） → 0:01.000–0:01.501（帧 787–1181） | 删除=原循环点：0:01.522–0:03.022（1198–2378 帧）`
  ——何时（时间）、何地（页面 · 文件 · 目标行/轨/快照/响度条件/待应用修改）、增改了什么、删除了什么。
* **覆盖的修改渠道**：替换音频（PSPSND 支持 WAV/MP3/FLAC/MP4 等；PSPBGM 的 WAV→ATRAC3+ 与直接 AT3 镜像）、
  追加音频（PSPSND 新条目 / PSPBGM 新轨）、采样率/重采样（即时输入合并为一条，切回原值记录「取消自定义采样率」）、
  应用并保存、保存并导出、放弃修改 / 还原该行、快照的保存/覆盖/删除/恢复、响度条件（只记录改动字段）、
  A-B 循环点设置/清除（A/B 未变化不记录）、打开文件（含丢弃的暂存修改列表）、备注、标记。
  替换与追加音频的记录会附上本次响度处理的选择（自动/手动/关闭）。
* **对话框「确定」只暂存**：A/B 循环、响度条件、备注/标记在真正应用时才写记录，取消对话框不产生记录；
  只读操作（导出 WAV…、导出循环 WAV…、日志、帮助、语言切换）不记录；v0.16.4 起切页只是暂存，不丢弃也不记录。
* **实现**：`edit_record_write()` / `edit_record()`（`src/gui_win32.cpp`）按统一格式拼行并写日志；
  `edit_record_rate()`、`flush_rate_record()` 处理采样率即时输入的合并；`record_open()` 统一
  `打开…` 的记录（探针与 `doOpen()` 共用）；`v16_load_audio_path()` 的无对话框加载单独记录。
* **验证**：新增无界面探针 `--edittest <PSPSND.BIN>`（`build\edittest.txt`，21 项全部 PASS，覆盖记录格式、
  备注增删、采样率合并与幂等、应用、保存、放弃、快照保存/覆盖/删除、打开丢弃、`record_open` SND/BGM）；
  `--abtest` 验证改循环有记录、同帧循环无记录；回归 `--v17test/--loudtest/--snaptest/--playtest` 全部
  `RESULT pass=1`，`tests.exe` 真实 PSPSND.BIN 全过，`bgm_test.exe` 真实 PSPBGM.BIN 70 checks / 0 failed。

## v0.16.5 - 2026-12-19

### Sibling `PSPBGM.BIN` detection removed

* **Every sibling-`PSPBGM.BIN` derived operation is gone.**  Replacing or appending into a PSPSND
  sample no longer looks for a `PSPBGM.BIN` next to the opened file: the audio file dialog always
  opens (WAV / MP3 / FLAC / MP4 / AT3 / …; non-WAV sources still decode to a temporary WAV).
  Removed: `v17_sibling_pspbgm()`, the PSPBGM track-picker dialog (`PspBgmPick` /
  `pick_dlg_proc` / `pick_pspbgm_track`), `v17_decode_pspbgm_track()` and the sibling branch of
  `v17_choose_snd_source()`.
* The related strings (`S_PSPBGM_FOUND … S_PSPBGM_LOCAL`) and the leftover unused
  `S_SWITCH_ASK` string were dropped from the i18n enum and all three tables.
* Verified with the updated headless test (`build\tmp\test_picker.py`): Replace opens the system
  Open dialog directly, no picker and no question box; Cancel leaves the editor alive;
  `--v17test` still reports `RESULT pass=1`.

## v0.16.4 - 2026-12-19

### Silent page switches, picker without a question box

* **Switching pages no longer asks about unsaved edits.**  Moving between the PSPSND / PSPBGM /
  Other pages always keeps the staged edits in memory (the old "keep them in memory" choice), and
  returning to the page brings back its list, selection and applied state.  *Save and export…*
  remains the way to write them to a mod file.  The page-switch prompt and its save-first helper
  were removed.
* **The sibling `PSPBGM.BIN` picker opens directly.**  When a `PSPBGM.BIN` sits next to the opened
  `PSPSND.BIN`, *Replace WAV…* / *Append WAV…* now opens the track picker straight away instead of
  asking first.  The picker gained a *Choose a local audio file…* button that falls through to the
  regular audio file dialog (WAV / MP3 / FLAC / MP4 / AT3 / ...).
* Verified with the new headless picker test (`build\tmp\test_picker.py`): Replace opens the picker
  window (no message box), Cancel closes it, *Choose a local audio file…* opens the system Open
  dialog, closing that leaves the editor alive; `--v17test` still reports `RESULT pass=1`.

## v0.16.3 - 2026-12-19

### No flash when dialogs close, columns follow header drags

* **Closing a modal window no longer flashes the desktop for a frame.**  The loudness-condition,
  A-B loop, snapshot, branch-pick and loop-export windows were destroyed while still the active
  window, so Windows briefly re-activated the previous foreground window (another app on top of
  the editor).  The new `v16_close_dialog()` re-enables and re-activates the owner, repaints it
  synchronously (`RedrawWindow(... RDW_UPDATENOW ...)`) and only then destroys the dialog; the
  modal tails re-enable and repaint the owner before returning.  Verified with a screen-capture
  probe: no dark frame while the loudness window closes (min brightness 237.6, previously 124/256
  for one frame).
* **Drag-resizing a column in the list header now moves the cell contents with it.**  The
  owner-draw `paint_row()` laid cells out from its cached default widths (`g_colW`), so after
  dragging a header divider the text stayed at the old positions.  It now reads the current
  column width with `ListView_GetColumnWidth()`.

## v0.16.2 - 2026-12-19

### Seamless A-B preview loop

* **A-B preview no longer hesitates when it wraps from B back to A.**  The preview player in
  `audio_out.cpp` is event-driven now (`CALLBACK_EVENT` + `WaitForSingleObject` instead of
  `CALLBACK_NULL` + `Sleep(5)` polling), uses 10 ms buffers with an 8-buffer queue (previously
  46 ms buffers at 22 kHz, 4 deep), raises the system timer to 1 ms (`timeBeginPeriod(1)`), and the
  A-B preview starts at **A** instead of sample 0 (`AudioClip::start_frame`).  The loop wrap stays
  sample-accurate in the filler, so B->A is seamless.
* **Measured** with the new `--ablat` probe: a 1.500 s loop gives `mean_wrap_gap 1500.9 ms`
  (min 1500.3 / max 1501.5, jitter 1.2 ms), effective rate error 0.01 %, largest position-update
  gap 21.9 ms; a 0.550 s loop gives `550.0 ms` (min 548.9 / max 551.0, jitter 2.1 ms), rate error
  0.01 %, largest gap 13.0 ms.  No stream gap / underrun shows up.
* **`--ablat <file> <seg> <idx> <A> <B> [ms]`** headless probe: plays the A-B loop and writes
  `ablat.txt` with `period_ms`, `wraps`, `mean_wrap_gap`, `min`/`max`, `jitter`, `upd`,
  `eff_rate`, `rate_err_pct`, `max_pos_gap_ms` and `RESULT pass=`.  `pass=1` for PSPSND 5/1
  1.522-3.022 s and PSPBGM track 0 0.300-0.850 s.

## v0.16.1 - 2026-12-19

### Manual gain for imports, remembered folders, and six usability fixes

* **Manual gain** in the *Loudness condition…* window: tick *Manual gain (overrides automatic
  matching)* and enter a gain in dB.  The import is then processed with exactly that gain: it skips
  the target / tolerance logic but still obeys `max_boost` / `max_cut` and the peak ceiling, and the
  result is reported in the status line, the log and *Last import check* (`manual +3.00 dB`);
  `loud_manual` / `loud_manual_db` persist in the ini.  Unit tests cover the priority, the ceiling
  clamp and the range clamp.
* **Switching pages keeps your edits**: the `PSPSND`, `PSPBGM` and *Other* pages each keep their own
  staged edits.  When unsaved changes exist, switching away asks: *Yes* → write the mod file and
  continue, *No* → keep the edits in memory and continue, *Cancel* → stay on the page; coming back
  restores the parked list, selection and applied-row marks.  Opening an *Other* folder never drops
  PSPSND / PSPBGM staged edits any more, and opening a container replaces only that container (the
  discard prompt counts the pending edits of both container pages).
* **Discard edits** now only touches the current page; on PSPSND it reloads the original file, so
  loop markers and appended records really return to the on-disk state.
* **PSPSND import accepts any audio file** (`WAV, MP3, FLAC, MP4/M4A, OGG, WMA, AIFF, AAC, AT3/AT9`):
  non-WAV sources are decoded to a temporary 16-bit WAV with the embedded decoder / ffmpeg under the
  loading overlay and then staged like a WAV.  Verified with an `MP4/AAC 48 kHz` and a `FLAC 96 kHz`
  source.
* **Pick a track from the sibling `PSPBGM.BIN`**: when a `PSPBGM.BIN` sits next to the opened
  `PSPSND.BIN`, a PSPSND import first asks whether to use a track from it.  The picker lists every
  track with name, rate, duration and loop; the chosen track is decoded and used as the import
  source.
* **Other page playback fixed**: MP3 / FLAC / MP4 files in the *Other* list now decode and play
  (decoding runs under the loading overlay; failures are written to the log and reported in a
  message box), and the transport card shows the real duration.
* **Remembered folders everywhere**: Open / Import / Export / Save / *Other* folder dialogs reopen
  in the folder used last time (`dir_open`, `dir_other`, `dir_import`, `dir_export`, `dir_save` in
  the ini).  Snapshots additionally store the *Other* folder, the page / row, the loudness and
  meter settings and those folders (`audio.other_dir`, `other.root`, `other.dirs`), and restoring a
  snapshot restores them, including reopening the *Other* folder.
* Headless checks: `--v17test <PSPSND.BIN> [extra-audio]` covers cross-tab persistence, the *Other*
  round trip, the snapshot folder fields and the non-WAV import chain; `--playtest <file> <bmp>`
  reports pass on short clips too (position advanced + levels captured).

## v0.16.0 - 2026-12-19

### Automatic loudness matching for imported audio

* **New *Loudness condition…* window** (button in the note row, next to *A/B loop points…*): an optional
  automatic gain applied to every imported WAV so the result lands on a target level instead of
  sliding in quiet or clipping:
  * metric **RMS (effective, default)** or **peak**; target (`-18 dBFS` default), allowed tolerance
    (`±1 dB`), max boost (`+12 dB`), max cut (`-24 dB`), optional peak ceiling (`-1 dBFS`)
  * the gain is measured on the 16-bit source PCM **before** resampling (PSPSND) or ATRAC3+ encoding
    (PSPBGM), then applied in place: on the test tone `+7.02 dB` takes RMS from `-25.02` to `-18.00`
    dBFS; when the peak ceiling would be crossed the gain is limited and the result says so
  * scopes: PSPSND replace / append and PSPBGM replace / append, each switchable; the whole feature has
    a master switch. Settings persist in `IndexPSPAudioEditor.ini` (`loud_*` keys)
  * the last measurement is shown in the dialog (*Last import check*), appended to the status line
    (`响度 +3.20 dB` / `响度已在允许范围`) and written to the run log
  * unit tests cover target, in-tolerance no-op, boost/cut clamps, peak ceiling, disabled and stereo
* **Level meter in the transport card**: while playing, the card shows current **peak** and **RMS**
  levels as bars (green under -18 dBFS, yellow under -6, red above) with dBFS readouts, updated from a
  real-time ~40 ms window at the playback position; idle shows `—` and the bars decay after stop.

### Snapshots: save and restore the current edits

* **New *Snapshot…* window** (button in the note row): saves the whole in-memory working state as a
  JSON file under `<exe dir>\snapshots\` and restores it later:
  * the open audio file (path, page, selected row), all staged PSPSND samples (audio data, custom
    rate, live-rate-only rows, appended records), staged PSPBGM tracks (including appended ones, so
    `smpl` loop edits survive), notes, colour marks, the applied-row state, the loop-play / rate-mode
    switches and the loudness condition
  * *Save current edits* writes `snapshots\<name>.json` (base64 payloads; 14.6 KB for one replaced
    sample); *Restore* reloads the original container and re-applies everything without touching the
    audio file on disk (the original BIN is still required)
  * the list shows each snapshot's time, page and modification count, and automatic test snapshots
    (`_autoshot`); a snapshot can be deleted and the folder opened; nothing is restored or deleted
    without a confirmation
  * a modified sample list survives a restart: for PSPSND appends the snapshot keeps the record
    metadata (`rate`, `has_loop`, loop frames) and the new `Pspsnd::restore_sample_meta()` re-creates
    the record on restore
  * headless checks: `--snaptest <file>` saves, reloads, restores and compares pending edits, loop,
    rate, bytes, notes, marks and the loudness condition; `--snapshot <file> <bmp>` takes the dialog
    screenshot

### Docs & tooling

* `src/loudness.{hpp,cpp}` (loudness measurement + gain) and `src/json.hpp` (a dependency-free JSON +
  base64 helper) added to the core library; `tests/test_core.cpp` gained 21 checks for both (JSON
  round trip, base64 with embedded NUL, loudness target / in-range / clamps / ceiling / disabled /
  stereo)
* New probes: `--loudtest <file>`, `--snaptest <file>`, `--playtest <file> <bmp>`,
  `--loudshot <file> <bmp>`, `--snapshot <file> <bmp>`; `--abtest` unchanged
* Screenshots refreshed for all three pages and languages (`docs/img/gui_*.png`) plus
  `loudness_*.png`, `snapshots_*.png` and `meter_*.png`

## v0.15.1 - 2026-12-17

### Transport bar follows the selected row while idle

* **Fixed:** while nothing was playing, the seek bar and the `elapsed / total` clock did not change
  when another list row was selected — they kept the length of the last played clip (or zero right
  after opening a file), so the bar looked dead and the clock read `0:00.000 / 0:00.000` until
  playback started.  The idle transport now follows the selection:
  * PSPSND samples: effective length/rate/loop (`snd_eff_bytes`, `snd_eff_rate`, `snd_eff_loop`), so
    staged replacements and rate edits show their new numbers and loop markers even before saving.
  * PSPBGM tracks: `total_samples`, `rate` and the `smpl` loop (A–B region plus `A`/`B` markers on
    the bar) as soon as the "follow loop points" box is ticked.
  * External files (*Other* page): the scanned length and rate (WAV/MP3/OGG/…).
* Playback still takes the bar over through `syncTransport()`; stopping, reaching the end of the clip
  or toggling the loop-play checkbox returns the bar to the selected row.  Selecting a row while
  something is playing leaves the live progress alone.
* Headless checks: `--uiprobe` now reports the idle transport (`seekstate` for the first row,
  `selstate` after selecting the first loop-carrying row) and `--shotrow <n>` selects a specific row
  for `--shot` screenshots.

## v0.15.0 - 2026-12-17

### A-B loop editor window

* **Loop editing moved into its own window.** Select any PSPSND sample or PSPBGM track and press
  **A/B 循环点…** (the button in the note row). The window shows the full waveform with the A–B
  region highlighted, draggable A/B handles, click-to-locate, numeric fields in samples, seconds or
  `m:ss.mmm`, a *Preview A-B* button that loops just the selected range, *Set A / Set B at the
  playhead*, *Reset* and (for PSPSND samples) *Clear loop*.
* **It works on samples that never had a loop.** Applying A/B to a one-shot PSPSND sample writes
  fresh `0x06`/`0x03` markers (this is the fix for the old “no loop → the editors do nothing”
  case); applying A/B to a PSPBGM track without a `smpl` chunk inserts one on the fly.
* **The old inline loop fields and the seek-bar “loop-point mode” are gone.** Those edits were only
  ever held in transient editor state: *Apply* / *Save* never wrote them into the sample, and
  replacing the audio left the new sample with the old (or no) loop. The A-B window applies directly
  to the staged loop (`set_sample_loop` / `set_loop`), so the row, the list columns and the exported
  file all agree.
* Replacing the audio of a looping sample still carries the old loop over, scaled to the new length:
  PSPSND samples via the existing flag scaling, PSPBGM tracks via the old `smpl` coordinates
  rescaled by the old sample count and re-encoded with `at3tool -loop S E`.

### Loading window instead of a frozen UI

* **Long operations now run on a worker thread with an animated loading card** — *Replace WAV…*,
  *Append WAV…*, decoding a BGM track for the waveform, and *Save and export…*.
* The card shows the item name, a spinner, a brand-gradient progress bar with a moving highlight,
  the current stage (*reading*, *resampling*, *PS-ADPCM encoding*, *ATRAC3+ encoding*, *writing*)
  and a percentage. The main window is disabled while it runs, but stays painted and responsive.
* Progress plumbing was added to the core: `pspsnd` (`stage_wav`, `stage_rate`, `commit`,
  `append_sample`, `encode_best`, `resample`) and `bgm` (`replace_from_wav`, `append_track`,
  `encode_at3`, `wav_to_at3_input`) take an optional `ProgressFn` callback.
* `bgm::set_loop` now inserts a `smpl` chunk when the track has none, and `bgm::refresh_track`
  keeps the in-memory track metadata in sync after a staged replace/append/loop edit.

### Docs & tooling

* README (en / zh-CN / ja): A-B window, loading window, append behaviour; fresh screenshots
  (`docs/img/gui_*`) plus `ab_editor_{zh,en,ja}.png` and `loading_{zh,en,ja}.png`.
* Headless checks: `--abtest <file> <seg> <idx> <A> <B>` (drives the A-B window end-to-end),
  `--abshot`, `--loadshot`; `bgm_test` is now **70 checks** on the real `PSPBGM.BIN` (33 off-file).
* Appended entries start as one-shot; give them a loop afterwards in the A-B window.

## v0.14.0 - 2026-12-16

*Everything since v0.13.7 in one release: the work previously listed as v0.13.8 through
v0.13.13 is folded in here (none of those was released separately).*

### Live custom sample rate on the PSPSND page

* **Changing the rate no longer needs a WAV import.** The *Rate* dropdown and its edit only
  fed *Replace WAV…* / *Append WAV…* before: typing a rate and pressing *Apply and save…*
  (which only marks rows) or *Save and export…* changed nothing, and the list kept showing the
  sample's old rate/size — `updateEditors()` also reset the dropdown to *Same as original* on
  every refresh. Now, with *Custom* selected, editing the number re-encodes the selected
  sample at the new rate **immediately** and stages it:
  * the row shows the new rate / bytes / duration (loop points scaled) right away and carries
    `*` as a staged edit; the row's "applied" mark is cleared so it is pending again;
  * *Apply and save…* marks it green as before, *Save and export…* rebuilds the index once and
    writes the BIN (the same rate as the original is a no-op);
  * picking *Same as original* again (or entering the original rate) cancels the pending rate
    change and restores the row;
  * out-of-range or non-numeric input is ignored while typing and reverted to the effective
    value on focus-out; invalid input on *Apply* pops an error;
  * `--rateprobe <PSPSND>` in the GUI exe runs a headless scenario (custom -> 32000 -> Apply
    -> back to original) and logs the row/editor state.
* `src/pspsnd.cpp`: new `Pspsnd::stage_rate(seg, index, new_rate, &si, &err)` — re-encodes from
  the staged audio when one exists (otherwise the original sample), scales loop flags
  proportionally, records rate-only edits in `rate_only` so returning to the original rate
  undoes the staging, and rejects rates outside 4000-96000. `stage_wav` / `stage_silence` /
  `append_sample` / `unstage` / `commit` / `replace_wav_*` keep `over_rate` / `rate_only`
  coherent, and `set_sample_loop` prefers staged bytes.
* CLI: `repl --seg N --idx N --rate R` without `--wav`/`--silence` only changes the rate of
  the existing audio (4000-96000 Hz), rebuilding the index when the length changes.
* Tests: `tests/test_core.cpp` adds a live-rate block (stage -> loop scaling -> undo -> invalid
  rates -> rate composed with a WAV import). Verified on the retail `PSPSND.BIN`
  (2124 sections / 2923 samples, `check` problems 0) and the BGM container (67/67 checks).

### SND names: PPVA record base + engine-exact multi-program matching

* **PPVA `+0x10` is a record base, not zero padding.** The PPVA directory header is
  `{magic, size, 0, 0, base @+0x10, last @+0x14}`: physical records live at
  `PPVA+0x20 + 16*(k-base)`, record numbers run `base..last`, and `Sample.index` stays the
  absolute record number. In the retail file **4 sections** use `base = 1` (20, 24, 41, 42;
  `payload == 0x18 + (last-base+1)*16` holds for all four). The old loader always started at
  record 0 and read `last+1` records, so those four sections had every sample shifted by one
number and one phantom record was read past the real ones. Seven cues that earlier builds
reported as `empty-record` were pointing at the skipped real record:
  `SE_TOMA_ATK_FOOTSTEP` (s20 r4), `SE_ACEL_ATK_STEP` (s24 r6), `SE_ACEL_ATK_KICK` (s24 r3),
  `SE_ITSU_PART_ROLL_SPEAR` (s41 r4), `SE_KAZA_ATK_FLIP` (s42 r1),
  `SE_KAZA_ATK_SHOT_IMPACT` (s42 r4), `SE_KAZA_ATK_POD_BURST` (s42 r8).
  `load()`, `load_raw()` and `rebuild()` now honour `rec_base` (a `Section` field):
  `rebuild()` keeps `base` and `last` in the header and writes the `last-base+1` records in
  place, so a `base=1` section round-trips byte-identically and still accepts staged samples.
* **The engine matches every PPTN tone whose `note_lo <= note <= note_hi`, not just the first.**
  `SND_Sub_14696C` (EBOOT label `0x0014696C`) walks the whole program table, calls
  `SND_Sub_148350` for every matching entry and ORs the returned channel bits. 13 cues hit two
  records (variant pairs: `SE_SYS_CMN_OK2` -> s0 r3+r4, `SE_TOMA_PART_IMGBRK_A/B1/B2`,
  `SE_TOMA_PART_DUMMY1..5`, `SE_KAZA_ATK_POD_APP` -> s42 r7+r8,
  `SE_ADV_51_BREAK1`/`SE_ADV_52_BREAK2`/`SE_ADV_75_BELL`). `snd_index_build()` used to stop
  at the first matching program (leaving 7 records unnamed) and `sndnames` printed one row per
  cue; both now report every match and a record can carry both names (`A / B`, e.g.
  `SE_KAZA_ATK_POD_APP / SE_KAZA_ATK_POD_BURST` on s42 r8). The note test is a range compare
  (`note_lo..note_hi`), not `note_lo == note`: 4 tones use a real range
  (s42 r8 43..44, s43 r9 44..45, s48 r0 0..127, s50 r0 0..127), the rest have `lo == hi`.
* **Result on the retail file** (`PSPSND.BIN` + embedded DAT10/DAT12):
  `cues 3013  resolved 2984  empty 0  unresolved 29` (was 2977 / 7 / 29); **2779 of 2923**
  samples carry a name (was 2772), 22 are shared (was 21), **144 remain unnamed** (was 151).
  Those 144 are all unreferenced by any non-placeholder cue: 135 copies of the shared 4608 B /
  0.5 s / ~1 kHz placeholder beep (r0 of voice sections 52–183 except 55, plus s22 r9, s48 r0,
  s50 r0, s233 r0), 4 copies of the 64 B click (s20 r1, s25 r4, s27 r0, s184 r0), 3 copies of
  named samples (s26 r0 = `SE_KANZ_ATK_YUISEN_SWING`, s26 r1 = `..._HIT`,
  s29 r1 = `SE_MISA_PART_HOLD`) and 2 unique unreferenced samples (s5 r3, s47 r0). No further
  name exists in DAT10/DAT12, the text resources or the EBOOT — see `docs/DAT12.md` §9.7.
* Tests: `tests/test_core.cpp` checks the new counts (2984 / 0 / 29, 2779 named, 144
  unnamed), all-match aliases (`SE_SYS_CMN_OK2` on s0 r3/r4, `SE_TOMA_PART_IMGBRK_A` on
  s21 r1, `SE_ADV_51_BREAK1`), the `base=1` section names (s20 r4, s24 r3, s41 r4, s42 r8) and a
  `base=1` stage/commit/reload round-trip on section 24; `sndnames --csv` regenerated
  (`docs/dat12/DAT12_to_PSPSND.csv`). Docs: `docs/DAT12.md` §3.2–§3.5/§6/§8/§9.7 and
  `docs/PSPSND.md` §2–§3 updated; READMEs updated.

### PSPSND: rewrite the entry-header descriptors; per-sample rate dropdown

* **Audio base comes from the entry header (root cause of the "same-group noise" bug).**
  Each PSPSND section starts with a 0x20-byte entry header holding two descriptors:
  `+0x04` (desc1: PPHD..record table) and `+0x08` (desc2: the sample area), both encoded as
  `(off >> 5) << 16 | (len >> 5)` in 0x20-byte units. The game's loader
  (`Shade_SeRegist` 0x08926660) copies desc1/desc2 onto a 64-byte aligned heap and
  `SND_Sub_1487B4` (0x089487B4) resolves a sample as `*(page+4) + PPVA.off`, i.e. the
  runtime audio base is `desc2_off` — not `content_len − maxend`, which the editor used.
* **Rebuild now writes the descriptors back.** `rebuild()` lays the sample area right after the
  record table on a 32-byte boundary (`desc2_off = align32(records_end)`,
  `desc2_len = align32(maxend)`, `content_len = align64(desc2_off + desc2_len)`), patches
  `+0x04`/`+0x08` and zero-pads the section tail. `load()` prefers `desc2_off` (falling back to
  the old formula only when the descriptor is unusable and flagging it in `check()`), and
`check()` validates the three original-file rules. Older builds left desc2 stale, so
  replacing a sample shifted/moved the audio without telling the game: samples below the cut
  point in the same section were read past the copied heap buffer (audible as noise / wrong
  sample). Statistics and the loader evidence are in `docs/PSPSND.md` §3, §6 and the new §13.
* **Per-sample rate choice.** A *Rate* dropdown on the PSPSND page switches between *Same as
  original* (default, the field shows the sample's stored rate and is disabled) and *Custom*
  (4000–96000 Hz; replace/append resample to that rate and write it into the record as well).
  `append` in *Same as original* mode keeps the WAV's own rate, as before. `--keep-rate` stays
  available on the CLI.
* `PSPSND_mod.BIN` built before this fix misses only the desc2 length (`section 19: desc2 length
  213376 is smaller than audio end 229664`); patching `+0x08`'s low 16 bits from 0x1A0C to 0x1C09
  makes `check` pass (saved as `PSPSND_mod_fixed.BIN`, 149,809,152 bytes).
* Tests: new `custom sample rate + rebuilt entry descriptors (desc2)` block in
  `tests/test_core.cpp`; `tests.exe` passes on the real PSPSND.BIN and on the fixed mod.

### List viewport: keep the user's place instead of jumping to the top

* **In-place edits keep the scroll position and the selected row.** `fillList()` rebuilds the
  whole list, which makes a ListView reset to row 0 and drop its selection. It now takes an
  optional `(keepTop, keepSel)` pair: after rebuilding it restores the top row via `LVM_SCROLL`
  (converted to pixels with the same `rowHeight()` the list is drawn with) and re-selects the row,
  which also refills the note / loop editors. Saving a note or loop, replacing, appending,
  applying, saving, reverting and marking a row all pass the old top row and selected row.
* **Tabs remember their own viewport.** `switchTab()` stores the outgoing page's top row and
  selected row in `g_top_tab[3]` / `g_sel_tab[3]` and restores them when that page is entered
  again, so PSPSND → PSPBGM → PSPSND no longer loses your place.
* **Opening new content still starts at the top.** `doOpen()`, `openOtherDir()` and the startup
  loads reset the tab's stored viewport to row 0 / no selection.
* Verified live against the real window (`build/tmp/_scrollprobe.py` drives the GUI through
  `LVM_GETTOPINDEX` / `LVM_GETNEXTITEM`): scroll to row 1500 and save a note → top stays 1489 and
  the row stays selected; PSPSND → PSPBGM → PSPSND → top is 1489 again.
* Docs: feature bullet in all three READMEs; no format or CLI changes.

### Export result prompts and UI clean-up

* **Every export now reports its result.** A successful WAV / AT3 / BIN export or save shows a
  dialog with the written path (and is logged); the four paths are SE WAV, BGM AT3, BGM WAV,
  Other-formats WAV and *Save and export*. Failures already showed the reason and keep doing so.
  Five new strings (one title + four messages) were added to all three languages.
* **No more duplicate "Export WAV…" button on the PSPSND page.** The SE page used to show both
  *Export WAV…* (1004) and a second *Export WAV…* (1012); only the first one exports the selected
  SE sample. 1012 is now shown only on the PSPBGM and Other-formats pages, and the manual
  show/hide calls in `switchTab` / `doOpen` / `wWinMain` that fought with `applyKindLabels`
  were removed.
* **Other-formats page is compact.** It no longer reserves an empty State/Action column pair
  (7 columns instead of 9), its transport card shrinks from 4 rows to 3 rows (the loop-point
  rows are not used there), and the list gains the freed height. The name column is wider
  (640 px) and the hint line moves up accordingly.
* **Note row reordered.** *Note* → *Save note* → *Loop start* / *Loop end* → *Save loop* →
  *Rate* (right-aligned). Previously *Rate* and *Save note* sat between the loop editors and
  the far right edge, so *Save note* was separated from the note box. The PSPSND name column
  went from 260 to 300 px so full `A / B` alias lists fit.
* **Samples without loop points can be given a loop.** The info line already said "fill in
  start/end below to create one", but `updateEditors()` only enabled the loop editors when the
  sample already had loop points. The editors are now enabled for any selected SE sample, so
  `doSaveLoop()` can create the loop the hint promises. A dead `EnableWindow(..., FALSE : FALSE)`
  line was removed as well.
* **Revert only for rows that have something to revert.** The last-column click handler ran
  `revertRow()` on every page whenever the last column was clicked; it now checks
  `row_modified()` and the container pages first (Other-formats rows have no Action column and
  no edits to discard). The right-click "Discard edits" entry is likewise only added on the
  container pages.
* Duplicate `SetWindowTextW` calls in `applyLang()` were dropped (labels are set by
  `applyKindLabels()`), and a redundant `ShowWindow` for the rate box in `layout()` was removed.
* `docs/img/gui_{snd,bgm,other}_{zh,en,ja}.png` were regenerated from the new UI.

### Export WAV: correct source, default file name, optional AT3, CJK paths

* **The WAV export on the SND page no longer writes a BGM track.** The *Export WAV…* button on the
  PSPSND page used to fall through to the BGM branch whenever the active file was not `KIND_OTHER`,
  so exporting `SE_BTL_INDEX_GLASS` decoded `g_bg.track(19)` and wrote a 43 s music track instead of
  the selected 2-channel sample. `doExportWav()` now dispatches on `KIND_SND` and exports the
  selected sample through the same path as the regular export button.
* **Default file name = note, falling back to the name.** WAV (and BGM AT3) exports now suggest the
  row's **note** (备注) when one is set, otherwise its **name**: the first cue alias for PSPSND
  samples (`snd_sample_names`) or the track title for PSPBGM (`bgm_name_at`). Characters that
  Windows rejects are replaced with `_`, and only the first alias is used so a 22-alias footstep
  row does not become a filename. The Other page keeps using the entry name.
* **AT3 on BGM WAV export is now a question, not a side effect.** *Export WAV…* on the PSPBGM page
  asks *"Also export the AT3 file?"* (default: No) and keeps the extracted ATRAC3+ RIFF only when
  you say yes. When you decline, the scratch file is deleted; when you accept, the AT3 is written
  next to the WAV with the same base name.
* **The leftover `*.wav.src.at3` is gone.** The temporary AT3 used to be removed with
  `std::remove()`, which cannot delete a UTF-8 path on a GBK Windows install, so every decode in a
  CJK folder left the `.src.at3` (or `.loop.tmp.wav`) behind. Cleanup now uses `DeleteFileW`, and if
  the destination or source path is non-ASCII the whole tool chain runs inside an ASCII scratch
  directory and the finished files are moved into place with `MoveFileExW`. The bundled `at3dec`
  (FFmpeg) could never open a CJK input path directly because its argv arrives as GBK, so CJK
  output directories used to fail outright.
* Docs: README / README.zh-CN / README.ja export sections updated; `bgm_test` grew to **67 checks**
  (CJK directory, keep/temp AT3, looped decode) and passes.

## v0.13.7

### SE names: the PPTN program table has one more entry than we read

* `PPTN+0x14` is not a count, it is the **index of the last program entry** (same convention
  as `PPVA+0x14`). The loader read `count` entries and therefore dropped the **last program
  entry of every section**, which is why plenty of `SE_HIT_*`, `SE_FOOT_*`, `SE_BTL_INDEX_*`
  and character SE rows showed an empty name.
* Proof: for all 2124 sections, `PPVA - PPTN - 0x20` equals `(prog_last + 1) * 0x60` in
  2121 of them (2 sections equal `prog_last * 0x60`, section 26 is `0x180`). Reading
  `prog_last + 1` entries while clamping to the PPVA start reproduces the tables exactly.
* Cue resolution went from **2881 resolved / 126 unresolved** to **2977 resolved /
  29 unresolved / 7 empty**. The remaining 29 are 28 rows whose names contain `DUMMY`
  (their note has no program entry at all — the version really has no audio for them)
  and the `0xFFFF` terminator row. Those never get a display name.
* The 7 empty rows (`SE_TOMA_ATK_FOOTSTEP`, `SE_ACEL_ATK_STEP`, `SE_ACEL_ATK_KICK`,
  `SE_ITSU_PART_ROLL_SPEAR`, `SE_KAZA_ATK_FLIP`, `SE_KAZA_ATK_SHOT_IMPACT`,
  `SE_KAZA_ATK_POD_BURST`) point at all-zero PPVA slots (`off = 0`, `size = 0`);
  they stay empty instead of falling back to some other sample.
* Sample level: **2772 of 2923** records now carry a name (was 2708). 151 records are
  still unnamed because no non-placeholder cue references them.
* `DAT10`/`DAT12` were re-scanned for a second SE name source: there is none. Only
  `DAT[10]`/`DAT[11]` (cue table) and `DAT[12]`/`DAT[13]` (names) describe SE;
  `DAT[58]` is the story-voice script, `DAT[42]/[52]/[54]/[56]` are unrelated.
* Docs: `docs/DAT12.md` (§3.2.2, §3.4, §9.4, §9.6) and `docs/PSPSND.md` (§2) now describe
  the `prog_last` convention and the corrected statistics.
* The name cell now stops after three aliases and appends `(+N)`: a footstep section puts
  22 names on one record (`SE_FOOT_MUD_WALK00 / … / WALK02 (+19)`), which used to overflow
  the column. CSV export and the CLI dump keep the full list.

## v0.13.6

### Export WAV: repeat the loop body N times

* Both WAV export paths (PSPSND sample and PSPBGM track) now ask first: *repeat the
  loop body while exporting (0 = export once)*. The prompt is only opened when the
  selected item really has loop points.
* The checkbox and the count are remembered in the ini file (`export_loop`,
  `export_loop_times`), so the next export starts from the same values.
* CLI equivalents: `dump --seg N --idx N --loop N` and `bgmwav --idx N --loop N`.
* The splice happens on the decoded PCM (no re-encoding). PSPSND repeats
  `[loop_start, loop_end]` in *sample* units; PSPBGM repeats the `smpl` range in
  *music* units and keeps the decoder's channel count.
  Measured on `PSPBGM.BIN` track 0 (loop 75588..1360798, body 1,285,211 frames):
  `bgmwav --idx 0` writes 1,360,799 frames, `--loop 3` writes 3,931,221 frames
  = 75,588 + 3 x 1,285,211 — exactly the expected splice.

### Time code no longer flickers

* The position label called `SetWindowTextW()` on every 33 ms tick and then queued a
  repaint; the STATIC control erased its background first, which is what blinked.
  It is now painted through an off-screen bitmap (`WM_ERASEBKGND` -> 1,
  `WM_PAINT` -> blit) and only touched when the text actually changes.

### Loop info line: one row, seconds, "loop length"

* The hint under the seek bar (intro / loop body) was right-aligned into a 340 px
  slot, so it wrapped and got cut off. It now owns a full-width row below the two
  check boxes, and the card grew by one row (`rowHeight() * 4 + 68`).
* Every span prints time, seconds and samples:
  `前奏 0:01.714（1.714 秒 / 75588 采样）· 循环时长 0:29.143（29.143 秒 / 1285211 采样）`.
  Measured text width 469 px of 876 px available (English 484, Japanese 482) - one line,
  nothing truncated.
* `循环体` became **`循环时长`** (`Loop length`, `ループ長`), the same wording as the
  new column of the BGM table.

## v0.13.5

### Other page: only audio is listed, and two more wrappers are understood

Scanning a game folder used to list files that are obviously not audio: Chinese
`.txt` files showed up as MP3, `.log`, `.ini`, images and save files were offered
to the decoder as well.

* MP3 detection is no longer a loose `FF Ex` test. A candidate must form a real
  MPEG frame header (version / layer / bitrate / sample-rate indices all valid)
  **and** a second sync word must sit exactly one frame length later. The old test
  matched UTF-16LE text, whose BOM is `FF FE`.
* New `surely_not_audio()` extension denylist (`.txt .log .md .ini .json .xml
  .html .csv .bat .ps1 .py .js .c .cpp .exe .dll .ttf .png .jpg .zip .iso .sav
  .pdf .doc …`). It is consulted **only when magic sniffing is inconclusive**, so a
  `.dat` that really starts with `RIFF` is still accepted.
* Measured on `狂之血\SDB`: 1,934 accepted / 238 skipped, histogram
  **1,788 OGG + 146 VAW**, no MP3 from text files any more.

### Other page: VPK packs and WGQ files

* `.vpk` (`SDB\cdvaw\{aa,bb,cc}.vpk`) is a concatenation of letterheaded Ogg
  Vorbis streams — 108 bytes of header per record (64 bytes of ASCII
  `IF PACKTYPE==2 …` plus a 44-byte fake RIFF/WAVE whose `data` size is
  `2 × granule`, i.e. the decoded size, not the stream size). The scanner walks
  the Ogg pages, turns every record into a row `<file>#<n>` and slices exactly
  that stream on play / export. Measured: 856 + 501 + 401 = **1,758 tracks**, each
  record ending exactly on EOF.
* `.wgq` files are 64 bytes of letterhead (16 spaces + `"OGG "`) followed by an
  Ogg Vorbis stream; duration comes from the granule of the last page in the
  final 128 KiB, so scanning never decodes.

### PSPSND / PSPBGM: the DAT names are finally shown

`src/snd_names.hpp` (DAT12 names + DAT10 cue table + PPTN program table, CSV
export, `sndnames` CLI) existed since v0.12 but **only the command line used it**.
The GUI now has a `Name` column on both pages:

* PSPSND — 12 columns; the new first column is resolved through
  `snd_index_build()` + `snd_sample_names(section, record)` (e.g.
  `SE_SYS_CMN_OK2`, `A / B / C` when several cues share a sample, `-` when
  unnamed).
* PSPBGM — 11 columns; `bgm_name_at(track)` (`BGM_INDEX_TITLE`, …).
* Verified with `--uiprobe`: `rows 2923` on PSPSND, `rows 40` on PSPBGM, and the
  `row0` dump contains `SE_SYS_CMN_CURSOR` / `BGM_INDEX_TITLE`.

## v0.13.4

### Layout: the transport card follows the branch row

When the branch tabs appear the list of sub-folders used to be drawn right on
top of the transport card (play / stop / time / seek bar) — the card was
positioned from a constant offset that ignored the extra row.

* New `branch_row_h()` returns the height of the branch row (0 when no branch
  button is shown); both `layout()` and `card_rect()` use it, so the action row,
  the transport card, the note row, the hint line and the list all move down
  together.
* `refresh_branches()` now re-runs `layout()` after showing or hiding the
  buttons, so the geometry no longer depends on the caller's call order.
* Verified with `--uiprobe` (new `rects` line):

```
branches 3 [<- SDB] [se] [sys]
rects play=28,148  act=14,90  br0=14,52  card=14,134  list=14,338   (rows 146)
branches 0
rects play=28,110  act=14,52  br0=0,0    card=14,96   list=14,300   (PSPSND)
```

## v0.13.3

### Other page: sub-folders as branch tabs

A sound bank usually has a layer of sub-folders (`SDB\vaw` holds `se/` and `sys/`), which used to
mean reopening the folder dialog for every sibling.  The Other page now shows them as a row of
**branch tabs** under the page tabs: `← parent` plus one button per sub-folder.  Opening a WAV in a
different branch rescans that branch, so navigation stays inside the page.

* new helpers `list_subdirs()`, `parent_dir()`, `leaf_name()`, `openOtherDir()`, `refresh_branches()`
* up to 8 branch buttons (`kBranchBtnBase = 1200`), long names shortened to 15 characters
* verified headless: `kind OTHER / rows 146 / branches 3 [← SDB] [se] [sys]`

### Other page: classic folder tree picker

`Open…` on the Other page asks for a folder with the classic shell tree dialog
(`SHBrowseForFolderW` + `BIF_RETURNONLYFSDIRS | BIF_USENEWUI`) — the same look the 0.13.0 build had —
and only falls back to `IFileOpenDialog` when that is unavailable.

### PSPSND / PSPBGM: the missing buttons are back

The visibility rules were a single `hideEdits` switch, so switching to the position editor also
removed Export / Replace / Append / Apply / Revert / loop-point buttons on the two container pages.
`applyKindLabels()` is now an explicit matrix:

| buttons | shown on |
|---|---|
| Open, Play, Stop, Log | every page |
| Export WAV… | whenever a file is loaded (all three pages) |
| Export container / Replace / Append / Apply / Revert | PSPSND and PSPBGM only |
| note + loop-point + rate editors | PSPSND and PSPBGM only |

Verified with `--uiprobe` on all three pages: PSPSND `1001..1025 all 1`, PSPBGM the same, Other
`1004:0 1005:0 1010:0 1011:0 1013:0 1014:0 1021:0 1025:0`.

### Playback: high sample rates and list shortcuts

* The `waveOut` stream used a fixed 1024-frame buffer; at 96 kHz that is only 10.7 ms, which
  underruns and clicks.  The buffer is now `rate / 50` (~20 ms) clamped to 1024..8192 frames, and
  there are 4 buffers instead of 3.  Clips above 48 kHz are linearly resampled for playback only
  (the file on disk is never touched).
* **Space** pauses / resumes playback, **Enter** plays the selected row (a `SetWindowSubclass`
  handler on the list, which still forwards arrows and character keys).

### Title bar

The version number is gone from the window title — it stays in `CHANGELOG.md`, the release tag and
the package name.

### Sample rates: low -> high replacement is possible up to 44.1 kHz

`repl … --keep-rate` (CLI) encodes a WAV at **its own** sample rate and stores that rate in the
`PPVA` entry, instead of resampling down to the rate of the entry being replaced.  Measured on
`seg 0 / idx 3` (was 22,050 Hz, 28,528 bytes, 2.26 s) with a 1.5 s tone:

| import | stored rate | bytes | duration | `check()` |
|---|---|---|---|---|
| default (resample) | 22,050 Hz | 18,928 | 1.50 s | sections 2124 / samples 2923 / problems 0 |
| `--keep-rate` 44.1 kHz | **44,100 Hz** | 37,824 | 1.50 s | 2124 / 2923 / 0 |
| `--keep-rate` 96 kHz | **96,000 Hz** | 82,304 | 1.50 s | 2124 / 2923 / 0 |

PSPBGM is ATRAC3+ and therefore fixed at 44.1 kHz: `at3tool` silently resamples (96 kHz WAV in ->
44,100 Hz / 66,150 frames out = 1.5 s), which is still a quality gain over a 22 kHz source but
cannot store 96 kHz.  Above 44.1 kHz there is nothing to gain on PSP hardware.

### Tool launching

* Scratch WAVs/AT3 files for `at3tool` now go to the first **writable** directory (`%TEMP%`, then the
  working directory) instead of the folder holding the input BIN — a game directory is often
  read-only, which made *Replace from a WAV* fail with `cannot write …ipsaudio_encode.tmp.wav`.
* `run_tool()` falls back to launching through `cmd.exe` when a direct `CreateProcessW` is refused
  (sandbox rules / restricted ACLs), and logs the Win32 error when both paths fail.
* `tests.exe` gained a keep-rate round-trip: default import keeps the original 22,050 Hz,
  `--keep-rate` stores 44,100 Hz, both re-parse with `problems 0`.

## v0.13.2

### Other page: 24-bit and float WAVs play again

`baibu.vaw` / `baibu_fo.vaw` in a YuzuSoft SE bank are ordinary VAW files, but
they are **24-bit PCM at 96 kHz** instead of the usual 16-bit.  The decoder only
accepted `bits == 16`, so those two looked "unrecognised": they were listed
correctly yet every attempt to listen failed.

* `load_wav16()` now converts **8 / 16 / 24 / 32-bit integer PCM** and
  **32 / 64-bit IEEE float** to 16-bit, including sign extension for 24-bit and
  `WAVE_FORMAT_EXTENSIBLE` sub-formats.
* Verified: `baibu.vaw` -> `rate=96000 ch=1 frames=560834 peak=4141`,
  `baibu_fo.vaw` -> `rate=96000 ch=1 frames=149170 peak=4151`,
  `ame.vaw` (16-bit 22.05 kHz) unchanged at `frames=144560 peak=5677`.
* New dev flag `--wavcheck <file.wav>` prints rate/channels/frames/peak and exits
  non-zero when the file cannot be loaded, so this stays testable headless.

### Other page: folder picker reliability

* `OleInitialize` is now called once at start-up and the folder picker uses
  `IFileOpenDialog` (+`FOS_PICKFOLDERS`), falling back to
  `SHBrowseForFolder` — `BIF_NEWDIALOGSTYLE` silently fails on a thread without
  COM, which is what made the first `Open…` attempt do nothing.
* The button on that page is labelled `Open folder…` instead of `Open…`.
* `-loleaut32 -luuid` added (MinGW / MSVC / CMake).
* `--foldertest` prints the `OleInitialize` / `CoCreateInstance` / `SetOptions`
  results and `folder_picker=OK`.

## v0.13.1

### Native "Other formats" tab

The third page that the browser build had is now part of the native window, so
nothing that the web UI could do is missing from the C++ build any more.

* New tab `Other` (id 1042) next to PSPSND and PSPBGM; each page keeps its own
  document, selection and staged edits.
* `Open…` on that page browses for a **folder**; files are scanned recursively and
  listed with name / format / rate / channels / bits / duration.
  A directory can also be passed on the command line
  (`indexpspaudio-gui.exe "D:\\music\\se"`), which is what `--uiprobe` and
  `--shot` use for automated checks.
* Play/listen: plain WAV and YuzuSoft `.vaw` (64 byte letterhead + RIFF/WAVE) are
  copied; everything else is decoded by the embedded FFmpeg build.
* `Export WAV…` writes a normal WAV and never modifies the source.
* The page is read-only, so notes, marks, Apply, Save and the append/rate row are
  hidden there.
* `-lshell32` added for `SHBrowseForFolderW` (MinGW, MSVC and CMake).
* New strings: `S_TAB_OTHER`, `S_COL_NAME`, `S_COL_FORMAT`, `S_COL_CH`,
  `S_COL_BITS`, `S_ST_SCANNED`, `S_NOTE_HINT_OTHER` (124 ids, 3 languages).
* Screenshots `docs/img/gui_other_{en,zh,ja}.png` and a rewritten "Other formats"
  section in all three READMEs.

## v0.13.0 - 2026-12-08

Native-only build: the HTML front-end is gone, the Win32 player is the only UI.

### Changed
- Removed the browser based front-end (`webui`, `http_server`, `webui_assets`) and the
  `--web` / `--webtest` / `--weblaunch` / `--browser` / `--profile` / `--no-browser`
  switches. Everything is compiled from C++ again, one executable, no local server.
- README (EN / ZH / JA): the "Web UI" sections were replaced by "Appending new entries".

### Added
- **Append WAV…** in the native player (button `1014`) for both PSPSND and PSPBGM:
  - PSPSND: the WAV is resampled to the requested rate, encoded as PS-ADPCM and
    appended as a new sample of the selected segment (`Pspsnd::append_sample`).
  - PSPBGM: the WAV is resampled then encoded to ATRAC3+ with `at3tool` and appended
    as a new track (`Psbgm::append_track`).
  - A new **Rate** field (`1029`) sets the target sample rate; `0` keeps the WAV's own.
  - The new entry is staged in memory; the index is rebuilt only on **Save & export…**.

### Fixed / clarified
- `docs/DAT12.md` §9: DAT10 is container entry **7** (community numbering is `n-3`),
  its header layout, the cue record layout, the PPTN program table, and the fact that
  `note_hi` is always 0 so the lookup is an exact `note_lo` match.
- DAT10 segment 1 (41 BGM property records) is a placeholder in this build.
- The 126 unresolved cues + 6 empty-record cues are build differences (the cue table
  is newer than the shipped audio), not a mapping error.

# Changelog

## v0.12.2

DAT12 cue names now resolve the way the game does it, and the browser UI has a
real launcher plus a way to prove what went wrong.

### Fixed
- **DAT12 names were mapped by ordinal** ("the n-th name is the n-th sample").
  That is wrong from section 19 onwards.  Names are now resolved through
  **DAT10** (`u16 section_id` 1-based, `u16 kind`, `u16 note`) plus the target
  section's **PPTN program table** (`note_lo <= note <= note_hi` -> PPVA record
  number); for `kind == 1` (voices) the `note` field is the record number.
  Retail file: 2881 mapped, 6 empty-record, 126 unresolvable.
- DAT12 header counts were misread (`+0x10`/`+0x18` are `3013`/`41`, not
  12080/65656); the "second 41-entry table at 0xBC5" does not exist.
- The browser window was launched without any diagnostics, so a failure looked
  like "double-click does nothing".  Browser discovery now walks the http
  `ProgId` in the registry, then `App Paths`, then the real Edge/Chrome paths;
  the profile directory falls back to `%LOCALAPPDATA%` and `%TEMP%` if the
  executable directory is read-only; every step is logged and a MessageBox with
  the URL and the log path is shown when all candidates fail.
- Removed the duplicated `web:` URL print from the HTTP server.

### Added
- `--browser <path>`, `--profile <dir>`, `--no-browser`, `--webtest`,
  `--weblaunch` (the last two exit after the check), and `IPSAUDIO_WEB_PORT`.
- `sndnames --csv <path>`: dumps `index,name,kind,section,note,record,real_index,
  rate,bytes,dur,state` for all 3013 cues.
- `docs/DAT12.md` rewritten (container, DAT10 layout, PPTN rule, engine
  evidence, statistics, remaining unknowns); the three READMEs gained a
  "if the browser does not open" section.
- Nine new assertions in `test_core` covering the cue resolution
  (`2881 / 6 / 126`, the alias `A / B` form, `SE_ADV_08_WALK` -> record 6).

## v0.12.1

Web mode finally connects, and the Other tab is complete.

### Fixed
- `--web` bound a port but the client could not connect (the listen socket was
  closed by a shadowed local).  The port is now honoured and printed as
  `web: http://127.0.0.1:PORT/`; set `IPSAUDIO_WEB_PORT` to pin it.
- `other-list` headers (`off` instead of `d`), and CLI output is re-encoded to the
  console code page so non-ASCII folder names print correctly.
- `/api/other/rows` returns the scanned root as UTF-8 (JSON is valid again).

### Added
- `Export WAV…` button on the Other tab (writes decoded audio, never touches the
  source).
- `docs/OTHER_FORMATS.md` documenting the VAW layout and what the scanner accepts.

## v0.12.0

Other audio formats, a much wider decoder, and real cue names for every sound.

### Added
- **Other tab** (independent of PSPSND / PSPBGM): open a single file or a whole
  folder and every recognised audio file is listed with format, sample rate,
  channels, bit depth, duration and size.  Export writes a plain WAV and never
  modifies the source.  `.vaw` (Falcom / YuzuSoft style: 64 byte ASCII letterhead
  + RIFF/WAVE) is handled natively.
- `other-list <file|folder> [--json]` and `other-wav <file> -o OUT.wav` on the
  command line.
- The embedded decoder was rebuilt from a much wider FFmpeg 7.1 configuration:
  **26 demuxers** (wav, w64, ogg, mp3, flac, aac, mov/mp4, asf, aiff, au, caf,
  adx, vag, hca, xwma, matroska, avi, mpegps, wv, tta, ape, qoa, sbc, dsf, oma,
  wsaud), PCM full family, 24 ADPCM variants, ATRAC1/3/3AL/3+/3PAL/9, plus
  mp3, aac, vorbis, opus, cook, qdm2, gsm, wma, hca, alac, flac, wavpack, tta,
  ape, qoa.  Executable grows to ~6.2 MB; the binary is still self-contained.
- **DAT12 cue names**: the 3013 sound names and the 41 entry BGM table are
  embedded (`src/snd_names.cpp`).  `list` shows the name after each row,
  `sndnames [--q TEXT] [--bgm] [--limit N]` searches them, the web UI has a
  search box and a `Name` column, and `docs/DAT12.md` + `docs/dat12/*.csv`
  document the format, the 1:1 mapping onto 2923 samples / 40 tracks, the 90
  unused names, and Chinese translations.

### Changed
- CLI links `ole32` (needed by the shell pickers used in the web UI).
- Build scripts and CMake include `src/audio_other.cpp` and `src/snd_names.cpp`.

## v0.11.0

Browser based player UI, plus appending new entries to a container.

### Added
- `--web [container]` mode: the editor starts a small HTTP server on `127.0.0.1`
  (a free port, chosen by the OS) and opens a browser window in `--app` mode.
  The front-end is plain HTML/CSS/JS embedded in the executable; every bit of
  container work still happens in the C++ core.
- **Append a new entry** from a WAV: pick a sample rate (or keep the file's own),
  optionally set A/B loop points, and the tool resamples, encodes (PS-ADPCM for
  PSPSND, ATRAC3+ via `at3tool` for PSPBGM) and appends it. The index is rebuilt
  once, at save time.
- The web UI has a transport bar with seek, A/B markers, per-entry notes, colour
  marks, revert, and a container switcher (PSPSND / PSPBGM), so both formats can
  be edited side by side in one session.
- `--web` is also accepted by the GUI executable (`indexpspaudio-gui.exe --web …`).

### Changed
- `build_mingw.bat` / `build_msvc.bat` / `CMakeLists.txt` link `ws2_32` and
  `comdlg32` for the local server and the native file pickers.

## v0.10.1

### Fixed
- **Mark colours were invisible** (the row turned light blue instead). The list is now
  owner-drawn (LVS_OWNERDRAWFIXED + WM_DRAWITEM), so a mark is painted by us and can
  never be covered by the control's selection highlight. The number column gets the solid
  mark colour, the rest of the row a pale tint of it, and the number text uses a darker
  shade of the same hue. A selected row now shows a 1 px accent frame instead of a
  full-row blue wash, which keeps both the mark and the selection readable.
- **Window / taskbar icon was the generic application icon**. wWinMain now loads icon
  resource 101 (
es/app.ico) for wc.hIcon / wc.hIconSm and sends WM_SETICON,
  which is what the taskbar button uses.

### Changed
- Removed the old NM_CUSTOMDRAW painting path and an unused helper.

## v0.10.0
- **Two navigation tabs.** `PSPSND` and `PSPBGM` buttons in a tab row at the top switch the whole
  window between the two formats. Each side keeps its own document, selection, staged edits and
  applied set, so a sound file and a music file can stay open at the same time.  The tab row also
  made the action row overlap the transport card; `layout()` and `card_rect()` were moved down by
  the tab height.
- **Marks (coloured row states).** Right-click a row number for 待更改 (to change) / 待探明 (to
  investigate) / 有意思 (interesting) / clear, or 元に戻す for that single row.  Marks live in a
  sidecar file `<data>.marks.txt` (`# IndexPSPAudioEditor marks v1`, one `kind<TAB>index<TAB>sub<TAB>
  value` line per mark), so they survive restarts and can be edited by hand.  New module
  `src/marks.{hpp,cpp}`.
- **Per-row Revert.** The last column of every staged row carries a `还原` / Revert button (the same
  action is in the right-click menu).  It unstages exactly one entry (`Pspsnd::unstage`,
  `Psbgm::unstage`), clears its applied flag and refreshes the list.
- **Red / green row numbers.** A modified but not yet applied entry is drawn in red, an applied one
  in green, a staged one keeps the `*` prefix.  Custom draw (`NM_CUSTOMDRAW`) paints the number
  column with the mark colour when a mark is set, and the selected row keeps a blue background even
  when the list loses focus (`LVS_SHOWSELALWAYS` plus an explicit `clrTextBk`).
- **Apply and Save are separate.** *Apply* now only marks the staged entries green — the container is
  not touched.  A new *Save and export* button (id `1013`, hidden until something is applied) does
  the rebuild-and-write step: `commit()` rebuilds the index once, reloads the file, and saves the
  notes and marks next to the new path.  This is what the user asked for: edit many entries, inspect
  them, and only then pay for one index rebuild.
- **A/B loop picking and preview before saving.** With loop-point mode on, clicking the seek bar sets
  A then B (they are sorted) and the values land in the loop editors.  `doPlay()` now reads the loop
  editors *first* (`read_loop_edits()`), so an unsaved A/B region is what gets previewed; it falls
  back to the stored loop only when the fields are empty or invalid.  Arrow keys on the bar nudge a
  point by ±1 frame (±10 with Shift, ±100 with Ctrl) through `WM_APP+10` with `wp=4`.
- **No flicker.** The seek bar paints into a memory DC and blits once, and the elapsed/total clock
  label is no longer erased on every 33 ms tick.
- **Rounded play button and a real icon.** The transport button uses a 10 px corner radius (the other
  buttons keep 6 px).  `res/app.ico` (7 sizes, 16…256 px) is compiled through `res/icon.rc` and
  linked into both executables, so the window and the task bar show the app icon.
- **Three-language documentation.** `README.md` (English, the repository default), `README.zh-CN.md`
  and `README.ja.md`, cross-linked at the top of each file.  `docs/ENCODE.md` documents the WAV →
  `at3tool` → ATRAC3plus chain, `docs/PSPSND.md` gained the apply/save and marks-sidecar sections.
- The original retail `PSPSND.BIN` and `PSPBGM.BIN` are published as release assets so edits start
  from a clean base (re-encoding the same sample repeatedly is lossy).
- Build: `marks.cpp` added to the core sources; `res/icon.rc` compiled with `--include-dir res` and
  linked; CMake gained the matching `RC` inputs.  Internal tests unchanged and green
  (`2124 / 2923 / 0`, `rebuild 2923 samples 0 differ`, `bgm_test 55 checks`).

## v0.9.0
- **Player style, flat UI.** The window is now laid out like an audio player: an action row, a white
  rounded transport card (big play/pause button, stop, elapsed/total clock, one full-width seek
  bar) and two flat checkboxes, then the note/loop editors, the list and a flat status bar.  All
  buttons are owner-drawn (`BS_OWNERDRAW`, rounded, one accent colour), the list lost its bevels and
  grid lines, and the palette is light (`#F4F6F9` page, white cards, `#2F6BFF` accent).
- **Seek bar with drag and A/B loop picking.** `IPSAudioSeekClass` (a self-drawn child control)
  paints the track, the played part, the A..B region and both marks.  Dragging seeks the playing
  audio (`ao_seek`).  With `循环点模式` enabled, the first click on the bar sets **A**, the second
  sets **B** (they are re-ordered if needed), the values are written into the loop editors and the
  list, and the third click starts a new A.  Works for PSPSND samples and PSPBGM tracks.
- **Play / pause / resume.** Button 1002 is now a player button: it starts playback, then pauses or
  resumes (`ao_pause()` / `ao_resume()`, new `ao_paused()`), and the 33 ms timer keeps the clock and
  the bar in sync with `ao_position()`.
- **BGM replacement from a WAV, encoded with Sony's `at3tool`.** ATRAC3+ has no free encoder, so a
  picked `.wav` is resampled to the track rate (44100 Hz), converted to 16-bit stereo and encoded
  with `at3tool -e [-loop S E]`; the loop points currently in the editors are passed straight to the
  tool.  New `Psbgm::wav_to_audio16 / encode_from_wav / replace_from_wav / find_encoder`, plus an
  `encoder=` key in the ini file and a file picker when the tool is missing.  See `docs/ENCODE.md`.
- **CLI**: `bgmencode --wav … [--rate …] [--loop S E] [--at3tool …] -o out.at3` and
  `bgmreplace --idx N --wav …` were added; both accept `--at3tool`.
- Localisation: `播放 / 暂停 / 继续`, `循环点模式（在进度条上点 A，再点 B）`, A/B status lines and the
  encoder string, in zh-Hans / en / ja (98 strings per table).
- Tests: `test_core` still covers 2124 sections / 2923 samples / 0 problems, a byte-identical
  rebuild and the relayout invariants; `bgm_test` covers 55 checks.  Screenshots regenerated for all
  six language/format combinations.

## v0.8.0
- **Loop playback.** A `遵循循环点播放` / `循环播放` checkbox makes the preview repeat the
  selected item between its loop points instead of playing it once.  Playback now runs on a
  `waveOut` streaming backend (`src/audio_out.cpp`) because `PlaySound` cannot loop a sub-range;
  it handles both stereo music and mono PS-ADPCM, and hard-clips to the requested range.
- **PSPSND loop points are first-class.** `Sample` gained `has_loop / loop_start_frame /
  loop_end_frame`, `loop_start_sample() / loop_end_sample()`, `scan_loop()` and
  `set_sample_loop()`; the list shows `循环起点` / `循环终点`, the fields accept samples, seconds or
  `m:ss.mmm`, and clearing both fields restores the one-shot `0x07` terminator.  Replacing the audio
  of a looping sample keeps the loop by scaling the old range into the new frame count.
- **Decoding stops on the loop end marker** (`0x03`): the frames after it are padding, so exported
  WAVs and the reported duration no longer include trailing silence (sample 5/1: 66612 → 66584).
- `--previewsnd <file> <seg> <idx>` headless check of the PSPSND preview path, printing rate,
  frames, decoded samples and the loop range.
- Tests: loop round-trip (set → rebuild → reload → flag bytes), loop disable, and "replacing a
  looped sample keeps a loop" are covered; `test_core` prints `loop: 5/1 start=… end=…`.

## v0.7.0
- **Preview needs no external program.** The ATRAC3+ decoder is now built into both executables:
  FFmpeg 7.1 configured with `--disable-everything` plus the `atrac3p` decoder, the `wav` demuxer,
  the `file` protocol and `swresample`, linked into a ~1.2 MB `at3dec.exe`, embedded as Win32
  `RCDATA` resource `1` and extracted next to the exe on first use. Removing every external decoder
  still previews and exports WAV. An external `ffmpeg.exe`/`at3tool.exe` remains supported as an
  optional override (`--decoder`, `decoder=` in the ini, or the one-time picker).
- The preview is truncated to the track's `fact[0]` sample count. The RIFF member carries ATRAC3+
  block padding past the musical end (up to 5,526 extra frames on the 4-second track), which used to
  be decoded as garbage and produced a click right after the tune.
- **BGM panel shows musical time instead of raw sample indices.** `时长`/`循环起点`/`循环终点` are
  rendered as `m:ss.mmm` (e.g. `0:01.714`, `0:30.857`), the new `循环体` column shows the loop body
  in seconds, and a summary line reads `前奏 0:01.714（75588 采样）· 循环体 0:29.143（1285211 采样）`.
  Loop point inputs accept samples, seconds (`1.714`) or clock form (`0:01.714`) — the three used to
  be indistinguishable. The redundant `前奏` column is gone and the panel is 9 columns wide.
- Decoder kind `Embedded` added to `Psbgm::DecoderKind`; `embedded.{hpp,cpp}` exposes
  `has_embedded_decoder()` / `extract_embedded_decoder()`.
- New strings: loop hint, loop-end column, loop summary, loop-saved status (`%ls` on mingw).
- Build: `build_mingw.bat`/`build_msvc.bat` compile `src/embedded.cpp`, run `windres`/`rc` on
  `res/decoder.rc` and link the object into both executables; CMake gains an optional RC step
  (`-DIPSAUDIO_DECODER=` picks a different decoder). `tools/build_at3dec.sh` reproduces the decoder
  build end to end.
- Licensing: FFmpeg is LGPL-2.1-or-later and ships as `licenses/FFMPEG_LGPLv2.1.txt` inside the
  archive; the editor keeps its MIT licence.

## v0.6.2
- Fix a string-table misalignment introduced in v0.6.1: the new "playback failed" string was appended
  to the enum in the middle but to the tables at the top, so every id after it read the wrong text
  (the first table column showed the "allow re-layout" checkbox label). The string now sits at the
  end of both the enum and the three tables.
- Preview scratch files are written next to the exe (falling back to `%TEMP%`), so preview also works
  when `%TEMP%` is not writable.
- Container-specific button labels are applied on every load, not only after a language change:
  PSPSND shows "Export WAV…/Replace WAV…", PSPBGM shows "Export AT3…/Replace AT3…".

## v0.6.1
- **PSPBGM preview actually works now.** The decoder is no longer hard-wired to ffmpeg: Sony's
  `at3tool.exe` is supported too and is preferred when present, because `at3tool -d -repeat 1`
  returns exactly `fact[0]` samples (the default appends one loop iteration, which made a track
  sound longer than it is).
- Decoder resolution: `--decoder`/`--ffmpeg` > `decoder=` in the ini > next to the exe > `tools\` >
  `PATH` > the usual AT9/AT3 converter install folders. If nothing is found, the first Preview click
  offers a file picker and remembers the choice as `decoder=<path>` in `IndexPSPAudioEditor.ini`.
- A failed `PlaySound()` is now reported in the status bar instead of doing nothing.
- `--previewtest <file> <track>`: headless self-check of the whole preview path (sniff, decoder,
  decode, play) that prints the decoded frame count and whether playback started.
- New strings: decoder title, picker prompt, "decoder remembered", "playback failed".

## v0.6.0
- Renamed to **IndexPSPAudioEditor** (was IndexPSPSNDEditor): the editor now handles two container
  formats, so the name no longer says "PSPSND" only.
- **PSPBGM support** (`src/bgm.{hpp,cpp}`): parse the 40-member table, list per-track sample rate,
  duration, sample count and loop points; `bgmcheck`, `bgmlist`, `bgmextract`, `bgmwav`, `bgmloop`,
  `bgmreplace`, `bgmrebuild` in the CLI.
- **Loop-point editing**: the GUI edits loop start/end in *music* coordinates and writes them into
  the RIFF `smpl` chunk with `smpl = music + fact[1]`, so the game's infinite
  `sceAtracSetLoopNum(-1)` loops the new region without touching the EBOOT.
- **AT3 replacement**: staged like PSPSND edits (validated RIFF/WAVE + ATRAC3plus GUID + `fact`),
  written with one container rebuild. Unedited rebuilds are byte-identical to the original.
- **Notes (备注)**: every PSPSND sample and every PSPBGM track can have a custom name, stored in a
  UTF-8 sidecar (`<file>.notes.txt`) next to the data file. CLI `notes`, `note-set`, `note-get`;
  GUI note box with save-on-row-change.
- GUI: the window now opens either container by content and switches its columns, buttons and
  editors (8 columns for PSPSND, 9 for PSPBGM), plus an "Export WAV" button and loop editors for
  music, and `--uiprobe` for headless UI verification.
- PSPBGM preview / WAV export decode ATRAC3plus through `ffmpeg.exe` (next to the exe or `--ffmpeg`).
- Tests: `tests/bgm_test.cpp` — 55 checks including byte-identical repack, loop-edit diff, AT3
  replacement and notes round-trip.
- Docs: README sections for PSPBGM, notes and the ffmpeg requirement; `docs/img/gui_{snd,bgm}_*.png`.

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
  persisted in IndexPSPAudioEditor.ini next to the executable.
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
- **Run log**: every session appends to `IndexPSPAudioEditor.log` next to the exe (falls back to
  `%TEMP%`). The loader records file size, the first 32 bytes, the container header, and for each
  section `start/end/pphd/pptn/ppva/clen/last/audio_base/samples`, plus every rejection reason and
  the `PPHD`/`PPVA` sniff offsets. GUI failure dialogs now show the log path, and a new **日志**
  button opens it.
- **`diag` command** (CLI): `indexpspaudio <file> diag` prints the same report to stdout, so it can be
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
