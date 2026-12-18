#include "bgm.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "log.hpp"
#include "notes.hpp"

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

std::uint32_t rd32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
std::uint16_t rd16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}
void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    if (at + 4 > b.size()) return;
    b[at + 0] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
    b[at + 2] = static_cast<std::uint8_t>(v >> 16);
    b[at + 3] = static_cast<std::uint8_t>(v >> 24);
}

std::size_t align_up(std::size_t v, std::size_t a) { return (v + a - 1) / a * a; }

bool fourcc(const std::uint8_t* p, const char* id) { return std::memcmp(p, id, 4) == 0; }

// ATRAC3plus sub-format GUID {E923AABF-CB58-4471-A119-FFFA01E4CE62}, stored with
// the first three fields little endian.
const std::uint8_t kAtrac3PlusGuid[16] = {0xBF, 0xAA, 0x23, 0xE9, 0x58, 0xCB, 0x71, 0x44,
                                          0xA1, 0x19, 0xFF, 0xFA, 0x01, 0xE4, 0xCE, 0x62};

bool read_file_bytes(const std::string& path, std::vector<std::uint8_t>* out) {
    FILE* f = nullptr;
#ifdef _WIN32
    FILE* probe = nullptr;
    (void)probe;
    std::wstring w = utf8_to_wide(path);
    // Fall back to the ANSI interpretation when the UTF-8 form does not exist.
    f = _wfopen(w.c_str(), L"rb");
    if (!f) {
        w.clear();
        const int n = MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0);
        if (n > 0) {
            w.resize(static_cast<std::size_t>(n));
            MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &w[0], n);
        }
        f = _wfopen(w.c_str(), L"rb");
    }
#else
    f = std::fopen(path.c_str(), "rb");
#endif
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n < 0) {
        std::fclose(f);
        return false;
    }
    out->resize(static_cast<std::size_t>(n));
    const std::size_t got = out->empty() ? 0 : std::fread(out->data(), 1, out->size(), f);
    std::fclose(f);
    return got == out->size();
}

// Temporary files live outside the game directory: PSPSND/PSPBGM are often read
// from a folder the current user cannot write to.
std::string temp_dir() {
#ifdef _WIN32
    wchar_t w[MAX_PATH + 1] = {0};
    const DWORD n = GetTempPathW(MAX_PATH + 1, w);
    if (n > 0 && n <= MAX_PATH) {
        const int need = WideCharToMultiByte(CP_UTF8, 0, w, (int)n, nullptr, 0, nullptr, nullptr);
        if (need > 0) {
            std::string out(static_cast<std::size_t>(need), '\0');
            WideCharToMultiByte(CP_UTF8, 0, w, (int)n, &out[0], need, nullptr, nullptr);
            while (!out.empty() && (out.back() == '\\' || out.back() == '/')) out.pop_back();
            if (!out.empty()) return out;
        }
    }
    return ".";
#else
    const char* t = std::getenv("TMPDIR");
    return (t && *t) ? t : "/tmp";
#endif
}

bool write_file_bytes(const std::string& path, const std::vector<std::uint8_t>& data) {
#ifdef _WIN32
    std::wstring w = utf8_to_wide(path);
    FILE* f = _wfopen(w.c_str(), L"wb");
    if (!f) {
        const int n = MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0);
        if (n > 0) {
            w.resize(static_cast<std::size_t>(n));
            MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &w[0], n);
            f = _wfopen(w.c_str(), L"wb");
        }
    }
#else
    FILE* f = std::fopen(path.c_str(), "wb");
#endif
    if (!f) return false;
    const bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    std::fclose(f);
    return ok;
}

// Pick the first writable scratch directory: %TEMP% may point at a folder this
// account cannot write to, and the game directory is often read-only.
std::string choose_temp_dir(const std::string& preferred) {
    std::vector<std::string> cand;
    cand.push_back(temp_dir());
    if (!preferred.empty()) cand.push_back(preferred);
    cand.push_back(".");
    for (const std::string& c : cand) {
        if (c.empty()) continue;
        const std::string probe = c + "\\__indexpspaudio_probe.tmp";
        if (!write_file_bytes(probe, std::vector<std::uint8_t>())) continue;
        std::remove(probe.c_str());
        return c;
    }
    return ".";
}

#ifdef _WIN32
std::wstring quote_arg(const std::string& a) {
    std::wstring w = utf8_to_wide(a);
    std::wstring out = L"\"";
    for (wchar_t c : w) {
        if (c == L'"') out += L'\\';
        out += c;
    }
    out += L"\"";
    return out;
}

