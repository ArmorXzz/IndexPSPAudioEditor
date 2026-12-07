// IndexPSPSNDEditor - classic Win32 GUI (PSPSND viewer/editor) with runtime i18n.
//
// Editing model: replacing a sample never touches the container immediately.  The WAV
// is converted (mono 16-bit, resampled to the original rate) and encoded to PS-ADPCM,
// and the raw bytes are staged in memory.  A single "Apply and save" then rewrites the
// whole file and rebuilds the container index once, so no earlier edit can be broken by
// a later one and no partially-updated file is ever left on disk.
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

#include <string>
#include <vector>

#include "i18n.hpp"
#include "log.hpp"
#include "pspsnd.hpp"
#include "ui_font.hpp"

using ipsnd::Lang;
using ipsnd::Pspsnd;
using ipsnd::Sample;
using ipsnd::S_COL_BYTES;
using ipsnd::S_COL_DUR;
using ipsnd::S_COL_IDX;
using ipsnd::S_COL_ORD;
using ipsnd::S_COL_RATE;
using ipsnd::S_COL_SEG;
using ipsnd::S_COL_STATE;
using ipsnd::T;
using ipsnd::log_init;
using ipsnd::log_path;
using ipsnd::logf;

namespace {

HWND g_hwnd = nullptr;
HWND g_list = nullptr;
HWND g_status = nullptr;
HWND g_hint = nullptr;
HWND g_langBox = nullptr;
Pspsnd g_ps;
std::vector<std::pair<int, int>> g_rows;  // (seg, index)
std::vector<char> g_playBuf;              // must stay alive while playing
std::string g_exePath;

const int kLangComboId = 1009;
const int kNumCols = 7;
const int kColWidths[kNumCols] = {52, 58, 50, 92, 86, 76, 40};

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

void setStatus(const wchar_t* text) { SetWindowTextW(g_status, text); }

// "All files\0*.*\0PSPSND\0*.BIN;...\0\0"
const wchar_t* filter_all() {
    static wchar_t buf[512];
    swprintf(buf, 512, L"%ls\0*.*\0%ls\0*.BIN;*.PSPSND;*.SND;*.bin\0\0", T(ipsnd::S_FILTER_ALL),
             T(ipsnd::S_FILTER_PSPSND));
    return buf;
}
const wchar_t* filter_wav() {
    static wchar_t buf[128];
    swprintf(buf, 128, L"%ls\0*.wav\0\0", T(ipsnd::S_FILTER_WAV));
    return buf;
}
const wchar_t* filter_bin() {
    static wchar_t buf[192];
    swprintf(buf, 192, L"%ls\0*.BIN\0\0", T(ipsnd::S_FILTER_BIN));
    return buf;
}

void setColumnText(int i, const wchar_t* text, int width) {
    LVCOLUMNW c{};
    c.mask = LVCF_TEXT | LVCF_WIDTH;
    c.pszText = (LPWSTR)text;
    c.cx = width;
    SendMessageW(g_list, LVM_SETCOLUMNW, (WPARAM)i, (LPARAM)&c);
}


void fillList() {
    ListView_DeleteAllItems(g_list);
    g_rows.clear();
    if (g_ps.sections.empty()) {
        setStatus(T(ipsnd::S_NOFILE));
        return;
    }
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    int row = 0;
    for (const auto& sec : g_ps.sections) {
        for (const auto& s : sec.samples) {
            bool st = g_ps.staged(s.seg, s.index);
            std::wstring ord = std::to_wstring(row + 1);
            if (st) ord = L"*" + ord;
            std::wstring seg = std::to_wstring(s.seg);
            std::wstring idx = std::to_wstring(s.index);
            std::wstring rate = std::to_wstring(s.rate);
            std::wstring bytes = std::to_wstring(s.size);
            double dur = s.rate ? (s.size / 16.0) * 28.0 / s.rate : 0.0;
            wchar_t dbuf[32];
            swprintf(dbuf, 32, L"%.2f", dur);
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
            if (st) ListView_SetItemText(g_list, i, 6, (LPWSTR)T(ipsnd::S_ST_MARK));
            g_rows.emplace_back(s.seg, s.index);
            ++row;
        }
    }
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);

