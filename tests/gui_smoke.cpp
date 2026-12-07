// IndexPSPAudioEditor - GUI smoke harness: open a file headlessly, screenshot the window, quit.
// Build: g++ -std=c++17 -O2 -municode -DIPSAUDIO_GUI -DIPSND_SMOKE -o build\gui_smoke.exe ^
//            src/gui_win32.cpp src/pspsnd.cpp -lcomctl32 -lole32 -lcomdlg32 -lgdi32
#ifdef _WIN32
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commctrl.h>

#include <cstdio>
#include <string>
#include <vector>

#include "pspsnd.hpp"

namespace {

HWND g_list = nullptr;
HWND g_status = nullptr;
ipsaudio::Pspsnd g_ps;
std::vector<std::pair<int, int>> g_rows;

void set_status(const std::wstring& t) { SetWindowTextW(g_status, t.c_str()); }

void rebuild_list() {
    ListView_DeleteAllItems(g_list);
    g_rows.clear();
    int row = 0;
    for (const auto& sec : g_ps.sections)
        for (const auto& s : sec.samples) {
            wchar_t b[64];
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = row;
            std::swprintf(b, 64, L"%d", s.seg);
            it.pszText = b;
            ListView_InsertItem(g_list, &it);
            std::swprintf(b, 64, L"%d", s.index);
            ListView_SetItemText(g_list, row, 1, b);
            std::swprintf(b, 64, L"%u", s.rate);
            ListView_SetItemText(g_list, row, 2, b);
            std::swprintf(b, 64, L"%u", s.size);
            ListView_SetItemText(g_list, row, 3, b);
            std::swprintf(b, 64, L"%.2f", (double)s.size / 16.0 * 28.0 / (s.rate ? s.rate : 1));
            ListView_SetItemText(g_list, row, 4, b);
            g_rows.push_back({s.seg, s.index});
            ++row;
        }
}

bool save_bmp(HWND hwnd, const wchar_t* path) {
    HDC hdc = GetDC(hwnd);
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    PrintWindow(hwnd, mem, PW_CLIENTONLY);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    bi.bmiHeader.biCompression = BI_RGB;
    int stride = ((w * 3 + 3) / 4) * 4;
    std::vector<unsigned char> px((size_t)stride * h);
    GetDIBits(mem, bmp, 0, (UINT)h, px.data(), &bi, DIB_RGB_COLORS);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd, hdc);

    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + (DWORD)px.size();
    FILE* f = _wfopen(path, L"wb");
    if (!f) return false;
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bi.bmiHeader, sizeof bi.bmiHeader, 1, f);
    fwrite(px.data(), 1, px.size(), f);
    fclose(f);
    return true;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            CreateWindowW(L"BUTTON", L"打开 PSPSND…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 10, 10, 130, 28,
                          hwnd, (HMENU)1001, nullptr, nullptr);
            CreateWindowW(L"BUTTON", L"导出 WAV…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 150, 10, 120, 28,
                          hwnd, (HMENU)1002, nullptr, nullptr);
            CreateWindowW(L"BUTTON", L"替换 WAV…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 280, 10, 120, 28,
                          hwnd, (HMENU)1003, nullptr, nullptr);
            CreateWindowW(L"BUTTON", L"另存为…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 410, 10, 110, 28,
                          hwnd, (HMENU)1004, nullptr, nullptr);
            g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                     WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 10, 48, 860, 480,
                                     hwnd, (HMENU)1005, nullptr, nullptr);
            ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
            const wchar_t* cols[] = {L"段", L"#", L"采样率", L"字节", L"时长(s)"};
            int widths[] = {70, 70, 110, 110, 110};
            for (int i = 0; i < 5; ++i) {
                LVCOLUMNW c{};
                c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
                c.pszText = (LPWSTR)cols[i];
                c.cx = widths[i];
                c.iSubItem = i;
                ListView_InsertColumn(g_list, i, &c);
            }
            g_status = CreateWindowW(L"STATIC", L"就绪", WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 546, 850, 22,
                                     hwnd, (HMENU)1006, nullptr, nullptr);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"IndexPSPAudioEditorSmoke";
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"IndexPSPAudioEditor — PSPSND", WS_OVERLAPPEDWINDOW, 60,
                                40, 900, 600, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    if (argc > 1) {
        std::string p;
        int n = WideCharToMultiByte(CP_ACP, 0, argv[1], -1, nullptr, 0, nullptr, nullptr);
        p.resize((size_t)n);
        WideCharToMultiByte(CP_ACP, 0, argv[1], -1, &p[0], n, nullptr, nullptr);
        std::string err;
        if (!g_ps.load(p, &err)) {
            MessageBoxW(hwnd, L"load failed", L"smoke", MB_ICONERROR);
            return 1;
        }
        rebuild_list();
        ipsaudio::Report r = g_ps.check();
        wchar_t b[256];
        std::swprintf(b, 256, L"PSPSND.BIN   段 %zu  样本 %zu  问题 %zu", r.sections, r.samples,
                      r.problems.size());
        set_status(b);
        ListView_SetItemState(g_list, 5, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(g_list, 5, FALSE);
    }
    UpdateWindow(hwnd);
    Sleep(300);
    if (argc > 2) save_bmp(hwnd, argv[2]);
    DestroyWindow(hwnd);
    return 0;
}
#endif