bool run_tool(const std::string& exe, const std::vector<std::string>& args, std::string* err) {
    std::wstring cmd = quote_arg(exe);
    for (const auto& a : args) {
        cmd += L' ';
        cmd += quote_arg(a);
    }
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si;
    std::memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi;
    std::memset(&pi, 0, sizeof(pi));
    BOOL started = CreateProcessW(utf8_to_wide(exe).c_str(), buf.data(), nullptr, nullptr, FALSE,
                                  CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (!started) {
        // Some environments refuse a direct spawn (sandbox rules, restricted ACLs).
        // Going through the shell's launcher works there and is otherwise equivalent,
        // so it is only used as a fallback.
        std::wstring sh = L"cmd.exe /c \"" + cmd + L"\"";
        std::vector<wchar_t> buf2(sh.begin(), sh.end());
        buf2.push_back(L'\0');
        started = CreateProcessW(nullptr, buf2.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                                 nullptr, nullptr, &si, &pi);
        if (started) {
            logf("tool: spawned via cmd.exe fallback: %s", exe.c_str());
        } else {
            const DWORD e = GetLastError();
            wchar_t wm[512];
            wm[0] = 0;
            FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0,
                           wm, 512, nullptr);
            char mb[1024];
            std::snprintf(mb, sizeof(mb), "cannot start %s (win32 err %lu: %ls)", exe.c_str(),
                          static_cast<unsigned long>(e), wm);
            if (err) *err = mb;
            logf("tool: %s", mb);
            return false;
        }
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (code != 0) {
        if (err) {
            char m[128];
            std::snprintf(m, sizeof(m), "ffmpeg exited with %lu", static_cast<unsigned long>(code));
            *err = m;
        }
        return false;
    }
    return true;
}

// The bundled at3dec hands its argv through the C runtime's ANSI conversion, so
// its FFmpeg input layer cannot open a path containing non-ASCII characters on a
// GBK Windows install (the bytes are not valid UTF-8).  The destination may also
// be any CJK name the user typed.  Whenever either side is non-ASCII the decode
// runs inside an ASCII scratch directory and the finished files are moved into
// place with the wide Win32 API.
bool path_is_ascii(const std::string& s) {
    for (unsigned char c : s) {
        if (c >= 0x80) return false;
    }
    return true;
}

bool move_file_replace(const std::string& from, const std::string& to) {
    const std::wstring wf = utf8_to_wide(from);
    const std::wstring wt = utf8_to_wide(to);
    if (MoveFileExW(wf.c_str(), wt.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
        return true;
    // Fallback for filesystems where MoveFileExW is unavailable: copy through
    // the wide helpers and drop the scratch file.
    std::vector<std::uint8_t> data;
    if (!read_file_bytes(from, &data)) return false;
    if (!write_file_bytes(to, data)) return false;
    DeleteFileW(wf.c_str());
    return true;
}

// ASCII writable scratch directory for tool I/O.  %TEMP% is normally ASCII even
// on CJK systems; when it is not, fall back to the editor's own folder.
std::string ascii_scratch_dir() {
    std::vector<std::string> cand;
    const std::string t = temp_dir();
    if (t != "." && path_is_ascii(t)) cand.push_back(t);
    wchar_t exe[MAX_PATH + 1] = {0};
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH + 1);
    if (n > 0 && n <= MAX_PATH) {
        const std::wstring w(exe, n);
        const std::size_t p = w.find_last_of(L"\\/");
        if (p != std::wstring::npos) {
            const std::string d = wide_to_utf8(w.substr(0, p));
            if (!d.empty() && path_is_ascii(d)) cand.push_back(d);
        }
    }
    for (const std::string& c : cand) {
        const std::string probe = c + "\\__indexpspaudio_probe.tmp";
        if (write_file_bytes(probe, std::vector<std::uint8_t>())) {
            DeleteFileW(utf8_to_wide(probe).c_str());
            return c;
        }
    }
    return std::string();
}

std::string scratch_leaf(const char* ext) {
    static long seq = 0;
    char name[96];
    std::snprintf(name, sizeof(name), "ipsaudio_%lu_%ld%s",
                  static_cast<unsigned long>(GetCurrentProcessId()), ++seq, ext);
    return name;
}
#endif

}  // namespace

std::uint32_t BgmTrack::blocks() const {
    if (block_align == 0) return 0;
    return static_cast<std::uint32_t>(data_size / block_align);
}
double BgmTrack::duration() const {
    if (rate == 0) return 0.0;
    return static_cast<double>(total_samples) / static_cast<double>(rate);
}
double BgmTrack::blocks_duration() const {
    if (rate == 0) return 0.0;
    return static_cast<double>(blocks()) * 2048.0 / static_cast<double>(rate);
}
std::uint32_t BgmTrack::music_loop_start() const {
    return loop_start > bias ? loop_start - bias : 0;
}
std::uint32_t BgmTrack::music_loop_end() const {
    return loop_end > bias ? loop_end - bias : 0;
}
double BgmTrack::intro_seconds() const {
    if (rate == 0 || !has_smpl) return 0.0;
    return static_cast<double>(music_loop_start()) / static_cast<double>(rate);
}
double BgmTrack::loop_seconds() const {
    if (rate == 0 || !has_smpl) return 0.0;
    const std::uint32_t a = music_loop_start();
    const std::uint32_t b = music_loop_end();
    return b >= a ? static_cast<double>(b - a + 1) / static_cast<double>(rate) : 0.0;
}

bool Psbgm::looks_like(const std::uint8_t* d, std::size_t n) {
    if (!d || n < 0x18) return false;
    const std::uint32_t count = rd32(d + 0x00);
    const std::uint32_t chunk = rd32(d + 0x04);
    const std::uint32_t scale = rd32(d + 0x08);
    const std::uint32_t shift = rd32(d + 0x0C);
    const std::uint32_t mask = rd32(d + 0x10);
    if (chunk != kChunk || scale != kScale || shift != kShift || mask != kMask) return false;
    if (count == 0 || count > 4096) return false;
    if (0x14 + 4ull * count > n) return false;
    // At least the first slot must start with a RIFF header.
    const std::uint32_t e = rd32(d + 0x14);
    const std::size_t off = static_cast<std::size_t>(e >> shift) * chunk;
    return off + 12 <= n && fourcc(d + off, "RIFF") && fourcc(d + off + 8, "WAVE");
}

bool Psbgm::looks_like_file(const std::string& path) {
    // The header plus the first slot header is enough to tell PSPBGM from PSPSND.
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::uint8_t buf[0x8000];
    const std::size_t n = std::fread(buf, 1, sizeof(buf), f);
    std::fclose(f);
    return looks_like(buf, n);
}

bool Psbgm::load(const std::string& path, std::string* err) {
    std::vector<std::uint8_t> buf;
    if (!read_file_bytes(path, &buf)) {
        if (err) *err = "cannot read " + path;
        logf("bgm: cannot read '%s'", path.c_str());
        return false;
    }
    if (!load_memory(std::move(buf), err)) return false;
    path_ = path;
    return true;
}

bool Psbgm::load_memory(std::vector<std::uint8_t> data, std::string* err) {
    data_ = std::move(data);
    tracks_.clear();
    over_.clear();
    raw_ = false;
    if (!looks_like(data_.data(), data_.size())) {
        if (err) *err = "not a PSPBGM container";
        logf("bgm: header mismatch size=%zu", data_.size());
        return false;
    }
    if (!parse(err)) return false;
    logf("bgm: %zu tracks, size=%zu", tracks_.size(), data_.size());
    return true;
}

bool Psbgm::parse(std::string* err) {
    const std::uint32_t count = rd32(data_.data() + 0x00);
    const std::uint32_t chunk = rd32(data_.data() + 0x04);
    const std::uint32_t scale = rd32(data_.data() + 0x08);
    const std::uint32_t shift = rd32(data_.data() + 0x0C);
    const std::uint32_t mask = rd32(data_.data() + 0x10);
    std::size_t prev_end = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t e = rd32(data_.data() + 0x14 + 4ull * i);
        BgmTrack t;
        t.index = static_cast<int>(i);
        t.off = static_cast<std::size_t>(e >> shift) * chunk;
        t.cap = static_cast<std::size_t>(e & mask) * scale;
        if (t.off < prev_end || t.off > data_.size() || t.cap > data_.size() - t.off) {
            if (err) *err = "track table out of range at index " + std::to_string(i);
            return false;
        }
        prev_end = t.off + t.cap;
        parse_track(&t);
        tracks_.push_back(t);
    }
    base_count_ = tracks_.size();
    return true;
}

void Psbgm::parse_track(BgmTrack* t) const {
    if (!t || t->off > data_.size()) return;
    const std::uint8_t* base = data_.data() + t->off;
    const std::size_t avail = std::min<std::size_t>(t->cap, data_.size() - t->off);
    parse_image(base, avail, t);
}