    wchar_t hint[600];
    swprintf(hint, 600, T(ipsnd::S_ST_HINT), widen(g_ps.path).c_str(),
             g_ps.raw ? T(ipsnd::S_ST_HINT_RAW) : L"", (int)g_ps.sections.size(), (int)g_rows.size());
    SetWindowTextW(g_hint, hint);
    auto rep = g_ps.check();
    wchar_t st[300];
    swprintf(st, 300, T(ipsnd::S_ST_MAIN), (int)rep.sections, (int)rep.samples,
             (int)rep.problems.size());
    if (g_ps.pending()) {
        wchar_t extra[256];
        swprintf(extra, 256, T(ipsnd::S_ST_STAGED), (int)g_ps.pending());
        std::wstring both = std::wstring(st) + L"    " + extra;
        setStatus(both.c_str());
    } else {
        setStatus(st);
    }
}

int rowHeight() { return ipsnd::ui_font_height() + 10; }

void layout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int pad = 10, gap = 4;
    const int btnH = rowHeight() + 8;
    const int btnW = 112;
    int bx = pad;
    for (HWND b : {GetDlgItem(hwnd, 1001), GetDlgItem(hwnd, 1002), GetDlgItem(hwnd, 1003),
                   GetDlgItem(hwnd, 1004), GetDlgItem(hwnd, 1005), GetDlgItem(hwnd, 1010),
                   GetDlgItem(hwnd, 1011), GetDlgItem(hwnd, 1008)}) {
        if (!b) continue;
        MoveWindow(b, bx, pad, btnW, btnH, TRUE);
        bx += btnW + gap;
    }
    MoveWindow(g_langBox, rc.right - pad - 124, pad + 3, 124, 220, TRUE);
    int row2 = pad + btnH + 6;
    MoveWindow(g_hint, pad, row2 + 2, rc.right - 2 * pad, rowHeight(), TRUE);
    int top = row2 + rowHeight() + 8;
    int statusH = rowHeight() + 8;
    MoveWindow(g_list, pad, top, rc.right - 2 * pad, rc.bottom - top - statusH - 2, TRUE);
    MoveWindow(g_status, 0, rc.bottom - statusH, rc.right, statusH, TRUE);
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
    if (g_ps.pending()) {
        wchar_t q[256];
        swprintf(q, 256, T(ipsnd::S_CONFIRM_DISCARD), (int)g_ps.pending());
        if (MessageBoxW(hwnd, q, T(ipsnd::S_TITLE_CONFIRM), MB_ICONWARNING | MB_YESNO) != IDYES)
            return;
    }
    std::string err;
    logf("gui: open request '%s'", narrow(file).c_str());
    if (!g_ps.load(narrow(file), &err)) {
        std::wstring msg = widen(err) + T(ipsnd::S_LABEL_LOG) + widen(log_path());
        logf("gui: open failed: %s", err.c_str());
        MessageBoxW(hwnd, msg.c_str(), T(ipsnd::S_TITLE_OPENFAIL), MB_ICONERROR);
        return;
    }
    g_ps.clear_pending();
    size_t n = 0;
    for (auto& s : g_ps.sections) n += s.samples.size();
    logf("gui: opened, sections=%zu samples=%zu raw=%d", g_ps.sections.size(), n, (int)g_ps.raw);
    fillList();
    wchar_t st[256];
    swprintf(st, 256, T(ipsnd::S_ST_READY), g_ps.data.size());
    setStatus(st);
}

int selRow() { return ListView_GetNextItem(g_list, -1, LVNI_SELECTED); }

