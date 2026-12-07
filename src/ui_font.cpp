#include "ui_font.hpp"

#include <string>

#include "i18n.hpp"
#include "log.hpp"

namespace ipsaudio {
namespace {

HFONT g_font = nullptr;
HFONT g_fontBold = nullptr;
int g_height = 0;
bool g_oppo = false;
wchar_t g_face[64] = L"";

std::string dir_of(const char* path) {
    std::string p = path ? path : "";
    size_t slash = p.find_last_of("\\/");
    if (slash != std::string::npos) p.erase(slash + 1);
    return p;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

bool exists(const std::wstring& p) {
    return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}

HFONT make(const wchar_t* face, int pt, bool bold) {
    HDC dc = GetDC(nullptr);
    int h = -MulDiv(pt, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(nullptr, dc);
    LOGFONTW lf{};
    lf.lfHeight = h;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    lstrcpynW(lf.lfFaceName, face, 32);
    return CreateFontIndirectW(&lf);
}

// A face that is not installed is silently mapped to a system default, so ask GDI
// which face it actually selected.
bool face_ok(const wchar_t* face) {
    HFONT f = make(face, 9, false);
    if (!f) return false;
    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, f);
    wchar_t got[64] = L"";
    GetTextFaceW(dc, 64, got);
    SelectObject(dc, old);
    DeleteDC(dc);
    DeleteObject(f);
    return _wcsicmp(got, face) == 0;
}

void destroy() {
    if (g_font) DeleteObject(g_font);
    if (g_fontBold) DeleteObject(g_fontBold);
    g_font = nullptr;
    g_fontBold = nullptr;
}

const wchar_t* pick_face() {
    static const wchar_t* kJa[] = {L"Yu Gothic UI", L"Meiryo UI", L"MS Gothic", L"Segoe UI"};
    static const wchar_t* kZh[] = {L"Microsoft YaHei UI", L"Microsoft YaHei", L"Segoe UI"};
    static const wchar_t* kEn[] = {L"Segoe UI"};
    const wchar_t* oppo = L"OPPO Sans 4.0";
    if (get_lang() != LANG_JA && g_oppo && face_ok(oppo)) return oppo;
    const wchar_t** list = kEn;
    int n = 1;
    if (get_lang() == LANG_JA) {
        list = kJa;
        n = 4;
    } else if (get_lang() == LANG_ZH) {
        list = kZh;
        n = 3;
    }
    for (int i = 0; i < n; ++i)
        if (face_ok(list[i])) return list[i];
    return kEn[0];
}

}  // namespace

void ui_font_refresh() {
    destroy();
    const wchar_t* face = pick_face();
    lstrcpynW(g_face, face, 64);
    g_font = make(face, 9, false);
    g_fontBold = make(face, 9, true);
    HDC dc = GetDC(nullptr);
    int pt = MulDiv(9, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(nullptr, dc);
    g_height = pt;
    logf("font: face=%ls (oppo=%d) height=%d", g_face, (int)g_oppo, g_height);
}

void ui_font_init(const char* exePath) {
    std::string dir = dir_of(exePath);
    std::wstring base = widen(dir);
    std::wstring cands[] = {
        base + L"\\fonts\\OPPO Sans 4.0.ttf",
        base + L"\\OPPO Sans 4.0.ttf",
        base + L"\\..\\fonts\\OPPO Sans 4.0.ttf",
        base + L"\\fonts\\OPPOSans40.ttf",
    };
    // The licence forbids modified copies, so the shipped TTF is byte-identical to
    // the upstream release; we only register it privately at runtime.
    for (const auto& c : cands) {
        if (!exists(c)) continue;
        if (AddFontResourceExW(c.c_str(), FR_PRIVATE, 0) > 0) {
            g_oppo = true;
            logf("font: registered private face from '%ls'", c.c_str());
            break;
        }
        logf("font: AddFontResourceEx failed for '%ls'", c.c_str());
    }
    if (!g_oppo) logf("font: bundled OPPO Sans not found, using a system fallback");
    ui_font_refresh();
}

void ui_font_apply(HWND top) {
    if (!top || !g_font) return;
    SendMessageW(top, WM_SETFONT, (WPARAM)g_font, TRUE);
    EnumChildWindows(
        top,
        [](HWND h, LPARAM lp) -> BOOL {
            SendMessageW(h, WM_SETFONT, (WPARAM)lp, TRUE);
            return TRUE;
        },
        (LPARAM)g_font);
}

HFONT ui_font() { return g_font; }
HFONT ui_font_bold() { return g_fontBold ? g_fontBold : g_font; }
int ui_font_height() { return g_height > 0 ? g_height : 16; }
bool ui_font_oppo_loaded() { return g_oppo; }
const wchar_t* ui_font_face_name() { return g_face; }

}  // namespace ipsaudio