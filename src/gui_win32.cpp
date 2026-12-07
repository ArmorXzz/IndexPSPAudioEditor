// IndexPSPAudioEditor - classic Win32 GUI for PSPSND (sound effects) and PSPBGM (music).
//
// Editing model for both containers: an edit never touches the container on disk
// immediately.  PSPSND replacements are converted (mono 16-bit, resampled to the
// original rate) and encoded to PS-ADPCM; PSPBGM loop points and track images are
// patched in memory.  A single "Apply and save" then rewrites the whole file and
// rebuilds the container index once, so no earlier edit can be broken by a later
// one and no partially-updated file is ever left on disk.
//
// Notes (user labels) live in a sidecar "<data>.notes.txt" next to the container,
// so they travel with the file and stay editable in any text editor.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <mmsystem.h>
#include <shellapi.h>

#include <cstring>
#include <string>
#include <vector>

#include "bgm.hpp"
#include "embedded.hpp"
#include "i18n.hpp"
#include "log.hpp"
#include "notes.hpp"
#include "audio_out.hpp"
#include "pspsnd.hpp"
#include "ui_font.hpp"

using ipsaudio::Lang;
using ipsaudio::Notes;
using ipsaudio::Psbgm;
using ipsaudio::Pspsnd;
using ipsaudio::Sample;
using ipsaudio::T;
using ipsaudio::log_path;
using ipsaudio::logf;

namespace {

enum Kind { KIND_NONE = 0, KIND_SND = 1, KIND_BGM = 2 };

HWND g_hwnd = nullptr;
HWND g_list = nullptr;
HWND g_status = nullptr;
HWND g_hint = nullptr;
HWND g_langBox = nullptr;
HWND g_noteEdit = nullptr;
HWND g_loopStartEdit = nullptr;
HWND g_loopEndEdit = nullptr;
HWND g_noteLabel = nullptr;
HWND g_loopStartLabel = nullptr;
HWND g_loopInfo = nullptr;
HWND g_loopEndLabel = nullptr;
HWND g_loopChk = nullptr;
bool g_loopPlay = true;   // "follow the loop points" checkbox

Kind g_kind = KIND_NONE;
Pspsnd g_ps;
Psbgm g_bg;
Notes g_notes;
std::vector<std::pair<int, int>> g_rows;  // (segment|track, sample index or -1)
std::vector<char> g_playBuf;              // must stay alive while playing
std::wstring g_playFile;                  // BGM preview file, deleted on exit
std::string g_exePath;
void applyKindLabels(HWND hwnd);   // per-container button labels
std::string exeDir();   // directory of the executable (for tool lookup)
ipsaudio::Psbgm::Decoder g_decoder;   // ATRAC3+ backend (ffmpeg or at3tool)

// The note currently shown in the edit box, so a selection change knows what to
// write back (and whether anything has to be written at all).
std::string g_selKind;
int g_selA = -1;
int g_selB = -1;
std::wstring g_selNote;

const int kLangComboId = 1009;
const int kNumColsMax = 9;
int g_numCols = 0;

int ids[] = {1001, 1002, 1003, 1004, 1012, 1005, 1010, 1011, 1008};

std::wstring widen(const std::string& s) { return ipsaudio::utf8_to_wide(s); }
std::string narrow(const std::wstring& w) { return ipsaudio::wide_to_utf8(w); }

void setStatus(const wchar_t* text) { SetWindowTextW(g_status, text); }

size_t pendingCount();
// "All files\0*.*\0...\0\0"
const wchar_t* filter_all() {
    static wchar_t buf[640];
    swprintf(buf, 640,
             L"%ls\0*.BIN;*.PSPSND;*.SND;*.bin\0%ls\0*.wav\0%ls\0*.at3;*.at9\0%ls\0*.*\0\0",
             T(ipsaudio::S_FILTER_ALL), T(ipsaudio::S_FILTER_WAV), T(ipsaudio::S_FILTER_AT3),
             T(ipsaudio::S_FILTER_BIN));
    return buf;
}



const wchar_t* filter_wav() {
    static wchar_t buf[128];
    swprintf(buf, 128, L"%ls\0*.wav\0\0", T(ipsaudio::S_FILTER_WAV));
    return buf;
}
const wchar_t* filter_bin() {
    static wchar_t buf[192];
    swprintf(buf, 192, L"%ls\0*.BIN\0\0", T(ipsaudio::S_FILTER_BIN));
    return buf;
}
const wchar_t* filter_at3() {
    static wchar_t buf[160];
    swprintf(buf, 160, L"%ls\0*.at3;*.at9;*.wav\0\0", T(ipsaudio::S_FILTER_AT3));
    return buf;
}

// Which container is this file?  Content sniffing only, the extension is ignored.
Kind sniff(const std::string& path) {
    std::vector<std::uint8_t> head;
    FILE* f = _wfopen(widen(path).c_str(), L"rb");
    if (!f) return KIND_NONE;
    head.resize(0x3000);
    const size_t got = fread(head.data(), 1, head.size(), f);
    fclose(f);
    head.resize(got);
    if (Psbgm::looks_like(head.data(), head.size())) return KIND_BGM;
    if (head.size() >= 0x14) {
        std::uint32_t chunk = 0, shift = 0;
        memcpy(&chunk, head.data() + 4, 4);
        memcpy(&shift, head.data() + 12, 4);
        if (chunk == 2048 && (shift == 15 || shift == 18)) return KIND_SND;
    }
    return KIND_NONE;
}

// Loop points are stored as sample indices; the UI shows them as m:ss.mmm and
// accepts samples, plain seconds, or m:ss.mmm on input.
std::wstring fmt_time(std::uint32_t samples, std::uint32_t rate) {
    if (rate == 0) return L"-";
    const std::uint32_t total_ms =
        (std::uint32_t)(((std::uint64_t)samples * 1000ull + rate / 2) / rate);
    wchar_t buf[32];
    swprintf(buf, 32, L"%u:%02u.%03u", total_ms / 60000u, (total_ms / 1000u) % 60u,
             total_ms % 1000u);
    return buf;
}

// Accepts "12345" (samples), "1.714" (seconds) or "0:01.714" (m:ss.mmm).
bool parse_span(const std::wstring& text, std::uint32_t rate, std::uint32_t* out) {
    std::wstring t = text;
    while (!t.empty() && (t.front() == L' ' || t.front() == L'\t')) t.erase(t.begin());
    while (!t.empty() && (t.back() == L' ' || t.back() == L'\t')) t.pop_back();
    if (t.empty() || rate == 0) return false;
    double sec = 0.0;
    if (t.find(L':') != std::wstring::npos) {
        std::wstring a = t.substr(0, t.find(L':'));
        std::wstring b = t.substr(t.find(L':') + 1);
        wchar_t* e = nullptr;
        const double mins = wcstod(a.c_str(), &e);
        if (e == a.c_str()) return false;
        const double secs = wcstod(b.c_str(), &e);
        if (e == b.c_str()) return false;
        sec = mins * 60.0 + secs;
    } else if (t.find(L'.') != std::wstring::npos) {
        wchar_t* e = nullptr;
        sec = wcstod(t.c_str(), &e);
        if (e == t.c_str()) return false;
    } else {
        wchar_t* e = nullptr;
        const long long v = wcstoll(t.c_str(), &e, 10);
        if (e == t.c_str() || v < 0) return false;
        *out = (std::uint32_t)v;
        return true;
    }
    if (sec < 0.0) return false;
    *out = (std::uint32_t)(sec * rate + 0.5);
    return true;
}

// Reads the WAV that the ATRAC3+ decoder wrote (16-bit PCM) keeping its channel
// count, so the music preview stays stereo instead of being down-mixed.
bool load_wav16(const std::wstring& path, ipsaudio::AudioClip* clip, std::string* err) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) {
        if (err) *err = "cannot open the decoded wav";
        return false;
    }
    std::vector<unsigned char> b;
    unsigned char tmp[65536];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0) b.insert(b.end(), tmp, tmp + n);
    fclose(f);
    if (b.size() < 44 || std::memcmp(&b[0], "RIFF", 4) != 0 || std::memcmp(&b[8], "WAVE", 4) != 0) {
        if (err) *err = "decoded file is not a RIFF/WAVE";
        return false;
    }
    size_t pos = 12;
    uint16_t channels = 0, bits = 0;
    uint32_t rate = 0;
    size_t data_off = 0, data_len = 0;
    while (pos + 8 <= b.size()) {
        uint32_t len;
        std::memcpy(&len, &b[pos + 4], 4);
        const char* id = (const char*)&b[pos];
        if (std::memcmp(id, "fmt ", 4) == 0 && pos + 8 + 16 <= b.size()) {
            uint16_t tag;
            std::memcpy(&tag, &b[pos + 8], 2);
            std::memcpy(&channels, &b[pos + 10], 2);
            std::memcpy(&rate, &b[pos + 12], 4);
            std::memcpy(&bits, &b[pos + 22], 2);
            if (tag != 1) {
                if (err) *err = "decoded wav is not integer PCM";
                return false;
            }
        } else if (std::memcmp(id, "data", 4) == 0) {
            data_off = pos + 8;
            data_len = len;
            if (data_off + data_len > b.size()) data_len = b.size() - data_off;
            break;
        }
        pos += 8 + len + (len & 1);
    }
    if (!channels || bits != 16 || !rate || !data_len) {
        if (err) *err = "decoded wav has no 16-bit PCM data";
        return false;
    }
    clip->rate = rate;
    clip->channels = channels;
    clip->frames = data_len / (2 * (size_t)channels);
    clip->pcm.resize(clip->frames * channels);
    std::memcpy(clip->pcm.data(), &b[data_off], clip->frames * channels * 2);
    return true;
}

