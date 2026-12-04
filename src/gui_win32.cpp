// IndexPSPSNDEditor - Win32 GUI (pure C++17, no dependencies).
// Dark themed, themed after the classic "snd editor" look.
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WINVER
#define WINVER 0x0601
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <mmsystem.h>

#include <string>
#include <vector>

#include "pspsnd.hpp"


namespace {

// ---------------------------------------------------------------- palette
const COLORREF kBg = RGB(0x17, 0x18, 0x1D);
const COLORREF kPanel = RGB(0x21, 0x23, 0x2B);
const COLORREF kPanelHi = RGB(0x2A, 0x2D, 0x37);
const COLORREF kLine = RGB(0x33, 0x37, 0x42);
const COLORREF kText = RGB(0xE7, 0xE9, 0xEF);
const COLORREF kDim = RGB(0x98, 0x9E, 0xAD);
const COLORREF kAccent = RGB(0x4F, 0x8C, 0xFF);
const COLORREF kAccentDim = RGB(0x33, 0x5C, 0xAB);
const COLORREF kOk = RGB(0x51, 0xC8, 0x8B);

enum {
    ID_OPEN = 1001,
    ID_PLAY,
    ID_STOP,
    ID_EXPORT,
    ID_REPLACE,
    ID_SAVEAS,
    ID_LIST,
    ID_STATUS,
    ID_TITLEINFO,
    ID_HINT
};

HINSTANCE g_inst = nullptr;

HWND g_list = nullptr;
HWND g_status = nullptr;
HWND g_hwndForStatus = nullptr;
HWND g_title = nullptr;
HWND g_hint = nullptr;
std::wstring g_statusText = L"  就绪 —— 打开一个 PSPSND.BIN 开始";

void setStatus(const wchar_t* t) {
    g_statusText = t ? t : L"";
    if (g_hwndForStatus) InvalidateRect(g_hwndForStatus, nullptr, FALSE);
}
std::vector<HWND> g_buttons;
HFONT g_font = nullptr;
HFONT g_fontTitle = nullptr;
HFONT g_fontMono = nullptr;

ipsnd::Pspsnd g_ps;
std::vector<int> g_rowSeg;    // list row -> section
std::vector<int> g_rowIdx;    // list row -> sample index
std::vector<uint8_t> g_playBuf;  // must stay alive while SND_MEMORY plays

// ---------------------------------------------------------------- helpers
std::wstring widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

void setFont(HWND h, HFONT f) { SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE); }

void drawRound(HDC dc, RECT rc, COLORREF fill, COLORREF border, int radius) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pen);
    RoundRect(dc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

void layout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int pad = 14;
    int x = pad, y = pad;

    MoveWindow(g_title, x, y, rc.right - 2 * pad, 24, TRUE);
    y += 26;
    MoveWindow(g_hint, x, y, rc.right - 2 * pad, 18, TRUE);
    y += 24;

    struct { int id; int w; } b[] = {
        {ID_OPEN, 104}, {ID_PLAY, 84}, {ID_STOP, 84},
        {ID_EXPORT, 108}, {ID_REPLACE, 108}, {ID_SAVEAS, 104}
    };
    int bx = x;
    for (auto& it : b) {
        HWND h = GetDlgItem(hwnd, it.id);
        MoveWindow(h, bx, y, it.w, 32, TRUE);
        bx += it.w + 8;
    }
    y += 32 + 12;

    int statusH = 26;
    MoveWindow(g_list, x, y, rc.right - 2 * pad, rc.bottom - y - statusH - pad, TRUE);
}

// ---------------------------------------------------------------- list
void fillList() {
    ListView_DeleteAllItems(g_list);
    g_rowSeg.clear();
    g_rowIdx.clear();
    int row = 0;
    for (const auto& sec : g_ps.sections) {
        for (const auto& s : sec.samples) {
            wchar_t buf[64];
            swprintf(buf, 64, L"%d", s.seg);
            LVITEMW it = {};
            it.mask = LVIF_TEXT;
            it.iItem = row;
            it.iSubItem = 0;
            it.pszText = buf;
            ListView_InsertItem(g_list, &it);

            swprintf(buf, 64, L"%d", s.index);
            ListView_SetItemText(g_list, row, 1, buf);
            swprintf(buf, 64, L"%u", s.rate);
            ListView_SetItemText(g_list, row, 2, buf);
            swprintf(buf, 64, L"%u", s.size);
            ListView_SetItemText(g_list, row, 3, buf);
            double secs = s.size ? (s.size / 16.0 * 28.0) / (s.rate ? s.rate : 1) : 0.0;
            swprintf(buf, 64, L"%.2f", secs);
            ListView_SetItemText(g_list, row, 4, buf);

            g_rowSeg.push_back(s.seg);
            g_rowIdx.push_back(s.index);
            ++row;
        }
    }
    wchar_t st[256];
    int problems = (int)g_ps.check().problems.size();
    {
        wchar_t hint[512];
        swprintf(hint, 512, L"PSPSND / PS-ADPCM   ·   %ls   ·   段 %d   样本 %d   问题 %d",
                 widen(g_ps.path).c_str(), (int)g_ps.sections.size(), row, problems);
        SetWindowTextW(g_hint, hint);
    }
    swprintf(st, 256, L"  %ls   段 %d   样本 %d   问题 %d",
             widen(g_ps.path).c_str(), (int)g_ps.sections.size(), row, problems);
    setStatus(st);
}