void Psbgm::parse_image(const std::uint8_t* base, std::size_t avail, BgmTrack* t) const {
    // Reset the dynamic fields so a re-parse (refresh_track) starts clean.
    t->riff_ok = false;
    t->riff_size = 0;
    t->size = 0;
    t->format_tag = 0;
    t->channels = 0;
    t->bits = 0;
    t->block_align = 0;
    t->rate = 0;
    t->avg_bytes = 0;
    t->extensible = false;
    t->atrac3plus = false;
    t->has_fact = false;
    t->total_samples = 0;
    t->bias = 0;
    t->has_smpl = false;
    t->smpl_off = 0;
    t->loop_start = 0;
    t->loop_end = 0;
    t->data_off = 0;
    t->data_size = 0;
    if (avail < 12 || !fourcc(base, "RIFF") || !fourcc(base + 8, "WAVE")) return;
    t->riff_ok = true;
    t->riff_size = rd32(base + 4);
    t->size = std::min<std::size_t>(static_cast<std::size_t>(t->riff_size) + 8, avail);

    std::size_t p = 12;
    while (p + 8 <= t->size) {
        const std::uint8_t* h = base + p;
        const std::uint32_t sz = rd32(h + 4);
        const std::size_t payload = p + 8;
        if (payload > t->size) break;
        const std::size_t room = t->size - payload;
        if (fourcc(h, "fmt ")) {
            if (sz >= 16 && sz <= room) {
                t->format_tag = rd16(base + payload + 0);
                t->channels = rd16(base + payload + 2);
                t->rate = rd32(base + payload + 4);
                t->avg_bytes = rd32(base + payload + 8);
                t->block_align = rd16(base + payload + 12);
                t->bits = rd16(base + payload + 14);
                if (t->format_tag == 0xFFFE && sz >= 40) {
                    t->extensible = true;
                    t->atrac3plus = std::memcmp(base + payload + 24, kAtrac3PlusGuid, 16) == 0;
                    t->format_tag = rd16(base + payload + 24);
                }
            }
        } else if (fourcc(h, "fact")) {
            if (sz >= 4 && sz <= room) {
                t->has_fact = true;
                t->total_samples = rd32(base + payload);
                t->bias = sz >= 8 ? rd32(base + payload + 4) : 0;
            }
        } else if (fourcc(h, "smpl")) {
            if (sz >= 60 && sz <= room) {
                t->has_smpl = true;
                // Image-relative, so the same code works for stored and staged images.
                t->smpl_off = static_cast<std::uint32_t>(payload);
                const std::uint32_t loops = rd32(base + payload + 28);
                if (loops >= 1) {
                    t->loop_start = rd32(base + payload + 36 + 8);
                    t->loop_end = rd32(base + payload + 36 + 12);
                }
            }
        } else if (fourcc(h, "data")) {
            t->data_off = payload;
            t->data_size = std::min<std::size_t>(sz, room);
        }
        if (fourcc(h, "data")) break;  // data is last in practice
        p = payload + sz + (sz & 1);
    }
}

void Psbgm::refresh_track(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= tracks_.size()) return;
    BgmTrack& t = tracks_[static_cast<std::size_t>(index)];
    auto it = over_.find(index);
    if (it != over_.end()) {
        parse_image(it->second.data(), it->second.size(), &t);
    } else if (static_cast<std::size_t>(index) < base_count_) {
        parse_track(&t);
    } else {
        // An appended track without pending image no longer exists; leave it empty
        // (unstage() drops such tracks entirely).
        BgmTrack empty;
        empty.index = t.index;
        empty.off = 0;
        empty.cap = 0;
        t = empty;
    }
}

const BgmTrack* Psbgm::track(int index) const {
    if (index < 0 || static_cast<std::size_t>(index) >= tracks_.size()) return nullptr;
    return &tracks_[static_cast<std::size_t>(index)];
}

std::vector<std::uint8_t> Psbgm::track_image(int index) const {
    auto it = over_.find(index);
    if (it != over_.end()) return it->second;
    const BgmTrack* t = track(index);
    if (!t || !t->riff_ok) return std::vector<std::uint8_t>();
    const std::size_t n = std::min(t->size, data_.size() - t->off);
    return std::vector<std::uint8_t>(data_.begin() + t->off, data_.begin() + t->off + n);
}

bool Psbgm::extract(int index, const std::string& out_path, std::string* err) const {
    const std::vector<std::uint8_t> img = track_image(index);
    if (img.empty()) {
        if (err) *err = "track " + std::to_string(index) + " has no RIFF image";
        return false;
    }
    if (!write_file_bytes(out_path, img)) {
        if (err) *err = "cannot write " + out_path;
        return false;
    }
    return true;
}

namespace {
// Inserts a single forward-loop `smpl` chunk right before the `data` chunk so that
// tracks which played once (no smpl chunk) can carry A-B loop points too.  The loop
// values are raw decoder-stream positions (bias included).
bool insert_smpl_chunk(std::vector<std::uint8_t>& img, std::uint32_t rate,
                       std::uint32_t raw_start, std::uint32_t raw_end, std::string* err) {
    const std::uint32_t riff_size = rd32(img.data() + 4);
    if (riff_size + 8 > img.size()) {
        if (err) *err = "RIFF size does not fit in the image";
        return false;
    }
    std::size_t p = 12;
    std::size_t data_pos = 0;
    bool found = false;
    while (p + 8 <= img.size()) {
        const std::uint32_t sz = rd32(img.data() + p + 4);
        if (fourcc(img.data() + p, "data")) {
            data_pos = p;
            found = true;
            break;
        }
        p = p + 8 + sz + (sz & 1);
    }
    if (!found) {
        if (err) *err = "data chunk not found";
        return false;
    }
    // 8-byte chunk header + 60-byte payload (one loop entry at +36).
    std::vector<std::uint8_t> chunk(68, 0);
    std::memcpy(chunk.data(), "smpl", 4);
    put32(chunk, 4, 60);
    put32(chunk, 8 + 8, rate ? static_cast<std::uint32_t>(1000000000ull / rate) : 22676u);
    put32(chunk, 8 + 12, 60);  // midi unity note
    put32(chunk, 8 + 28, 1);   // one sample loop
    put32(chunk, 8 + 36 + 4, 0);  // forward loop
    put32(chunk, 8 + 36 + 8, raw_start);
    put32(chunk, 8 + 36 + 12, raw_end);
    img.insert(img.begin() + (ptrdiff_t)data_pos, chunk.begin(), chunk.end());
    put32(img, 4, riff_size + 68);
    return true;
}
}  // namespace

bool Psbgm::set_loop(int index, std::uint32_t music_start, std::uint32_t music_end,
                     std::string* err) {
    const BgmTrack* t = track(index);
    if (!t) {
        if (err) *err = "track index out of range";
        return false;
    }
    // Work on a private copy so a rejected edit leaves nothing staged.
    std::vector<std::uint8_t> img = track_image(index);
    if (img.empty()) {
        if (err) *err = "track has no image";
        return false;
    }
    std::uint32_t bias = t->bias;
    const std::uint64_t limit = t->total_samples;
    if (music_start > music_end || music_end >= limit) {
        if (err) {
            *err = "loop points out of range: need 0 <= start <= end < " + std::to_string(limit);
        }
        return false;
    }
    if (!t->has_smpl) {
        // A track that played once (no smpl chunk) gets a one-loop smpl chunk in
        // front of data, so A-B loop points can be set on it too.
        if (!insert_smpl_chunk(img, t->rate, music_start + bias, music_end + bias, err))
            return false;
        over_[index] = std::move(img);
        refresh_track(index);
        logf("bgm: add smpl + stage loop track %d [%u, %u] music", index, music_start, music_end);
        return true;
    }
    const std::size_t rel = static_cast<std::size_t>(t->smpl_off);
    if (rel + 60 > img.size()) {
        if (err) *err = "smpl chunk out of range";
        return false;
    }
    put32(img, rel + 36 + 8, static_cast<std::uint32_t>(music_start + bias));
    put32(img, rel + 36 + 12, static_cast<std::uint32_t>(music_end + bias));
    over_[index] = std::move(img);
    refresh_track(index);
    logf("bgm: stage loop track %d [%u, %u] music (%u, %u raw)", index, music_start, music_end,
         music_start + bias, music_end + bias);
    return true;
}

bool Psbgm::replace(int index, const std::string& at3_path, std::string* err) {
    std::vector<std::uint8_t> img;
    if (!read_file_bytes(at3_path, &img)) {
        if (err) *err = "cannot read " + at3_path;
        return false;
    }
    const std::string src = at3_path;
    if (!replace_bytes(index, std::move(img), err)) return false;
    logf("bgm: stage replace track %d from '%s'", index, src.c_str());
    return true;
}

