# IndexPSPAudioEditor

[![ci](https://github.com/ArmorXzz/IndexPSPAudioEditor/actions/workflows/ci.yml/badge.svg)](https://github.com/ArmorXzz/IndexPSPAudioEditor/actions/workflows/ci.yml)
[![release](https://img.shields.io/github/v/release/ArmorXzz/IndexPSPAudioEditor)](https://github.com/ArmorXzz/IndexPSPAudioEditor/releases)

[English](README.md) | [简体中文](README.zh-CN.md) | **日本語**

『とある魔術の禁書目録 PSP』の音声閲覧・編集ツールです。**PSPSND**（`PSP SOUND`、効果音とボイス）と
**PSPBGM**（BGM、RIFF 内の ATRAC3plus、ループ点付き）を扱えます。
単体の `.exe` で、ランタイムの依存はありません。

![PSPSND](docs/img/gui_snd_ja.png)
![PSPBGM](docs/img/gui_bgm_ja.png)
![A-B ループエディタ](docs/img/ab_editor_ja.png)
![読み込みウィンドウ](docs/img/loading_ja.png)
![ラウドネス一致](docs/img/loudness_ja.png)
![スナップショット](docs/img/snapshots_ja.png)
![レベルメーター](docs/img/meter_ja.png)

## 機能

- **ループを反映した WAV 書き出し**：ループ点がある場合、*WAV 書出…* が「ループ区間を何回繰り返すか」を尋ねます
  （既定 0 = 1 回だけ）。入力値は ini に記憶され、CLI では `--loop N`（`dump`、`bgmwav`）
- **書き出しの既定名と AT3 の扱い**：*WAV 書出…* の既定ファイル名は、まず**メモ**、無ければ**名前**
  （効果音は最初の別名、BGM は曲名。不正な文字は `_` に置換）を使います。PSPSND ページでは
  **選択中の効果音サンプル**を書き出し（BGM を誤って書き出すことはありません）、PSPBGM ページの
  *WAV 書出…* は **AT3 も一緒に保存するか確認**します（既定は「いいえ」）。AT3 を保存しない場合は
  出力先に一時ファイルを残しません。CJK を含むパスにも対応します
- **書き出し結果の通知と UI 修正**：WAV / AT3 / BIN の書き出し・保存が成功すると、保存先を表示する
  ダイアログが出ます（失敗時も理由を表示）。PSPSND ページの重複した *WAV 書出…* ボタンを廃止し、
  外部フォーマットページは空の状態／操作列をなくしてコンパクト化、名前列を広げ、メモ行を
  「メモ → メモ保存 → A/B ループ点 → サンプリング周波数」の順に整理しました。ループ点の無い
  サンプルは A-B エディタで新規作成・消去でき、行末の「元に戻す」は変更のある行にだけ働きます
- **一覧のスクロール位置を保持**：メモ／ループの保存、置換・追加、適用、保存、元に戻す、マークをしても
  一覧が先頭に戻らず、表示位置と選択行を保ちます。PSPSND / PSPBGM / 外部フォーマットの各ページはタブ切替を
  またいでそれぞれの位置と選択を記憶し、新しいファイルを開いたときだけ先頭に戻ります
- **サンプルごとのサンプリング周波数を選択（即時反映）**：PSPSND ページの「サンプリング周波数」ドロップダウンで
  「元のレートと同じ」（既定）／「カスタム」を切替。カスタムで 4000–96000 Hz の値を入力すると**その場で**
  選択中のサンプルがそのレートに再エンコードされてステージされ、一覧の周波数／バイト数／長さ（ループ点は比例伸縮）が
  すぐ更新されます（`*` はステージ済み）。**適用**／**保存して書き出し…** で確定し、「元のレートと同じ」に戻すと
  保留中のレート変更は取り消されます。置換・追加も同じドロップダウンを使い、レコードのレートも書き換えます
  （追加時の「元のレートと同じ」は WAV 自身のレート）
- **置換・追加後に同グループの音がノイズになる不具合を修正**：PSPSND のサンプル領域の開始位置は
  エントリヘッダの desc2 記述子で決まり、ゲーム側もそれを使います。再構築時に desc1/desc2 を
  書き直して 32 バイト境界に配置するようにしました（詳細は `docs/PSPSND.md` 第 13 節）
- コンテナを実際の索引テーブルで解析します（`count / chunk 2048 / shift 15`）。固定オフセットには依存しません
- `PSPSND.BIN` / `PSPBGM.BIN` 全体を開けます。**1 セクションだけ**のファイルや、名前を変えたファイルも
  開けます（ファイル名や拡張子ではなく内容で判定）
- ウィンドウ上部に **2 つのナビゲーションページ**（`PSPSND` / `PSPBGM`）。左右それぞれが独自の
  ドキュメント・選択行・保留中の編集を保持するので、効果音と BGM を同時に開いたまま切り替えられます
- 各セクション／サンプル／トラックのサンプリング周波数、バイト数、長さ、**ループ点**を一覧表示
- **試聴**：PS-ADPCM は `waveOut` のストリーミングで再生します。ATRAC3plus は**プログラムに組み込み**の
  デコーダ（約 1.2 MB、FFmpeg 7.1 の `atrac3p` のみ、Win32 リソースとして埋め込み、初回に展開）で
  デコードするので、**何もインストールする必要はありません**
- **プレイヤー風のトランスポートバー**：フラットな明色 UI、大きな角丸の再生／一時停止ボタン、停止、
  経過／合計時間、そして横幅いっぱいのシークバー。再生中の音声はバーをドラッグして移動できます
- **停止中は選択項目に追従**：再生していないときは、シークバー・経過／合計時間・A–B ループ区間が
  選択中の行（PSPSND サンプル／PSPBGM トラック／外部ファイル）に合わせて更新されます。再生を始めると
  クリップ側に切り替わり、停止または再生終了で選択項目の表示に戻ります
- **A-B ループエディタウィンドウ**（*A/B ループ点…*）：各サンプル／BGM トラック専用のループ編集
  ウィンドウです — 波形全体、ドラッグできる A/B ハンドル、クリック移動、サンプル数／秒／`m:ss.mmm`
  の数値入力、**保存前のまま A/B 区間だけを試聴**、「再生位置を A/B にする」「元に戻す」
  「ループを消去」。**ループ点が無かった**サンプルにも新規にループを作れます（PSPSND はフラグ
  バイトを書き直し、BGM には `smpl` チャンクを挿入）。ループするサンプルの音声を置換すると旧区間は
  新しい長さに比例して引き継がれます。旧来のインライン入力欄とシークバー上の「ループ点モード」
  （A/B 変更が保留のまま音声に反映されなかった）を置き換えます
- **応答性の良い読み込みウィンドウ**：*WAV を置換…*、*WAV を追加…*、BGM 波形のデコード、
  *保存して書き出し…* はワーカースレッドで実行され、アニメーション付きの読み込みカード
  （スピナー、プログレスバー、現在の段階とパーセント）を表示するのでウィンドウが固まりません
- **取り込み音声の自動ラウドネス一致**：*ラウドネス条件…*（A/B ループボタンの隣）で、取り込む WAV に掛ける任意のゲインを
  定義します — 指標は RMS（既定）またはピーク、目標値（既定 `-18 dBFS`）、許容差（`±1 dB`）、最大ブースト（`+12 dB`）、
  最大カット（`-24 dB`）、任意のピーク上限（`-1 dBFS`）、さらに 4 つの適用範囲（PSPSND 置換 / 追加、PSPBGM 置換 / 追加）。
  ゲインは 16 bit の元 PCM（リサンプル / ATRAC3+ エンコードの前）で測定され、最後の測定結果はダイアログ・ステータス行
  （`ラウドネス +3.20 dB` など）・ログに表示されます
- **レベルメーター**：再生中はトランスポートカードに**ピーク**と**RMS**のバー（-60…0 dBFS、緑 / 黄 / 赤）と dBFS 値を
  表示し、停止後は `—` に戻ります
- **スナップショット**：*スナップショット…* は開いているファイル・ページ／選択行・保留中の PSPSND サンプル（データ・
  サンプリング周波数・追加レコード）・保留中の PSPBGM トラック（追加分を含む）・メモ・マーク・適用状態・各スイッチ・
  ラウドネス条件を `snapshots\<名前>.json` に保存し、後から復元できます（ディスク上の音声ファイルは変更しません）
- **キーボードで微調整**：シークバーにフォーカスして ←/→ で ±1 フレーム、Shift で ±10、Ctrl で ±100
- ちらつきのない描画（シークバーとボタン行はダブルバッファ、時計ラベルは毎フレーム消去しません）
- **任意の WAV を取り込み**（PSPSND）：入力形式（8/16/24/32 bit 整数、32/64 bit 浮動小数点、モノラル／
  ステレオ）を読み、**16 bit モノラル**にダウンミックスし、**そのサンプル自身の周波数**へリサンプルして
  **PS-ADPCM** に符号化します。置き換えるのは生の音声ストリームだけです
- **「適用」と「保存」を分離**：*置換* は保留、*適用* は印だけ（**行番号が緑**）、
  *保存して書き出し* で初めて索引を 1 回だけ再構築して BIN を書き出します。変更済みで未適用の行番号は
  **赤**、保留中の行には `*` が付きます。行ごとの **元に戻す**（最終列、右クリックメニューにもあり）で
  その 1 件だけ元の状態に戻せます
- **マーク**：行番号を右クリックして色を付けられます — **待更改**（変更予定）、**待探明**（要調査）、
  **有意思**（興味あり）。サイドカーファイルに保存されるので再起動後も残ります
- 選択行は一覧がフォーカスを失っても**青いハイライトを維持**します
- `check` が全セクション・全サンプルを検証します（セクション末尾の越え検出、content-length /
  audio-base の不変条件）
- 実行中の言語切り替え：English / 简体中文 / 日本語（`IndexPSPAudioEditor.ini` に保存）
- 詳細な実行ログを exe の隣に出力（`IndexPSPAudioEditor.log`）。`diag` コマンドもあります

### PSPBGM（BGM）

同じウィンドウで `PSPBGM.BIN` も開けます（こちらも内容で判定）。`PSPBGM` ページの表示：

- 40 トラック。各トラックは完全な RIFF/WAVE ATRAC3plus ファイルです。周波数、長さ、サンプル数、
  ループ開始、ループ終了、ループ本体の長さを並べます
- **ループ点を編集できます**（**A-B ループエディタウィンドウ**で、*音楽座標*、つまり
  `at3tool -loop S E` が受け取る数値）。`loop = music + fact[1]` の式で RIFF の `smpl` チャンクへ
  書き込むので、ゲーム側の `sceAtracSetLoopNum(-1)` はそのまま動作し、新しい区間をループします —
  **EBOOT の変更は不要**。`smpl` の無い（1 回再生の）トラックは初回の適用時に `smpl` を挿入します
- **試聴**は内蔵デコーダでデコードし `fact[0]` サンプルに切り詰めて再生します（RIFF ブロックの
  パディングがスピーカーに届きません）。*AT3 を書き出し* は生のメンバー、*WAV を書き出し* は
  デコード済み WAV を出力します（書き出し前に AT3 も一緒に保存するか確認します）
- AT3 メンバーの**置換**（RIFF/WAVE + ATRAC3plus GUID + `fact` + `data` を検証）。PSPSND と同じく
  保留し、最後にコンテナ表を 1 回だけ再構築して書き込みます
- **WAV からの置換**も可能：そのトラックの周波数（44100 Hz）へリサンプルし、`at3tool` が要求する
  16 bit ステレオへ変換して、**Sony の `at3tool -e`** で ATRAC3plus に符号化します（ループ点は
  `-loop S E` で引き継ぎ）。ATRAC3plus に無料のエンコーダは無いため、この経路では `at3tool.exe` が
  必要です（一度指定すれば ini に記憶されます）。`ffmpeg` は ATRAC3plus をデコードできますが
  エンコードはできません — [docs/ENCODE.md](docs/ENCODE.md) を参照
- コンテナは元のレイアウト規則で再構築されるため、**未編集のファイルは再パックしてもバイト単位で
  同一**です（`bgmrebuild` / `check` で確認できます）

### PSPSND のループ点

PS-ADPCM サンプルのループは記録テーブルには無く、**16 バイトフレームごとのフラグバイト**
（`frame[1]`）に入っています。

| フラグ | 意味 |
|---|---|
| `0x02` | ループするサンプルの内側（フレーム 0 からループ終了まで） |
| `0x06` | **ループ開始**（ループするサンプルにちょうど 1 つ） |
| `0x03` | **ループ終了**（ちょうど 1 つ。直後に 1〜3 個の `0x00` パディング） |
| `0x00` | ループの外／パディング |
| `0x07` | **1 回再生の終端フレーム**（ちょうど 1 つ、最終フレーム） |

全 `2923` サンプルのうち `10` 個がループし、残り `2913` 個は `0x07` を 1 つ持ちます。
**A-B ループエディタウィンドウ**はループを音楽時間で表示し、3 通りの入力（サンプル数／秒／
`m:ss.mmm`）または波形上の A/B ハンドルのドラッグを受け付け、保存時にフラグバイトへ書き戻します。
ループするサンプルの音声を置換した場合は、新旧のフレーム数に応じて比率を保ったままループを維持します。
「ループを消去」で 1 回再生に戻せます。

### メモとマーク（サイドカーファイル）

メモ（独自の名前）とマーク（色の状態）はデータファイルの隣に保存されるので、コンテナと一緒に
移動でき、テキストエディタでも編集できます：

- `PSPSND.BIN.notes.txt` — `# IndexPSPAudioEditor notes v1`、以降 `種別 <TAB> 番号 <TAB> 副番号 <TAB> テキスト`
- `PSPSND.BIN.marks.txt` — `# IndexPSPAudioEditor marks v1`、以降 `種別 <TAB> 番号 <TAB> 副番号 <TAB> 値`
  （1 = 待更改、2 = 待探明、3 = 有意思）

```
indexpspaudio other-list "E:\path\to\vaw"        # フォルダでも単一ファイルでも可
  #  name          kind      rate   ch  bits   length      size
  0  ame.vaw       VAW      22050    1    16   6.555s    289228
  1  aruki1.vaw    VAW      22050    1    16   2.794s    123406
indexpspaudio other-wav "E:\path\to\vaw\ame.vaw" -o ame.wav
```
同じファイルは上記のコマンドラインからも試聴・書き出しできます。

### ダイアログ終了時のちらつき解消・列幅変更にセルが追従（v0.16.3）

* **モーダルウィンドウを閉じるときにデスクトップが一瞬見えるちらつきを解消**：ラウドネス条件、A-B ループ点、スナップショット、ブランチ選択、ループ書き出しの各ウィンドウは、破棄する前にオーナーウィンドウを有効化・アクティブ化して同期的に再描画するようになりました。
* **リストのヘッダー区切り線をドラッグして列幅を変更すると、セル内容も追従**：`paint_row()` がキャッシュした既定幅ではなく `ListView_GetColumnWidth()` の実際の列幅を読むようになりました。

### A-B 試聴のシームレスループ（v0.16.2）

* **A-B 試聴の B→A に遅延なし**：試聴プレーヤーをイベント駆動（`CALLBACK_EVENT` +
  `WaitForSingleObject`、10 ms × 8 バッファ、`timeBeginPeriod(1)`）に変更し、サンプル 0 ではなく A から
  再生を開始（`AudioClip::start_frame`）。折り返しはサンプル単位のままです。`--ablat` の実測は 1.500 s ループで
  平均 1500.9 ms（ジッタ 1.2 ms、レート誤差 0.01 %）、0.550 s ループで平均 550.0 ms（ジッタ 2.1 ms）。
* **`--ablat <ファイル> <セグ> <インデックス> <A> <B> [ms]`** ヘッドレス計測。`ablat.txt` に `wraps`、
  `mean_wrap_gap`、`min/max`、`jitter`、`eff_rate`、`max_pos_gap_ms`、`RESULT pass=` を出力。

### 手動ゲイン・ページ切替の保持・任意形式インポートとフォルダ記憶（v0.16.1）

* **手動ゲイン**：「ラウドネス条件…」で「手動ゲイン（自動一致より優先）」を有効にして dB を入力すると、そのゲインで
  インポートします（目標値・許容範囲は使わず、最大ブースト／最大カットとピーク上限のみ適用。結果は状態行・ログ・
  「最近のインポート確認」に `手動 +3.00 dB` のように表示）。ini の `loud_manual` / `loud_manual_db` に保存。
* **ページ切替で編集を失わない**：`PSPSND` / `PSPBGM` / 其他の各ページが保留編集・スクロール位置・選択行・適用マークを
  個別に保持。未保存の変更がある場合は切替時に確認します（保存して mod ファイルへ書き出して続行／保存せずメモリに
  残して続行／キャンセル）。其他フォルダを開いても PSPSND/PSPBGM の保留編集は消えません。「変更を破棄」は現在の
  ページだけに作用します（PSPSND は元ファイルを再読み込み）。
* **PSPSND のインポートが任意の音声に対応**（WAV / MP3 / FLAC / MP4(M4A) / OGG / WMA / AIFF / AAC / AT3 / AT9）：
  WAV 以外は読み込みウィンドウで一時 16-bit WAV にデコードしてから取り込みます（MP4/AAC 48 kHz、FLAC 96 kHz で確認）。
* **同梱の `PSPBGM.BIN` から選曲**：`PSPSND.BIN` と同じフォルダに `PSPBGM.BIN` がある場合、インポート前にそこから
  曲を選ぶか確認します（曲名・周波数・長さ・ループの一覧）。
* **其他ページの再生を修正**（MP3/FLAC/MP4 を読み込みウィンドウ付きでデコード、失敗はログとメッセージ）；**各ダイアログが
  前回のフォルダを記憶**（`dir_open` / `dir_other` / `dir_import` / `dir_export` / `dir_save`）。スナップショットは
  其他フォルダ・ページ／行・ラウドネスとメーター設定・各フォルダも保存／復元します（`audio.other_dir`、`other.root`、
  `other.dirs`）。
* ヘッドレス検証：`--v17test <PSPSND.BIN> [追加音声]`、`--playtest <ファイル> <bmp>`。

### ラウドネス一致・レベルメーター・スナップショット（v0.16.0）

* ラウドネス条件は exe と同じフォルダの ini（`loud_enabled`、`loud_use_peak`、`loud_target_db`、`loud_tolerance_db`、
  `loud_max_boost_db`、`loud_max_cut_db`、`loud_ceiling`、`loud_ceiling_db`、`loud_snd_replace`、`loud_snd_append`、
  `loud_bgm_replace`、`loud_bgm_append`）に保存されます。測定と適用は `src/loudness.{hpp,cpp}` の `loudness_apply()` が行い、
  16 bit インターリーブ PCM のピーク／RMS を測り、ゲインを `[max_cut, max_boost]` に収め、ピークを上限以下に保ち、適用した
  ゲインを返します。ステータス行には ` · ラウドネス +3.20 dB`（範囲内なら ` · ラウドネスは許容範囲内`）が付き、ログに詳細が残ります。
* スナップショットは素の JSON（`src/json.hpp`、依存なしの JSON + base64 ヘルパー）で、exe の隣の `snapshots\` に 1 ファイルずつ
  保存されます。復元には元の音声ファイルが必要です（ディスク上の BIN は変更しません）。復元時はベースを再読み込みして保留内容を
  再適用します。
* ヘッドレス検証：`--loudtest <ファイル>`、`--snaptest <ファイル>`、`--playtest <ファイル> <bmp>`、`--loudshot <ファイル> <bmp>`、
  `--snapshot <ファイル> <bmp>`。

## ベースファイル（元の BIN）

未変更の市販コンテナを **Release のアセット**として公開しています。半分編集したファイルからでは
なく、きれいなベースから始められます（同じサンプルを何度も再エンコードすると少しずつ劣化します）：

<https://github.com/ArmorXzz/IndexPSPAudioEditor/releases/latest>

合法に所有しているゲームのコピーと組み合わせてのみ使用してください。中身は音声コンテナだけで、
コードは含みません。

## キュー名（DAT12）

ゲームは各サウンドの可読名を **DAT12**（`DAT.BIN` のスロット 12、3013 文字列
＋ 41 件の BGM 名表）に格納しています。エディタはこの表を内蔵しているため、
各行に実名が表示されます：

```
indexpspaudio PSPSND.BIN list --seg 0
  #0  off=0       rate=22050  size=528     0.04s  SE_SYS_CMN_CURSOR
  #2  off=528     rate=16000  size=12224   1.34s  SE_SYS_CMN_OK
indexpspaudio PSPSND.BIN sndnames --q BTLSPC      # 49 件ヒット
indexpspaudio PSPBGM.BIN sndnames --bgm           # BGM_INDEX_TITLE ...
```

- **3013 件の名前はデコード後のサンプルと同じ順序ではありません**。名前はエンジンと
  同じ手順で解決します：DAT12 が名前、**DAT10** が cue レコード（`u16 section_id` は
  1 始まり、`u16 kind`、`u16 note`）を与え、対象セクションの **PPTN プログラム表**
  （`note_lo <= note <= note_hi` → PPVA レコード番号）でサンプルを特定します。
  `kind == 1`（ボイス）では `note` がそのままレコード番号です。同じ note に複数の
  プログラムが一致する場合、エンジンは**すべて**再生するため、エディタと `sndnames` も
  すべての一致を返します（レコード番号は絶対番号）。PPVA ヘッダーの `+0x10` は記録の
  開始番号です（製品版では 4 セクションが 1、その他は 0）。
- 製品版ファイルでの結果：**2984 件が対応**、空レコードは 0 件、29 件は解決不可
  （28 件は音程が範囲外、1 件は section id が不正）。2779 個の異なるサンプルに名前が付き、
  22 個は複数の cue で共有（`A / B / C` と表示）、144 個は名前なし（一覧では空欄、`list` では `-`）です。
- 41 件の BGM 名表は 40 本の PSPBGM トラックと **1:1** に対応します。
- `sndnames --q <文字列>` は両方の表を検索し、`--limit N` で件数を制限します。
- 中国語訳・対応表・形式の説明は [docs/DAT12.md](docs/DAT12.md) と
  `docs/dat12/*.csv` にあります。

## その他の形式

**その他** はメインウィンドウの 3 番目のタブです（PSPSND / PSPBGM と並びます）。
このページの `開く…` はフォルダーを選択するダイアログを開きます（コマンドラインで
ディレクトリを渡すこともできます: `indexpspaudio-gui.exe "D:\music\se"`）。
再帰的に走査し、名前・形式・サンプリングレート・チャンネル・ビット深度・長さを一覧表示します。

ダブルクリックまたは `再生` で試聴できます。WAV と YuzuSoft 形式の `.vaw`
（64 バイトの ASCII ヘッダー + 完全な RIFF/WAVE）はそのまま取り出し、それ以外は
同梱の FFmpeg（26 個のデマルチプレクサ: OGG / MP3 / FLAC / M4A/AAC / WMA / AIFF /
AU / CAF / ADX / VAG / HCA / TTA / APE / WV / DSF / 生 PS-ADPCM など）でデコードします。
`WAV を書き出し…` は通常の WAV として保存し、元ファイルは変更しません。

選択したフォルダーにサブフォルダーがある場合、一覧の上に**ブランチタブ**が並びます。
先頭は `← 親フォルダー`、以降は各サブフォルダーのボタンで、`SDB\vaw`（`se/`、`sys/`）の
ような効果音バンクをダイアログを開き直さずに行き来できます。`開く…` は従来の
フォルダーツリーのダイアログを使います。

一覧に出るのは音声だけです。MP3 判定は実在する MPEG フレームヘッダー（バージョン・
レイヤー・ビットレート・サンプリングレートの各インデックスが有効）と、1 フレーム後に
2 つ目の同期語があることを要求します。マジックで判定できない場合にだけ拡張子の拒否リスト
（`.txt` / `.log` / `.ini` / 画像 / 実行ファイル / アーカイブ …）を使うため、UTF-16 の
テキストが MP3 として並ぶことはもうありません。

次の 2 つのラッパーにも対応しています。

* **`.vpk`**（`SDB\cdvaw\aa.vpk` など）— レターヘッド付き Ogg Vorbis の連結です。各レコードは
  108 バイトのヘッダー（64 バイトの ASCII `IF PACKTYPE==2 …` と、`data` サイズが
  デコード後のサイズになっている 44 バイトの**偽** RIFF）＋完全な Ogg ストリームで、
  1 レコードが 1 行（`aa.vpk#1`）になり、再生時はそのストリームだけを切り出します。
  『狂之血』の 3 パックは 856 + 501 + 401 = **1,758 トラック**です。
* **`.wgq`** — 64 バイトのレターヘッド（`"OGG "`）＋ Ogg ストリーム。長さは最後の
  ページから読むため、走査でデコードは行いません。

このページは読み取り専用です（再構築するコンテナーがないため、メモ・マーク・適用・保存は非表示）。

![その他の形式ページ](docs/img/gui_other_ja.png)

## 動作要件

- ランタイム依存なし：PSPSND の編集、PSPBGM の試聴、WAV 書き出し、ループ点編集、コンテナ再構築は
  クリーンな環境でそのまま動きます — ATRAC3plus デコーダは両方の exe に埋め込まれています。
- 任意：PSPBGM の「WAV から置換」には Sony の `at3tool.exe`。内蔵デコーダの代わりに自前の
  `ffmpeg.exe` も使えます（`--decoder <パス>`、または試聴ダイアログで一度選ぶと ini に
  `decoder=<パス>` として記憶）。

## フォント

UI は中国語と英語に **OPPO Sans 4.0**、日本語には標準の日本語システムフォント
（**Yu Gothic UI** → *Meiryo UI* → *MS Gothic* の順にフォールバック）を使い、CJK の字形が各言語に
合うようにしています。

OPPO Sans のライセンス条件に従い、`OPPO Sans 4.0` は**未改変**のまま `fonts/` にライセンス告知と
ともに同梱しています。エディタは実行時に `AddFontResourceExW(FR_PRIVATE)` で私的に読み込むだけで、
改変・インスタンス化・サブセット化は行いません。フォントファイルが無い場合は
`Microsoft YaHei UI`（中国語）/ `Segoe UI`（英語）へフォールバックし、ログに記録します。

本ソフトウェアは OPPO Sans を使用しています。Copyright © OPPO. All rights reserved.
詳細は `fonts/OPPO Sans 4.0 License Notice.txt` を参照してください。

## ビルド

```bat
:: MinGW-w64（w64devkit）— build\indexpspaudio.exe と build\indexpspaudio-gui.exe を生成
build_mingw.bat

:: または MSVC
build_msvc.bat

:: または CMake
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release
```

## コマンドライン

```
indexpspaudio check  PSPSND.BIN
indexpspaudio list   PSPSND.BIN
indexpspaudio dump   PSPSND.BIN --seg 5 --idx 1 -o out.wav
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav -o mod.BIN      :: 長さが違えば再構築
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav --same -o mod.BIN :: その場のみ
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --wav in.wav --keep-rate -o mod.BIN  :: WAV 自身のレートを保存
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --rate 32000 -o mod.BIN              :: レートだけ変更（--wav/--silence なし）
indexpspaudio repl   PSPSND.BIN --seg 5 --idx 1 --silence -o mod.BIN
indexpspaudio rebuild PSPSND.BIN -o canon.BIN        :: 正規化して再配置（編集なし）
indexpspaudio vag    PSPSND.BIN --seg 5 --idx 1 -o sample.vag
indexpspaudio diag   PSPSND.BIN                      :: 開けないときの診断

indexpspaudio info       PSPBGM.BIN                  :: コンテナ種別 + トラック数
indexpspaudio bgmlist    PSPBGM.BIN [--json]         :: トラックごとの周波数／サンプル数／ループ点
indexpspaudio bgmcheck   PSPBGM.BIN
indexpspaudio bgmextract PSPBGM.BIN --idx 15 -o t15.at3
indexpspaudio bgmwav     PSPBGM.BIN --idx 15 -o t15.wav [--decoder ffmpeg.exe|at3tool.exe]
indexpspaudio bgmloop    PSPBGM.BIN --idx 15 --start 26473 --end 202871 -o mod.BIN
indexpspaudio bgmreplace PSPBGM.BIN --idx 15 --at3 new.at3 -o mod.BIN
indexpspaudio bgmreplace PSPBGM.BIN --idx 15 --wav in.wav --loop 26473 202871 -o mod.BIN
indexpspaudio bgmencode  --wav in.wav --loop 0 132299 --at3tool at3tool.exe -o out.at3
indexpspaudio bgmrebuild PSPBGM.BIN -o canon.BIN

indexpspaudio notes      PSPSND.BIN                  :: このコンテナのメモ一覧
indexpspaudio note-set   PSPSND.BIN 5 1 "メニュー音"
indexpspaudio note-get   PSPSND.BIN 5 1
```

GUI：`indexpspaudio-gui.exe` を実行。*置換* は保留、*適用* は緑で印、*保存して書き出し* で索引を
1 回だけ再構築して書き込み、*元に戻す*（行単位）または *編集を破棄*（全体）で取り消します。

## 検証済みの数値

| 項目 | 値 |
|---|---|
| 実物の `PSPSND.BIN` | 149,792,768 バイト |
| セクション / サンプル / 問題 | **2124 / 2923 / 0** |
| `seg 5 #1` | 22,045 Hz、38,064 バイト → **66,612 サンプル** |
| `dump` の WAV | 133,268 バイト、ビルド間でバイト単位に同一 |
| 正規化 `rebuild` | 2923/2923 サンプルがバイト単位で同一、冪等 |
| 2 倍長の置換 | 変化は 1 サンプルのみ、2922 はそのまま、`check` もクリーン |
| 実音声の取り込み | 44.1 kHz ステレオ → 22.045 kHz PS-ADPCM、元に対して **14.0 dB** SNR |
| 符号化→復号の往復 SNR | 固定予測 21.2 dB、フレームごと探索で **46.9 dB** |
| ループするサンプル | 2923 中 10（残りはすべて `0x07` 終端） |
| 実物の `PSPBGM.BIN` | 22,953,984 バイト、**40 トラック**、`bgmcheck` クリーン |
| PSPBGM の再パック | 未編集なら元ファイルと**バイト単位で同一** |
| PSPBGM のループ編集 | 差分はループ 2 フィールドのみ、隣接トラックとサイズは不変 |
| コア + BGM テスト | `test_core` 全緑、`bgm_test` **70 項目 / 0 失敗**（実 `PSPBGM.BIN`。ファイル無しでは 33 項目） |

## 形式のメモ

- ヘッダ `0x14` バイト LE：`count / chunk(2048) / scale(64) / shift(15) / mask(0x7FFF)`
- 表は `0x14`、`count * u32`、`セクション開始 = (entry >> 15) * 2048`
- セクション：32 バイトの前置き、`+0x20` が `PPHD`（56 B）、`+0x14`→`PPTN`、`+0x18`→`PPVA`
- `PPVA`：`+0x04` 長さ、`+0x08` = 16（レコード長）、`+0x10` メタ `(0, last, -1, -1)`、
  `+0x20` から `(last+1)` 個の 16 バイトレコード `(off, rate, size, -1)`
- **音声ベース = セクション開始 + (content_len − max(off+size))**。`content_len` は表エントリの下位
  × 64。全 **2124** セクションで検証済みで、ベースは常に 16 バイト境界に揃います。各レコードの
  `off/size` は 16 の倍数なので、再構築時はレコード表と音声の間（0〜63 バイト）を詰めて
  `content_len` を 64 の倍数にしつつ `content_len − maxend == audio_off` を保てます。これが
  `rebuild` のバイト冪等性と、未編集サンプルが壊れない理由です。
- 音声 = 生の PS-ADPCM：16 バイト = ヘッダ（shift/filter）+ フラグ + 14 バイト = 28 サンプル
- サンプルの音声の後ろに終端フレーム `00 07` + 14 × `0x77` があります。これは決してデコードされず
  （フルスケールのノイズになります）、書き込み時に再生成されます

### PSPBGM の形式メモ

- ヘッダ `0x14` バイト LE：`count / chunk(2048) / scale(16) / shift(18) / mask(0x3FFFF)`；
  `メンバー位置 = (entry >> 18) * 2048`、`メンバー容量 = (entry & 0x3FFFF) * 16`
- 各メンバーは完全な RIFF/WAVE：`fmt `（52 B、`0xFFFE` 拡張、GUID
  `{E923AABF-CB58-4471-A119-FFFA01E4CE62}` = ATRAC3plus、block align 744 = 2048 サンプル）→
  `fact` → `smpl` → `data`
- `fact` = `(総サンプル数, bias)`。`smpl` のループ区間は**閉区間 (start, end)** で、*デコード後の
  座標*です：`start = 音楽開始 + bias`、`end = 音楽終了 + bias`。したがって
  **`音楽座標 = smpl − fact[1]`**。bias は Sony のエンコーダが書き込む値で、エンコードごとに異なります
  （本作の実測で 2048〜4042）。読むときは引き、書くときは足します
- 11 / 14 / 16 は `smpl` を持たず 1 回再生、他はループ。15/29/30/35–39 は同じ曲、12 ≡ 13、25 ≡ 34
- レイアウト規則（40 トラックすべてで厳密に成立）：先頭スロットは `align2048(0x14 + 4*(count+1))`、
  次のスロットは `align2048(off + align16(riff_size+8))`、ファイル長は
  `align2048(最終スロットの off + cap)`。これが未編集の再構築をバイト単位で同一にします

### サンプリングレート: 低い音源を高い音源に差し替えられるか

レートはサンプル単位（PSPSND の `PPVA` エントリー）とトラック単位（PSPBGM の RIFF `fmt`）で
保存されるため、コンテナ自体に制限はありません。制限はハードウェアとコーデック側です。

| コンテナ | レートは自由に保存できるか | 実測 |
|---|---|---|
| PSPSND | 可能（サンプルごとの `u32`） | 44,100 / 96,000 Hz とも再構築成功（`problems 0`）、他のサンプルはバイト単位で不変 |
| PSPBGM | 可能（トラックごとの RIFF `fmt`） | `at3tool` は**常に** 44,100 Hz を出力（96 kHz 入力 → 44,100 Hz / 66,150 フレーム = 1.5 秒）。つまり再サンプリング |

実用上は 16 kHz / 22 kHz / 26 kHz の効果音を **44.1 kHz** に上げるのが本物の改善で、
`--keep-rate` で可能です。**44.1 kHz を超える**と PSP では効果がありません（PSP の音声出力は
44.1 kHz まで）。PSPBGM は ATRAC3+ なので 44.1 kHz 固定です。

## 既知の制限

1. セクション 2 と 4 には `off + size` がセクション末尾をわずかに超えるレコードがあり、除外しています
2. `frame[1] == 7` はストリームの途中にも現れます（通常の VAG と違います）。そのため復号は終端
   フレームの直前でのみ止まり、途中のフラグでは止まりません
3. ADPCM の丸めは MFAudio と最大 1 LSB 異なります（MFAudio は浮動小数点 + 0.5）
4. `check` はサンプルを*レコード*として数えるため、GUI の行数はレコード数と同じです
5. 再エンコードは非可逆です。同じサンプルを繰り返すたびに少しずつ劣化するので、元の BIN
   （*ベースファイル* 参照）を保管し、そこから編集し直してください
6. 内蔵の ATRAC3plus デコーダは FFmpeg 7.1（LGPL-2.1-or-later）で、別プロセスとして動作します。
   `at3tool.exe` は**同梱していません**（Sony のツールは再配布できません）
7. `fact[1]`（ループのバイアス）は Sony のエンコーダ内部で生成されます。エディタは読むだけで
   `音楽 = smpl − bias` を適用します。置換した AT3 は自身のバイアスを伴って入ります

初期の Python プロトタイプは `python-legacy` ブランチにあります（エディタでは使いません）。

## サードパーティ

| コンポーネント | バージョン | ライセンス | 用途 |
| --- | --- | --- | --- |
| OPPO Sans 4.0 | 4.0 | OPPO Sans ライセンス（未改変で同梱、`fonts/` 参照） | 中国語・英語の UI フォント |
| Yu Gothic UI / Meiryo UI / MS Gothic | システム | Microsoft | 日本語の UI フォント（システムフォント、同梱せず） |
| FFmpeg（`at3dec.exe` として） | 7.1 | LGPL-2.1-or-later | ATRAC3plus デコーダ、リソースとして埋め込み |

FFmpeg は最小構成（`--disable-everything` に `atrac3p` デコーダ、`wav` デマルチプレクサ、`file`
プロトコル、`swresample` のみ）で、**別プロセス**として動くため、エディタは MIT のまま、FFmpeg は
差し替え可能です。LGPL 第 6 条は「対応ソースの場所の明示 + 正確なビルド手順
（`tools/build_at3dec.sh`）の提供」で満たしています。ライセンス全文は
`licenses/FFMPEG_LGPLv2.1.txt` に同梱。FFmpeg のソースは
<https://ffmpeg.org/download.html> から入手できます。FFmpeg 自体は未改変です。

## 謝辞

形式は `MFAudio.exe`（UPX 展開済み、デコーダは `0x402110`）、`PSound.exe`、そして
`at3tool.exe`（SCEI ATRAC3plus Codec Tool 2.0.0.0）と突き合わせて検証しました。特に ATRAC3plus の
ループ／バイアスの挙動についてお世話になっています。

## 新しい項目の追加

行を選び、「サンプルレート」ドロップダウンで「元のレートと同じ」（追加時は WAV 自身のレートを使用）か
「カスタム」を選んで目標レートを入力し、**WAV を追加…** を押します。

* PSPSND — 新しいサンプルを PS-ADPCM で符号化し、選択行のセクション末尾に追加します。
* PSPBGM — 目標レートへリサンプルした後 `at3tool` で ATRAC3+ に符号化し、新しい
  トラックとして追加します。

追加した項目は既定で 1 回再生です。新しい行を選んで **A/B ループ点…** からループを設定してください。

追加した項目はメモリ上だけに存在し、**保存して書き出し…** を押したときに一度だけ
索引を再構築して BIN を書き出します。