void rebuildColumns() {
    while (ListView_DeleteColumn(g_list, 0)) {
    }
    if (g_kind == KIND_BGM) {
        const wchar_t* names[] = {T(ipsaudio::S_COL_ORD),      T(ipsaudio::S_COL_TRACK),
                                  T(ipsaudio::S_COL_RATE),     T(ipsaudio::S_COL_DUR),
                                  T(ipsaudio::S_COL_LOOP_START), T(ipsaudio::S_COL_LOOP_END),
                                  T(ipsaudio::S_COL_LOOP_BODY), T(ipsaudio::S_COL_NOTE),
                                  T(ipsaudio::S_COL_STATE)};
        const int widths[] = {52, 150, 78, 96, 112, 112, 100, 190, 40};
        g_numCols = 9;
        for (int i = 0; i < g_numCols; ++i) {
            LVCOLUMNW c{};
            c.mask = LVCF_TEXT | LVCF_WIDTH;
            c.pszText = (LPWSTR)names[i];
            c.cx = widths[i];
            ListView_InsertColumn(g_list, i, &c);
        }
        return;
    }
    const wchar_t* names[] = {T(ipsaudio::S_COL_ORD),        T(ipsaudio::S_COL_SEG),
                              T(ipsaudio::S_COL_IDX),        T(ipsaudio::S_COL_RATE),
                              T(ipsaudio::S_COL_BYTES),      T(ipsaudio::S_COL_DUR),
                              T(ipsaudio::S_COL_LOOP_START), T(ipsaudio::S_COL_LOOP_END),
                              T(ipsaudio::S_COL_NOTE),       T(ipsaudio::S_COL_STATE)};
    const int widths[] = {52, 58, 50, 88, 82, 76, 108, 108, 160, 40};
    g_numCols = 10;
    for (int i = 0; i < g_numCols; ++i) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = (LPWSTR)names[i];
        c.cx = widths[i];
        ListView_InsertColumn(g_list, i, &c);
    }
}

// Writes whatever is in the note box back to the sidecar for the previously
// selected row.  Called before the selection changes and before anything is
// applied, so no typed text is ever lost.
void flushNote() {
    if (g_selKind.empty() || g_selA < 0) return;
    wchar_t buf[1024] = L"";
    GetWindowTextW(g_noteEdit, buf, 1024);
    if (std::wstring(buf) == g_selNote) return;
    if (buf[0]) {
        g_notes.set(g_selKind.c_str(), g_selA, g_selB, buf);
    } else {
        g_notes.erase(g_selKind.c_str(), g_selA, g_selB);
    }
    g_selNote = buf;
    std::string err;
    if (!g_notes.save(g_selKind == "bgm" ? g_bg.path() : g_ps.path, &err)) {
        logf("notes: save failed: %s", err.c_str());
    }
}

