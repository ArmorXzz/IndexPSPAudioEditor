#include <map>
#include "i18n.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace ipsaudio {
namespace {

// Column order: zh-Hans, en, ja.
const wchar_t* kZh[] = {
    L"打开…",
    L"播放",
    L"停止",
    L"导出 WAV…",
    L"替换 WAV…",
    L"另存为…",
    L"日志",
    L"允许变长（重建索引）",
    L"序",
    L"段",
    L"#",
    L"采样率",
    L"字节",
    L"时长",
    L"所有文件 (*.*)",
    L"PSPSND (*.BIN;*.PSPSND;*.SND)",
    L"WAV (*.wav)",
    L"BIN (*.BIN)",
    L"打开失败",
    L"\n\n日志：",
    L"导出失败",
    L"替换失败",
    L"重建失败",
    L"无法写入输出文件",
    L"保存失败",
    L"提示",
    L"先在列表里选一条样本。",
    L"%ls%ls   段 %d   样本 %d",
    L"（裸单段，按内容识别）",
    L"段 %d   样本 %d   问题 %d",
    L"试听：段 %d  #%d   %u Hz   %.2f 秒",
    L"已导出 %zu 个样本 → %ls",
    L"已替换：写入 %zu 字节（等长）",
    L"已替换并重建索引：写入 %zu 字节 → %ls（%zu 字节，需重新打开）",
    L"已另存为 %ls",
    L"未打开文件",
    L"语言",
    L"应用并保存…",
    L"放弃修改",
    L"状态",
    L"●",
    L"应用失败",
    L"当前没有待应用的修改。",
    L"已暂存：段 %d  #%d   %u Hz %u ch %u bit → %u Hz   %zu → %zu 帧   %zu 字节（原 %u）",
    L"已暂存 %d 处修改，尚未写入文件。全部改完后点“应用并保存…”统一重建索引。",
    L"已应用 %d 处修改 → %ls（%zu 字节）",
    L"确认",
    L"确定放弃这 %d 处修改？",
    L"已放弃 %d 处修改",
    L"已载入 %zu 字节，可开始替换。",
    L"备注",
    L"保存备注",
    L"选中一行后可在下方编辑备注（写在同名 .notes.txt 里，随文件一起带走）",
    L"备注",
    L"轨",
    L"采样数",
    L"循环起点",
    L"循环时长",
    L"循环起点：",
    L"循环终点：",
    L"保存循环",
    L"导出 AT3…",
    L"导出 WAV…",
    L"音效 (PSPSND)",
    L"音乐 (PSPBGM)",
    L"PSPSND 音效容器",
    L"PSPBGM 音乐容器",
    L"共 %d 轨",
    L"循环点已保存：%d .. %d",
    L"循环点无效：起点不得大于终点，且终点必须小于总采样数 %d",
    L"备注已保存：%s",
    L"已暂存：轨 %d  %zu → %zu 字节（原 %u）",
    L"循环点设置失败",
    L"音乐操作失败",
    L"找不到 ffmpeg.exe（试听／导出 WAV 需要）：放到程序目录，或用 --ffmpeg 指定",
    L"正在播放：轨 %d  %u Hz  %.2f 秒",
    L"请先打开一个 PSPBGM.BIN",
    L"AT3 / AT9",
    L"共 %d 轨；选中一行后可编辑备注与循环点（循环点用音乐坐标，与 at3tool -loop 相同）",
    L"替换音频…",
    L"找不到 AT3 解码器",
    L"选择 ffmpeg.exe 或 at3tool.exe",
    L"已记住解码器：%s",
    L"播放失败（无可用的音频设备）",
    L"前奏",
    L"循环终点",
    L"起点/终点可填采样数、秒或 0:01.714",
    L"循环点已暂存：%ls − %ls（应用并保存后写入文件）",
    L"前奏 %ls（%ls 秒 / %u 采样）· 循环时长 %ls（%ls 秒 / %u 采样）",
    L"遵循循环点播放",
    L"循环播放（按采样循环点）",
    L"无循环点（%u 采样，单次播放）· 点「A/B 循环点…」设置循环",
    L"已取消循环（改为单次播放）",
    L"暂停",
    L"继续",
    L"循环点模式（在进度条上点 A，再点 B）",
    L"A 点：%ls　再点一次设置 B 点",
    L"循环区间：%ls − %ls（点“保存循环”生效）",
    L"已用 at3tool 编码为 ATRAC3+（%u 帧，%zu 字节）",
    L"PSPSND",
    L"PSPBGM",
    L"操作",
    L"还原",
    L"保存并导出…",
    L"已应用 %d 项（尚未保存，序号为绿色）",
    L"已保存：%ls（%zu 字节）",
    L"已还原：%ls",
    L"颜色标记",
    L"清除标记",
    L"待更改",
    L"待探明",
    L"有意思",
    L"追加 WAV…",
    L"采样率",
    L"已追加新条目：段 %d #%d（%u Hz，%zu 字节）",
    L"追加失败",
    L"外部格式",
    L"名称",
    L"格式",
    L"声道",
    L"比特",
    L"已扫描 %d 个音频文件",
    L"    （外部格式：可选文件或文件夹，双击试听，导出 WAV 另存）",
    L"打开文件夹…",
    L"循环导出",
    L"按循环点循环导出（次数 0 = 只导出一次）",
    L"次数：",
    L"是否同时导出 AT3 文件？",
    L"已导出 WAV：%ls；同时导出 AT3：%ls",
    L"导出成功",
    L"已导出 WAV：\n%ls",
    L"已导出 AT3：\n%ls",
    L"已导出 WAV：\n%ls\n\n同时导出 AT3：\n%ls",
    L"已保存并导出：\n%ls（%zu 字节）",
    L"与原音频一致",
    L"自定义",
    L"采样率需在 4000–96000 Hz 之间",
    L"A/B 循环点…",
    L"A-B 循环点",
    L"A 点（循环起点）",
    L"B 点（循环终点）",
    L"在波形上拖动 A/B 手柄；点击波形定位播放位置；也可直接输入时间（采样数、秒或 0:01.714）。",
    L"▶ 试听 A-B",
    L"■ 停止",
    L"设 A = 当前位置",
    L"设 B = 当前位置",
    L"还原",
    L"清除循环（单次播放）",
    L"无循环点（单次播放）",
    L"无循环点（%u 采样，单次播放）",
    L"A 点必须早于 B 点（至少 2 帧）",
    L"超出音频范围：0 – %u 采样",
    L"循环点已暂存：%ls − %ls（应用并保存后写入文件）",
    L"已清除循环点（单次播放）—— 应用并保存后写入文件",
    L"无法解码波形（无可用解码器）：仍可输入 A/B 时间",
    L"%ls · %u Hz · %u 采样（%ls）",
    L"确定",
    L"取消",
    L"正在处理音频",
    L"正在读取源音频…",
    L"正在重采样…",
    L"正在编码 PS-ADPCM…",
    L"正在编码 ATRAC3+（at3tool）…",
    L"正在写入…",
    L"请稍候…",
    L"正在解码波形…",
};

const wchar_t* kEn[] = {
    L"Open…",
    L"Play",
    L"Stop",
    L"Export WAV…",
    L"Replace WAV…",
    L"Save as…",
    L"Log",
    L"Allow size change (rebuild index)",
    L"#",
    L"Seg",
    L"Idx",
    L"Rate",
    L"Bytes",
    L"Dur(s)",
    L"All files (*.*)",
    L"PSPSND (*.BIN;*.PSPSND;*.SND)",
    L"WAV (*.wav)",
    L"BIN (*.BIN)",
    L"Open failed",
    L"\n\nLog: ",
    L"Export failed",
    L"Replace failed",
    L"Rebuild failed",
    L"Cannot write the output file",
    L"Save failed",
    L"Hint",
    L"Select a sample in the list first.",
    L"%ls%ls   sections %d   samples %d",
    L" (raw single section, detected by content)",
    L"Sections %d   Samples %d   Problems %d",
    L"Playing: seg %d  #%d   %u Hz   %.2f s",
    L"Exported %zu sample(s) → %ls",
    L"Replaced in place: %zu bytes written (same length)",
    L"Replaced and index rebuilt: %zu bytes → %ls (%zu bytes, reopen required)",
    L"Saved as %ls",
    L"No file",
    L"Language",
    L"Apply and save…",
    L"Discard edits",
    L"State",
    L"●",
    L"Apply failed",
    L"There are no pending edits.",
    L"Staged: seg %d  #%d   %u Hz %u ch %u bit -> %u Hz   %zu -> %zu frames   %zu bytes (was %u)",
    L"%d edit(s) staged, nothing written yet. Use \"Apply and save…\" once when you are done.",
    L"Applied %d edit(s) -> %ls (%zu bytes)",
    L"Confirm",
    L"Discard all %d staged edit(s)?",
    L"Discarded %d edit(s)",
    L"Loaded %zu bytes, ready to replace.",
    L"Note",
    L"Save note",
    L"Select a row, then edit its note below (kept in a matching .notes.txt file)",
    L"Note",
    L"Track",
    L"Samples",
    L"Loop start",
    L"Loop length",
    L"Loop start:",
    L"Loop end:",
    L"Save loop",
    L"Export AT3...",
    L"Export WAV...",
    L"Sound (PSPSND)",
    L"Music (PSPBGM)",
    L"PSPSND sound container",
    L"PSPBGM music container",
    L"%d tracks",
    L"Loop point saved: %d .. %d",
    L"Invalid loop: start must not exceed end, and end must stay below %d samples",
    L"Note saved: %s",
    L"Staged: track %d  %zu -> %zu bytes (was %u)",
    L"Could not set the loop point",
    L"Music operation failed",
    L"ffmpeg.exe not found (needed for preview / WAV export): put it next to the exe or pass --ffmpeg",
    L"Playing: track %d  %u Hz  %.2f s",
    L"Open a PSPBGM.BIN first",
    L"AT3 / AT9",
    L"%d tracks; select one to edit its note and loop points (music coordinates, same as at3tool -loop)",
    L"Replace AT3...",
    L"ATRAC3+ decoder required",
    L"Select ffmpeg.exe or at3tool.exe",
    L"Decoder remembered: %s",
    L"Playback failed (no usable audio device)",
    L"Intro",
    L"Loop end",
    L"Start/end accept samples, seconds or 0:01.714",
    L"Loop staged: %ls - %ls (applied when you save)",
    L"Intro %ls (%ls s / %u samples) - loop length %ls (%ls s / %u samples)",
    L"Follow loop points",
    L"Loop at the sample's loop points",
    L"No loop points (%u samples, plays once) - click \"A/B loop...\" to set one",
    L"Loop removed (plays once)",
    L"Pause",
    L"Resume",
    L"Loop-point mode (click A, then B on the bar)",
    L"A: %ls  - click again to set B",
    L"Loop: %ls - %ls (press Save loop to apply)",
    L"Encoded with at3tool as ATRAC3+ (%u frames, %zu bytes)",
    L"PSPSND",
    L"PSPBGM",
    L"Action",
    L"Revert",
    L"Save and export…",
    L"Applied %d item(s) - not saved yet (green = applied)",
    L"Saved: %ls (%zu bytes)",
    L"Reverted: %ls",
    L"Colour mark",
    L"Clear mark",
    L"To change",
    L"To investigate",
    L"Interesting",
    L"Append WAV…",
    L"Rate",
    L"Added a new entry: segment %d #%d (%u Hz, %zu bytes)",
    L"Append failed",
    L"Other",
    L"Name",
    L"Format",
    L"Ch",
    L"Bits",
    L"%d audio file(s) scanned",
    L"    (Other formats: open a file or a folder; double-click to listen, export to WAV)",
    L"Open folder…",
    L"Loop export",
    L"Repeat the loop body while exporting (0 = export once)",
    L"Times:",
    L"Also export the AT3 file?",
    L"Exported WAV: %ls; also wrote AT3: %ls",
    L"Export complete",
    L"WAV exported:\n%ls",
    L"AT3 exported:\n%ls",
    L"WAV exported:\n%ls\n\nAT3 also written:\n%ls",
    L"Saved and exported:\n%ls (%zu bytes)",
    L"Same as original",
    L"Custom",
    L"Sample rate must be within 4000-96000 Hz",
    L"A/B loop…",
    L"A-B loop points",
    L"A (loop start)",
    L"B (loop end)",
    L"Drag the A/B handles on the waveform, click to seek; or type the times (samples, seconds or 0:01.714).",
    L"Play A-B",
    L"Stop",
    L"Set A = position",
    L"Set B = position",
    L"Reset",
    L"Clear loop (play once)",
    L"No loop (plays once)",
    L"No loop (%u samples, plays once)",
    L"A must come before B (at least 2 frames)",
    L"Out of range: 0 - %u samples",
    L"Loop staged: %ls - %ls (applied when you save)",
    L"Loop cleared (plays once) - applied when you save",
    L"Cannot decode the waveform (no decoder): you can still type A/B times",
    L"%ls - %u Hz - %u samples (%ls)",
    L"OK",
    L"Cancel",
    L"Working on the audio",
    L"Reading the source audio…",
    L"Resampling…",
    L"Encoding PS-ADPCM…",
    L"Encoding ATRAC3+ (at3tool)…",
    L"Writing…",
    L"Please wait…",
    L"Decoding the waveform…",
};

const wchar_t* kJa[] = {
    L"開く…",
    L"再生",
    L"停止",
    L"WAV 書出…",
    L"WAV 置換…",
    L"別名保存…",
    L"ログ",
    L"サイズ変更を許可（索引を再構築）",
    L"序",
    L"セグ",
    L"#",
    L"サンプリング",
    L"バイト",
    L"長さ",
    L"すべてのファイル (*.*)",
    L"PSPSND (*.BIN;*.PSPSND;*.SND)",
    L"WAV (*.wav)",
    L"BIN (*.BIN)",
    L"オープン失敗",
    L"\n\nログ: ",
    L"書き出し失敗",
    L"置換失敗",
    L"再構築失敗",
    L"出力ファイルに書き込めません",
    L"保存失敗",
    L"ヒント",
    L"先に一覧からサンプルを選んでください。",
    L"%ls%ls   セクション %d   サンプル %d",
    L"（生セクション・内容から判定）",
    L"セクション %d   サンプル %d   問題 %d",
    L"再生: セグ %d  #%d   %u Hz   %.2f 秒",
    L"%zu 個を書き出しました → %ls",
    L"置換しました: %zu バイト（同一長）",
    L"置換して索引を再構築: %zu バイト → %ls（%zu バイト・再オープンが必要）",
    L"%ls として保存しました",
    L"ファイル未読み込み",
    L"言語",
    L"適用して保存…",
    L"編集を破棄",
    L"状態",
    L"●",
    L"適用失敗",
    L"適用待ちの編集はありません。",
    L"保留中: セグ %d  #%d   %u Hz %u ch %u bit → %u Hz   %zu → %zu フレーム   %zu バイト（元 %u）",
    L"%d 件の編集を保留しています（未書き込み）。終わったら「適用して保存…」で索引を一度に再構築します。",
    L"%d 件を適用しました → %ls（%zu バイト）",
    L"確認",
    L"保留中の %d 件の編集を破棄しますか？",
    L"%d 件の編集を破棄しました",
    L"%zu バイトを読み込みました。置換を開始できます。",
    L"メモ",
    L"メモを保存",
    L"行を選んでから下の欄でメモを編集できます（同名の .notes.txt に保存されます）",
    L"メモ",
    L"トラック",
    L"サンプル数",
    L"ループ開始",
    L"ループ長",
    L"ループ開始：",
    L"ループ終了：",
    L"ループを保存",
    L"AT3 書出…",
    L"WAV 書出…",
    L"効果音 (PSPSND)",
    L"音楽 (PSPBGM)",
    L"PSPSND 効果音コンテナ",
    L"PSPBGM 音楽コンテナ",
    L"全 %d トラック",
    L"ループ位置を保存しました：%d .. %d",
    L"ループ位置が不正です：開始は終了以下、終了は全サンプル数 %d 未満である必要があります",
    L"メモを保存しました：%s",
    L"ステージ済み：トラック %d  %zu → %zu バイト（元 %u）",
    L"ループ位置を設定できません",
    L"音楽の操作に失敗しました",
    L"AT3 デコーダーが見つかりません：ffmpeg.exe か at3tool.exe を exe の隣に置くか、--decoder で指定してください",
    L"再生中：トラック %d  %u Hz  %.2f 秒",
    L"先に PSPBGM.BIN を開いてください",
    L"AT3 / AT9",
    L"全 %d トラック。行を選ぶとメモとループ位置を編集できます（ループは at3tool -loop と同じ音楽座標）",
    L"AT3 差し替え…",
    L"ATRAC3+ デコーダーが必要です",
    L"ffmpeg.exe または at3tool.exe を選択",
    L"デコーダーを保存しました：%s",
    L"再生に失敗しました（利用できる音声デバイスがありません）",
    L"イントロ",
    L"ループ終点",
    L"開始/終点はサンプル数・秒・0:01.714 で入力できます",
    L"ループ点を保留しました：%ls − %ls（保存時に書き込み）",
    L"イントロ %ls（%ls 秒 / %u サンプル）・ループ長 %ls（%ls 秒 / %u サンプル）",
    L"ループ位置に従って再生",
    L"ループ位置で繰り返す",
    L"ループなし（%u サンプル・1 回再生）— 「A/B ループ…」で設定",
    L"ループを解除しました（1 回再生）",
    L"一時停止",
    L"再開",
    L"ループ点モード（バー上で A、次に B）",
    L"A: %ls - もう一度クリックで B",
    L"ループ: %ls - %ls（「ループ保存」で確定）",
    L"at3tool で ATRAC3+ にエンコード（%u フレーム、%zu バイト）",
    L"PSPSND",
    L"PSPBGM",
    L"操作",
    L"元に戻す",
    L"保存して書き出し…",
    L"%d 件を適用しました（未保存・緑は適用済み）",
    L"保存しました：%ls（%zu バイト）",
    L"元に戻しました：%ls",
    L"カラーマーク",
    L"マークを消す",
    L"変更予定",
    L"調査予定",
    L"興味あり",
    L"WAV を追加…",
    L"サンプルレート",
    L"新しい項目を追加しました：セクション %d #%d（%u Hz、%zu バイト）",
    L"追加に失敗しました",
    L"その他",
    L"名前",
    L"形式",
    L"ch",
    L"bit",
    L"%d 個の音声ファイルを検出",
    L"    （その他形式：ファイルまたはフォルダーを開き、ダブルクリックで試聴、WAV で書き出し）",
    L"フォルダーを開く…",
    L"ループ書き出し",
    L"ループ区間を繰り返して書き出します（0 = 1 回だけ）",
    L"回数：",
    L"AT3 ファイルも一緒に書き出しますか？",
    L"WAV を書き出しました：%ls。AT3 も書き出しました：%ls",
    L"書き出し完了",
    L"WAV を書き出しました：\n%ls",
    L"AT3 を書き出しました：\n%ls",
    L"WAV を書き出しました：\n%ls\n\nAT3 も書き出しました：\n%ls",
    L"保存して書き出しました：\n%ls（%zu バイト）",
    L"元のレートと同じ",
    L"カスタム",
    L"サンプルレートは 4000～96000 Hz の範囲で指定してください",
    L"A/B ループ…",
    L"A-B ループポイント",
    L"A（ループ開始）",
    L"B（ループ終了）",
    L"波形上の A/B ハンドルをドラッグ、クリックで再生位置を移動。時刻は直接入力も可（サンプル数・秒・0:01.714）。",
    L"A-B を試聴",
    L"停止",
    L"A = 現在位置",
    L"B = 現在位置",
    L"リセット",
    L"ループ解除（1 回再生）",
    L"ループなし（1 回再生）",
    L"ループなし（%u サンプル、1 回再生）",
    L"A は B より前（最低 2 フレーム）",
    L"範囲外：0 ～ %u サンプル",
    L"ループ点を保留：%ls − %ls（保存時に反映）",
    L"ループを解除しました（1 回再生）— 保存時に反映",
    L"波形をデコードできません（デコーダなし）：A/B は手入力できます",
    L"%ls · %u Hz · %u サンプル（%ls）",
    L"OK",
    L"キャンセル",
    L"音声を処理中",
    L"元の音声を読み込み中…",
    L"リサンプリング中…",
    L"PS-ADPCM エンコード中…",
    L"ATRAC3+ エンコード中（at3tool）…",
    L"書き込み中…",
    L"お待ちください…",
    L"波形をデコード中…",
};

static_assert(sizeof(kZh) / sizeof(kZh[0]) == S_COUNT, "zh table size");
static_assert(sizeof(kEn) / sizeof(kEn[0]) == S_COUNT, "en table size");
static_assert(sizeof(kJa) / sizeof(kJa[0]) == S_COUNT, "ja table size");

Lang g_lang = LANG_ZH;

std::string ini_path(const char* exePath) {
    std::string p = exePath ? exePath : "";
    size_t slash = p.find_last_of("\\/");
    if (slash != std::string::npos) p.erase(slash + 1);
    p += "IndexPSPAudioEditor.ini";
    return p;
}

const char* lang_code(Lang l) {
    switch (l) {
        case LANG_EN: return "en";
        case LANG_JA: return "ja";
        default: return "zh";
    }
}

Lang lang_from_code(const char* s) {
    if (!s) return LANG_ZH;
    if (!_stricmp(s, "en")) return LANG_EN;
    if (!_stricmp(s, "ja") || !_stricmp(s, "jp")) return LANG_JA;
    if (!_stricmp(s, "zh") || !_stricmp(s, "zh-cn") || !_stricmp(s, "zh-hans")) return LANG_ZH;
    return LANG_ZH;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

}  // namespace

const wchar_t* T(StrId id) {
    if (id < 0 || id >= S_COUNT) return L"";
    switch (g_lang) {
        case LANG_EN: return kEn[id];
        case LANG_JA: return kJa[id];
        default: return kZh[id];
    }
}

Lang get_lang() { return g_lang; }
void set_lang(Lang lang) { g_lang = (lang >= LANG_ZH && lang <= LANG_JA) ? lang : LANG_ZH; }

Lang detect_lang() {
    LANGID lid = GetUserDefaultUILanguage();
    switch (PRIMARYLANGID(lid)) {
        case LANG_JAPANESE: return LANG_JA;
        case LANG_CHINESE: return LANG_ZH;
        case LANG_ENGLISH: return LANG_EN;
        default: return LANG_EN;  // everything else falls back to English
    }
}

namespace {

// The ini file holds simple key=value lines.  Keep it a map so extra keys (for
// example the ATRAC3+ decoder path) survive a language change.
void read_ini(const std::string& path, std::map<std::string, std::string>* out) {
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "rb") != 0 || !f) return;
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        const std::string s = trim(line);
        const std::size_t eq = s.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        (*out)[s.substr(0, eq)] = s.substr(eq + 1);
    }
    fclose(f);
}