int selectedRow() {
    return ListView_GetNextItem(g_list, -1, LVNI_SELECTED);
}

bool selectedSample(const ipsnd::Sample** out) {
    int r = selectedRow();
    if (r < 0 || r >= (int)g_rowSeg.size()) return false;
    const ipsnd::Sample* s = g_ps.find(g_rowSeg[r], g_rowIdx[r]);
    if (!s) return false;
    *out = s;
    return true;
}

// ---------------------------------------------------------------- actions
void doOpen(HWND hwnd) {
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"PSPSND (*.BIN)\0*.BIN\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;

    std::string err;
    if (!g_ps.load(narrow(path), &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"打不开", MB_ICONERROR);
        return;
    }
    fillList();
    wchar_t t[512];
    swprintf(t, 512, L"IndexPSPSNDEditor   ·   %ls", widen(g_ps.path).c_str());
    SetWindowTextW(g_title, t);
    InvalidateRect(hwnd, nullptr, TRUE);
}

void doPlay(HWND hwnd) {
    const ipsnd::Sample* s = nullptr;
    if (!selectedSample(&s)) {
        MessageBoxW(hwnd, L"先在列表里选一个样本。", L"试听", MB_ICONINFORMATION);
        return;
    }
    std::vector<uint8_t> frames = g_ps.frames(*s);
    std::vector<int16_t> pcm = ipsnd::Pspsnd::decode(frames.data(), frames.size());
    g_playBuf = ipsnd::Pspsnd::wav_bytes(pcm, s->rate);
    PlaySoundW((LPCWSTR)g_playBuf.data(), nullptr,
               SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    wchar_t st[256];
    swprintf(st, 256, L"  正在试听 段 %d  #%d   %u Hz   %.2f 秒",
             s->seg, s->index, s->rate, pcm.size() / (double)(s->rate ? s->rate : 1));
    setStatus(st);
}

void doStop() {
    PlaySoundW(nullptr, nullptr, 0);
    if (g_ps.path.size())
        setStatus(L"  已停止");
}

void doExport(HWND hwnd) {
    const ipsnd::Sample* s = nullptr;
    if (!selectedSample(&s)) return;
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"seg%d_%d.wav", s->seg, s->index);
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"WAV (*.wav)\0*.wav\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"wav";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&ofn)) return;
    std::string err;
    size_t n = 0;
    if (!g_ps.extract_wav(s->seg, s->index, narrow(path), &n, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"导出失败", MB_ICONERROR);
        return;
    }
    wchar_t st[256];
    swprintf(st, 256, L"  已导出 %s   %zu 样本", path, n);
    setStatus(st);
}

void doReplace(HWND hwnd) {
    const ipsnd::Sample* s = nullptr;
    if (!selectedSample(&s)) return;
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"WAV (*.wav)\0*.wav\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&ofn)) return;
    std::string err;
    size_t written = 0;
    if (!g_ps.replace_wav(s->seg, s->index, narrow(path), &written, &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"替换失败", MB_ICONERROR);
        return;
    }
    wchar_t st[256];
    swprintf(st, 256, L"  已写入 段 %d  #%d   编码后 %zu / %u 字节",
             s->seg, s->index, written, s->size);
    setStatus(st);
}

void doSaveAs(HWND hwnd) {
    if (g_ps.sections.empty()) return;
    wchar_t path[MAX_PATH] = L"PSPSND_mod.BIN";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"BIN (*.BIN)\0*.BIN\0All files (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"BIN";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&ofn)) return;
    std::string err;
    if (!g_ps.save(narrow(path), &err)) {
        MessageBoxW(hwnd, widen(err).c_str(), L"保存失败", MB_ICONERROR);
        return;
    }
    wchar_t st[256];
    swprintf(st, 256, L"  已另存为 %s", path);
    setStatus(st);
}