void selectRow(int row) {
    const int cur = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
    if (cur == row) return;
    // Only one row selected at a time: clear then set.
    if (cur >= 0) {
        ListView_SetItemState(g_list, cur, 0, LVIS_SELECTED | LVIS_FOCUSED);
    }
    if (row >= 0 && row < (int)g_rows.size()) {
        ListView_SetItemState(g_list, row, LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(g_list, row, FALSE);
    }
}

void updateEditors(bool forceRow) {
    flushNote();
    g_selKind.clear();
    g_selA = g_selB = -1;
    g_selNote.clear();
    const int row = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
    const bool has = row >= 0 && row < (int)g_rows.size();
    if (has) {
        const int a = g_rows[row].first, b = g_rows[row].second;
        g_selKind = (g_kind == KIND_BGM) ? "bgm" : "pspsnd";
        g_selA = a;
        g_selB = b;
        g_selNote = g_notes.get(g_selKind.c_str(), a, b);
        SetWindowTextW(g_noteEdit, g_selNote.c_str());
    } else {
        SetWindowTextW(g_noteEdit, L"");
    }

    wchar_t s[32] = L"", e[32] = L"";
    bool loopEditable = false;
    std::wstring info;
    if (g_kind == KIND_BGM) {
        const ipsaudio::BgmTrack* t = has ? g_bg.track(g_rows[row].first) : nullptr;
        if (t && t->has_smpl) {
            loopEditable = true;
            const std::wstring cs = fmt_time(t->music_loop_start(), t->rate);
            const std::wstring ce = fmt_time(t->music_loop_end(), t->rate);
            wcscpy(s, cs.c_str());
            wcscpy(e, ce.c_str());
            const std::uint32_t body = t->music_loop_end() - t->music_loop_start() + 1;
            wchar_t buf[400];
            swprintf(buf, 400, T(ipsaudio::S_LOOP_INFO), cs.c_str(),
                     (unsigned)t->music_loop_start(), fmt_time(body, t->rate).c_str(),
                     (unsigned)body);
            info = buf;
        }
    } else if (g_kind == KIND_SND) {
        const Sample* sp = has ? g_ps.find(g_rows[row].first, g_rows[row].second) : nullptr;
        if (sp && sp->has_loop) {
            loopEditable = true;
            const std::wstring cs = fmt_time(sp->loop_start_sample(), sp->rate);
            const std::wstring ce = fmt_time(sp->loop_end_sample(), sp->rate);
            wcscpy(s, cs.c_str());
            wcscpy(e, ce.c_str());
            const std::uint32_t body = sp->loop_end_sample() - sp->loop_start_sample() + 1;
            wchar_t buf[400];
            swprintf(buf, 400, T(ipsaudio::S_LOOP_INFO), cs.c_str(),
                     (unsigned)sp->loop_start_sample(), fmt_time(body, sp->rate).c_str(),
                     (unsigned)body);
            info = buf;
        } else if (sp) {
            wchar_t buf[400];
            swprintf(buf, 400, T(ipsaudio::S_LOOP_INFO_SND), (unsigned)(sp->frames() * 28u));
            info = buf;
        }
    }
    if (g_loopInfo) {
        SetWindowTextW(g_loopInfo, info.c_str());
        ShowWindow(g_loopInfo, info.empty() ? SW_HIDE : SW_SHOW);
    }
    EnableWindow(g_loopStartEdit, loopEditable ? TRUE : FALSE);
    EnableWindow(g_loopEndEdit, loopEditable ? FALSE : FALSE);
    EnableWindow(g_loopEndEdit, loopEditable ? TRUE : FALSE);
    EnableWindow(GetDlgItem(g_hwnd, 1025), loopEditable ? TRUE : FALSE);
    SetWindowTextW(g_loopStartEdit, s);
    SetWindowTextW(g_loopEndEdit, e);
    (void)forceRow;
}


void fillList() {
    flushNote();
    ListView_DeleteAllItems(g_list);
    g_rows.clear();
    g_selKind.clear();
    g_selA = g_selB = -1;
    g_selNote.clear();
    rebuildColumns();

    if (g_kind == KIND_NONE) {
        setStatus(T(ipsaudio::S_NOFILE));
        SetWindowTextW(g_hint, L"");
        return;
    }
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);

    if (g_kind == KIND_SND) {
        int row = 0;
        for (const auto& sec : g_ps.sections) {
            for (const auto& s : sec.samples) {
                const bool st = g_ps.staged(s.seg, s.index);
                std::wstring ord = std::to_wstring(row + 1);
                if (st) ord = L"*" + ord;
                std::wstring seg = std::to_wstring(s.seg);
                std::wstring idx = std::to_wstring(s.index);
                std::wstring rate = std::to_wstring(s.rate);
                std::wstring bytes = std::to_wstring(s.size);
                const double nsamples =
                    s.has_loop ? (double)(s.loop_end_frame + 1) * 28.0 : s.frames() * 28.0;
                double dur = s.rate ? nsamples / s.rate : 0.0;
                wchar_t dbuf[32];
                swprintf(dbuf, 32, L"%.2f", dur);
                std::wstring note = g_notes.get("pspsnd", s.seg, s.index);
                std::wstring ls = L"-", le = L"-";
                if (s.has_loop) {
                    ls = fmt_time(s.loop_start_sample(), s.rate);
                    le = fmt_time(s.loop_end_sample(), s.rate);
                }
                LVITEMW it{};
                it.mask = LVIF_TEXT;
                it.iItem = row;
                it.pszText = &ord[0];
                int i = (int)SendMessageW(g_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
                ListView_SetItemText(g_list, i, 1, &seg[0]);
                ListView_SetItemText(g_list, i, 2, &idx[0]);
                ListView_SetItemText(g_list, i, 3, &rate[0]);
                ListView_SetItemText(g_list, i, 4, &bytes[0]);
                ListView_SetItemText(g_list, i, 5, dbuf);
                ListView_SetItemText(g_list, i, 6, &ls[0]);
                ListView_SetItemText(g_list, i, 7, &le[0]);
                ListView_SetItemText(g_list, i, 8, note.empty() ? (LPWSTR)L"" : &note[0]);
                if (st) ListView_SetItemText(g_list, i, 9, (LPWSTR)T(ipsaudio::S_ST_MARK));
                g_rows.emplace_back(s.seg, s.index);
                ++row;
            }
        }
    } else {
        const auto& tracks = g_bg.tracks();
        for (size_t row = 0; row < tracks.size(); ++row) {
            const ipsaudio::BgmTrack& t = tracks[row];
            const bool st = g_bg.staged(t.index);
            std::wstring ord = std::to_wstring(row + 1);
            if (st) ord = L"*" + ord;
            std::wstring trk = std::to_wstring(t.index);
            std::wstring rate = std::to_wstring(t.rate);
            std::wstring dur = fmt_time(t.total_samples, t.rate);
            std::wstring intro = L"-", lstart = L"-", lend = L"-", lbody = L"-";
            if (t.has_smpl) {
                intro = fmt_time(t.music_loop_start(), t.rate);
                lstart = fmt_time(t.music_loop_start(), t.rate);
                lend = fmt_time(t.music_loop_end(), t.rate);
                wchar_t b[32];
                swprintf(b, 32, L"%.3f", t.loop_seconds());
                lbody = b;
            }
            std::wstring note = g_notes.get("bgm", t.index, -1);
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = (int)row;
            it.pszText = &ord[0];
            int i = (int)SendMessageW(g_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
            ListView_SetItemText(g_list, i, 1, &trk[0]);
            ListView_SetItemText(g_list, i, 2, &rate[0]);
            ListView_SetItemText(g_list, i, 3, &dur[0]);
            ListView_SetItemText(g_list, i, 4, &lstart[0]);
            ListView_SetItemText(g_list, i, 5, &lend[0]);
            ListView_SetItemText(g_list, i, 6, &lbody[0]);
            ListView_SetItemText(g_list, i, 7, note.empty() ? (LPWSTR)L"" : &note[0]);
            if (st) ListView_SetItemText(g_list, i, 8, (LPWSTR)T(ipsaudio::S_ST_MARK));
            g_rows.emplace_back(t.index, -1);
        }
    }
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);

    wchar_t hint[700];
    if (g_kind == KIND_BGM) {
        swprintf(hint, 700, T(ipsaudio::S_NOTE_HINT_BGM), (int)g_bg.count());
    } else {
        swprintf(hint, 700, T(ipsaudio::S_NOTE_HINT), widen(g_ps.path).c_str());
    }
    SetWindowTextW(g_hint, hint);

    const size_t pend = pendingCount();
    wchar_t st[300];
    if (g_kind == KIND_BGM) {
        swprintf(st, 300, T(ipsaudio::S_ST_TRACKS), (int)g_bg.count());
    } else {
        auto rep = g_ps.check();
        swprintf(st, 300, T(ipsaudio::S_ST_MAIN), (int)rep.sections, (int)rep.samples,
                 (int)rep.problems.size());
    }
    if (pend) {
        wchar_t extra[256];
        swprintf(extra, 256, T(ipsaudio::S_ST_STAGED), (int)pend);
        std::wstring both = std::wstring(st) + L"    " + extra;
        setStatus(both.c_str());
    } else {
        setStatus(st);
    }
    updateEditors(true);
}

size_t pendingCount() {
    if (g_kind == KIND_BGM) return g_bg.pending();
    if (g_kind == KIND_SND) return g_ps.pending();
    return 0;
}

int rowHeight() { return ipsaudio::ui_font_height() + 10; }

void layout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int pad = 10, gap = 4;
    const int btnH = rowHeight() + 8;
    const int btnW = 104;
    int bx = pad;
    for (int id : ids) {
        HWND b = GetDlgItem(hwnd, id);
        if (!b || !IsWindowVisible(b)) continue;
        MoveWindow(b, bx, pad, btnW, btnH, TRUE);
        bx += btnW + gap;
    }
    MoveWindow(g_langBox, rc.right - pad - 118, pad + 3, 118, 220, TRUE);
    int row2 = pad + btnH + 6;
    const int chkW = 236;
    if (g_loopChk && IsWindowVisible(g_loopChk)) {
        MoveWindow(g_loopChk, rc.right - pad - chkW, row2 + 2, chkW, rowHeight(), TRUE);
        MoveWindow(g_hint, pad, row2 + 2, rc.right - 2 * pad - chkW - gap, rowHeight(), TRUE);
    } else {
        MoveWindow(g_hint, pad, row2 + 2, rc.right - 2 * pad, rowHeight(), TRUE);
    }
    if (g_loopInfo && IsWindowVisible(g_loopInfo)) {
        MoveWindow(g_loopInfo, pad, row2 + rowHeight() + 4, rc.right - 2 * pad, rowHeight(), TRUE);
    }

    int row3 = row2 + rowHeight() * 2 + 6;
    const int editH = rowHeight() + 6;
    int x = pad;
    MoveWindow(g_noteLabel, x, row3 + 4, 44, rowHeight(), TRUE);
    x += 46;
    int noteW = rc.right - pad - x - 104;
    if (g_kind != KIND_NONE) noteW = 300;
    MoveWindow(g_noteEdit, x, row3, noteW, editH, TRUE);
    x += noteW + gap;
    if (g_kind != KIND_NONE) {
        MoveWindow(g_loopStartLabel, x, row3 + 4, 76, rowHeight(), TRUE);
        x += 78;
        MoveWindow(g_loopStartEdit, x, row3, 88, editH, TRUE);
        x += 88 + gap;
        MoveWindow(g_loopEndLabel, x, row3 + 4, 76, rowHeight(), TRUE);
        x += 78;
        MoveWindow(g_loopEndEdit, x, row3, 88, editH, TRUE);
        x += 88 + gap;
        HWND saveLoop = GetDlgItem(hwnd, 1025);
        MoveWindow(saveLoop, x, row3, 96, editH, TRUE);
        x += 96 + gap;
    }
    HWND saveNote = GetDlgItem(hwnd, 1021);
    MoveWindow(saveNote, rc.right - pad - 100, row3, 100, editH, TRUE);

    int top = row3 + editH + 8;
    int statusH = rowHeight() + 8;
    MoveWindow(g_list, pad, top, rc.right - 2 * pad, rc.bottom - top - statusH - 2, TRUE);
    MoveWindow(g_status, 0, rc.bottom - statusH, rc.right, statusH, TRUE);
}

void closeCurrent() {
    flushNote();
    PlaySoundW(nullptr, nullptr, 0);
    g_ps.clear_pending();
    g_bg.clear_pending();
    g_notes = Notes();
    g_kind = KIND_NONE;
    g_rows.clear();
}

