// IndexPSPSNDEditor - classic Win32 GUI (PSPSND viewer/editor) with runtime i18n.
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

using ipsnd::Lang;
using ipsnd::Pspsnd;
using ipsnd::Sample;
using ipsnd::S_COL_BYTES;
using ipsnd::S_COL_DUR;
using ipsnd::S_COL_IDX;
using ipsnd::S_COL_ORD;
using ipsnd::S_COL_RATE;
using ipsnd::S_COL_SEG;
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
    static wchar_t buf[128];
    swprintf(buf, 128, L"%ls\0*.BIN\0\0", T(ipsnd::S_FILTER_BIN));
    return buf;
}

void setColumnText(int i, const wchar_t* text) {
    LVCOLUMNW c{};
    c.mask = LVCF_TEXT;
    c.pszText = (LPWSTR)text;
    SendMessageW(g_list, LVM_SETCOLUMNW, (WPARAM)i, (LPARAM)&c);
}

void fillList() {
    ListView_DeleteAllItems(g_list);
    g_rows.clear();
    if (g_ps.sections.empty()) return;
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    int row = 0;
    for (const auto& sec : g_ps.sections) {
        for (const auto& s : sec.samples) {
            std::wstring ord = std::to_wstring(row + 1);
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
    wchar_t st[256];
    swprintf(st, 256, T(ipsnd::S_ST_MAIN), (int)rep.sections, (int)rep.samples,
             (int)rep.problems.size());
    setStatus(st);
}

void layout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int pad = 10, btnW = 120, btnH = 28, gap = 5;
    int bx = pad;
    for (HWND b : {GetDlgItem(hwnd, 1001), GetDlgItem(hwnd, 1002), GetDlgItem(hwnd, 1003),
                   GetDlgItem(hwnd, 1004), GetDlgItem(hwnd, 1005), GetDlgItem(hwnd, 1006)}) {
        if (!b) continue;
        MoveWindow(b, bx, pad, btnW, btnH, TRUE);
        bx += btnW + gap;
    }
    MoveWindow(GetDlgItem(hwnd, 1008), bx, pad, 70, btnH, TRUE);
    bx += 70 + gap;
    MoveWindow(g_langBox, rc.right - pad - 124, pad + 3, 124, 200, TRUE);
    int row2 = pad + btnH + 6;
    MoveWindow(GetDlgItem(hwnd, 1007), pad, row2 + 2, 310, 20, TRUE);
    MoveWindow(g_hint, pad + 316, row2 + 2, rc.right - 2 * pad - 316, 20, TRUE);
    int top = row2 + 24;
    MoveWindow(g_list, pad, top, rc.right - 2 * pad, rc.bottom - top - 28, TRUE);
    MoveWindow(g_status, 0, rc.bottom - 24, rc.right, 24, TRUE);
    (void)bx;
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
    std::string err;
    logf("gui: open request '%s'", narrow(file).c_str());
    if (!g_ps.load(narrow(file), &err)) {
        std::wstring msg = widen(err) + T(ipsnd::S_LABEL_LOG) + widen(log_path());
        logf("gui: open failed: %s", err.c_str());
        MessageBoxW(hwnd, msg.c_str(), T(ipsnd::S_TITLE_OPENFAIL), MB_ICONERROR);
        return;
    }
    logf("gui: opened, sections=%zu samples=%zu raw=%d", g_ps.sections.size(),
         [&] {
             size_t n = 0;
             for (auto& s : g_ps.sections) n += s.samples.size();
             return n;
         }(),
         (int)g_ps.raw);
    fillList();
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
    auto frames = g_ps.frames(*s);
    auto pcm = Pspsnd::decode(frames.data(), frames.size());
    auto wav = Pspsnd::wav_bytes(pcm, s->rate);
    g_playBuf.assign(wav.begin(), wav.end());
    PlaySoundW((LPCWSTR)g_playBuf.data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    wchar_t st[256];
    swprintf(st, 256, T(ipsnd::S_ST_PLAYING), s->seg, s->index, s->rate,
             s->rate ? (s->size / 16.0) * 28.0 / s->rate : 0.0);
    setStatus(st);
}

void doStop() { PlaySoundW(nullptr, nullptr, 0); }

void doExport(HWND hwnd) {
    int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) return;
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

void doReplace(HWND hwnd) {
    int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) return;
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_wav();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    if (!GetOpenFileNameW(&ofn)) return;
    std::string err;
    size_t written = 0;
    bool allow = IsDlgButtonChecked(hwnd, 1007) == BST_CHECKED;
    if (allow) {
        bool rebuilt = false;
        if (!g_ps.replace_wav_auto(g_rows[r].first, g_rows[r].second, narrow(file), &written, &rebuilt,
                                   &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsnd::S_TITLE_REPLACEFAIL), MB_ICONERROR);
            return;
        }
        if (!rebuilt) {
            wchar_t st[256];
            swprintf(st, 256, T(ipsnd::S_ST_REPL_SAME), written);
            setStatus(st);
            return;
        }
        wchar_t out[MAX_PATH] = L"PSPSND_mod.BIN";
        OPENFILENAMEW sof{};
        sof.lStructSize = sizeof(sof);
        sof.hwndOwner = hwnd;
        sof.lpstrFilter = filter_bin();
        sof.lpstrFile = out;
        sof.nMaxFile = MAX_PATH;
        sof.lpstrDefExt = L"BIN";
        if (!GetSaveFileNameW(&sof)) return;
        std::vector<uint8_t> nb;
        if (!g_ps.rebuild(&nb, &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), T(ipsnd::S_TITLE_REBUILDFAIL), MB_ICONERROR);
            return;
        }
        std::FILE* f = std::fopen(narrow(out).c_str(), "wb");
        if (!f) {
            MessageBoxW(hwnd, T(ipsnd::S_ERR_WRITE_OUT), T(ipsnd::S_TITLE_REBUILDFAIL), MB_ICONERROR);
            return;
        }
        std::fwrite(nb.data(), 1, nb.size(), f);
        std::fclose(f);
        wchar_t st[600];
        swprintf(st, 600, T(ipsnd::S_ST_REPL_REBUILT), written, out, nb.size());
        setStatus(st);
        return;
    }
    if (!g_ps.replace_wav(g_rows[r].first, g_rows[r].second, narrow(file), &written, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsnd::S_TITLE_REPLACEFAIL), MB_ICONERROR);
        return;
    }
    wchar_t st[256];
    swprintf(st, 256, T(ipsnd::S_ST_REPL_SAME), written);
    setStatus(st);
}

