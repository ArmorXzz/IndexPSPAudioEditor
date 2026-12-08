// audio_other.cpp - see audio_other.hpp for the contract.
#include "audio_other.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>

#include "embedded.hpp"
#include "log.hpp"
#include "notes.hpp"   // utf8_to_wide / wide_to_utf8

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace ipsaudio {
namespace {

#ifdef _WIN32
// All paths inside this module are UTF-8.  std::filesystem and fopen use the ANSI
// code page on Windows, which breaks on non-ASCII folders, so conversions go
// through the wide API explicitly.
// Command-line arguments arrive in the ANSI code page while the HTTP API speaks
// UTF-8, so accept both: strict UTF-8 first, then the OEM/ACP fallback.
std::wstring path_to_wide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), nullptr, 0);
    if (n > 0) {
        std::wstring w((std::size_t)n, L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), &w[0], n);
        return w;
    }
    n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n > 0) {
        std::wstring w((std::size_t)n, L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), &w[0], n);
        return w;
    }
    return ipsaudio::utf8_to_wide(s);
}
fs::path wpath(const std::string& p) { return fs::path(path_to_wide(p)); }
std::string u8(const std::wstring& w) { return ipsaudio::wide_to_utf8(w); }
std::FILE* fopen_utf8(const std::string& p, const wchar_t* mode) {
    return _wfopen(wpath(p).c_str(), mode);
}
#else
fs::path wpath(const std::string& p) { return fs::path(p); }
std::string u8(const std::string& s) { return s; }
std::FILE* fopen_utf8(const std::string& p, const wchar_t* mode) {
    std::string m;
    for (const wchar_t* q = mode; *q; ++q) m += (char)*q;
    return std::fopen(p.c_str(), m.c_str());
}
#endif


std::uint32_t rd32(const std::uint8_t* p) {
    return (std::uint32_t)p[0] | ((std::uint32_t)p[1] << 8) | ((std::uint32_t)p[2] << 16) |
           ((std::uint32_t)p[3] << 24);
}
std::uint16_t rd16(const std::uint8_t* p) {
    return (std::uint16_t)((std::uint16_t)p[0] | ((std::uint16_t)p[1] << 8));
}

bool read_head(const std::string& path, std::vector<std::uint8_t>* head, std::string* err) {
    std::FILE* f = fopen_utf8(path, L"rb");
    if (!f) {
        if (err) *err = "cannot open " + path;
        return false;
    }
    head->assign(64 * 1024, 0);
    const std::size_t n = std::fread(head->data(), 1, head->size(), f);
    std::fclose(f);
    head->resize(n);
    if (n == 0) {
        if (err) *err = "empty file " + path;
        return false;
    }
    return true;
}

// Parse a canonical RIFF/WAVE header located at `off`. Fills rate/channels/bits
// and, when a data chunk is present, the frame count.
bool parse_wav(const std::uint8_t* d, std::size_t n, std::size_t off, std::uint32_t* rate,
               std::uint16_t* channels, std::uint16_t* bits, std::uint64_t* frames,
               std::uint64_t file_size) {
    if (off + 12 > n) return false;
    if (std::memcmp(d + off, "RIFF", 4) != 0 || std::memcmp(d + off + 8, "WAVE", 4) != 0) return false;
    std::size_t p = off + 12;
    bool have_fmt = false;
    std::uint32_t block_align = 0;
    while (p + 8 <= n) {
        const std::uint32_t sz = rd32(d + p + 4);
        if (std::memcmp(d + p, "fmt ", 4) == 0) {
            if (p + 8 + 16 > n) return false;
            const std::uint8_t* f = d + p + 8;
            if (channels) *channels = rd16(f + 2);
            if (rate) *rate = rd32(f + 4);
            block_align = rd16(f + 12);
            if (bits) *bits = rd16(f + 14);
            have_fmt = true;
        } else if (std::memcmp(d + p, "data", 4) == 0) {
            // Prefer the on-disk size: some banks leave 0xFFFFFFFF here.
            std::uint64_t avail = 0;
            if (file_size > off + p + 8) avail = file_size - (off + p + 8);
            const std::uint64_t declared = sz;
            const std::uint64_t payload = (declared == 0 || declared > avail) ? avail : declared;
            if (frames) *frames = block_align ? payload / block_align : 0;
            return have_fmt;
        }
        p += 8 + (std::size_t)sz + (sz & 1);
    }
    return have_fmt;
}

