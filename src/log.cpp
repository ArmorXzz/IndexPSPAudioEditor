#include "log.hpp"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <ctime>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ipsaudio {
namespace {
std::string g_path;
std::FILE* g_fp = nullptr;

std::string dir_of(const std::string& p) {
    size_t k = p.find_last_of("\\/");
    return k == std::string::npos ? std::string() : p.substr(0, k);
}

void stamp(char* out, size_t n) {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::strftime(out, n, "%Y-%m-%d %H:%M:%S", &tm);
}
}  // namespace

const std::string& log_path() { return g_path; }

void log_init(const char* argv0) {
    if (g_fp) return;
    std::string dir = argv0 ? dir_of(argv0) : std::string();
    std::string cand = dir.empty() ? std::string("IndexPSPAudioEditor.log")
                                   : dir + "\\IndexPSPAudioEditor.log";
    std::FILE* f = std::fopen(cand.c_str(), "ab");
#if defined(_WIN32)
    if (!f) {
        char tmp[MAX_PATH] = {0};
        DWORD n = GetTempPathA(MAX_PATH, tmp);
        if (n > 0 && n < MAX_PATH) {
            cand.assign(tmp, tmp + n);
            if (!cand.empty() && cand.back() != '\\') cand.push_back('\\');
            cand += "IndexPSPAudioEditor.log";
            f = std::fopen(cand.c_str(), "ab");
        }
    }
#endif
    g_fp = f;
    g_path = cand;
    if (!g_fp) return;
    std::setvbuf(g_fp, nullptr, _IONBF, 0);
    char ts[32];
    stamp(ts, sizeof ts);
    std::fprintf(g_fp, "\n===== session %s =====\n", ts);
    std::fflush(g_fp);
}

void logf(const char* fmt, ...) {
    if (!g_fp) return;
    char ts[32];
    stamp(ts, sizeof ts);
    std::fprintf(g_fp, "[%s] ", ts);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(g_fp, fmt, ap);
    va_end(ap);
    std::fputc('\n', g_fp);
}

std::string hex_dump(const void* data, size_t n, size_t max) {
    const unsigned char* p = (const unsigned char*)data;
    size_t k = n < max ? n : max;
    std::string s;
    char b[4];
    for (size_t i = 0; i < k; ++i) {
        std::snprintf(b, sizeof b, "%02X ", p[i]);
        s += b;
    }
    if (k < n) s += "...";
    return s;
}

}  // namespace ipsaudio