void doSaveAs(HWND hwnd) {
    if (g_ps.sections.empty()) return;
    wchar_t file[MAX_PATH] = L"PSPSND_mod.BIN";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = filter_bin();
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"BIN";
    if (!GetSaveFileNameW(&ofn)) return;
    std::string err;
    if (!g_ps.save(narrow(file), &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), T(ipsnd::S_TITLE_SAVEFAIL), MB_ICONERROR);
        return;
    }
    wchar_t st[512];
    swprintf(st, 512, T(ipsnd::S_ST_SAVED), file);
    setStatus(st);
}

HWND makeButton(HWND hwnd, int id, const wchar_t* text) {
    return CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
                           hwnd, (HMENU)(INT_PTR)id, nullptr, nullptr);
}

void applyLang(HWND hwnd) {
    SetWindowTextW(GetDlgItem(hwnd, 1001), T(ipsnd::S_OPEN));
    SetWindowTextW(GetDlgItem(hwnd, 1002), T(ipsnd::S_PLAY));
    SetWindowTextW(GetDlgItem(hwnd, 1003), T(ipsnd::S_STOP));
    SetWindowTextW(GetDlgItem(hwnd, 1004), T(ipsnd::S_EXPORT));
    SetWindowTextW(GetDlgItem(hwnd, 1005), T(ipsnd::S_REPLACE));
    SetWindowTextW(GetDlgItem(hwnd, 1006), T(ipsnd::S_SAVEAS));
    SetWindowTextW(GetDlgItem(hwnd, 1008), T(ipsnd::S_LOG));
    SetWindowTextW(GetDlgItem(hwnd, 1007), T(ipsnd::S_ALLOW));
    setColumnText(0, T(S_COL_ORD));
    setColumnText(1, T(S_COL_SEG));
    setColumnText(2, T(S_COL_IDX));
    setColumnText(3, T(S_COL_RATE));
    setColumnText(4, T(S_COL_BYTES));
    setColumnText(5, T(S_COL_DUR));
    int widths[] = {56, 70, 56, 100, 90, 90};
    for (int i = 0; i < 6; ++i) {
        LVCOLUMNW c{};
        c.mask = LVCF_WIDTH;
        c.cx = widths[i];
        SendMessageW(g_list, LVM_SETCOLUMNW, (WPARAM)i, (LPARAM)&c);
    }
    if (g_ps.sections.empty())
        SetWindowTextW(g_status, T(ipsnd::S_NOFILE));
    else
        fillList();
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
            makeButton(hwnd, 1006, T(ipsnd::S_SAVEAS));
            makeButton(hwnd, 1008, T(ipsnd::S_LOG));
            HWND chk = CreateWindowExW(0, L"BUTTON", T(ipsnd::S_ALLOW),
                                       WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 0, 0, hwnd,
                                       (HMENU)(INT_PTR)1007, nullptr, nullptr);
            SendMessageW(chk, BM_SETCHECK, BST_CHECKED, 0);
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
            const wchar_t* cols[] = {T(S_COL_ORD), T(S_COL_SEG), T(S_COL_IDX),
                                     T(S_COL_RATE), T(S_COL_BYTES), T(S_COL_DUR)};
            int widths[] = {56, 70, 56, 100, 90, 90};
            for (int i = 0; i < 6; ++i) {
                LVCOLUMNW c{};
                c.mask = LVCF_TEXT | LVCF_WIDTH;
                c.pszText = (LPWSTR)cols[i];
                c.cx = widths[i];
                ListView_InsertColumn(g_list, i, &c);
            }
            g_status = CreateWindowExW(0, STATUSCLASSNAMEW, T(ipsnd::S_NOFILE), WS_CHILD | WS_VISIBLE,
                                       0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
            HFONT f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            for (HWND h : {g_hint, g_list, g_status, g_langBox})
                SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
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
                case 1006: doSaveAs(hwnd); break;
                case 1008: {
                    std::wstring lp = widen(log_path());
                    logf("gui: user opened the log");
                    ShellExecuteW(nullptr, L"open", lp.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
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
        logf("gui: start, argv=%ls", GetCommandLineW());
        logf("gui: language=%d", (int)ipsnd::get_lang());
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
                                80, 60, 1000, 620, nullptr, nullptr, inst, nullptr);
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