void doOpen(HWND hwnd) {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_all();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    if (!GetOpenFileNameW(&ofn)) return;
    if (pendingCount()) {
        wchar_t q[256];
        swprintf(q, 256, T(ipsaudio::S_CONFIRM_DISCARD), (int)pendingCount());
        if (MessageBoxW(hwnd, q, T(ipsaudio::S_TITLE_CONFIRM), MB_ICONWARNING | MB_YESNO) != IDYES)
            return;
    }
    closeCurrent();
    std::string path = narrow(file);
    Kind kind = sniff(path);
    std::string err;
    logf("gui: open request '%s' (sniffed kind=%d)", path.c_str(), (int)kind);
    if (kind == KIND_BGM) {
        if (!g_bg.load(path, &err)) kind = KIND_NONE;
    } else if (kind == KIND_SND) {
        if (!g_ps.load(path, &err)) kind = KIND_NONE;
    } else {
        // Unknown header: try both parsers, they both have raw fallbacks.
        if (g_bg.load(path, &err)) {
            kind = KIND_BGM;
        } else if (g_ps.load(path, &err)) {
            kind = KIND_SND;
        }
    }
    if (kind == KIND_NONE) {
        std::wstring msg = widen(err) + T(ipsaudio::S_LABEL_LOG) + widen(ipsaudio::log_path());
        logf("gui: open failed: %s", err.c_str());
        MessageBoxW(hwnd, msg.c_str(), T(ipsaudio::S_TITLE_OPENFAIL), MB_ICONERROR);
        return;
    }
    g_kind = kind;
    g_notes.load(kind == KIND_BGM ? g_bg.path() : g_ps.path);
    logf("gui: opened kind=%d notes=%zu", (int)kind, g_notes.size());

    const BOOL bgm = (g_kind == KIND_BGM);
    ShowWindow(GetDlgItem(hwnd, 1012), bgm ? SW_SHOW : SW_HIDE);
    ShowWindow(g_loopStartLabel, bgm ? SW_SHOW : SW_HIDE);
    ShowWindow(g_loopStartEdit, bgm ? SW_SHOW : SW_HIDE);
    ShowWindow(g_loopEndLabel, bgm ? SW_SHOW : SW_HIDE);
    ShowWindow(g_loopEndEdit, bgm ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(hwnd, 1025), bgm ? SW_SHOW : SW_HIDE);
    if (bgm && !g_decoder.ok()) {
        g_decoder = Psbgm::find_decoder(exeDir(), ipsaudio::pref_get(g_exePath.c_str(), "decoder"));
    }
    ipsaudio::ui_font_apply(hwnd);
    applyKindLabels(hwnd);
    layout(hwnd);
    fillList();

    wchar_t st[300];
    if (bgm) {
        swprintf(st, 300, T(ipsaudio::S_ST_TRACKS), (int)g_bg.count());
    } else {
        swprintf(st, 300, T(ipsaudio::S_ST_READY), g_ps.data.size());
    }
    setStatus(st);
}

int selRow() { return ListView_GetNextItem(g_list, -1, LVNI_SELECTED); }

// Writable scratch file next to the exe, falling back to the system temp dir
// (the tool may live somewhere read-only, and GetTempPathW is not always
// writable either).
std::wstring scratch_path(const wchar_t* leaf) {
    std::wstring dir = widen(exeDir());
    if (dir.empty() || dir == L".") {
        wchar_t tmp[MAX_PATH];
        if (GetTempPathW(MAX_PATH, tmp) > 0) dir = tmp;
    }
    if (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
    return dir + L"\\" + leaf;
}

// Resolves the ATRAC3+ decoder: ini value first, then a search, then (when
// interactive) a file picker whose choice is remembered in the ini file.
std::string exeDir() {
    const std::size_t p = g_exePath.find_last_of("\\/");
    return p == std::string::npos ? std::string(".") : g_exePath.substr(0, p);
}

ipsaudio::// The editor ships its own decoder, so preview never needs an external tool.
Psbgm::Decoder ensureEmbeddedDecoder() {
    static std::wstring cached;
    std::string err;
    std::wstring path;
    if (!cached.empty() && GetFileAttributesW(cached.c_str()) != INVALID_FILE_ATTRIBUTES) {
        path = cached;
    } else {
        path = ipsaudio::extract_embedded_decoder(widen(exeDir()), &err);
        if (!path.empty()) cached = path;
    }
    Psbgm::Decoder d;
    if (!path.empty()) {
        d.path = narrow(path);
        d.kind = ipsaudio::Psbgm::DecoderKind::Embedded;
    } else {
        logf("embedded decoder unavailable: %s", err.c_str());
    }
    return d;
}

Psbgm::Decoder ensureDecoder(HWND hwnd, bool interactive) {
    if (g_decoder.ok()) return g_decoder;
    // Built-in decoder first: the editor carries its own ATRAC3+ decoder, so a
    // fresh install previews audio with nothing else installed.
    g_decoder = ensureEmbeddedDecoder();
    if (g_decoder.ok()) {
        logf("decoder: embedded %s", g_decoder.path.c_str());
        return g_decoder;
    }
    const std::string pref = ipsaudio::pref_get(g_exePath.c_str(), "decoder");
    g_decoder = ipsaudio::Psbgm::find_decoder(exeDir(), pref);
    if (g_decoder.ok() || !interactive) {
        if (g_decoder.ok()) logf("decoder: %s", g_decoder.path.c_str());
        return g_decoder;
    }
    if (MessageBoxW(hwnd, T(ipsaudio::S_ERR_NOFFMPEG), T(ipsaudio::S_TITLE_DECODER),
                    MB_ICONQUESTION | MB_OKCANCEL) != IDOK) {
        return g_decoder;
    }
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"Decoder (*.exe)\0*.exe\0All files (*.*)\0*.*\0\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = T(ipsaudio::S_PICK_DECODER);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return g_decoder;
    g_decoder.path = narrow(file);
    g_decoder.kind = ipsaudio::Psbgm::kind_of(g_decoder.path);
    ipsaudio::pref_set(g_exePath.c_str(), "decoder", g_decoder.path);
    logf("decoder: user picked %s", g_decoder.path.c_str());
    wchar_t st[512];
    swprintf(st, 512, T(ipsaudio::S_DECODER_SAVED), file);
    setStatus(st);
    return g_decoder;
}

void doPlay(HWND hwnd) {
    flushNote();
    const int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) {
        MessageBoxW(hwnd, T(ipsaudio::S_SELECT_FIRST), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    ipsaudio::AudioClip clip;
    std::string err;
    wchar_t st[300];
    if (g_kind == KIND_BGM) {
        const int idx = g_rows[r].first;
        const ipsaudio::BgmTrack* t = g_bg.track(idx);
        if (!t) return;
        const ipsaudio::Psbgm::Decoder dec = ensureDecoder(hwnd, true);
        if (!dec.ok()) return;
        g_playFile = scratch_path(L"ipsaudio_preview.wav");
        if (!g_bg.decode_wav(idx, dec, narrow(g_playFile), &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_BGMFAIL), MB_ICONERROR);
            return;
        }
        if (!load_wav16(g_playFile, &clip, &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_BGMFAIL), MB_ICONERROR);
            return;
        }
        if (t->has_smpl && g_loopPlay) {
            clip.loop = true;
            clip.loop_begin = t->music_loop_start();
            clip.loop_end = (size_t)t->music_loop_end() + 1;
        }
        if (!ipsaudio::ao_play(clip, &err)) {
            logf("play(bgm %d): %s", idx, err.c_str());
            setStatus(T(ipsaudio::S_ST_PLAYFAIL));
            return;
        }
        swprintf(st, 300, T(ipsaudio::S_ST_BGM_PLAYING), idx, t->rate, t->duration());
        setStatus(st);
        return;
    }
    const Sample* s = g_ps.find(g_rows[r].first, g_rows[r].second);
    if (!s) return;
    std::vector<uint8_t> frames;
    if (g_ps.staged(s->seg, s->index)) {
        frames = g_ps.over[{s->seg, s->index}];  // preview what is staged, not the old audio
    } else {
        frames = g_ps.frames(*s);
    }
    auto pcm = Pspsnd::decode(frames.data(), frames.size());
    clip.pcm = pcm;
    clip.rate = s->rate;
    clip.channels = 1;
    clip.frames = pcm.size();
    if (s->has_loop && g_loopPlay) {
        clip.loop = true;
        clip.loop_begin = s->loop_start_sample();
        clip.loop_end = (size_t)s->loop_end_sample() + 1;
    }
    if (!ipsaudio::ao_play(clip, &err)) {
        logf("play(seg %d #%d): %s", s->seg, s->index, err.c_str());
        setStatus(T(ipsaudio::S_ST_PLAYFAIL));
        return;
    }
    swprintf(st, 300, T(ipsaudio::S_ST_PLAYING), s->seg, s->index, s->rate,
             s->rate ? (double)pcm.size() / s->rate : 0.0);
    setStatus(st);
}


void doStop() { ipsaudio::ao_stop(); }

void doExport(HWND hwnd) {
    flushNote();
    const int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) {
        MessageBoxW(hwnd, T(ipsaudio::S_SELECT_FIRST), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    std::string err;
    if (g_kind == KIND_BGM) {
        wchar_t file[MAX_PATH];
        swprintf(file, MAX_PATH, L"track_%03d.at3", g_rows[r].first);
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = filter_at3();
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"at3";
        if (!GetSaveFileNameW(&ofn)) return;
        if (!g_bg.extract(g_rows[r].first, narrow(file), &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_EXPORTFAIL), MB_ICONERROR);
            return;
        }
        wchar_t st[512];
        swprintf(st, 512, L"%ls  %s", T(ipsaudio::S_EXPORT), file);
        setStatus(st);
        return;
    }
    const Sample* sp = g_ps.find(g_rows[r].first, g_rows[r].second);
    if (!sp) return;
    wchar_t file[MAX_PATH] = L"sample.wav";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_wav();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"wav";
    if (!GetSaveFileNameW(&ofn)) return;
    size_t ns = 0;
    if (!g_ps.extract_wav(g_rows[r].first, g_rows[r].second, narrow(file), &ns, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_EXPORTFAIL), MB_ICONERROR);
        return;
    }
    wchar_t st[512];
    swprintf(st, 512, T(ipsaudio::S_ST_EXPORTED), ns, file);
    setStatus(st);
}