bool Psbgm::replace_bytes(int index, std::vector<std::uint8_t> image, std::string* err) {
    const BgmTrack* t = track(index);
    if (!t) {
        if (err) *err = "track index out of range";
        return false;
    }
    if (image.size() < 12 || !fourcc(image.data(), "RIFF") || !fourcc(image.data() + 8, "WAVE")) {
        if (err) *err = "not a RIFF/WAVE file";
        return false;
    }
    const std::size_t riff_size = rd32(image.data() + 4);
    if (riff_size + 8 > image.size()) {
        if (err) *err = "RIFF size does not fit in the file";
        return false;
    }
    // Validate the stream really is ATRAC3+ and carries fact/data.
    bool fmt_ok = false, at3p = false, fact = false, data = false;
    std::size_t p = 12;
    while (p + 8 <= riff_size + 8) {
        const std::uint32_t sz = rd32(image.data() + p + 4);
        const std::size_t payload = p + 8;
        if (payload > riff_size + 8) break;
        if (fourcc(image.data() + p, "fmt ") && sz >= 40 && payload + 40 <= image.size()) {
            fmt_ok = true;
            const std::uint16_t tag = rd16(image.data() + payload);
            if (tag == 0xFFFE) {
                at3p = std::memcmp(image.data() + payload + 24, kAtrac3PlusGuid, 16) == 0;
            }
        } else if (fourcc(image.data() + p, "fact")) {
            fact = sz >= 4;
        } else if (fourcc(image.data() + p, "data")) {
            data = true;
        }
        p = payload + sz + (sz & 1);
    }
    if (!fmt_ok || !at3p) {
        if (err) *err = "not an ATRAC3plus WAVE (fmt/GUID mismatch)";
        return false;
    }
    if (!fact) {
        if (err) *err = "missing fact chunk (encode with at3tool -e)";
        return false;
    }
    if (!data) {
        if (err) *err = "missing data chunk";
        return false;
    }
    // Trim to the declared RIFF image and 16-byte align the slot capacity.
    image.resize(riff_size + 8);
    over_[index] = std::move(image);
    refresh_track(index);
    return true;
}

bool Psbgm::staged(int index) const { return over_.find(index) != over_.end(); }

void Psbgm::clear_pending() {
    over_.clear();
    if (tracks_.size() > base_count_) tracks_.resize(base_count_);
    for (std::size_t i = 0; i < tracks_.size(); ++i) refresh_track(static_cast<int>(i));
}

void Psbgm::unstage(int index) {
    if (index < 0) return;
    over_.erase(index);
    if (static_cast<std::size_t>(index) < base_count_) {
        refresh_track(index);
    } else if (static_cast<std::size_t>(index) < tracks_.size()) {
        // Appended tracks live at the tail; dropping one drops the tracks after it.
        for (std::size_t i = static_cast<std::size_t>(index); i < tracks_.size(); ++i)
            over_.erase(static_cast<int>(i));
        tracks_.resize(static_cast<std::size_t>(index));
    }
}

std::vector<std::pair<int, std::vector<std::uint8_t>>> Psbgm::staged_images() const {
    std::vector<std::pair<int, std::vector<std::uint8_t>>> out;
    out.reserve(over_.size());
    for (const auto& kv : over_) out.emplace_back(kv.first, kv.second);
    return out;
}

bool Psbgm::restore_staged(int index, std::vector<std::uint8_t> image, std::string* err) {
    if (tracks_.empty()) {
        if (err) *err = "nothing loaded";
        return false;
    }
    if (index < 0) {
        if (err) *err = "bad track index";
        return false;
    }
    if (image.size() < 44 || std::memcmp(image.data(), "RIFF", 4) != 0 ||
        std::memcmp(image.data() + 8, "WAVE", 4) != 0) {
        if (err) *err = "staged image is not a RIFF/WAVE file";
        return false;
    }
    if (static_cast<std::size_t>(index) > tracks_.size()) {
        if (err) *err = "staged image is outside the track table";
        return false;
    }
    if (static_cast<std::size_t>(index) == tracks_.size()) {
        BgmTrack t;
        t.index = index;
        tracks_.push_back(t);
    }
    over_[index] = std::move(image);
    refresh_track(index);
    return true;
}

bool Psbgm::append_track(const std::string& wav, std::uint32_t rate, std::int64_t loop_start,
                          std::int64_t loop_end, const std::string& at3tool, std::string* err,
                          ProgressFn progress, void* ctx, const LoudnessCond* loudness,
                          LoudnessResult* loudness_result) {
    if (loudness_result) *loudness_result = LoudnessResult();
    if (tracks_.empty()) {
        if (err) *err = "nothing loaded";
        return false;
    }
    if (rate < 8000 || rate > 48000) {
        if (err) *err = "unsupported sample rate for ATRAC3+";
        return false;
    }
    const std::size_t slash = path_.find_last_of("\\/");
    const std::string dir =
        (slash == std::string::npos) ? std::string() : path_.substr(0, slash + 1);
    const std::string tmp_wav = choose_temp_dir("") + "\\indexpspaudio_append.tmp.wav";
    const std::string tmp_at3 = dir + "ipsaudio_append.tmp.at3";
    std::uint32_t frames = 0;
    if (!wav_to_at3_input(wav, rate, tmp_wav, &frames, err, progress, ctx, loudness,
                          loudness_result)) {
        std::remove(tmp_wav.c_str());
        return false;
    }
    std::uint32_t total = 0;
    const bool enc = encode_at3(at3tool, tmp_wav, tmp_at3, loop_start, loop_end, &total, err,
                                progress, ctx);
    std::remove(tmp_wav.c_str());
    if (!enc) {
        std::remove(tmp_at3.c_str());
        return false;
    }
    std::vector<std::uint8_t> image;
    if (!read_file_bytes(tmp_at3, &image)) {
        std::remove(tmp_at3.c_str());
        if (err) *err = "cannot read the encoded track";
        return false;
    }
    std::remove(tmp_at3.c_str());
    if (image.size() < 12) {
        if (err) *err = "encoder produced no data";
        return false;
    }
    BgmTrack t;
    t.index = (int)tracks_.size();
    t.off = 0;
    t.cap = 0;
    tracks_.push_back(t);
    over_[t.index] = std::move(image);
    refresh_track(t.index);
    logf("append: track %d rate=%u frames=%u bytes=%zu", t.index, rate, total, over_[t.index].size());
    return true;
}

std::vector<std::uint8_t> Psbgm::rebuild() const {
    const std::size_t n = tracks_.size();
    if (n == 0) return std::vector<std::uint8_t>();

    std::vector<std::vector<std::uint8_t>> images(n);
    for (std::size_t i = 0; i < n; ++i) images[i] = track_image(static_cast<int>(i));

    std::vector<std::size_t> off(n, 0), cap(n, 0);
    std::size_t pos = align_up(0x14 + 4 * (n + 1), kChunk);
    for (std::size_t i = 0; i < n; ++i) {
        off[i] = pos;
        // Capacity is expressed in units of `scale`, and the slot must start on
        // a chunk boundary, so round the image up to a multiple of 16 bytes.
        cap[i] = align_up(images[i].size(), kScale);
        if (cap[i] / kScale > kMask) cap[i] = static_cast<std::size_t>(kMask) * kScale;
        pos = align_up(pos + cap[i], kChunk);
    }
    const std::size_t total = pos;

    std::vector<std::uint8_t> out(total, 0);
    put32(out, 0x00, static_cast<std::uint32_t>(n));
    put32(out, 0x04, kChunk);
    put32(out, 0x08, kScale);
    put32(out, 0x0C, kShift);
    put32(out, 0x10, kMask);
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint32_t e = (static_cast<std::uint32_t>(off[i] / kChunk) << kShift) |
                                static_cast<std::uint32_t>(cap[i] / kScale);
        put32(out, 0x14 + 4 * i, e);
        if (!images[i].empty()) std::memcpy(out.data() + off[i], images[i].data(), images[i].size());
    }
    return out;
}

