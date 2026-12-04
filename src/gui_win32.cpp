// IndexPSPSNDEditor - simple Win32 GUI (classic look), PSPSND viewer/editor.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <string>
#include <vector>

#include "pspsnd.hpp"
#include "log.hpp"


using ipsnd::Pspsnd;
using ipsnd::Sample;
using ipsnd::log_init;
using ipsnd::log_path;
using ipsnd::logf;

namespace {

HWND g_hwnd = nullptr;
HWND g_list = nullptr;
HWND g_status = nullptr;
HWND g_hint = nullptr;
Pspsnd g_ps;
std::vector<std::pair<int, int>> g_rows;   // (seg, index)
std::vector<char> g_playBuf;               // must stay alive while playing
std::wstring g_lastDir;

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

void fillList() {
    ListView_DeleteAllItems(g_list);
    g_rows.clear();
    if (g_ps.sections.empty()) return;
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    int row = 0;
    size_t problems = 0;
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
    (void)problems;

    wchar_t hint[512];
    swprintf(hint, 512, L"%ls%ls   段 %d   样本 %d", widen(g_ps.path).c_str(),
             g_ps.raw ? L"（裸单段，按内容识别）" : L"", (int)g_ps.sections.size(), (int)g_rows.size());
    SetWindowTextW(g_hint, hint);
    auto rep = g_ps.check();
    wchar_t st[256];
    swprintf(st, 256, L"段 %d   样本 %d   问题 %d", (int)rep.sections, (int)rep.samples,
             (int)rep.problems.size());
    setStatus(st);
}

void layout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    const int pad = 10, btnW = 120, btnH = 28, gap = 6;
    int bx = pad;
    for (HWND b : {GetDlgItem(hwnd, 1001), GetDlgItem(hwnd, 1002), GetDlgItem(hwnd, 1003),
                   GetDlgItem(hwnd, 1004), GetDlgItem(hwnd, 1005), GetDlgItem(hwnd, 1006)}) {
        if (!b) continue;
        MoveWindow(b, bx, pad, btnW, btnH, TRUE);
        bx += btnW + gap;
    }
    MoveWindow(GetDlgItem(hwnd, 1008), bx, pad, 70, btnH, TRUE);
    int row2 = pad + btnH + 6;
    MoveWindow(GetDlgItem(hwnd, 1007), pad, row2 + 2, 200, 20, TRUE);
    MoveWindow(g_hint, pad + 210, row2 + 2, rc.right - 2 * pad - 210, 20, TRUE);
    int top = row2 + 24;
    MoveWindow(g_list, pad, top, rc.right - 2 * pad, rc.bottom - top - 28, TRUE);
    MoveWindow(g_status, 0, rc.bottom - 24, rc.right, 24, TRUE);
}

void doOpen(HWND hwnd) {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter =
        L"所有文件 (*.*)\0*.*\0PSPSND (*.BIN;*.PSPSND;*.SND)\0*.BIN;*.PSPSND;*.SND;*.bin\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    if (!GetOpenFileNameW(&ofn)) return;
    std::string err;
    logf("gui: open request '%s'", narrow(file).c_str());
    if (!g_ps.load(narrow(file), &err)) {
        std::wstring msg = widen(err) + L"\n\n日志：" + widen(log_path());
        logf("gui: open failed: %s", err.c_str());
        MessageBoxW(hwnd, msg.c_str(), L"打开失败", MB_ICONERROR);
        return;
    }
    logf("gui: opened, sections=%zu samples=%zu raw=%d", g_ps.sections.size(),
         [&] { size_t n = 0; for (auto& s : g_ps.sections) n += s.samples.size(); return n; }(),
         (int)g_ps.raw);
    fillList();
}

int selRow() {
    return ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
}

