// UI fonts: OPPO Sans 4.0 (unmodified copy shipped in fonts\) for zh/en, a normal
// Japanese system face for ja.  Loaded privately, never installed system-wide.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace ipsaudio {

// Loads the private font (if present next to the exe) and builds the face for the
// current UI language.  Safe to call before any window exists.
void ui_font_init(const char* exePath);

// Rebuilds the face after a language change and releases the previous one.
void ui_font_refresh();

// Applies the current face to `top` and every child control.
void ui_font_apply(HWND top);

HFONT ui_font();          // base UI face
HFONT ui_font_bold();     // same family, bold
int ui_font_height();     // pixel height of the base face (for layout maths)

// True when the bundled OPPO Sans was registered; false means a system fallback.
bool ui_font_oppo_loaded();
const wchar_t* ui_font_face_name();

}  // namespace ipsaudio