std::string json_esc(const std::string& s) {
    std::string o;
    o.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof b, "\\u%04x", c);
                    o += b;
                } else {
                    o += (char)c;
                }
        }
    }
    return o;
}

bool has_ext_ci(const std::string& name, const char* ext) {
    const std::size_t n = std::strlen(ext);
    if (name.size() < n) return false;
    for (std::size_t i = 0; i < n; ++i) {
        const char a = (char)std::tolower((unsigned char)name[name.size() - n + i]);
        const char b = (char)std::tolower((unsigned char)ext[i]);
        if (a != b) return false;
    }
    return true;
}

// Audio extensions we are willing to hand to the decoder even when the header is
// not recognised (the decoder may still figure it out from the extension-less
// container sniffing FFmpeg does).
bool plausible_audio(const std::string& name) {
    static const char* kExts[] = {".wav", ".vaw", ".ogg", ".oga", ".mp3", ".flac", ".m4a",
                                  ".mp4", ".aac", ".wma", ".asf", ".aif", ".aiff", ".au",
                                  ".caf", ".adx", ".vag", ".hca", ".tta", ".ape", ".wv",
                                  ".dsf", ".dff", ".oma", ".aa3", ".at3", ".mka", ".opus",
                                  ".mp2", ".mp1", ".ac3", ".sbc", ".qoa", ".wsaud", ".w64"};
    for (const char* e : kExts) {
        if (has_ext_ci(name, e)) return true;
    }
    return false;
}

void fill_from_head(OtherEntry* e, const std::uint8_t* d, std::size_t n) {
    e->kind = other_kind_of(d, n);
    e->kind_name = other_kind_name(e->kind);

    // A .vaw (or any file with a letterhead) may carry the RIFF block further in;
    // find it inside the first 64 KiB so the payload offset is exact.
    std::size_t riff = n;
    for (std::size_t i = 0; i + 12 <= n; ++i) {
        if (d[i] == 'R' && std::memcmp(d + i, "RIFF", 4) == 0 && std::memcmp(d + i + 8, "WAVE", 4) == 0) {
            riff = i;
            break;
        }
    }
    if (riff < n) {
        e->payload_off = (std::uint32_t)riff;
        if (parse_wav(d, n, riff, &e->rate, &e->channels, &e->bits, &e->frames, e->size)) {
            e->direct_wav = true;
            if (e->kind == OtherKind::Unknown) {
                e->kind = OtherKind::Wav;
                e->kind_name = other_kind_name(e->kind);
            }
        }
    } else if (e->kind == OtherKind::Vaw) {
        // Letterhead seen but no RIFF: keep the entry, the decoder may still fail.
        e->payload_off = 64;
    }

    if (e->rate && e->frames) {
        e->duration = (double)e->frames / (double)e->rate;
    } else if (e->rate) {
        // Unknown frame count: assume 16-bit stereo-ish and let the decoder tell.
        e->duration = 0.0;
    }
}

OtherEntry make_entry(const std::string& path, std::string* err) {
    OtherEntry e;
    e.path = path;
    e.name = u8(wpath(path).filename().wstring());
    std::error_code ec;
    e.size = (std::uint64_t)fs::file_size(wpath(path), ec);
    if (ec) e.size = 0;

    std::vector<std::uint8_t> head;
    std::string rerr;
    if (!read_head(path, &head, &rerr)) {
        if (err) *err = rerr;
        return e;
    }
    fill_from_head(&e, head.data(), head.size());
    if (e.kind == OtherKind::Unknown) {
        // Keep unknown-but-plausibly-audio files so the decoder can try.
        if (!plausible_audio(e.name)) {
            e.decodable = false;
            return e;
        }
        e.kind = OtherKind::Raw;
        e.kind_name = "RAW";
    }
    return e;
}

}  // namespace