bool Psbgm::commit(const std::string& out_path, std::string* err) {
    const std::vector<std::uint8_t> out = rebuild();
    if (out.empty()) {
        if (err) *err = "nothing to write";
        return false;
    }
    if (!write_file_bytes(out_path, out)) {
        if (err) *err = "cannot write " + out_path;
        return false;
    }
    logf("bgm: wrote %zu bytes to '%s'", out.size(), out_path.c_str());
    // Reload so the in-memory state matches the file on disk.
    std::string e;
    if (!load(out_path, &e)) {
        if (err) *err = "reload failed: " + e;
        return false;
    }
    return true;
}

Psbgm::DecoderKind Psbgm::kind_of(const std::string& path) {
    if (path.empty()) return DecoderKind::None;
    std::string lower;
    lower.reserve(path.size());
    for (char c : path) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    // A bare name such as "at3tool" (PATH lookup) counts as at3tool as well.
    if (lower.find("at3tool") != std::string::npos || lower.find("at9tool") != std::string::npos) {
        return DecoderKind::At3Tool;
    }
    return DecoderKind::Ffmpeg;
}

Psbgm::Decoder Psbgm::find_decoder(const std::string& exe_dir, const std::string& preferred) {
    Decoder d;
#ifdef _WIN32
    auto accept = [&d](const std::string& p) -> bool {
        if (p.empty()) return false;
        // Existence check only: some environments deny reading files under
        // Program Files, but the tool may still be executed from there.
        const std::wstring w = utf8_to_wide(p);
        const DWORD attrs = GetFileAttributesW(w.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) return false;
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) return false;
        d.path = p;
        d.kind = kind_of(p);
        return true;
    };
    if (!preferred.empty() && accept(preferred)) return d;

    const char* rel[] = {"\\ffmpeg.exe", "\\..\\ffmpeg.exe", "\\tools\\ffmpeg.exe",
                         "\\bin\\ffmpeg.exe", "\\at3tool.exe", "\\..\\at3tool.exe",
                         "\\tools\\at3tool.exe", "\\bin\\at3tool.exe"};
    for (const char* r : rel) {
        if (accept(exe_dir + r)) return d;
    }

    for (const wchar_t* name : {L"ffmpeg.exe", L"at3tool.exe"}) {
        wchar_t buf[MAX_PATH * 2];
        const DWORD got = SearchPathW(nullptr, name, nullptr, MAX_PATH * 2, buf, nullptr);
        if (got > 0 && got < MAX_PATH * 2) {
            if (accept(wide_to_utf8(std::wstring(buf, buf + got)))) return d;
        }
    }

    // Typical install locations of the AT9/AT3 converter (it is portable, so
    // check every fixed drive).
    const char* suffixes[] = {
        ":\\Program Files\\AT9_AT3_ Converter\\at3tool\\at3tool.exe",
        ":\\Program Files (x86)\\AT9_AT3_ Converter\\at3tool\\at3tool.exe",
        ":\\Program Files\\AT9&AT3_ Converter\\ATRAC\\PSP_at3tool.exe",
        ":\\Program Files (x86)\\AT9&AT3_ Converter\\ATRAC\\PSP_at3tool.exe",
        ":\\AT9_AT3_ Converter\\at3tool\\at3tool.exe",
    };
    for (const char* drive : {"C", "D", "E", "F", "G", "H"}) {
        for (const char* s : suffixes) {
            if (accept(std::string(drive) + s)) return d;
        }
    }
#else
    (void)exe_dir;
    (void)preferred;
#endif
    return d;
}

bool Psbgm::decode_wav(int index, const Decoder& dec, const std::string& out_wav,
                       std::string* err, const std::string* keep_at3) const {
    const BgmTrack* t = track(index);
    if (!t || !t->riff_ok) {
        if (err) *err = "track has no RIFF image";
        return false;
    }
    if (!dec.ok()) {
        if (err) *err = "no ATRAC3+ decoder available (ffmpeg.exe or at3tool.exe)";
        return false;
    }
#ifdef _WIN32
    // keep_at3 != nullptr: the caller wants the extracted ATRAC3+ RIFF kept at
    // that path ("also export the AT3").  Otherwise it is a throwaway that must
    // be removed once decoding finishes.
    const bool ascii_targets = path_is_ascii(out_wav) && (!keep_at3 || path_is_ascii(*keep_at3));
    std::string work_at3;
    std::string work_wav;
    if (ascii_targets) {
        work_at3 = keep_at3 ? *keep_at3 : (out_wav + ".src.at3");
        work_wav = out_wav;
    } else {
        const std::string scratch = ascii_scratch_dir();
        if (scratch.empty()) {
            if (err) *err = "no ASCII scratch directory available for decoding";
            return false;
        }
        work_at3 = scratch + "\\" + scratch_leaf(".at3");
        work_wav = scratch + "\\" + scratch_leaf(".wav");
    }
    auto cleanup = [&]() {
        if (keep_at3 && ascii_targets) return;  // asked to keep it at its destination
        DeleteFileW(utf8_to_wide(work_at3).c_str());
        if (!ascii_targets) DeleteFileW(utf8_to_wide(work_wav).c_str());
    };
    if (!extract(index, work_at3, err)) {
        cleanup();
        return false;
    }
    std::string e;
    bool ok = false;
    if (dec.kind == DecoderKind::Embedded) {
        // at3dec <in.at3> <out.wav>: the decoder shipped inside the editor.
        // Cap at fact[0] samples: the RIFF image carries block padding past the
        // musical end, and decoding it would append garbage to the preview.
        const std::vector<std::string> dec_args = {work_at3, work_wav,
                                                  std::to_string(t->total_samples)};
        ok = run_tool(dec.path, dec_args, &e);
    } else if (dec.kind == DecoderKind::At3Tool) {
        // "-repeat 1" makes at3tool write exactly fact[0] samples (the default
        // appends one loop iteration).
        ok = run_tool(dec.path, {"-d", "-repeat", "1", work_at3, work_wav}, &e);
    } else {
        ok = run_tool(dec.path,
                      {"-y", "-v", "error", "-i", work_at3, "-map_metadata", "-1", "-f", "wav",
                       work_wav},
                      &e);
    }
    if (!ok) {
        cleanup();
        if (err) *err = e;
        return false;
    }
    if (!ascii_targets) {
        if (keep_at3 && !move_file_replace(work_at3, *keep_at3)) {
            cleanup();
            if (err) *err = "cannot write " + *keep_at3;
            return false;
        }
        if (!move_file_replace(work_wav, out_wav)) {
            cleanup();
            if (err) *err = "cannot write " + out_wav;
            return false;
        }
    }
    cleanup();
    return true;
#else
    (void)dec;
    (void)keep_at3;
    if (err) *err = "decoding requires Windows";
    return false;
#endif
}

