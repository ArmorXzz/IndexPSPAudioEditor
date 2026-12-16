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
#include <cstdlib>
#include <cstring>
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
void doAppend(HWND hwnd);
int selRow();
int rowHeight();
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
    const bool primary = (d->CtlID == 1002);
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
    round_box(d->hDC, r, (d->CtlID == 1002) ? 10 : 6, bg, border);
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

// WAV or AT3 depending on what the user picks for a BGM slot.
const wchar_t* filter_import() {
    static wchar_t buf[256];
    static bool done = false;
    if (!done) {
        const wchar_t* a = L"音频 / Audio";
        const wchar_t* w = T(ipsaudio::S_FILTER_WAV);
        _snwprintf(buf, 256, L"%ls\0*.wav;*.at3\0%ls\0*.wav\0AT3 (*.at3)\0*.at3\0", a, w);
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
        const int w = (col < (int)g_colW.size()) ? g_colW[col] : 80;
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

// Applies the rate dropdown / field to the selected PSPSND sample as a rate-only edit:
// "custom" resamples the sample's audio to the typed rate (then fills the list with the
// new rate and duration right away), "same as the original" drops a pending rate change.
// This is what makes the rate field work live and lets "Apply"/"Save" honour it without a
// WAV replacement.  Returns 1 when a rate edit was staged, 0 when nothing changed and -1
// when the typed value is invalid (a message box is shown only with show_error).
int applyRateField(HWND hwnd, bool show_error) {
    if (g_kind != KIND_SND || !g_rateModeCombo || !IsWindowVisible(g_rateModeCombo)) return 0;
    const int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) return 0;
    const int seg = g_rows[r].first, idx = g_rows[r].second;
    const Sample* sp = g_ps.find(seg, idx);
    if (!sp) return 0;
    const std::pair<int, int> key{seg, idx};
    const bool custom = SendMessageW(g_rateModeCombo, CB_GETCURSEL, 0, 0) == 1;
    const bool has_override = g_ps.over_rate.find(key) != g_ps.over_rate.end();
    std::uint32_t want = sp->rate;
    if (custom) {
        std::wstring rerr;
        if (!read_rate_mode(&want, &rerr)) {
            if (show_error)
                MessageBoxW(hwnd, rerr.c_str(), T(ipsaudio::S_RATE), MB_ICONINFORMATION);
            return -1;
        }
        if (!want) return 0;
        if (want == snd_eff_rate(*sp)) return 0;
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
        g_rateBusy = false;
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
    doStop();
    // Remember where this page was scrolled to before leaving it.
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
    g_tab = tab;
    g_kind = (tab == 0) ? g_kind_snd : (tab == 1 ? g_kind_bgm : g_kind_other);
    g_rows = (tab == 0) ? g_rows_snd : (tab == 1 ? g_rows_bgm : g_rows_other);
    g_applied = (tab == 0) ? g_applied_snd : (tab == 1 ? g_applied_bgm : g_applied_other);
    g_marks = ipsaudio::Marks();
    g_notes = Notes();
    const std::string p = current_path();
    if (!p.empty()) {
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
    if (g_kind == KIND_BGM) {
        g_bg.unstage(key.first);
    } else if (g_kind == KIND_SND) {
        g_ps.unstage(key.first, key.second);
    }
    g_applied.erase(key);
    fillList(ListView_GetTopIndex(g_list), selRow());
    std::wstring what = std::to_wstring(key.first);
    if (g_kind == KIND_SND) what += L" #" + std::to_wstring(key.second);
    wchar_t st[300];
    swprintf(st, 300, T(ipsaudio::S_ST_REVERTED), what.c_str());
    setStatus(st);
    logf("gui: revert row %d", row);
}

// Reads the two loop editors.  Returns true when both parse and B >= A.
bool read_loop_edits(std::uint32_t rate, std::size_t* a, std::size_t* b) {
    wchar_t sa[64] = L"", sb[64] = L"";
    if (g_loopStartEdit) GetWindowTextW(g_loopStartEdit, sa, 64);
    if (g_loopEndEdit) GetWindowTextW(g_loopEndEdit, sb, 64);
    if (!sa[0] || !sb[0]) return false;
    std::uint32_t va = 0, vb = 0;
    if (!parse_span(sa, rate, &va) || !parse_span(sb, rate, &vb)) return false;
    if (vb < va) {
        const std::uint32_t t = va;
        va = vb;
        vb = t;
    }
    *a = va;
    *b = vb;
    return true;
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
        MoveWindow(g_loopChk, seekX + 326, chkY, 280, rowHeight(), TRUE);
    // The loop info line ("intro 0.234 s / 10320 samples - loop length ...") is
    // long, so it owns a full-width row under the two check boxes.
    if (g_loopInfo && IsWindowVisible(g_loopInfo)) {
        const int infoY = chkY + rowHeight() + 6;
        MoveWindow(g_loopInfo, seekX, infoY, seekRight - seekX, rowHeight(), TRUE);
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
        MoveWindow(g_loopStartLabel, x, row3 + 4, 76, rowHeight(), TRUE);
        x += 78;
        MoveWindow(g_loopStartEdit, x, row3, 92, editH, TRUE);
        x += 92 + gap;
        MoveWindow(g_loopEndLabel, x, row3 + 4, 76, rowHeight(), TRUE);
        x += 78;
        MoveWindow(g_loopEndEdit, x, row3, 92, editH, TRUE);
        x += 92 + gap;
        MoveWindow(GetDlgItem(hwnd, 1025), x, row3, 96, editH, TRUE);
        x += 96 + 14;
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
    MoveWindow(g_hint, pad, hintY, rc.right - 2 * pad, rowHeight(), TRUE);
    const int top = hintY + rowHeight() + 6;
    const int statusH = rowHeight() + 8;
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
    BROWSEINFOW bi{};
    bi.hwndOwner = owner;
    bi.lpszTitle = T(ipsaudio::S_OPEN_FOLDER);
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_USENEWUI;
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
    closeCurrent();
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
    logf("gui: opened kind=%d notes=%zu", (int)kind, g_notes.size());

    const BOOL bgm = (g_kind == KIND_BGM);
    if (bgm && !g_decoder.ok()) {
        g_decoder = Psbgm::find_decoder(exeDir(), ipsaudio::pref_get(g_exePath.c_str(), "decoder"));
    }
    ipsaudio::ui_font_apply(hwnd);
    applyKindLabels(hwnd);
    layout(hwnd);
    g_top_tab[g_tab] = 0;
    g_sel_tab[g_tab] = -1;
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
    const int cardH = compact ? 84 : (rowHeight() * 4 + 68);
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

// Pushes the A/B marks picked on the seek bar into the loop editors.
void pushLoopEdgesToEdits() {
    const std::uint32_t rate = g_seekRate ? g_seekRate : 44100;
    if (g_hasA) {
        const std::wstring a = fmt_time((std::uint32_t)g_loopA, rate);
        SetWindowTextW(g_loopStartEdit, a.c_str());
    }
    if (g_hasB) {
        const std::wstring b = fmt_time((std::uint32_t)g_loopB, rate);
        SetWindowTextW(g_loopEndEdit, b.c_str());
    }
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
        if (g_loopPlay) {
            std::size_t ea = 0, eb = 0;
            if (read_loop_edits(t->rate, &ea, &eb) && eb < clip.frames) {
                // Preview the points currently typed in, even before saving them.
                clip.loop = true;
                clip.loop_begin = ea;
                clip.loop_end = eb + 1;
            } else if (t->has_smpl) {
                clip.loop = true;
                clip.loop_begin = t->music_loop_start();
                clip.loop_end = (size_t)t->music_loop_end() + 1;
            }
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
        if (e.direct_wav) {
            ok = ipsaudio::other_export(e, narrow(g_playFile), &err);
        } else {
            const ipsaudio::Psbgm::Decoder dec = ensureDecoder(hwnd, true);
            if (!dec.ok()) return;
            ok = ipsaudio::other_decode(e, dec, narrow(g_playFile), &err);
        }
        if (!ok) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_BGMFAIL), MB_ICONERROR);
            return;
        }
        if (!load_wav16(g_playFile, &clip, &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_BGMFAIL), MB_ICONERROR);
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
    clip.rate = s->rate;
    clip.channels = 1;
    clip.frames = pcm.size();
    if (g_loopPlay) {
        std::size_t ea = 0, eb = 0;
        if (read_loop_edits(s->rate, &ea, &eb) && eb < clip.frames) {
            clip.loop = true;
            clip.loop_begin = ea;
            clip.loop_end = eb + 1;
        } else if (s->has_loop) {
            clip.loop = true;
            clip.loop_begin = s->loop_start_sample();
            clip.loop_end = (size_t)s->loop_end_sample() + 1;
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
    swprintf(st, 300, T(ipsaudio::S_ST_PLAYING), s->seg, s->index, s->rate,
             s->rate ? (double)pcm.size() / s->rate : 0.0);
    setStatus(st);
}


void doStop() {
    ipsaudio::ao_stop();
    g_seekPos = 0;
    g_seekWasPlaying = false;
    updateTimeLabel();
    updatePlayButton();
    if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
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
    if (IsWindow(dlg)) DestroyWindow(dlg);
    EnableWindow(parent, TRUE);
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
    if (!GetSaveFileNameW(&ofn)) return;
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
        if (!GetSaveFileNameW(&ofn)) return;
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
        if (!GetSaveFileNameW(&ofn)) return;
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
    if (!GetSaveFileNameW(&ofn)) return;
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
        ofn.lpstrFilter = filter_import();
        ofn.lpstrFile = file;
        ofn.nMaxFile = MAX_PATH;
        if (!GetOpenFileNameW(&ofn)) return;
        const int idx = g_rows[r].first;
        const ipsaudio::BgmTrack* before = g_bg.track(idx);
        const size_t old_size = before ? before->size : 0;
        const std::wstring picked(file);
        if (ends_with_ci(picked, L".wav")) {
            // A plain WAV has to be resampled to the track rate and encoded with
            // at3tool, because ATRAC3+ has no free encoder.
            const ipsaudio::Psbgm::Decoder enc = ensureEncoder(hwnd, true);
            if (!enc.ok()) return;
            const std::uint32_t rate = before && before->rate ? before->rate : 44100;
            std::int64_t ls = -1, le = -1;
            std::uint32_t tmp = 0;
            wchar_t buf[64] = L"";
            GetWindowTextW(g_loopStartEdit, buf, 64);
            if (parse_span(buf, rate, &tmp)) ls = (std::int64_t)tmp;
            GetWindowTextW(g_loopEndEdit, buf, 64);
            if (parse_span(buf, rate, &tmp)) le = (std::int64_t)tmp;
            if (!g_bg.replace_from_wav(idx, narrow(picked), enc.path, ls, le, &err)) {
                MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
                return;
            }
            fillList(ListView_GetTopIndex(g_list), r);
            const ipsaudio::BgmTrack* after2 = g_bg.track(idx);
            wchar_t st2[600];
            swprintf(st2, 600, T(ipsaudio::S_ST_BGM_ENCODED),
                     after2 ? after2->total_samples : 0u, after2 ? after2->size : (size_t)0);
            setStatus(st2);
            return;
        }
        if (!g_bg.replace(idx, narrow(file), &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
            return;
        }
        fillList(ListView_GetTopIndex(g_list), r);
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
    std::uint32_t custom_rate = 0;
    std::wstring rerr;
    if (!read_rate_mode(&custom_rate, &rerr)) {
        MessageBoxW(hwnd, rerr.c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
        return;
    }
    ipsaudio::StageInfo si;
    if (!g_ps.stage_wav(g_rows[r].first, g_rows[r].second, narrow(file), &si, &err, false,
                        custom_rate)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_REPLACEFAIL), MB_ICONERROR);
        return;
    }
    fillList(ListView_GetTopIndex(g_list), r);
    wchar_t st[700];
    swprintf(st, 700, T(ipsaudio::S_ST_STAGED_ONE), g_rows[r].first, g_rows[r].second, si.src_rate,
             si.src_channels, si.src_bits, si.dst_rate, si.src_frames, si.dst_frames, si.raw_bytes,
             si.old_bytes);
    setStatus(st);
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
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_wav();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = T(ipsaudio::S_APPEND);
    if (!GetOpenFileNameW(&ofn)) return;

    std::uint32_t rate = 0;
    if (g_kind == KIND_SND) {
        // "Same as original" has no meaning for a brand new entry, so that mode keeps
        // the WAV's own rate (rate = 0) and "custom" resamples to the typed rate.
        std::wstring rerr;
        if (!read_rate_mode(&rate, &rerr)) {
            MessageBoxW(hwnd, rerr.c_str(), T(ipsaudio::S_TITLE_APPENDFAIL), MB_ICONERROR);
            return;
        }
    } else if (g_rateEdit) {
        wchar_t rb[32] = L"";
        GetWindowTextW(g_rateEdit, rb, 32);
        const long v = _wtol(rb);
        if (v > 0) rate = (std::uint32_t)v;
    }

    std::string err;
    if (g_kind == KIND_BGM) {
        const ipsaudio::Psbgm::Decoder enc = ensureEncoder(hwnd, true);
        if (!enc.ok()) return;
        std::int64_t ls = -1, le = -1;
        if (rate) {
            std::size_t a = 0, b = 0;
            if (read_loop_edits(rate, &a, &b)) {
                ls = (std::int64_t)a;
                le = (std::int64_t)b;
            }
        }
        if (!g_bg.append_track(narrow(file), rate, ls, le, enc.path, &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_APPENDFAIL), MB_ICONERROR);
            return;
        }
        const int idx = g_bg.count() - 1;
        const ipsaudio::BgmTrack* t = g_bg.track(idx);
        flushNote();
        fillList(ListView_GetTopIndex(g_list), r);
        wchar_t st[300];
        swprintf(st, 300, T(ipsaudio::S_ST_APPENDED), idx, 0, t ? t->rate : 0u,
                 t ? t->size : (size_t)0);
        setStatus(st);
        return;
    }

    const int seg = g_rows[r].first;
    std::int64_t ls = -1, le = -1;
    if (rate) {
        std::size_t a = 0, b = 0;
        if (read_loop_edits(rate, &a, &b)) {
            ls = (std::int64_t)a;
            le = (std::int64_t)b;
        }
    }
    if (!g_ps.append_sample(seg, narrow(file), rate, ls, le, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsaudio::S_TITLE_APPENDFAIL), MB_ICONERROR);
        return;
    }
    int newIdx = 0;
    const ipsaudio::Section sec = g_ps.section(seg);
    if (!sec.samples.empty()) newIdx = (int)sec.samples.size() - 1;
    fillList(ListView_GetTopIndex(g_list), r);
    wchar_t st[300];
    const ipsaudio::Sample* sp = nullptr;
    if (newIdx >= 0 && newIdx < (int)sec.samples.size()) sp = &sec.samples[(size_t)newIdx];
    swprintf(st, 300, T(ipsaudio::S_ST_APPENDED), seg, newIdx, sp ? sp->rate : 0u,
             sp ? sp->size : (size_t)0);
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
    fillList(ListView_GetTopIndex(g_list), selRow());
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
        fillList(ListView_GetTopIndex(g_list), r);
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
        fillList(ListView_GetTopIndex(g_list), r);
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
    fillList(ListView_GetTopIndex(g_list), r);
    wchar_t st[300];
    const std::wstring s1 = fmt_time(ps, s->rate);
    const std::wstring s2 = fmt_time(pe, s->rate);
    swprintf(st, 300, T(ipsaudio::S_ST_LOOP_TIME), s1.c_str(), s2.c_str());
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
    wchar_t done[700];
    swprintf(done, 700, T(ipsaudio::S_EXPORT_DONE_BIN), file, bytes);
    MessageBoxW(hwnd, done, T(ipsaudio::S_EXPORT_DONE_TITLE), MB_ICONINFORMATION);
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
    g_applied.clear();
    fillList(ListView_GetTopIndex(g_list), selRow());
    wchar_t st[256];
    swprintf(st, 256, T(ipsaudio::S_ST_DISCARDED), (int)n);
    setStatus(st);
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
    label(1014, ipsaudio::S_APPEND);
    label(1021, ipsaudio::S_NOTE_SAVE);
    label(1025, ipsaudio::S_LOOP_SAVE);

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
        SetWindowTextW(g_loopModeChk, T(ipsaudio::S_LOOP_MODE));
        ShowWindow(g_loopModeChk, containers ? SW_SHOW : SW_HIDE);
    }
    for (HWND w : {g_noteLabel, g_noteEdit, GetDlgItem(hwnd, 1021), g_loopInfo,
                   GetDlgItem(hwnd, 1025), g_loopStartLabel, g_loopEndLabel,
                   g_loopStartEdit, g_loopEndEdit}) {
        if (w) ShowWindow(w, containers ? SW_SHOW : SW_HIDE);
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
            makeButton(hwnd, 1025, T(ipsaudio::S_LOOP_SAVE));
            for (HWND w : {g_loopStartLabel, g_loopEndLabel, g_loopStartEdit, g_loopEndEdit,
                           GetDlgItem(hwnd, 1025)}) {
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
                        applyRateField(hwnd, false);
                    return 0;
                }
                if (HIWORD(wp) == EN_KILLFOCUS && !g_rateBusy && g_kind == KIND_SND) {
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
                case 1003:
                    doStop();
                    g_seekPos = 0;
                    updateTimeLabel();
                    if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
                    break;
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
                if (ipsaudio::ao_playing()) {
                    const std::uint32_t pos = ipsaudio::ao_position();
                    if (pos != g_seekPos) {
                        g_seekPos = pos;
                        updateTimeLabel();
                        if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
                    }
                    g_seekWasPlaying = true;
                } else if (g_seekWasPlaying) {
                    g_seekWasPlaying = false;
                    g_seekPos = 0;
                    updateTimeLabel();
                    updatePlayButton();
                    if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
                }
                return 0;
            }
            break;
        case WM_APP + 10: {
            const std::uint32_t rate = g_seekRate ? g_seekRate : 44100;
            if (wp == 1) {
                const std::uint32_t frame = (std::uint32_t)lp;
                ipsaudio::ao_seek(frame);
                g_seekPos = frame;
                updateTimeLabel();
                if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
            } else if (wp == 2) {
                g_hasA = true;
                g_hasB = false;
                pushLoopEdgesToEdits();
                wchar_t st[256];
                swprintf(st, 256, T(ipsaudio::S_ST_LOOP_A), fmt_time((std::uint32_t)g_loopA, rate).c_str());
                setStatus(st);
                if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
            } else if (wp == 4) {
                // Arrow keys on the seek bar nudge the last loop edge by frames.
                if (!g_hasA) return 0;
                long long v = (long long)(g_hasB ? g_loopB : g_loopA) + (long long)lp;
                const long long lim = (long long)g_seekTotal;
                if (v < 0) v = 0;
                if (lim > 0 && v >= lim) v = lim - 1;
                if (g_hasB)
                    g_loopB = (std::size_t)v;
                else
                    g_loopA = (std::size_t)v;
                if (g_hasB && g_loopB < g_loopA) {
                    const std::size_t t = g_loopA;
                    g_loopA = g_loopB;
                    g_loopB = t;
                }
                pushLoopEdgesToEdits();
                wchar_t st[256];
                swprintf(st, 256, T(ipsaudio::S_ST_LOOP_B),
                         fmt_time((std::uint32_t)g_loopA, rate).c_str(),
                         fmt_time((std::uint32_t)g_loopB, rate).c_str());
                setStatus(st);
                if (g_seek) InvalidateRect(g_seek, nullptr, FALSE);
            } else if (wp == 3) {
                g_hasB = true;
                pushLoopEdgesToEdits();
                wchar_t st[256];
                swprintf(st, 256, T(ipsaudio::S_ST_LOOP_B), fmt_time((std::uint32_t)g_loopA, rate).c_str(),
                         fmt_time((std::uint32_t)g_loopB, rate).c_str());
                setStatus(st);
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
    std::wstring openPath;
    std::wstring rateProbeFile;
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
        }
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
