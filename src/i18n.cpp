#include "i18n.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

namespace ipsnd {
namespace {

// Column order: zh-Hans, en, ja.
const wchar_t* kZh[] = {
    L"打开 PSPSND…",
    L"试听",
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
    L"时长(s)",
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
};

const wchar_t* kEn[] = {
    L"Open PSPSND…",
    L"Preview",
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
};

const wchar_t* kJa[] = {
    L"PSPSND を開く…",
    L"試聴",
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
    L"長さ(s)",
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
};

static_assert(sizeof(kZh) / sizeof(kZh[0]) == S_COUNT, "zh table size");
static_assert(sizeof(kEn) / sizeof(kEn[0]) == S_COUNT, "en table size");
static_assert(sizeof(kJa) / sizeof(kJa[0]) == S_COUNT, "ja table size");

Lang g_lang = LANG_ZH;

std::string ini_path(const char* exePath) {
    std::string p = exePath ? exePath : "";
    size_t slash = p.find_last_of("\\/");
    if (slash != std::string::npos) p.erase(slash + 1);
    p += "IndexPSPSNDEditor.ini";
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

void load_pref(const char* exePath) {
    std::string path = ini_path(exePath);
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "rb") != 0 || !f) {
        set_lang(detect_lang());
        return;
    }
    char line[256];
    Lang found = detect_lang();
    bool have = false;
    while (fgets(line, sizeof line, f)) {
        std::string s = trim(line);
        if (s.rfind("lang=", 0) == 0) {
            found = lang_from_code(s.c_str() + 5);
            have = true;
        }
    }
    fclose(f);
    set_lang(have ? found : detect_lang());
}

void save_pref(const char* exePath) {
    std::string path = ini_path(exePath);
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "wb") != 0 || !f) return;
    std::fprintf(f, "lang=%s\n", lang_code(g_lang));
    fclose(f);
}

}  // namespace ipsnd
