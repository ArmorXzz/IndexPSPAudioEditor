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
    if (!CreateProcessW(utf8_to_wide(exe).c_str(), buf.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        if (err) *err = "cannot start " + exe;
        return false;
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
    return true;
}

void Psbgm::parse_track(BgmTrack* t) const {
    const std::uint8_t* base = data_.data() + t->off;
    const std::size_t avail = std::min<std::size_t>(t->cap, data_.size() - t->off);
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
                t->smpl_off = static_cast<std::uint32_t>(t->off + payload);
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

bool Psbgm::set_loop(int index, std::uint32_t music_start, std::uint32_t music_end,
                     std::string* err) {
    const BgmTrack* t = track(index);
    if (!t || !t->has_smpl) {
        if (err) *err = "track " + std::to_string(index) + " has no smpl chunk (plays once)";
        return false;
    }
    // Work on a private copy so a rejected edit leaves nothing staged.
    std::vector<std::uint8_t> img = track_image(index);
    if (img.empty()) {
        if (err) *err = "track has no image";
        return false;
    }
    const std::size_t rel = static_cast<std::size_t>(t->smpl_off) - t->off;
    if (rel + 60 > img.size()) {
        if (err) *err = "smpl chunk out of range";
        return false;
    }
    std::uint32_t bias = t->bias;
    std::uint32_t fact0 = t->total_samples;
    // Re-read from the (possibly staged) image, so repeated edits compose.
    if (rel >= 8 && fourcc(img.data() + rel - 8, "smpl")) {
        bias = bias;  // unchanged
    }
    const std::uint64_t limit = fact0;
    if (music_start > music_end || music_end >= limit) {
        if (err) {
            *err = "loop points out of range: need 0 <= start <= end < " + std::to_string(limit);
        }
        return false;
    }
    put32(img, rel + 36 + 8, static_cast<std::uint32_t>(music_start + bias));
    put32(img, rel + 36 + 12, static_cast<std::uint32_t>(music_end + bias));
    over_[index] = std::move(img);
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
    return true;
}

bool Psbgm::staged(int index) const { return over_.find(index) != over_.end(); }

void Psbgm::clear_pending() { over_.clear(); }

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
                       std::string* err) const {
    const BgmTrack* t = track(index);
    if (!t || !t->riff_ok) {
        if (err) *err = "track has no RIFF image";
        return false;
    }
    if (!dec.ok()) {
        if (err) *err = "no ATRAC3+ decoder available (ffmpeg.exe or at3tool.exe)";
        return false;
    }
    const std::string src = out_wav + ".src.at3";
    if (!extract(index, src, err)) return false;
#ifdef _WIN32
    std::vector<std::string> args;
    if (dec.kind == DecoderKind::Embedded) {
        // at3dec <in.at3> <out.wav>: the decoder shipped inside the editor.
        // Cap at fact[0] samples: the RIFF image carries block padding past the
        // musical end, and decoding it would append garbage to the preview.
        const std::vector<std::string> dec_args = {src, out_wav,
                                                  std::to_string(t->total_samples)};
        std::string e;
        const bool ok = run_tool(dec.path, dec_args, &e);
        std::remove(src.c_str());
        DeleteFileW(utf8_to_wide(src).c_str());
        if (!ok && err) *err = e;
        return ok;
    }
    if (dec.kind == DecoderKind::At3Tool) {
        // "-repeat 1" makes at3tool write exactly fact[0] samples (the default
        // appends one loop iteration).
        args = {"-d", "-repeat", "1", src, out_wav};
    } else {
        args = {"-y", "-v", "error", "-i", src, "-map_metadata", "-1", "-f", "wav", out_wav};
    }
    std::string e;
    const bool ok = run_tool(dec.path, args, &e);
    std::remove(src.c_str());
    if (!ok) {
        // std::remove cannot open a wide path; use DeleteFileW as a fallback.
        DeleteFileW(utf8_to_wide(src).c_str());
        if (err) *err = e;
        return false;
    }
#else
    (void)dec;
    std::remove(src.c_str());
    if (err) *err = "decoding requires Windows";
    return false;
#endif
    return true;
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

}  // namespace ipsaudio