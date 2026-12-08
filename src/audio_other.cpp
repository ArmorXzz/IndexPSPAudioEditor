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

// Result of walking one Ogg Vorbis stream inside a VPK record.
struct OggInfo {
    std::uint64_t size = 0;
    std::uint64_t granule = 0;
    std::uint32_t rate = 0;
};

bool has_ext_ci(const std::string& name, const char* ext);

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

// A UTF-16 BOM (FF FE / FE FF) used to be mistaken for an MPEG frame-sync word,
// which made plain .txt files show up as MP3.  Require a real Layer I/II/III frame
// header (valid version, layer, bitrate, sample rate) and a second frame with the
// same parameters where the bitrate says it should be.
bool looks_like_mpeg_frame(const std::uint8_t* d, std::size_t n) {
    if (n < 4) return false;
    const std::uint8_t b0 = d[0], b1 = d[1], b2 = d[2];
    if (b0 != 0xFF || (b1 & 0xE0) != 0xE0) return false;
    const int version = (b1 >> 3) & 0x03;  // 0 = 2.5, 1 = reserved, 2 = 2, 3 = 1
    const int layer = (b1 >> 1) & 0x03;    // 0 = reserved, 1 = III, 2 = II, 3 = I
    if (layer == 0) return false;
    if (version == 1) return false;
    const int br_idx = (b2 >> 4) & 0x0F;
    const int sr_idx = (b2 >> 2) & 0x03;
    if (br_idx == 0x0F || sr_idx == 3) return false;
    static const int kBitrates[2][4][16] = {
        // MPEG1 Layer I / II / III, MPEG2/2.5 Layer I / II / III
        {{0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448, 0},
         {0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 0},
         {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0},
         {0}},
        {{0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256, 0},
         {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0},
         {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0},
         {0}}};
    static const int kRates[4] = {44100, 48000, 32000, 0};
    static const int kRatesLow[4] = {22050, 24000, 16000, 0};
    const bool mpeg1 = (version == 3);
    const int br = kBitrates[mpeg1 ? 0 : 1][3 - layer][br_idx];
    const int sr = mpeg1 ? kRates[sr_idx] : kRatesLow[sr_idx];
    if (br <= 0 || sr <= 0) return false;
    const int pad = (b2 >> 1) & 0x01;
    int frame = 0;
    if (layer == 3) {  // Layer I
        frame = (12 * br * 1000 / sr + pad) * 4;
    } else if (layer == 2) {  // Layer II
        frame = 144 * br * 1000 / sr + pad;
    } else {  // Layer III
        frame = (mpeg1 ? 144 : 72) * br * 1000 / sr + pad;
    }
    if (frame < 24 || (std::size_t)frame + 4 > n) return false;
    const std::uint8_t* q = d + frame;
    return q[0] == 0xFF && (q[1] & 0xE0) == 0xE0;
}

// Extensions that are certainly not audio.  Only used after the magic sniffing
// failed, so a .dat that really starts with RIFF still gets through.
bool surely_not_audio(const std::string& name) {
    static const char* kExts[] = {
        ".txt", ".log", ".md",  ".ini", ".cfg", ".json", ".xml", ".html", ".htm",
        ".csv", ".bat", ".cmd", ".ps1",  ".py",  ".js",   ".css", ".c",   ".h",
        ".cpp", ".hpp", ".exe", ".dll", ".sys", ".ttf",  ".otf", ".bmp", ".png",
        ".jpg", ".jpeg", ".gif", ".ico", ".zip", ".7z",   ".rar", ".iso", ".sav",
        ".db",  ".mdb", ".lnk", ".url", ".chm", ".pdf",  ".doc", ".docx"};
    for (const char* e : kExts) {
        if (has_ext_ci(name, e)) return true;
    }
    return false;
}

// YuzuSoft "VPK": a concatenation of [letterhead][Ogg Vorbis stream] records.
// The letterhead asks the reader to cut 108 bytes (= 64-byte text + 44-byte fake
// RIFF header); the RIFF "data" size is the decoded PCM size, not the Ogg size.
const std::size_t kVpkHeader = 108;

std::uint64_t rd64(const std::uint8_t* p) {
    return (std::uint64_t)rd32(p) | ((std::uint64_t)rd32(p + 4) << 32);
}