void doPlay(HWND hwnd) {
    int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) {
        MessageBoxW(hwnd, T(ipsnd::S_SELECT_FIRST), T(ipsnd::S_TIP), MB_ICONINFORMATION);
        return;
    }
    const Sample* s = g_ps.find(g_rows[r].first, g_rows[r].second);
    if (!s) return;
    std::vector<uint8_t> frames;
    if (g_ps.staged(s->seg, s->index)) {
        frames = g_ps.over[{s->seg, s->index}];   // preview what is staged, not the old audio
    } else {
        frames = g_ps.frames(*s);
    }
    auto pcm = Pspsnd::decode(frames.data(), frames.size());
    auto wav = Pspsnd::wav_bytes(pcm, s->rate);
    g_playBuf.assign(wav.begin(), wav.end());
    PlaySoundW((LPCWSTR)g_playBuf.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    wchar_t st[256];
    swprintf(st, 256, T(ipsnd::S_ST_PLAYING), s->seg, s->index, s->rate,
             s->rate ? (double)pcm.size() / s->rate : 0.0);
    setStatus(st);
}

void doStop() { PlaySoundW(nullptr, nullptr, 0); }

void doExport(HWND hwnd) {
    int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) {
        MessageBoxW(hwnd, T(ipsnd::S_SELECT_FIRST), T(ipsnd::S_TIP), MB_ICONINFORMATION);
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
    std::string err;
    size_t ns = 0;
    if (!g_ps.extract_wav(g_rows[r].first, g_rows[r].second, narrow(file), &ns, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsnd::S_TITLE_EXPORTFAIL), MB_ICONERROR);
        return;
    }
    wchar_t st[512];
    swprintf(st, 512, T(ipsnd::S_ST_EXPORTED), ns, file);
    setStatus(st);
}

// Stage one replacement: WAV -> mono 16-bit -> original rate -> PS-ADPCM, kept in memory.
void doReplace(HWND hwnd) {
    int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) {
        MessageBoxW(hwnd, T(ipsnd::S_SELECT_FIRST), T(ipsnd::S_TIP), MB_ICONINFORMATION);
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
    std::string err;
    ipsnd::StageInfo si;
    if (!g_ps.stage_wav(g_rows[r].first, g_rows[r].second, narrow(file), &si, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsnd::S_TITLE_REPLACEFAIL), MB_ICONERROR);
        return;
    }
    fillList();
    wchar_t st[700];
    swprintf(st, 700, T(ipsnd::S_ST_STAGED_ONE), g_rows[r].first, g_rows[r].second, si.src_rate,
             si.src_channels, si.src_bits, si.dst_rate, si.src_frames, si.dst_frames, si.raw_bytes,
             si.old_bytes);
    setStatus(st);
}

// Everything staged so far is written in one pass: rebuild index -> write -> reload.
void doApply(HWND hwnd) {
    if (g_ps.sections.empty()) return;
    if (!g_ps.pending()) {
        MessageBoxW(hwnd, T(ipsnd::S_ERR_NOPENDING), T(ipsnd::S_TIP), MB_ICONINFORMATION);
        return;
    }
    wchar_t file[MAX_PATH] = L"PSPSND_mod.BIN";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_bin();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"BIN";
    if (!GetSaveFileNameW(&ofn)) return;
    size_t n = g_ps.pending();
    size_t bytes = 0;
    std::string err;
    PlaySoundW(nullptr, nullptr, 0);
    if (!g_ps.commit(narrow(file), &bytes, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsnd::S_TITLE_APPLYFAIL), MB_ICONERROR);
        fillList();
        return;
    }
    fillList();
    wchar_t st[600];
    swprintf(st, 600, T(ipsnd::S_ST_APPLIED), (int)n, file, bytes);
    setStatus(st);
}