namespace {

// Slices a 16-bit PCM WAV: intro + loop body * loops + tail.  Sample indices are
// PCM frames (per channel); the result keeps the channel layout of the decoder
// output, so a stereo ATRAC3+ track stays stereo.
bool splice_wav_loop(const std::string& in_path, const std::string& out_path,
                     std::uint32_t loop_start, std::uint32_t loop_end_incl, int loops,
                     std::string* err) {
    std::vector<std::uint8_t> src;
    if (!read_file_bytes(in_path, &src) || src.size() < 44) {
        if (err) *err = "cannot read " + in_path;
        return false;
    }
    if (std::memcmp(src.data(), "RIFF", 4) != 0 || std::memcmp(src.data() + 8, "WAVE", 4) != 0) {
        if (err) *err = "not a RIFF/WAVE file: " + in_path;
        return false;
    }
    std::uint32_t channels = 0, bits = 0, data_at = 0, data_len = 0;
    for (std::size_t p = 12; p + 8 <= src.size();) {
        const std::uint32_t len = rd32(src.data() + p + 4);
        if (std::memcmp(src.data() + p, "fmt ", 4) == 0 && len >= 16 && p + 24 <= src.size()) {
            channels = rd16(src.data() + p + 10);
            bits = rd16(src.data() + p + 22);
        } else if (std::memcmp(src.data() + p, "data", 4) == 0) {
            data_at = (std::uint32_t)(p + 8);
            data_len = len;
            if ((std::size_t)data_at + data_len > src.size())
                data_len = (std::uint32_t)(src.size() - data_at);
            break;
        }
        p += 8 + (std::size_t)len + (len & 1);
    }
    if (!data_at || channels == 0 || bits != 16) {
        if (err) *err = "unsupported WAV layout (need 16-bit PCM): " + in_path;
        return false;
    }
    const std::uint32_t block = channels * 2u;
    const std::uint32_t frames = data_len / block;
    std::uint32_t b = loop_start;
    std::uint32_t e = loop_end_incl + 1u;  // exclusive
    if (b >= frames || e > frames || b >= e) {
        if (err) *err = "loop points outside the decoded audio";
        return false;
    }
    std::vector<std::uint8_t> body;
    body.reserve((std::size_t)data_len + (std::size_t)(e - b) * block * (std::size_t)loops);
    body.insert(body.end(), src.begin() + data_at, src.begin() + data_at + (std::size_t)b * block);
    for (int k = 0; k < loops; ++k) {
        body.insert(body.end(), src.begin() + data_at + (std::size_t)b * block,
                    src.begin() + data_at + (std::size_t)e * block);
    }
    body.insert(body.end(), src.begin() + data_at + (std::size_t)e * block,
                src.begin() + data_at + data_len);

    std::vector<std::uint8_t> out;
    out.insert(out.end(), src.begin(), src.begin() + data_at);
    out.insert(out.end(), body.begin(), body.end());
    out.insert(out.end(), src.begin() + data_at + data_len, src.end());
    put32(out, 4, (std::uint32_t)(out.size() - 8));
    put32(out, (std::size_t)data_at - 4, (std::uint32_t)body.size());
    if (!write_file_bytes(out_path, out)) {
        if (err) *err = "cannot write " + out_path;
        return false;
    }
    return true;
}

}  // namespace

bool Psbgm::decode_wav_looped(int index, const Decoder& dec, const std::string& out_wav,
                              int loops, std::string* err, const std::string* keep_at3) const {
    const BgmTrack* t = track(index);
    if (!t) {
        if (err) *err = "track not found";
        return false;
    }
    if (loops <= 0 || !t->has_smpl) return decode_wav(index, dec, out_wav, err, keep_at3);
    const std::string tmp = out_wav + ".loop.tmp.wav";
    if (!decode_wav(index, dec, tmp, err, keep_at3)) return false;
    std::string e;
    const bool ok = splice_wav_loop(tmp, out_wav, t->music_loop_start(), t->music_loop_end(),
                                    loops, &e);
    std::remove(tmp.c_str());
    DeleteFileW(utf8_to_wide(tmp).c_str());
    if (!ok && err) *err = e;
    return ok;
}

bool Psbgm::decode_file(const std::string& src, const Decoder& dec, const std::string& out_wav,
                        std::string* err) {
    if (!dec.ok()) {
        if (err) *err = "no audio decoder available";
        return false;
    }
#ifdef _WIN32
    // Same non-ASCII caveat as decode_wav(): route tool I/O through an ASCII
    // scratch directory whenever either path is non-ASCII.
    const bool direct = path_is_ascii(src) && path_is_ascii(out_wav);
    std::string work_src = src;
    std::string work_out = out_wav;
    bool copied_src = false;
    if (!direct) {
        const std::string scratch = ascii_scratch_dir();
        if (scratch.empty()) {
            if (err) *err = "no ASCII scratch directory available for decoding";
            return false;
        }
        if (!path_is_ascii(src)) {
            work_src = scratch + "\\" + scratch_leaf(".src");
            std::vector<std::uint8_t> data;
            if (!read_file_bytes(src, &data)) {
                if (err) *err = "cannot read " + src;
                return false;
            }
            if (!write_file_bytes(work_src, data)) {
                if (err) *err = "cannot write scratch file";
                return false;
            }
            copied_src = true;
        }
        if (!path_is_ascii(out_wav)) work_out = scratch + "\\" + scratch_leaf(".wav");
    }
    auto cleanup = [&]() {
        if (copied_src) DeleteFileW(utf8_to_wide(work_src).c_str());
        if (work_out != out_wav) DeleteFileW(utf8_to_wide(work_out).c_str());
    };
    std::vector<std::string> args;
    if (dec.kind == DecoderKind::Embedded) {
        // at3dec <in> <out>: the decoder embedded in the editor.
        args = {work_src, work_out};
    } else if (dec.kind == DecoderKind::At3Tool) {
        // at3tool only understands its own ATRAC containers; "-repeat 1" keeps
        // the output at one pass instead of appending a loop iteration.
        args = {"-d", "-repeat", "1", work_src, work_out};
    } else {
        args = {"-y", "-v", "error", "-i", work_src, "-map_metadata", "-1", "-f", "wav", work_out};
    }
    std::string e;
    const bool ok = run_tool(dec.path, args, &e);
    if (!ok) {
        cleanup();
        if (err) *err = e;
        return false;
    }
    if (work_out != out_wav && !move_file_replace(work_out, out_wav)) {
        cleanup();
        if (err) *err = "cannot write " + out_wav;
        return false;
    }
    cleanup();
    return true;
#else
    (void)src;
    (void)out_wav;
    if (err) *err = "decoding requires Windows";
    return false;
#endif
}