bool ogg_stream_info(const std::uint8_t* d, std::size_t n, std::size_t pos, OggInfo* out) {
    std::size_t q = pos;
    std::uint32_t rate = 0;
    std::uint64_t gran = 0;
    int pages = 0;
    while (q + 27 <= n) {
        if (std::memcmp(d + q, "OggS", 4) != 0) return false;
        const std::uint8_t htype = d[q + 5];
        const std::uint64_t page_gran = rd64(d + q + 6);
        const std::uint8_t nseg = d[q + 26];
        if (q + 27u + nseg > n) return false;
        std::size_t body = 0;
        for (std::uint8_t i = 0; i < nseg; ++i) body += d[q + 27 + i];
        const std::size_t total = 27u + nseg + body;
        if (q + total > n) return false;
        if (pages == 0) {
            const std::size_t pk = q + 27u + nseg;
            if (body >= 16 && d[pk] == 0x01 && std::memcmp(d + pk + 1, "vorbis", 6) == 0)
                rate = rd32(d + pk + 12);
        }
        if (page_gran != 0xFFFFFFFFFFFFFFFFull) gran = page_gran;
        q += total;
        ++pages;
        if (htype & 0x04) break;  // end of stream
    }
    if (pages == 0 || rate == 0) return false;
    out->size = q - pos;
    out->granule = gran;
    out->rate = rate;
    return true;
}

// YuzuSoft .wgq: 64-byte letterhead (spaces + "OGG") followed by an Ogg Vorbis
// stream.  Find the stream inside the head buffer.
std::size_t find_ogg(const std::uint8_t* d, std::size_t n) {
    for (std::size_t i = 0; i + 27 <= n && i < 4096; ++i) {
        if (d[i] == 'O' && std::memcmp(d + i, "OggS", 4) == 0) return i;
    }
    return n;
}

// Reads the Vorbis identification header: sample rate at packet byte 12.
bool vorbis_rate(const std::uint8_t* d, std::size_t n, std::size_t pos, std::uint32_t* rate) {
    if (pos + 27 > n || std::memcmp(d + pos, "OggS", 4) != 0) return false;
    const std::uint8_t nseg = d[pos + 26];
    const std::size_t pk = pos + 27 + nseg;
    if (pk + 16 > n) return false;
    if (d[pk] != 0x01 || std::memcmp(d + pk + 1, "vorbis", 6) != 0) return false;
    const std::uint32_t r = rd32(d + pk + 12);
    if (r == 0) return false;
    if (rate) *rate = r;
    return true;
}