const char* other_kind_name(OtherKind kind) {
    switch (kind) {
        case OtherKind::Wav: return "WAV";
        case OtherKind::Vaw: return "VAW";
        case OtherKind::Ogg: return "OGG";
        case OtherKind::Mp3: return "MP3";
        case OtherKind::Flac: return "FLAC";
        case OtherKind::Mp4: return "MP4/AAC";
        case OtherKind::Wma: return "WMA";
        case OtherKind::Aiff: return "AIFF";
        case OtherKind::Au: return "AU";
        case OtherKind::Caf: return "CAF";
        case OtherKind::Adx: return "ADX";
        case OtherKind::Vag: return "VAG";
        case OtherKind::Hca: return "HCA";
        case OtherKind::Tta: return "TTA";
        case OtherKind::Ape: return "APE";
        case OtherKind::Wv: return "WV";
        case OtherKind::Dsf: return "DSF";
        case OtherKind::Raw: return "RAW";
        default: return "?";
    }
}

OtherKind other_kind_of(const std::uint8_t* head, std::size_t n) {
    if (!head || n < 4) return OtherKind::Unknown;
    // YuzuSoft letterhead: "IF PACKTYPE==0  CUT THIS 64 BYTE ..." then a RIFF/WAVE.
    if (n >= 16 && std::memcmp(head, "IF PACKTYPE", 11) == 0) return OtherKind::Vaw;
    if (std::memcmp(head, "RIFF", 4) == 0) {
        if (n >= 12 && (std::memcmp(head + 8, "WAVE", 4) == 0 || std::memcmp(head + 8, "W64 ", 4) == 0))
            return OtherKind::Wav;
        return OtherKind::Unknown;
    }
    if (std::memcmp(head, "OggS", 4) == 0) return OtherKind::Ogg;
    if (std::memcmp(head, "fLaC", 4) == 0) return OtherKind::Flac;
    if (std::memcmp(head, "ID3", 3) == 0) return OtherKind::Mp3;
    if (n >= 2 && head[0] == 0xFF && (head[1] & 0xE0) == 0xE0) return OtherKind::Mp3;
    if (std::memcmp(head, "FORM", 4) == 0) return OtherKind::Aiff;
    if (std::memcmp(head, ".snd", 4) == 0) return OtherKind::Au;
    if (std::memcmp(head, "caff", 4) == 0) return OtherKind::Caf;
    if (std::memcmp(head, "ADX", 3) == 0) return OtherKind::Adx;
    if (std::memcmp(head, "VAGp", 4) == 0 || std::memcmp(head, "VAGi", 4) == 0) return OtherKind::Vag;
    if (std::memcmp(head, "HCA\0", 4) == 0) return OtherKind::Hca;
    if (std::memcmp(head, "TTA1", 4) == 0) return OtherKind::Tta;
    if (std::memcmp(head, "MAC ", 4) == 0) return OtherKind::Ape;
    if (std::memcmp(head, "wvpk", 4) == 0) return OtherKind::Wv;
    if (std::memcmp(head, "DSD ", 4) == 0) return OtherKind::Dsf;
    if (std::memcmp(head, "w64 ", 4) == 0) return OtherKind::Wav;
    // ISO base media (m4a/mp4): a 'ftyp' box at offset 4.
    if (n >= 12 && std::memcmp(head + 4, "ftyp", 4) == 0) return OtherKind::Mp4;
    // ASF/WMA GUID: 30 26 B2 75 8E 66 CF 11
    if (n >= 16 && std::memcmp(head, "\x30\x26\xB2\x75\x8E\x66\xCF\x11", 8) == 0) return OtherKind::Wma;
    return OtherKind::Unknown;
}

std::string OtherScan::to_json() const {
    std::string o = "{\"root\":\"" + json_esc(root) + "\",\"dir\":" + (is_dir ? "true" : "false") +
                    ",\"count\":" + std::to_string(entries.size()) + ",\"skipped\":" +
                    std::to_string(skipped.size()) + ",\"items\":[";
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const OtherEntry& e = entries[i];
        if (i) o += ",";
        o += "{\"i\":" + std::to_string(i) + ",\"name\":\"" + json_esc(e.name) + "\",\"path\":\"" +
             json_esc(e.path) + "\",\"kind\":\"" + json_esc(e.kind_name) + "\",\"size\":" +
             std::to_string(e.size) + ",\"off\":" + std::to_string(e.payload_off) + ",\"rate\":" +
             std::to_string(e.rate) + ",\"ch\":" + std::to_string(e.channels) + ",\"bits\":" +
             std::to_string(e.bits) + ",\"frames\":" + std::to_string(e.frames) + ",\"dur\":" +
             std::to_string(e.duration) + ",\"wav\":" + (e.direct_wav ? "true" : "false") +
             ",\"ok\":" + (e.decodable ? "true" : "false") + "}";
    }
    o += "]}";
    return o;
}