// PSPBGM: decode the selected track to a WAV file (needs ffmpeg, no ATRAC3+
// decoder ships with the editor).
void doExportWav(HWND hwnd) {
    flushNote();
    const int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) {
        MessageBoxW(hwnd, T(ipsaudio::S_SELECT_FIRST), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    const ipsaudio::Psbgm::Decoder dec = ensureDecoder(hwnd, true);
    if (!dec.ok()) return;
    wchar_t file[MAX_PATH];
    swprintf(file, MAX_PATH, L"track_%03d.wav", g_rows[r].first);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_wav();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"wav";
    if (!GetSaveFileNameW(&ofn)) return;
    std::string err;
    if (!g_bg.decode_wav(g_rows[r].first, dec, narrow(file), &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_EXPORTFAIL), MB_ICONERROR);
        return;
    }
    wchar_t st[512];
    swprintf(st, 512, L"%ls  %s", T(ipsaudio::S_EXPORT_WAV), file);
    setStatus(st);
}

// PSPSND: stage one replacement (WAV -> mono 16-bit -> original rate -> PS-ADPCM).
// PSPBGM: stage one complete ATRAC3+ track.
void doReplace(HWND hwnd) {
    flushNote();
    const int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) {
        MessageBoxW(hwnd, T(ipsaudio::S_SELECT_FIRST), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    std::string err;
    if (g_kind == KIND_BGM) {
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = filter_at3();
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        if (!GetOpenFileNameW(&ofn)) return;
        const int idx = g_rows[r].first;
        const ipsaudio::BgmTrack* before = g_bg.track(idx);
        const size_t old_size = before ? before->size : 0;
        if (!g_bg.replace(idx, narrow(file), &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
            return;
        }
        fillList();
        const ipsaudio::BgmTrack* after = g_bg.track(idx);
        wchar_t st[600];
        swprintf(st, 600, T(ipsaudio::S_ST_BGM_STAGED), idx, old_size, after ? after->size : (size_t)0,
                 (unsigned)old_size);
        setStatus(st);
        return;
    }
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_wav();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    if (!GetOpenFileNameW(&ofn)) return;
    ipsaudio::StageInfo si;
    if (!g_ps.stage_wav(g_rows[r].first, g_rows[r].second, narrow(file), &si, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
        return;
    }
    fillList();
    wchar_t st[700];
    swprintf(st, 700, T(ipsaudio::S_ST_STAGED_ONE), g_rows[r].first, g_rows[r].second, si.src_rate,
             si.src_channels, si.src_bits, si.dst_rate, si.src_frames, si.dst_frames, si.raw_bytes,
             si.old_bytes);
    setStatus(st);
}

void doSaveNote(HWND hwnd) {
    flushNote();
    wchar_t st[600];
    if (g_selA < 0) {
        MessageBoxW(hwnd, T(ipsaudio::S_SELECT_FIRST), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    std::wstring text = g_notes.get(g_selKind.c_str(), g_selA, g_selB);
    swprintf(st, 600, T(ipsaudio::S_ST_NOTE_SAVED), text.empty() ? L"" : text.c_str());
    fillList();
    setStatus(st);
}

void doSaveLoop(HWND hwnd) {
    flushNote();
    const int r = selRow();
    if (r < 0 || r >= (int)g_rows.size() || g_kind == KIND_NONE) return;
    wchar_t sbuf[32] = L"", ebuf[32] = L"";
    GetWindowTextW(g_loopStartEdit, sbuf, 32);
    GetWindowTextW(g_loopEndEdit, ebuf, 32);
    std::string err;

    if (g_kind == KIND_BGM) {
        const int idx = g_rows[r].first;
        const ipsaudio::BgmTrack* t = g_bg.track(idx);
        if (!t || !t->has_smpl) {
            MessageBoxW(hwnd, T(ipsaudio::S_TITLE_LOOPFAIL), T(ipsaudio::S_TITLE_BGMFAIL),
                        MB_ICONERROR);
            return;
        }
        std::uint32_t ps = 0, pe = 0;
        if (!parse_span(sbuf, t->rate, &ps) || !parse_span(ebuf, t->rate, &pe)) {
            MessageBoxW(hwnd, T(ipsaudio::S_LOOP_HINT), T(ipsaudio::S_TITLE_LOOPFAIL),
                        MB_ICONERROR);
            return;
        }
        if (ps > pe || pe >= t->total_samples) {
            wchar_t msg[400];
            swprintf(msg, 400, T(ipsaudio::S_ST_LOOP_BAD), (int)t->total_samples);
            MessageBoxW(hwnd, msg, T(ipsaudio::S_TITLE_LOOPFAIL), MB_ICONERROR);
            return;
        }
        if (!g_bg.set_loop(idx, ps, pe, &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_LOOPFAIL), MB_ICONERROR);
            return;
        }
        fillList();
        wchar_t st[300];
        const std::wstring s1 = fmt_time(ps, t->rate);
        const std::wstring s2 = fmt_time(pe, t->rate);
        swprintf(st, 300, T(ipsaudio::S_ST_LOOP_TIME), s1.c_str(), s2.c_str());
        setStatus(st);
        return;
    }

    // PSPSND: loop points live in the PS-ADPCM frame flags (0x06 start / 0x03 end).
    const Sample* s = g_ps.find(g_rows[r].first, g_rows[r].second);
    if (!s) return;
    if (sbuf[0] == 0 && ebuf[0] == 0) {
        if (!g_ps.set_sample_loop(s->seg, s->index, -1, -1, &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_LOOPFAIL), MB_ICONERROR);
            return;
        }
        fillList();
        setStatus(T(ipsaudio::S_ST_LOOP_CLEARED));
        return;
    }
    std::uint32_t ps = 0, pe = 0;
    if (!parse_span(sbuf, s->rate, &ps) || !parse_span(ebuf, s->rate, &pe)) {
        MessageBoxW(hwnd, T(ipsaudio::S_LOOP_HINT), T(ipsaudio::S_TITLE_LOOPFAIL), MB_ICONERROR);
        return;
    }
    const long long total = (long long)s->frames() * 28;
    if (ps > pe || (long long)pe >= total) {
        wchar_t msg[400];
        swprintf(msg, 400, T(ipsaudio::S_ST_LOOP_BAD), (int)total);
        MessageBoxW(hwnd, msg, T(ipsaudio::S_TITLE_LOOPFAIL), MB_ICONERROR);
        return;
    }
    if (!g_ps.set_sample_loop(s->seg, s->index, (int64_t)(ps / 28), (int64_t)(pe / 28), &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_LOOPFAIL), MB_ICONERROR);
        return;
    }
    fillList();
    wchar_t st[300];
    const std::wstring s1 = fmt_time(ps, s->rate);
    const std::wstring s2 = fmt_time(pe, s->rate);
    swprintf(st, 300, T(ipsaudio::S_ST_LOOP_TIME), s1.c_str(), s2.c_str());
    setStatus(st);
}


// Everything staged so far is written in one pass: rebuild index -> write -> reload.
void doApply(HWND hwnd) {
    flushNote();
    if (g_kind == KIND_NONE) return;
    if (!pendingCount()) {
        MessageBoxW(hwnd, T(ipsaudio::S_ERR_NOPENDING), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    const bool bgm = (g_kind == KIND_BGM);
    wchar_t file[MAX_PATH] = L"";
    wcscpy(file, bgm ? L"PSPBGM_mod.BIN" : L"PSPSND_mod.BIN");
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_bin();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"BIN";
    if (!GetSaveFileNameW(&ofn)) return;
    const size_t n = pendingCount();
    std::string err;
    PlaySoundW(nullptr, nullptr, 0);
    bool ok = false;
    size_t bytes = 0;
    if (bgm) {
        ok = g_bg.commit(narrow(file), &err);
        bytes = g_bg.bytes().size();
    } else {
        ok = g_ps.commit(narrow(file), &bytes, &err);
    }
    if (!ok) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_APPLYFAIL), MB_ICONERROR);
        fillList();
        return;
    }
    // Labels belong to the file that was just written.
    g_notes.save(narrow(file));
    fillList();
    wchar_t st[600];
    swprintf(st, 600, T(ipsaudio::S_ST_APPLIED), (int)n, file, bytes);
    setStatus(st);
}

void doRevert(HWND hwnd) {
    flushNote();
    const size_t n = pendingCount();
    if (!n) {
        MessageBoxW(hwnd, T(ipsaudio::S_ERR_NOPENDING), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    wchar_t q[256];
    swprintf(q, 256, T(ipsaudio::S_CONFIRM_DISCARD), (int)n);
    if (MessageBoxW(hwnd, q, T(ipsaudio::S_TITLE_CONFIRM), MB_ICONWARNING | MB_YESNO) != IDYES) return;
    g_ps.clear_pending();
    g_bg.clear_pending();
    fillList();
    wchar_t st[256];
    swprintf(st, 256, T(ipsaudio::S_ST_DISCARDED), (int)n);
    setStatus(st);
}

HWND makeButton(HWND hwnd, int id, const wchar_t* text) {
    return CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
                           hwnd, (HMENU)(INT_PTR)id, nullptr, nullptr);
}

HWND makeEdit(HWND hwnd, int id) {
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 0, 0, hwnd,
                           (HMENU)(INT_PTR)id, nullptr, nullptr);
}

void applyKindLabels(HWND hwnd) {
    const bool bgm = (g_kind == KIND_BGM);
    SetWindowTextW(GetDlgItem(hwnd, 1001), T(ipsaudio::S_OPEN));
    SetWindowTextW(GetDlgItem(hwnd, 1004), T(bgm ? ipsaudio::S_EXPORT_AT3 : ipsaudio::S_EXPORT));
    SetWindowTextW(GetDlgItem(hwnd, 1005), T(bgm ? ipsaudio::S_REPLACE_AT3 : ipsaudio::S_REPLACE));
    if (g_loopChk) {
        SetWindowTextW(g_loopChk, T(bgm ? ipsaudio::S_LOOP_PLAY : ipsaudio::S_LOOP_PLAY_SND));
        ShowWindow(g_loopChk, (g_kind == KIND_NONE) ? SW_HIDE : SW_SHOW);
    }
    const int showLoop = (g_kind == KIND_NONE) ? SW_HIDE : SW_SHOW;
    for (HWND w : {g_loopStartLabel, g_loopEndLabel, g_loopStartEdit, g_loopEndEdit,
                   GetDlgItem(hwnd, 1025)}) {
        if (w) ShowWindow(w, showLoop);
    }
}


void applyLang(HWND hwnd) {
    ipsaudio::ui_font_refresh();
    applyKindLabels(hwnd);
    SetWindowTextW(GetDlgItem(hwnd, 1002), T(ipsaudio::S_PLAY));
    SetWindowTextW(GetDlgItem(hwnd, 1003), T(ipsaudio::S_STOP));
    SetWindowTextW(GetDlgItem(hwnd, 1012), T(ipsaudio::S_EXPORT_WAV));
    SetWindowTextW(GetDlgItem(hwnd, 1010), T(ipsaudio::S_APPLY));
    SetWindowTextW(GetDlgItem(hwnd, 1011), T(ipsaudio::S_REVERT));
    SetWindowTextW(GetDlgItem(hwnd, 1008), T(ipsaudio::S_LOG));
    SetWindowTextW(GetDlgItem(hwnd, 1021), T(ipsaudio::S_NOTE_SAVE));
    SetWindowTextW(GetDlgItem(hwnd, 1025), T(ipsaudio::S_LOOP_SAVE));
    SetWindowTextW(g_noteLabel, T(ipsaudio::S_NOTE));
    SetWindowTextW(g_loopStartLabel, T(ipsaudio::S_LOOP_START));
    SetWindowTextW(g_loopEndLabel, T(ipsaudio::S_LOOP_END));
    ipsaudio::ui_font_apply(hwnd);
    layout(hwnd);
    if (g_kind == KIND_NONE) {
        setStatus(T(ipsaudio::S_NOFILE));
    } else {
        fillList();
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_hwnd = hwnd;
            makeButton(hwnd, 1001, T(ipsaudio::S_OPEN));
            makeButton(hwnd, 1002, T(ipsaudio::S_PLAY));
            makeButton(hwnd, 1003, T(ipsaudio::S_STOP));
            makeButton(hwnd, 1004, T(ipsaudio::S_EXPORT));
            makeButton(hwnd, 1012, T(ipsaudio::S_EXPORT_WAV));
            makeButton(hwnd, 1005, T(ipsaudio::S_REPLACE));
            makeButton(hwnd, 1010, T(ipsaudio::S_APPLY));
            makeButton(hwnd, 1011, T(ipsaudio::S_REVERT));
            makeButton(hwnd, 1008, T(ipsaudio::S_LOG));
            ShowWindow(GetDlgItem(hwnd, 1012), SW_HIDE);
            g_langBox = CreateWindowExW(0, L"COMBOBOX", L"",
                                        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 0,
                                        0, hwnd, (HMENU)(INT_PTR)kLangComboId, nullptr, nullptr);
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"简体中文");
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"English");
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"日本語");
            SendMessageW(g_langBox, CB_SETCURSEL, (WPARAM)ipsaudio::get_lang(), 0);

            g_loopInfo = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | SS_RIGHT, 0, 0, 0, 0,
                                 hwnd, (HMENU)1026, nullptr, nullptr);
            g_loopChk = CreateWindowExW(0, L"BUTTON", T(ipsaudio::S_LOOP_PLAY),
                                        WS_CHILD | BS_AUTOCHECKBOX, 0, 0, 0, 0, hwnd,
                                        (HMENU)(INT_PTR)1027, nullptr, nullptr);
            SendMessageW(g_loopChk, BM_SETCHECK, g_loopPlay ? BST_CHECKED : BST_UNCHECKED, 0);
    g_hint = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0,
                                     hwnd, nullptr, nullptr, nullptr);
            g_noteLabel = CreateWindowExW(0, L"STATIC", T(ipsaudio::S_NOTE), WS_CHILD | WS_VISIBLE,
                                          0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
            g_noteEdit = makeEdit(hwnd, 1020);
            makeButton(hwnd, 1021, T(ipsaudio::S_NOTE_SAVE));
            g_loopStartLabel =
                CreateWindowExW(0, L"STATIC", T(ipsaudio::S_LOOP_START), WS_CHILD, 0, 0, 0, 0, hwnd,
                                nullptr, nullptr, nullptr);
            g_loopEndLabel =
                CreateWindowExW(0, L"STATIC", T(ipsaudio::S_LOOP_END), WS_CHILD, 0, 0, 0, 0, hwnd,
                                nullptr, nullptr, nullptr);
            g_loopStartEdit = makeEdit(hwnd, 1023);
            g_loopEndEdit = makeEdit(hwnd, 1024);
            makeButton(hwnd, 1025, T(ipsaudio::S_LOOP_SAVE));
            for (HWND w : {g_loopStartLabel, g_loopEndLabel, g_loopStartEdit, g_loopEndEdit,
                           GetDlgItem(hwnd, 1025)}) {
                if (w) ShowWindow(w, SW_HIDE);
            }
            // Digits only in the loop fields.
            for (int id : {1023, 1024}) {
                SendMessageW(GetDlgItem(hwnd, id), EM_SETLIMITTEXT, 12, 0);
            }
            SendMessageW(g_noteEdit, EM_SETLIMITTEXT, 512, 0);

            g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                     WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 0, 0, 0, 0,
                                     hwnd, nullptr, nullptr, nullptr);
            ListView_SetExtendedListViewStyle(
                g_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
            rebuildColumns();
            g_status = CreateWindowExW(0, STATUSCLASSNAMEW, T(ipsaudio::S_NOFILE), WS_CHILD | WS_VISIBLE,
                                       0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
            ipsaudio::ui_font_apply(hwnd);
            layout(hwnd);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* mm = (MINMAXINFO*)lp;
            mm->ptMinTrackSize.x = 1120;
            mm->ptMinTrackSize.y = 460;
            return 0;
        }
        case WM_SIZE:
            layout(hwnd);
            return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == kLangComboId && HIWORD(wp) == CBN_SELCHANGE) {
                LRESULT sel = SendMessageW(g_langBox, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= 2) {
                    ipsaudio::set_lang((Lang)sel);
                    ipsaudio::save_pref(g_exePath.c_str());
                    logf("gui: language -> %d", (int)sel);
                    applyLang(hwnd);
                }
                return 0;
            }
            switch (LOWORD(wp)) {
                case 1001: doOpen(hwnd); break;
                case 1002: doPlay(hwnd); break;
                case 1003: doStop(); break;
                case 1004: doExport(hwnd); break;
                case 1012: doExportWav(hwnd); break;
                case 1005: doReplace(hwnd); break;
                case 1010: doApply(hwnd); break;
                case 1011: doRevert(hwnd); break;
                case 1021: doSaveNote(hwnd); break;
                case 1025: doSaveLoop(hwnd); break;
                case 1027:
                    g_loopPlay = SendMessageW(g_loopChk, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    logf("gui: loop play = %d", (int)g_loopPlay);
                    break;
                case 1008: {
                    std::wstring lp2 = widen(ipsaudio::log_path());
                    logf("gui: user opened the log");
                    ShellExecuteW(nullptr, L"open", lp2.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    break;
                }
            }
            return 0;
        case WM_NOTIFY: {
            auto* nm = (LPNMHDR)lp;
            if (nm->idFrom == 0 && nm->code == LVN_ITEMCHANGED) {
                auto* nv = (LPNMLISTVIEW)lp;
                if ((nv->uChanged & LVIF_STATE) && (nv->uNewState & LVIS_SELECTED)) {
                    updateEditors(false);
                }
                return 0;
            }
            if (nm->idFrom == 0 && nm->code == NM_DBLCLK) doPlay(hwnd);
            return 0;
        }
        case WM_DESTROY:
            flushNote();
            ipsaudio::ao_stop();
            if (!g_playFile.empty()) DeleteFileW(g_playFile.c_str());
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}


// Prints the live UI state (columns, first rows, editors) so the layout can be
// verified without looking at a screenshot.  Everything is converted to UTF-8 by
// hand: MSVCRT printf does not print wide CJK text under the default C locale.
void dumpUi(const wchar_t* file) {
    auto u8 = [](const wchar_t* w) { return ipsaudio::wide_to_utf8(w ? std::wstring(w) : std::wstring()); };
    const char* kind = "?";
    if (g_kind == KIND_SND) kind = "PSPSND";
    if (g_kind == KIND_BGM) kind = "PSPBGM";
    std::printf("file   %s\nkind   %s\nrows   %d\n", u8(file).c_str(), kind, (int)g_rows.size());
    for (int i = 0; i < g_numCols; ++i) {
        LVCOLUMNW c{};
        wchar_t hdr[128] = L"";
        c.mask = LVCF_TEXT;
        c.pszText = hdr;
        c.cchTextMax = 128;
        SendMessageW(g_list, LVM_GETCOLUMNW, (WPARAM)i, (LPARAM)&c);
        std::printf("col%-2d  %-16s w=%d\n", i, u8(hdr).c_str(),
                    (int)SendMessageW(g_list, LVM_GETCOLUMNWIDTH, i, 0));
    }
    auto printRow = [&](int r) {
        std::string line;
        for (int i = 0; i < g_numCols; ++i) {
            wchar_t buf[256] = L"";
            ListView_GetItemText(g_list, r, i, buf, 256);
            line += u8(buf);
            line += " | ";
        }
        std::printf("row%-2d  %s\n", r, line.c_str());
    };
    for (int r = 0; r < 4 && r < (int)g_rows.size(); ++r) printRow(r);
    // Also show the first row that actually carries loop points, if any, because the
    // interesting values (0x06/0x03 markers) are not on the first page of the list.
    const int loopCol = (g_kind == KIND_BGM) ? 4 : 6;
    for (int r = 4; r < (int)g_rows.size(); ++r) {
        wchar_t buf[256] = L"";
        ListView_GetItemText(g_list, r, loopCol, buf, 256);
        if (buf[0] && wcscmp(buf, L"-") != 0) {
            printRow(r);
            selectRow(r);
            updateEditors(true);
            break;
        }
    }
    wchar_t chkText[128] = L"";
    if (g_loopChk) GetWindowTextW(g_loopChk, chkText, 128);
    std::printf("check  [%s] vis=%d checked=%d\n", u8(chkText).c_str(),
                g_loopChk ? (int)IsWindowVisible(g_loopChk) : -1,
                g_loopChk ? (int)(SendMessageW(g_loopChk, BM_GETCHECK, 0, 0) == BST_CHECKED) : -1);
    wchar_t note[512] = L"", ls[32] = L"", le[32] = L"";
    GetWindowTextW(g_noteEdit, note, 512);
    GetWindowTextW(g_loopStartEdit, ls, 32);
    GetWindowTextW(g_loopEndEdit, le, 32);
    std::printf("note   [%s] vis=%d\n", u8(note).c_str(), (int)IsWindowVisible(g_noteEdit));
    std::printf("loop   [%s .. %s] vis=%d enabled=%d\n", u8(ls).c_str(), u8(le).c_str(),
                (int)IsWindowVisible(g_loopStartEdit), (int)IsWindowEnabled(g_loopStartEdit));
    if (g_loopInfo) {
        wchar_t info[512] = L"";
        GetWindowTextW(g_loopInfo, info, 512);
        std::printf("info   [%s] vis=%d\n", u8(info).c_str(), (int)IsWindowVisible(g_loopInfo));
    }
    const wchar_t* btns[] = {L"open", L"play", L"stop", L"export", L"exportwav", L"replace",
                             L"apply", L"revert", L"log", L"notesave", L"loopsave"};
    const int idsB[] = {1001, 1002, 1003, 1004, 1012, 1005, 1010, 1011, 1008, 1021, 1025};
    for (int i = 0; i < 11; ++i) {
        wchar_t t[128] = L"";
        HWND b = GetDlgItem(g_hwnd, idsB[i]);
        if (b) GetWindowTextW(b, t, 128);
        std::printf("btn %-10s [%s] vis=%d\n", u8(btns[i]).c_str(), u8(t).c_str(),
                    b ? (int)IsWindowVisible(b) : -1);
    }
}

bool saveShot(HWND hwnd, const wchar_t* path) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return false;
    HDC dc = GetDC(hwnd);
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    bool ok = PrintWindow(hwnd, mem, 2) != FALSE;
    if (!ok) ok = BitBlt(mem, 0, 0, w, h, dc, 0, 0, SRCCOPY) != FALSE;
    SelectObject(mem, old);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    std::vector<uint8_t> px((size_t)w * h * 3);
    GetDIBits(mem, bmp, 0, h, px.data(), &bi, DIB_RGB_COLORS);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd, dc);
    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + (DWORD)px.size();
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    WriteFile(f, &fh, sizeof(fh), &wr, nullptr);
    WriteFile(f, &bi.bmiHeader, sizeof(BITMAPINFOHEADER), &wr, nullptr);
    WriteFile(f, px.data(), (DWORD)px.size(), &wr, nullptr);
    CloseHandle(f);
    return true;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDPIAware();
    {
        char exe[MAX_PATH] = {0};
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        g_exePath = exe;
        ipsaudio::log_init(exe);
        ipsaudio::load_pref(exe);
        ipsaudio::ui_font_init(exe);
        logf("gui: start, argv=%ls", GetCommandLineW());
        logf("gui: language=%d face=%ls", (int)ipsaudio::get_lang(), ipsaudio::ui_font_face_name());
    }
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    std::vector<std::wstring> args;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 0; i < argc; ++i) args.push_back(argv[i]);
        LocalFree(argv);
    }
    for (size_t i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == L"--decoder" || args[i] == L"--ffmpeg") {
            g_decoder.path = narrow(args[i + 1]);
            g_decoder.kind = ipsaudio::Psbgm::kind_of(g_decoder.path);
        }
    }
    std::wstring shotPath;
    std::wstring openPath;
    bool fontcheck = false;
    bool uiProbe = false;
    const std::wstring previewTestFile =
        (args.size() >= 3 && args[1] == L"--previewtest") ? args[2] : std::wstring();
    const int previewTestIdx = (args.size() >= 4 && args[1] == L"--previewtest")
                                   ? _wtoi(args[3].c_str())
                                   : -1;
    const std::wstring sndTestFile =
        (args.size() >= 5 && args[1] == L"--previewsnd") ? args[2] : std::wstring();
    const int sndTestSeg =
        (args.size() >= 5 && args[1] == L"--previewsnd") ? _wtoi(args[3].c_str()) : -1;
    const int sndTestIdx =
        (args.size() >= 5 && args[1] == L"--previewsnd") ? _wtoi(args[4].c_str()) : -1;
    std::string g_err;
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == L"--fontcheck") fontcheck = true;
        if (args[i] == L"--uiprobe") uiProbe = true;
    }
    if (!sndTestFile.empty() && sndTestSeg >= 0 && sndTestIdx >= 0) {
        // Headless check of the PSPSND preview path, including the 0x06/0x03 loop
        // markers.  Frames are decoded, wrapped in an AudioClip and handed to the
        // waveOut backend exactly like the Preview button does.
        const std::string file = narrow(sndTestFile);
        if (!g_ps.load(file, &g_err)) {
            std::printf("previewsnd: load failed: %s\n", g_err.c_str());
            return 2;
        }
        const Sample* sp = g_ps.find(sndTestSeg, sndTestIdx);
        if (!sp) {
            std::printf("previewsnd: seg %d #%d not found\n", sndTestSeg, sndTestIdx);
            return 3;
        }
        std::vector<uint8_t> frames;
        if (g_ps.staged(sp->seg, sp->index)) {
            frames = g_ps.over[{sp->seg, sp->index}];
        } else {
            frames = g_ps.frames(*sp);
        }
        auto pcm = Pspsnd::decode(frames.data(), frames.size());
        ipsaudio::AudioClip clip;
        clip.pcm = pcm;
        clip.rate = sp->rate;
        clip.channels = 1;
        clip.frames = pcm.size();
        if (sp->has_loop && g_loopPlay) {
            clip.loop = true;
            clip.loop_begin = sp->loop_start_sample();
            clip.loop_end = (size_t)sp->loop_end_sample() + 1;
        }
        const bool started = ipsaudio::ao_play(clip, &g_err);
        const std::wstring ls = fmt_time(sp->has_loop ? sp->loop_start_sample() : 0, sp->rate);
        const std::wstring le = fmt_time(sp->has_loop ? sp->loop_end_sample() : 0, sp->rate);
        std::printf("previewsnd: seg %d #%d rate=%u frames=%zu samples=%u has_loop=%d "
                    "loop=%s (%s-%s) play=%s\n",
                    sp->seg, sp->index, sp->rate, frames.size() / 16, (unsigned)pcm.size(),
                    (int)sp->has_loop, clip.loop ? "on" : "off",
                    ipsaudio::wide_to_utf8(ls).c_str(), ipsaudio::wide_to_utf8(le).c_str(),
                    started ? "ok" : "failed");
        Sleep(700);
        ipsaudio::ao_stop();
        return started ? 0 : 5;
    }
    if (!previewTestFile.empty() && previewTestIdx >= 0) {
        // Headless check of the "listen" pipeline: same code path as the
        // Preview button (sniff -> decoder -> decode -> PlaySound).
        const std::string file = narrow(previewTestFile);
        if (sniff(file) != KIND_BGM) {
            std::printf("preview: not a PSPBGM file\n");
            return 2;
        }
        if (!g_bg.load(file, &g_err)) {
            std::printf("preview: load failed: %s\n", g_err.c_str());
            return 2;
        }
        const auto dec = ensureDecoder(nullptr, false);
        if (!dec.ok()) {
            std::printf("preview: no decoder\n");
            return 3;
        }
        std::wstring wav = scratch_path(L"ipsaudio_preview.wav");
        std::string err;
        if (!g_bg.decode_wav(previewTestIdx, dec, narrow(wav), &err)) {
            std::printf("preview: decode failed: %s\n", err.c_str());
            return 4;
        }
        const int frames = [&] {
            FILE* f = _wfopen(wav.c_str(), L"rb");
            if (!f) return 0;
            unsigned char h[44] = {0};
            const size_t got = fread(h, 1, 44, f);
            fclose(f);
            if (got < 44) return 0;
            const unsigned size = (unsigned)h[40] | ((unsigned)h[41] << 8) | ((unsigned)h[42] << 16) |
                                  ((unsigned)h[43] << 24);
            const unsigned ch = (unsigned)h[22] | ((unsigned)h[23] << 8);
            return (int)(size / (2 * (ch ? ch : 1)));
        }();
        ipsaudio::AudioClip clip;
        if (!load_wav16(wav, &clip, &err)) {
            std::printf("preview: wav load failed: %s\n", err.c_str());
            DeleteFileW(wav.c_str());
            return 6;
        }
        const ipsaudio::BgmTrack* pt = g_bg.track(previewTestIdx);
        if (pt && pt->has_smpl && g_loopPlay) {
            clip.loop = true;
            clip.loop_begin = pt->music_loop_start();
            clip.loop_end = (size_t)pt->music_loop_end() + 1;
        }
        const bool started = ipsaudio::ao_play(clip, &err);
        std::printf("preview: decoder=%s frames=%d 16bit-frames=%zu PlaySound=%s loop=%s", 
                    dec.path.c_str(), frames, clip.frames, started ? "ok" : "failed",
                    clip.loop ? "on" : "off");
        if (clip.loop) {
            const std::wstring a = fmt_time((std::uint32_t)clip.loop_begin, clip.rate);
            const std::wstring b2 = fmt_time((std::uint32_t)clip.loop_end, clip.rate);
            std::printf(" %s-%s", ipsaudio::wide_to_utf8(a).c_str(),
                        ipsaudio::wide_to_utf8(b2).c_str());
        }
        std::printf("\n");
        Sleep(600);
        ipsaudio::ao_stop();
        DeleteFileW(wav.c_str());
        return started ? 0 : 5;
    }
    if (fontcheck) {
        // Prints which face each language actually gets and how it measures, so the
        // font wiring can be verified without looking at a screenshot.
        auto measure = [](HFONT f, const wchar_t* s) -> int {
            HDC dc = CreateCompatibleDC(nullptr);
            HGDIOBJ old = SelectObject(dc, f);
            SIZE sz{};
            GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
            SelectObject(dc, old);
            DeleteDC(dc);
            return sz.cx;
        };
        const wchar_t* probe = L"魔法禁书目录 Test 0123 テスト";
        for (int li = 0; li < 3; ++li) {
            ipsaudio::set_lang((Lang)li);
            ipsaudio::ui_font_refresh();
            HFONT f = ipsaudio::ui_font();
            int w = f ? measure(f, probe) : -1;
            HDC dc = CreateCompatibleDC(nullptr);
            HGDIOBJ old = f ? SelectObject(dc, f) : nullptr;
            wchar_t got[64] = L"";
            GetTextFaceW(dc, 64, got);
            if (f) SelectObject(dc, old);
            DeleteDC(dc);
            std::printf("lang=%d face=%ls height=%d width=%d oppo=%d\n", li, got,
                        ipsaudio::ui_font_height(), w, (int)ipsaudio::ui_font_oppo_loaded());
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == L"--shot") {
        shotPath = args[2];
        if (args.size() >= 4) openPath = args[3];
    } else if (args.size() >= 2 && args[1][0] != L'-') {
        openPath = args[1];
    }
    for (size_t i = 1; i + 1 < args.size(); ++i) {
        if (args[i] == L"--uiprobe") openPath = args[i + 1];
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"IndexPSPAudioEditorWnd";
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"IndexPSPAudioEditor", WS_OVERLAPPEDWINDOW,
                                60, 50, 1240, 700, nullptr, nullptr, inst, nullptr);
    ShowWindow(hwnd, shotPath.empty() ? show : SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    if (!openPath.empty()) {
        std::string path = narrow(openPath);
        Kind kind = sniff(path);
        std::string err;
        if (kind == KIND_BGM) {
            if (!g_bg.load(path, &err)) kind = KIND_NONE;
        } else if (kind == KIND_SND) {
            if (!g_ps.load(path, &err)) kind = KIND_NONE;
        } else {
            if (g_bg.load(path, &err)) {
                kind = KIND_BGM;
            } else if (g_ps.load(path, &err)) {
                kind = KIND_SND;
            }
        }
        if (kind != KIND_NONE) {
            g_kind = kind;
            g_notes.load(kind == KIND_BGM ? g_bg.path() : g_ps.path);
            const BOOL bgm = (g_kind == KIND_BGM);
            for (int id : {1012, 1023, 1024, 1025}) {
                ShowWindow(GetDlgItem(hwnd, id), bgm ? SW_SHOW : SW_HIDE);
            }
            ShowWindow(g_loopStartLabel, bgm ? SW_SHOW : SW_HIDE);
            ShowWindow(g_loopEndLabel, bgm ? SW_SHOW : SW_HIDE);
            if (bgm && !g_decoder.ok()) {
        g_decoder = ensureEmbeddedDecoder();
    }
            layout(hwnd);
            applyKindLabels(hwnd);
            fillList();
        }
    }
    if (uiProbe) {
        if (!g_rows.empty()) selectRow(0);
        UpdateWindow(hwnd);
        dumpUi(openPath.empty() ? L"" : openPath.c_str());
        DestroyWindow(hwnd);
        return 0;
    }
    if (!shotPath.empty()) {
        // Select the first row so the note editor shows real content in the shot.
        if (!g_rows.empty()) selectRow(0);
        UpdateWindow(hwnd);
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        Sleep(250);
        if (uiProbe) dumpUi(openPath.empty() ? L"" : openPath.c_str());
        saveShot(hwnd, shotPath.c_str());
        DestroyWindow(hwnd);
        return 0;
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}