// Total PCM frames per channel: the granule of the last Ogg page.  Ogg pages are
// at most 65 KiB, so the last page header sits inside the final 128 KiB.
bool ogg_total_from_tail(const std::string& path, std::uint64_t* total) {
    std::FILE* f = fopen_utf8(path, L"rb");
    if (!f) return false;
    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        return false;
    }
    const long fsize = std::ftell(f);
    const long want = fsize > 131072 ? 131072 : fsize;
    if (want < 32 || std::fseek(f, fsize - want, SEEK_SET) != 0) {
        std::fclose(f);
        return false;
    }
    std::vector<std::uint8_t> tail((std::size_t)want);
    const std::size_t n = std::fread(tail.data(), 1, tail.size(), f);
    std::fclose(f);
    for (std::size_t i = n - 27; i-- > 0;) {
        if (std::memcmp(tail.data() + i, "OggS", 4) != 0) continue;
        const std::uint64_t g = rd64(tail.data() + i + 6);
        if (g != 0xFFFFFFFFFFFFFFFFull && g > 0) {
            *total = g;
            return true;
        }
    }
    return false;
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

    // A letterhead that hides an Ogg Vorbis stream (.wgq): no RIFF at all.
    if (std::memcmp(d, "OggS", 4) != 0) {
        const std::size_t og = find_ogg(d, n);
        std::uint32_t orate = 0;
        if (og < n && vorbis_rate(d, n, og, &orate)) {
            e->kind = OtherKind::Ogg;
            e->kind_name = other_kind_name(e->kind);
            e->payload_off = (std::uint32_t)og;
            e->rate = orate;
            e->channels = 2;
            e->bits = 16;
            e->direct_wav = false;
            std::uint64_t total = 0;
            if (e->path.size() && ogg_total_from_tail(e->path, &total)) {
                e->frames = (std::uint32_t)total;
                e->duration = (double)total / (double)orate;
            }
            return;
        }
    }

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
        // Only unknown files whose extension is audio-ish (or whose extension is
        // not a known text/image/binary one) are handed to the decoder.
        if (!plausible_audio(e.name) || surely_not_audio(e.name)) {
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
    if (n >= 4 && looks_like_mpeg_frame(head, n)) return OtherKind::Mp3;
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

// Reads a whole file (used only for VPK, whose record table is not stored
// anywhere and has to be walked).
bool read_all(const std::string& path, std::vector<std::uint8_t>* out, std::string* err) {
    std::FILE* f = fopen_utf8(path, L"rb");
    if (!f) {
        if (err) *err = "cannot open " + path;
        return false;
    }
    std::uint8_t buf[1 << 20];
    for (;;) {
        const std::size_t n = std::fread(buf, 1, sizeof buf, f);
        if (n == 0) break;
        out->insert(out->end(), buf, buf + n);
    }
    std::fclose(f);
    return !out->empty();
}

// YuzuSoft VPK: [108-byte letterhead][Ogg Vorbis stream] repeated until EOF.
// Each record becomes one entry so the Other page lists it as an Ogg track.
bool expand_vpk(const std::string& path, std::vector<OtherEntry>* out, std::string* err) {
    std::vector<std::uint8_t> data;
    if (!read_all(path, &data, err)) return false;
    const std::size_t n = data.size();
    if (n < kVpkHeader + 4 || std::memcmp(data.data(), "IF PACKTYPE==2", 14) != 0) return false;

    const std::string base = u8(wpath(path).filename().wstring());
    std::error_code ec;
    const std::uint64_t fsize = (std::uint64_t)fs::file_size(wpath(path), ec);
    std::size_t pos = 0;
    int idx = 0;
    while (pos + kVpkHeader + 27 <= n) {
        if (std::memcmp(data.data() + pos, "IF PACKTYPE", 11) != 0) break;
        const std::size_t ogg = pos + kVpkHeader;
        OggInfo info;
        if (!ogg_stream_info(data.data(), n, ogg, &info)) break;
        OtherEntry e;
        e.path = path;
        e.name = base + "#" + std::to_string(++idx);
        e.size = info.size;
        e.kind = OtherKind::Ogg;
        e.kind_name = other_kind_name(e.kind);
        e.payload_off = (std::uint32_t)ogg;
        e.rate = info.rate;
        e.channels = 2;  // Vorbis streams in this game are stereo
        e.bits = 16;
        e.frames = (std::uint32_t)info.granule;
        e.duration = e.rate ? (double)info.granule / (double)e.rate : 0.0;
        e.direct_wav = false;
        e.decodable = true;
        (void)fsize;
        out->push_back(e);
        pos = ogg + (std::size_t)info.size;
    }
    if (out->empty()) return false;
    logf("other: vpk %s -> %zu track(s)", base.c_str(), out->size());
    return true;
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
        if (expand_vpk(path, &out->entries, &e2)) {
            logf("other: scan %zu track(s) from %s", out->entries.size(), path.c_str());
            return true;
        }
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
        std::vector<OtherEntry> tracks;
        if (expand_vpk(f, &tracks, &e2)) {
            out->entries.insert(out->entries.end(), tracks.begin(), tracks.end());
            continue;
        }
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
    // A VPK track is a slice of a bigger file: honour entry.size when it fits.
    // A letterhead file (payload_off = 64) keeps reading to EOF as before.
    std::uint64_t want = 0;
    {
        std::error_code ec;
        const std::uint64_t fsize = (std::uint64_t)fs::file_size(wpath(entry.path), ec);
        if (!ec && entry.size >= 12 && (std::uint64_t)entry.payload_off + entry.size <= fsize)
            want = entry.size;
    }
    std::vector<std::uint8_t> buf(1 << 20);
    std::uint64_t got = 0;
    for (;;) {
        std::size_t cap = buf.size();
        if (want) {
            if (got >= want) break;
            if (want - got < cap) cap = (std::size_t)(want - got);
        }
        const std::size_t n = std::fread(buf.data(), 1, cap, f);
        if (n == 0) break;
        out->insert(out->end(), buf.begin(), buf.begin() + (std::ptrdiff_t)n);
        got += n;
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