void doPlay(HWND hwnd) {
    int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) {
        MessageBoxW(hwnd, L"先在列表里选一条样本。", L"提示", MB_ICONINFORMATION);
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
    swprintf(st, 256, L"试听：段 %d  #%d   %u Hz   %.2f 秒", s->seg, s->index, s->rate,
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
    ofn.lpstrFilter = L"WAV (*.wav)\0*.wav\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"wav";
    if (!GetSaveFileNameW(&ofn)) return;
    std::string err;
    size_t ns = 0;
    if (!g_ps.extract_wav(g_rows[r].first, g_rows[r].second, narrow(file), &ns, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"导出失败", MB_ICONERROR);
        return;
    }
    wchar_t st[256];
    swprintf(st, 256, L"已导出 %zu 个样本 → %ls", ns, file);
    setStatus(st);
}

void doReplace(HWND hwnd) {
    int r = selRow();
    if (r < 0 || r >= (int)g_rows.size()) return;
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"WAV (*.wav)\0*.wav\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    if (!GetOpenFileNameW(&ofn)) return;
    std::string err;
    size_t written = 0;
    bool allow = IsDlgButtonChecked(hwnd, 1007) == BST_CHECKED;
    if (allow) {
        // Length may change: rebuild the container index so nothing after it shifts.
        bool rebuilt = false;
        if (!g_ps.replace_wav_auto(g_rows[r].first, g_rows[r].second, narrow(file), &written, &rebuilt,
                                   &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), L"替换失败", MB_ICONERROR);
            return;
        }
        if (!rebuilt) {
            wchar_t st[256];
            swprintf(st, 256, L"已替换：写入 %zu 字节（等长，无需重建索引）", written);
            setStatus(st);
            return;
        }
        wchar_t out[MAX_PATH] = L"PSPSND_mod.BIN";
        OPENFILENAMEW sof{};
        sof.lStructSize = sizeof(sof);
        sof.hwndOwner = hwnd;
        sof.lpstrFilter = L"BIN (*.BIN)\0*.BIN\0";
        sof.lpstrFile = out;
        sof.nMaxFile = MAX_PATH;
        sof.lpstrDefExt = L"BIN";
        if (!GetSaveFileNameW(&sof)) return;
        std::vector<uint8_t> nb;
        if (!g_ps.rebuild(&nb, &err)) {
            MessageBoxW(hwnd, widen(err).c_str(), L"重建失败", MB_ICONERROR);
            return;
        }
        std::FILE* f = std::fopen(narrow(out).c_str(), "wb");
        if (!f) {
            MessageBoxW(hwnd, L"无法写入输出文件", L"重建失败", MB_ICONERROR);
            return;
        }
        std::fwrite(nb.data(), 1, nb.size(), f);
        std::fclose(f);
        wchar_t st[512];
        swprintf(st, 512, L"已替换并重建索引：写入 %zu 字节 → %ls（%zu 字节，需重新打开）", written,
                 out, nb.size());
        setStatus(st);
        return;
    }
    if (!g_ps.replace_wav(g_rows[r].first, g_rows[r].second, narrow(file), &written, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"替换失败", MB_ICONERROR);
        return;
    }
    wchar_t st[256];
    swprintf(st, 256, L"已替换：写入 %zu 字节（等长）", written);
    setStatus(st);
}

void doSaveAs(HWND hwnd) {
    if (g_ps.sections.empty()) return;
    wchar_t file[MAX_PATH] = L"PSPSND_mod.BIN";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"BIN (*.BIN)\0*.BIN\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"BIN";
    if (!GetSaveFileNameW(&ofn)) return;
    std::string err;
    if (!g_ps.save(narrow(file), &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"保存失败", MB_ICONERROR);
        return;
    }
    wchar_t st[256];
    swprintf(st, 256, L"已另存为 %ls", file);
    setStatus(st);
}

HWND makeButton(HWND hwnd, int id, const wchar_t* text) {
    return CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
                           hwnd, (HMENU)(INT_PTR)id, nullptr, nullptr);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_hwnd = hwnd;
            makeButton(hwnd, 1001, L"打开 PSPSND…");
            makeButton(hwnd, 1002, L"试听");
            makeButton(hwnd, 1003, L"停止");
            makeButton(hwnd, 1004, L"导出 WAV…");
            makeButton(hwnd, 1005, L"替换 WAV…");
            makeButton(hwnd, 1006, L"另存为…");
            makeButton(hwnd, 1008, L"日志");
            HWND chk = CreateWindowExW(0, L"BUTTON", L"允许变长（重建索引）",
                                       WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 0, 0, 0, 0, hwnd,
                                       (HMENU)(INT_PTR)1007, nullptr, nullptr);
            SendMessageW(chk, BM_SETCHECK, BST_CHECKED, 0);
            g_hint = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 0, 0,
                                     hwnd, nullptr, nullptr, nullptr);
            g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                     WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 0, 0, 0, 0,
                                     hwnd, nullptr, nullptr, nullptr);
            ListView_SetExtendedListViewStyle(
                g_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
            const wchar_t* cols[] = {L"序", L"段", L"#", L"采样率", L"字节", L"时长(s)"};
            int widths[] = {56, 64, 56, 90, 90, 90};
            for (int i = 0; i < 6; ++i) {
                LVCOLUMNW c{};
                c.mask = LVCF_TEXT | LVCF_WIDTH;
                c.pszText = (LPWSTR)cols[i];
                c.cx = widths[i];
                ListView_InsertColumn(g_list, i, &c);
            }
            g_status = CreateWindowExW(0, STATUSCLASSNAMEW, L"未打开文件", WS_CHILD | WS_VISIBLE,
                                       0, 0, 0, 0, hwnd, nullptr, nullptr, nullptr);
            HFONT f = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            for (HWND h : {g_hint, g_list, g_status}) SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
            return 0;
        }
        case WM_SIZE:
            layout(hwnd);
            return 0;
        case WM_COMMAND:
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
        log_init(exe);
        logf("gui: start, argv=%ls", GetCommandLineW());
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
                                80, 60, 980, 620, nullptr, nullptr, inst, nullptr);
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
