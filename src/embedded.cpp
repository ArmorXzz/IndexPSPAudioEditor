// Extracts the ATRAC3+ decoder that is embedded in the executable resources.
#include "embedded.hpp"

#include <cstdio>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "log.hpp"

namespace ipsaudio {

namespace {
// RT_RCDATA expands to a narrow MAKEINTRESOURCE unless UNICODE is defined, so
// spell the integer form out for the wide API.
const wchar_t* kRcData = MAKEINTRESOURCEW(10);
const wchar_t* kDecoderId = MAKEINTRESOURCEW(1);
}  // namespace

bool has_embedded_decoder() {
    return FindResourceW(nullptr, kDecoderId, kRcData) != nullptr;
}

std::wstring extract_embedded_decoder(const std::wstring& dir, std::string* err) {
    HRSRC res = FindResourceW(nullptr, kDecoderId, kRcData);
    if (!res) {
        if (err) *err = "decoder resource missing from this build";
        return std::wstring();
    }
    const DWORD size = SizeofResource(nullptr, res);
    HGLOBAL handle = LoadResource(nullptr, res);
    const void* data = handle ? LockResource(handle) : nullptr;
    if (!data || size == 0) {
        if (err) *err = "cannot load decoder resource";
        return std::wstring();
    }

    std::wstring base = dir;
    if (!base.empty() && (base.back() == L'\\' || base.back() == L'/')) base.pop_back();
    std::vector<std::wstring> candidates;
    if (!base.empty() && base != L".") candidates.push_back(base + L"\\ipsaudio_at3dec.exe");
    wchar_t tmp[MAX_PATH];
    if (GetTempPathW(MAX_PATH, tmp) > 0) {
        std::wstring t = tmp;
        if (!t.empty() && (t.back() == L'\\' || t.back() == L'/')) t.pop_back();
        candidates.push_back(t + L"\\ipsaudio_at3dec.exe");
    }

    for (const std::wstring& path : candidates) {
        FILE* f = _wfopen(path.c_str(), L"wb");
        if (!f) continue;
        const size_t wrote = fwrite(data, 1, size, f);
        fclose(f);
        if (wrote != size) {
            _wremove(path.c_str());
            continue;
        }
        logf("embedded: wrote decoder (%u bytes) to %ls", (unsigned)size, path.c_str());
        return path;
    }
    if (err) *err = "cannot write the embedded decoder to disk";
    return std::wstring();
}

}  // namespace ipsaudio