bool other_scan(const std::string& path, OtherScan* out, std::string* err) {
    if (!out) return false;
    *out = OtherScan();
    out->root = u8(path_to_wide(path));  // keep the JSON API UTF-8 clean
    std::error_code ec;
    const bool is_dir = fs::is_directory(wpath(path), ec);
    if (ec) {
        if (err) *err = "cannot stat " + path;
        return false;
    }
    out->is_dir = is_dir;

    if (!is_dir) {
        std::string e2;
        OtherEntry e = make_entry(path, &e2);
        if (!e2.empty() && !e.decodable) {
            if (err) *err = e2;
            return false;
        }
        if (e.size == 0) {
            if (err) *err = "cannot read " + path;
            return false;
        }
        out->entries.push_back(e);
        logf("other: scan %zu file(s) from %s", out->entries.size(), path.c_str());
        return true;
    }

    std::vector<std::string> files;
    try {
        for (auto it = fs::recursive_directory_iterator(
                 wpath(path), fs::directory_options::skip_permission_denied, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            files.push_back(u8(it->path().wstring()));
        }
    } catch (const std::exception& ex) {
        if (err) *err = std::string("scan failed: ") + ex.what();
        return false;
    }
    std::sort(files.begin(), files.end());

    for (const std::string& f : files) {
        std::string e2;
        OtherEntry e = make_entry(f, &e2);
        if (!e2.empty() || !e.decodable) {
            out->skipped.push_back(f);
            continue;
        }
        out->entries.push_back(e);
    }
    logf("other: scan %zu file(s), %zu skipped, dir=%s", out->entries.size(), out->skipped.size(),
         path.c_str());
    if (out->entries.empty()) {
        if (err) *err = "no audio files found in " + path;
        return false;
    }
    return true;
}

bool other_payload(const OtherEntry& entry, std::vector<std::uint8_t>* out, std::string* err) {
    if (!out) return false;
    out->clear();
    std::FILE* f = fopen_utf8(entry.path, L"rb");
    if (!f) {
        if (err) *err = "cannot open " + entry.path;
        return false;
    }
    if (std::fseek(f, (long)entry.payload_off, SEEK_SET) != 0) {
        std::fclose(f);
        if (err) *err = "cannot seek " + entry.path;
        return false;
    }
    std::vector<std::uint8_t> buf(1 << 20);
    for (;;) {
        const std::size_t n = std::fread(buf.data(), 1, buf.size(), f);
        if (n == 0) break;
        out->insert(out->end(), buf.begin(), buf.begin() + (std::ptrdiff_t)n);
    }
    std::fclose(f);
    if (out->size() < 12) {
        if (err) *err = "payload too small: " + entry.name;
        return false;
    }
    return true;
}

bool other_export(const OtherEntry& entry, const std::string& out_wav, std::string* err) {
    std::vector<std::uint8_t> payload;
    if (!other_payload(entry, &payload, err)) return false;
    std::FILE* f = fopen_utf8(out_wav, L"wb");
    if (!f) {
        if (err) *err = "cannot write " + out_wav;
        return false;
    }
    const std::size_t n = std::fwrite(payload.data(), 1, payload.size(), f);
    std::fclose(f);
    if (n != payload.size()) {
        if (err) *err = "short write " + out_wav;
        return false;
    }
    return true;
}

bool other_decode(const OtherEntry& entry, const Psbgm::Decoder& decoder,
                  const std::string& out_wav, std::string* err) {
    std::string src = entry.path;
    std::string tmp;
    if (entry.payload_off > 0) {
        // Strip the letterhead (or any leading junk) so the decoder sees a clean
        // RIFF/WAVE; the original file is never modified.
        std::vector<std::uint8_t> payload;
        if (!other_payload(entry, &payload, err)) return false;
        tmp = out_wav + ".src.bin";
        std::FILE* f = fopen_utf8(tmp, L"wb");
        if (!f) {
            if (err) *err = "cannot write " + tmp;
            return false;
        }
        std::fwrite(payload.data(), 1, payload.size(), f);
        std::fclose(f);
        src = tmp;
    }
    const bool ok = Psbgm::decode_file(src, decoder, out_wav, err);
    if (!tmp.empty()) std::remove(tmp.c_str());
    return ok;
}

}  // namespace ipsaudio