void doRevert(HWND hwnd) {
    size_t n = g_ps.pending();
    if (!n) {
        MessageBoxW(hwnd, T(ipsnd::S_ERR_NOPENDING), T(ipsnd::S_TIP), MB_ICONINFORMATION);
        return;
    }
    wchar_t q[256];
    swprintf(q, 256, T(ipsnd::S_CONFIRM_DISCARD), (int)n);
    if (MessageBoxW(hwnd, q, T(ipsnd::S_TITLE_CONFIRM), MB_ICONWARNING | MB_YESNO) != IDYES) return;
    g_ps.clear_pending();
    fillList();
    wchar_t st[256];
    swprintf(st, 256, T(ipsnd::S_ST_DISCARDED), (int)n);
    setStatus(st);
}

HWND makeButton(HWND hwnd, int id, const wchar_t* text) {
    return CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
                           hwnd, (HMENU)(INT_PTR)id, nullptr, nullptr);
}

void applyLang(HWND hwnd) {
    ipsnd::ui_font_refresh();
    SetWindowTextW(GetDlgItem(hwnd, 1001), T(ipsnd::S_OPEN));
    SetWindowTextW(GetDlgItem(hwnd, 1002), T(ipsnd::S_PLAY));
    SetWindowTextW(GetDlgItem(hwnd, 1003), T(ipsnd::S_STOP));
    SetWindowTextW(GetDlgItem(hwnd, 1004), T(ipsnd::S_EXPORT));
    SetWindowTextW(GetDlgItem(hwnd, 1005), T(ipsnd::S_REPLACE));
    SetWindowTextW(GetDlgItem(hwnd, 1010), T(ipsnd::S_APPLY));
    SetWindowTextW(GetDlgItem(hwnd, 1011), T(ipsnd::S_REVERT));
    SetWindowTextW(GetDlgItem(hwnd, 1008), T(ipsnd::S_LOG));
    setColumnText(0, T(S_COL_ORD), kColWidths[0]);
    setColumnText(1, T(S_COL_SEG), kColWidths[1]);
    setColumnText(2, T(S_COL_IDX), kColWidths[2]);
    setColumnText(3, T(S_COL_RATE), kColWidths[3]);
    setColumnText(4, T(S_COL_BYTES), kColWidths[4]);
    setColumnText(5, T(S_COL_DUR), kColWidths[5]);
    setColumnText(6, T(S_COL_STATE), kColWidths[6]);
    ipsnd::ui_font_apply(hwnd);
    layout(hwnd);
    if (g_ps.sections.empty()) {
        setStatus(T(ipsnd::S_NOFILE));
    } else {
        fillList();
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_hwnd = hwnd;
            makeButton(hwnd, 1001, T(ipsnd::S_OPEN));
            makeButton(hwnd, 1002, T(ipsnd::S_PLAY));
            makeButton(hwnd, 1003, T(ipsnd::S_STOP));
            makeButton(hwnd, 1004, T(ipsnd::S_EXPORT));
            makeButton(hwnd, 1005, T(ipsnd::S_REPLACE));
            makeButton(hwnd, 1010, T(ipsnd::S_APPLY));
            makeButton(hwnd, 1011, T(ipsnd::S_REVERT));
            makeButton(hwnd, 1008, T(ipsnd::S_LOG));
            g_langBox = CreateWindowExW(0, L"COMBOBOX", L"",
                                        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL, 0, 0, 0,
                                        0, hwnd, (HMENU)(INT_PTR)kLangComboId, nullptr, nullptr);
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"简体中文");
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"English");
            SendMessageW(g_langBox, CB_ADDSTRING, 0, (LPARAM)L"日本語");
            SendMessageW(g_langBox, CB_SETCURSEL, (WPARAM)ipsnd::get_lang(), 0);
            g_hint = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0,
                                     hwnd, nullptr, nullptr, nullptr);
            g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                     WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 0, 0, 0, 0,
                                     hwnd, nullptr, nullptr, nullptr);
            ListView_SetExtendedListViewStyle(
                g_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
            const wchar_t* cols[kNumCols] = {T(S_COL_ORD),  T(S_COL_SEG),   T(S_COL_IDX),
                                             T(S_COL_RATE), T(S_COL_BYTES), T(S_COL_DUR),
                                             T(S_COL_STATE)};
            for (int i = 0; i < kNumCols; ++i) {
                LVCOLUMNW c{};
                c.mask = LVCF_TEXT | LVCF_WIDTH;
                c.pszText = (LPWSTR)cols[i];
                c.cx = kColWidths[i];
                ListView_InsertColumn(g_list, i, &c);
            }
            g_status = CreateWindowExW(0, STATUSCLASSNAMEW, T(ipsnd::S_NOFILE), WS_CHILD | WS_VISIBLE,
                                       0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
            ipsnd::ui_font_apply(hwnd);
            layout(hwnd);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* mm = (MINMAXINFO*)lp;
            mm->ptMinTrackSize.x = 1120;
            mm->ptMinTrackSize.y = 420;
            return 0;
        }
        case WM_SIZE:
            layout(hwnd);
            return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == kLangComboId && HIWORD(wp) == CBN_SELCHANGE) {
                LRESULT sel = SendMessageW(g_langBox, CB_GETCURSEL, 0, 0);
                if (sel >= 0 && sel <= 2) {
                    ipsnd::set_lang((Lang)sel);
                    ipsnd::save_pref(g_exePath.c_str());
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
                case 1005: doReplace(hwnd); break;
                case 1010: doApply(hwnd); break;
                case 1011: doRevert(hwnd); break;
                case 1008: {
                    std::wstring lp2 = widen(log_path());
                    logf("gui: user opened the log");
                    ShellExecuteW(nullptr, L"open", lp2.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    break;
                }
            }
            return 0;
        case WM_NOTIFY: {
            auto* nm = (LPNMHDR)lp;
            if (nm->idFrom == 0 && nm->code == NM_DBLCLK) doPlay(hwnd);
            return 0;
        }
        case WM_DESTROY:
            PlaySoundW(nullptr, nullptr, 0);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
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
        log_init(exe);
        ipsnd::load_pref(exe);
        ipsnd::ui_font_init(exe);
        logf("gui: start, argv=%ls", GetCommandLineW());
        logf("gui: language=%d face=%ls", (int)ipsnd::get_lang(), ipsnd::ui_font_face_name());
    }
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    std::vector<std::wstring> args;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 0; i < argc; ++i) args.push_back(argv[i]);
        LocalFree(argv);
    }
    std::wstring shotPath;
    std::wstring openPath;
    bool fontcheck = false;
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == L"--fontcheck") fontcheck = true;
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
            ipsnd::set_lang((Lang)li);
            ipsnd::ui_font_refresh();
            HFONT f = ipsnd::ui_font();
            int w = f ? measure(f, probe) : -1;
            HDC dc = CreateCompatibleDC(nullptr);
            HGDIOBJ old = f ? SelectObject(dc, f) : nullptr;
            wchar_t got[64] = L"";
            GetTextFaceW(dc, 64, got);
            if (f) SelectObject(dc, old);
            DeleteDC(dc);
            std::printf("lang=%d face=%ls height=%d width=%d oppo=%d\n", li, got,
                        ipsnd::ui_font_height(), w, (int)ipsnd::ui_font_oppo_loaded());
        }
        return 0;
    }
    if (args.size() >= 3 && args[1] == L"--shot") {
        shotPath = args[2];
        if (args.size() >= 4) openPath = args[3];
    } else if (args.size() >= 2) {
        openPath = args[1];
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"IndexPSPSNDEditorWnd";
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"IndexPSPSNDEditor", WS_OVERLAPPEDWINDOW,
                                60, 50, 1200, 680, nullptr, nullptr, inst, nullptr);
    ShowWindow(hwnd, shotPath.empty() ? show : SW_SHOWNORMAL);
    UpdateWindow(hwnd);

    if (!openPath.empty()) {
        std::string err;
        if (g_ps.load(narrow(openPath), &err)) fillList();
    }

    if (!shotPath.empty()) {
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        Sleep(250);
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