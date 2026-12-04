// IndexPSPSNDEditor - minimal Win32 GUI (pure C++, no external deps).
// Build: g++ -std=c++17 -O2 -mwindows -DIPSND_GUI -o indexpspsnd-gui.exe
//            src/gui_win32.cpp src/pspsnd.cpp -lcomctl32 -lole32 -lcomdlg32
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
#include <commdlg.h>

#include <string>
#include <vector>

#include "pspsnd.hpp"

namespace {

enum {
    ID_OPEN = 1001,
    ID_EXPORT,
    ID_REPLACE,
    ID_SAVEAS,
    ID_LIST,
    ID_STATUS
};

HWND g_list = nullptr;
HWND g_status = nullptr;
ipsnd::Pspsnd g_ps;
std::vector<std::pair<int, int>> g_rows;  // (section, sample index)
bool g_dirty = false;

std::string to_acp(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring to_wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

void set_status(const std::wstring& text) { SetWindowTextW(g_status, text.c_str()); }

void rebuild_list() {
    ListView_DeleteAllItems(g_list);
    g_rows.clear();
    int row = 0;
    for (const auto& sec : g_ps.sections) {
        for (const auto& s : sec.samples) {
            wchar_t buf[64];
            LVITEMW it{};
            it.mask = LVIF_TEXT;
            it.iItem = row;
            it.iSubItem = 0;
            std::swprintf(buf, 64, L"%d", s.seg);
            it.pszText = buf;
            ListView_InsertItem(g_list, &it);
            std::swprintf(buf, 64, L"%d", s.index);
            ListView_SetItemText(g_list, row, 1, buf);
            std::swprintf(buf, 64, L"%u", s.rate);
            ListView_SetItemText(g_list, row, 2, buf);
            std::swprintf(buf, 64, L"%u", s.size);
            ListView_SetItemText(g_list, row, 3, buf);
            double dur = (double)s.size / 16.0 * 28.0 / (s.rate ? s.rate : 1);
            std::swprintf(buf, 64, L"%.2f", dur);
            ListView_SetItemText(g_list, row, 4, buf);
            g_rows.push_back({s.seg, s.index});
            ++row;
        }
    }
}

bool pick_open(std::wstring* out, const wchar_t* filter, const wchar_t* defext) {
    wchar_t buf[MAX_PATH] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = defext;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return false;
    *out = buf;
    return true;
}

bool pick_save(std::wstring* out, const wchar_t* filter, const wchar_t* defext, const wchar_t* name) {
    wchar_t buf[MAX_PATH] = L"";
    if (name) wcsncpy_s(buf, name, _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = defext;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&ofn)) return false;
    *out = buf;
    return true;
}

int selected_row() {
    int sel = ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
    return sel;
}

void do_open(HWND hwnd) {
    std::wstring path;
    if (!pick_open(&path, L"PSPSND (*.BIN)\0*.BIN\0All files\0*.*\0", L"BIN")) return;
    std::string err;
    if (!g_ps.load(to_acp(path), &err)) {
        MessageBoxW(hwnd, to_wide(err).c_str(), L"打开失败", MB_ICONERROR);
        return;
    }
    rebuild_list();
    ipsnd::Report r = g_ps.check();
    wchar_t buf[256];
    std::swprintf(buf, 256, L"%s   段 %zu  样本 %zu  问题 %zu",
                  path.substr(path.find_last_of(L'\\') + 1).c_str(), r.sections, r.samples,
                  r.problems.size());
    set_status(buf);
    g_dirty = false;
}

void do_export(HWND hwnd) {
    int row = selected_row();
    if (row < 0) {
        MessageBoxW(hwnd, L"先选一条样本", L"提示", MB_ICONINFORMATION);
        return;
    }
    auto pr = g_rows[(size_t)row];
    const ipsnd::Sample* s = g_ps.find(pr.first, pr.second);
    if (!s) return;
    wchar_t name[64];
    std::swprintf(name, 64, L"seg%d_%d.wav", pr.first, pr.second);
    std::wstring out;
    if (!pick_save(&out, L"WAV (*.wav)\0*.wav\0", L"wav", name)) return;
    size_t n = 0;
    std::string err;
    if (!g_ps.extract_wav(pr.first, pr.second, to_acp(out), &n, &err)) {
        MessageBoxW(hwnd, to_wide(err).c_str(), L"导出失败", MB_ICONERROR);
        return;
    }
    wchar_t buf[160];
    std::swprintf(buf, 160, L"已导出 %zu 样本 → %s", n, out.c_str());
    set_status(buf);
}

void do_replace(HWND hwnd) {
    int row = selected_row();
    if (row < 0) {
        MessageBoxW(hwnd, L"先选一条样本", L"提示", MB_ICONINFORMATION);
        return;
    }
    auto pr = g_rows[(size_t)row];
    std::wstring wav;
    if (!pick_open(&wav, L"WAV (*.wav)\0*.wav\0", L"wav")) return;
    size_t n = 0;
    std::string err;
    if (!g_ps.replace_wav(pr.first, pr.second, to_acp(wav), &n, &err)) {
        MessageBoxW(hwnd, to_wide(err).c_str(), L"替换失败", MB_ICONERROR);
        return;
    }
    g_dirty = true;
    wchar_t buf[160];
    std::swprintf(buf, 160, L"已替换段%d #%d（%zu 字节），记得另存", pr.first, pr.second, n);
    set_status(buf);
}

void do_saveas(HWND hwnd) {
    if (g_ps.sections.empty()) return;
    std::wstring out;
    if (!pick_save(&out, L"PSPSND (*.BIN)\0*.BIN\0", L"BIN", L"PSPSND_mod.BIN")) return;
    std::string err;
    if (!g_ps.save(to_acp(out), &err)) {
        MessageBoxW(hwnd, to_wide(err).c_str(), L"保存失败", MB_ICONERROR);
        return;
    }
    ipsnd::Pspsnd back;
    std::string e2;
    if (!back.load(to_acp(out), &e2)) {
        MessageBoxW(hwnd, to_wide(e2).c_str(), L"回读失败", MB_ICONERROR);
        return;
    }
    ipsnd::Report r = back.check();
    wchar_t buf[200];
    std::swprintf(buf, 200, L"已保存 %s  段 %zu 样本 %zu 问题 %zu", out.c_str(), r.sections, r.samples,
                  r.problems.size());
    set_status(buf);
    g_dirty = false;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            CreateWindowW(L"BUTTON", L"打开 PSPSND…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 10, 10, 130,
                          28, hwnd, (HMENU)ID_OPEN, nullptr, nullptr);
            CreateWindowW(L"BUTTON", L"导出 WAV…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 150, 10, 120, 28,
                          hwnd, (HMENU)ID_EXPORT, nullptr, nullptr);
            CreateWindowW(L"BUTTON", L"替换 WAV…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 280, 10, 120, 28,
                          hwnd, (HMENU)ID_REPLACE, nullptr, nullptr);
            CreateWindowW(L"BUTTON", L"另存为…", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 410, 10, 110, 28,
                          hwnd, (HMENU)ID_SAVEAS, nullptr, nullptr);
            g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                     WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL, 10, 48, 860, 500,
                                     hwnd, (HMENU)ID_LIST, nullptr, nullptr);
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
            g_status = CreateWindowW(L"STATIC", L"就绪", WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 556, 850,
                                     22, hwnd, (HMENU)ID_STATUS, nullptr, nullptr);
            return 0;
        }
        case WM_SIZE: {
            RECT rc;
            GetClientRect(hwnd, &rc);
            if (g_list) MoveWindow(g_list, 10, 48, rc.right - 20, rc.bottom - 90, TRUE);
            if (g_status) MoveWindow(g_status, 12, rc.bottom - 32, rc.right - 24, 22, TRUE);
            return 0;
        }
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case ID_OPEN: do_open(hwnd); return 0;
                case ID_EXPORT: do_export(hwnd); return 0;
                case ID_REPLACE: do_replace(hwnd); return 0;
                case ID_SAVEAS: do_saveas(hwnd); return 0;
            }
            return 0;
        case WM_NOTIFY: {
            auto* nm = (LPNMHDR)lp;
            if (nm->idFrom == ID_LIST && nm->code == NM_DBLCLK) do_export(hwnd);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int show) {
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"IndexPSPSNDEditorWnd";
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"IndexPSPSNDEditor — PSPSND", WS_OVERLAPPEDWINDOW,
                                80, 60, 900, 620, nullptr, nullptr, inst, nullptr);
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
#endif  // _WIN32