std::string Psbgm::check() const {
    std::string out;
    if (tracks_.empty()) out += "no tracks\n";
    std::uint32_t prev_end = 0;
    for (const auto& t : tracks_) {
        char line[512];
        if (!t.riff_ok) {
            std::snprintf(line, sizeof(line), "track %d: no RIFF/WAVE header\n", t.index);
            out += line;
            continue;
        }
        if (t.off % kChunk != 0) {
            std::snprintf(line, sizeof(line), "track %d: offset %zu not chunk aligned\n", t.index,
                          t.off);
            out += line;
        }
        if (t.cap % kScale != 0) {
            std::snprintf(line, sizeof(line), "track %d: capacity %zu not scale aligned\n",
                          t.index, t.cap);
            out += line;
        }
        if (t.off < prev_end) {
            std::snprintf(line, sizeof(line), "track %d: overlaps previous track\n", t.index);
            out += line;
        }
        if (t.size > t.cap) {
            std::snprintf(line, sizeof(line), "track %d: image %zu > capacity %zu\n", t.index,
                          t.size, t.cap);
            out += line;
        }
        if (!t.atrac3plus) {
            std::snprintf(line, sizeof(line), "track %d: not ATRAC3plus\n", t.index);
            out += line;
        }
        if (!t.has_fact || t.total_samples == 0) {
            std::snprintf(line, sizeof(line), "track %d: missing/zero fact\n", t.index);
            out += line;
        }
        if (t.has_smpl && (t.loop_start > t.loop_end || t.loop_end >= t.total_samples + t.bias)) {
            std::snprintf(line, sizeof(line), "track %d: loop [%u,%u] outside total %u (bias %u)\n",
                          t.index, t.loop_start, t.loop_end, t.total_samples, t.bias);
            out += line;
        }
        if (t.data_size == 0) {
            std::snprintf(line, sizeof(line), "track %d: empty data chunk\n", t.index);
            out += line;
        }
        prev_end = static_cast<std::uint32_t>(t.off + t.cap);
    }
    return out;
}


// ---------------------------------------------------------------- encoding
namespace {

// Directory part of a path (used for scratch files next to the user's data).
std::string join_path(const std::string& dir, const char* leaf) {
    if (dir.empty() || dir == ".") return std::string(leaf);
    const char last = dir[dir.size() - 1];
    return dir + ((last == '\\' || last == '/') ? "" : "\\") + leaf;
}

// Reads any supported WAV as interleaved stereo int16 at its own rate.
bool read_wav_stereo16(const std::string& path, std::vector<std::int16_t>* pcm,
                       std::uint32_t* rate, std::string* err) {
    std::vector<std::uint8_t> b;
    if (!read_file_bytes(path, &b)) {
        if (err) *err = "cannot read " + path;
        return false;
    }
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) {
        if (err) *err = "not a WAV file";
        return false;
    }
    std::size_t pos = 12;
    std::uint32_t r = 44100, ch = 2, bits = 16, fmt = 1, block_align = 0;
    std::size_t data_off = 0, data_len = 0;
    bool have_fmt = false, have_data = false;
    while (pos + 8 <= b.size()) {
        const std::uint32_t sz = rd32(&b[pos + 4]);
        const std::size_t body = pos + 8;
        const std::size_t avail = body + sz > b.size() ? b.size() - body : sz;
        if (!std::memcmp(&b[pos], "fmt ", 4) && avail >= 16) {
            fmt = rd16(&b[body + 0]);
            ch = rd16(&b[body + 2]);
            r = rd32(&b[body + 4]);
            block_align = rd16(&b[body + 12]);
            bits = rd16(&b[body + 14]);
            if (fmt == 0xFFFE && avail >= 40) fmt = rd16(&b[body + 24]);
            have_fmt = true;
        } else if (!std::memcmp(&b[pos], "data", 4)) {
            data_off = body;
            data_len = avail;
            have_data = true;
        }
        pos = body + avail + (avail & 1);
    }
    if (!have_fmt || !have_data) {
        if (err) *err = have_fmt ? "no data chunk" : "no fmt chunk";
        return false;
    }
    if (ch == 0 || ch > 8 || r == 0) {
        if (err) *err = "unsupported WAV layout";
        return false;
    }
    if ((fmt != 1 && fmt != 3) || (fmt == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32) ||
        (fmt == 3 && bits != 32 && bits != 64)) {
        if (err) *err = "unsupported WAV format (PCM 8/16/24/32 or float 32/64)";
        return false;
    }
    const std::uint32_t bps = bits / 8;
    std::uint32_t frame_bytes = block_align ? block_align : bps * ch;
    if (frame_bytes < bps * ch) frame_bytes = bps * ch;
    const std::size_t frames = frame_bytes ? data_len / frame_bytes : 0;
    pcm->clear();
    pcm->reserve(frames * 2);
    for (std::size_t i = 0; i < frames; ++i) {
        const std::uint8_t* base = &b[data_off + i * frame_bytes];
        if (ch == 1) {
            const std::int16_t v = Pspsnd::int16_of(base, fmt, bits);
            pcm->push_back(v);
            pcm->push_back(v);
            continue;
        }
        std::int64_t l = 0, rr = 0;
        if (ch == 2) {
            l = Pspsnd::int16_of(base, fmt, bits);
            rr = Pspsnd::int16_of(base + bps, fmt, bits);
        } else {
            std::int64_t acc = 0;
            for (std::uint32_t c = 0; c < ch; ++c) acc += Pspsnd::int16_of(base + (std::size_t)c * bps, fmt, bits);
            l = rr = acc / ch;
        }
        pcm->push_back(static_cast<std::int16_t>(l));
        pcm->push_back(static_cast<std::int16_t>(rr));
    }
    *rate = r;
    return true;
}

std::vector<std::uint8_t> wav_stereo_bytes(const std::vector<std::int16_t>& pcm,
                                           std::uint32_t rate) {
    std::vector<std::uint8_t> v;
    const std::uint32_t bytes = static_cast<std::uint32_t>(pcm.size() * 2);
    v.insert(v.end(), {'R', 'I', 'F', 'F'});
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<std::uint8_t>((36 + bytes) >> (8 * i)));
    v.insert(v.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<std::uint8_t>(16 >> (8 * i)));
    v.push_back(1); v.push_back(0);   // PCM
    v.push_back(2); v.push_back(0);   // stereo
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<std::uint8_t>(rate >> (8 * i)));
    const std::uint32_t abps = rate * 4;
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<std::uint8_t>(abps >> (8 * i)));
    v.push_back(4); v.push_back(0);   // block align
    v.push_back(16); v.push_back(0);  // bits
    v.insert(v.end(), {'d', 'a', 't', 'a'});
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<std::uint8_t>(bytes >> (8 * i)));
    for (std::int16_t s : pcm) {
        v.push_back(static_cast<std::uint8_t>(static_cast<std::uint16_t>(s) & 0xFF));
        v.push_back(static_cast<std::uint8_t>((static_cast<std::uint16_t>(s) >> 8) & 0xFF));
    }
    return v;
}

// Reads `fact[0]` out of an AT3 image.
std::uint32_t at3_total_samples(const std::vector<std::uint8_t>& img) {
    std::size_t pos = 12;
    while (pos + 8 <= img.size()) {
        const std::uint32_t sz = rd32(&img[pos + 4]);
        if (!std::memcmp(&img[pos], "fact", 4) && sz >= 4) return rd32(&img[pos + 8]);
        pos += 8 + static_cast<std::size_t>(sz) + (sz & 1);
    }
    return 0;
}

}  // namespace

Psbgm::Decoder Psbgm::find_encoder(const std::string& exe_dir, const std::string& preferred) {
    const Decoder d = find_decoder(exe_dir, preferred);
    if (d.kind == DecoderKind::At3Tool) return d;
    Decoder none;
    if (d.kind == DecoderKind::Ffmpeg) {
        // A plain ffmpeg cannot write ATRAC3plus, so keep looking for at3tool only.
        const std::string rel[] = {"\\at3tool.exe", "\\tools\\at3tool.exe",
                                   "\\..\\at3tool.exe"};
        for (const std::string& r : rel) {
            const std::string p = exe_dir + r;
            const std::wstring w = utf8_to_wide(p);
            const DWORD attrs = GetFileAttributesW(w.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                none.path = p;
                none.kind = DecoderKind::At3Tool;
                return none;
            }
        }
    }
    return none;
}

