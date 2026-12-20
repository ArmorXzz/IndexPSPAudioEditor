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
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <windowsx.h>
#include <commctrl.h>
#include <mmsystem.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <chrono>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "bgm.hpp"
#include "embedded.hpp"
#include "i18n.hpp"
#include "log.hpp"
#include <set>

#include "marks.hpp"
#include "notes.hpp"
#include "audio_out.hpp"
#include "audio_other.hpp"
#include "pspsnd.hpp"
#include "snd_names.hpp"
#include "ui_font.hpp"
#include "loudness.hpp"
#include "json.hpp"

using ipsaudio::Lang;
using ipsaudio::Notes;
using ipsaudio::Psbgm;
using ipsaudio::Pspsnd;
using ipsaudio::Sample;
using ipsaudio::T;
using ipsaudio::log_path;
using ipsaudio::logf;


namespace {

enum Kind { KIND_NONE = 0, KIND_SND = 1, KIND_BGM = 2, KIND_OTHER = 3 };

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
HWND g_rateEdit = nullptr;
HWND g_rateLabel = nullptr;
HWND g_rateModeCombo = nullptr;   // 0 = same as the original sample, 1 = custom rate
bool g_rateCustom = false;
bool g_rateBusy = false;   // suppresses EN_CHANGE while editors are refreshed programmatically
bool g_loopPlay = true;   // "follow the loop points" checkbox

Kind g_kind = KIND_NONE;
Pspsnd g_ps;
Psbgm g_bg;
ipsaudio::OtherScan g_other;   // "Other" page: a scanned file/folder

// "Other" page branch tabs: one button per sub-folder of the scanned folder plus
// a "parent" button, so a nested bank can be browsed without re-picking.
const int kBranchBtnBase = 1200;
const int kBranchBtns = 8;
std::vector<std::wstring> g_branchTarget;   // folder behind each visible button
Notes g_notes;
std::vector<std::pair<int, int>> g_rows;  // (segment|track, sample index or -1)
std::vector<char> g_playBuf;              // must stay alive while playing
std::wstring g_playFile;                  // BGM preview file, deleted on exit
std::string g_exePath;
void applyKindLabels(HWND hwnd);   // per-container button labels
void layout(HWND hwnd);
void fillList(int keepTop = -1, int keepSel = -1);
void updateEditors(bool forceRow);
void doStop();
void syncTransportToSelection();
void doAppend(HWND hwnd);
void runWithLoading(HWND parent, const std::wstring& item, bool at3,
                    const std::function<void(ipsaudio::ProgressFn, void*)>& fn);
void runV17Probe(HWND hwnd);
// v0.16.1 helpers (defined in the block just before doReplace)
std::wstring v17_dir_of(const std::wstring& path);
std::wstring v17_pref_dir(const char* key);
void v17_remember_dir(const char* key, const std::wstring& picked);
void v17_init_dir(OPENFILENAMEW* ofn, const char* key, wchar_t* buf, int n);
void v17_init_dir(OPENFILENAMEW* ofn, const char* key);
void v17_park_tab();
bool v17_to_wav(HWND hwnd, const std::wstring& picked, const std::wstring& item,
                std::wstring* out_wav, std::string* err);
int v17_choose_snd_source(HWND hwnd, std::wstring* file_wav, std::wstring* desc,
                          std::string* err);
int selRow();
int rowHeight();
bool saveShot(HWND hwnd, const wchar_t* path);
std::string exeDir();   // directory of the executable (for tool lookup)
ipsaudio::Psbgm::Decoder g_decoder;   // ATRAC3+ backend (ffmpeg or at3tool)

// ---- v0.16.0: loudness matching, level meter and snapshots --------------------
// The implementations live in the block inserted right before doReplace().
const int kMeterId = 1034;
const int kLoudBtnId = 1035;
const int kSnapBtnId = 1036;
const int kLoudIdEnable = 3101, kLoudIdRms = 3102, kLoudIdPeak = 3103, kLoudIdTarget = 3104,
          kLoudIdTol = 3105, kLoudIdBoost = 3106, kLoudIdCut = 3107, kLoudIdCeilOn = 3108,
          kLoudIdCeil = 3109, kLoudIdSndRep = 3110, kLoudIdSndApp = 3111, kLoudIdBgmRep = 3112,
          kLoudIdBgmApp = 3113, kLoudIdLast = 3114, kLoudIdHint = 3115, kLoudIdMsg = 3116,
          kLoudIdReset = 3117;
const int kLoudIdManual = 3119, kLoudIdManualDb = 3120, kLoudIdManualTarget = 3124;
const int kSnapIdList = 3201, kSnapIdName = 3202, kSnapIdSave = 3203, kSnapIdDelete = 3205,
          kSnapIdOpenDir = 3206, kSnapIdMsg = 3208, kSnapIdHint = 3209, kSnapIdInfo = 3210;
HWND g_meter = nullptr;
bool g_showMeter = true;
double g_meterPeakDb = -120.0, g_meterRmsDb = -120.0;
bool g_meterValid = false;
ipsaudio::LoudnessCond g_loud;
std::wstring g_loudLastItem, g_loudLastText;
std::wstring g_loudAutoShot, g_snapAutoShot, g_playTestBmp;
std::wstring g_v17TestExtra;   // optional extra audio file for --v17test
std::wstring abLatFile, abLatA, abLatB;  // --ablat: loop latency probe
int abLatSeg = -1, abLatIdx = -1, abLatMs = 5000;
std::map<int, int> g_snd_base_last;
// --- v0.16.6: 修改记录 (edit records) + coalesced live rate edits ------------
bool g_rateLiveEdit = false;
std::pair<int, int> g_rateEditKey{-1, -1};
std::uint32_t g_rateEditBase = 0;
bool g_autoConfirm = false;    // probes: auto-answer confirm boxes / skip end prompts
std::wstring g_autoSavePath;   // probes: doSave target when no file dialog is wanted
bool g_snapRestoreActive = false;  // suppress the "discard staged edits" record on restore
void snd_capture_base();
void meter_reset();
bool openLoudnessDialog(HWND parent);
void openSnapshotDialog(HWND parent);

// --- v0.16.7: imported audio can be re-gained after import (调整增益) -----------------
// Every Replace / Append that goes through the loudness condition keeps a private copy
// of its source WAV here, so a later change of the condition can re-render the staged
// audio instead of leaving the first gain baked in forever.
struct GainItem {
    Kind kind = KIND_NONE;
    int a = -1;             // PSPSND: segment; PSPBGM: track index
    int b = -1;             // PSPSND: sample index; PSPBGM: -1
    bool appended = false;  // added by Append (no original audio to replace)
    bool gain_on = false;   // whether the staged audio currently carries a gain
    bool man_on = false;    // v0.17.0: this row's own manual gain (row only, overrides auto)
    double man_db = 0.0;
    ipsaudio::LoudnessCond cond;  // condition used for the current render
    std::wstring src;       // private copy of the source WAV
    std::wstring item;      // label for the loading overlay
};
std::vector<GainItem> g_gain_items;
int g_gain_seq = 0;
std::wstring g_autoImportPath;  // probes: path used instead of the Import file dialog
bool loud_same(const ipsaudio::LoudnessCond& x, const ipsaudio::LoudnessCond& y);
void gain_clear();
void gain_forget(int a, int b);
void gain_apply_all(HWND hwnd);
int gain_selected();
ipsaudio::LoudnessCond gain_effective(const GainItem& it);
// v0.17.1: rebuilds the re-gain source of an import restored from a snapshot.
void gain_track_restored(Kind kind, int a, int b, bool appended, const std::wstring& item,
                         const uint8_t* audio, size_t len, uint32_t snd_rate);
Psbgm::Decoder ensureEmbeddedDecoder();

// The note currently shown in the edit box, so a selection change knows what to
// write back (and whether anything has to be written at all).
std::string g_selKind;
int g_selA = -1;
int g_selB = -1;
std::wstring g_selNote;

const int kLangComboId = 1009;
const int kNumColsMax = 9;
int g_numCols = 0;
std::vector<int> g_colW;

// 1002/1003 (play/stop) live inside the transport card, not in this row.
int ids[] = {1001, 1004, 1012, 1005, 1014, 1010, 1013, 1011, 1008};

// ---------------------------------------------------------------- flat theme
// The player uses a flat, light palette: white cards on a light grey page, one
// accent colour, no bevels and no grid lines.
const COLORREF kBg = RGB(0xF4, 0xF6, 0xF9);
const COLORREF kCard = RGB(0xFF, 0xFF, 0xFF);
const COLORREF kLine = RGB(0xE3, 0xE7, 0xED);
const COLORREF kText = RGB(0x1B, 0x1F, 0x24);
const COLORREF kMuted = RGB(0x6B, 0x72, 0x80);
const COLORREF kAccent = RGB(0x2F, 0x6B, 0xFF);
const COLORREF kAccentSoft = RGB(0xE4, 0xEC, 0xFF);
const COLORREF kTrackBg = RGB(0xE7, 0xEA, 0xEF);
const COLORREF kHover = RGB(0xF0, 0xF3, 0xF8);

const int kSeekId = 1031;
const int kTimeId = 1030;
const int kLoopModeId = 1028;

// Seek bar state (frames = samples of the decoded clip).
HWND g_seek = nullptr;
HWND g_timeLabel = nullptr;
std::wstring g_timeText;  // last text pushed to g_timeLabel
HWND g_loopModeChk = nullptr;
bool g_loopMode = false;
uint32_t g_seekTotal = 0;   // frames of the loaded/playing clip
uint32_t g_seekRate = 44100;  // sample rate of the clip on the seek bar
std::uint32_t g_seekPos = 0;      // frames played so far
bool g_seekWasPlaying = false;    // edge detector for the transport tick
uint32_t g_seekDrag = 0;    // frame under the mouse while dragging
size_t g_loopA = 0;
size_t g_loopB = 0;
bool g_hasA = false;
bool g_hasB = false;
bool g_dragging = false;

// ---- tabs: the PSPSND page and the PSPBGM page hold independent documents
int g_tab = 0;  // 0 = PSPSND page, 1 = PSPBGM page
// Per-tab list viewport memory: switching pages (or rebuilding the list after an
// edit) must leave the user where they were instead of jumping back to row 0.
int g_top_tab[3] = {0, 0, 0};
int g_sel_tab[3] = {-1, -1, -1};
Kind g_kind_snd = KIND_NONE, g_kind_bgm = KIND_NONE, g_kind_other = KIND_NONE;
std::vector<std::pair<int, int>> g_rows_snd, g_rows_bgm, g_rows_other;
std::set<std::pair<int, int>> g_applied, g_applied_snd, g_applied_bgm, g_applied_other;
ipsaudio::Marks g_marks;
int g_markRow = -1;
const COLORREF kRed = RGB(0xE5, 0x48, 0x4D);
const COLORREF kGreen = RGB(0x2F, 0x9E, 0x67);
const COLORREF kSelBg = RGB(0xC7, 0xDA, 0xFF);
COLORREF mark_color(int m) {
    switch (m) {
        case 1: return RGB(0xFF, 0xD9, 0xD9);  // to change
        case 2: return RGB(0xFF, 0xE9, 0xC2);  // to investigate
        case 3: return RGB(0xD6, 0xF2, 0xDE);  // interesting
    }
    return kCard;
}

// A washed-out version of the mark colour for the remaining columns of a marked row, so the
// state reads at a glance without making the text hard to read.
COLORREF mark_pale(int m) {
    const COLORREF c = mark_color(m);
    const auto mix = [](int v, int w) { return (v + 2 * w) / 3; };
    return RGB(mix(GetRValue(c), 255), mix(GetGValue(c), 255), mix(GetBValue(c), 255));
}

// Saturated version, used as the text colour of the number when the row is selected: the
// control paints its own selection background after this stage, so only the text survives.
COLORREF mark_ink(int m) {
    switch (m) {
        case 1: return RGB(0xC0, 0x39, 0x2B);
        case 2: return RGB(0xB9, 0x77, 0x0E);
        case 3: return RGB(0x1E, 0x84, 0x49);
    }
    return kText;
}

void fill_color(HDC dc, const RECT& r, COLORREF c) {
    HBRUSH b = CreateSolidBrush(c);
    FillRect(dc, &r, b);
    DeleteObject(b);
}

void frame_color(HDC dc, const RECT& r, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void round_box(HDC dc, RECT r, int rad, COLORREF fill, COLORREF border) {
    HBRUSH b = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, b);
    HGDIOBJ op = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, rad * 2, rad * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(pen);
}

void draw_text(HDC dc, RECT r, const wchar_t* text, COLORREF color, UINT fmt) {
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &r, fmt | DT_NOPREFIX);
}

// Flat button painting (all buttons are BS_OWNERDRAW).
void paint_button(const DRAWITEMSTRUCT* d) {
    RECT r = d->rcItem;
    wchar_t text[128] = L"";
    GetWindowTextW(d->hwndItem, text, 128);
    const bool tabBtn = (d->CtlID == 1040 || d->CtlID == 1041 || d->CtlID == 1042);
    const bool primary = (d->CtlID == 1002 || d->CtlID == 3009);
    const bool pressed = (d->itemState & ODS_SELECTED) != 0;
    const bool disabled = (d->itemState & ODS_DISABLED) != 0;
    const bool focus = (d->itemState & ODS_FOCUS) != 0;
    COLORREF bg = primary ? kAccent : kCard;
    COLORREF fg = primary ? RGB(255, 255, 255) : kText;
    COLORREF border = primary ? kAccent : kLine;
    if (tabBtn) {
        const bool activeTab = ((d->CtlID == 1040) ? 0 : (d->CtlID == 1041) ? 1 : 2) == g_tab;
        bg = activeTab ? kAccentSoft : kCard;
        fg = activeTab ? kAccent : kMuted;
        border = activeTab ? kAccentSoft : kLine;
    }
    if (primary && pressed) bg = RGB(0x24, 0x55, 0xCC);
    if (!primary && pressed) bg = RGB(0xE9, 0xEE, 0xF7);
    if (disabled) {
        bg = kCard;
        fg = RGB(0xB4, 0xBA, 0xC4);
        border = kLine;
    }
    fill_color(d->hDC, r, kBg);  // clear the corners of the rounded box
    round_box(d->hDC, r, (d->CtlID == 1002 || d->CtlID == 3009) ? 10 : 6, bg, border);
    RECT tr = r;
    draw_text(d->hDC, tr, text, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (focus) {
        RECT fr = r;
        InflateRect(&fr, -3, -3);
        HBRUSH b = (HBRUSH)GetStockObject(NULL_BRUSH);
        HPEN pen = CreatePen(PS_DOT, 1, primary ? RGB(255, 255, 255) : kAccent);
        HGDIOBJ ob = SelectObject(d->hDC, b);
        HGDIOBJ op = SelectObject(d->hDC, pen);
        RoundRect(d->hDC, fr.left, fr.top, fr.right, fr.bottom, 12, 12);
        SelectObject(d->hDC, ob);
        SelectObject(d->hDC, op);
        DeleteObject(pen);
    }
}

// ------------------------------------------------ seek bar (custom control)
// Draws the played position, the A..B loop region and a draggable handle.  In
// loop mode a click sets A, the next click sets B, and the third click starts a
// new A - so a loop can be defined without typing numbers.
const wchar_t* kSeekClass = L"IPSAudioSeekClass";

int seek_left() { return 10; }
int seek_right(HWND h) {
    RECT rc;
    GetClientRect(h, &rc);
    return rc.right - 10;
}
int frame_to_x(HWND h, size_t frame) {
    const int l = seek_left(), r = seek_right(h);
    if (g_seekTotal == 0 || r <= l) return l;
    if (frame > g_seekTotal) frame = g_seekTotal;
    return l + (int)((long long)(r - l) * (long long)frame / (long long)g_seekTotal);
}
size_t x_to_frame(HWND h, int x) {
    const int l = seek_left(), r = seek_right(h);
    if (r <= l) return 0;
    if (x < l) x = l;
    if (x > r) x = r;
    return (size_t)((long long)(x - l) * (long long)g_seekTotal / (r - l));
}

void seek_paint(HWND h) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) {
        EndPaint(h, &ps);
        return;
    }
    // Double buffering: the bar is repainted ~30x per second, it must not flicker.
    HDC dc = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    fill_color(dc, rc, kCard);
    const int cy = (rc.bottom + rc.top) / 2;
    RECT track{seek_left(), cy - 4, seek_right(h), cy + 4};
    round_box(dc, track, 4, kTrackBg, kTrackBg);

    // A..B region first, then the played part on top.
    if (g_hasA) {
        const int ax = frame_to_x(h, g_loopA);
        const int bx = frame_to_x(h, g_hasB ? g_loopB : g_loopA);
        RECT lr{ax, track.top, bx > ax ? bx : ax + 1, track.bottom};
        round_box(dc, lr, 4, kAccentSoft, kAccentSoft);
    }
    const size_t pos = ipsaudio::ao_playing() ? ipsaudio::ao_position()
                                              : (size_t)(g_dragging ? g_seekDrag : 0);
    const int px = frame_to_x(h, pos);
    if (px > track.left) {
        RECT pr{track.left, track.top, px, track.bottom};
        round_box(dc, pr, 4, kAccent, kAccent);
    }
    // Handle.
    const int hy = cy;
    HBRUSH hb = CreateSolidBrush(RGB(255, 255, 255));
    HPEN hp = CreatePen(PS_SOLID, 2, kAccent);
    HGDIOBJ ob = SelectObject(dc, hb);
    HGDIOBJ op = SelectObject(dc, hp);
    Ellipse(dc, px - 7, hy - 7, px + 7, hy + 7);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(hb);
    DeleteObject(hp);

    // A / B markers with tiny captions.
    if (g_hasA) {
        const int ax = frame_to_x(h, g_loopA);
        const int bx = frame_to_x(h, g_hasB ? g_loopB : g_loopA);
        HPEN mk = CreatePen(PS_SOLID, 2, kAccent);
        HGDIOBJ o2 = SelectObject(dc, mk);
        MoveToEx(dc, ax, track.top - 8, nullptr);
        LineTo(dc, ax, track.bottom + 8);
        if (g_hasB) {
            MoveToEx(dc, bx, track.top - 8, nullptr);
            LineTo(dc, bx, track.bottom + 8);
        }
        SelectObject(dc, o2);
        DeleteObject(mk);
        RECT ar{ax - 8, rc.top, ax + 8, cy - 9};
        draw_text(dc, ar, L"A", kAccent, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);
        if (g_hasB) {
            RECT br{bx - 8, rc.top, bx + 8, cy - 9};
            draw_text(dc, br, L"B", kMuted, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);
        }
    }
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    DeleteDC(dc);
    EndPaint(h, &ps);
}

LRESULT CALLBACK seek_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT:
            seek_paint(h);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_LBUTTONDOWN: {
            SetFocus(h);
            SetCapture(h);
            g_dragging = true;
            const size_t f = x_to_frame(h, GET_X_LPARAM(lp));
            g_seekDrag = (uint32_t)f;
            if (g_loopMode) {
                if (!g_hasA || (g_hasA && g_hasB)) {
                    g_loopA = f;
                    g_hasA = true;
                    g_hasB = false;
                    SendMessageW(GetParent(h), WM_APP + 10, 2, 0);
                } else {
                    g_loopB = f;
                    if (g_loopB < g_loopA) {
                        const size_t t = g_loopA;
                        g_loopA = g_loopB;
                        g_loopB = t;
                    }
                    g_hasB = true;
                    SendMessageW(GetParent(h), WM_APP + 10, 3, 0);
                }
            } else {
                SendMessageW(GetParent(h), WM_APP + 10, 1, (LPARAM)f);
            }
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (g_dragging) {
                const size_t f = x_to_frame(h, GET_X_LPARAM(lp));
                g_seekDrag = (uint32_t)f;
                if (g_loopMode && g_hasA && !g_hasB) {
                    g_loopB = f < g_loopA ? g_loopA : f;
                    InvalidateRect(h, nullptr, FALSE);
                } else if (!g_loopMode) {
                    SendMessageW(GetParent(h), WM_APP + 10, 1, (LPARAM)f);
                }
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP: {
            if (g_dragging) {
                g_dragging = false;
                ReleaseCapture();
                if (g_loopMode && g_hasA && !g_hasB) {
                    g_loopB = g_seekDrag < g_loopA ? g_loopA : g_seekDrag;
                    g_hasB = true;
                    SendMessageW(GetParent(h), WM_APP + 10, 3, 0);
                }
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        }
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS;
        case WM_KEYDOWN: {
            int dir = 0;
            if (wp == VK_LEFT) dir = -1;
            else if (wp == VK_RIGHT) dir = 1;
            if (!dir) break;
            if (GetKeyState(VK_SHIFT) < 0) dir *= 10;
            if (GetKeyState(VK_CONTROL) < 0) dir *= 100;
            SendMessageW(GetParent(h), WM_APP + 10, 4, (LPARAM)dir);
            return 0;
        }
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void seek_register_class(HINSTANCE inst) {
    static bool done = false;
    if (done) return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = seek_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = kSeekClass;
    RegisterClassW(&wc);
    done = true;
}


std::wstring widen(const std::string& s) { return ipsaudio::utf8_to_wide(s); }
std::string narrow(const std::wstring& w) { return ipsaudio::wide_to_utf8(w); }

void setStatus(const wchar_t* text) { SetWindowTextW(g_status, text); }

size_t pendingCount();
// --- v0.16.6: 修改记录 (edit records) -----------------------------------------
// Every edit channel emits one log line: 何时 / 何地 / 增改 / 删除 (see edit_record).
std::string current_path();
std::wstring leaf_name(const std::wstring& path);
std::wstring edit_stamp();
void edit_append0(std::wstring& parts, const std::wstring& p);
std::wstring edit_page();
std::wstring edit_file_of(const std::wstring& path);
std::wstring edit_where(const wchar_t* target);
std::wstring edit_row_label(const std::pair<int, int>& key);
std::wstring edit_where_row(const std::pair<int, int>& key);
std::wstring edit_pending_list();
std::wstring edit_loud_choice(const ipsaudio::LoudnessCond& c, bool manual_on);
std::wstring edit_loud_diff_text(const ipsaudio::LoudnessCond& oldc,
                                 const ipsaudio::LoudnessCond& newc);
void edit_record(const std::wstring& where, const std::wstring& added,
                 const std::wstring& removed);
void edit_record_write(const std::wstring& where, const std::wstring& added,
                       const std::wstring& removed, std::wstring& out);
void record_open(Kind kind, const std::wstring& file, const std::wstring& dropped);
void edit_record_rate(std::uint32_t base, std::uint32_t new_rate, std::uint32_t stored,
                      const std::pair<int, int>& key);
void flush_rate_record();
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

// Any audio file the decoder backend understands (PSPSND/PSPBGM imports use this).
const wchar_t* filter_audio() {
    static wchar_t buf[512];
    static bool done = false;
    if (!done) {
        _snwprintf(buf, 512,
                   L"%ls\0*.wav;*.mp3;*.flac;*.mp4;*.m4a;*.ogg;*.wma;*.aiff;*.aac;*.at3;*.at9\0\0",
                   T(ipsaudio::S_FILTER_AUDIO));
        done = true;
    }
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

// Plain seconds with three decimals, used where the UI prints a duration next
// to its sample count (e.g. "1.500 秒 / 33075 采样").
std::wstring fmt_secs(std::uint32_t samples, std::uint32_t rate) {
    if (rate == 0) return L"-";
    const std::uint64_t us = ((std::uint64_t)samples * 1000000ull + rate / 2) / rate;
    wchar_t buf[48];
    swprintf(buf, 48, L"%llu.%03llu", (unsigned long long)(us / 1000000ull),
             (unsigned long long)((us / 1000ull) % 1000ull));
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

// Reads a PCM/float WAV and converts it to 16-bit samples, keeping the channel
// count so previews stay stereo.  8/16/24/32-bit integer PCM and 32/64-bit IEEE
// float are all accepted: game rips are frequently 24-bit (e.g. YuzuSoft VAW
// banks), and refusing those made perfectly valid files look "unrecognised".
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
    uint16_t tag = 0, channels = 0, bits = 0, block_align = 0;
    uint32_t rate = 0;
    size_t data_off = 0, data_len = 0;
    while (pos + 8 <= b.size()) {
        uint32_t len = 0;
        std::memcpy(&len, &b[pos + 4], 4);
        const char* id = (const char*)&b[pos];
        if (std::memcmp(id, "fmt ", 4) == 0 && pos + 8 + 16 <= b.size()) {
            std::memcpy(&tag, &b[pos + 8], 2);
            std::memcpy(&channels, &b[pos + 10], 2);
            std::memcpy(&rate, &b[pos + 12], 4);
            std::memcpy(&block_align, &b[pos + 20], 2);
            std::memcpy(&bits, &b[pos + 22], 2);
            // WAVE_FORMAT_EXTENSIBLE: the real format is the first two bytes of
            // the SubFormat GUID at +24.
            if (tag == 0xFFFE && len >= 40 && pos + 8 + 26 <= b.size()) {
                std::memcpy(&tag, &b[pos + 8 + 24], 2);
            }
        } else if (std::memcmp(id, "data", 4) == 0) {
            data_off = pos + 8;
            data_len = len;
            if (data_off + data_len > b.size()) data_len = b.size() - data_off;
            break;
        }
        pos += 8 + len + (len & 1);
    }
    if (!channels || !rate || !data_len || !block_align || !bits) {
        if (err) *err = "wav has no usable fmt/data chunk";
        return false;
    }
    const size_t bps = bits / 8;
    if (!bps || block_align < channels * bps) {
        if (err) *err = "wav has an inconsistent block alignment";
        return false;
    }
    const size_t frames = data_len / block_align;
    if (!frames) {
        if (err) *err = "wav has no frames";
        return false;
    }
    if (!(tag == 1 || tag == 3)) {
        if (err) *err = "wav is neither integer PCM nor IEEE float";
        return false;
    }
    if (tag == 1 && !(bits == 8 || bits == 16 || bits == 24 || bits == 32)) {
        if (err) *err = "unsupported PCM bit depth";
        return false;
    }
    if (tag == 3 && !(bits == 32 || bits == 64)) {
        if (err) *err = "unsupported float bit depth";
        return false;
    }
    clip->rate = rate;
    clip->channels = channels;
    clip->frames = frames;
    clip->pcm.resize(frames * channels);
    const unsigned char* p = &b[data_off];
    for (size_t i = 0; i < frames * channels; ++i) {
        const unsigned char* q = p + i * bps;
        double v = 0.0;
        if (tag == 1) {
            if (bits == 8) v = ((int)q[0] - 128) / 128.0;
            else if (bits == 16) { int16_t t; std::memcpy(&t, q, 2); v = t / 32768.0; }
            else if (bits == 24) {
                int32_t t = (int32_t)((uint32_t)q[0] | ((uint32_t)q[1] << 8) |
                                      ((uint32_t)q[2] << 16));
                if (t & 0x800000) t |= (int32_t)0xFF000000;  // sign extend
                v = t / 8388608.0;
            } else { int32_t t; std::memcpy(&t, q, 4); v = t / 2147483648.0; }
        } else {
            if (bits == 32) { float t; std::memcpy(&t, q, 4); v = t; }
            else { double t; std::memcpy(&t, q, 8); v = t; }
        }
        if (v > 1.0) v = 1.0;
        if (v < -1.0) v = -1.0;
        clip->pcm[i] = (std::int16_t)(v * 32767.0 + (v >= 0 ? 0.5 : -0.5));
    }
    return true;
}

void rebuildColumns() {
    while (ListView_DeleteColumn(g_list, 0)) {
    }
    if (g_kind == KIND_OTHER) {
        // External files are never staged, so a state/op column would always be
        // blank; the space is better spent on the file name.
        const wchar_t* names[] = {T(ipsaudio::S_COL_ORD),    T(ipsaudio::S_COL_NAME),
                                  T(ipsaudio::S_COL_FORMAT), T(ipsaudio::S_COL_RATE),
                                  T(ipsaudio::S_COL_CH),     T(ipsaudio::S_COL_BITS),
                                  T(ipsaudio::S_COL_DUR)};
        const int widths[] = {52, 640, 74, 88, 56, 56, 92};
        g_numCols = 7;
        g_colW.assign(widths, widths + g_numCols);
        for (int i = 0; i < g_numCols; ++i) {
            LVCOLUMNW c{};
            c.mask = LVCF_TEXT | LVCF_WIDTH;
            c.pszText = (LPWSTR)names[i];
            c.cx = widths[i];
            ListView_InsertColumn(g_list, i, &c);
        }
        return;
    }
    if (g_kind == KIND_BGM) {
        const wchar_t* names[] = {T(ipsaudio::S_COL_ORD),      T(ipsaudio::S_COL_NAME),
                                  T(ipsaudio::S_COL_TRACK),    T(ipsaudio::S_COL_RATE),
                                  T(ipsaudio::S_COL_DUR),      T(ipsaudio::S_COL_LOOP_START),
                                  T(ipsaudio::S_COL_LOOP_END), T(ipsaudio::S_COL_LOOP_BODY),
                                  T(ipsaudio::S_COL_NOTE),     T(ipsaudio::S_COL_STATE),
                                  T(ipsaudio::S_COL_OP)};
        const int widths[] = {52, 230, 96, 78, 96, 112, 112, 100, 170, 40, 64};
        g_numCols = 11;
        g_colW.assign(widths, widths + g_numCols);
        for (int i = 0; i < g_numCols; ++i) {
            LVCOLUMNW c{};
            c.mask = LVCF_TEXT | LVCF_WIDTH;
            c.pszText = (LPWSTR)names[i];
            c.cx = widths[i];
            ListView_InsertColumn(g_list, i, &c);
        }
        return;
    }
    const wchar_t* names[] = {T(ipsaudio::S_COL_ORD),        T(ipsaudio::S_COL_NAME),
                              T(ipsaudio::S_COL_SEG),        T(ipsaudio::S_COL_IDX),
                              T(ipsaudio::S_COL_RATE),       T(ipsaudio::S_COL_BYTES),
                              T(ipsaudio::S_COL_DUR),        T(ipsaudio::S_COL_LOOP_START),
                              T(ipsaudio::S_COL_LOOP_END),   T(ipsaudio::S_COL_NOTE),
                              T(ipsaudio::S_COL_STATE),      T(ipsaudio::S_COL_OP)};
    const int widths[] = {52, 300, 58, 50, 88, 82, 76, 108, 108, 150, 40, 64};
    g_numCols = 12;
    g_colW.assign(widths, widths + g_numCols);
    for (int i = 0; i < g_numCols; ++i) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = (LPWSTR)names[i];
        c.cx = widths[i];
        ListView_InsertColumn(g_list, i, &c);
    }
}

void frame_color(HDC dc, const RECT& r, COLORREF color);
bool row_modified(int a, int b);
bool row_applied(int a, int b);
int row_mark(int a, int b);

// Owner-draw row painting.  The whole row is painted here, so a mark colour can
// never be covered by the control's own selection highlight (which is what made
// "right click a number -> pick a colour" look like a no-op).
void paint_row(const DRAWITEMSTRUCT* di) {
    const int row = (int)di->itemID;
    if (row < 0 || row >= (int)g_rows.size()) return;
    const std::pair<int, int> key = g_rows[row];
    const int mk = row_mark(key.first, key.second);
    const bool mod = row_modified(key.first, key.second);
    const bool app = row_applied(key.first, key.second);
    const bool sel =
        (ListView_GetItemState(g_list, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
    RECT r = di->rcItem;

    COLORREF bg = sel ? kSelBg : kCard;
    fill_color(di->hDC, r, bg);

    int x = r.left;
    for (int col = 0; col < g_numCols; ++col) {
        // Live width: dragging a header divider must move the owner-drawn
        // cells together with the header (g_colW keeps only the defaults).
        const int w = ListView_GetColumnWidth(g_list, col);
        RECT cell{x, r.top, x + w, r.bottom};
        if (col == 0 && mk) fill_color(di->hDC, cell, mark_color(mk));
        else if (mk) fill_color(di->hDC, cell, mark_pale(mk));
        else if (sel) fill_color(di->hDC, cell, kSelBg);

        wchar_t buf[512] = L"";
        LVITEMW it{};
        it.mask = LVIF_TEXT;
        it.iItem = row;
        it.iSubItem = col;
        it.pszText = buf;
        it.cchTextMax = 512;
        SendMessageW(g_list, LVM_GETITEMTEXTW, (WPARAM)row, (LPARAM)&it);

        COLORREF ink = kText;
        if (mk) ink = (col == 0) ? mark_ink(mk) : kText;
        else if (col == 0 && mod) ink = app ? kGreen : kRed;
        SetBkMode(di->hDC, TRANSPARENT);
        SetTextColor(di->hDC, ink);
        RECT tr = cell;
        tr.left += 6;
        tr.right -= 4;
        DrawTextW(di->hDC, buf, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        x += w;
    }

    // A selected row keeps its mark colour, so the selection is drawn as a thin
    // accent frame instead of a background wash.
    if (sel) {
        RECT fr = r;
        frame_color(di->hDC, fr, kAccent);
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
    const std::wstring note(buf);
    if (buf[0]) {
        g_notes.set(g_selKind.c_str(), g_selA, g_selB, buf);
    } else {
        g_notes.erase(g_selKind.c_str(), g_selA, g_selB);
    }
    const std::string side = g_selKind == "bgm" ? g_bg.path() : g_ps.path;
    std::string err;
    if (!g_notes.save(side, &err)) {
        logf("notes: save failed: %s", err.c_str());
    }
    // v0.16.6: 修改记录 for the note (增改 = old → new, or 删除 = the old note).
    {
        std::wstring where = g_selKind == "bgm" ? L"PSPBGM" : L"PSPSND";
        if (!side.empty()) where += L" · 文件 \"" + edit_file_of(widen(side)) + L"\"";
        if (g_selKind == "bgm") {
            where += L" · 轨 " + std::to_wstring(g_selA);
        } else {
            where += L" · 段 " + std::to_wstring(g_selA) + L" #" + std::to_wstring(g_selB);
            const std::string lbl = ipsaudio::snd_sample_label(g_selA, g_selB, 1);
            if (!lbl.empty()) where += L" \"" + widen(lbl) + L"\"";
        }
        const std::wstring old_t = g_selNote.empty() ? L"（空）" : L"\"" + g_selNote + L"\"";
        const std::wstring new_t = note.empty() ? L"（空）" : L"\"" + note + L"\"";
        if (note.empty()) {
            edit_record(where, L"", L"备注：" + old_t);
        } else {
            edit_record(where, L"备注：" + old_t + L" → " + new_t, L"");
        }
    }
    g_selNote = buf;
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

// Default value for the "Rate" field: BGM tracks are always 44100, PSPSND samples
// use the rate of the first entry (they are 16000/22050/32000 in this game).
std::uint32_t default_rate() {
    if (g_kind == KIND_BGM) return 44100;
    if (g_kind == KIND_SND) {
        for (const auto& sec : g_ps.sections) {
            for (const auto& smp : sec.samples) return smp.rate;
        }
    }
    return 44100;
}

void applyDefaultRate() {
    if (!g_rateEdit) return;
    // On the SND page updateEditors() shows the selected sample's own rate; the default
    // (first sample) only fills the field while nothing is selected.
    if (g_kind == KIND_SND && selRow() >= 0) return;
    wchar_t rb[32];
    swprintf(rb, 32, L"%u", default_rate());
    SetWindowTextW(g_rateEdit, rb);
}

// Rate dropdown on the SND page: 0 = "same as the original sample" (no override),
// 1 = "custom", in which case the rate field next to it is read and validated.
bool read_rate_mode(std::uint32_t* custom_rate, std::wstring* err) {
    if (custom_rate) *custom_rate = 0;
    if (!g_rateModeCombo || !IsWindowVisible(g_rateModeCombo)) return true;
    if (SendMessageW(g_rateModeCombo, CB_GETCURSEL, 0, 0) != 1) return true;
    wchar_t rb[32] = L"";
    if (g_rateEdit) GetWindowTextW(g_rateEdit, rb, 32);
    const long v = _wtol(rb);
    if (v < 4000 || v > 96000) {
        if (err) *err = T(ipsaudio::S_RATE_BAD);
        return false;
    }
    if (custom_rate) *custom_rate = (std::uint32_t)v;
    return true;
}

// Effective (pending-aware) values of a PSPSND sample: a staged audio replacement or a
// pending rate change wins over the stored fields, so the list and the rate editor show
// exactly what commit() would write.
std::uint32_t snd_eff_rate(const Sample& s) {
    const auto it = g_ps.over_rate.find({s.seg, s.index});
    if (it != g_ps.over_rate.end() && it->second) return it->second;
    return s.rate;
}
size_t snd_eff_bytes(const Sample& s) {
    const auto it = g_ps.over.find({s.seg, s.index});
    return it != g_ps.over.end() ? it->second.size() : (size_t)s.size;
}
struct EffLoop {
    bool has = false;
    uint32_t sf = 0;
    uint32_t ef = 0;
};
// Loop markers of the pending audio (a staged WAV / rate change carries its own 0x06/0x03
// flags), falling back to the stored sample's markers.
EffLoop snd_eff_loop(const Sample& s) {
    EffLoop r{s.has_loop, s.loop_start_frame, s.loop_end_frame};
    const auto it = g_ps.over.find({s.seg, s.index});
    if (it != g_ps.over.end() && it->second.size() >= 32) {
        Sample tmp = s;
        Pspsnd::scan_loop(it->second.data(), it->second.size(), &tmp);
        r.has = tmp.has_loop;
        r.sf = tmp.loop_start_frame;
        r.ef = tmp.loop_end_frame;
    }
    return r;
}

// ---------------------------------------------------------------------------
// v0.16.6: 修改记录 (edit record) helpers ------------------------------------
// Every edit channel writes one line through logf() describing what changed,
// where and when, plus what was removed:
//   修改记录 | 何时=YYYY-MM-DD HH:MM:SS | 何地=<page> · 文件 "<file>" · <target>
//            | 增改=<...> | 删除=<...>
// ---------------------------------------------------------------------------
std::wstring edit_stamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[32];
    swprintf(buf, 32, L"%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour,
             t.wMinute, t.wSecond);
    return buf;
}

void edit_append0(std::wstring& parts, const std::wstring& p) {
    if (p.empty()) return;
    if (!parts.empty()) parts += L"；";
    parts += p;
}

std::wstring edit_page() {
    switch (g_kind) {
        case KIND_SND: return L"PSPSND";
        case KIND_BGM: return L"PSPBGM";
        case KIND_OTHER: return L"外部格式";
        default: return L"未打开";
    }
}

std::wstring edit_file_of(const std::wstring& path) {
    const std::wstring n = leaf_name(path);
    return n.empty() ? path : n;
}

std::wstring edit_where(const wchar_t* target) {
    std::wstring w = edit_page();
    const std::string cp = current_path();
    if (!cp.empty()) w += L" · 文件 \"" + edit_file_of(widen(cp)) + L"\"";
    if (target && *target) w += L" · " + std::wstring(target);
    return w;
}

std::wstring edit_row_label(const std::pair<int, int>& key) {
    const int a = key.first, b = key.second;
    if (g_kind == KIND_BGM) return L"轨 " + std::to_wstring(a);
    if (g_kind == KIND_SND) {
        std::wstring t = L"段 " + std::to_wstring(a) + L" #" + std::to_wstring(b);
        const std::string lbl = ipsaudio::snd_sample_label(a, b, 1);
        if (!lbl.empty()) t += L" \"" + widen(lbl) + L"\"";
        return t;
    }
    return L"第 " + std::to_wstring(a + 1) + L" 行";
}

std::wstring edit_where_row(const std::pair<int, int>& key) {
    const std::wstring t = edit_row_label(key);
    return edit_where(t.c_str());
}

// "段 0 #0、段 1 #2" / "轨 3、轨 5": the rows that currently carry staged edits.
std::wstring edit_pending_list() {
    std::wstring out;
    auto sep = [&]() {
        if (!out.empty()) out += L"、";
    };
    if (g_kind == KIND_BGM) {
        for (const auto& t : g_bg.tracks()) {
            if (!g_bg.staged(t.index)) continue;
            sep();
            out += L"轨 " + std::to_wstring(t.index);
        }
    } else if (g_kind == KIND_SND) {
        for (const auto& kv : g_ps.over) {
            sep();
            out += L"段 " + std::to_wstring(kv.first.first) + L" #" +
                   std::to_wstring(kv.first.second);
        }
    }
    return out;
}

void edit_record_write(const std::wstring& where, const std::wstring& added,
                       const std::wstring& removed, std::wstring& out) {
    out = L"修改记录 | 何时=" + edit_stamp() + L" | 何地=" + where + L" | 增改=" +
          (added.empty() ? L"（无）" : added) + L" | 删除=" +
          (removed.empty() ? L"（无）" : removed);
}

void edit_record(const std::wstring& where, const std::wstring& added,
                 const std::wstring& removed) {
    // v0.16.6: a coalesced live rate edit is written before any later record so the
    // log keeps chronological order even when the rate field still has focus.
    if (g_rateLiveEdit) flush_rate_record();
    std::wstring line;
    edit_record_write(where, added, removed, line);
    logf("%s", narrow(line).c_str());
}

std::wstring edit_loud_choice(const ipsaudio::LoudnessCond& c, bool manual_on) {
    if (!c.enabled) return L"增益处理：按原文件（响度条件关闭）";
    if (c.manual && manual_on) {
        wchar_t b[64];
        swprintf(b, 64, L"手动增益 %.2f dB（优先于自动响度）", c.manual_db);
        return b;
    }
    wchar_t b[160];
    swprintf(b, 160,
             L"自动响度匹配（%ls，目标 %.2f dBFS ± %.2f dB，最大提升 %.2f dB，最大衰减 %.2f dB）",
             c.use_peak ? L"峰值 (Peak)" : L"有效值 (RMS)", c.target_db, c.tolerance_db,
             c.max_boost_db, c.max_cut_db);
    return b;
}

// Changes between two loudness conditions as one "old → new" list; empty when
// nothing changed, so pressing OK without touching anything writes no record.
std::wstring edit_loud_diff_text(const ipsaudio::LoudnessCond& oldc,
                                 const ipsaudio::LoudnessCond& newc) {
    std::wstring parts;
    auto flag = [&](bool o, bool n, const wchar_t* on, const wchar_t* off) {
        if (o == n) return;
        edit_append0(parts, n ? on : off);
    };
    flag(oldc.enabled, newc.enabled, L"启用自动响度调节", L"停用自动响度调节");
    if (oldc.use_peak != newc.use_peak)
        edit_append0(parts, std::wstring(L"测量指标：") +
                               (oldc.use_peak ? L"峰值 (Peak)" : L"有效值 (RMS)") + L" → " +
                               (newc.use_peak ? L"峰值 (Peak)" : L"有效值 (RMS)"));
    auto num = [&](double o, double n, const wchar_t* name, const wchar_t* unit) {
        if (o == n) return;
        wchar_t b[160];
        swprintf(b, 160, L"%ls：%.2f → %.2f %ls", name, o, n, unit);
        edit_append0(parts, b);
    };
    num(oldc.target_db, newc.target_db, L"目标值", L"dBFS");
    num(oldc.tolerance_db, newc.tolerance_db, L"允许范围", L"dB");
    num(oldc.max_boost_db, newc.max_boost_db, L"最大提升", L"dB");
    num(oldc.max_cut_db, newc.max_cut_db, L"最大衰减", L"dB");
    // v0.17.0: manual gain is per imported row; the row's own 修改记录 line carries it.
    flag(oldc.ceiling, newc.ceiling, L"峰值上限：启用", L"峰值上限：停用");
    num(oldc.ceiling_db, newc.ceiling_db, L"峰值上限值", L"dBFS");
    flag(oldc.snd_replace, newc.snd_replace, L"应用范围：PSPSND 替换 WAV 开",
         L"应用范围：PSPSND 替换 WAV 关");
    flag(oldc.snd_append, newc.snd_append, L"应用范围：PSPSND 追加 WAV 开",
         L"应用范围：PSPSND 追加 WAV 关");
    flag(oldc.bgm_replace, newc.bgm_replace, L"应用范围：PSPBGM 替换 WAV 开",
         L"应用范围：PSPBGM 替换 WAV 关");
    flag(oldc.bgm_append, newc.bgm_append, L"应用范围：PSPBGM 追加 WAV 开",
         L"应用范围：PSPBGM 追加 WAV 关");
    return parts;
}

void edit_record_rate(std::uint32_t base, std::uint32_t new_rate, std::uint32_t stored,
                      const std::pair<int, int>& key) {
    if (new_rate == base) return;
    std::wstring added, removed;
    wchar_t b[160];
    if (new_rate == stored) {
        swprintf(b, 160, L"取消自定义采样率：采样率 %u → %u Hz", (unsigned)base,
                 (unsigned)new_rate);
        added = b;
        swprintf(b, 160, L"自定义采样率 %u Hz", (unsigned)base);
        removed = b;
    } else {
        swprintf(b, 160, L"重采样：采样率 %u → %u Hz（原采样率 %u Hz）", (unsigned)base,
                 (unsigned)new_rate, (unsigned)stored);
        added = b;
        swprintf(b, 160, L"原采样率 %u Hz", (unsigned)base);
        removed = b;
    }
    edit_record(edit_where_row(key), added, removed);
}

// Emits the coalesced 修改记录 line for a live (typing) rate edit.  The live edit
// remembers the rate before the first keystroke, so typing 22050 → 24000 one key
// at a time still records a single "采样率 22050 → 24000 Hz" line.
void flush_rate_record() {
    if (!g_rateLiveEdit) return;
    const std::pair<int, int> key = g_rateEditKey;
    const std::uint32_t base = g_rateEditBase;
    g_rateLiveEdit = false;
    g_rateEditKey = {-1, -1};
    g_rateEditBase = 0;
    const Sample* sp = g_ps.find(key.first, key.second);
    if (!sp) return;
    edit_record_rate(base, snd_eff_rate(*sp), sp->rate, key);
}

// v0.16.6: 修改记录 for opening a container (doOpen): the new file and the staged edits
// the open discards.  Shared by doOpen() and the --edittest probe.
void record_open(Kind kind, const std::wstring& file, const std::wstring& dropped) {
    const bool bgm = (kind == KIND_BGM);
    wchar_t b[400];
    if (bgm)
        swprintf(b, 400, L"打开文件：%ls（PSPBGM，%d 轨）", edit_file_of(file).c_str(),
                 (int)g_bg.count());
    else
        swprintf(b, 400, L"打开文件：%ls（PSPSND，%zu 段 / %zu 样本）", edit_file_of(file).c_str(),
                 g_ps.sections.size(), g_ps.sample_count());
    // The page/file come from the arguments (not from the current window state), so the
    // same helper works in doOpen() and in the probe.
    std::wstring where = std::wstring(bgm ? L"PSPBGM" : L"PSPSND") + L" · 文件 \"" +
                         edit_file_of(file) + L"\"";
    if (!dropped.empty()) where += L" · 待应用修改";
    edit_record(where, b, dropped.empty() ? std::wstring()
                                          : (L"丢弃未保存的暂存修改（" + dropped + L"）"));
}

// Applies the rate dropdown / field to the selected PSPSND sample as a rate-only edit:
// "custom" resamples the sample's audio to the typed rate (then fills the list with the
// new rate and duration right away), "same as the original" drops a pending rate change.
// This is what makes the rate field work live and lets "Apply"/"Save" honour it without a
// WAV replacement.  Returns 1 when a rate edit was staged, 0 when nothing changed and -1
// when the typed value is invalid (a message box is shown only with show_error).
int applyRateField(HWND hwnd, bool show_error, bool live = false) {
    if (g_kind != KIND_SND || !g_rateModeCombo || !IsWindowVisible(g_rateModeCombo)) return 0;
    const int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) return 0;
    const int seg = g_rows[r].first, idx = g_rows[r].second;
    const Sample* sp = g_ps.find(seg, idx);
    if (!sp) return 0;
    const std::pair<int, int> key{seg, idx};
    const bool custom = SendMessageW(g_rateModeCombo, CB_GETCURSEL, 0, 0) == 1;
    const bool has_override = g_ps.over_rate.find(key) != g_ps.over_rate.end();
    // v0.16.6: the effective rate before this change, so the 修改记录 can show old → new.
    const std::uint32_t before_rate = snd_eff_rate(*sp);
    std::uint32_t want = sp->rate;
    if (custom) {
        std::wstring rerr;
        if (!read_rate_mode(&want, &rerr)) {
            if (show_error)
                MessageBoxW(hwnd, rerr.c_str(), T(ipsaudio::S_RATE), MB_ICONINFORMATION);
            return -1;
        }
        if (!want) return 0;
        if (want == before_rate) return 0;
    } else if (!has_override) {
        return 0;
    }
    ipsaudio::StageInfo si;
    std::string err;
    if (!g_ps.stage_rate(seg, idx, want, &si, &err)) {
        if (show_error) MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_RATE), MB_ICONERROR);
        return -1;
    }
    // Editing the rate makes the row a freshly staged edit again: it is no longer
    // "applied" until the user presses Apply.
    g_applied.erase(key);
    logf("gui: rate %d#%d -> %u Hz (custom=%d)", seg, idx, (unsigned)want, (int)custom);
    // v0.16.6: 修改记录 for the rate change.  A live (typing) edit is coalesced until
    // the field loses focus / the selection changes; one-shot edits record right away.
    if (live) {
        if (!g_rateLiveEdit || g_rateEditKey != key) {
            g_rateLiveEdit = true;
            g_rateEditKey = key;
            g_rateEditBase = before_rate;
        }
    } else if (!(g_rateLiveEdit && g_rateEditKey == key)) {
        edit_record_rate(before_rate, want, sp->rate, key);
    }
    const int top = ListView_GetTopIndex(g_list);
    g_rateBusy = true;
    fillList(top, r);
    g_rateBusy = false;
    return 1;
}

void updateEditors(bool forceRow) {
    flushNote();
    g_selKind.clear();
    g_selA = g_selB = -1;
    g_selNote.clear();
    const int row = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
    const bool has = row >= 0 && row < (int)g_rows.size();
    // v0.16.6: finish a coalesced live rate edit once the selection moves to another
    // row.  Not while applyRateField is refreshing the list (g_rateBusy held by it).
    if (g_rateLiveEdit && !g_rateBusy && (!has || g_rows[row] != g_rateEditKey))
        flush_rate_record();
    if (has) {
        const int a = g_rows[row].first, b = g_rows[row].second;
        g_selKind = (g_kind == KIND_OTHER) ? "" : ((g_kind == KIND_BGM) ? "bgm" : "pspsnd");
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
                     fmt_secs(t->music_loop_start(), t->rate).c_str(),
                     (unsigned)t->music_loop_start(), fmt_time(body, t->rate).c_str(),
                     fmt_secs(body, t->rate).c_str(), (unsigned)body);
            info = buf;
        } else if (t) {
            // A track without an smpl chunk plays once, but the A-B window can add
            // one: keep the editor reachable and say so in the info line.
            loopEditable = true;
            info = T(ipsaudio::S_AB_NO_LOOP);
        }
    } else if (g_kind == KIND_SND) {
        const Sample* sp = has ? g_ps.find(g_rows[row].first, g_rows[row].second) : nullptr;
        if (sp) {
            // Effective values: a pending WAV replacement / rate change carries its own
            // audio, rate and loop markers, so the editors show what commit() would write.
            const EffLoop lp = snd_eff_loop(*sp);
            const std::uint32_t er = snd_eff_rate(*sp);
            const std::uint32_t eframes = (std::uint32_t)(snd_eff_bytes(*sp) / 16);
            if (lp.has) {
                loopEditable = true;
                const std::uint32_t ls = lp.sf * 28u;
                const std::uint32_t le = lp.ef * 28u + 27u;
                const std::wstring cs = fmt_time(ls, er);
                const std::wstring ce = fmt_time(le, er);
                wcscpy(s, cs.c_str());
                wcscpy(e, ce.c_str());
                const std::uint32_t body = le - ls + 1;
                wchar_t buf[400];
                swprintf(buf, 400, T(ipsaudio::S_LOOP_INFO), cs.c_str(),
                         fmt_secs(ls, er).c_str(), (unsigned)ls, fmt_time(body, er).c_str(),
                         fmt_secs(body, er).c_str(), (unsigned)body);
                info = buf;
            } else {
                // doSaveLoop() can create a brand new loop from the two editors, so
                // they must stay usable even when the sample has no loop yet.  The
                // info line already tells the user to fill them in.
                loopEditable = true;
                wchar_t buf[400];
                swprintf(buf, 400, T(ipsaudio::S_LOOP_INFO_SND), (unsigned)(eframes * 28u));
                info = buf;
            }
        }
        // Rate: show the effective rate (a pending rate change included) and keep the
        // custom state while one is pending; a sample with no pending rate edit defaults
        // back to "same as original" and the field is disabled until "custom" is picked.
        const bool has_rate =
            has && g_ps.over_rate.find({g_rows[row].first, g_rows[row].second}) != g_ps.over_rate.end();
        const bool rateWasBusy = g_rateBusy;
        g_rateCustom = has_rate;
        g_rateBusy = true;
        if (g_rateModeCombo) SendMessageW(g_rateModeCombo, CB_SETCURSEL, has_rate ? 1 : 0, 0);
        EnableWindow(g_rateEdit, has_rate ? TRUE : FALSE);
        if (sp) {
            wchar_t rb[32];
            swprintf(rb, 32, L"%u", snd_eff_rate(*sp));
            SetWindowTextW(g_rateEdit, rb);
        } else if (g_rateModeCombo == nullptr) {
            // nothing to show
        }
        g_rateBusy = rateWasBusy;
    }
    if (g_loopInfo) {
        SetWindowTextW(g_loopInfo, info.c_str());
        ShowWindow(g_loopInfo, info.empty() ? SW_HIDE : SW_SHOW);
    }
    EnableWindow(g_loopStartEdit, loopEditable ? TRUE : FALSE);
    EnableWindow(g_loopEndEdit, loopEditable ? TRUE : FALSE);
    EnableWindow(GetDlgItem(g_hwnd, 1025), loopEditable ? TRUE : FALSE);
    SetWindowTextW(g_loopStartEdit, s);
    SetWindowTextW(g_loopEndEdit, e);
    syncTransportToSelection();
    (void)forceRow;
}


// Puts `row` back at the top of the viewport.  LVM_SCROLL works in pixels, so the
// target row is converted with the same height the list is drawn with; the
// control clamps to the last page by itself.
void scroll_list_to_row(int row) {
    if (!g_list || g_rows.empty()) return;
    const int last = (int)g_rows.size() - 1;
    if (row < 0) row = 0;
    if (row > last) row = last;
    const int cur = ListView_GetTopIndex(g_list);
    if (cur == row) return;
    SendMessageW(g_list, LVM_SCROLL, 0, (row - cur) * rowHeight());
}

void fillList(int keepTop, int keepSel) {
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

    if (g_kind == KIND_OTHER) {
        const auto& ents = g_other.entries;
        for (size_t row = 0; row < ents.size(); ++row) {
            const ipsaudio::OtherEntry& e = ents[row];
            std::wstring ord = std::to_wstring(row + 1);
            std::wstring name = widen(e.name);
            std::wstring fmt = widen(e.kind_name);
            std::wstring rate = e.rate ? std::to_wstring(e.rate) : std::wstring(L"-");
            std::wstring ch = e.channels ? std::to_wstring(e.channels) : std::wstring(L"-");
            std::wstring bits = e.bits ? std::to_wstring(e.bits) : std::wstring(L"-");
            wchar_t dbuf[32];
            if (e.duration > 0.0) swprintf(dbuf, 32, L"%.2f", e.duration);
            else wcscpy(dbuf, L"-");
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = (int)row;
            it.pszText = &ord[0];
            int i = (int)SendMessageW(g_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
            ListView_SetItemText(g_list, i, 1, &name[0]);
            ListView_SetItemText(g_list, i, 2, &fmt[0]);
            ListView_SetItemText(g_list, i, 3, &rate[0]);
            ListView_SetItemText(g_list, i, 4, &ch[0]);
            ListView_SetItemText(g_list, i, 5, &bits[0]);
            ListView_SetItemText(g_list, i, 6, dbuf);
            g_rows.emplace_back((int)row, 0);
        }
    } else if (g_kind == KIND_SND) {
        // DAT10/DAT12 cue table -> per-sample names (empty when nothing points here).
        ipsaudio::snd_index_build(g_ps);
        int row = 0;
        for (const auto& sec : g_ps.sections) {
            for (const auto& s : sec.samples) {
                const bool st = g_ps.staged(s.seg, s.index);
                // Pending edits win over the stored fields, so a staged WAV / rate change
                // is visible in the list right away (rate, bytes, duration, loop times).
                const std::uint32_t eff_rate = snd_eff_rate(s);
                const size_t eff_bytes = snd_eff_bytes(s);
                const EffLoop lp = snd_eff_loop(s);
                std::wstring ord = std::to_wstring(row + 1);
                if (st) ord = L"*" + ord;
                std::wstring seg = std::to_wstring(s.seg);
                std::wstring idx = std::to_wstring(s.index);
                std::wstring rate = std::to_wstring(eff_rate);
                std::wstring bytes = std::to_wstring(eff_bytes);
                const double nsamples =
                    lp.has ? (double)(lp.ef + 1) * 28.0 : (double)(eff_bytes / 16) * 28.0;
                double dur = eff_rate ? nsamples / eff_rate : 0.0;
                wchar_t dbuf[32];
                swprintf(dbuf, 32, L"%.2f", dur);
                std::wstring note = g_notes.get("pspsnd", s.seg, s.index);
                std::wstring cname;
                {
                    // Cap the aliases that share one record: a footstep section puts
                    // 22 names on record 0, which would blow the cell away.
                    const std::string nm = ipsaudio::snd_sample_label(s.seg, s.index, 3);
                    if (!nm.empty()) cname = widen(nm);
                }
                std::wstring ls = L"-", le = L"-";
                if (lp.has) {
                    ls = fmt_time(lp.sf * 28u, eff_rate);
                    le = fmt_time(lp.ef * 28u + 27u, eff_rate);
                }
                LVITEMW it{};
                it.mask = LVIF_TEXT;
                it.iItem = row;
                it.pszText = &ord[0];
                int i = (int)SendMessageW(g_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
                ListView_SetItemText(g_list, i, 1, cname.empty() ? (LPWSTR)L"" : &cname[0]);
                ListView_SetItemText(g_list, i, 2, &seg[0]);
                ListView_SetItemText(g_list, i, 3, &idx[0]);
                ListView_SetItemText(g_list, i, 4, &rate[0]);
                ListView_SetItemText(g_list, i, 5, &bytes[0]);
                ListView_SetItemText(g_list, i, 6, dbuf);
                ListView_SetItemText(g_list, i, 7, &ls[0]);
                ListView_SetItemText(g_list, i, 8, &le[0]);
                ListView_SetItemText(g_list, i, 9, note.empty() ? (LPWSTR)L"" : &note[0]);
                if (st) ListView_SetItemText(g_list, i, 10, (LPWSTR)T(ipsaudio::S_ST_MARK));
                if (st) ListView_SetItemText(g_list, i, 11, (LPWSTR)T(ipsaudio::S_OP_REVERT));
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
            std::wstring bname;
            if (const char* bn = ipsaudio::bgm_name_at(t.index)) bname = widen(bn);
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = (int)row;
            it.pszText = &ord[0];
            int i = (int)SendMessageW(g_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
            ListView_SetItemText(g_list, i, 1, bname.empty() ? (LPWSTR)L"" : &bname[0]);
            ListView_SetItemText(g_list, i, 2, &trk[0]);
            ListView_SetItemText(g_list, i, 3, &rate[0]);
            ListView_SetItemText(g_list, i, 4, &dur[0]);
            ListView_SetItemText(g_list, i, 5, &lstart[0]);
            ListView_SetItemText(g_list, i, 6, &lend[0]);
            ListView_SetItemText(g_list, i, 7, &lbody[0]);
            ListView_SetItemText(g_list, i, 8, note.empty() ? (LPWSTR)L"" : &note[0]);
            if (st) ListView_SetItemText(g_list, i, 9, (LPWSTR)T(ipsaudio::S_ST_MARK));
            if (st) ListView_SetItemText(g_list, i, 10, (LPWSTR)T(ipsaudio::S_OP_REVERT));
            g_rows.emplace_back(t.index, -1);
        }
    }
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);

    wchar_t hint[700];
    if (g_kind == KIND_OTHER) {
        swprintf(hint, 700, L"%ls%ls", widen(g_other.root).c_str(),
                 T(ipsaudio::S_NOTE_HINT_OTHER));
    } else if (g_kind == KIND_BGM) {
        swprintf(hint, 700, T(ipsaudio::S_NOTE_HINT_BGM), (int)g_bg.count());
    } else {
        swprintf(hint, 700, T(ipsaudio::S_NOTE_HINT), widen(g_ps.path).c_str());
    }
    SetWindowTextW(g_hint, hint);

    const size_t pend = pendingCount();
    wchar_t st[300];
    if (g_kind == KIND_OTHER) {
        swprintf(st, 300, T(ipsaudio::S_ST_SCANNED), (int)g_other.entries.size());
    } else if (g_kind == KIND_BGM) {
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
    applyDefaultRate();
    // Rebuilding the list resets the viewport to row 0.  Callers that rebuild
    // after an in-place edit pass the old top row / selected row so the user
    // keeps their place; opening new content leaves both at their defaults.
    if (keepTop >= 0) scroll_list_to_row(keepTop);
    if (keepSel >= 0 && keepSel < (int)g_rows.size()) selectRow(keepSel);
}

size_t pendingCount() {
    if (g_kind == KIND_BGM) return g_bg.pending();
    if (g_kind == KIND_SND) return g_ps.pending();
    return 0;
}

int rowHeight() { return ipsaudio::ui_font_height() + 10; }

// ------------------------------------------------------------------ tabs
const char* kind_key() { return g_tab == 0 ? "pspsnd" : "bgm"; }

std::string current_path() {
    if (g_kind == KIND_BGM) return g_bg.path();
    if (g_kind == KIND_SND) return g_ps.path;
    if (g_kind == KIND_OTHER) return g_other.root;
    return std::string();
}

bool row_modified(int a, int b) {
    if (g_kind == KIND_OTHER) return false;
    if (g_kind == KIND_BGM) return g_bg.staged(a);
    if (g_kind == KIND_SND) return g_ps.staged(a, b);
    return false;
}
bool row_applied(int a, int b) { return g_applied.count(std::make_pair(a, b)) > 0; }
int row_mark(int a, int b) { return g_marks.get(kind_key(), a, b); }

void switchTab(int tab) {
    if (tab == g_tab) return;
    flushNote();
    flush_rate_record();
    // v0.16.4: switching pages keeps unsaved edits in memory and never asks.
    doStop();
    // Park the page we are leaving (and remember where it was scrolled to).
    v17_park_tab();
    if (g_tab == 0) {
        g_kind_snd = g_kind;
        g_rows_snd = g_rows;
        g_applied_snd = g_applied;
    } else if (g_tab == 1) {
        g_kind_bgm = g_kind;
        g_rows_bgm = g_rows;
        g_applied_bgm = g_applied;
    } else {
        g_kind_other = g_kind;
        g_rows_other = g_rows;
        g_applied_other = g_applied;
    }
    g_tab = tab;
    g_kind = (tab == 0) ? g_kind_snd : (tab == 1 ? g_kind_bgm : g_kind_other);
    g_rows = (tab == 0) ? g_rows_snd : (tab == 1 ? g_rows_bgm : g_rows_other);
    g_applied = (tab == 0) ? g_applied_snd : (tab == 1 ? g_applied_bgm : g_applied_other);
    // Sidecars: reload the target page's notes/marks.  When the target page has
    // no file yet there is nothing to load, so leave the in-memory state alone
    // (the pending edits of the page we just left stay reachable).
    const std::string p = current_path();
    if (!p.empty()) {
        g_marks = ipsaudio::Marks();
        g_notes = Notes();
        g_marks.load(p);
        g_notes.load(p);
    }
    g_selKind.clear();
    g_selA = g_selB = -1;
    g_selNote.clear();
    if (g_hwnd) {
        applyKindLabels(g_hwnd);
        layout(g_hwnd);
    }
    fillList(g_top_tab[tab], g_sel_tab[tab]);
    InvalidateRect(g_hwnd, nullptr, FALSE);
    logf("gui: tab -> %d (kind=%d)", g_tab, (int)g_kind);
}

// Puts one row back into its original, unmodified state.
void revertRow(int row) {
    if (row < 0 || row >= (int)g_rows.size()) return;
    const std::pair<int, int> key = g_rows[row];
    const std::wstring row_label = edit_row_label(key);
    // v0.16.6: only a row that really carries a staged edit has something to record.
    const size_t pend_before = pendingCount();
    if (g_kind == KIND_BGM) {
        g_bg.unstage(key.first);
    } else if (g_kind == KIND_SND) {
        g_ps.unstage(key.first, key.second);
    }
    g_applied.erase(key);
    gain_forget(key.first, key.second);
    if (pendingCount() < pend_before)
        edit_record(edit_where_row(key), L"还原该行：撤销待应用的修改（放弃修改）",
                    L"暂存修改：" + row_label);
    fillList(ListView_GetTopIndex(g_list), selRow());
    std::wstring what = std::to_wstring(key.first);
    if (g_kind == KIND_SND) what += L" #" + std::to_wstring(key.second);
    wchar_t st[300];
    swprintf(st, 300, T(ipsaudio::S_ST_REVERTED), what.c_str());
    setStatus(st);
    logf("gui: revert row %d", row);
}

RECT card_rect(HWND hwnd);

// Height of the branch-tab row: 0 when no branch button is shown.  The
// transport card and the action row both start below this row, so the card has
// to move down whenever the branch tabs appear.
int branch_row_h(HWND hwnd) {
    for (int i = 0; i < kBranchBtns; ++i) {
        HWND b = GetDlgItem(hwnd, kBranchBtnBase + i);
        if (b && (GetWindowLongW(b, GWL_STYLE) & WS_VISIBLE)) return rowHeight() + 8 + 8;
    }
    return 0;
}

void layout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int pad = 14, gap = 6;
    const int btnH = rowHeight() + 12;
    const int btnW = 104;

    // ---- tab row: the PSPSND page and the PSPBGM page
    const int tabH = rowHeight() + 8;
    int tx = pad;
    for (int id : {1040, 1041, 1042}) {
        HWND b = GetDlgItem(hwnd, id);
        if (!b) continue;
        MoveWindow(b, tx, pad, 108, tabH, TRUE);
        tx += 108 + gap;
    }
    int actionY = pad + tabH + 8;
    const int branchH = branch_row_h(hwnd);
    if (branchH > 0) {
        int bxx = pad;
        for (int i = 0; i < kBranchBtns; ++i) {
            HWND b = GetDlgItem(hwnd, kBranchBtnBase + i);
            if (!b || !IsWindowVisible(b)) continue;
            MoveWindow(b, bxx, actionY, 132, tabH, TRUE);
            bxx += 132 + gap;
        }
        actionY += branchH;
    }

    // ---- action row
    int bx = pad;
    for (int id : ids) {
        HWND b = GetDlgItem(hwnd, id);
        if (!b || !IsWindowVisible(b)) continue;
        MoveWindow(b, bx, actionY, btnW, btnH, TRUE);
        bx += btnW + gap;
    }
    MoveWindow(g_langBox, rc.right - pad - 124, actionY + 4, 124, 220, TRUE);

    // ---- transport card: big play + stop, elapsed/total, then the seek bar
    const RECT card = card_rect(hwnd);
    const int playW = 56;
    const int innerTop = card.top + 14;
    HWND play = GetDlgItem(hwnd, 1002);
    HWND stop = GetDlgItem(hwnd, 1003);
    if (play) MoveWindow(play, card.left + 14, innerTop, playW, playW, TRUE);
    if (stop) MoveWindow(stop, card.left + 14 + playW + 8, innerTop, playW, playW, TRUE);
    const int textX = card.left + 14 + (playW + 8) * 2;
    MoveWindow(g_timeLabel, textX, innerTop + (playW - rowHeight()) / 2, 150, rowHeight(), TRUE);
    const int seekX = textX + 150 + 14;
    const int seekRight = card.right - 14;
    MoveWindow(g_seek, seekX, innerTop + 10, seekRight - seekX, 30, TRUE);
    const int chkY = innerTop + 10 + 30 + 8;
    MoveWindow(g_loopModeChk, seekX, chkY, 320, rowHeight(), TRUE);
    if (g_loopChk && IsWindowVisible(g_loopChk))
        MoveWindow(g_loopChk, seekX, chkY, 280, rowHeight(), TRUE);
    // The loop info line ("intro 0.234 s / 10320 samples - loop length ...") is
    // long, so it owns a full-width row under the two check boxes.
    if (g_loopInfo && IsWindowVisible(g_loopInfo)) {
        const int infoY = chkY + rowHeight() + 6;
        MoveWindow(g_loopInfo, seekX, infoY, seekRight - seekX, rowHeight(), TRUE);
    }
    if (g_meter && IsWindowVisible(g_meter)) {
        const int meterY = chkY + rowHeight() + 6 + rowHeight() + 6;
        MoveWindow(g_meter, seekX, meterY, seekRight - seekX, 40, TRUE);
    }

    // ---- note + loop editors: note+save, loop start/end+save, rate at the far right
    const int row3 = card.bottom + 10;
    const int editH = rowHeight() + 8;
    const bool hasEditorRow = (g_kind == KIND_SND || g_kind == KIND_BGM);
    int x = pad;
    MoveWindow(g_noteLabel, x, row3 + 4, 44, rowHeight(), TRUE);
    x += 46;
    const int noteW = 300;
    MoveWindow(g_noteEdit, x, row3, noteW, editH, TRUE);
    x += noteW + gap;
    MoveWindow(GetDlgItem(hwnd, 1021), x, row3, 102, editH, TRUE);
    x += 102 + 14;
    if (g_kind != KIND_NONE) {
        // The A/B loop points live in their own modal window now (openLoopDialog);
        // the inline start/end editors stay hidden and this button opens the editor.
        MoveWindow(GetDlgItem(hwnd, 1025), x, row3, 136, editH, TRUE);
        x += 136 + 14;
    }
    if (IsWindowVisible(GetDlgItem(hwnd, kLoudBtnId))) {
        MoveWindow(GetDlgItem(hwnd, kLoudBtnId), x, row3, 132, editH, TRUE);
        x += 132 + 8;
    }
    const bool snapVisible = IsWindowVisible(GetDlgItem(hwnd, kSnapBtnId)) != FALSE;
    if (snapVisible) {
        // On the container pages the button sits in the note row, after the A/B and
        // loudness buttons.  The Other page has no note row: its single row is the
        // hint line, so the button goes to the right and the hint keeps the left.
        const int snapX = hasEditorRow ? x : (rc.right - pad - 132);
        MoveWindow(GetDlgItem(hwnd, kSnapBtnId), snapX, row3, 132, editH, TRUE);
        if (hasEditorRow) x += 132 + 8;
    }
    const int rateEditW = 74;
    const int rateEditX = card.right - rateEditW;
    if (g_rateEdit) {
        MoveWindow(g_rateEdit, rateEditX, row3, rateEditW, editH, TRUE);
        MoveWindow(g_rateLabel, rateEditX - 52, row3 + 4, 50, rowHeight(), TRUE);
        if (g_rateModeCombo)
            MoveWindow(g_rateModeCombo, rateEditX - 52 - 8 - 128, row3, 128, 120, TRUE);
        // visibility is owned by applyKindLabels (container pages only)
    }

    // ---- hint line + list + status
    const int hintY = hasEditorRow ? (row3 + editH + 6) : row3;
    const int hintW = snapVisible ? (rc.right - 2 * pad - (hasEditorRow ? 0 : (132 + 8)))
                                  : (rc.right - 2 * pad);
    MoveWindow(g_hint, pad, hintY, hintW, rowHeight(), TRUE);
    const int top = hintY + rowHeight() + 6;
    const int statusH = rowHeight() + 8;
    MoveWindow(g_list, pad, top, rc.right - 2 * pad, rc.bottom - top - statusH - 2, TRUE);
    MoveWindow(g_status, 0, rc.bottom - statusH, rc.right, statusH, TRUE);
}



void closeCurrent() {
    flushNote();
    flush_rate_record();
    g_rateLiveEdit = false;
    g_rateEditKey = {-1, -1};
    g_rateEditBase = 0;
    PlaySoundW(nullptr, nullptr, 0);
    g_ps.clear_pending();
    g_bg.clear_pending();
    gain_clear();
    g_notes = Notes();
    g_kind = KIND_NONE;
    g_rows.clear();
}

// Vista+ folder picker.  BIF_NEWDIALOGSTYLE (the classic shell dialog) silently
// fails unless the thread has initialised COM, which is exactly what made
// "Open…" on the Other page look dead.  IFileOpenDialog has no such trap and is
// the dialog users expect for "pick a folder".
bool pick_folder(HWND owner, std::wstring* out) {
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dlg));
    if (FAILED(hr) || !dlg) {
        logf("pick_folder: CoCreateInstance failed hr=0x%08lx", (unsigned long)hr);
        return false;
    }
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    }
    const std::wstring startDir = v17_pref_dir("dir_other");
    if (!startDir.empty()) {
        IShellItem* folder = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(startDir.c_str(), nullptr,
                                                  IID_PPV_ARGS(&folder))) && folder) {
            dlg->SetFolder(folder);
            folder->Release();
        }
    }
    bool ok = false;
    hr = dlg->Show(owner);
    if (SUCCEEDED(hr)) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR psz = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                *out = psz;
                CoTaskMemFree(psz);
                ok = true;
            }
            item->Release();
        }
    } else {
        logf("pick_folder: Show hr=0x%08lx", (unsigned long)hr);
    }
    dlg->Release();
    return ok;
}

// Classic fallback (also used when COM is unavailable).
bool pick_folder_classic(HWND owner, std::wstring* out) {
    const std::wstring startDir = v17_pref_dir("dir_other");
    wchar_t initBuf[MAX_PATH] = L"";
    if (!startDir.empty()) wcsncpy(initBuf, startDir.c_str(), MAX_PATH - 1);
    BROWSEINFOW bi{};
    bi.hwndOwner = owner;
    bi.lpszTitle = T(ipsaudio::S_OPEN_FOLDER);
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_USENEWUI;
    bi.pszDisplayName = initBuf;
    bi.lpfn = [](HWND h, UINT m, LPARAM lp, LPARAM) -> int {
        if (m == BFFM_INITIALIZED && lp) SendMessageW(h, BFFM_SETSELECTIONW, TRUE, lp);
        return 0;
    };
    bi.lParam = (LPARAM)initBuf;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return false;
    wchar_t dir[MAX_PATH] = L"";
    const BOOL got = SHGetPathFromIDListW(pidl, dir);
    CoTaskMemFree(pidl);
    if (!got || !dir[0]) return false;
    *out = dir;
    return true;
}

std::wstring leaf_name(const std::wstring& dir) {
    std::wstring s = dir;
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    const size_t p = s.find_last_of(L"\\/");
    return (p == std::wstring::npos) ? s : s.substr(p + 1);
}

std::wstring parent_dir(const std::wstring& dir) {
    std::wstring s = dir;
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    const size_t p = s.find_last_of(L"\\/");
    if (p == std::wstring::npos || p < 2) return std::wstring();
    std::wstring up = s.substr(0, p);
    if (up.size() == 2 && up[1] == L':') up += L'\\';
    return up;
}

std::vector<std::wstring> list_subdirs(const std::wstring& dir) {
    std::vector<std::wstring> out;
    std::wstring pat = dir;
    if (!pat.empty() && pat.back() != L'\\' && pat.back() != L'/') pat += L'\\';
    pat += L"*";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(pat.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        std::wstring full = dir;
        if (!full.empty() && full.back() != L'\\' && full.back() != L'/') full += L'\\';
        full += fd.cFileName;
        out.push_back(full);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(out.begin(), out.end());
    return out;
}

// Scans `dir` and makes it the current "Other" page content.
bool openOtherDir(HWND hwnd, const std::wstring& dir) {
    ipsaudio::OtherScan scan;
    std::string err;
    logf("gui: other scan '%s'", narrow(dir).c_str());
    if (!ipsaudio::other_scan(narrow(dir), &scan, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_OPENFAIL), MB_ICONERROR);
        return false;
    }
    // v0.16.4: switching to the Other page keeps unsaved edits in memory and
    // never asks: park the page we are leaving (its pending state stays in
    // g_ps / g_bg), then switch.
    flushNote();
    doStop();
    PlaySoundW(nullptr, nullptr, 0);
    if (g_kind != KIND_OTHER) v17_park_tab();
    g_other = scan;
    g_kind = KIND_OTHER;
    g_kind_other = KIND_OTHER;
    g_tab = 2;
    g_rows.clear();
    g_rows_other.clear();
    g_applied.clear();
    g_applied_other.clear();
    g_top_tab[2] = 0;
    g_sel_tab[2] = -1;
    applyKindLabels(hwnd);
    layout(hwnd);
    fillList();
    ipsaudio::pref_set(g_exePath.c_str(), "dir_other", narrow(dir));
    logf("gui: other scanned %zu file(s)", g_other.entries.size());
    return true;
}

// Rebuilds the branch tab row from the currently scanned folder.
void refresh_branches(HWND hwnd) {
    g_branchTarget.clear();
    for (int i = 0; i < kBranchBtns; ++i) {
        if (HWND b = GetDlgItem(hwnd, kBranchBtnBase + i)) ShowWindow(b, SW_HIDE);
    }
    if (g_kind == KIND_OTHER && g_other.is_dir) {
        const std::wstring rootW = widen(g_other.root);
        const std::wstring up = parent_dir(rootW);
        if (!up.empty()) g_branchTarget.push_back(up);
        for (const std::wstring& d : list_subdirs(rootW)) {
            if ((int)g_branchTarget.size() >= kBranchBtns) break;
            g_branchTarget.push_back(d);
        }
        for (size_t i = 0; i < g_branchTarget.size(); ++i) {
            HWND b = GetDlgItem(hwnd, kBranchBtnBase + (int)i);
            if (!b) continue;
            std::wstring label = leaf_name(g_branchTarget[i]);
            if (label.size() > 15) label = label.substr(0, 14) + L"\u2026";
            if (i == 0 && !up.empty()) label = L"\u2190 " + label;
            SetWindowTextW(b, label.c_str());
            ShowWindow(b, SW_SHOW);
        }
        logf("gui: branches %zu", g_branchTarget.size());
    }
    // The branch row changes the height of everything above the transport card,
    // so re-lay out here instead of relying on the caller's ordering.
    layout(hwnd);
}

void doOpen(HWND hwnd) {
    if (g_tab == 2) {
        // Other page: pick a folder (game audio banks are folder-shaped).
        std::wstring dir;
        // The classic shell tree dialog is what the 0.13.0 build used, and it is
        // the style the user prefers, so try it first.
        if (!pick_folder_classic(hwnd, &dir) && !pick_folder(hwnd, &dir)) {
            logf("gui: folder picker returned nothing");
            return;
        }
        openOtherDir(hwnd, dir);
        return;
    }
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_all();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    v17_init_dir(&ofn, "dir_open");
    if (!GetOpenFileNameW(&ofn)) return;
    v17_remember_dir("dir_open", std::wstring(file));
    // v0.16.1: opening a container replaces only THAT container.  Edits staged
    // on the other page (PSPSND vs PSPBGM) stay in memory and remain reachable
    // from their own tab, so the prompt counts both pages and nothing of the
    // other page is discarded by closeCurrent().
    const size_t pend_total = g_ps.pending() + g_bg.pending();
    if (pend_total) {
        wchar_t q[256];
        swprintf(q, 256, T(ipsaudio::S_CONFIRM_DISCARD), (int)pend_total);
        if (MessageBoxW(hwnd, q, T(ipsaudio::S_TITLE_CONFIRM), MB_ICONWARNING | MB_YESNO) != IDYES)
            return;
    }
    // v0.16.6: capture the staged edits on both pages before loading, so the 修改记录
    // line can say exactly which edits the load of this container discards.
    std::wstring drop_snd, drop_bgm;
    for (const auto& kv : g_ps.over) {
        if (!drop_snd.empty()) drop_snd += L"、";
        drop_snd += L"段 " + std::to_wstring(kv.first.first) + L" #" +
                    std::to_wstring(kv.first.second);
    }
    for (const auto& t : g_bg.tracks()) {
        if (!g_bg.staged(t.index)) continue;
        if (!drop_bgm.empty()) drop_bgm += L"、";
        drop_bgm += L"轨 " + std::to_wstring(t.index);
    }
    flushNote();
    doStop();
    PlaySoundW(nullptr, nullptr, 0);
    v17_park_tab();
    std::string path = narrow(file);
    Kind kind = sniff(path);
    std::string err;
    logf("gui: open request '%s' (sniffed kind=%d)", path.c_str(), (int)kind);
    if (kind == KIND_BGM) {
        if (!g_bg.load(path, &err)) kind = KIND_NONE;
    } else if (kind == KIND_SND) {
        g_ps.clear_pending();
        if (!g_ps.load(path, &err)) kind = KIND_NONE;
    } else {
        // Unknown header: try both parsers, they both have raw fallbacks.
        if (g_bg.load(path, &err)) {
            kind = KIND_BGM;
        } else {
            g_ps.clear_pending();
            if (g_ps.load(path, &err)) kind = KIND_SND;
        }
    }
    if (kind == KIND_NONE) {
        std::wstring msg = widen(err) + T(ipsaudio::S_LABEL_LOG) + widen(ipsaudio::log_path());
        logf("gui: open failed: %s", err.c_str());
        MessageBoxW(hwnd, msg.c_str(), T(ipsaudio::S_TITLE_OPENFAIL), MB_ICONERROR);
        return;
    }
    g_kind = kind;
    g_tab = (kind == KIND_BGM) ? 1 : 0;
    if (g_tab == 0) {
        g_kind_snd = kind;
        g_applied_snd.clear();
        g_top_tab[0] = 0;
        g_sel_tab[0] = -1;
    } else {
        g_kind_bgm = kind;
        g_applied_bgm.clear();
        g_top_tab[1] = 0;
        g_sel_tab[1] = -1;
    }
    g_applied.clear();
    g_rows.clear();
    g_marks = ipsaudio::Marks();
    g_marks.load(kind == KIND_BGM ? g_bg.path() : g_ps.path);
    g_notes.load(kind == KIND_BGM ? g_bg.path() : g_ps.path);
    logf("gui: opened kind=%d notes=%zu", (int)kind, g_notes.size());

    const BOOL bgm = (g_kind == KIND_BGM);
    if (bgm && !g_decoder.ok()) {
        g_decoder = ensureEmbeddedDecoder();
        if (!g_decoder.ok())
            g_decoder = Psbgm::find_decoder(exeDir(), ipsaudio::pref_get(g_exePath.c_str(), "decoder"));
    }
    ipsaudio::ui_font_apply(hwnd);
    applyKindLabels(hwnd);
    layout(hwnd);
    fillList();
    if (kind == KIND_SND) snd_capture_base();
    meter_reset();

    // v0.16.6: 修改记录 for opening a container (and the staged edits it discarded).
    record_open(kind, widen(path), (kind == KIND_BGM) ? drop_bgm : drop_snd);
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

// The editor ships its own decoder, so preview never needs an external tool.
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


// ---------------------------------------------------------------- transport bar
// The card at the top is a small player: a big play button, a stop button, the
// elapsed/total time and one full width seek bar.  Everything below is layout
// math shared by paint and layout so the card can be drawn as a rounded panel.
RECT card_rect(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int pad = 14;
    const int btnH = rowHeight() + 12;
    // The loop check boxes only exist on the container pages; the external-file
    // page just needs the play/stop buttons and the seek bar.
    const bool compact = (g_kind == KIND_OTHER || g_kind == KIND_NONE);
    const int cardH = compact ? 84 : (rowHeight() * 4 + 80);
    const int top = pad + (rowHeight() + 8) + 8 + branch_row_h(hwnd) + btnH + 10;
    RECT r{pad, top, rc.right - pad, top + cardH};
    return r;
}

void updateTimeLabel() {
    if (!g_timeLabel) return;
    const std::uint32_t rate = g_seekRate ? g_seekRate : 44100;
    const std::wstring a = fmt_time(g_seekPos, rate);
    const std::wstring b = fmt_time((std::uint32_t)g_seekTotal, rate);
    const std::wstring line = a + L" / " + b;
    // The label is repainted by time_proc(); calling SetWindowTextW() on every
    // timer tick would flicker even with a double buffered paint.
    if (line == g_timeText) return;
    g_timeText = line;
    SetWindowTextW(g_timeLabel, g_timeText.c_str());
    InvalidateRect(g_timeLabel, nullptr, FALSE);
}

void updatePlayButton() {
    HWND b = GetDlgItem(g_hwnd, 1002);
    if (!b) return;
    const wchar_t* text = T(ipsaudio::S_PLAY);
    if (ipsaudio::ao_playing())
        text = ipsaudio::ao_paused() ? T(ipsaudio::S_RESUME) : T(ipsaudio::S_PAUSE);
    SetWindowTextW(b, text);
    InvalidateRect(b, nullptr, TRUE);
}

// Keeps the transport in sync with a clip that just started playing.
void syncTransport(std::size_t total, std::uint32_t rate, bool loop, std::size_t begin,
                   std::size_t end) {
    g_seekTotal = total;
    g_seekRate = rate ? rate : 44100;
    g_seekPos = 0;
    g_loopA = begin;
    g_loopB = end ? end - 1 : 0;
    g_hasA = loop;
    g_hasB = loop && end > begin;
    g_seekWasPlaying = true;
    if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
    updateTimeLabel();
    updatePlayButton();
}

// While nothing is playing, the transport bar follows the selected item: its
// length, sample rate and (with "follow loop points" on) its A..B region.  Playback
// takes the bar over through syncTransport(); this fills the idle state so switching
// rows updates the progress bar and the time label instead of leaving the previous
// clip's numbers (or a zero length) on screen.
void syncTransportToSelection() {
    if (ipsaudio::ao_playing()) return;  // playback owns the bar
    std::size_t total = 0;
    std::uint32_t rate = 44100;
    bool loop = false;
    std::size_t begin = 0, end = 0;
    const int row = selRow();
    if (row >= 0 && row < (int)g_rows.size()) {
        if (g_kind == KIND_SND) {
            const Sample* sp = g_ps.find(g_rows[row].first, g_rows[row].second);
            if (sp) {
                const std::uint32_t r = snd_eff_rate(*sp);
                rate = r ? r : 44100u;
                total = (std::size_t)(snd_eff_bytes(*sp) / 16u) * 28u;
                const EffLoop lp = snd_eff_loop(*sp);
                if (g_loopPlay && lp.has) {
                    loop = true;
                    begin = (std::size_t)lp.sf * 28u;
                    end = (std::size_t)lp.ef * 28u + 28u;
                }
            }
        } else if (g_kind == KIND_BGM) {
            const ipsaudio::BgmTrack* t = g_bg.track(g_rows[row].first);
            if (t) {
                rate = t->rate ? t->rate : 44100u;
                total = (std::size_t)t->total_samples;
                if (g_loopPlay && t->has_smpl) {
                    loop = true;
                    begin = (std::size_t)t->music_loop_start();
                    end = (std::size_t)t->music_loop_end() + 1u;
                }
            }
        } else if (g_kind == KIND_OTHER) {
            const int ei = g_rows[row].first;
            if (ei >= 0 && ei < (int)g_other.entries.size()) {
                const ipsaudio::OtherEntry& e = g_other.entries[ei];
                rate = e.rate ? e.rate : 44100u;
                if (e.frames) {
                    total = (std::size_t)e.frames;
                } else if (e.duration > 0.0) {
                    total = (std::size_t)(e.duration * (double)rate + 0.5);
                }
            }
        }
    }
    if (loop) {
        if (end > total) end = total;
        if (begin >= end) loop = false;
    }
    g_seekTotal = (uint32_t)total;
    g_seekRate = rate;
    g_seekPos = 0;
    g_seekWasPlaying = false;
    g_loopA = loop ? begin : 0;
    g_loopB = loop ? (end ? end - 1u : 0u) : 0;
    g_hasA = loop;
    g_hasB = loop && end > begin;
    if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
    updateTimeLabel();
    updatePlayButton();
}

// Preview-only conversion for clips above 48 kHz: the PSP banks are all <= 44.1
// kHz, so nothing meant for the game is touched, but an external 96 kHz file
// plays without starving the waveOut device.
void resample_clip(ipsaudio::AudioClip* c, uint32_t target) {
    if (!c || c->rate <= target || c->channels == 0 || c->pcm.empty()) return;
    const size_t ch = c->channels;
    const size_t in_frames = c->pcm.size() / ch;
    if (in_frames < 2) return;
    const double step = (double)c->rate / (double)target;
    const size_t out_frames = (size_t)((double)in_frames / step);
    if (out_frames < 1) return;
    std::vector<int16_t> out(out_frames * ch);
    for (size_t i = 0; i < out_frames; ++i) {
        const double src = (double)i * step;
        const size_t i0 = (size_t)src;
        const size_t i1 = (i0 + 1 < in_frames) ? i0 + 1 : in_frames - 1;
        const double f = src - (double)i0;
        for (size_t k = 0; k < ch; ++k) {
            const double a = c->pcm[i0 * ch + k];
            const double b = c->pcm[i1 * ch + k];
            double v = a + (b - a) * f;
            if (v > 32767.0) v = 32767.0;
            if (v < -32768.0) v = -32768.0;
            out[i * ch + k] = (int16_t)(v < 0 ? v - 0.5 : v + 0.5);
        }
    }
    logf("play: resample %u Hz -> %u Hz (%zu -> %zu frames)", (unsigned)c->rate,
         (unsigned)target, in_frames, out_frames);
    c->pcm.swap(out);
    c->rate = target;
    c->frames = out_frames;
    c->loop = false;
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
        if (g_loopPlay && t->has_smpl) {
            // The loop points of the track itself; the A-B window edits them.
            clip.loop = true;
            clip.loop_begin = t->music_loop_start();
            clip.loop_end = (size_t)t->music_loop_end() + 1;
            if (clip.loop_end > clip.frames) clip.loop_end = clip.frames;
            if (clip.loop_begin >= clip.loop_end) clip.loop = false;
        }
        resample_clip(&clip, 48000);
        if (!ipsaudio::ao_play(clip, &err)) {
            logf("play(bgm %d): %s", idx, err.c_str());
            setStatus(T(ipsaudio::S_ST_PLAYFAIL));
            return;
        }
        syncTransport(clip.frames, clip.rate, clip.loop, clip.loop_begin, clip.loop_end);
        swprintf(st, 300, T(ipsaudio::S_ST_BGM_PLAYING), idx, t->rate, t->duration());
        setStatus(st);
        return;
    }
    if (g_kind == KIND_OTHER) {
        const int ei = g_rows[r].first;
        if (ei < 0 || ei >= (int)g_other.entries.size()) return;
        const ipsaudio::OtherEntry& e = g_other.entries[ei];
        g_playFile = scratch_path(L"ipsaudio_other.wav");
        bool ok = false;
        const std::wstring item = widen(e.name);
        const ULONGLONG t0 = GetTickCount64();
        // v0.16.1: the Other page decodes through the embedded at3dec / ffmpeg
        // under the loading overlay now, and a decode failure names the reason.
        runWithLoading(hwnd, item, false, [&](ipsaudio::ProgressFn prog, void* ctx) {
            if (prog) prog(3, ipsaudio::PROG_READ, ctx);
            if (e.direct_wav) {
                ok = ipsaudio::other_export(e, narrow(g_playFile), &err);
            } else {
                const ipsaudio::Psbgm::Decoder dec = ensureDecoder(hwnd, true);
                if (!dec.ok()) {
                    err = "no decoder available";
                } else {
                    ok = ipsaudio::other_decode(e, dec, narrow(g_playFile), &err);
                }
            }
            if (prog) prog(100, ipsaudio::PROG_WRITE, ctx);
        });
        if (!ok) {
            logf("play(other %d '%s'): decode failed after %llu ms: %s", ei, e.name.c_str(),
                 (unsigned long long)(GetTickCount64() - t0), err.c_str());
            wchar_t m[600];
            swprintf(m, 600, T(ipsaudio::S_OTHER_PLAYFAIL), widen(err).c_str());
            MessageBoxW(hwnd, m, T(ipsaudio::S_TITLE_BGMFAIL), MB_ICONERROR);
            setStatus(T(ipsaudio::S_ST_PLAYFAIL));
            return;
        }
        if (!load_wav16(g_playFile, &clip, &err)) {
            logf("play(other %d): load wav failed: %s", ei, err.c_str());
            wchar_t m[600];
            swprintf(m, 600, T(ipsaudio::S_OTHER_PLAYFAIL), widen(err).c_str());
            MessageBoxW(hwnd, m, T(ipsaudio::S_TITLE_BGMFAIL), MB_ICONERROR);
            setStatus(T(ipsaudio::S_ST_PLAYFAIL));
            return;
        }
        resample_clip(&clip, 48000);
        if (!ipsaudio::ao_play(clip, &err)) {
            logf("play(other %d): %s", ei, err.c_str());
            setStatus(T(ipsaudio::S_ST_PLAYFAIL));
            return;
        }
        syncTransport(clip.frames, clip.rate, false, 0, 0);
        swprintf(st, 300, L"%ls  %s", T(ipsaudio::S_PLAY), widen(e.name).c_str());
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
    clip.rate = snd_eff_rate(*s);
    clip.channels = 1;
    clip.frames = pcm.size();
    if (g_loopPlay) {
        // Effective loop: a pending WAV replacement / rate change carries its own
        // markers (snd_eff_loop), so preview loops what commit() would write.
        const EffLoop lp = snd_eff_loop(*s);
        if (lp.has) {
            clip.loop = true;
            clip.loop_begin = (size_t)lp.sf * 28u;
            clip.loop_end = (size_t)lp.ef * 28u + 28u;
        }
        if (clip.loop_end > clip.frames) clip.loop_end = clip.frames;
        if (clip.loop_begin >= clip.loop_end) clip.loop = false;
    }
    if (!ipsaudio::ao_play(clip, &err)) {
        logf("play(seg %d #%d): %s", s->seg, s->index, err.c_str());
        setStatus(T(ipsaudio::S_ST_PLAYFAIL));
        return;
    }
    syncTransport(clip.frames, clip.rate, clip.loop, clip.loop_begin, clip.loop_end);
    swprintf(st, 300, T(ipsaudio::S_ST_PLAYING), s->seg, s->index, snd_eff_rate(*s),
             snd_eff_rate(*s) ? (double)pcm.size() / snd_eff_rate(*s) : 0.0);
    setStatus(st);
}


void doStop() {
    ipsaudio::ao_stop();
    syncTransportToSelection();
}

// ---- flicker free repaint of the time code ---------------------------------
// The STATIC control is painted through an off-screen bitmap: WM_ERASEBKGND is
// suppressed and WM_PAINT blits a complete frame, so a 33 ms timer tick can no
// longer flash the old text.
LRESULT CALLBACK time_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT rc{};
            GetClientRect(h, &rc);
            if (rc.right > 0 && rc.bottom > 0) {
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
                const HGDIOBJ old_bmp = SelectObject(mem, bmp);
                HBRUSH bg = CreateSolidBrush(kCard);
                FillRect(mem, &rc, bg);
                DeleteObject(bg);
                wchar_t txt[128] = L"";
                GetWindowTextW(h, txt, 128);
                SetBkMode(mem, TRANSPARENT);
                SetTextColor(mem, kText);
                HFONT f = ipsaudio::ui_font();
                const HGDIOBJ old_font = f ? SelectObject(mem, f) : nullptr;
                DrawTextW(mem, txt, -1, &rc, DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
                if (old_font) SelectObject(mem, old_font);
                BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old_bmp);
                DeleteObject(bmp);
                DeleteDC(mem);
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(h, time_proc, 3);
            break;
        default:
            break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

// ---- "repeat the loop while exporting" prompt ------------------------------
const int kAskLoopChk = 2001;
const int kAskLoopEdit = 2002;
const int kAskLoopLabel = 2003;

struct LoopAskState {
    bool done = false;
    bool accepted = false;
    int times = 0;
    HWND wnd = nullptr;
    HWND chk = nullptr;
    HWND edit = nullptr;
};
LoopAskState g_loopAsk;
bool g_askAuto = false;      // --asklooptest: accept the dialog automatically

// Repaints the modal dialog's owner synchronously before the popup goes away.
// Destroying an owned popup leaves the owner's exposed area invalidated, and
// because the main window relies on WM_PAINT (it does not erase on
// WM_ERASEBKGND), DWM showed that unpainted area as a brief black flash when
// the loudness dialog closed.  Painting first keeps the composite seamless.
void v16_close_dialog(HWND d) {
    if (!d) return;
    HWND owner = GetWindow(d, GW_OWNER);
    if (owner && IsWindow(owner)) {
        // Re-enable and re-activate the owner while the dialog still exists.
        // Destroying the active dialog lets Windows activate the previous
        // foreground window for a frame, which flashed another window over the
        // editor; activating the owner first avoids that hand-over.
        EnableWindow(owner, TRUE);
        SetActiveWindow(owner);
        SetForegroundWindow(owner);
        RedrawWindow(owner, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }
    DestroyWindow(d);
}

LRESULT CALLBACK loop_ask_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (id == kAskLoopChk) {
                const bool on = SendMessageW(g_loopAsk.chk, BM_GETCHECK, 0, 0) == BST_CHECKED;
                EnableWindow(g_loopAsk.edit, on ? TRUE : FALSE);
                return 0;
            }
            if (id == IDOK) {
                wchar_t buf[32] = L"0";
                GetWindowTextW(g_loopAsk.edit, buf, 32);
                int v = _wtoi(buf);
                if (v < 0) v = 0;
                if (v > 1000) v = 1000;
                const bool on = SendMessageW(g_loopAsk.chk, BM_GETCHECK, 0, 0) == BST_CHECKED;
                g_loopAsk.times = on ? v : 0;
                g_loopAsk.accepted = true;
                g_loopAsk.done = true;
                return 0;
            }
            if (id == IDCANCEL) {
                g_loopAsk.done = true;
                return 0;
            }
            break;
        }
        case WM_TIMER:
            if (wp == 7) {
                KillTimer(h, 7);
                SendMessageW(g_loopAsk.chk, BM_SETCHECK, BST_CHECKED, 0);
                EnableWindow(g_loopAsk.edit, TRUE);
                SetWindowTextW(g_loopAsk.edit, L"3");
                g_loopAsk.times = 3;
                g_loopAsk.accepted = true;
                g_loopAsk.done = true;
                return 0;
            }
            break;
        case WM_CLOSE:
            g_loopAsk.done = true;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// Returns false when the user cancels.  The mask is remembered in the ini file
// (export_loop / export_loop_times) so the next export opens with the same value.
bool ask_loop_export(HWND parent, int* loops) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = loop_ask_proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"IpsLoopAsk";
        RegisterClassExW(&wc);
        registered = true;
    }
    const std::string saved_times = ipsaudio::pref_get(g_exePath.c_str(), "export_loop_times");
    int times = saved_times.empty() ? 0 : std::atoi(saved_times.c_str());
    if (times < 0) times = 0;
    const bool on = ipsaudio::pref_get(g_exePath.c_str(), "export_loop") == "1";

    RECT pr{};
    GetWindowRect(parent, &pr);
    const int w = 470, h = 196;
    const int x = pr.left + ((pr.right - pr.left) - w) / 2;
    const int y = pr.top + ((pr.bottom - pr.top) - h) / 2;
    g_loopAsk = LoopAskState();
    HWND dlg = CreateWindowExW(WS_EX_DLGMODALFRAME, L"IpsLoopAsk",
                               T(ipsaudio::S_EXPORT_LOOP_TITLE),
                               WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, w, h, parent,
                               nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!dlg) return false;
    g_loopAsk.wnd = dlg;
    const HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(dlg, GWLP_HINSTANCE);
    g_loopAsk.chk = CreateWindowExW(0, L"BUTTON", T(ipsaudio::S_EXPORT_LOOP_ASK),
                                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_MULTILINE,
                                    16, 12, w - 32, 46, dlg, (HMENU)(INT_PTR)kAskLoopChk, inst, nullptr);
    CreateWindowExW(0, L"STATIC", T(ipsaudio::S_EXPORT_LOOP_TIMES),
                    WS_CHILD | WS_VISIBLE | SS_LEFT, 16, 70, 54, 24, dlg,
                    (HMENU)(INT_PTR)kAskLoopLabel, inst, nullptr);
    g_loopAsk.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL,
                                     74, 66, 96, 26, dlg, (HMENU)(INT_PTR)kAskLoopEdit, inst, nullptr);
    SetWindowTextW(g_loopAsk.edit, std::to_wstring(times).c_str());
    CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                    w - 230, 132, 94, 30, dlg, (HMENU)IDOK, inst, nullptr);
    CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                    w - 126, 132, 106, 30, dlg, (HMENU)IDCANCEL, inst, nullptr);
    SendMessageW(g_loopAsk.chk, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(g_loopAsk.edit, on ? TRUE : FALSE);
    ipsaudio::ui_font_apply(dlg);
    if (g_askAuto) SetTimer(dlg, 7, 120, nullptr);

    EnableWindow(parent, FALSE);
    while (!g_loopAsk.done && IsWindow(dlg)) {
        MSG msg;
        if (!GetMessageW(&msg, nullptr, 0, 0)) break;
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (IsWindow(dlg)) v16_close_dialog(dlg);
    EnableWindow(parent, TRUE);
    RedrawWindow(parent, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    SetActiveWindow(parent);
    SetForegroundWindow(parent);
    if (!g_loopAsk.accepted) return false;
    ipsaudio::pref_set(g_exePath.c_str(), "export_loop", g_loopAsk.times > 0 ? "1" : "");
    ipsaudio::pref_set(g_exePath.c_str(), "export_loop_times", std::to_string(g_loopAsk.times));
    if (loops) *loops = g_loopAsk.times;
    return true;
}

// ---- default export file names --------------------------------------------
// Windows rejects < > : " / \ | ? * and control characters in file names, so
// propose a sanitized stem instead of letting the save dialog fail silently.
std::wstring sanitize_export_stem(const std::wstring& raw) {
    std::wstring out;
    out.reserve(raw.size());
    for (wchar_t ch : raw) {
        if (ch < 0x20 || ch == L'<' || ch == L'>' || ch == L':' || ch == L'"' ||
            ch == L'/' || ch == L'\\' || ch == L'|' || ch == L'?' || ch == L'*')
            ch = L'_';
        out.push_back(ch);
    }
    size_t b = 0, e = out.size();
    while (b < e && (out[b] == L' ' || out[b] == L'.')) ++b;
    while (e > b && (out[e - 1] == L' ' || out[e - 1] == L'.')) --e;
    out = out.substr(b, e - b);
    if (out.size() > 120) out.resize(120);
    return out;
}

// The default WAV/AT3 file name for the selected row: the user's note (备注)
// first, then the cue / track name (名称).  Returns an empty string when
// neither exists so the caller can fall back to its generic default name.
std::wstring default_export_stem(int kind, int row) {
    std::wstring name;
    if (row >= 0 && row < (int)g_rows.size()) {
        const int a = g_rows[row].first, b = g_rows[row].second;
        if (kind == KIND_BGM) {
            name = g_notes.get("bgm", a, -1);
            if (name.empty()) {
                if (const char* bn = ipsaudio::bgm_name_at(a)) name = widen(bn);
            }
        } else if (kind == KIND_SND) {
            name = g_notes.get("pspsnd", a, b);
            if (name.empty()) {
                // snd_sample_names() joins aliases with " / "; take the first.
                std::string nm = ipsaudio::snd_sample_names(a, b);
                const size_t sep = nm.find(" / ");
                if (sep != std::string::npos) nm.erase(sep);
                if (nm.empty()) nm = ipsaudio::snd_sample_label(a, b, 3);
                name = widen(nm);
            }
        } else if (kind == KIND_OTHER) {
            if (a >= 0 && a < (int)g_other.entries.size()) {
                name = widen(g_other.entries[a].name);
                const size_t dot = name.find_last_of(L'.');
                if (dot != std::wstring::npos && dot > 0) name.erase(dot);
            }
        }
    }
    return sanitize_export_stem(name);
}

// ===========================================================================
// v0.15.0: loading overlay and the modal A-B loop editor
// ===========================================================================
// Replacing or appending a WAV re-encodes PS-ADPCM (and ATRAC3+ for PSPBGM) for
// seconds on long clips; running that on the UI thread froze the window.  Those
// operations now run on a worker thread while runWithLoading() shows a small
// animated overlay.  The A-B loop points moved from the inline editors on the
// main page into their own modal window (openLoopDialog): the loop can be
// dragged on the waveform, typed in, previewed, cleared or reset - and it always
// edits the *effective* audio (staged WAV / custom rate), so replacing a sample
// no longer leaves its loop points uneditable or unsaved.

#define WM_LOAD_PROGRESS (WM_APP + 30)

enum { PROG_WAVE = 100 };   // extra stage: decoding the waveform for the A-B window

COLORREF mix_color(COLORREF a, COLORREF b, int t, int tmax) {
    if (tmax <= 0) return a;
    if (t < 0) t = 0;
    if (t > tmax) t = tmax;
    const int r = GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t / tmax;
    const int g = GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t / tmax;
    const int bl = GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t / tmax;
    return RGB(r, g, bl);
}

struct LoadCtx {
    HWND wnd = nullptr;
    HANDLE thread = nullptr;
    volatile LONG pct = 0;
    volatile LONG stage = 0;
    volatile LONG done = 0;
    std::wstring item;
    bool at3 = false;
    std::function<void()> work;
};

LoadCtx* g_loadCtx = nullptr;
std::wstring g_loadShotPath;   // --loadshot: capture the overlay mid-way

void load_progress(int percent, int stage, void* ctx) {
    LoadCtx* c = (LoadCtx*)ctx;
    if (!c) return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    InterlockedExchange(&c->pct, (LONG)percent);
    InterlockedExchange(&c->stage, (LONG)stage);
    if (c->wnd) PostMessageW(c->wnd, WM_LOAD_PROGRESS, 0, 0);
}

const wchar_t* load_stage_text(const LoadCtx* c) {
    if (!c) return L"";
    const int s = (int)c->stage;
    if (s == PROG_WAVE) return T(ipsaudio::S_LOAD_WAV);
    switch (s) {
        case ipsaudio::PROG_READ: return T(ipsaudio::S_LOAD_READ);
        case ipsaudio::PROG_RESAMPLE: return T(ipsaudio::S_LOAD_RESAMPLE);
        case ipsaudio::PROG_ENCODE:
            return c->at3 ? T(ipsaudio::S_LOAD_ENCODE_AT3) : T(ipsaudio::S_LOAD_ENCODE);
        case ipsaudio::PROG_WRITE: return T(ipsaudio::S_LOAD_WRITE);
        default: return T(ipsaudio::S_LOAD_OTHER);
    }
}

void paint_loading(HDC dc, int W, int H) {
    LoadCtx* c = g_loadCtx;
    const int pct = c ? (int)c->pct : 0;
    RECT all{0, 0, W, H};
    fill_color(dc, all, kBg);
    round_box(dc, RECT{0, 0, W, H}, 12, kCard, kLine);

    // spinner: a grey ring with a sweeping accent arc
    const int cx = 42, cy = 42, r = 13;
    {
        HPEN track = CreatePen(PS_SOLID, 4, kTrackBg);
        HGDIOBJ op = SelectObject(dc, track);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(track);
        const double base = (double)(GetTickCount() % 1100) / 1100.0 * 6.283185307179586;
        POINT pts[17];
        HPEN pen = CreatePen(PS_SOLID, 4, kAccent);
        HGDIOBJ op2 = SelectObject(dc, pen);
        for (int i = 0; i < 17; ++i) {
            const double a = base + (double)i / 16.0 * 1.9;
            pts[i].x = cx + (int)(r * std::cos(a));
            pts[i].y = cy + (int)(r * std::sin(a));
        }
        Polyline(dc, pts, 17);
        SelectObject(dc, op2);
        DeleteObject(pen);
    }

    RECT tr{cx + r + 16, 20, W - 20, 44};
    draw_text(dc, tr, T(ipsaudio::S_LOAD_TITLE), kText, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (c && !c->item.empty()) {
        RECT ir{cx + r + 16, 42, W - 20, 62};
        draw_text(dc, ir, c->item.c_str(), kMuted,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // progress bar with a gradient fill and a moving highlight
    const int bx = 24, bw = W - 48, bh = 10, by = H - 54;
    round_box(dc, RECT{bx, by, bx + bw, by + bh}, 5, kTrackBg, kTrackBg);
    const int fill = (int)((long long)(bw - 2) * pct / 100);
    if (fill > 1) {
        const int tick = (int)(GetTickCount() % 1800);
        const int sheenX = bx + (int)((long long)(bw + 140) * tick / 1800) - 140;
        HRGN rgn = CreateRoundRectRgn(bx, by, bx + bw + 1, by + bh + 1, 10, 10);
        const int saved = SaveDC(dc);
        SelectClipRgn(dc, rgn);
        for (int x = 0; x < fill; ++x) {
            const int sx = bx + x;
            int t = fill > 1 ? x * 255 / (fill - 1) : 255;
            COLORREF col = mix_color(kAccent, RGB(0x74, 0xA2, 0xFF), t, 255);
            int d = -1;
            if (sx >= sheenX && sx < sheenX + 70) d = sx - sheenX;
            else if (sx >= sheenX + 70 && sx < sheenX + 140) d = sheenX + 140 - sx;
            if (d >= 0) col = mix_color(col, RGB(255, 255, 255), d * 95 / 70, 255);
            RECT colr{bx + x, by + 1, bx + x + 1, by + bh - 1};
            fill_color(dc, colr, col);
        }
        RestoreDC(dc, saved);
        DeleteObject(rgn);
    }

    RECT sr{bx, by + 16, bx + bw - 60, by + 38};
    draw_text(dc, sr, load_stage_text(c), kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    wchar_t pctText[16];
    swprintf(pctText, 16, L"%d%%", pct);
    RECT prr{bx + bw - 70, by + 16, bx + bw, by + 38};
    draw_text(dc, prr, pctText, kText, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
}

LRESULT CALLBACK load_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINT: {
            HDC dc = (HDC)wp;
            RECT rc;
            GetClientRect(hwnd, &rc);
            paint_loading(dc, rc.right, rc.bottom);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            paint_loading(mem, rc.right, rc.bottom);
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LOAD_PROGRESS:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_NCHITTEST:
            return HTCAPTION;
        case WM_LBUTTONDOWN:
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

DWORD WINAPI load_thread_proc(LPVOID p) {
    LoadCtx* c = (LoadCtx*)p;
    if (c && c->work) c->work();
    if (c) InterlockedExchange(&c->done, 1);
    return 0;
}

// Runs `fn` on a worker thread and keeps the UI alive with a small animated
// overlay until it finishes.  The progress callback makes the overlay track the
// real work (WAV decode -> resample -> PS-ADPCM/ATRAC3+ encode -> write).
void runWithLoading(HWND parent, const std::wstring& item, bool at3,
                    const std::function<void(ipsaudio::ProgressFn, void*)>& fn) {
    LoadCtx ctx;
    ctx.item = item;
    ctx.at3 = at3;
    ctx.work = [&fn, &ctx]() { fn(load_progress, &ctx); };
    {
        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = load_proc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = L"IpsLoadingClass";
            RegisterClassExW(&wc);
            registered = true;
        }
    }
    const int W = 480, H = 132;
    RECT pr{0, 0, 0, 0};
    if (parent) GetWindowRect(parent, &pr);
    const int px = pr.left + ((pr.right - pr.left) - W) / 2;
    const int py = pr.top + ((pr.bottom - pr.top) - H) / 2;
    g_loadCtx = &ctx;
    ctx.wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, L"IpsLoadingClass", L"",
                              WS_POPUP, px, py, W, H, parent, nullptr,
                              GetModuleHandleW(nullptr), nullptr);
    if (ctx.wnd) {
        SetTimer(ctx.wnd, 1, 30, nullptr);
        ShowWindow(ctx.wnd, SW_SHOWNOACTIVATE);
        UpdateWindow(ctx.wnd);
    }
    if (parent) EnableWindow(parent, FALSE);
    ctx.thread = CreateThread(nullptr, 0, load_thread_proc, &ctx, 0, nullptr);
    if (!ctx.thread) {
        ctx.work();   // no thread: degrade to synchronous work
        ctx.done = 1;
    }
    MSG msg;
    bool quit = false;
    for (;;) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage((int)msg.wParam);
                quit = true;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (quit) break;
        if (InterlockedCompareExchange(&ctx.done, 0, 0) != 0) break;
        if (ctx.thread) MsgWaitForMultipleObjects(1, &ctx.thread, FALSE, 20, QS_ALLINPUT);
        else Sleep(20);
    }
    if (ctx.thread) {
        WaitForSingleObject(ctx.thread, 5000);
        CloseHandle(ctx.thread);
    }
    if (ctx.wnd) {
        KillTimer(ctx.wnd, 1);
        v16_close_dialog(ctx.wnd);
    }
    g_loadCtx = nullptr;
    if (parent) {
        EnableWindow(parent, TRUE);
        RedrawWindow(parent, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        SetForegroundWindow(parent);
    }
}

// ===========================================================================
// A-B loop editor window (modal)
// ===========================================================================
const int kAbIdA = 3001, kAbIdB = 3002, kAbIdPreview = 3003, kAbIdStop = 3004,
          kAbIdSetA = 3005, kAbIdSetB = 3006, kAbIdReset = 3007, kAbIdClear = 3008,
          kAbIdOk = 3009, kAbIdCancel = 3010;
const int kAbIdInfo = 3020, kAbIdHint = 3021, kAbIdMsg = 3022;

struct AbState {
    HWND wnd = nullptr;
    HWND parent = nullptr;
    int kind = KIND_NONE;
    int seg = 0, idx = 0;
    int row = -1;
    std::uint32_t rate = 0;
    std::int64_t total = 0;   // frames (SND) or samples (BGM)
    bool has_loop = false;
    std::int64_t base_a = 0, base_b = 0;
    std::int64_t a = 0, b = 0;
    std::int64_t playhead = 0;
    int drag = 0;   // 0 = none, 1 = A, 2 = B
    bool syncing = false;
    bool wave_ok = false;
    std::uint32_t wave_rate = 0;
    std::vector<int16_t> wave;   // mono PCM of the effective audio
    std::wstring item;
    HWND hwInfo = nullptr, hwWave = nullptr, hwLblA = nullptr, hwLblB = nullptr;
    HWND hwEditA = nullptr, hwEditB = nullptr;
    HWND hwBtnPreview = nullptr, hwBtnStop = nullptr, hwBtnSetA = nullptr, hwBtnSetB = nullptr;
    HWND hwBtnReset = nullptr, hwBtnClear = nullptr, hwBtnOk = nullptr, hwBtnCancel = nullptr;
    HWND hwHint = nullptr, hwMsg = nullptr;
    bool previewing = false;
    bool applied = false;
    bool msgErr = false;
};

AbState* g_ab = nullptr;
bool g_abMsgErr = false;
std::wstring g_abAutoA, g_abAutoB;   // --abtest: auto-fill + OK
std::wstring g_abAutoShot;   // --abtest ... --abshot: capture the window before OK
const wchar_t* kAbWaveClass = L"IpsLoopWaveClass";
const wchar_t* kAbDlgClass = L"IpsLoopClass";
HBRUSH g_abBgBrush = nullptr;
HBRUSH g_abCardBrush = nullptr;

LRESULT CALLBACK ab_wave_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
LRESULT CALLBACK ab_dlg_proc(HWND d, UINT msg, WPARAM wp, LPARAM lp);

void ab_register_classes() {
    static bool registered = false;
    if (registered) return;
    registered = true;
    HINSTANCE hi = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ab_wave_proc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = kAbWaveClass;
    RegisterClassExW(&wc);
    WNDCLASSEXW wc2{};
    wc2.cbSize = sizeof(wc2);
    wc2.lpfnWndProc = ab_dlg_proc;
    wc2.hInstance = hi;
    wc2.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc2.lpszClassName = kAbDlgClass;
    RegisterClassExW(&wc2);
    g_abBgBrush = CreateSolidBrush(kBg);
    g_abCardBrush = CreateSolidBrush(kCard);
}

int64_t ab_x_to_unit(const AbState* st, int x, int w) {
    if (!st || w <= 1 || st->total <= 0) return 0;
    if (x < 0) x = 0;
    if (x > w - 1) x = w - 1;
    int64_t u = (int64_t)((long long)x * st->total / w);
    if (u < 0) u = 0;
    if (u > st->total - 1) u = st->total - 1;
    return u;
}

int ab_unit_to_x(const AbState* st, int64_t u, int w) {
    if (!st || w <= 1 || st->total <= 0) return 0;
    if (u < 0) u = 0;
    if (u > st->total - 1) u = st->total - 1;
    const int64_t span = st->total > 1 ? st->total - 1 : 1;
    return (int)((long long)u * (w - 1) / span);
}

void ab_sync_edits(AbState* st) {
    if (!st || !st->hwEditA || !st->hwEditB) return;
    const std::uint32_t rate = st->rate ? st->rate : 44100;
    std::wstring ta, tb;
    if (st->kind == KIND_SND) {
        ta = fmt_time((std::uint32_t)std::max<int64_t>(0, st->a) * 28u, rate);
        tb = fmt_time((std::uint32_t)std::max<int64_t>(0, st->b) * 28u + 27u, rate);
    } else {
        ta = fmt_time((std::uint32_t)std::max<int64_t>(0, st->a), rate);
        tb = fmt_time((std::uint32_t)std::max<int64_t>(0, st->b), rate);
    }
    st->syncing = true;
    SetWindowTextW(st->hwEditA, ta.c_str());
    SetWindowTextW(st->hwEditB, tb.c_str());
    st->syncing = false;
}

void ab_set_msg(const std::wstring& text, bool err) {
    if (!g_ab || !g_ab->hwMsg) return;
    g_ab->msgErr = err;
    g_abMsgErr = err;
    SetWindowTextW(g_ab->hwMsg, text.c_str());
    InvalidateRect(g_ab->hwMsg, nullptr, TRUE);
}

void ab_wave_range(const AbState* st, size_t* begin, size_t* end) {
    if (!st) { *begin = *end = 0; return; }
    const size_t n = st->wave.size();
    if (n == 0) { *begin = *end = 0; return; }
    size_t a = 0, b = 0;
    if (st->kind == KIND_SND) {
        a = (size_t)std::max<int64_t>(0, st->a) * 28u;
        b = (size_t)std::max<int64_t>(0, st->b) * 28u + 28u;
    } else {
        const int64_t tot = std::max<int64_t>(1, st->total);
        a = (size_t)((long long)std::max<int64_t>(0, st->a) * (long long)n / tot);
        b = (size_t)(((long long)std::max<int64_t>(0, st->b) + 1) * (long long)n / tot);
    }
    if (a > n) a = n;
    if (b > n) b = n;
    if (b <= a) b = std::min(n, a + 1);
    *begin = a;
    *end = b;
}

void ab_wave_paint(HDC dc, int w, int h) {
    AbState* st = g_ab;
    RECT all{0, 0, w, h};
    fill_color(dc, all, RGB(0x11, 0x14, 0x1A));
    if (!st || w < 4 || h < 4) return;
    const int top = 8, bot = h - 8;
    const int mid = (top + bot) / 2;
    const int amp = (bot - top) / 2;
    const int xa = ab_unit_to_x(st, st->a, w);
    const int xb = ab_unit_to_x(st, st->b, w);
    // centre line
    {
        RECT cl{0, mid, w, mid + 1};
        fill_color(dc, cl, RGB(0x24, 0x2A, 0x36));
    }
    // A..B region shading
    if (xb >= xa) {
        RECT rg{xa, 0, xb + 1, h};
        fill_color(dc, rg, RGB(0x1B, 0x26, 0x40));
    }
    // waveform
    const int n = (int)st->wave.size();
    if (n > 0) {
        HBRUSH bNormal = CreateSolidBrush(RGB(0x4E, 0x7C, 0xE8));
        HBRUSH bRegion = CreateSolidBrush(RGB(0xA6, 0xC6, 0xFF));
        for (int x = 0; x < w; ++x) {
            size_t i0 = (size_t)((long long)x * n / w);
            size_t i1 = (size_t)((long long)(x + 1) * n / w);
            if (i1 <= i0) i1 = i0 + 1;
            if (i1 > (size_t)n) i1 = n;
            int mn = 0, mx = 0;
            const size_t step = (i1 - i0) > 64 ? (i1 - i0) / 64 : 1;
            for (size_t i = i0; i < i1; i += step) {
                const int v = st->wave[i];
                if (v < mn) mn = v;
                if (v > mx) mx = v;
            }
            int y0 = mid - (int)((long long)mx * amp / 32768);
            int y1 = mid - (int)((long long)mn * amp / 32768);
            if (y1 < y0) { const int t = y0; y0 = y1; y1 = t; }
            if (y1 <= y0) y1 = y0 + 1;
            if (y0 < top) y0 = top;
            if (y1 > bot) y1 = bot;
            RECT cr{x, y0, x + 1, y1};
            FillRect(dc, &cr, (x >= xa && x <= xb) ? bRegion : bNormal);
        }
        DeleteObject(bNormal);
        DeleteObject(bRegion);
    }
    // A / B markers and handles
    auto marker = [&](int x, COLORREF col, const wchar_t* label) {
        RECT ln{x, 0, x + 2, h};
        fill_color(dc, ln, col);
        HBRUSH br = CreateSolidBrush(col);
        HPEN pen = CreatePen(PS_SOLID, 1, col);
        HGDIOBJ ob = SelectObject(dc, br);
        HGDIOBJ op = SelectObject(dc, pen);
        Ellipse(dc, x - 6, 6, x + 7, 19);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(br);
        DeleteObject(pen);
        RECT lr{x - 5, 6, x + 7, 19};
        draw_text(dc, lr, label, RGB(0x0E, 0x11, 0x16),
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    };
    marker(xa, RGB(0xFF, 0xD0, 0x6B), L"A");
    marker(xb, RGB(0x7C, 0xE8, 0xA8), L"B");
    // playhead
    if (st->playhead > 0 || st->previewing) {
        const int xp = ab_unit_to_x(st, st->playhead, w);
        RECT ph{xp, 0, xp + 1, h};
        fill_color(dc, ph, RGB(0xFF, 0xFF, 0xFF));
    }
    // border
    frame_color(dc, RECT{0, 0, w, h}, RGB(0x2A, 0x31, 0x3E));
}

LRESULT CALLBACK ab_wave_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    AbState* st = g_ab;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            ab_wave_paint(mem, rc.right, rc.bottom);
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (!st) return 0;
            const int x = GET_X_LPARAM(lp);
            RECT rc;
            GetClientRect(hwnd, &rc);
            const int w = rc.right;
            const int xa = ab_unit_to_x(st, st->a, w);
            const int xb = ab_unit_to_x(st, st->b, w);
            const int da = std::abs(x - xa), db = std::abs(x - xb);
            if (da <= 7 || db <= 7) {
                st->drag = (da <= db) ? 1 : 2;
                SetCapture(hwnd);
            } else {
                st->playhead = ab_x_to_unit(st, x, w);
                if (st->previewing && ipsaudio::ao_playing()) {
                    size_t wa = 0, wb = 0;
                    ab_wave_range(st, &wa, &wb);
                    const size_t n = st->wave.size();
                    size_t pos = 0;
                    if (n > 0) {
                        const int64_t tot = std::max<int64_t>(1, st->total);
                        pos = (size_t)((long long)st->playhead * (long long)n / tot);
                    }
                    if (pos >= wa && pos < wb) ipsaudio::ao_seek((uint32_t)pos);
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!st) break;
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (st->drag) {
                const int x = GET_X_LPARAM(lp);
                const int64_t u = ab_x_to_unit(st, x, rc.right);
                if (st->drag == 1) {
                    st->a = u;
                    if (st->b < st->a) st->b = st->a;
                } else {
                    st->b = u;
                    if (st->a > st->b) st->a = st->b;
                }
                ab_sync_edits(st);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (st && st->drag) {
                st->drag = 0;
                ReleaseCapture();
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (st) st->drag = 0;
            return 0;
        case WM_SETCURSOR: {
            if (st && LOWORD(lp) == HTCLIENT) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                RECT rc;
                GetClientRect(hwnd, &rc);
                const int xa = ab_unit_to_x(st, st->a, rc.right);
                const int xb = ab_unit_to_x(st, st->b, rc.right);
                SetCursor(LoadCursorW(nullptr, (std::abs(pt.x - xa) <= 7 || std::abs(pt.x - xb) <= 7)
                                                    ? IDC_SIZEWE
                                                    : IDC_HAND));
                return TRUE;
            }
            break;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int64_t ab_pos_unit(const AbState* st) {
    if (!st) return 0;
    if (st->previewing && ipsaudio::ao_playing()) {
        const std::uint32_t pos = ipsaudio::ao_position();
        const int64_t n = (int64_t)st->wave.size();
        if (n > 0) {
            if (st->kind == KIND_SND && st->wave_rate == st->rate) return (int64_t)pos / 28;
            const int64_t tot = std::max<int64_t>(1, st->total);
            int64_t u = (int64_t)pos * tot / n;
            if (u < 0) u = 0;
            if (u > tot - 1) u = tot - 1;
            return u;
        }
    }
    return st->playhead;
}

void ab_stop_preview(AbState* st) {
    if (!st) return;
    st->previewing = false;
    ipsaudio::ao_stop();
}

void ab_start_preview(AbState* st) {
    if (!st) return;
    ab_stop_preview(st);
    if (!st->wave_ok || st->wave.empty()) {
        ab_set_msg(T(ipsaudio::S_AB_NOWAVE), true);
        return;
    }
    ipsaudio::AudioClip clip;
    clip.pcm = st->wave;
    clip.rate = st->wave_rate ? st->wave_rate : (st->rate ? st->rate : 44100);
    clip.channels = 1;
    clip.frames = st->wave.size();
    size_t wa = 0, wb = 0;
    ab_wave_range(st, &wa, &wb);
    if (wa < wb && wb <= clip.frames) {
        clip.loop = true;
        clip.loop_begin = wa;
        clip.loop_end = wb;
        // v0.16.2: start at A, not at 0: the preview is a loop preview, so the
        // first audible cycle is A..B and the B->A wrap happens right away.
        clip.start_frame = wa;
    }
    std::string err;
    if (!ipsaudio::ao_play(clip, &err)) {
        ab_set_msg(widen(err), true);
        return;
    }
    st->previewing = true;
    st->playhead = st->a;
    ab_set_msg(L"", false);
    if (st->wnd) SetTimer(st->wnd, 1, 60, nullptr);
}

void ab_apply_from_fields(HWND d) {
    AbState* st = g_ab;
    if (!st) return;
    wchar_t ta[64] = L"", tb[64] = L"";
    GetWindowTextW(st->hwEditA, ta, 64);
    GetWindowTextW(st->hwEditB, tb, 64);
    std::uint32_t sa = 0, sb = 0;
    if (!parse_span(ta, st->rate, &sa) || !parse_span(tb, st->rate, &sb)) {
        ab_set_msg(T(ipsaudio::S_ST_LOOP_BAD), true);
        return;
    }
    int64_t ua = 0, ub = 0;
    if (st->kind == KIND_SND) {
        ua = (int64_t)sa / 28;
        ub = (int64_t)sb / 28;
    } else {
        ua = (int64_t)sa;
        ub = (int64_t)sb;
    }
    if (ua > ub) {
        ab_set_msg(T(ipsaudio::S_AB_BAD_ORDER), true);
        return;
    }
    if (st->total <= 0 || ua < 0 || ub >= st->total) {
        wchar_t m[160];
        swprintf(m, 160, T(ipsaudio::S_AB_BAD_RANGE), (unsigned)st->total);
        ab_set_msg(m, true);
        return;
    }
    std::string err;
    bool ok = false;
    const std::uint32_t rate = st->rate ? st->rate : 44100;
    // v0.16.6: capture the previous loop so the 修改记录 can show old → new.
    std::wstring old_loop;
    bool same_loop = false;
    {
        wchar_t b[200];
        if (st->kind == KIND_SND) {
            const Sample* oldsp = g_ps.find(st->seg, st->idx);
            if (oldsp && oldsp->has_loop) {
                swprintf(b, 200, L"%ls–%ls（%u–%u 帧）",
                         fmt_time(oldsp->loop_start_frame * 28u, rate).c_str(),
                         fmt_time(oldsp->loop_end_frame * 28u + 27u, rate).c_str(),
                         (unsigned)oldsp->loop_start_frame, (unsigned)oldsp->loop_end_frame);
                old_loop = b;
                same_loop = (oldsp->loop_start_frame == (std::uint32_t)ua &&
                             oldsp->loop_end_frame == (std::uint32_t)ub);
            } else {
                old_loop = L"无循环点";
            }
        } else {
            const ipsaudio::BgmTrack* oldt = g_bg.track(st->idx);
            if (oldt && oldt->has_smpl) {
                swprintf(b, 200, L"%ls–%ls（%u–%u 采样）",
                         fmt_time(oldt->music_loop_start(), rate).c_str(),
                         fmt_time(oldt->music_loop_end(), rate).c_str(),
                         (unsigned)oldt->music_loop_start(),
                         (unsigned)oldt->music_loop_end());
                old_loop = b;
                same_loop = (oldt->music_loop_start() == (std::uint32_t)ua &&
                             oldt->music_loop_end() == (std::uint32_t)ub);
            } else {
                old_loop = L"无循环点";
            }
        }
    }
    if (st->kind == KIND_SND) {
        ok = g_ps.set_sample_loop(st->seg, st->idx, ua, ub, &err);
        if (ok) {
            st->a = ua;
            st->b = ub;
            wchar_t msg[256];
            swprintf(msg, 256, T(ipsaudio::S_AB_APPLIED),
                     fmt_time((std::uint32_t)ua * 28u, rate).c_str(),
                     fmt_time((std::uint32_t)ub * 28u + 27u, rate).c_str());
            setStatus(msg);
        }
    } else {
        ok = g_bg.set_loop(st->idx, (std::uint32_t)ua, (std::uint32_t)ub, &err);
        if (ok) {
            st->a = ua;
            st->b = ub;
            wchar_t msg[256];
            swprintf(msg, 256, T(ipsaudio::S_AB_APPLIED), fmt_time((std::uint32_t)ua, rate).c_str(),
                     fmt_time((std::uint32_t)ub, rate).c_str());
            setStatus(msg);
        }
    }
    if (!ok) {
        ab_set_msg(widen(err), true);
        return;
    }
    // v0.16.6: 修改记录 for the loop change (nothing recorded when A/B are unchanged).
    if (!same_loop) {
        wchar_t b[300];
        if (st->kind == KIND_SND) {
            swprintf(b, 300, L"设置循环：%ls → %ls–%ls（帧 %u–%u）", old_loop.c_str(),
                     fmt_time((std::uint32_t)ua * 28u, rate).c_str(),
                     fmt_time((std::uint32_t)ub * 28u + 27u, rate).c_str(), (unsigned)ua,
                     (unsigned)ub);
        } else {
            swprintf(b, 300, L"设置循环：%ls → %ls–%ls（采样 %u–%u）", old_loop.c_str(),
                     fmt_time((std::uint32_t)ua, rate).c_str(),
                     fmt_time((std::uint32_t)ub, rate).c_str(), (unsigned)ua, (unsigned)ub);
        }
        const std::pair<int, int> rk = (st->kind == KIND_SND)
                                           ? std::make_pair(st->seg, st->idx)
                                           : std::make_pair(st->idx, -1);
        edit_record(edit_where_row(rk), b,
                    old_loop == L"无循环点" ? L"" : L"原循环点：" + old_loop);
    }
    g_sel_tab[g_tab] = st->row;
    fillList(g_top_tab[g_tab], st->row);
    st->applied = true;
    v16_close_dialog(d);
}

void ab_clear_loop(HWND d) {
    AbState* st = g_ab;
    if (!st || st->kind != KIND_SND) return;
    ab_stop_preview(st);
    std::string err;
    // v0.16.6: capture the loop being removed for the 修改记录 line.
    std::wstring old_loop = L"无循环点";
    {
        const std::uint32_t rate = st->rate ? st->rate : 44100;
        const Sample* oldsp = g_ps.find(st->seg, st->idx);
        if (oldsp && oldsp->has_loop) {
            wchar_t b[200];
            swprintf(b, 200, L"%ls–%ls（%u–%u 帧）",
                     fmt_time(oldsp->loop_start_frame * 28u, rate).c_str(),
                     fmt_time(oldsp->loop_end_frame * 28u + 27u, rate).c_str(),
                     (unsigned)oldsp->loop_start_frame, (unsigned)oldsp->loop_end_frame);
            old_loop = b;
        }
    }
    if (!g_ps.set_sample_loop(st->seg, st->idx, -1, -1, &err)) {
        ab_set_msg(widen(err), true);
        return;
    }
    // v0.16.6: 修改记录 for clearing the loop (skip when the sample had no loop).
    if (old_loop != L"无循环点")
        edit_record(edit_where_row({st->seg, st->idx}), L"取消循环：改为单次播放",
                    L"原循环点：" + old_loop);
    g_sel_tab[g_tab] = st->row;
    fillList(g_top_tab[g_tab], st->row);
    setStatus(T(ipsaudio::S_ST_LOOP_CLEARED));
    st->applied = true;
    v16_close_dialog(d);
}

LRESULT CALLBACK ab_dlg_proc(HWND d, UINT msg, WPARAM wp, LPARAM lp) {
    AbState* st = g_ab;
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(d, &ps);
            RECT rc;
            GetClientRect(d, &rc);
            fill_color(dc, rc, kBg);
            EndPaint(d, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wp;
            const int id = (int)GetDlgCtrlID((HWND)lp);
            SetBkMode(dc, TRANSPARENT);
            if (id == kAbIdMsg && g_abMsgErr) SetTextColor(dc, kRed);
            else if (id == kAbIdHint || id == kAbIdMsg) SetTextColor(dc, kMuted);
            else SetTextColor(dc, kText);
            return (LRESULT)(g_abBgBrush ? g_abBgBrush : GetStockObject(NULL_BRUSH));
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)wp;
            SetBkColor(dc, kCard);
            SetTextColor(dc, kText);
            return (LRESULT)(g_abCardBrush ? g_abCardBrush : GetStockObject(WHITE_BRUSH));
        }
        case WM_DRAWITEM:
            paint_button((const DRAWITEMSTRUCT*)lp);
            return TRUE;
        case WM_COMMAND: {
            if (!st) break;
            const int id = LOWORD(wp);
            const int code = HIWORD(wp);
            if (id == IDCANCEL || id == IDOK) {
                v16_close_dialog(d);
                return 0;
            }
            if (id == kAbIdA || id == kAbIdB) {
                if (code == EN_CHANGE && !st->syncing) {
                    wchar_t ta[64] = L"", tb[64] = L"";
                    GetWindowTextW(st->hwEditA, ta, 64);
                    GetWindowTextW(st->hwEditB, tb, 64);
                    std::uint32_t sa = 0, sb = 0;
                    if (parse_span(ta, st->rate, &sa) && parse_span(tb, st->rate, &sb)) {
                        int64_t ua = st->kind == KIND_SND ? (int64_t)sa / 28 : (int64_t)sa;
                        int64_t ub = st->kind == KIND_SND ? (int64_t)sb / 28 : (int64_t)sb;
                        if (ua >= 0 && ub >= 0 && ua < st->total && ub < st->total && ua <= ub) {
                            st->a = ua;
                            st->b = ub;
                            if (st->hwWave) InvalidateRect(st->hwWave, nullptr, FALSE);
                        }
                    }
                }
                return 0;
            }
            switch (id) {
                case kAbIdPreview:
                    ab_start_preview(st);
                    return 0;
                case kAbIdStop:
                    ab_stop_preview(st);
                    return 0;
                case kAbIdSetA: {
                    const int64_t v = std::max<int64_t>(0, std::min<int64_t>(st->total - 1, ab_pos_unit(st)));
                    st->a = v;
                    if (st->b < st->a) st->b = st->a;
                    ab_sync_edits(st);
                    if (st->hwWave) InvalidateRect(st->hwWave, nullptr, FALSE);
                    return 0;
                }
                case kAbIdSetB: {
                    const int64_t v = std::max<int64_t>(0, std::min<int64_t>(st->total - 1, ab_pos_unit(st)));
                    st->b = v;
                    if (st->a > st->b) st->a = st->b;
                    ab_sync_edits(st);
                    if (st->hwWave) InvalidateRect(st->hwWave, nullptr, FALSE);
                    return 0;
                }
                case kAbIdReset:
                    st->a = st->base_a;
                    st->b = st->base_b;
                    ab_sync_edits(st);
                    if (st->hwWave) InvalidateRect(st->hwWave, nullptr, FALSE);
                    ab_set_msg(L"", false);
                    return 0;
                case kAbIdClear:
                    ab_clear_loop(d);
                    return 0;
                case kAbIdOk:
                    ab_apply_from_fields(d);
                    return 0;
                case kAbIdCancel:
                    v16_close_dialog(d);
                    return 0;
                default:
                    break;
            }
            break;
        }
        case WM_TIMER: {
            if (!st) return 0;
            if (wp == 1) {
                if (st->previewing) {
                    if (!ipsaudio::ao_playing()) {
                        st->previewing = false;
                        KillTimer(d, 1);
                    } else {
                        st->playhead = ab_pos_unit(st);
                    }
                    if (st->hwWave) InvalidateRect(st->hwWave, nullptr, FALSE);
                }
                return 0;
            }
            if (wp == 9) {
                KillTimer(d, 9);
                if (!g_abAutoShot.empty()) {
                    Sleep(40);
                    saveShot(d, g_abAutoShot.c_str());
                    g_abAutoShot.clear();
                }
                SetWindowTextW(st->hwEditA, g_abAutoA.c_str());
                SetWindowTextW(st->hwEditB, g_abAutoB.c_str());
                SendMessageW(d, WM_COMMAND, MAKEWPARAM(kAbIdOk, BN_CLICKED), (LPARAM)st->hwBtnOk);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            v16_close_dialog(d);
            return 0;
        case WM_DESTROY:
            if (st) {
                if (st->previewing) {
                    st->previewing = false;
                    ipsaudio::ao_stop();
                }
                if (st->wnd) KillTimer(st->wnd, 1);
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(d, msg, wp, lp);
}

// Opens the modal A-B loop editor for the selected row and applies the result
// straight to the core (staged in memory; "Apply and save" writes it to disk).
bool openLoopDialog(HWND parent, int r) {
    if (r < 0 || r >= (int)g_rows.size()) return false;
    if (g_kind != KIND_SND && g_kind != KIND_BGM) return false;
    AbState st;
    st.parent = parent;
    st.kind = g_kind;
    st.row = r;
    st.item = default_export_stem(g_kind, r);
    if (st.item.empty()) {
        if (g_kind == KIND_SND)
            st.item = widen(ipsaudio::snd_sample_label(g_rows[r].first, g_rows[r].second, 3));
        else
            st.item = L"BGM";
    }
    if (g_kind == KIND_SND) {
        st.seg = g_rows[r].first;
        st.idx = g_rows[r].second;
        const Sample* sp = g_ps.find(st.seg, st.idx);
        if (!sp) return false;
        st.rate = snd_eff_rate(*sp);
        st.total = (std::int64_t)(snd_eff_bytes(*sp) / 16);
        const EffLoop lp = snd_eff_loop(*sp);
        if (lp.has) {
            st.has_loop = true;
            st.base_a = lp.sf;
            st.base_b = lp.ef;
        } else {
            st.has_loop = false;
            st.base_a = 0;
            st.base_b = st.total > 0 ? st.total - 1 : 0;
        }
        std::vector<uint8_t> frames;
        if (g_ps.staged(st.seg, st.idx))
            frames = g_ps.over[{st.seg, st.idx}];
        else
            frames = g_ps.frames(*sp);
        st.wave = Pspsnd::decode(frames.data(), frames.size());
        st.wave_rate = st.rate;
        st.wave_ok = !st.wave.empty();
    } else {
        st.idx = g_rows[r].first;
        const ipsaudio::BgmTrack* t = g_bg.track(st.idx);
        if (!t) return false;
        st.rate = t->rate;
        st.total = (std::int64_t)t->total_samples;
        if (t->has_smpl) {
            st.has_loop = true;
            st.base_a = (std::int64_t)t->music_loop_start();
            st.base_b = (std::int64_t)t->music_loop_end();
        } else {
            st.has_loop = false;
            st.base_a = 0;
            st.base_b = st.total > 0 ? st.total - 1 : 0;
        }
        const ipsaudio::Psbgm::Decoder dec = ensureDecoder(parent, false);
        if (dec.ok()) {
            std::string err;
            const std::wstring wav = scratch_path(L"ipsaudio_wave.wav");
            bool ok = false;
            runWithLoading(parent, st.item, false, [&](ipsaudio::ProgressFn prog, void* ctx) {
                if (prog) prog(5, PROG_WAVE, ctx);
                ok = g_bg.decode_wav(st.idx, dec, narrow(wav), &err);
                if (prog) prog(100, PROG_WAVE, ctx);
            });
            ipsaudio::AudioClip clip;
            if (ok && load_wav16(wav, &clip, &err) && clip.channels > 0 && !clip.pcm.empty()) {
                const size_t fr = clip.pcm.size() / clip.channels;
                st.wave.resize(fr);
                for (size_t i = 0; i < fr; ++i) {
                    int s = 0;
                    for (size_t c = 0; c < clip.channels; ++c) s += clip.pcm[i * clip.channels + c];
                    st.wave[i] = (int16_t)(s / (int)clip.channels);
                }
                st.wave_rate = clip.rate;
                st.wave_ok = !st.wave.empty();
            }
            DeleteFileW(wav.c_str());
        }
    }
    if (st.base_b < st.base_a) st.base_b = st.base_a;
    st.a = st.base_a;
    st.b = st.base_b;

    ab_register_classes();
    g_ab = &st;
    const int W = 880, CH = 530;
    const DWORD dlgStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    RECT wr{0, 0, W, CH};
    AdjustWindowRectEx(&wr, dlgStyle, FALSE, WS_EX_DLGMODALFRAME);
    const int outerW = wr.right - wr.left, outerH = wr.bottom - wr.top;
    RECT pr{0, 0, 0, 0};
    GetWindowRect(parent, &pr);
    const int px = pr.left + ((pr.right - pr.left) - outerW) / 2;
    const int py = pr.top + ((pr.bottom - pr.top) - outerH) / 2;
    HWND d = CreateWindowExW(WS_EX_DLGMODALFRAME, kAbDlgClass, T(ipsaudio::S_AB_TITLE), dlgStyle,
                             px, py, outerW, outerH, parent, nullptr, GetModuleHandleW(nullptr),
                             nullptr);
    if (!d) {
        g_ab = nullptr;
        return false;
    }
    st.wnd = d;
    const HINSTANCE hi = GetModuleHandleW(nullptr);
    auto mk = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w,
                  int h) -> HWND {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, d,
                               (HMENU)(INT_PTR)id, hi, nullptr);
    };
    const DWORD btnStyle = WS_TABSTOP | BS_OWNERDRAW;
    const DWORD editStyle = WS_TABSTOP | ES_AUTOHSCROLL;
    st.hwInfo = mk(L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, kAbIdInfo, 18, 10, W - 36, 24);
    st.hwWave = mk(kAbWaveClass, L"", 0, 0, 18, 40, W - 36, 250);
    st.hwLblA = mk(L"STATIC", T(ipsaudio::S_AB_A), SS_LEFT, 0, 18, 300, 160, 20);
    st.hwEditA = mk(L"EDIT", L"", editStyle, kAbIdA, 18, 322, 170, 26);
    st.hwLblB = mk(L"STATIC", T(ipsaudio::S_AB_B), SS_LEFT, 0, 210, 300, 160, 20);
    st.hwEditB = mk(L"EDIT", L"", editStyle, kAbIdB, 210, 322, 170, 26);
    st.hwBtnPreview = mk(L"BUTTON", T(ipsaudio::S_AB_PREVIEW), btnStyle, kAbIdPreview, 18, 362, 150, 32);
    st.hwBtnStop = mk(L"BUTTON", T(ipsaudio::S_AB_STOP), btnStyle, kAbIdStop, 176, 362, 84, 32);
    st.hwBtnSetA = mk(L"BUTTON", T(ipsaudio::S_AB_SET_A), btnStyle, kAbIdSetA, 270, 362, 150, 32);
    st.hwBtnSetB = mk(L"BUTTON", T(ipsaudio::S_AB_SET_B), btnStyle, kAbIdSetB, 428, 362, 150, 32);
    st.hwBtnReset = mk(L"BUTTON", T(ipsaudio::S_AB_RESET), btnStyle, kAbIdReset, 586, 362, 96, 32);
    st.hwBtnClear = mk(L"BUTTON", T(ipsaudio::S_AB_CLEAR), btnStyle, kAbIdClear, 690, 362, 172, 32);
    st.hwHint = mk(L"STATIC", T(ipsaudio::S_AB_HINT), SS_LEFT, kAbIdHint, 18, 404, W - 36, 44);
    st.hwMsg = mk(L"STATIC", L"", SS_LEFT, kAbIdMsg, 18, 456, W - 36, 22);
    st.hwBtnOk = mk(L"BUTTON", T(ipsaudio::S_AB_OK), btnStyle, kAbIdOk, W - 252, 484, 110, 36);
    st.hwBtnCancel = mk(L"BUTTON", T(ipsaudio::S_AB_CANCEL), btnStyle, kAbIdCancel, W - 132, 484, 110, 36);
    ipsaudio::ui_font_apply(d);
    {
        const std::uint32_t tot_samples = st.kind == KIND_SND
                                              ? (std::uint32_t)(st.total * 28)
                                              : (std::uint32_t)st.total;
        wchar_t info[400];
        swprintf(info, 400, T(ipsaudio::S_AB_INFO), st.item.c_str(), (unsigned)st.rate,
                 (unsigned)tot_samples,
                 fmt_secs(tot_samples, st.rate ? st.rate : 44100).c_str());
        SetWindowTextW(st.hwInfo, info);
    }
    if (st.kind != KIND_SND) ShowWindow(st.hwBtnClear, SW_HIDE);
    ab_sync_edits(&st);
    if (!st.has_loop) {
        wchar_t m[200];
        if (st.kind == KIND_SND)
            swprintf(m, 200, T(ipsaudio::S_AB_NO_LOOP_SND), (unsigned)(st.total * 28));
        else
            swprintf(m, 200, L"%ls", T(ipsaudio::S_AB_NO_LOOP));
        ab_set_msg(m, false);
    }
    if (!st.wave_ok) ab_set_msg(T(ipsaudio::S_AB_NOWAVE), false);
    EnableWindow(parent, FALSE);
    if (!g_abAutoShot.empty())
        SetTimer(d, 9, 320, nullptr);
    else if (!g_abAutoA.empty())
        SetTimer(d, 9, 120, nullptr);

    MSG msg;
    while (IsWindow(d)) {
        if (!GetMessageW(&msg, nullptr, 0, 0)) break;
        if (!IsDialogMessageW(d, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (IsWindow(d)) v16_close_dialog(d);
    g_ab = nullptr;
    if (parent) {
        EnableWindow(parent, TRUE);
        RedrawWindow(parent, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        SetActiveWindow(parent);
        SetForegroundWindow(parent);
    }
    return st.applied;
}

// PSPSND: export the selected sample to a 16-bit PCM WAV.  Shared by the
// "Export WAV…" button and the generic export handler so the SND page can
// never fall through to the BGM path.
void exportSndWav(HWND hwnd, int r) {
    std::string err;
    const Sample* sp = g_ps.find(g_rows[r].first, g_rows[r].second);
    if (!sp) return;
    int loops = 0;
    if (sp->has_loop && !ask_loop_export(hwnd, &loops)) return;
    wchar_t file[MAX_PATH];
    const std::wstring stem = default_export_stem(KIND_SND, r);
    if (stem.empty())
        wcscpy(file, L"sample.wav");
    else
        swprintf(file, MAX_PATH, L"%ls.wav", stem.c_str());
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_wav();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"wav";
    v17_init_dir(&ofn, "dir_save");
    if (!GetSaveFileNameW(&ofn)) return;
    v17_remember_dir("dir_save", std::wstring(file));
    size_t ns = 0;
    if (!g_ps.extract_wav_looped(g_rows[r].first, g_rows[r].second, narrow(file), loops, &ns,
                                 &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_EXPORTFAIL), MB_ICONERROR);
        return;
    }
    wchar_t st[512];
    swprintf(st, 512, T(ipsaudio::S_ST_EXPORTED), ns, file);
    setStatus(st);
    logf("gui: exported SND WAV seg=%d idx=%d -> %s (%zu samples)", g_rows[r].first,
         g_rows[r].second, narrow(file).c_str(), ns);
    wchar_t done[700];
    swprintf(done, 700, T(ipsaudio::S_EXPORT_DONE_WAV), file);
    MessageBoxW(hwnd, done, T(ipsaudio::S_EXPORT_DONE_TITLE), MB_ICONINFORMATION);
}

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
        const std::wstring stem = default_export_stem(KIND_BGM, r);
        if (stem.empty())
            swprintf(file, MAX_PATH, L"track_%03d.at3", g_rows[r].first);
        else
            swprintf(file, MAX_PATH, L"%ls.at3", stem.c_str());
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = filter_at3();
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"at3";
        v17_init_dir(&ofn, "dir_save");
        if (!GetSaveFileNameW(&ofn)) return;
        v17_remember_dir("dir_save", std::wstring(file));
        if (!g_bg.extract(g_rows[r].first, narrow(file), &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_EXPORTFAIL), MB_ICONERROR);
            return;
        }
        wchar_t st[512];
        swprintf(st, 512, L"%ls  %s", T(ipsaudio::S_EXPORT), file);
        setStatus(st);
        logf("gui: exported BGM AT3 track=%d -> %s", g_rows[r].first, narrow(file).c_str());
        wchar_t done[700];
        swprintf(done, 700, T(ipsaudio::S_EXPORT_DONE_AT3), file);
        MessageBoxW(hwnd, done, T(ipsaudio::S_EXPORT_DONE_TITLE), MB_ICONINFORMATION);
        return;
    }
    exportSndWav(hwnd, r);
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
    std::string err;
    if (g_kind == KIND_SND) {
        exportSndWav(hwnd, r);
        return;
    }
    if (g_kind == KIND_OTHER) {
        const int ei = g_rows[r].first;
        if (ei < 0 || ei >= (int)g_other.entries.size()) return;
        const ipsaudio::OtherEntry& e = g_other.entries[ei];
        wchar_t file[MAX_PATH];
        std::wstring base = widen(e.name);
        const size_t dot = base.find_last_of(L'.');
        if (dot != std::wstring::npos) base = base.substr(0, dot);
        swprintf(file, MAX_PATH, L"%ls.wav", base.c_str());
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = filter_wav();
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"wav";
        v17_init_dir(&ofn, "dir_save");
        if (!GetSaveFileNameW(&ofn)) return;
        v17_remember_dir("dir_save", std::wstring(file));
        bool ok = false;
        if (e.direct_wav) {
            ok = ipsaudio::other_export(e, narrow(file), &err);
        } else {
            const ipsaudio::Psbgm::Decoder d2 = ensureDecoder(hwnd, true);
            if (!d2.ok()) return;
            ok = ipsaudio::other_decode(e, d2, narrow(file), &err);
        }
        if (!ok) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_EXPORTFAIL), MB_ICONERROR);
            return;
        }
        wchar_t st[512];
        swprintf(st, 512, L"%ls  %ls", T(ipsaudio::S_EXPORT_WAV), file);
        setStatus(st);
        logf("gui: exported OTHER WAV '%s' -> %s", e.name.c_str(), narrow(file).c_str());
        wchar_t done[700];
        swprintf(done, 700, T(ipsaudio::S_EXPORT_DONE_WAV), file);
        MessageBoxW(hwnd, done, T(ipsaudio::S_EXPORT_DONE_TITLE), MB_ICONINFORMATION);
        return;
    }
    int loops = 0;
    const ipsaudio::BgmTrack* bt = g_bg.track(g_rows[r].first);
    if (bt && bt->has_smpl && !ask_loop_export(hwnd, &loops)) return;
    const ipsaudio::Psbgm::Decoder dec = ensureDecoder(hwnd, true);
    if (!dec.ok()) return;
    wchar_t file[MAX_PATH];
    const std::wstring stem = default_export_stem(KIND_BGM, r);
    if (stem.empty())
        swprintf(file, MAX_PATH, L"track_%03d.wav", g_rows[r].first);
    else
        swprintf(file, MAX_PATH, L"%ls.wav", stem.c_str());
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_wav();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"wav";
    v17_init_dir(&ofn, "dir_save");
    if (!GetSaveFileNameW(&ofn)) return;
    v17_remember_dir("dir_save", std::wstring(file));
    // Ask whether the extracted AT3 (ATRAC3+) should be kept next to the WAV.
    const bool want_at3 =
        MessageBoxW(hwnd, T(ipsaudio::S_ASK_EXPORT_AT3), T(ipsaudio::S_TIP),
                    MB_ICONQUESTION | MB_YESNO) == IDYES;
    std::string at3_path;
    if (want_at3) {
        std::wstring p(file);
        const size_t slash = p.find_last_of(L"\\/");
        const size_t dot = p.find_last_of(L'.');
        if (dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash))
            p.resize(dot);
        p += L".at3";
        at3_path = narrow(p);
    }
    if (!g_bg.decode_wav_looped(g_rows[r].first, dec, narrow(file), loops, &err,
                                want_at3 ? &at3_path : nullptr)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_EXPORTFAIL), MB_ICONERROR);
        return;
    }
    wchar_t st[512];
    if (want_at3) {
        const std::wstring aw = widen(at3_path);
        swprintf(st, 512, T(ipsaudio::S_ST_EXPORTED_AT3), file, aw.c_str());
    } else {
        swprintf(st, 512, L"%ls  %s", T(ipsaudio::S_EXPORT_WAV), file);
    }
    setStatus(st);
    logf("gui: exported BGM WAV track=%d -> %s (at3=%d)", g_rows[r].first,
         narrow(file).c_str(), want_at3 ? 1 : 0);
    wchar_t done[900];
    if (want_at3)
        swprintf(done, 900, T(ipsaudio::S_EXPORT_DONE_WAV_AT3), file, widen(at3_path).c_str());
    else
        swprintf(done, 900, T(ipsaudio::S_EXPORT_DONE_WAV), file);
    MessageBoxW(hwnd, done, T(ipsaudio::S_EXPORT_DONE_TITLE), MB_ICONINFORMATION);
}


// The BGM side can only write ATRAC3+ through Sony's at3tool; ffmpeg cannot encode
// it.  Ask for the tool once and remember the choice in the ini file.
ipsaudio::Psbgm::Decoder ensureEncoder(HWND hwnd, bool interactive) {
    std::string err;
    const ipsaudio::Psbgm::Decoder found = ipsaudio::Psbgm::find_encoder(exeDir(), ipsaudio::pref_get(g_exePath.c_str(), "encoder"));
    if (found.ok()) return found;
    if (!interactive) return found;
    MessageBoxW(hwnd, T(ipsaudio::S_PICK_DECODER), T(ipsaudio::S_TITLE_DECODER), MB_ICONINFORMATION);
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"at3tool (*.exe)\0*.exe\0All files (*.*)\0*.*\0\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = T(ipsaudio::S_PICK_DECODER);
    if (!GetOpenFileNameW(&ofn)) return found;
    ipsaudio::Psbgm::Decoder chosen;
    chosen.path = narrow(file);
    chosen.kind = ipsaudio::Psbgm::kind_of(chosen.path);
    if (chosen.kind != ipsaudio::Psbgm::DecoderKind::At3Tool) {
        MessageBoxW(hwnd, T(ipsaudio::S_PICK_DECODER), T(ipsaudio::S_TITLE_DECODER), MB_ICONERROR);
        return ipsaudio::Psbgm::Decoder();
    }
    ipsaudio::pref_set(g_exePath.c_str(), "encoder", chosen.path);
    wchar_t st[512];
    swprintf(st, 512, T(ipsaudio::S_DECODER_SAVED), widen(chosen.path).c_str());
    setStatus(st);
    return chosen;
}

// Case-insensitive suffix test for the picked file name.
bool ends_with_ci(const std::wstring& path, const wchar_t* suffix) {
    const size_t n = wcslen(suffix);
    if (path.size() < n) return false;
    for (size_t i = 0; i < n; ++i)
        if (towlower(path[path.size() - n + i]) != towlower(suffix[i])) return false;
    return true;
}

// Upper-case extension label without the dot, for 修改记录 ("song.mp3" -> "MP3").
std::wstring ext_label(const std::wstring& path) {
    const size_t p = path.find_last_of(L'.');
    const size_t s = path.find_last_of(L"\\/");
    if (p == std::wstring::npos || (s != std::wstring::npos && p < s) || p + 1 >= path.size())
        return L"AUDIO";
    std::wstring e = path.substr(p + 1);
    for (auto& c : e) c = (wchar_t)towupper(c);
    return e.size() > 8 ? e.substr(0, 8) : e;
}

// ---------------------------------------------------------------------------------------
// v0.16.1: remembered folders, cross-tab persistence, audio import helpers, PSPBGM picker
// ---------------------------------------------------------------------------------------

// Parent directory of a file or folder path ("C:\a\b.wav" -> "C:\a").
std::wstring v17_dir_of(const std::wstring& path) {
    std::wstring s = path;
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    const size_t p = s.find_last_of(L"\\/");
    if (p == std::wstring::npos) return std::wstring();
    if (p < 3) return s.substr(0, p + 1);
    return s.substr(0, p);
}

// A remembered folder from the ini file, when it still exists.
std::wstring v17_pref_dir(const char* key) {
    const std::string v = ipsaudio::pref_get(g_exePath.c_str(), key);
    if (v.empty()) return std::wstring();
    std::wstring d = widen(v);
    if (d.empty() || GetFileAttributesW(d.c_str()) == INVALID_FILE_ATTRIBUTES) return std::wstring();
    return d;
}

// Remembers the folder of a picked file/folder under an ini key.
void v17_remember_dir(const char* key, const std::wstring& picked) {
    const std::wstring d = v17_dir_of(picked);
    if (d.empty()) return;
    if (ipsaudio::pref_get(g_exePath.c_str(), key) == narrow(d)) return;
    ipsaudio::pref_set(g_exePath.c_str(), key, narrow(d));
    logf("gui: remembered %s = %s", key, narrow(d).c_str());
}

// Sets lpstrInitialDir on a file dialog from a remembered folder.
void v17_init_dir(OPENFILENAMEW* ofn, const char* key, wchar_t* buf, int n) {
    const std::wstring d = v17_pref_dir(key);
    if (d.empty()) return;
    wcsncpy(buf, d.c_str(), (size_t)n - 1);
    buf[n - 1] = 0;
    ofn->lpstrInitialDir = buf;
}

// Overload for dialog call sites that do not keep a scratch buffer around:
// the file dialog copies the string while it is open and only one dialog runs.
void v17_init_dir(OPENFILENAMEW* ofn, const char* key) {
    static wchar_t buf[MAX_PATH];
    const std::wstring d = v17_pref_dir(key);
    if (d.empty()) return;
    wcsncpy(buf, d.c_str(), MAX_PATH - 1);
    buf[MAX_PATH - 1] = 0;
    ofn->lpstrInitialDir = buf;
}

// Parks the state of the current tab before the active tab changes.
void v17_park_tab() {
    if (!g_list || g_tab < 0 || g_tab > 2) return;
    g_top_tab[g_tab] = ListView_GetTopIndex(g_list);
    g_sel_tab[g_tab] = selRow();
    if (g_tab == 0) {
        g_kind_snd = g_kind;
        g_rows_snd = g_rows;
        g_applied_snd = g_applied;
    } else if (g_tab == 1) {
        g_kind_bgm = g_kind;
        g_rows_bgm = g_rows;
        g_applied_bgm = g_applied;
    } else {
        g_kind_other = g_kind;
        g_rows_other = g_rows;
        g_applied_other = g_applied;
    }
}

// Decodes an arbitrary audio file (MP3 / FLAC / MP4 / AT3 / ...) to a temp WAV.
// Plain .wav input is returned untouched.  Runs under the loading overlay.
bool v17_to_wav(HWND hwnd, const std::wstring& picked, const std::wstring& item,
                std::wstring* out_wav, std::string* err) {
    if (ends_with_ci(picked, L".wav")) {
        *out_wav = picked;
        return true;
    }
    const ipsaudio::Psbgm::Decoder dec = ensureDecoder(hwnd, true);
    if (!dec.ok()) {
        if (err) *err = "no decoder available";
        return false;
    }
    const std::wstring tmp = scratch_path(L"ipsaudio_import.wav");
    bool ok = false;
    std::string derr;
    logf("decode: %s -> %s (decoder=%s kind=%d)", narrow(picked).c_str(), narrow(tmp).c_str(),
         dec.path.c_str(), (int)dec.kind);
    runWithLoading(hwnd, item, false, [&](ipsaudio::ProgressFn prog, void* ctx) {
        if (prog) prog(4, ipsaudio::PROG_READ, ctx);
        ok = ipsaudio::Psbgm::decode_file(narrow(picked), dec, narrow(tmp), &derr);
        if (prog) prog(100, ipsaudio::PROG_WRITE, ctx);
    });
    if (!ok) {
        logf("decode failed: %s", derr.c_str());
        if (err) *err = derr.empty() ? "decode failed" : derr;
        return false;
    }
    *out_wav = tmp;
    return true;
}

// Opens the audio file dialog for a PSPSND import.  Any supported audio format
// is accepted; non-WAV sources are decoded to a temp WAV before staging.
// Returns 0 with *file_wav / *desc filled, or 1 when the user cancelled or the
// source could not be decoded.
int v17_choose_snd_source(HWND hwnd, std::wstring* file_wav, std::wstring* desc,
                          std::string* err) {
    if (!g_autoImportPath.empty()) {
        // probes: use the given path instead of opening the file dialog
        const std::wstring picked = g_autoImportPath;
        g_autoImportPath.clear();
        *desc = leaf_name(picked);
        if (!v17_to_wav(hwnd, picked, leaf_name(picked), file_wav, err)) {
            wchar_t e[700];
            swprintf(e, 700, T(ipsaudio::S_IMPORT_DECODEFAIL),
                     widen(err->empty() ? std::string("decode failed") : *err).c_str());
            MessageBoxW(hwnd, e, T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
            return 1;
        }
        return 0;
    }
    wchar_t file[MAX_PATH] = L"";
    wchar_t dirbuf[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_audio();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    v17_init_dir(&ofn, "dir_import", dirbuf, MAX_PATH);
    if (!GetOpenFileNameW(&ofn)) return 1;
    const std::wstring picked(file);
    v17_remember_dir("dir_import", picked);
    *desc = leaf_name(picked);
    if (!v17_to_wav(hwnd, picked, leaf_name(picked), file_wav, err)) {
        wchar_t e[700];
        swprintf(e, 700, T(ipsaudio::S_IMPORT_DECODEFAIL),
                 widen(err->empty() ? std::string("decode failed") : *err).c_str());
        MessageBoxW(hwnd, e, T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
        return 1;
    }
    return 0;
}

// PSPSND: stage one replacement (WAV -> mono 16-bit -> original rate -> PS-ADPCM).
// PSPBGM: stage one complete ATRAC3+ track.

// ============================================================================
// v0.16.0: automatic loudness matching, level meter and snapshot dialogs
// ----------------------------------------------------------------------------
// This block is inserted right before doReplace()/doAppend() so the two import
// handlers and the WndProc below can use it.  The modal dialogs follow the same
// recipe as openLoopDialog(): a plain popup window with its own message loop.
// ============================================================================

std::wstring v16_trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n'))
        --b;
    return s.substr(a, b - a);
}

bool v16_parse_number(const std::wstring& text, double lo, double hi, double* out) {
    const std::wstring t = v16_trim(text);
    if (t.empty()) return false;
    wchar_t* end = nullptr;
    const double v = wcstod(t.c_str(), &end);
    if (!end || end == t.c_str()) return false;
    while (*end == L' ' || *end == L'\t') ++end;
    if (*end != L'\0') return false;
    if (!(v >= lo && v <= hi)) return false;
    *out = v;
    return true;
}

void v16_set_text(HWND edit, double v) {
    wchar_t b[48];
    swprintf(b, 48, L"%.2f", v);
    SetWindowTextW(edit, b);
}

std::wstring v16_now_text(bool compact) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t b[64];
    if (compact)
        swprintf(b, 64, L"%04d%02d%02d_%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour,
                 st.wMinute, st.wSecond);
    else
        swprintf(b, 64, L"%04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour,
                 st.wMinute, st.wSecond);
    return b;
}

bool v16_pref_flag(const std::string& v, bool def) {
    if (v.empty()) return def;
    return !(v == "0" || v == "false" || v == "off");
}

double v16_pref_double(const char* key, double def) {
    const std::string v = ipsaudio::pref_get(g_exePath.c_str(), key);
    if (v.empty()) return def;
    wchar_t* end = nullptr;
    const std::wstring w = widen(v);
    const double x = wcstod(w.c_str(), &end);
    return (end && end != w.c_str()) ? x : def;
}

void loud_load_prefs() {
    const char* exe = g_exePath.c_str();
    g_loud.enabled = v16_pref_flag(ipsaudio::pref_get(exe, "loud_enabled"), g_loud.enabled);
    g_loud.use_peak = v16_pref_flag(ipsaudio::pref_get(exe, "loud_use_peak"), g_loud.use_peak);
    g_loud.target_db = v16_pref_double("loud_target_db", g_loud.target_db);
    g_loud.tolerance_db = v16_pref_double("loud_tolerance_db", g_loud.tolerance_db);
    g_loud.max_boost_db = v16_pref_double("loud_max_boost_db", g_loud.max_boost_db);
    g_loud.max_cut_db = v16_pref_double("loud_max_cut_db", g_loud.max_cut_db);
    g_loud.manual = v16_pref_flag(ipsaudio::pref_get(exe, "loud_manual"), g_loud.manual);
    g_loud.manual_db = v16_pref_double("loud_manual_db", g_loud.manual_db);
    g_loud.ceiling = v16_pref_flag(ipsaudio::pref_get(exe, "loud_ceiling"), g_loud.ceiling);
    g_loud.ceiling_db = v16_pref_double("loud_ceiling_db", g_loud.ceiling_db);
    g_loud.snd_replace = v16_pref_flag(ipsaudio::pref_get(exe, "loud_snd_replace"), g_loud.snd_replace);
    g_loud.snd_append = v16_pref_flag(ipsaudio::pref_get(exe, "loud_snd_append"), g_loud.snd_append);
    g_loud.bgm_replace = v16_pref_flag(ipsaudio::pref_get(exe, "loud_bgm_replace"), g_loud.bgm_replace);
    g_loud.bgm_append = v16_pref_flag(ipsaudio::pref_get(exe, "loud_bgm_append"), g_loud.bgm_append);
    // A hand-edited ini must not leave nonsensical numbers in memory.
    const ipsaudio::LoudnessCond def;
    auto clamp = [](double v, double lo, double hi, double dflt) {
        return (v >= lo && v <= hi) ? v : dflt;
    };
    g_loud.target_db = clamp(g_loud.target_db, -60.0, 0.0, def.target_db);
    g_loud.tolerance_db = clamp(g_loud.tolerance_db, 0.0, 12.0, def.tolerance_db);
    g_loud.max_boost_db = clamp(g_loud.max_boost_db, 0.0, 36.0, def.max_boost_db);
    g_loud.max_cut_db = clamp(g_loud.max_cut_db, -60.0, 0.0, def.max_cut_db);
    g_loud.ceiling_db = clamp(g_loud.ceiling_db, -60.0, 0.0, def.ceiling_db);
    g_loud.manual_db = clamp(g_loud.manual_db, -36.0, 36.0, def.manual_db);
    // v0.17.0: manual gain belongs to a single imported row, never to the shared condition.
    g_loud.manual = false;
    g_loud.manual_db = 0.0;
}

void loud_save_prefs() {
    const char* exe = g_exePath.c_str();
    auto b = [exe](const char* k, bool v) { ipsaudio::pref_set(exe, k, v ? "1" : "0"); };
    auto d = [exe](const char* k, double v) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.4f", v);
        ipsaudio::pref_set(exe, k, buf);
    };
    b("loud_enabled", g_loud.enabled);
    b("loud_use_peak", g_loud.use_peak);
    d("loud_target_db", g_loud.target_db);
    d("loud_tolerance_db", g_loud.tolerance_db);
    d("loud_max_boost_db", g_loud.max_boost_db);
    d("loud_max_cut_db", g_loud.max_cut_db);
    b("loud_manual", g_loud.manual);
    d("loud_manual_db", g_loud.manual_db);
    b("loud_ceiling", g_loud.ceiling);
    d("loud_ceiling_db", g_loud.ceiling_db);
    b("loud_snd_replace", g_loud.snd_replace);
    b("loud_snd_append", g_loud.snd_append);
    b("loud_bgm_replace", g_loud.bgm_replace);
    b("loud_bgm_append", g_loud.bgm_append);
}

ipsaudio::json::Value v16_loud_to_json(const ipsaudio::LoudnessCond& c) {
    using ipsaudio::json::Value;
    Value o = Value::object();
    o.set("enabled", Value::boolean(c.enabled));
    o.set("use_peak", Value::boolean(c.use_peak));
    o.set("target_db", Value::number(c.target_db));
    o.set("tolerance_db", Value::number(c.tolerance_db));
    o.set("max_boost_db", Value::number(c.max_boost_db));
    o.set("max_cut_db", Value::number(c.max_cut_db));
    o.set("manual", Value::boolean(c.manual));
    o.set("manual_db", Value::number(c.manual_db));
    o.set("ceiling", Value::boolean(c.ceiling));
    o.set("ceiling_db", Value::number(c.ceiling_db));
    o.set("snd_replace", Value::boolean(c.snd_replace));
    o.set("snd_append", Value::boolean(c.snd_append));
    o.set("bgm_replace", Value::boolean(c.bgm_replace));
    o.set("bgm_append", Value::boolean(c.bgm_append));
    return o;
}

void v16_loud_from_json(const ipsaudio::json::Value& o, ipsaudio::LoudnessCond* c) {
    if (!o.is_object()) return;
    ipsaudio::LoudnessCond def;
    c->enabled = o.flag("enabled", def.enabled);
    c->use_peak = o.flag("use_peak", def.use_peak);
    c->target_db = o.num("target_db", def.target_db);
    c->tolerance_db = o.num("tolerance_db", def.tolerance_db);
    c->max_boost_db = o.num("max_boost_db", def.max_boost_db);
    c->max_cut_db = o.num("max_cut_db", def.max_cut_db);
    c->manual = o.flag("manual", def.manual);
    c->manual_db = o.num("manual_db", def.manual_db);
    c->ceiling = o.flag("ceiling", def.ceiling);
    c->ceiling_db = o.num("ceiling_db", def.ceiling_db);
    c->snd_replace = o.flag("snd_replace", def.snd_replace);
    c->snd_append = o.flag("snd_append", def.snd_append);
    c->bgm_replace = o.flag("bgm_replace", def.bgm_replace);
    c->bgm_append = o.flag("bgm_append", def.bgm_append);
    // v0.17.0: manual gain belongs to a single imported row, never to the shared condition.
    c->manual = false;
    c->manual_db = 0.0;
}

std::wstring v16_metric_text(bool use_peak) {
    return T(use_peak ? ipsaudio::S_LOUD_PEAK : ipsaudio::S_LOUD_RMS);
}

// Returns an empty string when the condition is usable, otherwise a reason built
// from the localized field names and the valid range.
std::wstring v16_loud_validate(const ipsaudio::LoudnessCond& c) {
    auto bad = [](ipsaudio::StrId label, const wchar_t* range) {
        return std::wstring(T(label)) + L" " + range;
    };
    if (!(c.target_db >= -60.0 && c.target_db <= 0.0))
        return bad(ipsaudio::S_LOUD_TARGET, L"[-60, 0]");
    if (!(c.tolerance_db >= 0.0 && c.tolerance_db <= 12.0))
        return bad(ipsaudio::S_LOUD_TOL, L"[0, 12]");
    if (!(c.max_boost_db >= 0.0 && c.max_boost_db <= 36.0))
        return bad(ipsaudio::S_LOUD_BOOST, L"[0, 36]");
    if (!(c.max_cut_db < 0.0 && c.max_cut_db >= -60.0))
        return bad(ipsaudio::S_LOUD_CUT, L"[-60, 0)");
    if (c.ceiling && !(c.ceiling_db >= -60.0 && c.ceiling_db <= 0.0))
        return bad(ipsaudio::S_LOUD_CEIL, L"[-60, 0]");
    if (c.manual && !(c.manual_db >= -36.0 && c.manual_db <= 36.0))
        return bad(ipsaudio::S_LOUD_MANUAL_DB, L"[-36, 36]");
    if (!c.manual && c.use_peak && c.ceiling && c.target_db > c.ceiling_db + 0.001)
        return std::wstring(T(ipsaudio::S_LOUD_TARGET)) + L" / " + T(ipsaudio::S_LOUD_CEIL);
    return L"";
}

std::wstring v16_loud_result_text(const ipsaudio::LoudnessResult& r,
                                  const ipsaudio::LoudnessCond& c, bool applied) {
    if (!applied || !r.valid) return T(ipsaudio::S_LOUD_RES_NONE);
    const std::wstring metric = v16_metric_text(c.use_peak);
    wchar_t b[400];
    if (c.manual) {
        const double before = c.use_peak ? r.peak_before_db : r.rms_before_db;
        const double after = c.use_peak ? r.peak_after_db : r.rms_after_db;
        swprintf(b, 400, T(ipsaudio::S_LOUD_RES_MANUAL), r.gain_db, metric.c_str(), before, after);
        std::wstring out = b;
        if (r.ceiling_hit) {
            wchar_t c2[160];
            swprintf(c2, 160, T(ipsaudio::S_LOUD_RES_CEIL), c.ceiling_db);
            out += c2;
        }
        return out;
    }
    if (r.adjusted) {
        const double before = c.use_peak ? r.peak_before_db : r.rms_before_db;
        const double after = c.use_peak ? r.peak_after_db : r.rms_after_db;
        swprintf(b, 400, T(ipsaudio::S_LOUD_RES_ADJ), r.gain_db, metric.c_str(), before, after,
                 r.peak_before_db, r.peak_after_db);
        std::wstring out = b;
        if (r.ceiling_hit) {
            wchar_t c2[160];
            swprintf(c2, 160, T(ipsaudio::S_LOUD_RES_CEIL), c.ceiling_db);
            out += c2;
        }
        return out;
    }
    const double measured = c.use_peak ? r.peak_before_db : r.rms_before_db;
    swprintf(b, 400, T(ipsaudio::S_LOUD_RES_RANGE), metric.c_str(), measured, c.target_db,
             c.tolerance_db);
    return b;
}

std::wstring v16_loud_status_suffix(const ipsaudio::LoudnessResult& r,
                                    const ipsaudio::LoudnessCond* cond) {
    if (!cond || !r.valid) return L"";
    if (cond->manual) {
        if (!r.adjusted && !r.ceiling_hit) return L"";
        wchar_t mb[120];
        swprintf(mb, 120, T(ipsaudio::S_LOUD_ST_MANUAL), r.gain_db);
        std::wstring s2 = L" \u00b7 ";
        s2 += mb;
        if (r.ceiling_hit) s2 += T(ipsaudio::S_LOUD_ST_CEIL);
        return s2;
    }
    if (r.adjusted) {
        wchar_t b[120];
        swprintf(b, 120, T(ipsaudio::S_LOUD_ST_ADJ), r.gain_db);
        std::wstring s = L" · ";
        s += b;
        if (r.ceiling_hit) s += T(ipsaudio::S_LOUD_ST_CEIL);
        return s;
    }
    if (r.in_range) return std::wstring(L" · ") + T(ipsaudio::S_LOUD_ST_RANGE);
    return L"";
}

void v16_loud_record(const std::wstring& item, const ipsaudio::LoudnessResult& r,
                     const ipsaudio::LoudnessCond* cond, bool applied) {
    g_loudLastItem = item;
    const ipsaudio::LoudnessCond use = cond ? *cond : ipsaudio::LoudnessCond();
    const std::wstring res = v16_loud_result_text(r, use, applied);
    wchar_t b[700];
    swprintf(b, 700, T(ipsaudio::S_LOUD_LAST_FMT), item.c_str(), res.c_str());
    g_loudLastText = b;
}

// ---- level meter: 40px high strip inside the transport card --------------------------------
const wchar_t* kMeterClass = L"IPSAudioMeterClass";

void meter_paint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    const int W = rc.right - rc.left, H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) {
        EndPaint(h, &ps);
        return;
    }
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, W, H);
    HGDIOBJ old = SelectObject(mem, bmp);
    HBRUSH bg = CreateSolidBrush(kCard);
    FillRect(mem, &rc, bg);
    DeleteObject(bg);
    HFONT f = ipsaudio::ui_font();
    HGDIOBJ of = f ? SelectObject(mem, f) : nullptr;
    SetBkMode(mem, TRANSPARENT);

    const bool playing = ipsaudio::ao_playing();
    const std::wstring head = std::wstring(T(ipsaudio::S_METER_TITLE)) + L"  ·  " +
                              T(playing ? ipsaudio::S_METER_PLAY : ipsaudio::S_METER_IDLE);
    RECT hr{2, 1, 172, 18};
    draw_text(mem, hr, head.c_str(), playing ? kText : kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    const double vals[2] = {g_meterPeakDb, g_meterRmsDb};
    const ipsaudio::StrId labs[2] = {ipsaudio::S_METER_PEAK, ipsaudio::S_METER_RMS};
    for (int i = 0; i < 2; ++i) {
        const int y = 1 + i * 19;
        RECT lr{176, y, 226, y + 17};
        draw_text(mem, lr, T(labs[i]), kMuted, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        const int bx0 = 230;
        const int bx1 = (W > 360) ? (W - 92) : (W - 70);
        if (bx1 > bx0 + 8) {
            RECT track{bx0, y + 4, bx1, y + 14};
            round_box(mem, track, 5, kTrackBg, kTrackBg);
            double db = vals[i];
            double frac = (db + 60.0) / 60.0;
            if (frac < 0.0) frac = 0.0;
            if (frac > 1.0) frac = 1.0;
            if (frac > 0.004) {
                const COLORREF c = db >= -6.0 ? kRed : (db >= -18.0 ? RGB(0xD9, 0x9A, 0x1F) : kGreen);
                RECT fill{bx0, y + 4, bx0 + (int)((bx1 - bx0) * frac), y + 14};
                if (fill.right <= fill.left) fill.right = fill.left + 1;
                round_box(mem, fill, 5, c, c);
            }
        }
        wchar_t vb[48];
        if (g_meterValid && vals[i] > -100.0)
            swprintf(vb, 48, L"%.1f dB", vals[i]);
        else
            wcscpy(vb, L"--");
        RECT vr{bx1 + 6, y, W - 2, y + 17};
        draw_text(mem, vr, vb, g_meterValid ? kText : kMuted, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    if (of) SelectObject(mem, of);
    BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(h, &ps);
}

LRESULT CALLBACK meter_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT:
            meter_paint(h);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void meter_register_class(HINSTANCE inst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = meter_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMeterClass;
    RegisterClassExW(&wc);
}

// Drives the meter from the 33 ms transport timer: fast attack, smooth release.
void meter_update() {
    if (!g_meter) return;
    const bool playing = ipsaudio::ao_playing();
    double p = -120.0, r = -120.0;
    const bool got = playing && ipsaudio::ao_levels(&p, &r);
    const double np = got ? p : -120.0;
    const double nr = got ? r : -120.0;
    auto ball = [](double cur, double nv, double rel) {
        if (nv >= cur) return nv;
        return cur + (nv - cur) * rel;
    };
    const double up = ball(g_meterPeakDb, np, 0.28);
    const double ur = ball(g_meterRmsDb, nr, 0.28);
    if (std::fabs(up - g_meterPeakDb) > 0.04 || std::fabs(ur - g_meterRmsDb) > 0.04 ||
        g_meterValid != playing) {
        g_meterPeakDb = up;
        g_meterRmsDb = ur;
        g_meterValid = playing;
        InvalidateRect(g_meter, nullptr, FALSE);
    }
}

void meter_reset() {
    g_meterPeakDb = -120.0;
    g_meterRmsDb = -120.0;
    g_meterValid = false;
    if (g_meter) InvalidateRect(g_meter, nullptr, FALSE);
}

// ---- shared dialog helpers ------------------------------------------------------------
HBRUSH v16_dialog_bg_brush() {
    static HBRUSH b = nullptr;
    if (!b) b = CreateSolidBrush(kBg);
    return b;
}

HBRUSH v16_dialog_card_brush() {
    static HBRUSH b = nullptr;
    if (!b) b = CreateSolidBrush(kCard);
    return b;
}

HWND v16_make_dialog(HWND parent, const wchar_t* cls, const wchar_t* title, int cw, int ch) {
    const DWORD dlgStyle = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    RECT wr{0, 0, cw, ch};
    AdjustWindowRectEx(&wr, dlgStyle, FALSE, WS_EX_DLGMODALFRAME);
    const int ow = wr.right - wr.left, oh = wr.bottom - wr.top;
    RECT pr{0, 0, 0, 0};
    if (parent) GetWindowRect(parent, &pr);
    const int px = pr.left + ((pr.right - pr.left) - ow) / 2;
    const int py = pr.top + ((pr.bottom - pr.top) - oh) / 2;
    return CreateWindowExW(WS_EX_DLGMODALFRAME, cls, title, dlgStyle, px, py, ow, oh, parent,
                           nullptr, GetModuleHandleW(nullptr), nullptr);
}

// ---- loudness dialog --------------------------------------------------------------------
struct LoudDlg {
    HWND wnd = nullptr;
    HWND hwEnable = nullptr, hwRms = nullptr, hwPeak = nullptr;
    HWND hwTarget = nullptr, hwTol = nullptr, hwBoost = nullptr, hwCut = nullptr;
    HWND hwCeilOn = nullptr, hwCeil = nullptr;
    HWND hwManual = nullptr, hwManualDb = nullptr, hwManualTarget = nullptr;
    HWND hwSndRep = nullptr, hwSndApp = nullptr, hwBgmRep = nullptr, hwBgmApp = nullptr;
    HWND hwLast = nullptr, hwHint = nullptr, hwMsg = nullptr;
    HWND hwOk = nullptr, hwCancel = nullptr, hwReset = nullptr;
    ipsaudio::LoudnessCond cond;
    int gain_item = -1;  // v0.17.0: tracked row the manual gain applies to (-1 = none)
    bool gain_man_on = false;
    double gain_man_db = 0.0;
    bool msgErr = false;
    bool ok = false;
    bool ending = false;
};

LoudDlg* g_loudDlg = nullptr;

const wchar_t* kLoudDlgClass = L"IPSAudioLoudDlgClass";

void loud_set_msg(LoudDlg* st, const std::wstring& text, bool err) {
    st->msgErr = err;
    if (st->hwMsg) SetWindowTextW(st->hwMsg, text.c_str());
    if (st->wnd) InvalidateRect(st->hwMsg, nullptr, TRUE);
}

void loud_fill_fields(LoudDlg* st, const ipsaudio::LoudnessCond& c) {
    SendMessageW(st->hwEnable, BM_SETCHECK, c.enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(st->hwRms, BM_SETCHECK, c.use_peak ? BST_UNCHECKED : BST_CHECKED, 0);
    SendMessageW(st->hwPeak, BM_SETCHECK, c.use_peak ? BST_CHECKED : BST_UNCHECKED, 0);
    v16_set_text(st->hwTarget, c.target_db);
    v16_set_text(st->hwTol, c.tolerance_db);
    v16_set_text(st->hwBoost, c.max_boost_db);
    v16_set_text(st->hwCut, c.max_cut_db);
    SendMessageW(st->hwCeilOn, BM_SETCHECK, c.ceiling ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(st->hwManual, BM_SETCHECK, c.manual ? BST_CHECKED : BST_UNCHECKED, 0);
    v16_set_text(st->hwManualDb, c.manual_db);
    v16_set_text(st->hwCeil, c.ceiling_db);
    SendMessageW(st->hwSndRep, BM_SETCHECK, c.snd_replace ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(st->hwSndApp, BM_SETCHECK, c.snd_append ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(st->hwBgmRep, BM_SETCHECK, c.bgm_replace ? BST_CHECKED : BST_UNCHECKED, 0);
    SendMessageW(st->hwBgmApp, BM_SETCHECK, c.bgm_append ? BST_CHECKED : BST_UNCHECKED, 0);
    const bool on = c.enabled != 0;
    EnableWindow(st->hwRms, on);
    EnableWindow(st->hwPeak, on);
    EnableWindow(st->hwTarget, on);
    EnableWindow(st->hwTol, on);
    EnableWindow(st->hwBoost, on);
    EnableWindow(st->hwCut, on);
    EnableWindow(st->hwCeilOn, on);
    EnableWindow(st->hwCeil, on && c.ceiling);
    // v0.17.0: the manual gain belongs to the selected imported row only.  It is not
    // gated by the automatic switch and is disabled while the selection is not such a row.
    const bool tgt = st->gain_item >= 0;
    EnableWindow(st->hwManual, tgt);
    EnableWindow(st->hwManualDb, tgt && c.manual);
    EnableWindow(st->hwSndRep, on);
    EnableWindow(st->hwSndApp, on);
    EnableWindow(st->hwBgmRep, on);
    EnableWindow(st->hwBgmApp, on);
}

bool loud_read_fields(LoudDlg* st, ipsaudio::LoudnessCond* out, std::wstring* err) {
    const bool enabled = SendMessageW(st->hwEnable, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool use_peak = SendMessageW(st->hwPeak, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool ceiling = SendMessageW(st->hwCeilOn, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool manual = SendMessageW(st->hwManual, BM_GETCHECK, 0, 0) == BST_CHECKED;
    wchar_t tb[64] = L"", ob[64] = L"", bb[64] = L"", cb[64] = L"", lb[64] = L"", mb[64] = L"";
    GetWindowTextW(st->hwTarget, tb, 64);
    GetWindowTextW(st->hwTol, ob, 64);
    GetWindowTextW(st->hwBoost, bb, 64);
    GetWindowTextW(st->hwCut, cb, 64);
    GetWindowTextW(st->hwCeil, lb, 64);
    GetWindowTextW(st->hwManualDb, mb, 64);
    ipsaudio::LoudnessCond c;
    c.enabled = enabled;
    c.use_peak = use_peak;
    c.ceiling = ceiling;
    c.manual = manual;
    c.snd_replace = SendMessageW(st->hwSndRep, BM_GETCHECK, 0, 0) == BST_CHECKED;
    c.snd_append = SendMessageW(st->hwSndApp, BM_GETCHECK, 0, 0) == BST_CHECKED;
    c.bgm_replace = SendMessageW(st->hwBgmRep, BM_GETCHECK, 0, 0) == BST_CHECKED;
    c.bgm_append = SendMessageW(st->hwBgmApp, BM_GETCHECK, 0, 0) == BST_CHECKED;
    auto parse = [err](ipsaudio::StrId label, const std::wstring& text, double lo, double hi,
                       double* dst) {
        if (!v16_parse_number(text, lo, hi, dst)) {
            *err = std::wstring(T(label)) + L" ";
            wchar_t rb[48];
            swprintf(rb, 48, L"[%.0f, %.0f]", lo, hi);
            *err += rb;
            return false;
        }
        return true;
    };
    if (!parse(ipsaudio::S_LOUD_TARGET, tb, -60.0, 0.0, &c.target_db)) return false;
    if (!parse(ipsaudio::S_LOUD_TOL, ob, 0.0, 12.0, &c.tolerance_db)) return false;
    if (!parse(ipsaudio::S_LOUD_BOOST, bb, 0.0, 36.0, &c.max_boost_db)) return false;
    if (!parse(ipsaudio::S_LOUD_CUT, cb, -60.0, 0.0, &c.max_cut_db)) return false;
    if (ceiling && !parse(ipsaudio::S_LOUD_CEIL, lb, -60.0, 0.0, &c.ceiling_db)) return false;
    if (!ceiling) c.ceiling_db = 0.0;
    if (manual && !parse(ipsaudio::S_LOUD_MANUAL_DB, mb, -36.0, 36.0, &c.manual_db)) return false;
    if (!manual) c.manual_db = 0.0;
    *out = c;
    return true;
}

LRESULT CALLBACK loud_dlg_proc(HWND d, UINT msg, WPARAM wp, LPARAM lp) {
    LoudDlg* st = g_loudDlg;
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(d, &ps);
            RECT rc;
            GetClientRect(d, &rc);
            fill_color(dc, rc, kBg);
            EndPaint(d, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wp;
            HWND h = (HWND)lp;
            SetBkMode(dc, TRANSPARENT);
            COLORREF col = kText;
            if (st && h == st->hwMsg) col = st->msgErr ? kRed : kMuted;
            else if (st && h == st->hwHint) col = kMuted;
            else if (st && h == st->hwLast) col = kText;
            SetTextColor(dc, col);
            return (LRESULT)v16_dialog_bg_brush();
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)wp;
            SetBkColor(dc, kCard);
            SetTextColor(dc, kText);
            return (LRESULT)v16_dialog_card_brush();
        }
        case WM_CTLCOLORBTN: {
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)v16_dialog_bg_brush();
        }
        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT* di = (const DRAWITEMSTRUCT*)lp;
            if (di && di->CtlType == ODT_BUTTON) {
                paint_button(di);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            if (!st) break;
            const int id = LOWORD(wp);
            if (id == kAbIdCancel) {
                st->ending = true;
                v16_close_dialog(d);
                return 0;
            }
            if (id == kAbIdOk) {
                ipsaudio::LoudnessCond c;
                std::wstring err;
                if (!loud_read_fields(st, &c, &err)) {
                    wchar_t b[400];
                    swprintf(b, 400, T(ipsaudio::S_LOUD_BAD), err.c_str());
                    loud_set_msg(st, b, true);
                    return 0;
                }
                const std::wstring verr = v16_loud_validate(c);
                if (!verr.empty()) {
                    wchar_t b[400];
                    swprintf(b, 400, T(ipsaudio::S_LOUD_BAD), verr.c_str());
                    loud_set_msg(st, b, true);
                    return 0;
                }
                // v0.17.0: the manual gain is a per-row override; the shared condition
                // only keeps the automatic matching settings.
                {
                    const bool man_on = c.manual && st->gain_item >= 0;
                    st->gain_man_on = man_on;
                    st->gain_man_db = man_on ? c.manual_db : 0.0;
                    c.manual = false;
                    c.manual_db = 0.0;
                }
                // v0.16.6: 修改记录 for the loudness condition (only changed fields).
                {
                    const std::wstring diff = edit_loud_diff_text(g_loud, c);
                    if (!diff.empty()) edit_record(edit_where(L"响度条件"), diff, L"");
                }
                g_loud = c;
                loud_save_prefs();
                st->ok = true;
                st->ending = true;
                logf("loud: saved enabled=%d peak=%d target=%.2f tol=%.2f boost=%.2f cut=%.2f "
                     "ceiling=%d@%.2f scope=%d%d%d%d manual_item=%d on=%d db=%.2f",
                     (int)c.enabled, (int)c.use_peak, c.target_db, c.tolerance_db, c.max_boost_db,
                     c.max_cut_db, (int)c.ceiling, c.ceiling_db, (int)c.snd_replace,
                     (int)c.snd_append, (int)c.bgm_replace, (int)c.bgm_append, st->gain_item,
                     (int)st->gain_man_on, st->gain_man_db);
                v16_close_dialog(d);
                return 0;
            }
            if (id == kLoudIdReset) {
                ipsaudio::LoudnessCond def;
                if (st->gain_item >= 0 && (std::size_t)st->gain_item < g_gain_items.size()) {
                    def.manual = g_gain_items[st->gain_item].man_on;
                    def.manual_db = g_gain_items[st->gain_item].man_db;
                }
                loud_fill_fields(st, def);
                loud_set_msg(st, L"", false);
                return 0;
            }
            if (id == kLoudIdEnable || id == kLoudIdCeilOn || id == kLoudIdManual) {
                const bool on = SendMessageW(st->hwEnable, BM_GETCHECK, 0, 0) == BST_CHECKED;
                const bool cl = SendMessageW(st->hwCeilOn, BM_GETCHECK, 0, 0) == BST_CHECKED;
                const bool ml = SendMessageW(st->hwManual, BM_GETCHECK, 0, 0) == BST_CHECKED;
                EnableWindow(st->hwRms, on);
                EnableWindow(st->hwPeak, on);
                EnableWindow(st->hwTarget, on);
                EnableWindow(st->hwTol, on);
                EnableWindow(st->hwBoost, on);
                EnableWindow(st->hwCut, on);
                EnableWindow(st->hwCeilOn, on);
                EnableWindow(st->hwCeil, on && cl);
                const bool tgt = st->gain_item >= 0;
                EnableWindow(st->hwManual, tgt);
                EnableWindow(st->hwManualDb, tgt && ml);
                EnableWindow(st->hwSndRep, on);
                EnableWindow(st->hwSndApp, on);
                EnableWindow(st->hwBgmRep, on);
                EnableWindow(st->hwBgmApp, on);
                return 0;
            }
            break;
        }
        case WM_TIMER:
            if (st && wp == 1 && !g_loudAutoShot.empty() && !st->ending) {
                KillTimer(d, 1);
                saveShot(d, g_loudAutoShot.c_str());
                g_loudAutoShot.clear();
                PostMessageW(d, WM_COMMAND, (WPARAM)kAbIdOk, 0);
                return 0;
            }
            break;
        case WM_CLOSE:
            if (st) st->ending = true;
            v16_close_dialog(d);
            return 0;
    }
    return DefWindowProcW(d, msg, wp, lp);
}

void loud_register_class() {
    static bool done = false;
    if (done) return;
    done = true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = loud_dlg_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kLoudDlgClass;
    RegisterClassExW(&wc);
}

bool openLoudnessDialog(HWND parent) {
    loud_register_class();
    LoudDlg st;
    const int W = 760, CH = 550;
    HWND d = v16_make_dialog(parent, kLoudDlgClass, T(ipsaudio::S_LOUD_TITLE), W, CH);
    if (!d) return false;
    st.wnd = d;
    g_loudDlg = &st;
    st.gain_item = gain_selected();
    const HINSTANCE hi = GetModuleHandleW(nullptr);
    auto mk = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w,
                  int h) -> HWND {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, d,
                               (HMENU)(INT_PTR)id, hi, nullptr);
    };
    const DWORD btnStyle = WS_TABSTOP | BS_OWNERDRAW;
    const DWORD editStyle = WS_TABSTOP | ES_AUTOHSCROLL | ES_LEFT | WS_BORDER;
    const DWORD chkStyle = WS_TABSTOP | BS_AUTOCHECKBOX;
    const DWORD radioStyle = WS_TABSTOP | BS_AUTORADIOBUTTON;

    st.hwEnable = mk(L"BUTTON", T(ipsaudio::S_LOUD_ENABLE), chkStyle, kLoudIdEnable, 18, 14, W - 36,
                     24);
    mk(L"STATIC", T(ipsaudio::S_LOUD_METRIC), SS_LEFT, 0, 18, 48, 100, 22);
    st.hwRms = mk(L"BUTTON", T(ipsaudio::S_LOUD_RMS), radioStyle | WS_GROUP, kLoudIdRms, 122, 48, 176,
                  24);
    st.hwPeak = mk(L"BUTTON", T(ipsaudio::S_LOUD_PEAK), radioStyle, kLoudIdPeak, 306, 48, 160, 24);

    mk(L"STATIC", T(ipsaudio::S_LOUD_TARGET), SS_LEFT, 0, 18, 86, 130, 22);
    mk(L"STATIC", T(ipsaudio::S_LOUD_TOL), SS_LEFT, 0, 158, 86, 128, 22);
    mk(L"STATIC", T(ipsaudio::S_LOUD_BOOST), SS_LEFT, 0, 296, 86, 128, 22);
    mk(L"STATIC", T(ipsaudio::S_LOUD_CUT), SS_LEFT, 0, 434, 86, 128, 22);
    st.hwTarget = mk(L"EDIT", L"", editStyle, kLoudIdTarget, 18, 110, 120, 28);
    st.hwTol = mk(L"EDIT", L"", editStyle, kLoudIdTol, 158, 110, 108, 28);
    st.hwBoost = mk(L"EDIT", L"", editStyle, kLoudIdBoost, 296, 110, 108, 28);
    st.hwCut = mk(L"EDIT", L"", editStyle, kLoudIdCut, 434, 110, 108, 28);

    st.hwManual = mk(L"BUTTON", T(ipsaudio::S_LOUD_MANUAL), chkStyle, kLoudIdManual, 18, 152, 258,
                     24);
    st.hwManualTarget = mk(L"STATIC", L"", SS_LEFT, kLoudIdManualTarget, 284, 152, 208, 24);
    mk(L"STATIC", T(ipsaudio::S_LOUD_MANUAL_DB), SS_LEFT, 0, 500, 152, 112, 24);
    st.hwManualDb = mk(L"EDIT", L"", editStyle, kLoudIdManualDb, 616, 150, 108, 28);

    st.hwCeilOn = mk(L"BUTTON", T(ipsaudio::S_LOUD_CEIL_ON), chkStyle, kLoudIdCeilOn, 18, 192, 250,
                     24);
    mk(L"STATIC", T(ipsaudio::S_LOUD_CEIL), SS_LEFT, 0, 280, 192, 130, 24);
    st.hwCeil = mk(L"EDIT", L"", editStyle, kLoudIdCeil, 414, 190, 108, 28);

    mk(L"STATIC", T(ipsaudio::S_LOUD_SCOPE), SS_LEFT, 0, 18, 236, 130, 22);
    st.hwSndRep = mk(L"BUTTON", T(ipsaudio::S_LOUD_SND_REP), chkStyle, kLoudIdSndRep, 18, 260, 172,
                     24);
    st.hwSndApp = mk(L"BUTTON", T(ipsaudio::S_LOUD_SND_APP), chkStyle, kLoudIdSndApp, 198, 260, 172,
                     24);
    st.hwBgmRep = mk(L"BUTTON", T(ipsaudio::S_LOUD_BGM_REP), chkStyle, kLoudIdBgmRep, 378, 260, 172,
                     24);
    st.hwBgmApp = mk(L"BUTTON", T(ipsaudio::S_LOUD_BGM_APP), chkStyle, kLoudIdBgmApp, 558, 260, 172,
                     24);

    mk(L"STATIC", T(ipsaudio::S_LOUD_LAST), SS_LEFT, 0, 18, 302, 260, 22);
    st.hwLast = mk(L"STATIC", L"", SS_LEFT, kLoudIdLast, 18, 326, W - 36, 44);
    st.hwHint = mk(L"STATIC", T(ipsaudio::S_LOUD_HINT), SS_LEFT, kLoudIdHint, 18, 380, W - 36, 72);
    st.hwMsg = mk(L"STATIC", L"", SS_LEFT, kLoudIdMsg, 18, 460, W - 36, 26);
    st.hwReset = mk(L"BUTTON", T(ipsaudio::S_LOUD_RESET), btnStyle, kLoudIdReset, 18, 500, 140, 36);
    st.hwOk = mk(L"BUTTON", T(ipsaudio::S_AB_OK), btnStyle, kAbIdOk, W - 252, 500, 110, 36);
    st.hwCancel = mk(L"BUTTON", T(ipsaudio::S_AB_CANCEL), btnStyle, kAbIdCancel, W - 132, 500, 110,
                     36);
    ipsaudio::ui_font_apply(d);
    {
        ipsaudio::LoudnessCond shown = g_loud;
        if (st.gain_item >= 0 && (std::size_t)st.gain_item < g_gain_items.size()) {
            const GainItem& gi = g_gain_items[st.gain_item];
            shown.manual = gi.man_on;
            shown.manual_db = gi.man_on ? gi.man_db : 0.0;
            wchar_t tb[240];
            swprintf(tb, 240, T(ipsaudio::S_LOUD_MANUAL_TARGET), gi.item.c_str());
            SetWindowTextW(st.hwManualTarget, tb);
        } else {
            shown.manual = false;
            shown.manual_db = 0.0;
            SetWindowTextW(st.hwManualTarget, T(ipsaudio::S_LOUD_MANUAL_NONE));
        }
        loud_fill_fields(&st, shown);
    }
    SetWindowTextW(st.hwLast, g_loudLastText.empty() ? T(ipsaudio::S_LOUD_LAST_NONE)
                                                      : g_loudLastText.c_str());
    if (parent) EnableWindow(parent, FALSE);
    // The message loop below also waits for the dialog's own timer (auto shot probe).
    if (!g_loudAutoShot.empty()) SetTimer(d, 1, 380, nullptr);
    MSG msg;
    while (IsWindow(d)) {
        if (!GetMessageW(&msg, nullptr, 0, 0)) break;
        if (!IsDialogMessageW(d, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (IsWindow(d)) v16_close_dialog(d);
    g_loudDlg = nullptr;
    if (st.ok && st.gain_item >= 0 && (std::size_t)st.gain_item < g_gain_items.size()) {
        GainItem& gi = g_gain_items[st.gain_item];
        gi.man_on = st.gain_man_on;
        gi.man_db = st.gain_man_on ? st.gain_man_db : 0.0;
        logf("loud: manual row %d (%ls) on=%d db=%.2f", st.gain_item, narrow(gi.item).c_str(),
             (int)gi.man_on, gi.man_db);
    }
    if (parent) {
        EnableWindow(parent, TRUE);
        RedrawWindow(parent, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        SetActiveWindow(parent);
        SetForegroundWindow(parent);
    }
    return st.ok;
}


// ---- snapshots: save / restore the whole editing session as JSON ---------------------------
std::wstring snap_dir() { return widen(exeDir()) + L"\\snapshots"; }

bool v16_mkdir(const std::wstring& dir) {
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS;
}

bool v16_read_file(const std::wstring& path, std::string* out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    out->clear();
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out->append(buf, n);
    fclose(f);
    return true;
}

bool v16_write_file(const std::wstring& path, const std::string& data) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    const bool ok = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
    fclose(f);
    return ok;
}

std::wstring v16_snap_safe_name(const std::wstring& in) {
    std::wstring out;
    for (wchar_t ch : v16_trim(in)) {
        if (ch < 0x20 || ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' || ch == L'?' ||
            ch == L'"' || ch == L'<' || ch == L'>' || ch == L'|')
            out.push_back(L'_');
        else
            out.push_back(ch);
    }
    while (!out.empty() && (out.back() == L'.' || out.back() == L' ')) out.pop_back();
    if (out.size() > 80) out.resize(80);
    return out;
}

bool v16_snap_list(std::vector<std::wstring>* names) {
    names->clear();
    WIN32_FIND_DATAW fd;
    const std::wstring pat = snap_dir() + L"\\*.json";
    HANDLE h = FindFirstFileW(pat.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    struct It {
        std::wstring name;
        FILETIME t;
    };
    std::vector<It> v;
    do {
        const std::wstring n = fd.cFileName;
        if (n.size() > 5 && n.compare(n.size() - 5, 5, L".json") == 0)
            v.push_back({n.substr(0, n.size() - 5), fd.ftLastWriteTime});
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(v.begin(), v.end(),
              [](const It& a, const It& b) { return CompareFileTime(&a.t, &b.t) > 0; });
    for (const It& it : v) names->push_back(it.name);
    return !names->empty();
}

std::wstring v16_file_time_text(const std::wstring& name) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExW((snap_dir() + L"\\" + name + L".json").c_str(), GetFileExInfoStandard,
                              &fad))
        return L"";
    FILETIME ft = fad.ftLastWriteTime;
    SYSTEMTIME utc, loc;
    FileTimeToSystemTime(&ft, &utc);
    SystemTimeToTzSpecificLocalTime(nullptr, &utc, &loc);
    wchar_t b[64];
    swprintf(b, 64, L"%04d-%02d-%02d %02d:%02d", loc.wYear, loc.wMonth, loc.wDay, loc.wHour,
             loc.wMinute);
    return b;
}

// Re-reads the PPVA record of every sample that was appended to the container
// after it was opened (the append handler stores their metadata in a side map).
void snd_capture_base() {
    g_snd_base_last.clear();
    for (const ipsaudio::Section& s : g_ps.sections) {
        int& v = g_snd_base_last[s.index];
        v = -1;
        for (const Sample& sp : s.samples)
            if ((int)sp.index > v) v = (int)sp.index;
    }
}

int snd_base_last(int seg) {
    const auto it = g_snd_base_last.find(seg);
    return it == g_snd_base_last.end() ? -1 : it->second;
}

// v0.17.1: finds the tracked gain item of one staged row (PSPSND key or PSPBGM index).
const GainItem* gain_find_item(Kind kind, int a, int b) {
    for (const auto& it : g_gain_items)
        if (it.kind == kind && it.a == a && it.b == b) return &it;
    return nullptr;
}

struct SnapStats {
    int staged = 0;
    int snd_staged = 0;
    int bgm_staged = 0;
    int notes = 0;
    int marks = 0;
    int appended = 0;
};

std::string v16_snapshot_json(SnapStats* stats, const std::wstring& display_name) {
    using ipsaudio::json::Value;
    Value root = Value::object();
    root.set("app", Value::string("IndexPSPAudioEditor"));
    root.set("format", Value::number(1));
    root.set("version", Value::string("0.16.1"));
    root.set("saved", Value::string(ipsaudio::wide_to_utf8(v16_now_text(false))));
    root.set("name", Value::string(ipsaudio::wide_to_utf8(display_name)));

    Value audio = Value::object();
    audio.set("kind", Value::number((int)g_kind));
    audio.set("path", Value::string(current_path()));
    audio.set("other_dir", Value::string(g_kind == KIND_OTHER ? g_other.root : std::string()));
    audio.set("loop_play", Value::boolean(g_loopPlay));
    audio.set("rate_custom", Value::boolean(g_rateCustom));
    audio.set("meter", Value::boolean(g_showMeter));
    const ipsaudio::json::Value loud = v16_loud_to_json(g_loud);
    for (const auto& kv : loud.members()) audio.set(kv.first, kv.second);
    audio.set("loud_last_item", Value::string(ipsaudio::wide_to_utf8(g_loudLastItem)));
    audio.set("loud_last_text", Value::string(ipsaudio::wide_to_utf8(g_loudLastText)));
    root.set("audio", audio);

    Value tabs = Value::object();
    Value top = Value::array(), sel = Value::array();
    for (int i = 0; i < 3; ++i) {
        top.push(Value::number(g_top_tab[i]));
        sel.push(Value::number(g_sel_tab[i]));
    }
    tabs.set("top", top);
    tabs.set("sel", sel);
    root.set("tabs", tabs);

    Value other = Value::object();
    other.set("dir", Value::string(current_path()));
    other.set("root", Value::string(g_kind == KIND_OTHER ? g_other.root : std::string()));
    // Remembered dialog folders: they are part of how the session is set up.
    Value dirs = Value::object();
    for (const char* key : {"dir_open", "dir_other", "dir_import", "dir_save"}) {
        dirs.set(key, Value::string(ipsaudio::pref_get(g_exePath.c_str(), key)));
    }
    other.set("dirs", dirs);
    root.set("other", other);

    Value snd = Value::object();
    Value snd_over = Value::array();
    SnapStats st;
    for (const auto& kv : g_ps.over) {
        Value e = Value::object();
        e.set("seg", Value::number(kv.first.first));
        e.set("index", Value::number(kv.first.second));
        e.set("data", Value::string(ipsaudio::json::b64_encode(kv.second)));
        const auto rit = g_ps.over_rate.find(kv.first);
        if (rit != g_ps.over_rate.end()) e.set("rate", Value::number((double)rit->second));
        if (g_ps.rate_only.count(kv.first)) e.set("rate_only", Value::boolean(true));
        const Sample* sp = g_ps.find(kv.first.first, kv.first.second);
        if (sp && (int)sp->index > snd_base_last(sp->seg)) {
            e.set("appended", Value::boolean(true));
            e.set("meta_rate", Value::number(sp->rate));
            e.set("meta_size", Value::number(sp->size));
            e.set("has_loop", Value::boolean(sp->has_loop));
            e.set("loop_sf", Value::number(sp->loop_start_frame));
            e.set("loop_ef", Value::number(sp->loop_end_frame));
            ++st.appended;
        }
        if (const GainItem* gi = gain_find_item(KIND_SND, kv.first.first, kv.first.second)) {
            Value g = Value::object();
            g.set("on", Value::boolean(gi->gain_on));
            g.set("man", Value::boolean(gi->man_on));
            g.set("man_db", Value::number(gi->man_db));
            g.set("item", Value::string(ipsaudio::wide_to_utf8(gi->item)));
            std::string sb;
            if (v16_read_file(gi->src, &sb) && !sb.empty())
                g.set("src", Value::string(ipsaudio::json::b64_encode(
                                   std::vector<uint8_t>(sb.begin(), sb.end()))));
            e.set("gain", g);
        }
        snd_over.push(e);
    }
    snd.set("over", snd_over);
    root.set("snd", snd);
    st.snd_staged = (int)g_ps.over.size();

    Value bgm = Value::object();
    Value bgm_over = Value::array();
    for (const auto& kv : g_bg.staged_images()) {
        Value e = Value::object();
        e.set("index", Value::number(kv.first));
        e.set("data", Value::string(ipsaudio::json::b64_encode(kv.second)));
        if (const GainItem* gi = gain_find_item(KIND_BGM, kv.first, -1)) {
            Value g = Value::object();
            g.set("on", Value::boolean(gi->gain_on));
            g.set("man", Value::boolean(gi->man_on));
            g.set("man_db", Value::number(gi->man_db));
            g.set("item", Value::string(ipsaudio::wide_to_utf8(gi->item)));
            std::string sb;
            if (v16_read_file(gi->src, &sb) && !sb.empty())
                g.set("src", Value::string(ipsaudio::json::b64_encode(
                                   std::vector<uint8_t>(sb.begin(), sb.end()))));
            e.set("gain", g);
        }
        bgm_over.push(e);
    }
    bgm.set("over", bgm_over);
    root.set("bgm", bgm);
    st.bgm_staged = (int)g_bg.staged_images().size();
    st.staged = st.snd_staged + st.bgm_staged;

    Value notes = Value::array();
    for (const auto& e : g_notes.entries()) {
        Value o = Value::object();
        o.set("kind", Value::string(e.kind));
        o.set("index", Value::number(e.index));
        o.set("sub", Value::number(e.sub));
        o.set("label", Value::string(ipsaudio::wide_to_utf8(e.label)));
        notes.push(o);
    }
    root.set("notes", notes);
    st.notes = (int)g_notes.size();

    Value marks = Value::array();
    for (const auto& e : g_marks.entries()) {
        Value o = Value::object();
        o.set("kind", Value::string(e.kind));
        o.set("index", Value::number(e.index));
        o.set("sub", Value::number(e.sub));
        o.set("value", Value::number(e.value));
        marks.push(o);
    }
    root.set("marks", marks);
    st.marks = (int)g_marks.size();
    if (stats) *stats = st;
    return root.dump(1);
}

// Loads an audio container the way doOpen() does, without any dialogs.
bool v16_load_audio_path(const std::string& path, std::string* err) {
    if (GetFileAttributesW(widen(path).c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (err) *err = "file not found";
        return false;
    }
    flush_rate_record();
    const size_t old_pending = pendingCount();
    if (old_pending && !g_snapRestoreActive) {
        // v0.16.6: 修改记录 for staged edits dropped by opening another file.
        const std::wstring where =
            edit_where((L"待应用修改（" + std::to_wstring(old_pending) + L" 处）").c_str());
        edit_record(where, L"打开文件：" + widen(path),
                    L"丢弃未保存的暂存修改 " + std::to_wstring(old_pending) + L" 处");
    }
    if (pendingCount()) {
        g_ps.clear_pending();
        g_bg.clear_pending();
        g_applied.clear();
    }
    closeCurrent();
    Kind kind = sniff(path);
    std::string e;
    if (kind == KIND_BGM) {
        if (!g_bg.load(path, &e)) kind = KIND_NONE;
    } else if (kind == KIND_SND) {
        if (!g_ps.load(path, &e)) kind = KIND_NONE;
    } else {
        if (g_bg.load(path, &e)) {
            kind = KIND_BGM;
        } else if (g_ps.load(path, &e)) {
            kind = KIND_SND;
        }
    }
    if (kind == KIND_NONE) {
        if (err) *err = e;
        return false;
    }
    g_kind = kind;
    g_tab = (kind == KIND_BGM) ? 1 : 0;
    if (kind == KIND_SND) {
        g_kind_snd = kind;
        g_applied_snd.clear();
    } else {
        g_kind_bgm = kind;
        g_applied_bgm.clear();
    }
    g_applied.clear();
    g_rows.clear();
    g_marks = ipsaudio::Marks();
    g_marks.load(kind == KIND_BGM ? g_bg.path() : g_ps.path);
    g_notes.load(kind == KIND_BGM ? g_bg.path() : g_ps.path);
    if (kind == KIND_BGM && !g_decoder.ok()) {
        g_decoder = ensureEmbeddedDecoder();
        if (!g_decoder.ok())
            g_decoder = Psbgm::find_decoder(exeDir(), ipsaudio::pref_get(g_exePath.c_str(), "decoder"));
    }
    ipsaudio::ui_font_apply(g_hwnd);
    applyKindLabels(g_hwnd);
    layout(g_hwnd);
    g_top_tab[g_tab] = 0;
    g_sel_tab[g_tab] = -1;
    fillList();
    if (kind == KIND_SND) snd_capture_base();
    return true;
}

// Restores a snapshot on top of a fresh load of the recorded audio container.
// staged_out receives the number of restored pending edits.  Nothing is written
// to any audio container (the user still presses Save).
bool v16_snapshot_restore(const std::string& text, int* staged_out, std::wstring* err) {
    using ipsaudio::json::Value;
    if (staged_out) *staged_out = 0;
    // v0.16.7: a restored snapshot replaces the imported-audio tracking (the staged audio
    // comes from the snapshot itself, there is no source WAV to re-render from).
    gain_clear();
    // v0.16.6: pending edits of the page being replaced (for the 修改记录 line).
    const size_t old_pending = pendingCount();
    const std::wstring old_pending_txt =
        old_pending ? (L"丢弃当前未保存的暂存修改 " + std::to_wstring(old_pending) + L" 处")
                    : std::wstring();
    Value root;
    std::string perr;
    if (!Value::parse(text, &root, &perr) || !root.is_object() ||
        root.str("app") != "IndexPSPAudioEditor") {
        *err = T(ipsaudio::S_SNAP_BADFILE);
        return false;
    }
    const Value* au = root.find("audio");
    if (!au || !au->is_object()) {
        *err = T(ipsaudio::S_SNAP_BADFILE);
        return false;
    }
    // loudness + display settings travel with the snapshot (flattened into "audio")
    ipsaudio::LoudnessCond c;
    v16_loud_from_json(*au, &c);
    g_loud = c;
    loud_save_prefs();
    g_showMeter = au->flag("meter", g_showMeter);
    if (g_meter) ShowWindow(g_meter, g_showMeter ? SW_SHOW : SW_HIDE);
    g_loudLastItem = widen(au->str("loud_last_item"));
    g_loudLastText = widen(au->str("loud_last_text"));
    if (g_loudLastText.empty()) g_loudLastText = T(ipsaudio::S_LOUD_LAST_NONE);

    // Remembered folders saved with the snapshot.
    if (const Value* ot = root.find("other"); ot && ot->is_object()) {
        if (const Value* dv = ot->find("dirs"); dv && dv->is_object()) {
            for (const char* key : {"dir_open", "dir_other", "dir_import", "dir_save"}) {
                const std::string v = dv->str(key);
                if (!v.empty()) ipsaudio::pref_set(g_exePath.c_str(), key, v);
            }
        }
    }

    const std::string path = au->str("path");
    const int want_kind = au->integer("kind", 0);
    if (want_kind == KIND_OTHER) {
        std::string odir = au->str("other_dir");
        if (odir.empty()) {
            if (const Value* ot = root.find("other"); ot && ot->is_object())
                odir = ot->str("root");
        }
        if (odir.empty()) {
            wchar_t b[400];
            swprintf(b, 400, T(ipsaudio::S_SNAP_NEED_ORIG), L"");
            *err = b;
            return false;
        }
        if (!openOtherDir(g_hwnd, widen(odir))) {
            wchar_t b[600];
            swprintf(b, 600, T(ipsaudio::S_SNAP_NEED_ORIG), widen(odir).c_str());
            *err = b;
            return false;
        }
        meter_reset();
        if (staged_out) *staged_out = 0;
        logf("snapshot: restored other page dir=%s", odir.c_str());
        // v0.16.6: 修改记录 for a snapshot restore.
        edit_record(edit_where(L"快照"),
                    L"恢复快照 \"" + widen(root.str("name")) + L"\"：外部格式页面（目录 " +
                        widen(odir) + L"）",
                    old_pending_txt);
        return true;
    }
    if (want_kind != KIND_SND && want_kind != KIND_BGM) {
        // Nothing was open when the snapshot was taken: only the settings are restored.
        edit_record(edit_where(L"快照"),
                    L"恢复快照 \"" + widen(root.str("name")) + L"\"：仅设置（无音频文件）",
                    old_pending_txt);
        return true;
    }
    if (path.empty()) {
        wchar_t b[400];
        swprintf(b, 400, T(ipsaudio::S_SNAP_NEED_ORIG), L"");
        *err = b;
        return false;
    }
    std::string lerr;
    if (!v16_load_audio_path(path, &lerr)) {
        wchar_t b[600];
        swprintf(b, 600, T(ipsaudio::S_SNAP_NEED_ORIG), widen(path).c_str());
        *err = b;
        return false;
    }

    // tab + transports settings
    const int kind = (int)g_kind;
    g_loopPlay = au->flag("loop_play", true);
    SendMessageW(g_loopChk, BM_SETCHECK, g_loopPlay ? BST_CHECKED : BST_UNCHECKED, 0);
    g_rateCustom = au->flag("rate_custom", false);
    if (g_rateModeCombo) SendMessageW(g_rateModeCombo, CB_SETCURSEL, g_rateCustom ? 1 : 0, 0);
    if (const Value* ot = root.find("other"); ot && ot->is_object()) {
        const std::string br = ot->str("branch");
        (void)br;
    }

    int staged = 0;
    // v0.17.1: per-row gain state + pre-gain source saved with each staged entry.
    struct GainRestore {
        bool have = false, on = false, man = false;
        double man_db = 0.0;
        std::wstring item;
        std::string src;
    };
    std::map<std::pair<int, int>, GainRestore> snd_gains;
    std::map<int, GainRestore> bgm_gains;
    // ---- PSPSND staged edits ----
    if (kind == KIND_SND) {
        g_ps.clear_pending();
        g_ps.over_rate.clear();
        g_ps.rate_only.clear();
        if (const Value* sn = root.find("snd"); sn && sn->is_object()) {
            if (const Value* ov = sn->find("over"); ov && ov->is_array()) {
                // appended samples first (ascending index) so find() sees them
                std::vector<Value> list;
                for (const Value& e : ov->items()) list.push_back(e);
                std::sort(list.begin(), list.end(), [](const Value& a, const Value& b) {
                    const int sa = a.integer("seg", 0), sb = b.integer("seg", 0);
                    if (sa != sb) return sa < sb;
                    return a.integer("index", 0) < b.integer("index", 0);
                });
                for (const Value& e : list) {
                    const int seg = e.integer("seg", -1), idx = e.integer("index", -1);
                    std::vector<uint8_t> data;
                    if (seg < 0 || idx < 0 || !ipsaudio::json::b64_decode(e.str("data"), &data))
                        continue;
                    if (e.flag("appended", false)) {
                        std::string merr;
                        g_ps.restore_sample_meta(seg, idx, (uint32_t)e.integer("meta_rate", 0),
                                                 (uint32_t)e.integer("meta_size", (int)data.size()),
                                                 e.flag("has_loop", false),
                                                 (uint32_t)e.integer("loop_sf", 0),
                                                 (uint32_t)e.integer("loop_ef", 0), &merr);
                    }
                    const std::pair<int, int> key(seg, idx);
                    g_ps.over[key] = std::move(data);
                    if (const Value* rv = e.find("rate"); rv && rv->is_number() && rv->as_number() > 0.0)
                        g_ps.over_rate[key] = (uint32_t)rv->as_int(0);
                    if (e.flag("rate_only", false)) g_ps.rate_only.insert(key);
                    if (const Value* gv = e.find("gain"); gv && gv->is_object()) {
                        GainRestore gr;
                        gr.have = true;
                        gr.on = gv->flag("on", false);
                        gr.man = gv->flag("man", false);
                        gr.man_db = gv->num("man_db", 0.0);
                        gr.item = widen(gv->str("item"));
                        std::vector<uint8_t> sb;
                        if (ipsaudio::json::b64_decode(gv->str("src"), &sb))
                            gr.src.assign(sb.begin(), sb.end());
                        snd_gains[key] = gr;
                    }
                    if (!e.flag("appended", false)) {
                        // An over entry restored on a *base* sample must not pretend to be an
                        // appended sample: drop any record the side-map still holds for it.
                    }
                    ++staged;
                }
            }
        }
        g_applied.clear();
        for (const auto& kv : g_ps.over) g_applied.insert(kv.first);
        g_applied_snd = g_applied;
    }
    // ---- PSPBGM staged edits (ascending index; index == tracks_.size() appends) ----
    const int bgm_base = (int)g_bg.count();
    if (kind == KIND_BGM) {
        g_bg.clear_pending();
        if (const Value* bg = root.find("bgm"); bg && bg->is_object()) {
            if (const Value* ov = bg->find("over"); ov && ov->is_array()) {
                std::vector<Value> list;
                for (const Value& e : ov->items()) list.push_back(e);
                std::sort(list.begin(), list.end(), [](const Value& a, const Value& b) {
                    return a.integer("index", 0) < b.integer("index", 0);
                });
                for (const Value& e : list) {
                    const int idx = e.integer("index", -1);
                    std::vector<uint8_t> image;
                    if (idx < 0 || !ipsaudio::json::b64_decode(e.str("data"), &image)) continue;
                    std::string merr;
                    if (g_bg.restore_staged(idx, image, &merr)) ++staged;
                    if (const Value* gv = e.find("gain"); gv && gv->is_object()) {
                        GainRestore gr;
                        gr.have = true;
                        gr.on = gv->flag("on", false);
                        gr.man = gv->flag("man", false);
                        gr.man_db = gv->num("man_db", 0.0);
                        gr.item = widen(gv->str("item"));
                        std::vector<uint8_t> sb;
                        if (ipsaudio::json::b64_decode(gv->str("src"), &sb))
                            gr.src.assign(sb.begin(), sb.end());
                        bgm_gains[idx] = gr;
                    }
                }
            }
        }
        g_applied.clear();
        for (const auto& kv : g_bg.staged_images()) g_applied.insert(std::make_pair(kv.first, -1));
        g_applied_bgm = g_applied;
    }
    // ---- notes and marks ----
    g_notes = ipsaudio::Notes();
    g_marks = ipsaudio::Marks();
    if (const Value* ns = root.find("notes"); ns && ns->is_array()) {
        for (const Value& e : ns->items())
            g_notes.set(e.str("kind").c_str(), e.integer("index", 0), e.integer("sub", -1),
                        widen(e.str("label")));
    }
    if (const Value* ms = root.find("marks"); ms && ms->is_array()) {
        for (const Value& e : ms->items())
            g_marks.set(e.str("kind").c_str(), e.integer("index", 0), e.integer("sub", -1),
                        e.integer("value", 0));
    }
    const std::string data_path = (g_kind == KIND_BGM) ? g_bg.path() : g_ps.path;
    g_notes.save(data_path);
    g_marks.save(data_path);

    // tab + row restoration
    if (const Value* tb = root.find("tabs"); tb && tb->is_object()) {
        const size_t ti = (g_tab >= 0 && g_tab < 3) ? (size_t)g_tab : 0;
        if (const Value* tv = tb->find("top"); tv && tv->is_array() && tv->items().size() > ti)
            g_top_tab[g_tab] = tv->items()[ti].as_int(0);
        if (const Value* sv = tb->find("sel"); sv && sv->is_array() && sv->items().size() > ti)
            g_sel_tab[g_tab] = sv->items()[ti].as_int(-1);
    }
    doStop();
    applyKindLabels(g_hwnd);
    layout(g_hwnd);
    fillList(g_top_tab[g_tab], g_sel_tab[g_tab]);
    meter_reset();
    // v0.17.1: rebuild the re-gain source of every restored staged row so its gain can still
    // be adjusted by hand after a snapshot restore.  The restored audio is the reference
    // level; the shared automatic condition restored from the snapshot counts as applied.
    if (staged > 0 && kind == KIND_SND) {
        std::vector<std::pair<int, int>> keys;
        for (const auto& kv : g_ps.over) keys.push_back(kv.first);
        std::sort(keys.begin(), keys.end());
        for (const auto& k : keys) {
            const auto it = g_ps.over.find(k);
            const Sample* sp = g_ps.find(k.first, k.second);
            if (it == g_ps.over.end() || it->second.empty() || !sp) continue;
            const bool appended = (int)sp->index > snd_base_last(sp->seg);
            gain_track_restored(KIND_SND, k.first, k.second, appended, edit_row_label(k),
                                it->second.data(), it->second.size(), snd_eff_rate(*sp));
        }
    } else if (staged > 0 && kind == KIND_BGM) {
        std::vector<std::pair<int, std::vector<uint8_t>>> imgs = g_bg.staged_images();
        std::sort(imgs.begin(), imgs.end(),
                  [](const std::pair<int, std::vector<uint8_t>>& x,
                     const std::pair<int, std::vector<uint8_t>>& y) { return x.first < y.first; });
        for (const auto& im : imgs) {
            const bool appended = im.first >= bgm_base;
            gain_track_restored(KIND_BGM, im.first, -1, appended,
                                edit_row_label(std::make_pair(im.first, -1)), im.second.data(),
                                im.second.size(), 0);
        }
    }
    // v0.17.1: put back the per-row gain state and the original pre-gain source saved in the
    // snapshot, so a restored row keeps its manual gain and absolute re-gain semantics.  The
    // decoded restored audio above is only the fallback for snapshots saved before v0.17.1.
    for (auto& it : g_gain_items) {
        const GainRestore* gr = nullptr;
        if (it.kind == KIND_SND) {
            const auto gi = snd_gains.find({it.a, it.b});
            if (gi != snd_gains.end() && gi->second.have) gr = &gi->second;
        } else if (it.kind == KIND_BGM) {
            const auto gi = bgm_gains.find(it.a);
            if (gi != bgm_gains.end() && gi->second.have) gr = &gi->second;
        }
        if (!gr) continue;
        if (!gr->src.empty() && !v16_write_file(it.src, gr->src)) {
            logf("gain: cannot write restored source %ls", it.src.c_str());
            continue;
        }
        if (!gr->item.empty()) it.item = gr->item;
        it.man_on = gr->man;
        it.man_db = gr->man_db;
        it.gain_on = gr->on;
        const ipsaudio::LoudnessCond eff = gain_effective(it);
        it.cond = gr->on ? eff : ipsaudio::LoudnessCond();
    }
    if (staged_out) *staged_out = staged;
    logf("snapshot: restored %s kind=%d staged=%d notes=%zu marks=%zu", path.c_str(), kind, staged,
         g_notes.size(), g_marks.size());
    // v0.16.6: 修改记录 for a snapshot restore.
    edit_record(edit_where(L"快照"),
                L"恢复快照 \"" + widen(root.str("name")) + L"\"（" +
                    (kind == KIND_SND ? L"PSPSND" : L"PSPBGM") + L"，" + widen(path) +
                    L"，暂存修改 " + std::to_wstring(staged) + L" 处）",
                old_pending_txt);
    return true;
}

// ---- snapshot dialog -------------------------------------------------------------------
struct SnapDlg {
    HWND wnd = nullptr, hwName = nullptr, hwSave = nullptr, hwList = nullptr;
    HWND hwMsg = nullptr, hwInfo = nullptr, hwHint = nullptr;
    std::vector<std::wstring> names;
    std::vector<std::wstring> paths;
    bool msgErr = false;
};

SnapDlg* g_snapDlg = nullptr;
const wchar_t* kSnapDlgClass = L"IPSAudioSnapDlgClass";

void snap_set_msg(SnapDlg* st, const std::wstring& text, bool err) {
    st->msgErr = err;
    if (st->hwMsg) {
        SetWindowTextW(st->hwMsg, text.c_str());
        InvalidateRect(st->hwMsg, nullptr, TRUE);
    }
}

std::wstring snap_selected(SnapDlg* st) {
    const int i = (int)SendMessageW(st->hwList, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)st->names.size()) return L"";
    return st->names[(size_t)i];
}

void snap_refresh(SnapDlg* st) {
    SendMessageW(st->hwList, LB_RESETCONTENT, 0, 0);
    st->paths.clear();
    v16_snap_list(&st->names);
    for (size_t i = 0; i < st->names.size(); ++i) {
        const std::wstring name = st->names[i];
        const std::wstring file = snap_dir() + L"\\" + name + L".json";
        std::string text;
        std::wstring kind = L"-", path;
        int staged = 0;
        if (v16_read_file(file, &text)) {
            ipsaudio::json::Value root;
            if (ipsaudio::json::Value::parse(text, &root, nullptr) && root.is_object()) {
                if (const ipsaudio::json::Value* au = root.find("audio"); au && au->is_object()) {
                    const int k = au->integer("kind", 0);
                    kind = k == KIND_SND ? L"PSPSND" : (k == KIND_BGM ? L"PSPBGM" : L"-");
                    path = widen(au->str("path"));
                }
                if (const ipsaudio::json::Value* sn = root.find("snd"); sn && sn->is_object()) {
                    if (const ipsaudio::json::Value* ov = sn->find("over");
                        ov && ov->is_array())
                        staged += (int)ov->items().size();
                }
                if (const ipsaudio::json::Value* bg = root.find("bgm"); bg && bg->is_object()) {
                    if (const ipsaudio::json::Value* ov = bg->find("over");
                        ov && ov->is_array())
                        staged += (int)ov->items().size();
                }
            }
        }
        st->paths.push_back(path);
        wchar_t line[700];
        swprintf(line, 700, T(ipsaudio::S_SNAP_INFO_FMT), name.c_str(),
                 v16_file_time_text(name).c_str(), kind.c_str(), (size_t)staged);
        SendMessageW(st->hwList, LB_ADDSTRING, 0, (LPARAM)line);
    }
    snap_set_msg(st, L"", false);
    if (st->names.empty()) {
        if (st->hwInfo) SetWindowTextW(st->hwInfo, T(ipsaudio::S_SNAP_EMPTY));
    } else {
        SendMessageW(st->hwList, LB_SETCURSEL, 0, 0);
        if (st->hwInfo) SetWindowTextW(st->hwInfo, st->paths.empty() ? L"" : st->paths[0].c_str());
    }
}

void snap_sync_info(SnapDlg* st) {
    const int i = (int)SendMessageW(st->hwList, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)st->paths.size()) {
        if (st->hwInfo) SetWindowTextW(st->hwInfo, T(ipsaudio::S_SNAP_EMPTY));
        return;
    }
    if (st->hwInfo) SetWindowTextW(st->hwInfo, st->paths[(size_t)i].c_str());
}

void snap_do_restore(SnapDlg* st) {
    const std::wstring name = snap_selected(st);
    if (name.empty()) return;
    wchar_t q[300];
    swprintf(q, 300, T(ipsaudio::S_SNAP_CONFIRM_RESTORE), name.c_str());
    if (!g_autoConfirm &&
        MessageBoxW(st->wnd, q, T(ipsaudio::S_SNAP_TITLE), MB_ICONWARNING | MB_YESNO) != IDYES)
        return;
    const std::wstring file = snap_dir() + L"\\" + name + L".json";
    std::string text;
    if (!v16_read_file(file, &text)) {
        wchar_t b[500];
        swprintf(b, 500, T(ipsaudio::S_SNAP_ERR), file.c_str());
        snap_set_msg(st, b, true);
        return;
    }
    int staged = 0;
    std::wstring err;
    g_snapRestoreActive = true;
    const bool restored = v16_snapshot_restore(text, &staged, &err);
    g_snapRestoreActive = false;
    if (!restored) {
        wchar_t b[700];
        swprintf(b, 700, T(ipsaudio::S_SNAP_ERR), err.c_str());
        snap_set_msg(st, b, true);
        return;
    }
    wchar_t okmsg[500];
    swprintf(okmsg, 500, T(ipsaudio::S_SNAP_RESTORED), name.c_str(), staged);
    setStatus(okmsg);
    snap_set_msg(st, okmsg, false);
    if (st->wnd) RedrawWindow(st->wnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    if (g_hwnd) RedrawWindow(g_hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void snap_do_save(SnapDlg* st) {
    wchar_t nb[128] = L"";
    GetWindowTextW(st->hwName, nb, 128);
    std::wstring name = v16_snap_safe_name(nb);
    if (name.empty()) {
        wchar_t d[80];
        swprintf(d, 80, T(ipsaudio::S_SNAP_DEFAULT), v16_now_text(true).c_str());
        name = v16_snap_safe_name(d);
    }
    if (!v16_mkdir(snap_dir())) {
        wchar_t b[500];
        swprintf(b, 500, T(ipsaudio::S_SNAP_ERR), snap_dir().c_str());
        snap_set_msg(st, b, true);
        return;
    }
    const std::wstring file = snap_dir() + L"\\" + name + L".json";
    const bool overwritten = GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (overwritten) {
        wchar_t q[300];
        swprintf(q, 300, T(ipsaudio::S_SNAP_OVERWRITE), name.c_str());
        if (!g_autoConfirm &&
            MessageBoxW(st->wnd, q, T(ipsaudio::S_SNAP_TITLE), MB_ICONWARNING | MB_YESNO) != IDYES)
            return;
    }
    flush_rate_record();
    SnapStats stats;
    const std::string json = v16_snapshot_json(&stats, name);
    if (!v16_write_file(file, json)) {
        wchar_t b[500];
        swprintf(b, 500, T(ipsaudio::S_SNAP_ERR), file.c_str());
        snap_set_msg(st, b, true);
        return;
    }
    wchar_t okmsg[500];
    swprintf(okmsg, 500, T(ipsaudio::S_SNAP_SAVED_MSG), name.c_str());
    setStatus(okmsg);
    logf("snap: saved '%s' staged=%d bytes=%zu", narrow(name).c_str(), stats.staged, json.size());
    // v0.16.6: 修改记录 for saving a snapshot (an overwrite removes the old file first).
    edit_record(edit_where(L"快照"),
                L"保存快照：\"" + name + L"\"（暂存修改 " + std::to_wstring(stats.staged) +
                    L" 处，文件 " + widen(narrow(file)) + L"，" + std::to_wstring(json.size()) +
                    L" 字节）",
                overwritten ? (L"同名旧快照 \"" + name + L"\"") : L"");
    snap_refresh(st);
    snap_set_msg(st, okmsg, false);
}

void snap_do_delete(SnapDlg* st) {
    const std::wstring name = snap_selected(st);
    if (name.empty()) return;
    wchar_t q[300];
    swprintf(q, 300, T(ipsaudio::S_SNAP_CONFIRM_DELETE), name.c_str());
    if (!g_autoConfirm &&
        MessageBoxW(st->wnd, q, T(ipsaudio::S_SNAP_TITLE), MB_ICONWARNING | MB_YESNO) != IDYES)
        return;
    const std::wstring file = snap_dir() + L"\\" + name + L".json";
    if (!DeleteFileW(file.c_str())) {
        wchar_t b[500];
        swprintf(b, 500, T(ipsaudio::S_SNAP_ERR), file.c_str());
        snap_set_msg(st, b, true);
        return;
    }
    wchar_t okmsg[400];
    swprintf(okmsg, 400, T(ipsaudio::S_SNAP_DELETED), name.c_str());
    // v0.16.6: 修改记录 for deleting a snapshot.
    edit_record(edit_where(L"快照"), L"",
                L"删除快照：\"" + name + L"\"（文件 " + widen(narrow(file)) + L"）");
    snap_refresh(st);
    snap_set_msg(st, okmsg, false);
}

LRESULT CALLBACK snap_dlg_proc(HWND d, UINT msg, WPARAM wp, LPARAM lp) {
    SnapDlg* st = g_snapDlg;
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(d, &ps);
            RECT rc;
            GetClientRect(d, &rc);
            fill_color(dc, rc, kBg);
            EndPaint(d, &ps);
            return 0;
        }
        case WM_CTLCOLORSTATIC: {
            HDC dc = (HDC)wp;
            HWND h = (HWND)lp;
            SetBkMode(dc, TRANSPARENT);
            COLORREF col = kText;
            if (st && h == st->hwMsg) col = st->msgErr ? kRed : kMuted;
            else if (st && h == st->hwHint) col = kMuted;
            else if (st && h == st->hwInfo) col = kMuted;
            SetTextColor(dc, col);
            return (LRESULT)v16_dialog_bg_brush();
        }
        case WM_CTLCOLOREDIT: {
            HDC dc = (HDC)wp;
            SetBkColor(dc, kCard);
            SetTextColor(dc, kText);
            return (LRESULT)v16_dialog_card_brush();
        }
        case WM_CTLCOLORLISTBOX: {
            HDC dc = (HDC)wp;
            SetBkColor(dc, kCard);
            SetTextColor(dc, kText);
            return (LRESULT)v16_dialog_card_brush();
        }
        case WM_CTLCOLORBTN: {
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)v16_dialog_bg_brush();
        }
        case WM_DRAWITEM: {
            const DRAWITEMSTRUCT* di = (const DRAWITEMSTRUCT*)lp;
            if (di && di->CtlType == ODT_BUTTON) {
                paint_button(di);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            if (!st) break;
            const int id = LOWORD(wp);
            const int code = HIWORD(wp);
            if (id == kAbIdCancel) {
                v16_close_dialog(d);
                return 0;
            }
            if (id == kAbIdOk) {
                snap_do_restore(st);
                return 0;
            }
            if (id == kSnapIdSave) {
                snap_do_save(st);
                return 0;
            }
            if (id == kSnapIdDelete) {
                snap_do_delete(st);
                return 0;
            }
            if (id == kSnapIdOpenDir) {
                v16_mkdir(snap_dir());
                ShellExecuteW(nullptr, L"open", snap_dir().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                return 0;
            }
            if (id == kSnapIdList) {
                if (code == LBN_SELCHANGE) snap_sync_info(st);
                else if (code == LBN_DBLCLK) snap_do_restore(st);
                return 0;
            }
            break;
        }
        case WM_TIMER:
            if (st && wp == 1 && !g_snapAutoShot.empty()) {
                KillTimer(d, 1);
                saveShot(d, g_snapAutoShot.c_str());
                g_snapAutoShot.clear();
                v16_close_dialog(d);
                return 0;
            }
            break;
        case WM_CLOSE:
            v16_close_dialog(d);
            return 0;
    }
    return DefWindowProcW(d, msg, wp, lp);
}

void snap_register_class() {
    static bool done = false;
    if (done) return;
    done = true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = snap_dlg_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kSnapDlgClass;
    RegisterClassExW(&wc);
}

void openSnapshotDialog(HWND parent) {
    snap_register_class();
    SnapDlg st;
    const int W = 760, CH = 548;
    HWND d = v16_make_dialog(parent, kSnapDlgClass, T(ipsaudio::S_SNAP_TITLE), W, CH);
    if (!d) return;
    g_snapDlg = &st;
    st.wnd = d;
    const HINSTANCE hi = GetModuleHandleW(nullptr);
    auto mk = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w,
                  int h) -> HWND {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h, d,
                               (HMENU)(INT_PTR)id, hi, nullptr);
    };
    const DWORD btnStyle = WS_TABSTOP | BS_OWNERDRAW;
    const DWORD editStyle = WS_TABSTOP | ES_AUTOHSCROLL | ES_LEFT | WS_BORDER;

    mk(L"STATIC", T(ipsaudio::S_SNAP_NAME), SS_LEFT, 0, 18, 18, 86, 24);
    st.hwName = mk(L"EDIT", L"", editStyle, kSnapIdName, 104, 14, 440, 30);
    st.hwSave = mk(L"BUTTON", T(ipsaudio::S_SNAP_SAVE), btnStyle, kSnapIdSave, W - 150, 14, 132, 32);
    st.hwList = mk(L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | WS_BORDER | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
                   kSnapIdList, 18, 60, W - 36, 292);
    st.hwInfo = mk(L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS, kSnapIdInfo, 18, 360, W - 36, 24);
    st.hwHint = mk(L"STATIC", T(ipsaudio::S_SNAP_HINT), SS_LEFT, kSnapIdHint, 18, 392, W - 36, 64);
    st.hwMsg = mk(L"STATIC", L"", SS_LEFT, kSnapIdMsg, 18, 466, W - 36, 26);
    mk(L"BUTTON", T(ipsaudio::S_SNAP_RESTORE), btnStyle, kAbIdOk, 18, 498, 140, 36);
    mk(L"BUTTON", T(ipsaudio::S_SNAP_DELETE), btnStyle, kSnapIdDelete, 168, 498, 132, 36);
    mk(L"BUTTON", T(ipsaudio::S_SNAP_OPEN_DIR), btnStyle, kSnapIdOpenDir, 310, 498, 140, 36);
    mk(L"BUTTON", T(ipsaudio::S_AB_CANCEL), btnStyle, kAbIdCancel, W - 132, 498, 114, 36);
    ipsaudio::ui_font_apply(d);
    wchar_t nm[96];
    swprintf(nm, 96, T(ipsaudio::S_SNAP_DEFAULT), v16_now_text(true).c_str());
    SetWindowTextW(st.hwName, nm);
    snap_refresh(&st);
    snap_set_msg(&st, L"", false);
    if (parent) EnableWindow(parent, FALSE);
    if (!g_snapAutoShot.empty()) SetTimer(d, 1, 450, nullptr);
    MSG msg;
    while (IsWindow(d)) {
        if (!GetMessageW(&msg, nullptr, 0, 0)) break;
        if (!IsDialogMessageW(d, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (IsWindow(d)) v16_close_dialog(d);
    g_snapDlg = nullptr;
    if (parent) {
        EnableWindow(parent, TRUE);
        RedrawWindow(parent, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        SetActiveWindow(parent);
        SetForegroundWindow(parent);
    }
}

// ---- headless probes -------------------------------------------------------------------
bool v16_write_test_wav(const std::wstring& path, double amp, double seconds, uint32_t rate) {
    std::vector<int16_t> pcm((size_t)(rate * seconds));
    for (size_t i = 0; i < pcm.size(); ++i) {
        const double t = (double)i / (double)rate;
        const double v = amp * std::sin(2.0 * 3.14159265358979323846 * 440.0 * t);
        pcm[i] = (int16_t)(v < 0 ? v - 0.5 : v + 0.5);
    }
    const std::vector<uint8_t> wav = ipsaudio::Pspsnd::wav_bytes(pcm, rate);
    return v16_write_file(path, std::string((const char*)wav.data(), wav.size()));
}

// ---------------------------------------------------------------------------------------
// v0.16.7: re-gain imported audio
// Changing the loudness condition after an import must actually change the volume of the
// imported audio again (and again, and back to the original level when the gain is
// turned off).  Each imported item keeps a private copy of its source WAV; the staged
// audio is re-rendered from that copy whenever the condition changes.
// ---------------------------------------------------------------------------------------
bool loud_same(const ipsaudio::LoudnessCond& x, const ipsaudio::LoudnessCond& y) {
    return x.enabled == y.enabled && x.use_peak == y.use_peak && x.target_db == y.target_db &&
           x.tolerance_db == y.tolerance_db && x.max_boost_db == y.max_boost_db &&
           x.max_cut_db == y.max_cut_db && x.manual == y.manual && x.manual_db == y.manual_db &&
           x.ceiling == y.ceiling && x.ceiling_db == y.ceiling_db;
}

void gain_src_dir(std::wstring* dir) {
    *dir = widen(exeDir()) + L"\\gain_src";
    v16_mkdir(*dir);
}

void gain_clear() {
    for (const auto& it : g_gain_items)
        if (!it.src.empty()) DeleteFileW(it.src.c_str());
    g_gain_items.clear();
}

void gain_forget(int a, int b) {
    for (size_t i = 0; i < g_gain_items.size();) {
        if (g_gain_items[i].a == a && g_gain_items[i].b == b) {
            if (!g_gain_items[i].src.empty()) DeleteFileW(g_gain_items[i].src.c_str());
            g_gain_items.erase(g_gain_items.begin() + (std::ptrdiff_t)i);
        } else {
            ++i;
        }
    }
}

// Forgets every tracked import of one page (used when that page's pending edits are
// discarded: the imported audio is gone, so a later gain change must not re-stage it).
void gain_forget_kind(Kind kind) {
    for (size_t i = 0; i < g_gain_items.size();) {
        if (g_gain_items[i].kind == kind) {
            if (!g_gain_items[i].src.empty()) DeleteFileW(g_gain_items[i].src.c_str());
            g_gain_items.erase(g_gain_items.begin() + (std::ptrdiff_t)i);
        } else {
            ++i;
        }
    }
}

// "何地" for one tracked import.  Tracking is shared by both pages, so the page / file
// shown in a 修改记录 line has to come from the item itself, not from the current tab.
std::wstring gain_where_row(Kind kind, const std::pair<int, int>& key) {
    const Kind keep = g_kind;
    g_kind = kind;
    const std::wstring t = edit_row_label(key);
    g_kind = keep;
    std::wstring w = (kind == KIND_BGM) ? L"PSPBGM" : L"PSPSND";
    const std::string cp = (kind == KIND_BGM) ? g_bg.path() : g_ps.path;
    if (!cp.empty()) w += L" · 文件 \"" + edit_file_of(widen(cp)) + L"\"";
    w += L" · " + t;
    return w;
}

// Scope flag of one import channel (PSPSND/PSPBGM x replace/append).
bool gain_scope_on(Kind kind, bool appended) {
    if (kind == KIND_BGM) return appended ? g_loud.bgm_append : g_loud.bgm_replace;
    return appended ? g_loud.snd_append : g_loud.snd_replace;
}

// Keeps the source WAV of one imported row so its gain can be re-applied later.  When
// the row is imported again the old source is dropped first.
void gain_track(Kind kind, int a, int b, bool appended, const std::wstring& src,
                const std::wstring& item, const ipsaudio::LoudnessCond* lp) {
    if (src.empty()) return;
    gain_forget(a, b);
    std::wstring dir;
    gain_src_dir(&dir);
    wchar_t name[64];
    swprintf(name, 64, L"g%03d.wav", g_gain_seq++);
    const std::wstring dst = dir + L"\\" + name;
    if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
        logf("gain: cannot keep source %ls (err %lu)", src.c_str(), GetLastError());
        return;
    }
    GainItem it;
    it.kind = kind;
    it.a = a;
    it.b = b;
    it.appended = appended;
    it.gain_on = (lp != nullptr);
    it.cond = lp ? *lp : ipsaudio::LoudnessCond();
    it.src = dst;
    it.item = item;
    g_gain_items.push_back(it);
    logf("gain: tracked %ls (kind=%d, %d/%d, appended=%d, gain_on=%d)", item.c_str(), (int)kind,
         a, b, (int)appended, (int)it.gain_on);
}

const wchar_t* kGainOffText = L"增益处理：按原文件（响度条件关闭）";

// Re-renders every tracked import whose effective gain (or channel scope) changed.  Runs
// under the loading overlay; each re-rendered row also gets a 修改记录 line.
// v0.17.0: index into g_gain_items of the row selected in the list, or -1 when the current
// selection is not an imported row (so the loudness dialog knows where the manual gain goes).
int gain_selected() {
    if (g_kind != KIND_SND && g_kind != KIND_BGM) return -1;
    const int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) return -1;
    const std::pair<int, int> key = g_rows[r];
    for (std::size_t i = 0; i < g_gain_items.size(); ++i) {
        const GainItem& it = g_gain_items[i];
        if (it.kind == g_kind && it.a == key.first && it.b == key.second) return (int)i;
    }
    return -1;
}

// v0.17.0: the loudness condition that applies to one tracked import.  Automatic matching
// comes from the shared condition when the row's channel is in scope; the row's own manual
// gain overrides it and works even with automatic matching switched off.
ipsaudio::LoudnessCond gain_effective(const GainItem& it) {
    ipsaudio::LoudnessCond c = g_loud;
    c.manual = false;
    c.manual_db = 0.0;
    if (it.man_on) {
        c.manual = true;
        c.manual_db = it.man_db;
        c.enabled = true;
    } else {
        c.enabled = g_loud.enabled && gain_scope_on(it.kind, it.appended);
    }
    return c;
}

// v0.17.1: rebuilds a tracked import from audio restored out of a snapshot, so the restored
// row keeps a re-gain source and its manual gain stays adjustable.  PSPSND audio is decoded
// from the staged VAG frames; PSPBGM restored images are decoded with the ATRAC3+ decoder.
// The restored audio is the reference level: the shared automatic condition is considered
// already applied (so pressing OK without a change does not re-render), while a manual gain
// or a later automatic-condition change re-renders from this source.
void gain_track_restored(Kind kind, int a, int b, bool appended, const std::wstring& item,
                         const uint8_t* audio, size_t len, uint32_t snd_rate) {
    if (!audio || !len) return;
    gain_forget(a, b);
    std::wstring dir;
    gain_src_dir(&dir);
    wchar_t name[64];
    swprintf(name, 64, L"g%03d.wav", g_gain_seq++);
    const std::wstring dst = dir + L"\\" + name;
    if (kind == KIND_SND) {
        const std::vector<int16_t> pcm = ipsaudio::Pspsnd::decode_all(audio, len);
        const std::vector<uint8_t> wb =
            pcm.empty() || snd_rate == 0 ? std::vector<uint8_t>()
                                         : ipsaudio::Pspsnd::wav_bytes(pcm, snd_rate);
        if (wb.empty() || !v16_write_file(dst, std::string((const char*)wb.data(), wb.size()))) {
            logf("gain: cannot rebuild restored PSPSND source %ls", dst.c_str());
            return;
        }
    } else {
        const ipsaudio::Psbgm::Decoder dec = ensureDecoder(g_hwnd, false);
        if (!dec.ok()) {
            logf("gain: no decoder for restored PSPBGM track %d", a);
            return;
        }
        std::string derr;
        if (!g_bg.decode_wav(a, dec, narrow(dst), &derr)) {
            logf("gain: cannot decode restored PSPBGM track %d: %s", a, derr.c_str());
            return;
        }
    }
    GainItem it;
    it.kind = kind;
    it.a = a;
    it.b = b;
    it.appended = appended;
    it.item = item;
    it.src = dst;
    const ipsaudio::LoudnessCond eff = gain_effective(it);
    it.gain_on = eff.enabled;
    it.cond = eff.enabled ? eff : ipsaudio::LoudnessCond();
    g_gain_items.push_back(it);
    logf("gain: restored tracked %ls (kind=%d, %d/%d, appended=%d, gain_on=%d)", item.c_str(),
         (int)kind, a, b, (int)appended, (int)it.gain_on);
}

// Re-renders every tracked import whose effective gain changed (the shared automatic
// condition, the channel scope, or the row's own manual gain).  Runs under the loading
// overlay; each re-rendered row also gets a 修改记录 line.
void gain_apply_all(HWND hwnd) {
    if (g_gain_items.empty()) return;
    std::vector<std::size_t> targets;
    for (std::size_t i = 0; i < g_gain_items.size(); ++i) {
        const GainItem& it = g_gain_items[i];
        const ipsaudio::LoudnessCond eff = gain_effective(it);
        const bool want = eff.enabled;
        if (!want && !it.gain_on) continue;
        if (want && it.gain_on && loud_same(it.cond, eff)) continue;
        targets.push_back(i);
    }
    if (targets.empty()) return;
    std::wstring first_err;
    ipsaudio::LoudnessCond last_eff;
    int done = 0;
    for (const std::size_t ti : targets) {
        GainItem& t = g_gain_items[ti];
        const ipsaudio::LoudnessCond eff = gain_effective(t);
        const ipsaudio::LoudnessCond* lp = eff.enabled ? &eff : nullptr;
        std::string err;
        ipsaudio::LoudnessResult lres;
        bool ok = false;
        if (t.kind == KIND_BGM) {
            const Psbgm::Decoder enc = ensureEncoder(hwnd, true);
            if (!enc.ok()) {
                if (first_err.empty()) first_err = L"at3tool not found";
                continue;
            }
            const ipsaudio::BgmTrack* bt = g_bg.track(t.a);
            const bool looped = bt && bt->has_smpl;
            const std::int64_t ls = looped ? (std::int64_t)bt->music_loop_start() : -1;
            const std::int64_t le = looped ? (std::int64_t)bt->music_loop_end() : -1;
            // Both a replaced and an appended track are staged RIFF images: replacing the
            // staged image from the kept source re-renders the entry in place.
            runWithLoading(hwnd, t.item, true, [&](ipsaudio::ProgressFn prog, void* ctx) {
                ok = g_bg.replace_from_wav(t.a, narrow(t.src), enc.path, ls, le, &err, 0, prog, ctx,
                                           lp, &lres);
            });
        } else {
            const ipsaudio::Sample* sp = g_ps.find(t.a, t.b);
            const std::uint32_t want_rate = sp ? snd_eff_rate(*sp) : 0u;
            if (t.appended) {
                const EffLoop el = sp ? snd_eff_loop(*sp) : EffLoop{false, 0, 0};
                const std::int64_t ls = el.has ? (std::int64_t)el.sf * 28 : -1;
                const std::int64_t le = el.has ? (std::int64_t)el.ef * 28 + 27 : -1;
                runWithLoading(hwnd, t.item, false, [&](ipsaudio::ProgressFn prog, void* ctx) {
                    ok = g_ps.restage_appended(t.a, t.b, narrow(t.src), ls, le, &err, prog, ctx, lp,
                                               &lres);
                });
            } else {
                ipsaudio::StageInfo si{};
                runWithLoading(hwnd, t.item, false, [&](ipsaudio::ProgressFn prog, void* ctx) {
                    ok = g_ps.stage_wav(t.a, t.b, narrow(t.src), &si, &err, false, want_rate, prog,
                                        ctx, lp, &lres);
                });
            }
        }
        if (!ok) {
            if (first_err.empty()) first_err = widen(err.empty() ? std::string("failed") : err);
            continue;
        }
        // 修改记录: what the audio had before this render, and what it carries now.
        {
            const std::wstring old_txt =
                t.gain_on ? edit_loud_choice(t.cond, t.cond.manual) : std::wstring(kGainOffText);
            const std::wstring new_txt =
                eff.enabled ? edit_loud_choice(eff, eff.manual) : std::wstring(kGainOffText);
            edit_record(gain_where_row(t.kind, {t.a, t.b}),
                        L"重新应用增益：" + t.item + L"；" + new_txt, L"上一版：" + old_txt);
        }
        t.gain_on = eff.enabled;
        t.cond = eff.enabled ? eff : ipsaudio::LoudnessCond();
        last_eff = eff;
        ++done;
    }
    if (done > 0) {
        fillList(ListView_GetTopIndex(g_list), selRow());
        wchar_t st[400];
        swprintf(st, 400, T(ipsaudio::S_GAIN_REAPPLIED), done);
        const std::wstring tail =
            last_eff.enabled ? edit_loud_choice(last_eff, last_eff.manual)
                             : std::wstring(kGainOffText);
        setStatus((std::wstring(st) + L"（" + tail + L"）").c_str());
    }
    if (!first_err.empty()) {
        wchar_t e[700];
        swprintf(e, 700, T(ipsaudio::S_GAIN_FAILED), first_err.c_str());
        MessageBoxW(hwnd, e, T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
    }
}

void runLoudProbe(HWND hwnd) {
    const std::wstring probe = widen(exeDir()) + L"\\loudtest.txt";
    _wfreopen(probe.c_str(), L"w", stdout);
    if (g_kind != KIND_SND || g_rows.empty()) {
        std::printf("loudtest: needs a PSPSND container with rows\n");
        return;
    }
    const int seg = g_rows[0].first, idx = g_rows[0].second;
    std::printf("file=%s row0=[%d,%d]\n", current_path().c_str(), seg, idx);
    const std::wstring wav = widen(exeDir()) + L"\\_loudtest.wav";
    const uint32_t rate = 22050;
    if (!v16_write_test_wav(wav, 2600.0, 0.8, rate)) {
        std::printf("loudtest: cannot write test wav\n");
        return;
    }
    const std::string wavn = narrow(wav);
    ipsaudio::LoudnessCond cond = g_loud;
    cond.enabled = true;
    cond.snd_replace = true;
    std::printf("cond enabled=%d metric=%s target=%.2f tol=%.2f boost=%.2f cut=%.2f ceiling=%d@%.2f\n",
                (int)cond.enabled, cond.use_peak ? "peak" : "rms", cond.target_db, cond.tolerance_db,
                cond.max_boost_db, cond.max_cut_db, (int)cond.ceiling, cond.ceiling_db);
    ipsaudio::StageInfo si{};
    ipsaudio::LoudnessResult lr{};
    std::string err;
    const bool ok = g_ps.stage_wav(seg, idx, wavn, &si, &err, false, 0, nullptr, nullptr, &cond, &lr);
    std::printf("stage ok=%d err='%s' src_rate=%u src_frames=%zu dst_rate=%u dst_frames=%zu\n",
                ok ? 1 : 0, err.c_str(), (unsigned)si.src_rate, (size_t)si.src_frames,
                (unsigned)si.dst_rate, (size_t)si.dst_frames);
    std::printf("loud valid=%d adjusted=%d in_range=%d ceiling_hit=%d gain=%+.3f rms=%.2f->%.2f "
                "peak=%.2f->%.2f\n",
                (int)lr.valid, (int)lr.adjusted, (int)lr.in_range, (int)lr.ceiling_hit, lr.gain_db,
                lr.rms_before_db, lr.rms_after_db, lr.peak_before_db, lr.peak_after_db);
    const std::wstring rtext = v16_loud_result_text(lr, cond, ok);
    const std::wstring suffix = v16_loud_status_suffix(lr, &cond);
    std::printf("text=%s\n", ipsaudio::wide_to_utf8(rtext).c_str());
    std::printf("suffix=%s\n", ipsaudio::wide_to_utf8(suffix).c_str());
    bool pass = ok && lr.valid && lr.adjusted;
    if (pass) {
        const double after = cond.use_peak ? lr.peak_after_db : lr.rms_after_db;
        if (std::fabs(after - cond.target_db) > cond.tolerance_db + 0.05) pass = false;
        if (lr.peak_after_db > (cond.ceiling ? cond.ceiling_db : 0.0) + 0.05) pass = false;
    }
    std::string err2;
    ipsaudio::StageInfo si2{};
    ipsaudio::LoudnessResult lr2{};
    ipsaudio::LoudnessCond off = cond;
    off.enabled = false;
    const bool ok2 =
        g_ps.stage_wav(seg, idx, wavn, &si2, &err2, false, 0, nullptr, nullptr, &off, &lr2);
    std::printf("disabled stage ok=%d valid=%d adjusted=%d gain=%+.3f\n", ok2 ? 1 : 0,
                (int)lr2.valid, (int)lr2.adjusted, lr2.gain_db);
    if (ok2 && lr2.adjusted) pass = false;
    std::string err3;
    ipsaudio::StageInfo si3{};
    ipsaudio::LoudnessResult lr3{};
    const bool ok3 =
        g_ps.stage_wav(seg, idx, wavn, &si3, &err3, false, 0, nullptr, nullptr, nullptr, &lr3);
    std::printf("null stage ok=%d valid=%d\n", ok3 ? 1 : 0, (int)lr3.valid);
    if (lr3.valid) pass = false;
    g_ps.clear_pending();
    g_applied.clear();
    DeleteFileW(wav.c_str());
    std::printf("RESULT pass=%d\n", pass ? 1 : 0);
    (void)hwnd;
}

void runSnapProbe(HWND hwnd) {
    const std::wstring probe = widen(exeDir()) + L"\\snaptest.txt";
    _wfreopen(probe.c_str(), L"w", stdout);
    if (g_kind != KIND_SND || g_rows.empty()) {
        std::printf("snaptest: needs a PSPSND container with rows\n");
        return;
    }
    const int seg = g_rows[0].first, idx = g_rows[0].second;
    const std::wstring wav = widen(exeDir()) + L"\\_snaptest.wav";
    if (!v16_write_test_wav(wav, 3000.0, 0.8, 22050)) {
        std::printf("snaptest: cannot write test wav\n");
        return;
    }
    const std::string wavn = narrow(wav);
    std::string err;
    ipsaudio::StageInfo si{};
    if (!g_ps.stage_wav(seg, idx, wavn, &si, &err, false, 0)) {
        std::printf("snaptest: stage failed: %s\n", err.c_str());
        return;
    }
    const int64_t frames = (int64_t)si.dst_frames;
    const uint32_t ef = (uint32_t)(frames > 200 ? 200 : (frames > 1 ? frames - 1 : 0));
    if (!g_ps.set_sample_loop(seg, idx, 50, ef, &err))
        std::printf("snaptest: set_loop failed: %s\n", err.c_str());
    g_notes.set(kind_key(), idx, 0, L"snaptest note");
    g_marks.set(kind_key(), idx, 1, 2);
    g_loud.enabled = true;
    g_loud.target_db = -20.0;
    g_loud.tolerance_db = 1.5;
    loud_save_prefs();
    SnapStats before;
    const std::string json = v16_snapshot_json(&before, L"_autotest");
    std::printf("json bytes=%zu staged=%d snd=%d bgm=%d notes=%d marks=%d appended=%d\n",
                json.size(), before.staged, before.snd_staged, before.bgm_staged, before.notes,
                before.marks, before.appended);
    g_ps.clear_pending();
    g_applied.clear();
    g_notes = ipsaudio::Notes();
    g_marks = ipsaudio::Marks();
    g_loud = ipsaudio::LoudnessCond();
    fillList();
    std::printf("after clear: pending=%zu notes=%zu marks=%zu loud_target=%.2f\n", g_ps.pending(),
                g_notes.size(), g_marks.size(), g_loud.target_db);
    int staged = 0;
    std::wstring rerr;
    const bool rok = v16_snapshot_restore(json, &staged, &rerr);
    std::printf("restore ok=%d staged=%d err=%s\n", rok ? 1 : 0, staged,
                ipsaudio::wide_to_utf8(rerr).c_str());
    bool ok = rok && staged == 1 && g_ps.pending() == 1;
    ok = ok && g_notes.get(kind_key(), idx, 0) == L"snaptest note";
    ok = ok && g_marks.get(kind_key(), idx, 1) == 2;
    ok = ok && std::fabs(g_loud.target_db - (-20.0)) < 1e-6 &&
         std::fabs(g_loud.tolerance_db - 1.5) < 1e-6 && g_loud.enabled;
    const Sample* sp = g_ps.find(seg, idx);
    if (sp) {
        const EffLoop lp = snd_eff_loop(*sp);
        std::printf("restored row=[%d,%d] has_loop=%d loop=[%d,%d] rate=%u bytes=%u\n", seg, idx,
                    (int)lp.has, (int)lp.sf, (int)lp.ef, snd_eff_rate(*sp), (unsigned)snd_eff_bytes(*sp));
        ok = ok && lp.has && lp.sf == 50 && lp.ef == ef;
        ok = ok && snd_eff_bytes(*sp) == (size_t)si.raw_bytes;
    } else {
        ok = false;
        std::printf("restored row missing\n");
    }
    v16_mkdir(snap_dir());
    const std::wstring file = snap_dir() + L"\\_autotest.json";
    const bool wok = v16_write_file(file, json);
    std::string back;
    const bool rdok = v16_read_file(file, &back);
    std::printf("disk write=%d read=%d same=%d\n", wok ? 1 : 0, rdok ? 1 : 0,
                (back == json) ? 1 : 0);
    ok = ok && wok && rdok && back == json;
    DeleteFileW(file.c_str());
    DeleteFileW(wav.c_str());
    fillList();
    std::printf("RESULT pass=%d\n", ok ? 1 : 0);
    (void)hwnd;
}

// v0.16.6: headless check of the 修改记录 (edit record) channels.  Drives the real
// handlers (flushNote / applyRateField+flush_rate_record / doApply / doSave /
// doRevert / snapshot save+delete / open-other-file discard) and verifies the log.
void doApply(HWND hwnd);
void doSave(HWND hwnd);
void doRevert(HWND hwnd);

void runEditProbe(HWND hwnd) {
    const std::wstring probe = widen(exeDir()) + L"\\edittest.txt";
    _wfreopen(probe.c_str(), L"w", stdout);
    int pass = 0, fail = 0;
    auto check = [&](const char* name, bool ok) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
        if (ok) ++pass; else ++fail;
    };
    const std::wstring logfile = widen(log_path());
    auto log_text = [&]() -> std::wstring {
        std::string t;
        if (!v16_read_file(logfile, &t)) return std::wstring();
        return widen(t);
    };
    auto has_line = [&](const std::wstring& text, const std::wstring& needle) {
        return text.find(needle) != std::wstring::npos;
    };
    if (g_kind != KIND_SND || g_rows.size() < 2) {
        std::printf("edittest: needs a PSPSND container with >=2 rows\n");
        return;
    }
    const std::wstring orig = widen(g_ps.path);
    const std::wstring wav = widen(exeDir()) + L"\\_edittest.wav";
    if (!v16_write_test_wav(wav, 3000.0, 0.8, 22050)) {
        std::printf("edittest: cannot write test wav\n");
        return;
    }
    std::string err;
    const int seg0 = g_rows[0].first, idx0 = g_rows[0].second;

    // 1. helper line structure
    {
        std::wstring line;
        edit_record_write(edit_where_row(g_rows[0]), L"增改-示例", L"删除-示例", line);
        check("helper line structure",
              line.find(L"修改记录 | 何时=") == 0 &&
                  line.find(L" | 何地=") != std::wstring::npos &&
                  line.find(L" | 增改=增改-示例") != std::wstring::npos &&
                  line.find(L" | 删除=删除-示例") != std::wstring::npos);
        std::printf("  line: %s\n", narrow(line).c_str());
    }

    // 2. note (flushNote): add, then clear.  Start from a clean sidecar so a note
    // left behind by an earlier probe run cannot change the recorded "old" value.
    {
        g_notes.erase("pspsnd", seg0, idx0);
        g_notes.save(g_ps.path, &err);
        selectRow(0);
        updateEditors(true);
        const std::wstring before = log_text();
        SetWindowTextW(g_noteEdit, L"edittest note");
        flushNote();
        const std::wstring added = log_text().substr(before.size());
        check("note record",
              has_line(added, L"修改记录") &&
                  has_line(added, L"增改=备注：（空） → \"edittest note\""));
        const std::wstring before2 = log_text();
        SetWindowTextW(g_noteEdit, L"");
        flushNote();
        const std::wstring added2 = log_text().substr(before2.size());
        check("note delete record", has_line(added2, L"删除=备注：\"edittest note\""));
        g_notes.erase("pspsnd", seg0, idx0);
        g_notes.save(g_ps.path, &err);
    }

    // 3. live rate typing coalesces into ONE record line
    {
        selectRow(0);
        updateEditors(true);
        const std::wstring before = log_text();
        g_rateCustom = true;
        g_rateBusy = true;
        SendMessageW(g_rateModeCombo, CB_SETCURSEL, 1, 0);
        EnableWindow(g_rateEdit, TRUE);
        const wchar_t* typed[] = {L"8", L"80", L"800", L"8000", L"24000"};
        for (const wchar_t* t : typed) {
            SetWindowTextW(g_rateEdit, t);
            g_rateBusy = false;
            applyRateField(hwnd, false, true);
            g_rateBusy = true;
        }
        g_rateBusy = false;
        const Sample* sp1 = g_ps.find(seg0, idx0);
        check("live rate staged 24000", sp1 && snd_eff_rate(*sp1) == 24000u);
        flush_rate_record();
        const std::wstring added = log_text().substr(before.size());
        const size_t first = added.find(L"修改记录");
        check("rate record coalesced",
              first != std::wstring::npos &&
                  added.find(L"修改记录", first + 1) == std::wstring::npos &&
                  has_line(added, L"重采样：采样率 22050 → 24000 Hz") &&
                  has_line(added, L"删除=原采样率 22050 Hz"));
        const std::wstring after1 = log_text();
        flush_rate_record();
        check("rate flush idempotent", log_text() == after1);
    }

    // 4. doApply
    {
        const std::wstring before = log_text();
        doApply(hwnd);
        const std::wstring added = log_text().substr(before.size());
        check("apply record", has_line(added, L"应用并保存：确认 ") &&
                                  has_line(added, L"待应用修改") &&
                                  has_line(added, L"段 0 #0"));
    }

    // 5. doSave (g_autoSavePath: no file dialog, no completion message box)
    {
        const std::wstring before = log_text();
        doSave(hwnd);
        const std::wstring added = log_text().substr(before.size());
        check("save record", has_line(added, L"保存并导出：_edittest_out.bin") &&
                                 has_line(added, L"含 1 处修改") &&
                                 has_line(added, L"段 0 #0"));
        check("save cleared pending", pendingCount() == 0);
    }

    // 6. doRevert: stage a replacement through the engine, then discard it
    {
        ipsaudio::StageInfo si{};
        const bool stg = g_ps.stage_wav(seg0, idx0, narrow(wav), &si, &err, false, 0);
        check("revert staged wav", stg);
        selectRow(0);
        updateEditors(true);
        const std::wstring before = log_text();
        doRevert(hwnd);
        const std::wstring added = log_text().substr(before.size());
        check("revert record", has_line(added, L"放弃修改：回退到已保存内容") &&
                                   has_line(added, L"删除=丢弃暂存修改 1 处") &&
                                   has_line(added, L"段 0 #0"));
        check("revert cleared pending", pendingCount() == 0);
    }

    // 7. snapshot save / overwrite / delete
    {
        SnapDlg st{};
        st.wnd = hwnd;
        st.hwList = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD, 0, 0, 120, 120, hwnd, nullptr,
                                    nullptr, nullptr);
        st.hwName = CreateWindowExW(0, L"EDIT", L"_edittest_snap", WS_CHILD | ES_AUTOHSCROLL, 0, 0,
                                    160, 20, hwnd, nullptr, nullptr, nullptr);
        ipsaudio::StageInfo si{};
        const bool stg = g_ps.stage_wav(seg0, idx0, narrow(wav), &si, &err, false, 0);
        check("snapshot staged wav", stg);
        const std::wstring before = log_text();
        snap_do_save(&st);
        const std::wstring added = log_text().substr(before.size());
        check("snapshot save record", has_line(added, L"保存快照：\"_edittest_snap\"") &&
                                          has_line(added, L"暂存修改 1 处") &&
                                          has_line(added, L"删除=（无）"));
        const std::wstring before2 = log_text();
        snap_do_save(&st);
        const std::wstring added2 = log_text().substr(before2.size());
        check("snapshot overwrite record",
              has_line(added2, L"删除=同名旧快照 \"_edittest_snap\""));
        SendMessageW(st.hwList, LB_SETCURSEL, 0, 0);
        const std::wstring before3 = log_text();
        snap_do_delete(&st);
        const std::wstring added3 = log_text().substr(before3.size());
        check("snapshot delete record", has_line(added3, L"删除快照：\"_edittest_snap\""));
        DestroyWindow(st.hwList);
        DestroyWindow(st.hwName);
        g_ps.clear_pending();
        g_applied.clear();
        fillList();
    }

    // 8. opening another file drops pending edits (with a record)
    {
        selectRow(0);
        updateEditors(true);
        ipsaudio::StageInfo si{};
        const bool stg = g_ps.stage_wav(seg0, idx0, narrow(wav), &si, &err, false, 0);
        check("reload staged wav", stg);
        const std::wstring before = log_text();
        std::string lerr;
        const bool lok = v16_load_audio_path(narrow(orig), &lerr);
        const std::wstring added = log_text().substr(before.size());
        check("reload ok", lok);
        check("open-discard record", has_line(added, L"打开文件：") &&
                                         has_line(added, L"删除=丢弃未保存的暂存修改 1 处"));
    }

    // 9. record_open() helper (what doOpen() emits after loading)
    {
        const std::wstring before = log_text();
        record_open(KIND_SND, L"build\\data\\PSPSND_clone.bin", L"段 0 #0、段 1 #2");
        record_open(KIND_BGM, L"build\\data\\PSPBGM_clone.bin", L"");
        const std::wstring added = log_text().substr(before.size());
        check("open record helper snd",
              has_line(added, L"何地=PSPSND · 文件 \"PSPSND_clone.bin\" · 待应用修改") &&
                  has_line(added, L"增改=打开文件：PSPSND_clone.bin（PSPSND，") &&
                  has_line(added, L"删除=丢弃未保存的暂存修改（段 0 #0、段 1 #2）"));
        check("open record helper bgm",
              has_line(added, L"何地=PSPBGM · 文件 \"PSPBGM_clone.bin\"") &&
                  has_line(added, L"增改=打开文件：PSPBGM_clone.bin（PSPBGM，") &&
                  has_line(added, L"删除=（无）"));
    }

    DeleteFileW(wav.c_str());
    if (!g_autoSavePath.empty()) DeleteFileW(g_autoSavePath.c_str());
    DeleteFileW((snap_dir() + L"\\_edittest_snap.json").c_str());
    std::printf("RESULT pass=%d fail=%d\n", pass, fail);
    (void)hwnd;
}

void runPlayProbe(HWND hwnd) {
    const std::wstring probe = widen(exeDir()) + L"\\playtest.txt";
    _wfreopen(probe.c_str(), L"w", stdout);
    if (g_rows.empty()) {
        std::printf("playtest: empty list\n");
        return;
    }
    int row = 0;
    for (size_t i = 0; i < g_rows.size(); ++i) {
        const int seg = g_rows[i].first, idx = g_rows[i].second;
        if (g_kind == KIND_SND) {
            const Sample* sp = g_ps.find(seg, idx);
            if (sp && (sp->has_loop || g_ps.staged(seg, idx) || sp->frames() > 60 * 28)) {
                row = (int)i;
                break;
            }
        } else if (g_kind == KIND_BGM) {
            const ipsaudio::BgmTrack* t = g_bg.track(seg);
            if (t && t->has_smpl) {
                row = (int)i;
                break;
            }
        }
    }
    selectRow(row);
    updateEditors(true);
    doPlay(hwnd);
    std::printf("play row=%d kind=%d playing=%d seek_after_play=%d total=%d rate=%u\n", row,
                (int)g_kind, (int)ipsaudio::ao_playing(), (int)g_seekPos, (int)g_seekTotal, g_seekRate);
    double peak = -120.0, rms = -120.0;
    bool got = false;
    int pos_mid = 0;
    for (int i = 0; i < 16; ++i) {
        Sleep(120);
        double p = -120.0, r = -120.0;
        if (ipsaudio::ao_levels(&p, &r)) {
            got = true;
            if (p > peak) peak = p;
            if (r > rms) rms = r;
        }
        if (i == 6) {
            pos_mid = ipsaudio::ao_position();
            g_seekPos = pos_mid;
            g_seekWasPlaying = true;
            updateTimeLabel();
            for (int k = 0; k < 6; ++k) meter_update();
            InvalidateRect(g_seek, nullptr, FALSE);
            RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            Sleep(80);
            if (!g_playTestBmp.empty()) saveShot(hwnd, g_playTestBmp.c_str());
        }
    }
    const bool playing = ipsaudio::ao_playing();
    const int pos_end = ipsaudio::ao_position();
    doStop();
    std::printf("levels got=%d peak=%.2f rms=%.2f pos_mid=%d playing_at_end=%d pos_end=%d "
                "meter=[%.1f/%.1f]\n",
                got ? 1 : 0, peak, rms, pos_mid, playing ? 1 : 0, pos_end, g_meterPeakDb, g_meterRmsDb);
    // A short clip can finish before the probe ends: playback counts as working
    // when levels were captured and the position advanced.
    const bool pass = got && peak > -50.0 && pos_mid > 0;
    std::printf("RESULT pass=%d\n", pass ? 1 : 0);
}

// Headless probe for the A-B loop preview latency: plays the chosen SND sample
// or BGM track with the loop [A,B) starting at A and samples ao_position() every
// millisecond.  It reports the cadence of the B->A wraps, the effective playback
// rate (below the clip rate means the device starved) and the largest gap
// between position updates (a stalled queue shows up here).
void runAbLatProbe(HWND hwnd) {
    const std::wstring probe = widen(exeDir()) + L"\\ablat.txt";
    _wfreopen(probe.c_str(), L"w", stdout);
    std::vector<int16_t> wave;
    uint32_t rate = 0;
    uint16_t channels = 1;
    size_t n = 0;
    if (g_kind == KIND_SND) {
        const Sample* sp = g_ps.find(abLatSeg, abLatIdx);
        if (!sp) {
            std::printf("ablat: seg %d #%d not found\n", abLatSeg, abLatIdx);
            return;
        }
        rate = snd_eff_rate(*sp);
        std::vector<uint8_t> frames = g_ps.staged(sp->seg, sp->index)
                                          ? g_ps.over[{sp->seg, sp->index}]
                                          : g_ps.frames(*sp);
        wave = Pspsnd::decode(frames.data(), frames.size());
        channels = 1;
        n = wave.size();
    } else if (g_kind == KIND_BGM) {
        const ipsaudio::BgmTrack* t = g_bg.track(abLatSeg);
        if (!t) {
            std::printf("ablat: track %d not found\n", abLatSeg);
            return;
        }
        const ipsaudio::Psbgm::Decoder dec = ensureDecoder(hwnd, false);
        if (!dec.ok()) {
            std::printf("ablat: no decoder\n");
            return;
        }
        const std::wstring wav = scratch_path(L"ipsaudio_ablat.wav");
        std::string derr;
        if (!g_bg.decode_wav(abLatSeg, dec, narrow(wav), &derr)) {
            std::printf("ablat: decode failed: %s\n", derr.c_str());
            return;
        }
        ipsaudio::AudioClip tmp;
        std::string lerr;
        if (!load_wav16(wav, &tmp, &lerr) || tmp.channels == 0 || tmp.pcm.empty()) {
            std::printf("ablat: wav load failed: %s\n", lerr.c_str());
            return;
        }
        wave = tmp.pcm;
        rate = tmp.rate;
        channels = tmp.channels;
        n = tmp.frames ? tmp.frames : tmp.pcm.size() / tmp.channels;
        DeleteFileW(wav.c_str());
    } else {
        std::printf("ablat: not a container\n");
        return;
    }
    if (n == 0 || wave.empty()) {
        std::printf("ablat: empty audio\n");
        return;
    }
    std::uint32_t sa = 0, sb = 0;
    if (!parse_span(abLatA.c_str(), rate, &sa) || !parse_span(abLatB.c_str(), rate, &sb) ||
        sb <= sa) {
        std::printf("ablat: bad A/B\n");
        return;
    }
    size_t wa = sa, wb = sb;
    if (wb > n) wb = n;
    if (wa >= wb) {
        std::printf("ablat: loop outside the clip\n");
        return;
    }
    const size_t period = wb - wa;
    const double period_ms = 1000.0 * (double)period / (double)rate;
    ipsaudio::AudioClip clip;
    clip.pcm = wave;
    clip.rate = rate;
    clip.channels = channels;
    clip.frames = n;
    clip.loop = true;
    clip.loop_begin = wa;
    clip.loop_end = wb;
    clip.start_frame = wa;
    std::string err;
    if (!ipsaudio::ao_play(clip, &err)) {
        std::printf("ablat: ao_play failed: %s\n", err.c_str());
        return;
    }
    const auto t_start = std::chrono::steady_clock::now();
    const auto ms_since_start = [&]() {
        return std::chrono::duration<double, std::milli>(
                   std::chrono::steady_clock::now() - t_start)
            .count();
    };
    size_t prev = (size_t)ipsaudio::ao_position();
    size_t wraps = 0, upd_n = 0;
    double last_wrap_t = 0.0, max_gap_ms = 0.0;
    double sum_wrap_gap = 0.0, min_wrap_gap = 1e9, max_wrap_gap = 0.0;
    size_t wrap_gap_n = 0;
    double first_t = -1.0, last_t = 0.0, sum_adv = 0.0;
    double prev_t = 0.0;
    while (ms_since_start() < (double)abLatMs) {
        Sleep(1);
        const size_t pos = (size_t)ipsaudio::ao_position();
        if (pos == prev) continue;
        const double now_t = ms_since_start();
        const double gap = now_t - prev_t;
        const bool had_first = first_t >= 0.0;
        if (had_first && gap > max_gap_ms) max_gap_ms = gap;
        const double adv = (pos >= prev) ? (double)(pos - prev)
                                         : (double)(wb - prev) + (double)(pos - wa);
        if (!had_first) {
            first_t = now_t;
        } else {
            sum_adv += adv;
            last_t = now_t;
            upd_n++;
        }
        if (pos < prev) {
            if (wraps > 0) {
                const double d = now_t - last_wrap_t;
                sum_wrap_gap += d;
                if (d < min_wrap_gap) min_wrap_gap = d;
                if (d > max_wrap_gap) max_wrap_gap = d;
                wrap_gap_n++;
            }
            last_wrap_t = now_t;
            wraps++;
        }
        prev_t = now_t;
        prev = pos;
    }
    const bool playing = ipsaudio::ao_playing();
    ipsaudio::ao_stop();
    // Frames counted between the first and the last position update divided by
    // the elapsed time: the effective playback rate.  Any hole in the stream
    // shows up as a lower effective rate and as a larger max update gap.
    const double eff_rate = (last_t > first_t) ? sum_adv * 1000.0 / (last_t - first_t) : 0.0;
    const double rate_err_pct = rate > 0 ? 100.0 * (eff_rate - (double)rate) / (double)rate
                                         : 100.0;
    const double mean_gap = wrap_gap_n ? sum_wrap_gap / (double)wrap_gap_n : 0.0;
    const double jitter = wrap_gap_n ? max_wrap_gap - min_wrap_gap : 0.0;
    const bool pass = playing && wraps >= 2 && std::fabs(rate_err_pct) < 1.5 &&
                      max_gap_ms < 60.0 && jitter < 50.0;
    std::printf("ablat kind=%d ch=%u rate=%u loop=[%zu,%zu] period_ms=%.1f ms=%d wraps=%zu "
                "mean_wrap_gap=%.1f min=%.1f max=%.1f jitter=%.1f upd=%zu "
                "eff_rate=%.1f rate_err_pct=%.2f max_pos_gap_ms=%.1f RESULT pass=%d\n",
                (int)g_kind, (unsigned)channels, rate, wa, wb, period_ms, abLatMs, wraps,
                mean_gap, wrap_gap_n ? min_wrap_gap : 0.0, max_wrap_gap, jitter, upd_n,
                eff_rate, rate_err_pct, max_gap_ms, pass ? 1 : 0);
    (void)hwnd;
}

// Headless self-test for the v0.16.1 fixes: cross-tab persistence, Other-page
// round trip, remembered folders in the snapshot JSON.
void runV17Probe(HWND hwnd) {
    const std::wstring probe = widen(exeDir()) + L"\\\\v17test.txt";
    _wfreopen(probe.c_str(), L"w", stdout);
    if (g_kind != KIND_SND || g_rows.empty()) {
        std::printf("v17test: needs a PSPSND container\n");
        return;
    }
    bool pass = true;
    const std::wstring wav = widen(exeDir()) + L"\\\\_v17test.wav";
    if (!v16_write_test_wav(wav, 1800.0, 0.7, 22050)) {
        std::printf("v17test: cannot write test wav\n");
        return;
    }
    ipsaudio::StageInfo si{};
    std::string err;
    ipsaudio::LoudnessCond off = g_loud;
    off.enabled = false;
    const int seg = g_rows[0].first, idx = g_rows[0].second;
    const bool st = g_ps.stage_wav(seg, idx, narrow(wav), &si, &err, false, 0, nullptr, nullptr, &off, nullptr);
    std::printf("stage snd row0 ok=%d pending=%zu\n", st ? 1 : 0, g_ps.pending());
    if (!st || g_ps.pending() != 1) pass = false;
    switchTab(1);
    const size_t pAfterBgm = g_ps.pending();
    switchTab(0);
    const bool kept = g_ps.pending() == 1 && pAfterBgm == 1 && g_kind == KIND_SND && !g_rows.empty() &&
                      g_rows[0].first == seg && g_rows[0].second == idx;
    std::printf("switch snd->bgm->snd kept=%d pending=%zu kind=%d rows=%zu\n", kept ? 1 : 0,
                g_ps.pending(), (int)g_kind, g_rows.size());
    if (!kept) pass = false;
    const std::wstring otherDir = widen(exeDir()) + L"\\\\data";
    if (GetFileAttributesW(otherDir.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const bool opened = openOtherDir(hwnd, otherDir);
        const bool okOther = opened && g_ps.pending() == 1 && g_kind == KIND_OTHER;
        switchTab(0);
        const bool back = g_ps.pending() == 1 && g_kind == KIND_SND && !g_rows.empty();
        std::printf("other opened=%d pending=%zu kind=%d back=%d\n", opened ? 1 : 0,
                    g_ps.pending(), (int)g_kind, back ? 1 : 0);
        if (!okOther || !back) pass = false;
    } else {
        std::printf("other: no data dir next to exe (skipped)\n");
    }
    ipsaudio::pref_set(g_exePath.c_str(), "dir_save", "C:\\\\snaptest_save");
    SnapStats ss;
    const std::string js = v16_snapshot_json(&ss, L"v17test");
    const bool hasDirs = js.find("\"dirs\"") != std::string::npos &&
                         js.find("dir_save") != std::string::npos &&
                         js.find("snaptest_save") != std::string::npos;
    std::printf("snapshot json has dirs=%d other_dir=%d bytes=%zu\n", hasDirs ? 1 : 0,
                js.find("other_dir") != std::string::npos ? 1 : 0, js.size());
    if (!hasDirs) pass = false;
    const std::wstring got = v17_pref_dir("dir_save");
    std::printf("pref dir_save=%s\n", ipsaudio::wide_to_utf8(got).c_str());
    if (!g_v17TestExtra.empty()) {
        // v0.16.1: non-WAV import path — decode the source through the decoder
        // backend (embedded at3dec or ffmpeg), load the WAV and stage it on row 0.
        std::wstring conv_wav;
        std::string perr;
        const bool conv = v17_to_wav(hwnd, g_v17TestExtra, L"v17test", &conv_wav, &perr);
        int frames = 0, prate = 0, pch = 0;
        if (conv) {
            ipsaudio::AudioClip clip;
            std::string lerr;
            if (load_wav16(conv_wav, &clip, &lerr)) {
                frames = (int)clip.frames;
                prate = (int)clip.rate;
                pch = clip.channels;
            }
        }
        ipsaudio::StageInfo si2{};
        std::string serr;
        const bool st2 = conv && g_ps.stage_wav(seg, idx, narrow(conv_wav), &si2, &serr, false, 0,
                                                nullptr, nullptr, &off, nullptr);
        std::printf("import file=%s converted=%d frames=%d rate=%d ch=%d staged=%d err='%s'\n",
                    narrow(g_v17TestExtra).c_str(), conv ? 1 : 0, frames, prate, pch, st2 ? 1 : 0,
                    perr.c_str());
        if (!conv || frames <= 0 || !st2) pass = false;
        if (!conv_wav.empty()) DeleteFileW(conv_wav.c_str());
    }
    std::printf("RESULT pass=%d\n", pass ? 1 : 0);
}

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
        ofn.lpstrFilter = filter_audio();
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        v17_init_dir(&ofn, "dir_import");
        const bool auto_imp = !g_autoImportPath.empty();
        if (auto_imp) {
            lstrcpynW(file, g_autoImportPath.c_str(), MAX_PATH);
            g_autoImportPath.clear();
        } else if (!GetOpenFileNameW(&ofn)) {
            return;
        }
        const std::wstring picked(file);
        if (!auto_imp) v17_remember_dir("dir_import", picked);
        const int idx = g_rows[r].first;
        const ipsaudio::BgmTrack* before = g_bg.track(idx);
        const size_t old_size = before ? before->size : 0;
        // v0.16.6: snapshot the old track for the 修改记录 (before/after pointers may be
        // invalidated once the engine reloads the track).
        const std::uint32_t old_total = before ? before->total_samples : 0u;
        const std::uint32_t old_rate_n = before ? before->rate : 0u;
        const bool old_has_loop = before && before->has_smpl;
        const std::uint32_t old_loop_s = old_has_loop ? before->music_loop_start() : 0u;
        const std::uint32_t old_loop_e = old_has_loop ? before->music_loop_end() : 0u;
        const std::wstring item = default_export_stem(KIND_BGM, r);
        const bool is_wav = ends_with_ci(picked, L".wav");
        const bool is_at3 = !is_wav && (ends_with_ci(picked, L".at3") || ends_with_ci(picked, L".at9"));
        if (is_wav || !is_at3) {
            // v0.17.0: any decodable audio format (MP3 / FLAC / MP4 / OGG / ...) is
            // decoded to a temp WAV first, then treated exactly like a WAV source.  A
            // plain AT3 / AT9 image still takes the raw-image path below.
            std::wstring wav_src;
            std::string derr;
            if (!v17_to_wav(hwnd, picked, item, &wav_src, &derr)) {
                wchar_t e[700];
                swprintf(e, 700, T(ipsaudio::S_IMPORT_DECODEFAIL),
                         widen(derr.empty() ? std::string("decode failed") : derr).c_str());
                MessageBoxW(hwnd, e, T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
                return;
            }
            // The source WAV has to be resampled to the track rate and encoded with
            // at3tool, because ATRAC3+ has no free encoder.  Encoding takes seconds
            // on long tracks, so it runs under the loading overlay.
            const ipsaudio::Psbgm::Decoder enc = ensureEncoder(hwnd, true);
            if (!enc.ok()) {
                if (!is_wav) DeleteFileW(wav_src.c_str());
                return;
            }
            // The old loop points are carried over and scaled onto the new audio.
            const std::int64_t ls =
                (before && before->has_smpl) ? (std::int64_t)before->music_loop_start() : -1;
            const std::int64_t le =
                (before && before->has_smpl) ? (std::int64_t)before->music_loop_end() : -1;
            const ipsaudio::LoudnessCond* lp =
                (g_loud.enabled && g_loud.bgm_replace) ? &g_loud : nullptr;
            ipsaudio::LoudnessResult lres;
            bool ok = false;
            runWithLoading(hwnd, item, true, [&](ipsaudio::ProgressFn prog, void* ctx) {
                ok = g_bg.replace_from_wav(idx, narrow(wav_src), enc.path, ls, le, &err, old_total,
                                           prog, ctx, lp, &lres);
            });
            if (!ok) {
                MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
                if (!is_wav) DeleteFileW(wav_src.c_str());
                return;
            }
            const ipsaudio::BgmTrack* after2 = g_bg.track(idx);
            // v0.16.6: 修改记录 for the replaced track.
            {
                wchar_t s1[400], s2[240];
                if (is_wav) {
                    swprintf(s1, 400, L"替换音频（WAV）：%ls → %ls（%u 采样 / %zu B）",
                             edit_file_of(picked).c_str(), item.c_str(),
                             after2 ? after2->total_samples : 0u, after2 ? after2->size : (size_t)0);
                } else {
                    swprintf(s1, 400, L"替换音频（%ls→WAV）：%ls → %ls（%u 采样 / %zu B）",
                             ext_label(picked).c_str(), edit_file_of(picked).c_str(), item.c_str(),
                             after2 ? after2->total_samples : 0u, after2 ? after2->size : (size_t)0);
                }
                std::wstring added = s1;
                if (lp) edit_append0(added, edit_loud_choice(*lp, lp->manual));
                std::wstring removed;
                if (old_size) {
                    swprintf(s2, 240, L"原音频 %u 采样 / %zu B", (unsigned)old_total, old_size);
                    removed = s2;
                    if (old_has_loop) {
                        swprintf(s2, 240, L"；原循环点 %ls–%ls",
                                 fmt_time(old_loop_s, old_rate_n).c_str(),
                                 fmt_time(old_loop_e, old_rate_n).c_str());
                        removed += s2;
                    }
                }
                edit_record(edit_where_row({idx, -1}), added, removed);
            }
            fillList(ListView_GetTopIndex(g_list), r);
            v16_loud_record(item, lres, lp, ok);
            gain_track(KIND_BGM, idx, -1, false, wav_src, item, lp);
            wchar_t st2[600];
            swprintf(st2, 600, T(ipsaudio::S_ST_BGM_ENCODED),
                     after2 ? after2->total_samples : 0u, after2 ? after2->size : (size_t)0);
            setStatus((std::wstring(st2) + v16_loud_status_suffix(lres, lp)).c_str());
            if (!is_wav) DeleteFileW(wav_src.c_str());
            return;
        }
        bool ok = false;
        runWithLoading(hwnd, item, true, [&](ipsaudio::ProgressFn, void*) {
            ok = g_bg.replace(idx, narrow(file), &err);
        });
        if (!ok) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
            return;
        }
        // v0.16.6: 修改记录 for the replaced track (AT3 image).
        {
            const ipsaudio::BgmTrack* after0 = g_bg.track(idx);
            wchar_t s1[400], s2[240];
            swprintf(s1, 400, L"替换音频（AT3 镜像）：%ls → %ls（%u 采样 / %zu B）",
                     edit_file_of(std::wstring(file)).c_str(), item.c_str(),
                     after0 ? after0->total_samples : 0u, after0 ? after0->size : (size_t)0);
            std::wstring removed;
            if (old_size) {
                swprintf(s2, 240, L"原音频 %u 采样 / %zu B", (unsigned)old_total, old_size);
                removed = s2;
                if (old_has_loop) {
                    swprintf(s2, 240, L"；原循环点 %ls–%ls", fmt_time(old_loop_s, old_rate_n).c_str(),
                             fmt_time(old_loop_e, old_rate_n).c_str());
                    removed += s2;
                }
            }
            edit_record(edit_where_row({idx, -1}), s1, removed);
        }
        fillList(ListView_GetTopIndex(g_list), r);
        const ipsaudio::BgmTrack* after = g_bg.track(idx);
        wchar_t st[600];
        swprintf(st, 600, T(ipsaudio::S_ST_BGM_STAGED), idx, old_size, after ? after->size : (size_t)0,
                 (unsigned)old_size);
        setStatus(st);
        return;
    }
    // PSPSND: the source can be a WAV or any audio file the decoder understands
    // (MP3 / FLAC / MP4 / ...), decoded to a temp WAV before staging.
    std::wstring src_wav, src_desc;
    const int src_rc = v17_choose_snd_source(hwnd, &src_wav, &src_desc, &err);
    if (src_rc != 0) return;
    std::uint32_t custom_rate = 0;
    std::wstring rerr;
    if (!read_rate_mode(&custom_rate, &rerr)) {
        MessageBoxW(hwnd, rerr.c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
        return;
    }
    const int seg = g_rows[r].first;
    const int idx = g_rows[r].second;
    const std::wstring item = default_export_stem(KIND_SND, r);
    // v0.16.6: snapshot the old sample for the 修改记录.
    const ipsaudio::Sample* oldsp0 = g_ps.find(seg, idx);
    const std::uint32_t old_rate0 = oldsp0 ? snd_eff_rate(*oldsp0) : 0u;
    const size_t old_bytes0 = oldsp0 ? snd_eff_bytes(*oldsp0) : 0;
    const EffLoop oldlp0 = oldsp0 ? snd_eff_loop(*oldsp0) : EffLoop{false, 0, 0};
    ipsaudio::StageInfo si;
    const ipsaudio::LoudnessCond* lp = (g_loud.enabled && g_loud.snd_replace) ? &g_loud : nullptr;
    ipsaudio::LoudnessResult lres;
    bool ok = false;
    runWithLoading(hwnd, src_desc.empty() ? item : src_desc, false,
                   [&](ipsaudio::ProgressFn prog, void* ctx) {
                       ok = g_ps.stage_wav(seg, idx, narrow(src_wav), &si, &err, false, custom_rate,
                                           prog, ctx, lp, &lres);
                   });
    if (!ok) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
        return;
    }
    // v0.16.6: 修改记录 for the replaced sample.
    {
        wchar_t s1[500], s2[240];
        swprintf(s1, 500, L"替换音频：%ls → %ls（%u Hz / %u B → %u Hz / %zu B）",
                 edit_file_of(src_wav).c_str(), item.c_str(), (unsigned)old_rate0,
                 (unsigned)old_bytes0, si.dst_rate, (size_t)si.raw_bytes);
        std::wstring added = s1;
        if (lp) edit_append0(added, edit_loud_choice(*lp, lp->manual));
        std::wstring removed;
        if (old_bytes0) {
            swprintf(s2, 240, L"原音频 %u Hz / %u B", (unsigned)old_rate0, (unsigned)old_bytes0);
            removed = s2;
            if (oldlp0.has) {
                swprintf(s2, 240, L"；原循环点 %ls–%ls",
                         fmt_time(oldlp0.sf * 28u, old_rate0).c_str(),
                         fmt_time(oldlp0.ef * 28u + 27u, old_rate0).c_str());
                removed += s2;
            }
        }
        edit_record(edit_where_row({seg, idx}), added, removed);
    }
    fillList(ListView_GetTopIndex(g_list), r);
    v16_loud_record(item, lres, lp, ok);
    gain_track(KIND_SND, seg, idx, false, src_wav, item, lp);
    wchar_t st[700];
    swprintf(st, 700, T(ipsaudio::S_ST_STAGED_ONE), seg, idx, si.src_rate, si.src_channels,
             si.src_bits, si.dst_rate, si.src_frames, si.dst_frames, si.raw_bytes, si.old_bytes);
    setStatus((std::wstring(st) + v16_loud_status_suffix(lres, lp)).c_str());
}

// "Append WAV...": adds a brand new entry at the end of the selected segment
// (PSPSND) or a brand new track (PSPBGM).  The rate field is the target sample
// rate; 0 or an empty field means "keep the rate of the WAV".
void doAppend(HWND hwnd) {
    flushNote();
    if (g_kind == KIND_NONE) {
        MessageBoxW(hwnd, T(ipsaudio::S_NOFILE), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    const int r = selRow();
    if (g_kind == KIND_SND && (r < 0 || r >= (int)g_rows.size())) {
        MessageBoxW(hwnd, T(ipsaudio::S_SELECT_FIRST), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    std::wstring file_w, desc;
    std::string err;
    std::uint32_t rate = 0;
    if (g_kind == KIND_SND) {
        const int src_rc = v17_choose_snd_source(hwnd, &file_w, &desc, &err);
        if (src_rc != 0) return;
        std::wstring rerr;
        if (!read_rate_mode(&rate, &rerr)) {
            MessageBoxW(hwnd, rerr.c_str(), T(ipsaudio::S_TITLE_APPENDFAIL), MB_ICONERROR);
            return;
        }
    } else {
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = filter_audio();
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrTitle = T(ipsaudio::S_APPEND_AUDIO);
        v17_init_dir(&ofn, "dir_import");
        const bool auto_imp = !g_autoImportPath.empty();
        if (auto_imp) {
            lstrcpynW(file, g_autoImportPath.c_str(), MAX_PATH);
            g_autoImportPath.clear();
        } else if (!GetOpenFileNameW(&ofn)) {
            return;
        }
        file_w = file;
        desc = leaf_name(file_w);
        if (!auto_imp) v17_remember_dir("dir_import", file_w);
        if (g_rateEdit) {
            wchar_t rb[32] = L"";
            GetWindowTextW(g_rateEdit, rb, 32);
            const long v = _wtol(rb);
            if (v > 0) rate = (std::uint32_t)v;
        }
    }

    if (g_kind == KIND_BGM) {
        const ipsaudio::Psbgm::Decoder enc = ensureEncoder(hwnd, true);
        if (!enc.ok()) return;
        const std::wstring item = default_export_stem(KIND_BGM, r);
        // v0.17.0: PSPBGM accepts any decodable audio format; non-WAV sources are
        // decoded to the temporary WAV first, then encoded exactly like a WAV.
        const bool is_wav = ends_with_ci(file_w, L".wav");
        std::wstring wav_src;
        std::string derr;
        if (!v17_to_wav(hwnd, file_w, leaf_name(file_w), &wav_src, &derr)) {
            wchar_t e[700];
            swprintf(e, 700, T(ipsaudio::S_IMPORT_DECODEFAIL),
                     widen(derr.empty() ? std::string("decode failed") : derr).c_str());
            MessageBoxW(hwnd, e, T(ipsaudio::S_TITLE_APPENDFAIL), MB_ICONERROR);
            return;
        }
        const ipsaudio::LoudnessCond* lp =
            (g_loud.enabled && g_loud.bgm_append) ? &g_loud : nullptr;
        ipsaudio::LoudnessResult lres;
        bool ok = false;
        runWithLoading(hwnd, item, true, [&](ipsaudio::ProgressFn prog, void* ctx) {
            ok = g_bg.append_track(narrow(wav_src), rate, -1, -1, enc.path, &err, prog, ctx, lp,
                                   &lres);
        });
        if (!ok) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_APPENDFAIL), MB_ICONERROR);
            if (!is_wav) DeleteFileW(wav_src.c_str());
            return;
        }
        const int idx = g_bg.count() - 1;
        const ipsaudio::BgmTrack* t = g_bg.track(idx);
        flushNote();
        // v0.16.6: 修改记录 for the appended track.
        {
            wchar_t s1[500];
            if (is_wav) {
                swprintf(s1, 500, L"追加音频：%ls → 新轨 %d（%u Hz，%u 采样 / %zu B）",
                         edit_file_of(file_w).c_str(), idx, t ? t->rate : 0u,
                         t ? t->total_samples : 0u, t ? t->size : (size_t)0);
            } else {
                swprintf(s1, 500, L"追加音频（%ls→WAV）：%ls → 新轨 %d（%u Hz，%u 采样 / %zu B）",
                         ext_label(file_w).c_str(), edit_file_of(file_w).c_str(), idx,
                         t ? t->rate : 0u, t ? t->total_samples : 0u, t ? t->size : (size_t)0);
            }
            std::wstring added = s1;
            if (lp) edit_append0(added, edit_loud_choice(*lp, lp->manual));
            edit_record(edit_where_row({idx, -1}), added, L"");
        }
        fillList(ListView_GetTopIndex(g_list), r);
        v16_loud_record(item, lres, lp, ok);
        gain_track(KIND_BGM, idx, -1, true, wav_src, item, lp);
        wchar_t st[300];
        swprintf(st, 300, T(ipsaudio::S_ST_APPENDED), idx, 0, t ? t->rate : 0u,
                 t ? t->size : (size_t)0);
        setStatus((std::wstring(st) + v16_loud_status_suffix(lres, lp)).c_str());
        if (!is_wav) DeleteFileW(wav_src.c_str());
        return;
    }

    const int seg = g_rows[r].first;
    const std::wstring item = default_export_stem(KIND_SND, r);
    const ipsaudio::LoudnessCond* lp = (g_loud.enabled && g_loud.snd_append) ? &g_loud : nullptr;
    ipsaudio::LoudnessResult lres;
    bool ok = false;
    runWithLoading(hwnd, desc.empty() ? item : desc, false,
                   [&](ipsaudio::ProgressFn prog, void* ctx) {
                       ok = g_ps.append_sample(seg, narrow(file_w), rate, -1, -1, &err, prog, ctx,
                                               lp, &lres);
                   });
    if (!ok) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_APPENDFAIL), MB_ICONERROR);
        return;
    }
    int newIdx = 0;
    const ipsaudio::Section sec = g_ps.section(seg);
    if (!sec.samples.empty()) newIdx = (int)sec.samples.size() - 1;
    // The list column and Pspsnd::find() address samples by Sample::index.  An appended
    // sample takes one past the section's last index, which is not its vector position.
    const ipsaudio::Sample* sp = nullptr;
    if (newIdx >= 0 && newIdx < (int)sec.samples.size()) sp = &sec.samples[(size_t)newIdx];
    const int realIdx = sp ? (int)sp->index : newIdx;
    // v0.16.6: 修改记录 for the appended sample.
    {
        wchar_t s1[500];
        swprintf(s1, 500, L"追加音频：%ls → 段 %d 新条目 #%d（%u Hz，%zu B）",
                 edit_file_of(file_w).c_str(), seg, realIdx, sp ? sp->rate : 0u,
                 sp ? sp->size : (size_t)0);
        std::wstring added = s1;
        if (lp) edit_append0(added, edit_loud_choice(*lp, lp->manual));
        edit_record(edit_where_row({seg, realIdx}), added, L"");
    }
    fillList(ListView_GetTopIndex(g_list), r);
    v16_loud_record(item, lres, lp, ok);
    gain_track(KIND_SND, seg, realIdx, true, file_w, item, lp);
    wchar_t st[300];
    swprintf(st, 300, T(ipsaudio::S_ST_APPENDED), seg, realIdx, sp ? sp->rate : 0u,
             sp ? sp->size : (size_t)0);
    setStatus((std::wstring(st) + v16_loud_status_suffix(lres, lp)).c_str());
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
    fillList(ListView_GetTopIndex(g_list), selRow());
    setStatus(st);
}

// "Apply" validates the staged edits and paints them green; nothing is written
// and the container is left untouched - the index is rebuilt only by "Save".
void doApply(HWND hwnd) {
    flushNote();
    if (g_kind == KIND_NONE) return;
    // A custom rate typed in the Rate field is an edit too: stage it before applying so
    // the field works without picking a WAV replacement first.
    if (applyRateField(hwnd, true) < 0) return;
    const size_t pending = pendingCount();
    if (!pending) {
        if (!g_autoConfirm)
            MessageBoxW(hwnd, T(ipsaudio::S_ERR_NOPENDING), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    g_applied.clear();
    if (g_kind == KIND_BGM) {
        for (const auto& t : g_bg.tracks())
            if (g_bg.staged(t.index)) g_applied.insert(std::make_pair(t.index, -1));
    } else {
        for (const auto& kv : g_ps.over) g_applied.insert(kv.first);
    }
    // v0.16.6: 修改记录 for "Apply".
    {
        const std::wstring targets = edit_pending_list();
        wchar_t b[300];
        swprintf(b, 300, L"应用并保存：确认 %d 处待应用修改", (int)g_applied.size());
        std::wstring added = b;
        if (!targets.empty()) added += L"（" + targets + L"）";
        edit_record(edit_where(L"待应用修改"), added, L"");
    }
    fillList(ListView_GetTopIndex(g_list), selRow());
    wchar_t st[300];
    swprintf(st, 300, T(ipsaudio::S_ST_APPLY_PENDING), (int)g_applied.size());
    setStatus(st);
    logf("gui: applied %d item(s), not saved yet", (int)g_applied.size());
}

// "Save" rebuilds the index once and writes the whole container.
void doSave(HWND hwnd) {
    flushNote();
    if (g_kind == KIND_NONE) return;
    // Honour a custom rate typed in the Rate field even when nothing else is pending.
    if (applyRateField(hwnd, true) < 0) return;
    if (!pendingCount()) {
        if (!g_autoConfirm)
            MessageBoxW(hwnd, T(ipsaudio::S_ERR_NOPENDING), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    const bool bgm = (g_kind == KIND_BGM);
    // v0.16.6: the rows / staged count that are about to be written (captured before
    // commit() clears the pending state).
    const std::wstring saved_targets = edit_pending_list();
    const int saved_count = (int)pendingCount();
    wchar_t file[MAX_PATH] = L"";
    wcscpy(file, bgm ? L"PSPBGM_mod.BIN" : L"PSPSND_mod.BIN");
    if (!g_autoSavePath.empty()) {
        wcsncpy(file, g_autoSavePath.c_str(), MAX_PATH - 1);
        file[MAX_PATH - 1] = L'\0';
    } else {
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = filter_bin();
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrDefExt = L"BIN";
        v17_init_dir(&ofn, "dir_save");
        if (!GetSaveFileNameW(&ofn)) return;
        v17_remember_dir("dir_save", std::wstring(file));
    }
    std::string err;
    PlaySoundW(nullptr, nullptr, 0);
    bool ok = false;
    size_t bytes = 0;
    const std::wstring outName(file);
    runWithLoading(hwnd, outName, bgm, [&](ipsaudio::ProgressFn prog, void* ctx) {
        if (bgm) {
            if (prog) prog(10, ipsaudio::PROG_WRITE, ctx);
            ok = g_bg.commit(narrow(file), &err);
            if (prog) prog(100, ipsaudio::PROG_WRITE, ctx);
            bytes = g_bg.bytes().size();
        } else {
            ok = g_ps.commit(narrow(file), &bytes, &err, prog, ctx);
        }
    });
    if (!ok) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_APPLYFAIL), MB_ICONERROR);
        fillList(ListView_GetTopIndex(g_list), selRow());
        return;
    }
    // Labels and marks belong to the file that was just written.
    g_notes.save(narrow(file));
    g_marks.save(narrow(file));
    g_applied.clear();
    fillList(ListView_GetTopIndex(g_list), selRow());
    wchar_t st[600];
    swprintf(st, 600, T(ipsaudio::S_ST_SAVED_FILE), file, bytes);
    setStatus(st);
    logf("gui: saved container (%s) %zu bytes", narrow(file).c_str(), bytes);
    // v0.16.6: 修改记录 for "Save and export".
    {
        wchar_t b[500];
        swprintf(b, 500, L"保存并导出：%ls（%ls，%zu B，含 %d 处修改）",
                 edit_file_of(std::wstring(file)).c_str(),
                 bgm ? L"PSPBGM_mod.BIN" : L"PSPSND_mod.BIN",
                 bytes, saved_count);
        std::wstring added = b;
        if (!saved_targets.empty()) added += L"：" + saved_targets;
        std::wstring where = bgm ? L"PSPBGM" : L"PSPSND";
        where += L" · 文件 \"" + edit_file_of(std::wstring(file)) + L"\" · 导出容器";
        edit_record(where, added, L"");
    }
    wchar_t done[700];
    swprintf(done, 700, T(ipsaudio::S_EXPORT_DONE_BIN), file, bytes);
    if (!g_autoConfirm)
        MessageBoxW(hwnd, done, T(ipsaudio::S_EXPORT_DONE_TITLE), MB_ICONINFORMATION);
}

void doRevert(HWND hwnd) {
    flushNote();
    const size_t n = pendingCount();
    if (!n) {
        if (!g_autoConfirm)
            MessageBoxW(hwnd, T(ipsaudio::S_ERR_NOPENDING), T(ipsaudio::S_TIP), MB_ICONINFORMATION);
        return;
    }
    wchar_t q[256];
    swprintf(q, 256, T(ipsaudio::S_CONFIRM_DISCARD), (int)n);
    if (!g_autoConfirm &&
        MessageBoxW(hwnd, q, T(ipsaudio::S_TITLE_CONFIRM), MB_ICONWARNING | MB_YESNO) != IDYES)
        return;
    // v0.16.6: capture what is being discarded for the 修改记录 line.
    const std::wstring discarded = edit_pending_list();
    // v0.16.1: only the current page's staged edits are discarded; the other
    // page keeps its pending edits (and the parked copy of its applied marks).
    if (g_kind == KIND_BGM) {
        g_bg.clear_pending();
        g_applied_bgm.clear();
        gain_forget_kind(KIND_BGM);
    } else if (g_kind == KIND_SND) {
        gain_forget_kind(KIND_SND);
        // clear_pending() drops the staged bytes, but the sample loop markers and
        // appended entries were changed in memory as well; reloading the original
        // file restores the on-disk bytes, loop info and sample list.
        g_ps.clear_pending();
        g_applied_snd.clear();
        std::string rerr;
        if (!g_ps.load(g_ps.path, &rerr)) logf("revert: reload failed: %s", rerr.c_str());
        snd_capture_base();
    }
    g_applied.clear();
    // v0.16.6: 修改记录 for "Discard edits".
    edit_record(edit_where(L"待应用修改"), L"放弃修改：回退到已保存内容",
                L"丢弃暂存修改 " + std::to_wstring(n) + L" 处" +
                    (discarded.empty() ? L"" : L"（" + discarded + L"）"));
    fillList(ListView_GetTopIndex(g_list), selRow());
    wchar_t st[256];
    swprintf(st, 256, T(ipsaudio::S_ST_DISCARDED), (int)n);
    setStatus(st);
}

// ---- v0.16.7: probe for re-gaining imported audio ----------------------------------------
double gain_probe_rms_db(const std::vector<uint8_t>& bytes) {
    const std::vector<int16_t> pcm = ipsaudio::Pspsnd::decode(bytes.data(), bytes.size());
    if (pcm.empty()) return -120.0;
    double sum = 0.0;
    for (const int16_t v : pcm) sum += (double)v * (double)v;
    const double rms = std::sqrt(sum / (double)pcm.size());
    return rms > 1.0 ? 20.0 * std::log10(rms / 32768.0) : -120.0;
}

void runGainProbe(HWND hwnd, const std::wstring& bgm_path, const std::wstring& bgm_replace,
                  const std::wstring& bgm_append) {
    const std::wstring probe = widen(exeDir()) + L"\\gaintest.txt";
    _wfreopen(probe.c_str(), L"w", stdout);
    int pass = 0, fail = 0;
    auto check = [&](const char* name, bool ok) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
        if (ok) ++pass; else ++fail;
    };
    auto iabs = [](int v) { return v < 0 ? -v : v; };
    if (g_kind != KIND_SND || g_rows.empty()) {
        std::printf("gaintest: needs a PSPSND container\n");
        return;
    }
    const std::wstring wav = widen(exeDir()) + L"\\_gaintest.wav";
    if (!v16_write_test_wav(wav, 8000.0, 0.8, 22050)) {
        std::printf("gaintest: cannot write test wav\n");
        return;
    }
    std::vector<int16_t> src_pcm;
    uint32_t src_rate = 0;
    std::string rerr;
    if (!ipsaudio::Pspsnd::read_wav(narrow(wav), &src_pcm, &src_rate, &rerr)) {
        std::printf("gaintest: cannot read test wav: %s\n", rerr.c_str());
        return;
    }
    double src_sum = 0.0;
    for (const int16_t v : src_pcm) src_sum += (double)v * (double)v;
    const double src_rms =
        20.0 * std::log10(std::sqrt(src_sum / (double)src_pcm.size()) / 32768.0);
    std::printf("src rms0=%.2f dBFS rate=%u samples=%zu\n", src_rms, (unsigned)src_rate,
                src_pcm.size());
    auto audio_of = [&](int seg, int idx) -> std::vector<uint8_t> {
        const auto it = g_ps.over.find({seg, idx});
        return it == g_ps.over.end() ? std::vector<uint8_t>() : it->second;
    };
    auto log_has = [&](const std::wstring& needle) {
        std::string t;
        if (!v16_read_file(widen(log_path()), &t)) return false;
        return widen(t).find(needle) != std::wstring::npos;
    };
    const int seg0 = g_rows[0].first, idx0 = g_rows[0].second;
    selectRow(0);
    updateEditors(true);
    // 1. import with the default loudness condition (automatic matching, -18 dBFS)
    g_loud = ipsaudio::LoudnessCond();
    g_autoImportPath = wav;
    doReplace(hwnd);
    check("import stages audio", !audio_of(seg0, idx0).empty());
    check("import tracked",
          g_gain_items.size() == 1 && g_gain_items[0].gain_on && g_gain_items[0].a == seg0 &&
              g_gain_items[0].b == idx0 && !g_gain_items[0].appended && !g_gain_items[0].man_on);
    const double rms1 = gain_probe_rms_db(audio_of(seg0, idx0));
    std::printf("  after default import: rms=%.2f\n", rms1);
    check("default auto gain matches target (-18 dBFS)", std::fabs(rms1 + 18.0) <= 2.0);
    // 2. append a second row: both imports are tracked independently, both automatic
    g_autoImportPath = wav;
    doAppend(hwnd);
    const int appended_idx = (int)g_ps.section(seg0).samples.back().index;
    const size_t samples_after_append = g_ps.section(seg0).samples.size();
    check("append tracked",
          g_gain_items.size() == 2 && g_gain_items[1].appended &&
              g_gain_items[1].a == seg0 && g_gain_items[1].b == appended_idx &&
              g_gain_items[1].gain_on && !g_gain_items[1].man_on &&
              !g_gain_items[0].man_on);
    const double rms_a = gain_probe_rms_db(audio_of(seg0, appended_idx));
    std::printf("  appended after default import: rms=%.2f\n", rms_a);
    check("append default auto gain matches target", std::fabs(rms_a + 18.0) <= 2.0);
    g_ps.set_sample_loop(seg0, idx0, 5, 25, &rerr);
    g_ps.set_sample_loop(seg0, appended_idx, 3, 40, &rerr);
    // 3. v0.17.0: a manual gain belongs to ONE row (-12 dB on the replaced row only)
    g_gain_items[0].man_on = true;
    g_gain_items[0].man_db = -12.0;
    gain_apply_all(hwnd);
    const double rms2 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double rms_other = gain_probe_rms_db(audio_of(seg0, appended_idx));
    std::printf("  after manual -12 on row0: rms=%.2f (src %+.2f) other=%.2f\n", rms2,
                src_rms - 12.0, rms_other);
    check("manual -12 applied to the selected row only", std::fabs(rms2 - (src_rms - 12.0)) <= 0.8);
    check("other imported row keeps its automatic gain", std::fabs(rms_other + 18.0) <= 2.0);
    check("manual -12 keeps sample count",
          g_ps.section(seg0).samples.size() == samples_after_append);
    {
        const EffLoop el = snd_eff_loop(*g_ps.find(seg0, idx0));
        check("replace keeps loop markers", el.has && el.sf == 5 && el.ef == 25);
    }
    check("log records manual gain", log_has(L"手动增益 -12.00 dB（优先于自动响度）"));
    // 4. +6 dB on the same row: only that row changes again
    g_gain_items[0].man_db = 6.0;
    gain_apply_all(hwnd);
    const double rms3 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double rms_other2 = gain_probe_rms_db(audio_of(seg0, appended_idx));
    std::printf("  after manual +6 on row0: rms=%.2f (src %+.2f) other=%.2f\n", rms3,
                src_rms + 6.0, rms_other2);
    check("manual +6 re-applied to the row", std::fabs(rms3 - (src_rms + 6.0)) <= 0.8);
    check("other row unaffected by row0 manual +6", std::fabs(rms_other2 - rms_other) <= 0.2);
    // 5. a change of the automatic condition re-renders only rows without a manual gain
    g_loud.target_db = -24.0;
    gain_apply_all(hwnd);
    const double rms4 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double rms_other3 = gain_probe_rms_db(audio_of(seg0, appended_idx));
    std::printf("  after auto target -24: row0(manual +6)=%.2f other=%.2f\n", rms4, rms_other3);
    check("auto condition change keeps manual row", std::fabs(rms4 - (src_rms + 6.0)) <= 0.8);
    check("auto condition change re-applies other row", std::fabs(rms_other3 + 24.0) <= 2.0);
    // 6. switching automatic matching off restores the automatic row; the manual row stays
    g_loud.enabled = false;
    gain_apply_all(hwnd);
    const double rms5 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double rms_other4 = gain_probe_rms_db(audio_of(seg0, appended_idx));
    std::printf("  after auto disabled: row0(manual +6)=%.2f other=%.2f (src %.2f)\n", rms5,
                rms_other4, src_rms);
    check("disabled auto restores the automatic row's original level",
          std::fabs(rms_other4 - src_rms) <= 0.5);
    check("disabled auto keeps the row's manual gain", std::fabs(rms5 - (src_rms + 6.0)) <= 0.8);
    check("disabled auto clears tracking flag on the automatic row",
          g_gain_items.size() == 2 && g_gain_items[0].gain_on && !g_gain_items[1].gain_on);
    {
        const EffLoop el = snd_eff_loop(*g_ps.find(seg0, appended_idx));
        check("disable keeps appended loop markers", el.has && el.sf == 3 && el.ef == 40);
    }
    // 7. clearing the row's manual gain with automatic matching back on: both rows auto
    g_gain_items[0].man_on = false;
    g_gain_items[0].man_db = 0.0;
    g_loud = ipsaudio::LoudnessCond();
    gain_apply_all(hwnd);
    const double rms6 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double rms_other5 = gain_probe_rms_db(audio_of(seg0, appended_idx));
    std::printf("  after manual cleared + auto on: row0=%.2f other=%.2f\n", rms6, rms_other5);
    check("cleared manual row returns to auto", std::fabs(rms6 + 18.0) <= 2.0);
    check("auto row still at auto target", std::fabs(rms_other5 + 18.0) <= 2.0);
    // 7b. dialog target resolution: the selected imported row is the manual-gain target
    int row_app = -1;
    {
        for (size_t i = 0; i < g_rows.size(); ++i)
            if (g_rows[i].first == g_gain_items[1].a && g_rows[i].second == g_gain_items[1].b)
                row_app = (int)i;
        selectRow(row_app);
        updateEditors(true);
        check("gain_selected finds the appended row", row_app >= 0 && gain_selected() == 1);
        selectRow(-1);
        check("gain_selected is -1 without a selection", gain_selected() == -1);
        selectRow(0);
        updateEditors(true);
        check("gain_selected finds the replaced row", gain_selected() == 0);
    }
    // 7c. the loudness dialog opens on the selected imported row and shows its own manual
    // gain (auto-closed after the screenshot probe, ~380 ms).
    {
        selectRow(row_app);
        updateEditors(true);
        g_gain_items[1].man_on = true;
        g_gain_items[1].man_db = -4.5;
        g_loudAutoShot = widen(exeDir()) + L"\\gt_loud.png";
        const bool sdok = openLoudnessDialog(hwnd);
        g_loudAutoShot.clear();
        check("dialog roundtrip keeps the selected row's manual gain",
              sdok && g_gain_items[1].man_on && std::fabs(g_gain_items[1].man_db + 4.5) <= 0.001);
    }
    // 8. "放弃修改" forgets the tracked imports of the page; a later gain change must not
    // re-stage the discarded audio.
    {
        g_autoConfirm = true;
        doRevert(hwnd);
        g_autoConfirm = false;
        bool any_snd = false;
        for (const auto& it : g_gain_items)
            if (it.kind == KIND_SND) any_snd = true;
        check("revert forgets tracked imports", !any_snd && audio_of(seg0, idx0).empty());
        g_loud = ipsaudio::LoudnessCond();
        gain_apply_all(hwnd);
        check("no re-stage after revert", audio_of(seg0, idx0).empty());
    }
    // 9. BGM: a replaced track can be re-gained with its own manual gain and keeps its
    // length and loop markers.
    if (!bgm_path.empty()) {
        std::string lerr;
        if (v16_load_audio_path(narrow(bgm_path), &lerr)) {
            selectRow(0);
            updateEditors(true);
            g_loud = ipsaudio::LoudnessCond();
            g_autoImportPath = wav;
            doReplace(hwnd);
            const ipsaudio::BgmTrack* bt = g_bg.track(0);
            const std::uint32_t total1 = bt ? bt->total_samples : 0;
            const bool loop1 = bt && bt->has_smpl;
            const std::uint32_t ls1 = loop1 ? bt->music_loop_start() : 0;
            const std::uint32_t le1 = loop1 ? bt->music_loop_end() : 0;
            std::printf("  bgm after import: total=%u has_smpl=%d loop=%u..%u\n", total1,
                        (int)loop1, ls1, le1);
            check("bgm replace staged and tracked",
                  g_bg.staged(0) && !g_gain_items.empty() &&
                      g_gain_items.back().kind == KIND_BGM && g_gain_items.back().gain_on &&
                      !g_gain_items.back().man_on);
            const std::vector<uint8_t> img1 = g_bg.track_image(0);
            g_gain_items.back().man_on = true;
            g_gain_items.back().man_db = -12.0;
            gain_apply_all(hwnd);
            bt = g_bg.track(0);
            const std::uint32_t total2 = bt ? bt->total_samples : 0;
            const bool loop2 = bt && bt->has_smpl;
            const std::uint32_t ls2 = loop2 ? bt->music_loop_start() : 0;
            const std::uint32_t le2 = loop2 ? bt->music_loop_end() : 0;
            const std::vector<uint8_t> img2 = g_bg.track_image(0);
            std::printf("  bgm after manual -12: total=%u has_smpl=%d loop=%u..%u bytes=%zu->%zu\n",
                        total2, (int)loop2, ls2, le2, img1.size(), img2.size());
            check("bgm manual -12 re-gain changes bytes", img2 != img1);
            check("bgm re-gain keeps length",
                  total1 > 0 && iabs((int)total2 - (int)total1) <= 4096);
            check("bgm re-gain keeps loop markers",
                  loop2 && iabs((int)ls2 - (int)ls1) <= 64 &&
                      iabs((int)le2 - (int)le1) <= 64);
            check("log records bgm manual gain", log_has(L"手动增益 -12.00 dB（优先于自动响度）"));
        } else {
            check("bgm container opens", false);
        }
    }
    // 10. v0.17.0: PSPBGM accepts any decodable audio format.  A non-WAV source is decoded
    // to the temporary WAV, then encoded like a WAV import; gain tracking keeps the
    // decoded source copy while the temporary file is removed.
    if (!bgm_replace.empty() || !bgm_append.empty()) {
        std::string lerr;
        const std::wstring tmp_wav = scratch_path(L"ipsaudio_import.wav");
        if (!bgm_replace.empty()) {
            v16_load_audio_path(narrow(bgm_path), &lerr);
            selectRow(0);
            updateEditors(true);
            const ipsaudio::BgmTrack* b0 = g_bg.track(0);
            const std::uint32_t base_total = b0 ? b0->total_samples : 0u;
            const bool base_loop = b0 && b0->has_smpl;
            const std::uint32_t base_ls = base_loop ? b0->music_loop_start() : 0u;
            const std::uint32_t base_le = base_loop ? b0->music_loop_end() : 0u;
            g_loud = ipsaudio::LoudnessCond();
            g_autoImportPath = bgm_replace;
            doReplace(hwnd);
            const ipsaudio::BgmTrack* b1 = g_bg.track(0);
            const std::uint32_t tot = b1 ? b1->total_samples : 0u;
            const bool loop1 = b1 && b1->has_smpl;
            const std::uint32_t ls1 = loop1 ? b1->music_loop_start() : 0u;
            const std::uint32_t le1 = loop1 ? b1->music_loop_end() : 0u;
            std::printf("  bgm non-wav replace: total %u -> %u loop %u..%u -> %u..%u\n", base_total,
                        tot, base_ls, base_le, ls1, le1);
            check("bgm non-wav replace staged", g_bg.staged(0) && g_bg.track(0) != nullptr);
            check("bgm non-wav replace changed length", tot > 0 && tot != base_total);
            check("bgm non-wav replace keeps loop", loop1 && le1 > ls1);
            check("bgm non-wav replace removes temp wav",
                  GetFileAttributesW(tmp_wav.c_str()) == INVALID_FILE_ATTRIBUTES);
            const bool tracked1 = !g_gain_items.empty() &&
                                  g_gain_items.back().kind == KIND_BGM &&
                                  !g_gain_items.back().appended && g_gain_items.back().a == 0;
            check("bgm non-wav replace tracked", tracked1);
            check("bgm non-wav replace keeps decoded source",
                  tracked1 && GetFileAttributesW(g_gain_items.back().src.c_str()) !=
                                  INVALID_FILE_ATTRIBUTES);
            check("bgm non-wav replace recorded",
                  log_has(L"替换音频（" + ext_label(bgm_replace) + L"→WAV）："));
            const std::vector<uint8_t> img1 = g_bg.track_image(0);
            g_gain_items.back().man_on = true;
            g_gain_items.back().man_db = -6.0;
            gain_apply_all(hwnd);
            const std::vector<uint8_t> img2 = g_bg.track_image(0);
            const ipsaudio::BgmTrack* b2 = g_bg.track(0);
            check("bgm non-wav re-gain changes bytes", img2 != img1);
            check("bgm non-wav re-gain keeps length",
                  b2 && iabs((int)b2->total_samples - (int)tot) <= 4096);
            check("bgm non-wav re-gain keeps loop", b2 && b2->has_smpl);
        }
        if (!bgm_append.empty()) {
            v16_load_audio_path(narrow(bgm_path), &lerr);
            const int n_before = (int)g_bg.count();
            selectRow(0);
            updateEditors(true);
            g_loud = ipsaudio::LoudnessCond();
            g_autoImportPath = bgm_append;
            doAppend(hwnd);
            const int idx = (int)g_bg.count() - 1;
            const ipsaudio::BgmTrack* nt = g_bg.track(idx);
            std::printf("  bgm non-wav append: tracks %d -> %d total=%u\n", n_before,
                        (int)g_bg.count(), nt ? nt->total_samples : 0u);
            check("bgm non-wav append adds track",
                  (int)g_bg.count() == n_before + 1 && idx >= 0 && g_bg.staged(idx));
            check("bgm non-wav append has audio", nt && nt->total_samples > 0 && nt->size > 0);
            check("bgm non-wav append removes temp wav",
                  GetFileAttributesW(tmp_wav.c_str()) == INVALID_FILE_ATTRIBUTES);
            const bool tracked2 = !g_gain_items.empty() &&
                                  g_gain_items.back().kind == KIND_BGM &&
                                  g_gain_items.back().appended && g_gain_items.back().a == idx;
            check("bgm non-wav append tracked", tracked2);
            check("bgm non-wav append recorded",
                  log_has(L"追加音频（" + ext_label(bgm_append) + L"→WAV）："));
            const std::vector<uint8_t> ai1 = g_bg.track_image(idx);
            g_gain_items.back().man_on = true;
            g_gain_items.back().man_db = -3.0;
            gain_apply_all(hwnd);
            const std::vector<uint8_t> ai2 = g_bg.track_image(idx);
            check("bgm non-wav append re-gain changes bytes", ai2 != ai1);
            check("bgm non-wav append re-gain keeps count", (int)g_bg.count() == n_before + 1);
        }
    }
    // 11. edit records
    check("log records re-apply", log_has(L"重新应用增益：") && log_has(L"上一版："));
    // cleanup
    gain_clear();
    DeleteFileW(wav.c_str());
    g_loud = ipsaudio::LoudnessCond();
    std::printf("RESULT pass=%d fail=%d\n", pass, fail);
}

// v0.17.1: a staged audio sample restored from a snapshot keeps a re-gain source, so its
// gain can still be adjusted by hand exactly like a freshly imported row.
void runRestProbe(HWND hwnd, const std::wstring& bgm_path) {
    const std::wstring probe = widen(exeDir()) + L"\\resttest.txt";
    _wfreopen(probe.c_str(), L"w", stdout);
    int pass = 0, fail = 0;
    auto check = [&](const char* name, bool ok) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
        if (ok) ++pass; else ++fail;
    };
    auto iabs = [](int v) { return v < 0 ? -v : v; };
    if (g_kind != KIND_SND || g_rows.empty()) {
        std::printf("resttest: needs a PSPSND container\n");
        return;
    }
    const std::wstring wav = widen(exeDir()) + L"\\_resttest.wav";
    if (!v16_write_test_wav(wav, 8000.0, 0.8, 22050)) {
        std::printf("resttest: cannot write test wav\n");
        return;
    }
    auto audio_of = [&](int seg, int idx) -> std::vector<uint8_t> {
        const auto it = g_ps.over.find({seg, idx});
        return it == g_ps.over.end() ? std::vector<uint8_t>() : it->second;
    };
    auto log_has = [&](const std::wstring& needle) {
        std::string t;
        if (!v16_read_file(widen(log_path()), &t)) return false;
        return widen(t).find(needle) != std::wstring::npos;
    };
    const int seg0 = g_rows[0].first, idx0 = g_rows[0].second;
    selectRow(0);
    updateEditors(true);
    // --- PSPSND: one row with a manual gain, one row with automatic matching ---
    g_loud = ipsaudio::LoudnessCond();
    g_autoImportPath = wav;
    doReplace(hwnd);
    check("snd replace staged", !audio_of(seg0, idx0).empty());
    g_gain_items.back().man_on = true;
    g_gain_items.back().man_db = -8.0;
    gain_apply_all(hwnd);
    g_autoImportPath = wav;
    doAppend(hwnd);
    const int app_idx = (int)g_ps.section(seg0).samples.back().index;
    std::string rerr;
    g_ps.set_sample_loop(seg0, idx0, 5, 25, &rerr);
    g_ps.set_sample_loop(seg0, app_idx, 3, 40, &rerr);
    const double rms_man0 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double rms_auto0 = gain_probe_rms_db(audio_of(seg0, app_idx));
    std::printf("  before snapshot: manual row=%.2f auto row=%.2f\n", rms_man0, rms_auto0);
    SnapStats ss;
    const std::string json = v16_snapshot_json(&ss, L"_resttest");
    check("snapshot carries both staged rows", ss.snd_staged == 2 && ss.appended == 1);
    check("snapshot saves gain state and source",
          json.find("\"gain\"") != std::string::npos && json.find("\"src\"") != std::string::npos);
    // Drop pending edits and all tracking: as if the session had been restarted.
    g_ps.clear_pending();
    g_applied.clear();
    gain_clear();
    g_loud = ipsaudio::LoudnessCond();
    fillList();
    int staged = 0;
    std::wstring rerr2;
    const bool rok = v16_snapshot_restore(json, &staged, &rerr2);
    check("snapshot restore ok", rok && staged == 2);
    bool tr0 = false, tr1 = false;
    for (const auto& it : g_gain_items) {
        if (it.kind != KIND_SND) continue;
        if (it.a == seg0 && it.b == idx0 && !it.appended) tr0 = true;
        if (it.a == seg0 && it.b == app_idx && it.appended) tr1 = true;
    }
    check("restored rows are tracked again", tr0 && tr1);
    selectRow(0);
    updateEditors(true);
    const int gi = gain_selected();
    check("restored selected row resolves as a gain target",
          gi >= 0 && gi < (int)g_gain_items.size() && g_gain_items[gi].b == idx0);
    check("restored row keeps its manual gain state",
          gi >= 0 && g_gain_items[gi].man_on && std::fabs(g_gain_items[gi].man_db + 8.0) <= 0.01);
    {
        bool auto_ok = false;
        for (const auto& it : g_gain_items)
            if (it.kind == KIND_SND && it.a == seg0 && it.b == app_idx && it.appended)
                auto_ok = it.gain_on && !it.man_on && std::fabs(it.cond.target_db + 18.0) <= 0.01;
        check("restored auto row keeps its automatic state", auto_ok);
    }
    const double r0 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double a0 = gain_probe_rms_db(audio_of(seg0, app_idx));
    std::printf("  after restore: manual row=%.2f auto row=%.2f\n", r0, a0);
    check("restore keeps the audio levels",
          std::fabs(r0 - rms_man0) <= 0.5 && std::fabs(a0 - rms_auto0) <= 0.5);
    // The restored row's manual gain is adjustable again: -8 -> -12 on row0 only.
    g_gain_items[gi].man_on = true;
    g_gain_items[gi].man_db = -12.0;
    gain_apply_all(hwnd);
    const double r1 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double a1 = gain_probe_rms_db(audio_of(seg0, app_idx));
    std::printf("  after manual -12 on restored row: row=%.2f other=%.2f\n", r1, a1);
    check("restored row manual gain re-applies", std::fabs(r1 - (r0 - 4.0)) <= 0.8);
    check("restored auto row unaffected by the manual change", std::fabs(a1 - a0) <= 0.2);
    {
        const EffLoop el = snd_eff_loop(*g_ps.find(seg0, idx0));
        check("restored manual row keeps loop markers", el.has && el.sf == 5 && el.ef == 25);
        const EffLoop el2 = snd_eff_loop(*g_ps.find(seg0, app_idx));
        check("restored appended row keeps loop markers", el2.has && el2.sf == 3 && el2.ef == 40);
    }
    check("log records restored manual re-gain",
          log_has(L"重新应用增益：") && log_has(L"手动增益 -12.00 dB（优先于自动响度）"));
    // An automatic condition change still re-renders only the automatic restored row.
    g_loud.target_db = -24.0;
    gain_apply_all(hwnd);
    const double r2 = gain_probe_rms_db(audio_of(seg0, idx0));
    const double a2 = gain_probe_rms_db(audio_of(seg0, app_idx));
    std::printf("  after auto -24: manual row=%.2f auto row=%.2f\n", r2, a2);
    check("restored manual row survives an automatic change", std::fabs(r2 - (r0 - 4.0)) <= 0.8);
    check("restored automatic row follows the automatic change", std::fabs(a2 + 24.0) <= 2.0);
    // --- PSPBGM: same for a restored replacement track ---
    if (!bgm_path.empty()) {
        std::string lerr;
        if (v16_load_audio_path(narrow(bgm_path), &lerr)) {
            selectRow(0);
            updateEditors(true);
            g_loud = ipsaudio::LoudnessCond();
            g_autoImportPath = wav;
            doReplace(hwnd);
            g_gain_items.back().man_on = true;
            g_gain_items.back().man_db = -8.0;
            gain_apply_all(hwnd);
            const ipsaudio::BgmTrack* b0 = g_bg.track(0);
            const std::uint32_t tot0 = b0 ? b0->total_samples : 0u;
            const bool loop0 = b0 && b0->has_smpl;
            const std::uint32_t ls0 = loop0 ? b0->music_loop_start() : 0u;
            const std::uint32_t le0 = loop0 ? b0->music_loop_end() : 0u;
            const std::vector<uint8_t> img0 = g_bg.track_image(0);
            SnapStats ss2;
            const std::string json2 = v16_snapshot_json(&ss2, L"_resttest_bgm");
            check("bgm snapshot carries the restored track", ss2.bgm_staged == 1);
            g_bg.clear_pending();
            g_applied.clear();
            gain_clear();
            g_loud = ipsaudio::LoudnessCond();
            fillList();
            int staged2 = 0;
            std::wstring rerr3;
            const bool rok2 = v16_snapshot_restore(json2, &staged2, &rerr3);
            check("bgm snapshot restore ok", rok2 && staged2 == 1);
            bool trb = false;
            for (const auto& it : g_gain_items)
                if (it.kind == KIND_BGM && it.a == 0 && !it.appended) trb = true;
            check("restored bgm row is tracked again", trb && !g_gain_items.empty());
            selectRow(0);
            updateEditors(true);
            const int gib = gain_selected();
            check("restored bgm row resolves as a gain target", gib >= 0);
            check("restored bgm row keeps its manual gain state",
                  gib >= 0 && g_gain_items[gib].man_on &&
                      std::fabs(g_gain_items[gib].man_db + 8.0) <= 0.01);
            const std::vector<uint8_t> img1 = g_bg.track_image(0);
            check("bgm restore keeps the staged image", img1 == img0);
            if (gib >= 0) {
                g_gain_items[gib].man_on = true;
                g_gain_items[gib].man_db = -14.0;
                gain_apply_all(hwnd);
            }
            const ipsaudio::BgmTrack* b2 = g_bg.track(0);
            const std::uint32_t tot2 = b2 ? b2->total_samples : 0u;
            const bool loop2 = b2 && b2->has_smpl;
            const std::uint32_t ls2 = loop2 ? b2->music_loop_start() : 0u;
            const std::uint32_t le2 = loop2 ? b2->music_loop_end() : 0u;
            const std::vector<uint8_t> img2 = g_bg.track_image(0);
            std::printf("  bgm restored manual -14: total=%u loop=%u..%u bytes=%zu->%zu\n", tot2,
                        ls2, le2, img1.size(), img2.size());
            check("restored bgm manual gain changes bytes", img2 != img1);
            check("restored bgm manual gain keeps length",
                  tot0 > 0 && iabs((int)tot2 - (int)tot0) <= 4096);
            check("restored bgm manual gain keeps loop markers",
                  loop2 && iabs((int)ls2 - (int)ls0) <= 64 && iabs((int)le2 - (int)le0) <= 64);
        } else {
            check("bgm container opens", false);
        }
    }
    gain_clear();
    DeleteFileW(wav.c_str());
    g_loud = ipsaudio::LoudnessCond();
    std::printf("RESULT pass=%d fail=%d\n", pass, fail);
}

HWND makeButton(HWND hwnd, int id, const wchar_t* text) {
    return CreateWindowExW(0, L"BUTTON", text,
                           WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, hwnd,
                           (HMENU)(INT_PTR)id, nullptr, nullptr);
}

HWND makeEdit(HWND hwnd, int id) {
    return CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                           WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 0, 0, hwnd,
                           (HMENU)(INT_PTR)id, nullptr, nullptr);
}

void applyKindLabels(HWND hwnd) {
    const bool bgm = (g_kind == KIND_BGM);
    const bool snd = (g_kind == KIND_SND);
    const bool other = (g_kind == KIND_OTHER);
    const bool loaded = (g_kind != KIND_NONE);
    auto show = [hwnd](int id, bool on) {
        if (HWND b = GetDlgItem(hwnd, id)) ShowWindow(b, on ? SW_SHOW : SW_HIDE);
    };
    auto label = [hwnd](int id, ipsaudio::StrId str) {
        if (HWND b = GetDlgItem(hwnd, id)) SetWindowTextW(b, T(str));
    };

    label(1040, ipsaudio::S_TAB_SND);
    label(1041, ipsaudio::S_TAB_BGM);
    label(1042, ipsaudio::S_TAB_OTHER);
    for (int id : {1040, 1041, 1042}) {
        if (HWND b = GetDlgItem(hwnd, id)) InvalidateRect(b, nullptr, TRUE);
    }

    label(1001, (g_tab == 2) ? ipsaudio::S_OPEN_FOLDER : ipsaudio::S_OPEN);
    label(1002, ipsaudio::S_PLAY);
    label(1003, ipsaudio::S_STOP);
    label(1004, bgm ? ipsaudio::S_EXPORT_AT3 : ipsaudio::S_EXPORT);
    label(1005, bgm ? ipsaudio::S_REPLACE_AT3 : ipsaudio::S_REPLACE);
    label(1008, ipsaudio::S_LOG);
    label(1010, ipsaudio::S_APPLY);
    label(1011, ipsaudio::S_REVERT);
    label(1012, ipsaudio::S_EXPORT_WAV);
    label(1013, ipsaudio::S_SAVE_EXPORT);
    label(1014, bgm ? ipsaudio::S_APPEND_AUDIO : ipsaudio::S_APPEND);
    label(1021, ipsaudio::S_NOTE_SAVE);
    label(1025, ipsaudio::S_AB_EDIT);
    label(kLoudBtnId, ipsaudio::S_LOUD_BTN);
    label(kSnapBtnId, ipsaudio::S_SNAP_BTN);

    // Buttons: every page offers open/play/stop/export-WAV/log; the container
    // pages additionally get the container-native export, replace, append,
    // apply, revert and save.
    show(1001, true);
    show(1002, true);
    show(1003, true);
    show(1008, true);
    // "Export WAV…": BGM decodes the track, OTHER copies/passes through, while
    // the SND page's "Export WAV…" is the container-native button 1004 (which
    // exports the selected sample).  Showing both on SND gave two identical
    // buttons, one of which exported the wrong item.
    show(1012, bgm || other);
    show(1004, snd || bgm);
    show(1005, snd || bgm);
    show(1014, snd || bgm);
    show(1010, snd || bgm);
    show(1011, snd || bgm);
    show(1013, snd || bgm);        // save+export writes a container file

    // Editors: sidecar note + loop points belong to the container pages.
    const bool containers = snd || bgm;
    if (g_loopChk) {
        SetWindowTextW(g_loopChk, T(bgm ? ipsaudio::S_LOOP_PLAY : ipsaudio::S_LOOP_PLAY_SND));
        ShowWindow(g_loopChk, containers ? SW_SHOW : SW_HIDE);
    }
    if (g_loopModeChk) {
        // The A-B marks are edited in their own window now; the old inline
        // "loop-point mode" toggle has no meaning on the main page.
        SetWindowTextW(g_loopModeChk, T(ipsaudio::S_LOOP_MODE));
        ShowWindow(g_loopModeChk, SW_HIDE);
    }
    for (HWND w : {g_noteLabel, g_noteEdit, GetDlgItem(hwnd, 1021), g_loopInfo,
                   GetDlgItem(hwnd, 1025), GetDlgItem(hwnd, kLoudBtnId)}) {
        if (w) ShowWindow(w, containers ? SW_SHOW : SW_HIDE);
    }
    // Snapshots also cover the Other page and the remembered folders.
    if (HWND w = GetDlgItem(hwnd, kSnapBtnId)) ShowWindow(w, SW_SHOW);
    if (g_meter) ShowWindow(g_meter, (containers && g_showMeter) ? SW_SHOW : SW_HIDE);
    for (HWND w : {g_loopStartLabel, g_loopEndLabel, g_loopStartEdit, g_loopEndEdit}) {
        if (w) ShowWindow(w, SW_HIDE);
    }
    for (HWND w : {g_rateLabel, g_rateEdit}) {
        if (w) ShowWindow(w, containers ? SW_SHOW : SW_HIDE);
    }
    if (g_rateModeCombo) {
        ShowWindow(g_rateModeCombo, snd ? SW_SHOW : SW_HIDE);
        if (!snd) {
            g_rateCustom = false;
            SendMessageW(g_rateModeCombo, CB_SETCURSEL, 0, 0);
        }
    }
    if (g_rateEdit) EnableWindow(g_rateEdit, (snd ? (g_rateCustom ? TRUE : FALSE) : TRUE));
    for (HWND w : {g_seek, g_timeLabel}) {
        if (w) ShowWindow(w, loaded ? SW_SHOW : SW_HIDE);
    }
    (void)other;
    refresh_branches(hwnd);
}


void applyLang(HWND hwnd) {
    ipsaudio::ui_font_refresh();
    applyKindLabels(hwnd);
    SetWindowTextW(g_noteLabel, T(ipsaudio::S_NOTE));
    SetWindowTextW(g_loopStartLabel, T(ipsaudio::S_LOOP_START));
    SetWindowTextW(g_loopEndLabel, T(ipsaudio::S_LOOP_END));
    if (g_rateModeCombo) {
        SendMessageW(g_rateModeCombo, CB_RESETCONTENT, 0, 0);
        SendMessageW(g_rateModeCombo, CB_ADDSTRING, 0, (LPARAM)T(ipsaudio::S_RATE_ORIG));
        SendMessageW(g_rateModeCombo, CB_ADDSTRING, 0, (LPARAM)T(ipsaudio::S_RATE_CUSTOM));
        SendMessageW(g_rateModeCombo, CB_SETCURSEL, g_rateCustom ? 1 : 0, 0);
    }
    updateTimeLabel();
    updatePlayButton();
    ipsaudio::ui_font_apply(hwnd);
    layout(hwnd);
    if (g_kind == KIND_NONE) {
        setStatus(T(ipsaudio::S_NOFILE));
    } else {
        fillList(ListView_GetTopIndex(g_list), selRow());
    }
}

// Space = play/pause toggle, Return = play the selected row. The list view keeps
// the focus after a click, so the keys are forwarded from here.
LRESULT CALLBACK list_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR,
                           DWORD_PTR) {
    if (msg == WM_KEYDOWN) {
        if (wp == VK_SPACE) {
            SendMessageW(GetParent(h), WM_COMMAND, 1002, 0);
            return 0;
        }
        if (wp == VK_RETURN) {
            SendMessageW(GetParent(h), WM_COMMAND, 1032, 0);
            return 0;
        }
    }
    if (msg == WM_GETDLGCODE) return DLGC_WANTARROWS | DLGC_WANTCHARS;
    return DefSubclassProc(h, msg, wp, lp);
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
            makeButton(hwnd, 1013, T(ipsaudio::S_SAVE_EXPORT));
            makeButton(hwnd, 1014, T(ipsaudio::S_APPEND));
            makeButton(hwnd, 1040, T(ipsaudio::S_TAB_SND));
            makeButton(hwnd, 1041, T(ipsaudio::S_TAB_BGM));
            makeButton(hwnd, 1042, T(ipsaudio::S_TAB_OTHER));
            for (int i = 0; i < kBranchBtns; ++i) {
                makeButton(hwnd, kBranchBtnBase + i, L"");
                ShowWindow(GetDlgItem(hwnd, kBranchBtnBase + i), SW_HIDE);
            }
            ShowWindow(GetDlgItem(hwnd, 1013), SW_HIDE);
            ShowWindow(GetDlgItem(hwnd, 1012), SW_HIDE);
            g_langBox = CreateWindowExW(0, L"COMBOBOX", L"",
                                        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 0,
                                        0, hwnd, (HMENU)(INT_PTR)kLangComboId, nullptr, nullptr);
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"简体中文");
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"English");
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"日本語");
            SendMessageW(g_langBox, CB_SETCURSEL, (WPARAM)ipsaudio::get_lang(), 0);

            g_loopInfo = CreateWindowExW(0, L"STATIC", L"",
                                 WS_CHILD | SS_LEFT | SS_ENDELLIPSIS, 0, 0, 0, 0,
                                 hwnd, (HMENU)1026, nullptr, nullptr);
            g_loopChk = CreateWindowExW(0, L"BUTTON", T(ipsaudio::S_LOOP_PLAY),
                                        WS_CHILD | BS_AUTOCHECKBOX, 0, 0, 0, 0, hwnd,
                                        (HMENU)(INT_PTR)1027, nullptr, nullptr);
            SendMessageW(g_loopChk, BM_SETCHECK, g_loopPlay ? BST_CHECKED : BST_UNCHECKED, 0);

            // ---- transport card widgets (created hidden; applyKindLabels shows them)
            const HINSTANCE inst = (HINSTANCE)GetWindowLongPtrW(hwnd, GWLP_HINSTANCE);
            seek_register_class(inst);
            g_seek = CreateWindowExW(0, kSeekClass, L"", WS_CHILD | WS_TABSTOP, 0, 0, 0, 0, hwnd,
                                     (HMENU)(INT_PTR)kSeekId, nullptr, nullptr);
            g_timeLabel = CreateWindowExW(0, L"STATIC", L"0:00.000 / 0:00.000",
                                          WS_CHILD | SS_RIGHT | SS_CENTERIMAGE, 0, 0, 0, 0, hwnd,
                                          (HMENU)(INT_PTR)kTimeId, nullptr, nullptr);
            SetWindowSubclass(g_timeLabel, time_proc, 3, 0);
            g_loopModeChk = CreateWindowExW(0, L"BUTTON", T(ipsaudio::S_LOOP_MODE),
                                            WS_CHILD | BS_AUTOCHECKBOX, 0, 0, 0, 0, hwnd,
                                            (HMENU)(INT_PTR)kLoopModeId, nullptr, nullptr);
            SendMessageW(g_loopModeChk, BM_SETCHECK, BST_UNCHECKED, 0);
            meter_register_class(inst);
            g_meter = CreateWindowExW(0, kMeterClass, L"", WS_CHILD, 0, 0, 0, 0, hwnd,
                                      (HMENU)(INT_PTR)kMeterId, nullptr, nullptr);
            SetTimer(hwnd, 1, 33, nullptr);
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
            g_rateLabel = CreateWindowExW(0, L"STATIC", T(ipsaudio::S_RATE), WS_CHILD, 0, 0, 0, 0,
                                          hwnd, nullptr, nullptr, nullptr);
            g_rateEdit = makeEdit(hwnd, 1029);
            SetWindowTextW(g_rateEdit, L"44100");
            g_rateModeCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                                              WS_CHILD | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 0, 0,
                                              hwnd, (HMENU)(INT_PTR)1043, nullptr, nullptr);
            SendMessageW(g_rateModeCombo, CB_ADDSTRING, 0, (LPARAM)T(ipsaudio::S_RATE_ORIG));
            SendMessageW(g_rateModeCombo, CB_ADDSTRING, 0, (LPARAM)T(ipsaudio::S_RATE_CUSTOM));
            SendMessageW(g_rateModeCombo, CB_SETCURSEL, 0, 0);
            g_loopStartEdit = makeEdit(hwnd, 1023);
            g_loopEndEdit = makeEdit(hwnd, 1024);
            makeButton(hwnd, 1025, T(ipsaudio::S_AB_EDIT));
            makeButton(hwnd, kLoudBtnId, T(ipsaudio::S_LOUD_BTN));
            makeButton(hwnd, kSnapBtnId, T(ipsaudio::S_SNAP_BTN));
            for (HWND w : {g_loopStartLabel, g_loopEndLabel, g_loopStartEdit, g_loopEndEdit,
                           g_loopModeChk, GetDlgItem(hwnd, 1025),
                           GetDlgItem(hwnd, kLoudBtnId), GetDlgItem(hwnd, kSnapBtnId)}) {
                if (w) ShowWindow(w, SW_HIDE);
            }
            // Digits only in the loop fields.
            for (int id : {1023, 1024, 1029}) {
                SendMessageW(GetDlgItem(hwnd, id), EM_SETLIMITTEXT, 12, 0);
            }
            SendMessageW(g_noteEdit, EM_SETLIMITTEXT, 512, 0);

            g_list = CreateWindowExW(0, WC_LISTVIEWW, L"",
                                     WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL |
                                         LVS_SHOWSELALWAYS | LVS_OWNERDRAWFIXED,
                                     0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
            ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            SetWindowSubclass(g_list, list_proc, 1, 0);
            ListView_SetBkColor(g_list, kCard);
            ListView_SetTextBkColor(g_list, kCard);
            ListView_SetTextColor(g_list, kText);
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
            if (LOWORD(wp) == 1043 && HIWORD(wp) == CBN_SELCHANGE) {
                g_rateCustom = SendMessageW(g_rateModeCombo, CB_GETCURSEL, 0, 0) == 1;
                EnableWindow(g_rateEdit, g_rateCustom ? TRUE : FALSE);
                logf("gui: rate mode custom=%d", (int)g_rateCustom);
                if (g_rateCustom) {
                    SetFocus(g_rateEdit);
                    SendMessageW(g_rateEdit, EM_SETSEL, 0, -1);
                } else if (!g_rateBusy) {
                    // "Same as the original": drop a pending rate change, if any.
                    flush_rate_record();
                    applyRateField(hwnd, false);
                }
                return 0;
            }
            if (LOWORD(wp) == 1029) {
                if (HIWORD(wp) == EN_CHANGE) {
                    // Live edit: apply the typed rate as soon as it is valid (staging a
                    // rate-only resample and refreshing the list).  Invalid partial text
                    // is simply ignored until the number is complete / focus is lost.
                    if (!g_rateBusy && g_rateCustom && g_kind == KIND_SND)
                        applyRateField(hwnd, false, true);
                    return 0;
                }
                if (HIWORD(wp) == EN_KILLFOCUS && !g_rateBusy && g_kind == KIND_SND) {
                    // v0.16.6: finish a coalesced live rate edit before leaving the field.
                    flush_rate_record();
                    // Leaving the field with an invalid number (or one that never became
                    // valid while typing): show the effective rate again instead of
                    // keeping the un-applied text.
                    std::uint32_t rate = 0;
                    std::wstring rerr;
                    if (!read_rate_mode(&rate, &rerr)) {
                        const int r = selRow();
                        const Sample* sp =
                            (r >= 0 && r < (int)g_rows.size())
                                ? g_ps.find(g_rows[r].first, g_rows[r].second)
                                : nullptr;
                        if (sp) {
                            wchar_t rb[32];
                            swprintf(rb, 32, L"%u", snd_eff_rate(*sp));
                            g_rateBusy = true;
                            SetWindowTextW(g_rateEdit, rb);
                            g_rateBusy = false;
                        }
                    } else if (g_rateCustom) {
                        applyRateField(hwnd, false);
                    }
                    return 0;
                }
                return 0;
            }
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
                case 1002:
                    // Play / pause / resume, like a normal player.
                    if (ipsaudio::ao_playing()) {
                        if (ipsaudio::ao_paused())
                            ipsaudio::ao_resume();
                        else
                            ipsaudio::ao_pause();
                        updatePlayButton();
                    } else {
                        doPlay(hwnd);
                    }
                    break;
                case 1003: doStop(); break;
                case 1028:
                    g_loopMode = SendMessageW(g_loopModeChk, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    logf("gui: loop-point mode = %d", (int)g_loopMode);
                    if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
                    break;
                case 1004: doExport(hwnd); break;
                case 1012: doExportWav(hwnd); break;
                case 1005: doReplace(hwnd); break;
                case 1010: doApply(hwnd); break;
                case 1011: doRevert(hwnd); break;
                case 1021: doSaveNote(hwnd); break;
                case 1025: openLoopDialog(hwnd, selRow()); break;
                case kLoudBtnId:
                    if (openLoudnessDialog(hwnd)) gain_apply_all(hwnd);
                    break;
                case kSnapBtnId: openSnapshotDialog(hwnd); break;
                case 1027:
                    g_loopPlay = SendMessageW(g_loopChk, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    logf("gui: loop play = %d", (int)g_loopPlay);
                    syncTransportToSelection();
                    break;
                case 1008: {
                    std::wstring lp2 = widen(ipsaudio::log_path());
                    logf("gui: user opened the log");
                    ShellExecuteW(nullptr, L"open", lp2.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    break;
                }
                case 1013: doSave(hwnd); break;
                case 1014: doAppend(hwnd); break;
                case 1032: doPlay(hwnd); break;
                case 1040: switchTab(0); break;
                case 1041: switchTab(1); break;
                case 1042: switchTab(2); break;
                default:
                    if (LOWORD(wp) >= kBranchBtnBase &&
                        LOWORD(wp) < kBranchBtnBase + kBranchBtns) {
                        const int idx = LOWORD(wp) - kBranchBtnBase;
                        if (idx >= 0 && idx < (int)g_branchTarget.size())
                            openOtherDir(hwnd, g_branchTarget[idx]);
                    }
                    break;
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
            if (nm->idFrom == 0 && nm->code == NM_DBLCLK) {
                doPlay(hwnd);
                return 0;
            }
            if (nm->idFrom == 0 && nm->code == NM_CLICK) {
                auto* nv = (LPNMITEMACTIVATE)lp;
                // The "op" column only exists on the container pages and only
                // means "revert" for staged rows; OTHER has no op column at all.
                if (nv->iItem >= 0 && nv->iItem < (int)g_rows.size() &&
                    nv->iSubItem == g_numCols - 1 &&
                    (g_kind == KIND_BGM || g_kind == KIND_SND)) {
                    const std::pair<int, int> key = g_rows[nv->iItem];
                    if (row_modified(key.first, key.second)) {
                        revertRow(nv->iItem);
                        return 0;
                    }
                }
            }
            if (nm->idFrom == 0 && nm->code == NM_RCLICK) {
                POINT pt;
                GetCursorPos(&pt);
                POINT cl = pt;
                ScreenToClient(g_list, &cl);
                LVHITTESTINFO ht{};
                ht.pt = cl;
                ListView_SubItemHitTest(g_list, &ht);
                const int row = ht.iItem;
                if (row < 0 || row >= (int)g_rows.size()) return 0;
                ListView_SetItemState(g_list, row, LVIS_SELECTED | LVIS_FOCUSED,
                                      LVIS_SELECTED | LVIS_FOCUSED);
                updateEditors(false);
                const std::pair<int, int> key = g_rows[row];
                HMENU menu = CreatePopupMenu();
                AppendMenuW(menu, MF_STRING, 3001, T(ipsaudio::S_MARK_NONE));
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, 3002, T(ipsaudio::S_MARK_TODO));
                AppendMenuW(menu, MF_STRING, 3003, T(ipsaudio::S_MARK_CHECK));
                AppendMenuW(menu, MF_STRING, 3004, T(ipsaudio::S_MARK_IDEA));
                const int cur = row_mark(key.first, key.second);
                if (cur >= 1 && cur <= 3) CheckMenuRadioItem(menu, 3001, 3004, 3001 + cur, MF_BYCOMMAND);
                if (g_kind == KIND_BGM || g_kind == KIND_SND) {
                    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                    AppendMenuW(menu, MF_STRING, 3005, T(ipsaudio::S_OP_REVERT));
                }
                g_markRow = row;
                const int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y,
                                                   0, hwnd, nullptr);
                DestroyMenu(menu);
                if (cmd >= 3001 && cmd <= 3004) {
                    const int val = (cmd == 3001) ? 0 : (cmd - 3001);
                    if (val)
                        g_marks.set(kind_key(), key.first, key.second, val);
                    else
                        g_marks.erase(kind_key(), key.first, key.second);
                    const std::string cp = current_path();
                    if (!cp.empty()) g_marks.save(cp);
                    // v0.16.6: 修改记录 for the row mark (old → new, or the removed old
                    // mark).  Picking the mark that is already set changes nothing.
                    if (val != cur) {
                        static const wchar_t* const kMarkNames[4] = {L"无", L"待改", L"核对", L"想法"};
                        const std::wstring oldn =
                            (cur >= 1 && cur <= 3) ? std::wstring(kMarkNames[cur]) : std::wstring(L"无");
                        if (val) {
                            edit_record(edit_where_row(key),
                                        L"标记：" + oldn + L" → " + kMarkNames[val], L"");
                        } else {
                            edit_record(edit_where_row(key), L"", L"标记：" + oldn);
                        }
                    }
                    fillList(ListView_GetTopIndex(g_list), row);
                    logf("gui: mark row %d -> %d", row, val);
                } else if (cmd == 3005) {
                    revertRow(row);
                }
                return 0;
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            fill_color(dc, rc, kBg);
            const RECT card = card_rect(hwnd);
            round_box(dc, card, 10, kCard, kLine);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MEASUREITEM: {
            auto* mi = (MEASUREITEMSTRUCT*)lp;
            if (mi && mi->CtlType == ODT_LISTVIEW) {
                mi->itemHeight = (UINT)rowHeight();
                return TRUE;
            }
            break;
        }
        case WM_DRAWITEM: {
            auto* di = (DRAWITEMSTRUCT*)lp;
            if (di && di->CtlType == ODT_BUTTON) {
                paint_button(di);
                return TRUE;
            }
            if (di && di->CtlType == ODT_LISTVIEW && di->hwndItem == g_list) {
                paint_row(di);
                return TRUE;
            }
            break;
        }
        case WM_TIMER:
            if (wp == 1) {
                meter_update();
                if (ipsaudio::ao_playing()) {
                    const std::uint32_t pos = ipsaudio::ao_position();
                    if (pos != g_seekPos) {
                        g_seekPos = pos;
                        updateTimeLabel();
                        if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
                    }
                    g_seekWasPlaying = true;
                } else if (g_seekWasPlaying) {
                    // Playback ended on its own: fall back to the selected item's bar.
                    syncTransportToSelection();
                }
                return 0;
            }
            break;
        case WM_APP + 10: {
            if (wp == 1) {
                const std::uint32_t frame = (std::uint32_t)lp;
                ipsaudio::ao_seek(frame);
                g_seekPos = frame;
                updateTimeLabel();
                if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
            }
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
    else if (g_kind == KIND_OTHER) kind = "OTHER";
    std::printf("file   %s\nkind   %s\nrows   %d\n", u8(file).c_str(), kind, (int)g_rows.size());
    {
        wchar_t t1[64] = L"", t2[64] = L"", sv[64] = L"";
        if (HWND b = GetDlgItem(g_hwnd, 1040)) GetWindowTextW(b, t1, 64);
        if (HWND b = GetDlgItem(g_hwnd, 1041)) GetWindowTextW(b, t2, 64);
    wchar_t t3[64] = L"";
    if (HWND b = GetDlgItem(g_hwnd, 1042)) GetWindowTextW(b, t3, 64);
        if (HWND b = GetDlgItem(g_hwnd, 1013)) GetWindowTextW(b, sv, 64);
        std::printf("tab    %d  snd=%d bgm=%d other=%d\n", g_tab, (int)g_kind_snd,
                    (int)g_kind_bgm, (int)g_kind_other);
        std::printf("tabs   [%s] active=%d  [%s] active=%d  [%s] active=%d\n",
                    u8(t1).c_str(), g_tab == 0, u8(t2).c_str(), g_tab == 1,
                    u8(t3).c_str(), g_tab == 2);
        wchar_t li[512] = L"";
        if (g_loopInfo) GetWindowTextW(g_loopInfo, li, 512);
        int li_w = 0, li_avail = 0;
        if (g_loopInfo && li[0]) {
            RECT lr{};
            GetClientRect(g_loopInfo, &lr);
            li_avail = lr.right - lr.left;
            HDC dc = GetDC(g_loopInfo);
            SIZE sz{};
            HFONT f = ipsaudio::ui_font();
            const HGDIOBJ of = f ? SelectObject(dc, f) : nullptr;
            GetTextExtentPoint32W(dc, li, (int)wcslen(li), &sz);
            if (of) SelectObject(dc, of);
            ReleaseDC(g_loopInfo, dc);
            li_w = (int)sz.cx;
        }
        std::printf("loopinfo vis=%d fits=%d width=%d avail=%d [%s]\n",
                    g_loopInfo ? (int)IsWindowVisible(g_loopInfo) : 0, li_w <= li_avail, li_w, li_avail,
                    u8(li).c_str());
        std::printf("save   [%s] vis=%d  applied=%d\n", u8(sv).c_str(),
                    (HWND)GetDlgItem(g_hwnd, 1013) ? (int)IsWindowVisible(GetDlgItem(g_hwnd, 1013)) : 0,
                    (int)g_applied.size());
    }
    {
        wchar_t tl[128] = L"", lm[256] = L"";
        if (g_timeLabel) GetWindowTextW(g_timeLabel, tl, 128);
        if (g_loopModeChk) GetWindowTextW(g_loopModeChk, lm, 256);
        {
            std::printf("buttons");
            for (int id : {1001, 1002, 1003, 1004, 1005, 1008, 1010, 1011, 1012, 1013,
                           1014, 1021, 1025}) {
                HWND b = GetDlgItem(g_hwnd, id);
                std::printf(" %d:%d", id, (b && IsWindowVisible(b)) ? 1 : 0);
            }
            std::printf("\nbranches %zu", g_branchTarget.size());
            for (size_t bi = 0; bi < g_branchTarget.size(); ++bi) {
                wchar_t bt[64] = L"";
                if (HWND b = GetDlgItem(g_hwnd, kBranchBtnBase + (int)bi))
                    GetWindowTextW(b, bt, 64);
                std::printf(" [%s]", u8(bt).c_str());
            }
            std::printf("\n");
        }
        {
            auto pr = [](const char* tag, HWND h) {
                if (!h) { std::printf(" %s=-", tag); return; }
                RECT r{};
                GetWindowRect(h, &r);
                POINT p{r.left, r.top}, q{r.right, r.bottom};
                ScreenToClient(g_hwnd, &p);
                ScreenToClient(g_hwnd, &q);
                std::printf(" %s=%d,%d,%dx%d", tag, (int)p.x, (int)p.y,
                            (int)(q.x - p.x), (int)(q.y - p.y));
            };
            std::printf("rects");
            pr("play", GetDlgItem(g_hwnd, 1002));
            pr("act", GetDlgItem(g_hwnd, 1001));
            pr("br0", GetDlgItem(g_hwnd, kBranchBtnBase));
            pr("list", g_list);
            const RECT cr = card_rect(g_hwnd);
            std::printf(" card=%d,%d,%dx%d\n", (int)cr.left, (int)cr.top,
                        (int)(cr.right - cr.left), (int)(cr.bottom - cr.top));
        }
        std::printf("seek   [%s] vis=%d  time [%s] vis=%d\n", u8(g_seek ? L"seek" : L"-").c_str(),
                    g_seek ? (int)IsWindowVisible(g_seek) : 0, u8(tl).c_str(),
                    g_timeLabel ? (int)IsWindowVisible(g_timeLabel) : 0);
        std::printf("loopmd [%s] vis=%d checked=%d mode=%d\n", u8(lm).c_str(),
                    g_loopModeChk ? (int)IsWindowVisible(g_loopModeChk) : 0,
                    g_loopModeChk ? (int)(SendMessageW(g_loopModeChk, BM_GETCHECK, 0, 0) == BST_CHECKED) : 0,
                    (int)g_loopMode);
        std::printf("marks  A=%s B=%s\n",
                    g_hasA ? u8(fmt_time((std::uint32_t)g_loopA, g_seekRate).c_str()).c_str() : "-",
                    g_hasB ? u8(fmt_time((std::uint32_t)g_loopB, g_seekRate).c_str()).c_str() : "-");
        std::printf("seekstate pos=%u total=%u rate=%u A=%zu B=%zu hasA=%d hasB=%d\n",
                    (unsigned)g_seekPos, (unsigned)g_seekTotal, (unsigned)g_seekRate, g_loopA,
                    g_loopB, (int)g_hasA, (int)g_hasB);
        std::printf("marked %zu entry/entries", g_marks.size());
        {
            const auto ents = g_marks.entries();
            for (size_t i = 0; i < ents.size() && i < 5; ++i) {
                std::printf("  (%s %d/%d -> %d)", ents[i].kind.c_str(), ents[i].index,
                            ents[i].sub, ents[i].value);
            }
        }
        std::printf("\n");
        std::printf("icon   window big=%p small=%p  class=%p\n",
                    (void*)SendMessageW(g_hwnd, WM_GETICON, ICON_BIG, 0),
                    (void*)SendMessageW(g_hwnd, WM_GETICON, ICON_SMALL, 0),
                    (void*)GetClassLongPtrW(g_hwnd, GCLP_HICON));
        for (int r = 0; r < 6 && r < (int)g_rows.size(); ++r) {
            const auto k = g_rows[r];
            wchar_t txt[64] = L"";
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = r;
            it.iSubItem = 0;
            it.pszText = txt;
            it.cchTextMax = 64;
            SendMessageW(g_list, LVM_GETITEMTEXTW, (WPARAM)r, (LPARAM)&it);
            std::printf("row%d  key=%d/%d  mark=%d  sel=%d  num=[%s]\n", r, k.first, k.second,
                        row_mark(k.first, k.second),
                        (int)((ListView_GetItemState(g_list, r, LVIS_SELECTED) & LVIS_SELECTED) != 0),
                        u8(txt).c_str());
        }
    }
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
    const int loopCol = (g_kind == KIND_BGM) ? 5 : 7;
    for (int r = 4; r < (int)g_rows.size(); ++r) {
        wchar_t buf[256] = L"";
        ListView_GetItemText(g_list, r, loopCol, buf, 256);
        if (buf[0] && wcscmp(buf, L"-") != 0) {
            printRow(r);
            std::printf("looprow %d\n", r);
            selectRow(r);
            updateEditors(true);
            break;
        }
    }
    {
        // After the selection changed, the idle transport must follow the selected row.
        wchar_t tl2[128] = L"";
        if (g_timeLabel) GetWindowTextW(g_timeLabel, tl2, 128);
        std::printf("selstate time=[%s] pos=%u total=%u rate=%u A=%zu B=%zu hasA=%d hasB=%d\n",
                    u8(tl2).c_str(), (unsigned)g_seekPos, (unsigned)g_seekTotal,
                    (unsigned)g_seekRate, g_loopA, g_loopB, (int)g_hasA, (int)g_hasB);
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
    if (g_rateEdit) {
        wchar_t rt[32] = L"";
        GetWindowTextW(g_rateEdit, rt, 32);
        std::printf("rate   [%s] vis=%d enabled=%d\n", u8(rt).c_str(),
                    (int)IsWindowVisible(g_rateEdit), (int)IsWindowEnabled(g_rateEdit));
    }
    {
        RECT cr;
        GetClientRect(g_hwnd, &cr);
        std::printf("client %ld x %ld\n", (long)cr.right, (long)cr.bottom);
        const int probeIds[] = {1001, 1005, 1014, 1010, 1013, 1008, 1029, 1040, 1041, 1042};
        for (int id : probeIds) {
            HWND w = GetDlgItem(g_hwnd, id);
            if (!w) { std::printf("rect %d (none)\n", id); continue; }
            RECT r;
            GetWindowRect(w, &r);
            MapWindowPoints(nullptr, g_hwnd, (LPPOINT)&r, 2);
            std::printf("rect %d  %ld,%ld %ldx%ld  vis=%d\n", id, (long)r.left, (long)r.top,
                        (long)(r.right - r.left), (long)(r.bottom - r.top),
                        (int)IsWindowVisible(w));
        }
    }
    const wchar_t* btns[] = {L"open",    L"play",  L"stop",   L"export", L"exportwav", L"replace",
                             L"append",  L"apply", L"revert", L"log",    L"notesave",  L"loopsave"};
    const int idsB[] = {1001, 1002, 1003, 1004, 1012, 1005, 1014, 1010, 1011, 1008, 1021, 1025};
    for (int i = 0; i < 12; ++i) {
        wchar_t t[128] = L"";
        HWND b = GetDlgItem(g_hwnd, idsB[i]);
        if (b) GetWindowTextW(b, t, 128);
        std::printf("btn %-10s [%s] vis=%d\n", u8(btns[i]).c_str(), u8(t).c_str(),
                    b ? (int)IsWindowVisible(b) : -1);
    }
}

// Headless scenario for the live custom-rate editor (`--rateprobe PSPSND.BIN`): drives the
// real controls like a user (dropdown -> custom, type a rate, Apply, switch back to the
// original) and reports the list row, the editors and the pending override after each
// step.  Used to verify the live path without a human at the keyboard.
void runRateProbe(HWND hwnd) {
    const std::string probeOut = exeDir() + "\\rateprobe.txt";
    _wfreopen(widen(probeOut).c_str(), L"w", stdout);
    std::printf("rateprobe: %s rows=%zu\n", g_ps.path.c_str(), g_rows.size());
    if (g_kind != KIND_SND || g_rows.empty()) {
        std::printf("rateprobe: not a PSPSND file\n");
        return;
    }
    const int r = 0;
    selectRow(r);
    updateEditors(true);
    const std::pair<int, int> key = g_rows[r];
    auto report = [&](const char* step) {
        auto cell = [&](int col) {
            wchar_t b[256] = L"";
            ListView_GetItemText(g_list, r, col, b, 256);
            return ipsaudio::wide_to_utf8(b);
        };
        wchar_t rt[32] = L"";
        if (g_rateEdit) GetWindowTextW(g_rateEdit, rt, 32);
        const auto ov = g_ps.over_rate.find(key);
        std::printf(
            "step=%-12s row0[rate=%s bytes=%s dur=%s status=%s] edit=[%s] custom=%d en=%d "
            "sel=%d pending=%zu staged=%d overRate=%u applied=%d\n",
            step, cell(4).c_str(), cell(5).c_str(), cell(6).c_str(), cell(10).c_str(),
            ipsaudio::wide_to_utf8(rt).c_str(), (int)g_rateCustom,
            g_rateEdit ? (int)IsWindowEnabled(g_rateEdit) : -1,
            g_rateModeCombo ? (int)SendMessageW(g_rateModeCombo, CB_GETCURSEL, 0, 0) : -1,
            g_ps.pending(), g_ps.staged(key.first, key.second) ? 1 : 0,
            ov == g_ps.over_rate.end() ? 0u : (unsigned)ov->second, (int)g_applied.count(key));
    };
    auto combo = [&](int sel) {
        SendMessageW(g_rateModeCombo, CB_SETCURSEL, sel, 0);
        SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(1043, CBN_SELCHANGE), (LPARAM)g_rateModeCombo);
    };
    auto typeRate = [&](const wchar_t* text) {
        SetWindowTextW(g_rateEdit, text);
        // SetWindowTextW on an EDIT notifies the parent with EN_CHANGE synchronously, but
        // send it once more explicitly so the probe does not depend on that detail.
        SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(1029, EN_CHANGE), (LPARAM)g_rateEdit);
    };
    report("init");
    combo(1);
    report("custom");
    typeRate(L"32000");
    report("typed-32000");
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(1010, BN_CLICKED), (LPARAM)GetDlgItem(hwnd, 1010));
    report("applied");
    combo(0);
    report("back-orig");
    combo(1);
    typeRate(L"3");
    report("typed-3");
    typeRate(L"22050");
    report("typed-22050");
    combo(0);
    report("final");
}

bool saveShot(HWND hwnd, const wchar_t* path) {
    RECT wrc, crc;
    GetWindowRect(hwnd, &wrc);
    GetClientRect(hwnd, &crc);
    POINT org{0, 0};
    ClientToScreen(hwnd, &org);
    const int ox = org.x - wrc.left, oy = org.y - wrc.top;
    const int ww = wrc.right - wrc.left, wh = wrc.bottom - wrc.top;
    const int w = crc.right, h = crc.bottom;
    if (ww <= 0 || wh <= 0 || w <= 0 || h <= 0) return false;
    auto capture = [&](int bw, int bh, std::vector<uint8_t>& px) {
        px.assign((size_t)bw * bh * 3, 0);
        HDC dc = GetDC(hwnd);
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, bw, bh);
        if (!bmp) {
            DeleteDC(mem);
            ReleaseDC(hwnd, dc);
            return false;
        }
        HGDIOBJ old = SelectObject(mem, bmp);
        if (!PrintWindow(hwnd, mem, 2)) BitBlt(mem, 0, 0, bw, bh, dc, 0, 0, SRCCOPY);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = bw;
        bi.bmiHeader.biHeight = -bh;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 24;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC md = CreateCompatibleDC(mem);
        HBITMAP dib = CreateDIBSection(md, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        bool ok = false;
        if (dib && bits) {
            HGDIOBJ o2 = SelectObject(md, dib);
            BOOL bb = BitBlt(md, 0, 0, bw, bh, mem, 0, 0, SRCCOPY);
            GdiFlush();
            if (bb) {
                const int pitch = (bw * 3 + 3) & ~3;
                for (int y = 0; y < bh; ++y)
                    std::memcpy(px.data() + (size_t)y * bw * 3,
                                (const uint8_t*)bits + (size_t)y * pitch, (size_t)bw * 3);
                ok = true;
            }
            SelectObject(md, o2);
            DeleteObject(dib);
        }
        DeleteDC(md);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(hwnd, dc);
        return ok;
    };
    auto has_pixels = [](const std::vector<uint8_t>& px) {
        for (size_t k = 0; k < px.size(); k += 3)
            if (px[k] || px[k + 1] || px[k + 2]) return true;
        return false;
    };
    std::vector<uint8_t> out((size_t)w * h * 3, 0);
    std::vector<uint8_t> full;
    if (capture(ww, wh, full) && has_pixels(full)) {
        // full-window capture: crop the client area at (ox, oy)
        for (int y = 0; y < h; ++y) {
            const int sy = oy + y;
            if (sy < 0 || sy >= wh) continue;
            const int sx = ox < 0 ? 0 : ox;
            const int cw = (ox + w > ww) ? (ww - sx) : w;
            if (cw <= 0 || sx + cw > ww) continue;
            std::memcpy(out.data() + (size_t)y * w * 3, full.data() + ((size_t)sy * ww + sx) * 3,
                        (size_t)cw * 3);
        }
    } else {
        std::vector<uint8_t> cli;
        if (capture(w, h, cli)) out.swap(cli);
    }
    logf("saveShot: ww=%d wh=%d w=%d h=%d ox=%d oy=%d fullnz=%d", ww, wh, w, h, ox, oy,
         (int)has_pixels(full));
    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + (DWORD)out.size();
    BITMAPINFOHEADER ih{};
    ih.biSize = sizeof(BITMAPINFOHEADER);
    ih.biWidth = w;
    ih.biHeight = -h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    WriteFile(f, &fh, sizeof(fh), &wr, nullptr);
    WriteFile(f, &ih, sizeof(BITMAPINFOHEADER), &wr, nullptr);
    WriteFile(f, out.data(), (DWORD)out.size(), &wr, nullptr);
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
        loud_load_prefs();
        ipsaudio::ui_font_init(exe);
        logf("gui: start, argv=%ls", GetCommandLineW());
        logf("gui: language=%d face=%ls", (int)ipsaudio::get_lang(), ipsaudio::ui_font_face_name());
    }
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    // The shell dialogs (folder picker) need COM on this thread.
    const HRESULT hrcom = OleInitialize(nullptr);
    logf("wWinMain: OleInitialize hr=0x%08lx", (unsigned long)hrcom);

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
    int shotRow = 0;
    std::wstring openPath;
    std::wstring rateProbeFile;
    std::wstring abTestFile, abTestA, abTestB;
    std::wstring loadShotPath;
    std::wstring loudTestFile, snapTestFile, playTestFile, v17TestFile, editTestFile;
    std::wstring gainTestSnd, gainTestBgm, gainTestReplace, gainTestAppend;
    std::wstring restTestSnd, restTestBgm;
    int abTestSeg = -1, abTestIdx = -1;
    bool fontcheck = false;
    bool uiProbe = false;
bool askLoopTest = false;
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
        if (args[i] == L"--asklooptest") askLoopTest = true;
        if (args[i] == L"--rateprobe" && i + 1 < args.size()) {
            rateProbeFile = args[i + 1];
            openPath = args[i + 1];
        }
        if (args[i] == L"--abshot" && i + 1 < args.size()) g_abAutoShot = args[i + 1];
        if (args[i] == L"--shotrow" && i + 1 < args.size()) shotRow = _wtoi(args[i + 1].c_str());
        if (args[i] == L"--loadshot" && i + 1 < args.size()) loadShotPath = args[i + 1];
    }
    const bool abTest = (args.size() >= 7 && args[1] == L"--abtest");
    if (abTest) {
        // Headless check of the A-B loop window: open the file, select the row, open
        // the window with the two values pre-filled and let its timer press OK.
        abTestFile = args[2];
        abTestSeg = _wtoi(args[3].c_str());
        abTestIdx = _wtoi(args[4].c_str());
        abTestA = args[5];
        abTestB = args[6];
        openPath = abTestFile;
    }
    if (args.size() >= 3 && args[1] == L"--loudtest") { loudTestFile = args[2]; openPath = args[2]; }
    if (args.size() >= 3 && args[1] == L"--snaptest") { snapTestFile = args[2]; openPath = args[2]; }
    if (args.size() >= 3 && args[1] == L"--edittest") {
        editTestFile = args[2];
        openPath = args[2];
        g_autoConfirm = true;
        g_autoSavePath = widen(exeDir()) + L"\\_edittest_out.bin";
    }
    if (args.size() >= 3 && args[1] == L"--gaintest") {
        gainTestSnd = args[2];
        openPath = args[2];
        if (args.size() >= 4) gainTestBgm = args[3];
        if (args.size() >= 5) gainTestReplace = args[4];
        if (args.size() >= 6) gainTestAppend = args[5];
        g_autoConfirm = true;
        g_autoSavePath = widen(exeDir()) + L"\\_gaintest_out.bin";
    }
    if (args.size() >= 3 && args[1] == L"--resttest") {
        g_autoConfirm = true;
        restTestSnd = args[2];
        openPath = args[2];
        if (args.size() >= 4) restTestBgm = args[3];
    }
    if (args.size() >= 3 && args[1] == L"--v17test") { v17TestFile = args[2]; openPath = args[2]; if (args.size() >= 4) g_v17TestExtra = args[3]; }
    if (args.size() >= 3 && args[1] == L"--playtest") {
        playTestFile = args[2];
        if (args.size() >= 4) g_playTestBmp = args[3];
        openPath = args[2];
    }
    if (args.size() >= 4 && args[1] == L"--loudshot") { g_loudAutoShot = args[3]; openPath = args[2]; }
    if (args.size() >= 4 && args[1] == L"--snapshot") { g_snapAutoShot = args[3]; openPath = args[2]; }
    if (args.size() >= 7 && args[1] == L"--ablat") {
        abLatFile = args[2];
        abLatSeg = _wtoi(args[3].c_str());
        abLatIdx = _wtoi(args[4].c_str());
        abLatA = args[5];
        abLatB = args[6];
        if (args.size() >= 8) abLatMs = _wtoi(args[7].c_str());
        openPath = args[2];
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
    if (args.size() >= 3 && args[1] == L"--wavcheck") {
        ipsaudio::AudioClip clip;
        std::string werr;
        const bool ok = load_wav16(args[2], &clip, &werr);
        if (!ok) {
            std::printf("wavcheck     FAIL %s\n", werr.c_str());
            return 2;
        }
        double peak = 0.0;
        for (std::int16_t v : clip.pcm) {
            const double a = v < 0 ? -(double)v : (double)v;
            if (a > peak) peak = a;
        }
        std::printf("wavcheck     OK rate=%u ch=%u frames=%zu peak=%.0f\n", clip.rate,
                    clip.channels, clip.frames, peak);
        return 0;
    }
    if (args.size() >= 2 && args[1] == L"--foldertest") {
        const HRESULT hro = OleInitialize(nullptr);
        IFileOpenDialog* dlg = nullptr;
        const HRESULT hrc = CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                                             CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg));
        HRESULT hropt = E_FAIL, hrset = E_FAIL;
        DWORD opts = 0;
        if (SUCCEEDED(hrc) && dlg) {
            hropt = dlg->GetOptions(&opts);
            hrset = dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
                                    FOS_PATHMUSTEXIST);
            dlg->Release();
        }
        std::printf("oleinit     0x%08lx\n", (unsigned long)hro);
        std::printf("cocreate    0x%08lx\n", (unsigned long)hrc);
        std::printf("getoptions  0x%08lx\n", (unsigned long)hropt);
        std::printf("setoptions  0x%08lx\n", (unsigned long)hrset);
        const bool ok = SUCCEEDED(hrc) && SUCCEEDED(hrset);
        std::printf("folder_picker=%s\n", ok ? "OK" : "BROKEN");
        return ok ? 0 : 2;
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
    // Take the icon from our own resources (ICON group 101) so the title bar, the task bar
    // and Alt+Tab all use the application icon instead of the generic Windows one.
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(101), IMAGE_ICON, 0, 0,
                                 LR_DEFAULTSIZE | LR_SHARED | LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"IndexPSPAudioEditor", WS_OVERLAPPEDWINDOW,
                                60, 50, 1240, 700, nullptr, nullptr, inst, nullptr);
    // The task bar button is created from the window icon, not from the class icon, so set
    // both sizes explicitly once the window exists.
    if (wc.hIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)wc.hIcon);
    if (wc.hIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)wc.hIconSm);
    ShowWindow(hwnd, shotPath.empty() ? show : SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    bool openIsDir = false;
    if (!openPath.empty()) {
        const DWORD at = GetFileAttributesW(openPath.c_str());
        openIsDir = at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY);
    }
    if (openIsDir) {
        // A folder given on the command line (or via --uiprobe) opens the Other page.
        ipsaudio::OtherScan scan;
        std::string oerr;
        if (ipsaudio::other_scan(narrow(openPath), &scan, &oerr)) {
            g_other = scan;
            g_kind = KIND_OTHER;
            g_kind_other = KIND_OTHER;
            g_tab = 2;
            g_rows.clear();
            g_rows_other.clear();
            logf("gui: other scanned %zu file(s) from '%s'", g_other.entries.size(),
                 narrow(openPath).c_str());
            g_top_tab[2] = 0;
            g_sel_tab[2] = -1;
            layout(hwnd);
            applyKindLabels(hwnd);
            fillList();
        } else {
            logf("gui: other scan failed: %s", oerr.c_str());
        }
    } else if (!openPath.empty()) {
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
            g_tab = (kind == KIND_BGM) ? 1 : 0;
            if (g_tab == 0) {
                g_kind_snd = kind;
                g_applied_snd.clear();
            } else {
                g_kind_bgm = kind;
                g_applied_bgm.clear();
            }
            g_applied.clear();
            g_rows.clear();
            g_marks = ipsaudio::Marks();
            g_marks.load(kind == KIND_BGM ? g_bg.path() : g_ps.path);
            g_notes.load(kind == KIND_BGM ? g_bg.path() : g_ps.path);
            const BOOL bgm = (g_kind == KIND_BGM);
            if (bgm && !g_decoder.ok()) {
                g_decoder = ensureEmbeddedDecoder();
            }
            g_top_tab[g_tab] = 0;
            g_sel_tab[g_tab] = -1;
            layout(hwnd);
            applyKindLabels(hwnd);
            fillList();
            if (kind == KIND_SND) snd_capture_base();
            meter_reset();
        }
    }
    if (!gainTestSnd.empty()) {
        runGainProbe(hwnd, gainTestBgm, gainTestReplace, gainTestAppend);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!restTestSnd.empty()) {
        runRestProbe(hwnd, restTestBgm);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!editTestFile.empty()) {
        runEditProbe(hwnd);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!loudTestFile.empty()) {
        runLoudProbe(hwnd);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!snapTestFile.empty()) {
        runSnapProbe(hwnd);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!v17TestFile.empty()) {
        runV17Probe(hwnd);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!playTestFile.empty()) {
        runPlayProbe(hwnd);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!abLatFile.empty()) {
        runAbLatProbe(hwnd);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!g_loudAutoShot.empty()) {
        if (!g_rows.empty()) {
            selectRow(0);
            updateEditors(true);
        }
        if (openLoudnessDialog(hwnd)) gain_apply_all(hwnd);
        DestroyWindow(hwnd);
        return 0;
    }
    if (!g_snapAutoShot.empty()) {
        v16_mkdir(snap_dir());
        SnapStats autoStats;
        v16_write_file(snap_dir() + L"\\_autoshot.json",
                       v16_snapshot_json(&autoStats, L"_autoshot"));
        openSnapshotDialog(hwnd);
        DeleteFileW((snap_dir() + L"\\_autoshot.json").c_str());
        DestroyWindow(hwnd);
        return 0;
    }
    if (!loadShotPath.empty()) {
        g_loadShotPath = loadShotPath;
        runWithLoading(hwnd, L"SE_SYS_CMN_CURSOR.wav", true,
                       [&](ipsaudio::ProgressFn prog, void* ctx) {
                           for (int i = 0; i <= 100; i += 4) {
                               if (prog)
                                   prog(i,
                                        i < 16 ? (int)ipsaudio::PROG_RESAMPLE
                                               : (i < 84 ? (int)ipsaudio::PROG_ENCODE
                                                         : (int)ipsaudio::PROG_WRITE),
                                        ctx);
                               Sleep(12);
                               if (i == 48 && !g_loadShotPath.empty() && g_loadCtx &&
                                   g_loadCtx->wnd) {
                                   saveShot(g_loadCtx->wnd, g_loadShotPath.c_str());
                                   g_loadShotPath.clear();
                               }
                           }
                           if (prog) prog(100, (int)ipsaudio::PROG_WRITE, ctx);
                       });
        logf("loadshot: done");
        DestroyWindow(hwnd);
        return 0;
    }
    if (abTest) {
        for (int i = 0; i < (int)g_rows.size(); ++i) {
            if (g_rows[i].first == abTestSeg && g_rows[i].second == abTestIdx) {
                selectRow(i);
                break;
            }
        }
        g_abAutoA = abTestA;
        g_abAutoB = abTestB;
        const int row = selRow();
        const bool opened = openLoopDialog(hwnd, row);
        std::string err;
        int afterA = -1, afterB = -1, has = 0;
        std::wstring disp;
        if (g_kind == KIND_SND) {
            const Sample* sp = g_ps.find(abTestSeg, abTestIdx);
            if (sp) {
                has = sp->has_loop ? 1 : 0;
                afterA = (int)sp->loop_start_frame;
                afterB = (int)sp->loop_end_frame;
                disp = sp->has_loop ? fmt_time(sp->loop_start_sample(), snd_eff_rate(*sp)) : L"-";
            }
        } else if (g_kind == KIND_BGM) {
            const ipsaudio::BgmTrack* t = g_bg.track(abTestSeg);
            if (t) {
                has = t->has_smpl ? 1 : 0;
                afterA = t->has_smpl ? (int)t->music_loop_start() : -1;
                afterB = t->has_smpl ? (int)t->music_loop_end() : -1;
                disp = t->has_smpl ? fmt_time(t->music_loop_start(), t->rate) : L"-";
            }
        }
        const std::string out = exeDir() + "\\abtest.txt";
        _wfreopen(widen(out).c_str(), L"w", stdout);
        std::printf("abtest file=%s seg=%d idx=%d row=%d opened=%d has_loop=%d loop=[%d,%d] A=%s\n",
                    narrow(abTestFile).c_str(), abTestSeg, abTestIdx, row, opened ? 1 : 0, has,
                    afterA, afterB, ipsaudio::wide_to_utf8(disp).c_str());
        DestroyWindow(hwnd);
        return 0;
    }
    if (askLoopTest) {
        // Self test for the "repeat the loop" prompt: open it, let the timer
        // accept it, then report what would have been exported.
        const std::string probe = exeDir() + "\\askloop.txt";
        _wfreopen(widen(probe).c_str(), L"w", stdout);
        g_askAuto = true;
        int loops = -1;
        const bool ok = ask_loop_export(hwnd, &loops);
        std::printf("askloop ok=%d loops=%d pref_loop=[%s] pref_times=[%s]\n", ok ? 1 : 0, loops,
                    ipsaudio::pref_get(g_exePath.c_str(), "export_loop").c_str(),
                    ipsaudio::pref_get(g_exePath.c_str(), "export_loop_times").c_str());
        DestroyWindow(hwnd);
        return 0;
    }
    if (!rateProbeFile.empty()) {
        runRateProbe(hwnd);
        DestroyWindow(hwnd);
        return 0;
    }
    if (uiProbe) {
        // The GUI subsystem has no usable stdout when the parent redirects it, so
        // the probe writes its report next to the executable.
        const std::string probeOut = exeDir() + "\\uiprobe.txt";
        logf("uiprobe: report -> %s", probeOut.c_str());
        _wfreopen(widen(probeOut).c_str(), L"w", stdout);
        if (!g_rows.empty()) selectRow(0);
        UpdateWindow(hwnd);
        dumpUi(openPath.empty() ? L"" : openPath.c_str());
        DestroyWindow(hwnd);
        return 0;
    }
    if (!shotPath.empty()) {
        // Select a row (first by default, or --shotrow) so the note editor and the
        // transport show real content in the shot.
        if (!g_rows.empty()) {
            int sr = shotRow;
            if (sr < 0 || sr >= (int)g_rows.size()) sr = 0;
            selectRow(sr);
            updateEditors(true);
        }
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
