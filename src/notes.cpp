#include "notes.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ipsaudio {
namespace {

std::string key_of(const char* kind, int index, int sub) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s\t%d\t%d", kind ? kind : "", index, sub);
    return std::string(buf);
}

// Escapes backslash, tab, CR and LF with a backslash so one record stays on a
// single line.
std::string esc(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            default: out += c; break;
        }
    }
    return out;
}

std::string unesc(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            out += s[i];
            continue;
        }
        switch (s[++i]) {
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case '\\': out += '\\'; break;
            default: out += s[i]; break;
        }
    }
    return out;
}

bool read_whole_file(const std::string& path, std::string* out) {
#ifdef _WIN32
    // Paths handed to us may be UTF-8 or ANSI; try both.
    std::wstring wpath;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (n > 0) {
        wpath.resize(static_cast<std::size_t>(n));
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], n);
    } else {
        n = MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0);
        wpath.resize(static_cast<std::size_t>(n > 0 ? n : 0));
        if (n > 0) MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &wpath[0], n);
    }
    FILE* f = _wfopen(wpath.c_str(), L"rb");
#else
    FILE* f = std::fopen(path.c_str(), "rb");
#endif
    if (!f) return false;
    out->clear();
    char buf[4096];
    std::size_t got;
    while ((got = std::fread(buf, 1, sizeof(buf), f)) > 0) out->append(buf, got);
    std::fclose(f);
    return true;
}

bool write_whole_file(const std::string& path, const std::string& data) {
#ifdef _WIN32
    std::wstring wpath;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (n > 0) {
        wpath.resize(static_cast<std::size_t>(n));
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], n);
    } else {
        n = MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0);
        wpath.resize(static_cast<std::size_t>(n > 0 ? n : 0));
        if (n > 0) MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &wpath[0], n);
    }
    FILE* f = _wfopen(wpath.c_str(), L"wb");
#else
    FILE* f = std::fopen(path.c_str(), "wb");
#endif
    if (!f) return false;
    const bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    std::fclose(f);
    return ok;
}

}  // namespace

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return std::wstring();
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring(s.begin(), s.end());  // last resort: treat as bytes
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
#else
    return std::wstring(s.begin(), s.end());
#endif
}

std::string wide_to_utf8(const std::wstring& s) {
    if (s.empty()) return std::string();
#ifdef _WIN32
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0,
                                nullptr, nullptr);
    if (n <= 0) return std::string(s.begin(), s.end());
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n, nullptr,
                        nullptr);
    return out;
#else
    return std::string(s.begin(), s.end());
#endif
}

std::string Notes::path_for(const std::string& data_path) {
    if (data_path.empty()) return std::string();
    return data_path + ".notes.txt";
}

std::wstring Notes::get(const char* kind, int index, int sub) const {
    auto it = items_.find(key_of(kind, index, sub));
    return it == items_.end() ? std::wstring() : it->second;
}

void Notes::set(const char* kind, int index, int sub, const std::wstring& text) {
    const std::string key = key_of(kind, index, sub);
    if (text.empty()) {
        if (items_.erase(key) > 0) dirty_ = true;
        return;
    }
    auto it = items_.find(key);
    if (it != items_.end() && it->second == text) return;
    items_[key] = text;
    dirty_ = true;
}

void Notes::erase(const char* kind, int index, int sub) {
    if (items_.erase(key_of(kind, index, sub)) > 0) dirty_ = true;
}

bool Notes::load(const std::string& data_path) {
    items_.clear();
    dirty_ = false;
    const std::string path = path_for(data_path);
    std::string text;
    if (path.empty() || !read_whole_file(path, &text)) return true;  // no sidecar yet

    // Tolerate a UTF-8 BOM and CRLF line endings.
    std::size_t pos = 0;
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF)
        pos = 3;
    while (pos <= text.size()) {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        // kind \t index \t sub \t text
        std::size_t t1 = line.find('\t');
        if (t1 == std::string::npos) continue;
        std::size_t t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos) continue;
        std::size_t t3 = line.find('\t', t2 + 1);
        if (t3 == std::string::npos) continue;
        const std::string kind = line.substr(0, t1);
        const int index = std::atoi(line.substr(t1 + 1, t2 - t1 - 1).c_str());
        const int sub = std::atoi(line.substr(t2 + 1, t3 - t2 - 1).c_str());
        const std::string label = unesc(line.substr(t3 + 1));
        if (label.empty()) continue;
        items_[key_of(kind.c_str(), index, sub)] = utf8_to_wide(label);
    }
    return true;
}

std::vector<Notes::Entry> Notes::entries() const {
    std::vector<Entry> out;
    out.reserve(items_.size());
    for (const auto& kv : items_) {
        const std::size_t t1 = kv.first.find('\t');
        const std::size_t t2 = kv.first.find('\t', t1 == std::string::npos ? 0 : t1 + 1);
        if (t1 == std::string::npos || t2 == std::string::npos) continue;
        Entry e;
        e.kind = kv.first.substr(0, t1);
        e.index = std::atoi(kv.first.substr(t1 + 1, t2 - t1 - 1).c_str());
        e.sub = std::atoi(kv.first.substr(t2 + 1).c_str());
        e.label = kv.second;
        out.push_back(e);
    }
    return out;
}

bool Notes::save(const std::string& data_path, std::string* err) {
    const std::string path = path_for(data_path);
    if (path.empty()) {
        if (err) *err = "no data path";
        return false;
    }
    std::string text = "# IndexPSPAudioEditor notes v1\n";
    for (const auto& kv : items_) {
        // key is kind \t index \t sub
        const std::size_t t1 = kv.first.find('\t');
        const std::size_t t2 = kv.first.find('\t', t1 + 1);
        if (t1 == std::string::npos || t2 == std::string::npos) continue;
        text += kv.first.substr(0, t1);
        text += '\t';
        text += kv.first.substr(t1 + 1, t2 - t1 - 1);
        text += '\t';
        text += kv.first.substr(t2 + 1);
        text += '\t';
        text += esc(wide_to_utf8(kv.second));
        text += '\n';
    }
    if (!write_whole_file(path, text)) {
        if (err) *err = "cannot write " + path;
        return false;
    }
    dirty_ = false;
    return true;
}

}  // namespace ipsaudio