void write_ini(const std::string& path, const std::map<std::string, std::string>& kv) {
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "wb") != 0 || !f) return;
    for (const auto& it : kv) std::fprintf(f, "%s=%s\n", it.first.c_str(), it.second.c_str());
    fclose(f);
}

}  // namespace

void load_pref(const char* exePath) {
    std::map<std::string, std::string> kv;
    read_ini(ini_path(exePath), &kv);
    const auto it = kv.find("lang");
    if (it != kv.end()) {
        set_lang(lang_from_code(it->second.c_str()));
    } else {
        set_lang(detect_lang());
    }
}

void save_pref(const char* exePath) {
    std::map<std::string, std::string> kv;
    read_ini(ini_path(exePath), &kv);
    kv["lang"] = lang_code(g_lang);
    write_ini(ini_path(exePath), kv);
}

std::string pref_get(const char* exePath, const char* key) {
    std::map<std::string, std::string> kv;
    read_ini(ini_path(exePath), &kv);
    const auto it = kv.find(key);
    return it == kv.end() ? std::string() : it->second;
}

void pref_set(const char* exePath, const char* key, const std::string& value) {
    std::map<std::string, std::string> kv;
    read_ini(ini_path(exePath), &kv);
    if (value.empty()) {
        kv.erase(key);
    } else {
        kv[key] = value;
    }
    write_ini(ini_path(exePath), kv);
}

}  // namespace ipsaudio