// ---------------------------------------------------------------- painting
void paintChrome(HWND hwnd, HDC dc) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    HBRUSH bg = CreateSolidBrush(kBg);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);

    // header strip
    RECT head = {0, 0, rc.right, 62};
    HBRUSH hp = CreateSolidBrush(kPanel);
    FillRect(dc, &head, hp);
    DeleteObject(hp);
    HBRUSH line = CreateSolidBrush(kLine);
    RECT ln = {0, 61, rc.right, 62};
    FillRect(dc, &ln, line);
    DeleteObject(line);

    // accent bar
    RECT acc = {0, 0, 4, 62};
    HBRUSH ab = CreateSolidBrush(kAccent);
    FillRect(dc, &acc, ab);
    DeleteObject(ab);

    // list frame
    if (g_list) {
        RECT lr;
        GetWindowRect(g_list, &lr);
        MapWindowPoints(nullptr, hwnd, (LPPOINT)&lr, 2);
        HBRUSH fb = CreateSolidBrush(kPanel);
        RECT f = {lr.left - 1, lr.top - 1, lr.right + 1, lr.bottom + 1};
        FrameRect(dc, &f, fb);
        DeleteObject(fb);
    }

    // status text: right side of the header strip (always visible)
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, kDim);
    HGDIOBJ of = SelectObject(dc, g_font);
    RECT tr = {rc.right - 620, 34, rc.right - 16, 58};
    DrawTextW(dc, g_statusText.c_str(), -1, &tr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, of);}

void paintButton(const DRAWITEMSTRUCT* dis) {
    HDC dc = dis->hDC;
    RECT rc = dis->rcItem;
    bool primary = (dis->CtlID == ID_PLAY || dis->CtlID == ID_OPEN);
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;

    COLORREF fill = primary ? kAccent : kPanel;
    if (pressed) fill = primary ? kAccentDim : kPanelHi;
    if (disabled) fill = kPanel;

    drawRound(dc, rc, fill, primary ? kAccent : kLine, 8);

    wchar_t text[128] = L"";
    GetWindowTextW(dis->hwndItem, text, 128);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? kDim : (primary ? RGB(0xFF, 0xFF, 0xFF) : kText));
    HGDIOBJ old = SelectObject(dc, g_font);
    DrawTextW(dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        g_fontTitle = CreateFontW(-19, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        g_fontMono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                 FIXED_PITCH | FF_MODERN, L"Consolas");

        g_title = CreateWindowExW(0, L"STATIC", L"IndexPSPSNDEditor", WS_CHILD | WS_VISIBLE,
                                  0, 0, 10, 10, hwnd, (HMENU)ID_TITLEINFO, g_inst, nullptr);
        setFont(g_title, g_fontTitle);
        g_hint = CreateWindowExW(0, L"STATIC",
                                 L"PSPSND / PS-ADPCM  ·  选中一行 → 试听 / 导出 / 替换",
                                 WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, hwnd,
                                 (HMENU)ID_HINT, g_inst, nullptr);
        setFont(g_hint, g_font);

        struct { int id; const wchar_t* text; } defs[] = {
            {ID_OPEN, L"打开 PSPSND…"}, {ID_PLAY, L"试听"}, {ID_STOP, L"停止"},
            {ID_EXPORT, L"导出 WAV…"}, {ID_REPLACE, L"替换 WAV…"}, {ID_SAVEAS, L"另存为…"}
        };
        for (auto& d : defs) {
            HWND b = CreateWindowExW(0, L"BUTTON", d.text,
                                     WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                     0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)d.id, g_inst, nullptr);
            setFont(b, g_font);
            g_buttons.push_back(b);
        }

        g_list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                 WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL |
                                 LVS_SHOWSELALWAYS,
                                 0, 0, 10, 10, hwnd, (HMENU)ID_LIST, g_inst, nullptr);
        setFont(g_list, g_fontMono);
        ListView_SetExtendedListViewStyle(g_list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER |
                                                      LVS_EX_GRIDLINES);
        ListView_SetBkColor(g_list, kPanel);
        ListView_SetTextBkColor(g_list, kPanel);
        ListView_SetTextColor(g_list, kText);
        struct { const wchar_t* t; int w; } cols[] = {
            {L"段", 70}, {L"#", 70}, {L"采样率", 110}, {L"字节", 110}, {L"时长(s)", 110}
        };
        for (int i = 0; i < 5; ++i) {
            LVCOLUMNW c = {};
            c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
            c.pszText = (LPWSTR)cols[i].t;
            c.cx = cols[i].w;
            c.iSubItem = i;
            ListView_InsertColumn(g_list, i, &c);
        }

        g_hwndForStatus = hwnd;
        layout(hwnd);
        return 0;
    }
    case WM_SIZE:
        layout(hwnd);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp;
        mm->ptMinTrackSize.x = 760;
        mm->ptMinTrackSize.y = 460;
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        HDC mem = CreateCompatibleDC(dc);
        RECT rc;
        GetClientRect(hwnd, &rc);
        HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
        HGDIOBJ old = SelectObject(mem, bmp);
        paintChrome(hwnd, mem);
        BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetTextColor(dc, kText);
        SetBkColor(dc, kBg);
        static HBRUSH bg = CreateSolidBrush(kBg);
        HWND who = (HWND)lp;
        if (who == g_status) {
            SetTextColor(dc, kDim);
            static HBRUSH sp = CreateSolidBrush(kPanel);
            return (LRESULT)sp;
        }
        if (who == g_hint) SetTextColor(dc, kDim);
        return (LRESULT)bg;
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT* dis = (const DRAWITEMSTRUCT*)lp;
        if (dis->CtlType == ODT_BUTTON) {
            paintButton(dis);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == ID_OPEN) doOpen(hwnd);
        else if (id == ID_PLAY) doPlay(hwnd);
        else if (id == ID_STOP) doStop();
        else if (id == ID_EXPORT) doExport(hwnd);
        else if (id == ID_REPLACE) doReplace(hwnd);
        else if (id == ID_SAVEAS) doSaveAs(hwnd);
        return 0;
    }
    case WM_NOTIFY: {
        LPNMHDR nh = (LPNMHDR)lp;
        if (nh->idFrom == ID_LIST && nh->code == NM_DBLCLK) {
            doPlay(hwnd);
            return 0;
        }
        break;
    }
    case WM_DESTROY:
        doStop();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Save the client area of the window to a 24-bit BMP (used by --shot for docs/CI).
