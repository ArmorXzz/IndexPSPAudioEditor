#include "marks.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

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

bool read_whole_file(const std::string& path, std::string* out) {
#ifdef _WIN32
    std::wstring wpath;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (n > 0) {
        wpath.resize(static_cast<std::size_t>(n));
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], n);
        wpath.resize(wcslen(wpath.c_str()));
    } else {
        n = MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0);
        if (n <= 0) return false;
        wpath.resize(static_cast<std::size_t>(n));
        MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &wpath[0], n);
        wpath.resize(wcslen(wpath.c_str()));
    }
    FILE* f = _wfopen(wpath.c_str(), L"rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out->clear();
    if (sz > 0) {
        out->resize(static_cast<std::size_t>(sz));
        const std::size_t got = std::fread(&(*out)[0], 1, out->size(), f);
        out->resize(got);
    }
    std::fclose(f);
    return true;
#else
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out->clear();
    if (sz > 0) {
        out->resize(static_cast<std::size_t>(sz));
        const std::size_t got = std::fread(&(*out)[0], 1, out->size(), f);
        out->resize(got);
    }
    std::fclose(f);
    return true;
#endif
}

bool write_whole_file(const std::string& path, const std::string& data, std::string* err) {
#ifdef _WIN32
    std::wstring wpath;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
    if (n > 0) {
        wpath.resize(static_cast<std::size_t>(n));
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wpath[0], n);
        wpath.resize(wcslen(wpath.c_str()));
    } else {
        n = MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0);
        if (n <= 0) {
            if (err) *err = "cannot convert the path";
            return false;
        }
        wpath.resize(static_cast<std::size_t>(n));
        MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &wpath[0], n);
        wpath.resize(wcslen(wpath.c_str()));
    }
    FILE* f = _wfopen(wpath.c_str(), L"wb");
    if (!f) {
        if (err) *err = "cannot open " + path + " for writing";
        return false;
    }
    const std::size_t put = data.empty() ? 0 : std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    if (put != data.size()) {
        if (err) *err = "short write to " + path;
        return false;
    }
    return true;
#else
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        if (err) *err = "cannot open " + path + " for writing";
        return false;
    }
    const std::size_t put = data.empty() ? 0 : std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    if (put != data.size()) {
        if (err) *err = "short write to " + path;
        return false;
    }
    return true;
#endif
}

}  // namespace

int Marks::get(const char* kind, int index, int sub) const {
    auto it = items_.find(key_of(kind, index, sub));
    return it == items_.end() ? 0 : it->second;
}

void Marks::set(const char* kind, int index, int sub, int value) {
    if (value < 1 || value > 3) {
        erase(kind, index, sub);
        return;
    }
    items_[key_of(kind, index, sub)] = value;
    dirty_ = true;
}

void Marks::erase(const char* kind, int index, int sub) {
    if (items_.erase(key_of(kind, index, sub))) dirty_ = true;
}

std::vector<Marks::Entry> Marks::entries() const {
    std::vector<Entry> out;
    out.reserve(items_.size());
    for (const auto& kv : items_) {
        Entry e;
        const std::size_t p1 = kv.first.find('\t');
        if (p1 == std::string::npos) continue;
        const std::size_t p2 = kv.first.find('\t', p1 + 1);
        if (p2 == std::string::npos) continue;
        e.kind = kv.first.substr(0, p1);
        e.index = std::atoi(kv.first.substr(p1 + 1, p2 - p1 - 1).c_str());
        e.sub = std::atoi(kv.first.substr(p2 + 1).c_str());
        e.value = kv.second;
        out.push_back(e);
    }
    return out;
}

std::string Marks::path_for(const std::string& data_path) {
    if (data_path.empty()) return std::string();
    return data_path + ".marks.txt";
}

bool Marks::load(const std::string& data_path) {
    items_.clear();
    dirty_ = false;
    const std::string path = path_for(data_path);
    if (path.empty()) return false;
    std::string text;
    if (!read_whole_file(path, &text)) return false;  // missing sidecar is fine
    std::size_t pos = 0;
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        pos = 3;
    while (pos < text.size()) {
        std::size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        // kind \t index \t sub \t value
        std::vector<std::string> f;
        std::size_t p = 0;
        while (true) {
            const std::size_t t = line.find('\t', p);
            if (t == std::string::npos) {
                f.push_back(line.substr(p));
                break;
            }
            f.push_back(line.substr(p, t - p));
            p = t + 1;
        }
        if (f.size() < 4) continue;
        const int idx = std::atoi(f[1].c_str());
        const int sub = std::atoi(f[2].c_str());
        const int val = std::atoi(f[3].c_str());
        if (val >= 1 && val <= 3) items_[key_of(f[0].c_str(), idx, sub)] = val;
    }
    return true;
}

bool Marks::save(const std::string& data_path, std::string* err) {
    const std::string path = path_for(data_path);
    if (path.empty()) {
        if (err) *err = "no data path";
        return false;
    }
    std::string text = "# IndexPSPAudioEditor marks v1\n";
    for (const auto& kv : items_) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "\t%d\n", kv.second);
        text += kv.first;
        text += buf;
    }
    if (!write_whole_file(path, text, err)) return false;
    dirty_ = false;
    return true;
}

}  // namespace ipsaudio