bool Psbgm::wav_to_at3_input(const std::string& in_wav, std::uint32_t rate,
                             const std::string& out_wav, std::uint32_t* frames,
                             std::string* err, ProgressFn progress, void* ctx,
                             const LoudnessCond* loudness, LoudnessResult* loudness_result) {
    if (loudness_result) *loudness_result = LoudnessResult();
    if (progress) progress(2, PROG_READ, ctx);
    std::vector<std::int16_t> pcm;
    std::uint32_t src_rate = 0;
    if (!read_wav_stereo16(in_wav, &pcm, &src_rate, err)) return false;
    if (progress) progress(12, PROG_READ, ctx);
    if (loudness && loudness->enabled && !pcm.empty()) {
        const LoudnessResult lr = loudness_apply(pcm, 2, src_rate, *loudness);
        if (loudness_result) *loudness_result = lr;
        logf("loudness: %s %s", in_wav.c_str(), loudness_describe(lr).c_str());
    }
    const std::size_t n = pcm.size() / 2;
    if (n == 0) {
        if (err) *err = "the WAV file contains no samples";
        return false;
    }
    std::vector<std::int16_t> out;
    if (src_rate != rate) {
        if (progress) progress(12, PROG_RESAMPLE, ctx);
        // Resample the two channels separately, then interleave again.
        std::vector<std::int16_t> l(n), r(n);
        for (std::size_t i = 0; i < n; ++i) {
            l[i] = pcm[i * 2 + 0];
            r[i] = pcm[i * 2 + 1];
        }
        const std::vector<std::int16_t> lr = Pspsnd::resample(l, src_rate, rate, progress, ctx);
        const std::vector<std::int16_t> rr = Pspsnd::resample(r, src_rate, rate, progress, ctx);
        const std::size_t m = lr.size() < rr.size() ? lr.size() : rr.size();
        out.reserve(m * 2);
        for (std::size_t i = 0; i < m; ++i) {
            out.push_back(lr[i]);
            out.push_back(rr[i]);
        }
    } else {
        out = pcm;
    }
    const std::vector<std::uint8_t> bytes = wav_stereo_bytes(out, rate);
    if (progress) progress(22, PROG_WRITE, ctx);
    if (!write_file_bytes(out_wav, bytes)) {
        if (err) *err = "cannot write " + out_wav;
        return false;
    }
    if (frames) *frames = static_cast<std::uint32_t>(out.size() / 2);
    logf("encode: %s -> %s (%u Hz stereo, %zu frames, source %u Hz)",
         in_wav.c_str(), out_wav.c_str(), rate, out.size() / 2, src_rate);
    return true;
}

bool Psbgm::encode_at3(const std::string& at3tool, const std::string& wav,
                       const std::string& out_at3, std::int64_t loop_start,
                       std::int64_t loop_end, std::uint32_t* total_samples,
                       std::string* err, ProgressFn progress, void* ctx) {
#ifdef _WIN32
    std::vector<std::string> args = {"-e"};
    if (loop_start >= 0 && loop_end > loop_start) {
        args.push_back("-loop");
        args.push_back(std::to_string(loop_start));
        args.push_back(std::to_string(loop_end));
    }
    args.push_back(wav);
    args.push_back(out_at3);
    std::string e;
    if (progress) progress(25, PROG_ENCODE, ctx);
    if (!run_tool(at3tool, args, &e)) {
        if (err) *err = "at3tool failed: " + e;
        return false;
    }
    std::vector<std::uint8_t> img;
    if (progress) progress(95, PROG_WRITE, ctx);
    if (!read_file_bytes(out_at3, &img) || img.size() < 12) {
        if (err) *err = "at3tool produced no output";
        return false;
    }
    if (total_samples) *total_samples = at3_total_samples(img);
    logf("encode: at3tool loop=[%lld,%lld] -> %zu bytes, fact[0]=%u", (long long)loop_start,
         (long long)loop_end, img.size(), total_samples ? *total_samples : 0);
    DeleteFileW(utf8_to_wide(wav).c_str());
    if (progress) progress(100, PROG_DONE, ctx);
    return true;
#else
    (void)at3tool; (void)wav; (void)out_at3; (void)loop_start; (void)loop_end;
    (void)total_samples; (void)progress; (void)ctx;
    if (err) *err = "encoding requires Windows";
    return false;
#endif
}

bool Psbgm::replace_from_wav(int index, const std::string& wav, const std::string& at3tool,
                             std::int64_t loop_start, std::int64_t loop_end,
                             std::string* err, std::uint32_t scale_from_total,
                             ProgressFn progress, void* ctx, const LoudnessCond* loudness,
                             LoudnessResult* loudness_result) {
    if (loudness_result) *loudness_result = LoudnessResult();
    const BgmTrack* t = track(index);
    if (!t) {
        if (err) *err = "no such track";
        return false;
    }
    Decoder enc;
    enc.path = at3tool;
    enc.kind = at3tool.empty() ? DecoderKind::None : DecoderKind::At3Tool;
    if (!enc.ok()) {
        if (err) *err = "at3tool.exe is required to encode ATRAC3plus";
        return false;
    }
    const std::string tdir = choose_temp_dir("");
    const std::string tmp_wav = join_path(tdir, "indexpspaudio_encode.tmp.wav");
    const std::string tmp_at3 = join_path(tdir, "indexpspaudio_encode.tmp.at3");
    std::uint32_t frames = 0;
    if (!wav_to_at3_input(wav, t->rate ? t->rate : 44100, tmp_wav, &frames, err, progress, ctx,
                          loudness, loudness_result))
        return false;
    if (scale_from_total > 0 && loop_start >= 0) {
        // scale_from_total = the old track's total sample count: the caller passed loop
        // points in the old music coordinates, so rescale them to the new length.
        loop_start = (std::int64_t)(((std::uint64_t)loop_start * frames +
                                     scale_from_total / 2) / scale_from_total);
        loop_end = (std::int64_t)(((std::uint64_t)loop_end * frames +
                                   scale_from_total / 2) / scale_from_total);
    }
    if (loop_start >= 0 && loop_end > loop_start) {
        if (loop_end >= (std::int64_t)frames) loop_end = (std::int64_t)frames - 1;
        if (loop_start >= loop_end) {
            if (err) *err = "the loop range is empty after resampling";
            DeleteFileW(utf8_to_wide(tmp_wav).c_str());
            return false;
        }
    } else {
        loop_start = loop_end = -1;
    }
    std::uint32_t total = 0;
    if (!encode_at3(enc.path, tmp_wav, tmp_at3, loop_start, loop_end, &total, err, progress, ctx))
        return false;
    const bool ok = replace(index, tmp_at3, err);
    DeleteFileW(utf8_to_wide(tmp_at3).c_str());
    if (!ok) return false;
    if (t) (void)t;
    logf("encode: staged track %d from '%s' (loop [%lld,%lld], fact[0]=%u)", index,
         wav.c_str(), (long long)loop_start, (long long)loop_end, total);
    return true;
}

}  // namespace ipsaudio