bool saveShot(HWND hwnd, const std::wstring& path) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    if (w <= 0 || h <= 0) return false;

    HDC screen = GetDC(hwnd);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    bool ok = PrintWindow(hwnd, mem, 2) != 0;
    if (!ok) BitBlt(mem, 0, 0, w, h, screen, 0, 0, SRCCOPY);

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    bi.bmiHeader.biCompression = BI_RGB;
    int stride = ((w * 3 + 3) / 4) * 4;
    std::vector<uint8_t> px((size_t)stride * h);
    GetDIBits(mem, bmp, 0, (UINT)h, px.data(), &bi, DIB_RGB_COLORS);

    BITMAPFILEHEADER fh = {};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + (DWORD)px.size();
    FILE* fp = _wfopen(path.c_str(), L"wb");
    if (!fp) {
        SelectObject(mem, old);
        DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(hwnd, screen);
        return false;
    }
    fwrite(&fh, sizeof(fh), 1, fp);
    fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, fp);
    fwrite(px.data(), 1, px.size(), fp);
    fclose(fp);

    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(hwnd, screen);
    return true;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdline, int show) {
    SetProcessDPIAware();
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    g_inst = inst;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hbrBackground = CreateSolidBrush(kBg);
    wc.lpszClassName = L"IPSND_GUI";
    RegisterClassExW(&wc);

    RECT r = {0, 0, 980, 620};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(0, L"IPSND_GUI", L"IndexPSPSNDEditor", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left,
                                r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    // Optional: indexpspsnd-gui.exe --shot shot.bmp "PSPSND.BIN"  (docs / CI)
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
                if (argv && argc >= 3 && std::wstring(argv[1]) == L"--shot") {
            std::wstring bmp = argv[2];
            if (argc >= 4) {
                std::string err;
                if (g_ps.load(narrow(argv[3]), &err)) {
                    fillList();
                    wchar_t t[512];
                    swprintf(t, 512, L"IndexPSPSNDEditor   ·   %ls", widen(g_ps.path).c_str());
                    SetWindowTextW(g_title, t);
                    if (!g_rowSeg.empty()) {
                        ListView_SetItemState(g_list, 0, LVIS_SELECTED | LVIS_FOCUSED,
                                              LVIS_SELECTED | LVIS_FOCUSED);
                    }
                }
            }
            layout(hwnd);
            RedrawWindow(hwnd, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
            Sleep(250);
            saveShot(hwnd, bmp);
            if (argv) LocalFree(argv);
            DestroyWindow(hwnd);
            return 0;
        }
        if (argv) LocalFree(argv);
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
