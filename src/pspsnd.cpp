// IndexPSPAudioEditor - core implementation (pure C++17).
#include "pspsnd.hpp"

#include "log.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ipsaudio {
namespace {

const int16_t kCoef[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};

inline uint32_t rd32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
inline uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline void wr32(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back((uint8_t)(x & 0xFF));
    v.push_back((uint8_t)((x >> 8) & 0xFF));
    v.push_back((uint8_t)((x >> 16) & 0xFF));
    v.push_back((uint8_t)((x >> 24) & 0xFF));
}

// Paths arriving from the GUI are UTF-8 (wide -> narrow with CP_UTF8), while paths
// arriving from a console argv are ANSI.  Pick whichever decoding actually exists on
// disk, so both work.  (std::ifstream takes a narrow path and uses the ANSI code page,
// which is why non-ASCII UTF-8 names used to fail with "cannot open".)
static bool to_wide_path(const std::string& p, std::wstring* w) {
#if defined(_WIN32)
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, p.c_str(), (int)p.size(), nullptr, 0);
    if (n > 0) {
        w->assign((size_t)n, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, p.c_str(), (int)p.size(), &(*w)[0], n);
        return true;
    }
    n = MultiByteToWideChar(CP_ACP, 0, p.c_str(), (int)p.size(), nullptr, 0);
    if (n > 0) {
        w->assign((size_t)n, L'\0');
        MultiByteToWideChar(CP_ACP, 0, p.c_str(), (int)p.size(), &(*w)[0], n);
        return true;
    }
#endif
    (void)p;
    (void)w;
    return false;
}

static std::FILE* open_read(const std::string& p) {
#if defined(_WIN32)
    std::wstring w;
    if (to_wide_path(p, &w)) {
        if (std::FILE* f = _wfopen(w.c_str(), L"rb")) return f;
    }
#endif
    return std::fopen(p.c_str(), "rb");
}

static std::FILE* open_write(const std::string& p) {
#if defined(_WIN32)
    std::wstring w;
    if (to_wide_path(p, &w)) {
        if (std::FILE* f = _wfopen(w.c_str(), L"wb")) return f;
    }
#endif
    return std::fopen(p.c_str(), "wb");
}

bool slurp(const std::string& path, std::vector<uint8_t>* out, std::string* err) {
    std::FILE* f = open_read(path);
    if (!f) {
        if (err) *err = "cannot open " + path;
        return false;
    }
    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        if (err) *err = "bad size";
        return false;
    }
    long n = std::ftell(f);
    std::rewind(f);
    if (n < 0) {
        std::fclose(f);
        if (err) *err = "bad size";
        return false;
    }
    out->resize((size_t)n);
    size_t got = n ? std::fread(out->data(), 1, (size_t)n, f) : 0;
    std::fclose(f);
    if (got != (size_t)n) {
        if (err) *err = "read error";
        return false;
    }
    return true;
}

bool dump(const std::string& path, const std::vector<uint8_t>& v, std::string* err) {
    std::FILE* f = open_write(path);
    if (!f) {
        if (err) *err = "cannot write " + path;
        return false;
    }
    size_t put = v.empty() ? 0 : std::fwrite(v.data(), 1, v.size(), f);
    bool ok = (put == v.size());
    if (std::fclose(f) != 0) ok = false;
    if (!ok && err) *err = "write error";
    return ok;
}

std::string json_escape(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    o += buf;
                } else {
                    o += (char)c;
                }
        }
    }
    return o;
}

}  // namespace

// ---------------------------------------------------------------- container
bool Pspsnd::load(const std::string& p, std::string* err) {
    path = p;
    sections.clear();
    raw = false;
    if (!slurp(p, &data, err)) {
        logf("load: cannot read '%s': %s", p.c_str(), err ? err->c_str() : "?");
        return false;
    }
    logf("load: '%s' size=%zu first32=%s", p.c_str(), data.size(),
         hex_dump(data.data(), data.size(), 32).c_str());
    if (data.size() < 0x18) {
        logf("load: file too small (%zu)", data.size());
        if (err) *err = "file too small";
        return false;
    }
    count = rd32(&data[0]);
    chunk = rd32(&data[4]);
    scale = rd32(&data[8]);
    shift = rd32(&data[12]);
    mask = rd32(&data[16]);
    logf("load: count=%u chunk=%u scale=%u shift=%u mask=0x%X", count, chunk, scale, shift, mask);
    if (chunk != 2048 || shift != 15) {
        logf("load: header rejected (need chunk=2048 shift=15) -> sniff");
        if (load_raw_section()) {
            raw = true;
            logf("load: accepted as raw single section");
            return true;
        }
        if (err) *err = sniff_message();
        logf("load: FAILED %s", err ? err->c_str() : "?");
        return false;
    }
    if ((size_t)0x14 + 4ull * count > data.size()) {
        logf("load: table out of range (%zu + 4*%u > %zu) -> sniff", (size_t)0x14, count, data.size());
        if (load_raw_section()) {
            raw = true;
            logf("load: accepted as raw single section");
            return true;
        }
        if (err) *err = sniff_message();
        logf("load: FAILED %s", err ? err->c_str() : "?");
        return false;
    }
    std::vector<size_t> offs;
    offs.reserve(count + 1);
    for (uint32_t i = 0; i < count; ++i) offs.push_back((size_t)((rd32(&data[0x14 + 4 * i]) >> shift) * chunk));
    offs.push_back(data.size());

    for (uint32_t i = 0; i < count; ++i) {
        size_t s = offs[i], e = offs[i + 1];
        if (s + 0x38 > data.size()) { logf("sec %u: start %zu beyond EOF, skip", i, s); continue; }
        if (std::memcmp(&data[s + 0x20], "PPHD", 4) != 0) {
            if (i + 1 == count) logf("sec %u: no PPHD at +0x20 (tail marker), skip", i);
            continue;  // last section is PPEF
        }
        Section sec;
        sec.index = (int)i;
        sec.start = s;
        sec.end = e;
        sec.pphd = s + 0x20;
        sec.pptn = sec.pphd + rd32(&data[sec.pphd + 0x14]);
        sec.ppva = sec.pphd + rd32(&data[sec.pphd + 0x18]);
        if (sec.ppva + 0x20 > data.size() || std::memcmp(&data[sec.ppva], "PPVA", 4) != 0) {
            logf("sec %u: PPVA missing at %zu, skip", i, sec.ppva);
            continue;
        }
        sec.va_size = rd32(&data[sec.ppva + 4]);
        sec.rec_base = rd32(&data[sec.ppva + 0x10]);
        sec.last = rd32(&data[sec.ppva + 0x14]);
        if (sec.rec_base > sec.last) {
            logf("sec %u: bad PPVA base=%u > last=%u, assume 0", i, sec.rec_base, sec.last);
            sec.rec_base = 0;
        }
        // PPTN program table: header {magic, size, 0x60, -1, 0, count, -1, -1},
        // then 0x60-byte entries at +0x20 with
        // {u32 record, u32 volume, .., u32 note_lo @+0x10, u32 note_hi @+0x14}.
        // The header field at +0x14 is the *last entry index*, not the entry count
        // (same convention as PPVA's `last`). For the sample table the space between
        // PPTN+0x20 and PPVA is exactly (count+1)*0x60, which proves it.
        if (sec.pptn + 0x20 <= data.size() && std::memcmp(&data[sec.pptn], "PPTN", 4) == 0) {
            uint32_t np = rd32(&data[sec.pptn + 0x14]);
            if (np < 0xFFFFu) ++np; else np = 0;
            if (np > 256) np = 256;
            const size_t pend = sec.ppva > sec.pptn + 0x20 ? sec.ppva : data.size();
            for (uint32_t p = 0; p < np; ++p) {
                size_t e = sec.pptn + 0x20 + 0x60ull * p;
                if (e + 0x18 > pend) break;
                SndProgram pr;
                pr.record = rd32(&data[e]);
                pr.volume = rd32(&data[e + 4]);
                pr.note_lo = rd32(&data[e + 0x10]);
                pr.note_hi = rd32(&data[e + 0x14]);
                sec.programs.push_back(pr);
            }
        }
        // Content length comes from the table entry.  The real audio base comes from the
        // section entry header: the engine (Shade_SeRegist) copies desc2
        // [start+desc2_off, +desc2_len) into a page and plays samples at
        // desc2_copy + PPVA.offset, so audio_base = section_start + desc2_off.  In the
        // original files desc2_off == align32(records_end); the old tail rule
        // (content_len - maxend) is only a fallback for a header we cannot trust.
        uint32_t clen = (rd32(&data[0x14 + 4 * i]) & mask) * 64u;
        if (clen == 0 || s + clen > data.size()) clen = (uint32_t)(e - s);
        sec.content_len = clen;
        uint32_t last = sec.last;
        if (last > sec.rec_base + 64) last = sec.rec_base + 64;
        uint32_t maxend = 0;
        for (uint32_t k = sec.rec_base; k <= last; ++k) {
            size_t rec = sec.ppva + 0x20 + 16ull * (k - sec.rec_base);
            if (rec + 16 > data.size()) break;
            uint32_t o = rd32(&data[rec]), sz = rd32(&data[rec + 8]);
            if (o == 0xFFFFFFFFu || sz == 0 || sz == 0xFFFFFFFFu) continue;
            if ((uint64_t)o + sz > clen) continue;
            if (o + sz > maxend) maxend = o + sz;
        }
        if (maxend == 0) {
            logf("sec %u: no valid records (last=%u), skip", i, sec.last);
            continue;
        }
        {
            const uint32_t d2 = (s + 0x10 <= data.size()) ? rd32(&data[s + 8]) : 0;
            sec.desc2_off = (d2 >> 16) * 0x20u;
            sec.desc2_len = (d2 & 0xFFFFu) * 0x20u;
            sec.desc2_present = sec.desc2_off >= 0x20 && sec.desc2_off < clen && sec.desc2_len >= 0x20;
            sec.desc2_ok = sec.desc2_present && (uint64_t)sec.desc2_off + sec.desc2_len <= clen &&
                           maxend <= sec.desc2_len;
            if (!sec.desc2_ok && sec.desc2_present)
                logf("sec %u: desc2 header unusable (off=%u len=%u clen=%u maxend=%u) -> tail rule",
                     i, sec.desc2_off, sec.desc2_len, clen, maxend);
        }
        sec.audio_base = sec.desc2_ok ? s + (size_t)sec.desc2_off : s + (size_t)(clen - maxend);
        uint32_t n = last - sec.rec_base + 1;
        for (uint32_t j = 0; j < n; ++j) {
            const uint32_t k = sec.rec_base + j;
            size_t rec = sec.ppva + 0x20 + 16ull * j;
            if (rec + 16 > data.size()) break;
            uint32_t o = rd32(&data[rec]), r = rd32(&data[rec + 4]), sz = rd32(&data[rec + 8]);
            if (o == 0xFFFFFFFFu || sz == 0 || sz == 0xFFFFFFFFu) continue;
            if (sec.end < sec.audio_base) continue;
            if ((uint64_t)o + sz > (uint64_t)(sec.end - sec.audio_base)) continue;
            Sample sp;
            sp.seg = (int)i;
            sp.index = (int)k;
            sp.off = o;
            sp.rate = r;
            sp.size = sz;
            sp.abs_off = sec.audio_base + o;
            scan_loop(&data[sp.abs_off], sp.size, &sp);
            sec.samples.push_back(sp);
        }
        sections.push_back(std::move(sec));
        if (sections.size() <= 5 || (i % 500) == 0) {
            const Section& z = sections.back();
            logf("sec %u: start=%zu end=%zu pphd=%zu pptn=%zu ppva=%zu clen=%u base=%u last=%u "
                 "maxend=%u audio_base=%zu samples=%zu",
                 i, z.start, z.end, z.pphd, z.pptn, z.ppva, z.content_len, z.rec_base, z.last, maxend,
                 z.audio_base, z.samples.size());
        }
    }
    logf("load: sections=%zu samples=%zu", sections.size(), [&] {
        size_t n = 0;
        for (const Section& s : sections) n += s.samples.size();
        return n;
    }());
    if (sections.empty()) {
        // Content sniffing (like PSound): accept a raw single section, or a file whose
        // container table we could not walk, by locating PPHD/PPVA directly.  No
        // filename/extension is ever consulted.
        if (load_raw_section()) {
            raw = true;
            logf("load: accepted as raw single section");
            return true;
        }
        if (err) *err = sniff_message();
        logf("load: FAILED no sections; %s", err ? err->c_str() : "?");
        return false;
    }
    return true;
}

std::string Pspsnd::sniff_message() const {
    char b[256];
    unsigned a0 = data.size() > 0 ? data[0] : 0, a1 = data.size() > 1 ? data[1] : 0;
    unsigned a2 = data.size() > 2 ? data[2] : 0, a3 = data.size() > 3 ? data[3] : 0;
    std::snprintf(b, sizeof b,
                  "not a PSPSND container (size %zu, first bytes %02X %02X %02X %02X, "
                  "count=%u chunk=%u shift=%u)",
                  data.size(), a0, a1, a2, a3, count, chunk, shift);
    return b;
}

bool Pspsnd::load_raw_section() {
    if (data.size() < 0x100) {
        logf("sniff: file too small (%zu)", data.size());
        return false;
    }
    size_t q = SIZE_MAX, v = SIZE_MAX;
    for (size_t i = 0; i + 4 <= data.size(); ++i)
        if (std::memcmp(&data[i], "PPHD", 4) == 0) {
            q = i;
            break;
        }
    if (q == SIZE_MAX || q < 0x20) {
        logf("sniff: no PPHD found (q=%zu)", q);
        return false;
    }
    for (size_t i = q; i + 4 <= data.size(); ++i)
        if (std::memcmp(&data[i], "PPVA", 4) == 0) {
            v = i;
            break;
        }
    if (v == SIZE_MAX || v + 0x20 > data.size()) {
        logf("sniff: PPHD at %zu but no usable PPVA (v=%zu)", q, v);
        return false;
    }
    logf("sniff: PPHD at %zu, PPVA at %zu -> raw section start=%zu", q, v, q - 0x20);

    Section sec;
    sec.index = 0;
    sec.start = q - 0x20;
    sec.end = data.size();
    sec.pphd = q;
    sec.pptn = q;
    sec.ppva = v;
    sec.va_size = rd32(&data[v + 4]);
    sec.rec_base = rd32(&data[v + 0x10]);
    sec.last = rd32(&data[v + 0x14]);
    if (sec.rec_base > sec.last) sec.rec_base = 0;
    uint32_t clen = (uint32_t)(sec.end - sec.start);
    sec.content_len = clen;
    uint32_t last = sec.last;
    if (last > sec.rec_base + 64) last = sec.rec_base + 64;
    uint32_t maxend = 0;
    for (uint32_t k = sec.rec_base; k <= last; ++k) {
        size_t rec = sec.ppva + 0x20 + 16ull * (k - sec.rec_base);
        if (rec + 16 > data.size()) break;
        uint32_t o = rd32(&data[rec]), sz = rd32(&data[rec + 8]);
        if (o == 0xFFFFFFFFu || sz == 0 || sz == 0xFFFFFFFFu) continue;
        if ((uint64_t)o + sz > clen) continue;
        if (o + sz > maxend) maxend = o + sz;
    }
    if (maxend == 0) return false;
    sec.audio_base = sec.start + (size_t)(clen - maxend);
    for (uint32_t k = sec.rec_base; k <= last; ++k) {
        size_t rec = sec.ppva + 0x20 + 16ull * (k - sec.rec_base);
        if (rec + 16 > data.size()) break;
        uint32_t o = rd32(&data[rec]), r = rd32(&data[rec + 4]), sz = rd32(&data[rec + 8]);
        if (o == 0xFFFFFFFFu || sz == 0 || sz == 0xFFFFFFFFu) continue;
        if (sec.end < sec.audio_base) continue;
        if ((uint64_t)o + sz > (uint64_t)(sec.end - sec.audio_base)) continue;
        Sample sp;
        sp.seg = 0;
        sp.index = (int)k;
        sp.off = o;
        sp.rate = r;
        sp.size = sz;
        sp.abs_off = sec.audio_base + o;
        scan_loop(&data[sp.abs_off], sp.size, &sp);
        sec.samples.push_back(sp);
    }
    if (sec.samples.empty()) return false;
    sections.push_back(std::move(sec));
    count = 1;
    mask = 0x7FFF;
    return true;
}

bool Pspsnd::save(const std::string& p, std::string* err) const { return dump(p, data, err); }

const Sample* Pspsnd::find(int seg, int index) const {
    if (seg < 0 || (size_t)seg >= sections.size()) return nullptr;
    for (const auto& s : sections[(size_t)seg].samples)
        if (s.index == index) return &s;
    return nullptr;
}

std::vector<uint8_t> Pspsnd::frames(const Sample& s) const {
    if (s.abs_off + s.size > data.size()) return {};
    return std::vector<uint8_t>(data.begin() + (std::ptrdiff_t)s.abs_off,
                                data.begin() + (std::ptrdiff_t)(s.abs_off + s.size));
}

// ---------------------------------------------------------------- PS-ADPCM
std::vector<int16_t> Pspsnd::decode(const uint8_t* raw, size_t n) {
    std::vector<int16_t> out;
    if (n < 16) return out;
    out.reserve((n / 16) * 28);
    int hist1 = 0, hist2 = 0;
    for (size_t p = 0; p + 15 < n; p += 16) {
        // VAG marker frame: flag byte 0x07.  On the retail file its payload is 0x77 filler
        // (decodes to a full-scale burst, RMS ~28672 while the neighbouring frames are 0),
        // so it must NOT be decoded — it only marks the end of the stream.  2088 of 2923
        // samples carry it 3-4 frames before the record end, 825 on the last frame,
        // 10 samples have none.  Stop *before* it.
        if (raw[p + 1] == 0x07) break;
        const bool loop_end_frame = (raw[p + 1] == 0x03);
        uint8_t head = raw[p];
        int sh = head & 0x0F;
        int filt = (head >> 4) & 0x0F;
        if (filt > 4) filt = 0;
        int c1 = kCoef[filt][0], c2 = kCoef[filt][1];
        for (size_t i = p + 2; i < p + 16; ++i) {
            uint8_t byte = raw[i];
            for (int half = 0; half < 2; ++half) {
                int nib = half == 0 ? (byte & 0x0F) : ((byte >> 4) & 0x0F);
                int s = nib << 12;
                if (s & 0x8000) s -= 0x10000;
                s >>= sh;
                s += (hist1 * c1 + hist2 * c2) >> 6;
                if (s > 32767) s = 32767;
                if (s < -32768) s = -32768;
                hist2 = hist1;
                hist1 = s;
                out.push_back((int16_t)s);
            }
        }
        if (loop_end_frame) break;  // 0x03 = loop end marker, the sample stops here
    }
    return out;
}

std::vector<int16_t> Pspsnd::decode_all(const uint8_t* raw, size_t n) {
    std::vector<int16_t> out;
    if (n < 16) return out;
    out.reserve((n / 16) * 28);
    int hist1 = 0, hist2 = 0;
    for (size_t p = 0; p + 15 < n; p += 16) {
        if (raw[p + 1] == 0x07) break;  // terminator frame: never decoded
        uint8_t head = raw[p];
        int sh = head & 0x0F;
        int filt = (head >> 4) & 0x0F;
        if (filt > 4) filt = 0;
        int c1 = kCoef[filt][0], c2 = kCoef[filt][1];
        for (size_t i = p + 2; i < p + 16; ++i) {
            uint8_t byte = raw[i];
            for (int half = 0; half < 2; ++half) {
                int nib = half == 0 ? (byte & 0x0F) : ((byte >> 4) & 0x0F);
                int s = nib << 12;
                if (s & 0x8000) s -= 0x10000;
                s >>= sh;
                s += (hist1 * c1 + hist2 * c2) >> 6;
                if (s > 32767) s = 32767;
                if (s < -32768) s = -32768;
                hist2 = hist1;
                hist1 = s;
                out.push_back((int16_t)s);
            }
        }
    }
    return out;
}

void Pspsnd::scan_loop(const uint8_t* raw, size_t n, Sample* sample) {
    sample->has_loop = false;
    sample->loop_start_frame = 0;
    sample->loop_end_frame = 0;
    if (!raw || n < 32) return;
    const uint32_t frames = (uint32_t)(n / 16);
    int64_t start = -1, end = -1;
    for (uint32_t f = 0; f < frames; ++f) {
        const uint8_t flag = raw[f * 16 + 1];
        if (flag == 0x06 && start < 0) start = f;
        if (flag == 0x03 && start >= 0) { end = f; break; }
    }
    if (start < 0 || end < start) return;
    sample->has_loop = true;
    sample->loop_start_frame = (uint32_t)start;
    sample->loop_end_frame = (uint32_t)end;
}

namespace {
// Flag layout observed on the retail file (see docs/PSPSND.md section 4):
//   0x02 = part of the looping sample, 0x06 = loop start, 0x03 = loop end,
//   0x00 = padding after the loop, 0x07 = one-shot terminator.
void write_loop_flags(std::vector<uint8_t>& raw, int64_t start, int64_t end) {
    const int64_t n = (int64_t)(raw.size() / 16);
    for (int64_t f = 0; f < n; ++f) {
        uint8_t flag = 0x00;
        if (f < start) flag = 0x02;
        else if (f == start) flag = 0x06;
        else if (f < end) flag = 0x02;
        else if (f == end) flag = 0x03;
        raw[(size_t)f * 16 + 1] = flag;
    }
}
}  // namespace

bool Pspsnd::set_sample_loop(int seg, int index, int64_t startFrame, int64_t endFrame,
                             std::string* err) {
    const Sample* found = find(seg, index);
    if (!found) {
        if (err) *err = "sample not found";
        return false;
    }
    std::vector<uint8_t> raw;
    {
        // Edit the audio that is actually pending (a staged WAV or a rate-only resample),
        // not the original bytes, so a WAV replacement / rate change is not undone here.
        const auto it = over.find({seg, index});
        raw = (it != over.end()) ? it->second : frames(*found);
    }
    if (raw.size() < 32) {
        if (err) *err = "sample is too short for loop markers";
        return false;
    }
    const int64_t n = (int64_t)(raw.size() / 16);
    if (startFrame < 0 || endFrame < 0) {
        // Disable: plain one-shot, single 0x07 terminator on the last frame.
        for (int64_t f = 0; f < n; ++f) raw[(size_t)f * 16 + 1] = 0x00;
        raw[(size_t)(n - 1) * 16 + 1] = 0x07;
        over[std::make_pair(seg, index)] = std::move(raw);
        const_cast<Sample*>(found)->has_loop = false;
        const_cast<Sample*>(found)->loop_start_frame = 0;
        const_cast<Sample*>(found)->loop_end_frame = 0;
        return true;
    }
    if (startFrame > endFrame || endFrame >= n) {
        if (err) *err = "loop range is outside the sample";
        return false;
    }
    write_loop_flags(raw, startFrame, endFrame);
    over[std::make_pair(seg, index)] = std::move(raw);
    Sample* mut = const_cast<Sample*>(found);
    mut->has_loop = true;
    mut->loop_start_frame = (uint32_t)startFrame;
    mut->loop_end_frame = (uint32_t)endFrame;
    return true;
}

std::vector<uint8_t> Pspsnd::encode(const std::vector<int16_t>& pcm, int filt, int shiftv) {
    if (filt < 0 || filt > 4) filt = 4;
    if (shiftv < 0) shiftv = 0;
    if (shiftv > 12) shiftv = 12;
    int c1 = kCoef[filt][0], c2 = kCoef[filt][1];
    std::vector<int16_t> v = pcm;
    while (v.size() % 28) v.push_back(0);
    std::vector<uint8_t> out;
    out.reserve(v.size() / 28 * 16);
    int hist1 = 0, hist2 = 0;
    for (size_t p = 0; p < v.size(); p += 28) {
        int nib[28];
        for (int k = 0; k < 28; ++k) {
            int pred = (hist1 * c1 + hist2 * c2) >> 6;
            int diff = (int)v[p + (size_t)k] - pred;
            // Quantisation step is (1 << (12 - shiftv)): the decoder reconstructs
            // pred + ((code << 12) >> shiftv).  Round to nearest, then clamp to -8..7
            // (a wrapped code would decode as a large step of the wrong sign).
            int qs = 12 - shiftv;
            int n0 = qs <= 0 ? diff : (diff + (1 << (qs - 1))) >> qs;
            if (n0 > 7) n0 = 7;
            if (n0 < -8) n0 = -8;
            int sv = pred + ((n0 << 12) >> shiftv);
            n0 &= 0x0F;
            if (sv > 32767) sv = 32767;
            if (sv < -32768) sv = -32768;
            hist2 = hist1;
            hist1 = sv;
            nib[k] = n0;
        }
        out.push_back((uint8_t)((filt << 4) | shiftv));
        out.push_back(0);
        for (int k = 0; k < 28; k += 2) out.push_back((uint8_t)((nib[k] & 0x0F) | ((nib[k + 1] & 0x0F) << 4)));
    }
    // Terminator frame, byte-for-byte the same shape the retail file uses:
    // header 00 07 followed by 0x77 filler (payload is never decoded).
    if (!out.empty()) {
        out.push_back(0x00);
        out.push_back(0x07);
        out.insert(out.end(), 14, 0x77);
    }
    return out;
}

// Per-frame exhaustive search over (filter, shift).  The decoder state carries over
// between frames, so each candidate is simulated from the same starting history and the
// winner's decoded samples become the new history.  This is what makes the encoder
// roughly 2x better than a fixed filter=4/shift=8 guess without changing the format.
std::vector<uint8_t> Pspsnd::encode_best(const std::vector<int16_t>& pcm, ProgressFn progress,
                                         void* ctx) {
    std::vector<int16_t> v = pcm;
    while (v.size() % 28) v.push_back(0);
    std::vector<uint8_t> out;
    out.reserve(v.size() / 28 * 16 + 16);
    int hist1 = 0, hist2 = 0;
    const size_t total_frames = v.size() / 28;
    size_t fi = 0;
    for (size_t p = 0; p < v.size(); p += 28, ++fi) {
        if (progress && (fi & 255) == 0)
            progress(25 + (int)(70ull * fi / (total_frames ? total_frames : 1)), PROG_ENCODE, ctx);
        int best_filt = 4, best_shift = 8;
        double best_err = -1.0;
        int best_nib[28] = {0};
        int best_h1 = hist1, best_h2 = hist2;
        for (int filt = 0; filt <= 4; ++filt) {
            int c1 = kCoef[filt][0], c2 = kCoef[filt][1];
            for (int sh = 0; sh <= 12; ++sh) {
                int h1 = hist1, h2 = hist2;
                double err = 0.0;
                int nib[28];
                for (int k = 0; k < 28; ++k) {
                    int pred = (h1 * c1 + h2 * c2) >> 6;
                    int diff = (int)v[p + (size_t)k] - pred;
                    // Quantisation step is (1 << (12 - sh)): the decoder reconstructs
                    // pred + ((code << 12) >> sh).  Round to nearest, then clamp to -8..7
                    // (a wrapped code would decode as a large step of the wrong sign).
                    int qs = 12 - sh;
                    int n0 = qs <= 0 ? diff : (diff + (1 << (qs - 1))) >> qs;
                    if (n0 > 7) n0 = 7;
                    if (n0 < -8) n0 = -8;
                    int sv = pred + ((n0 << 12) >> sh);
                    n0 &= 0x0F;
                    if (sv > 32767) sv = 32767;
                    if (sv < -32768) sv = -32768;
                    double d = (double)v[p + (size_t)k] - (double)sv;
                    err += d * d;
                    h2 = h1;
                    h1 = sv;
                    nib[k] = n0;
                }
                if (best_err < 0.0 || err < best_err) {
                    best_err = err;
                    best_filt = filt;
                    best_shift = sh;
                    best_h1 = h1;
                    best_h2 = h2;
                    for (int k = 0; k < 28; ++k) best_nib[k] = nib[k];
                }
                if (err == 0.0) break;  // exact fit, no better candidate
            }
        }
        hist1 = best_h1;
        hist2 = best_h2;
        out.push_back((uint8_t)((best_filt << 4) | best_shift));
        out.push_back(0);
        for (int k = 0; k < 28; k += 2)
            out.push_back((uint8_t)((best_nib[k] & 0x0F) | ((best_nib[k + 1] & 0x0F) << 4)));
    }
    if (progress) progress(97, PROG_ENCODE, ctx);
    if (!out.empty()) {
        out.push_back(0x00);
        out.push_back(0x07);
        out.insert(out.end(), 14, 0x77);
    }
    return out;
}

// ---------------------------------------------------------------- WAV
std::vector<uint8_t> Pspsnd::wav_bytes(const std::vector<int16_t>& pcm, uint32_t rate) {
    std::vector<uint8_t> v;
    uint32_t bytes = (uint32_t)(pcm.size() * 2);
    v.insert(v.end(), {'R', 'I', 'F', 'F'});
    wr32(v, 36 + bytes);
    v.insert(v.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    wr32(v, 16);
    v.push_back(1); v.push_back(0);          // PCM
    v.push_back(1); v.push_back(0);          // mono
    wr32(v, rate);
    wr32(v, rate * 2);
    v.push_back(2); v.push_back(0);          // block align
    v.push_back(16); v.push_back(0);         // bits
    v.insert(v.end(), {'d', 'a', 't', 'a'});
    wr32(v, bytes);
    for (int16_t s : pcm) {
        v.push_back((uint8_t)((uint16_t)s & 0xFF));
        v.push_back((uint8_t)(((uint16_t)s >> 8) & 0xFF));
    }
    return v;
}

// Convert one source sample of any supported layout to a normalised [-1,1) double.
// Only needed for float sources; integer sources use int_sample16() below so a mono
// 16-bit WAV round-trips bit-exactly.
static inline double unit_sample(const uint8_t* p, uint32_t bits) {
    if (bits == 32) {
        uint32_t u = rd32(p);
        float f;
        std::memcpy(&f, &u, 4);
        return (double)f;
    }
    if (bits == 64) {
        uint32_t lo = rd32(p), hi = rd32(p + 4);
        uint64_t u = ((uint64_t)hi << 32) | lo;
        double d;
        std::memcpy(&d, &u, 8);
        return d;
    }
    return 0.0;
}

// Integer sample -> 16-bit scale (exact for 16-bit, arithmetic shift otherwise).
static inline int32_t int_sample16(const uint8_t* p, uint32_t bits) {
    switch (bits) {
        case 8:
            return ((int32_t)p[0] - 128) * 256;
        case 16:
            return (int16_t)rd16(p);
        case 24: {
            int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16));
            if (v & 0x800000) v -= 0x1000000;
            return v >> 8;
        }
        case 32:
            return (int32_t)rd32(p) >> 16;
        default:
            return 0;
    }
}

int16_t Pspsnd::int16_of(const uint8_t* p, uint32_t format, uint32_t bits) {
    if (format == 3) {
        const double u = unit_sample(p, bits);
        double v = u * 32767.0;
        if (v > 32767.0) v = 32767.0;
        if (v < -32768.0) v = -32768.0;
        return static_cast<int16_t>(v < 0 ? v - 0.5 : v + 0.5);
    }
    return static_cast<int16_t>(int_sample16(p, bits));
}

bool Pspsnd::read_wav(const std::string& p, std::vector<int16_t>* pcm, uint32_t* rate,
                      std::string* err, WavInfo* info) {
    std::vector<uint8_t> b;
    if (!slurp(p, &b, err)) return false;
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) {
        if (err) *err = "not a WAV file";
        return false;
    }
    size_t pos = 12;
    uint32_t r = 44100, ch = 1, bits = 16, fmt = 1, block_align = 0;
    size_t data_off = 0, data_len = 0;
    bool have_fmt = false, have_data = false;
    while (pos + 8 <= b.size()) {
        uint32_t sz = rd32(&b[pos + 4]);
        size_t body = pos + 8;
        if (body + sz > b.size()) sz = (uint32_t)(b.size() - body);
        if (!std::memcmp(&b[pos], "fmt ", 4) && sz >= 16) {
            fmt = rd16(&b[body + 0]);
            ch = rd16(&b[body + 2]);
            r = rd32(&b[body + 4]);
            block_align = rd16(&b[body + 12]);
            bits = rd16(&b[body + 14]);
            // WAVE_FORMAT_EXTENSIBLE: the real format tag is the first two bytes of the
            // SubFormat GUID at +24 (1 = PCM, 3 = IEEE float).
            if (fmt == 0xFFFE && sz >= 40) fmt = rd16(&b[body + 24]);
            have_fmt = true;
        } else if (!std::memcmp(&b[pos], "data", 4)) {
            data_off = body;
            data_len = sz;
            have_data = true;
        }
        pos = body + sz + (sz & 1);
    }
    if (!have_fmt || !have_data) {
        if (err) *err = have_fmt ? "no data chunk" : "no fmt chunk";
        return false;
    }
    if (ch == 0 || ch > 8) {
        if (err) *err = "unsupported channel count";
        return false;
    }
    if (fmt != 1 && fmt != 3) {
        if (err) *err = "unsupported WAV format (PCM / IEEE float only)";
        return false;
    }
    if (fmt == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32) {
        if (err) *err = "unsupported bit depth";
        return false;
    }
    if (fmt == 3 && bits != 32 && bits != 64) {
        if (err) *err = "unsupported float depth";
        return false;
    }
    uint32_t bytes_per_sample = bits / 8;
    uint32_t frame_bytes = block_align ? block_align : bytes_per_sample * ch;
    if (frame_bytes < bytes_per_sample * ch) frame_bytes = bytes_per_sample * ch;
    size_t frames = frame_bytes ? data_len / frame_bytes : 0;
    std::vector<int16_t> out;
    out.reserve(frames);
    for (size_t i = 0; i < frames; ++i) {
        const uint8_t* base = &b[data_off + i * frame_bytes];
        if (fmt == 1) {
            int64_t acc = 0;
            for (uint32_t c = 0; c < ch; ++c)
                acc += int_sample16(base + (size_t)c * bytes_per_sample, bits);
            int32_t v;
            if (ch == 1) {
                v = (int32_t)acc;  // bit-exact mono passthrough
            } else {
                int64_t half = (int64_t)ch / 2;
                v = (int32_t)((acc >= 0 ? acc + half : acc - half) / (int64_t)ch);
            }
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            out.push_back((int16_t)v);
        } else {
            double acc = 0.0;
            for (uint32_t c = 0; c < ch; ++c)
                acc += unit_sample(base + (size_t)c * bytes_per_sample, bits);
            acc /= (double)ch;  // proper downmix: average, not "take channel 0"
            double v = acc * 32767.0;
            if (v > 32767.0) v = 32767.0;
            if (v < -32768.0) v = -32768.0;
            out.push_back((int16_t)(v < 0 ? v - 0.5 : v + 0.5));
        }
    }
    if (out.empty()) {
        if (err) *err = "no audio frames";
        return false;
    }
    if (info) {
        info->rate = r;
        info->channels = ch;
        info->bits = bits;
        info->format = fmt;
        info->frames = out.size();
    }
    *pcm = std::move(out);
    *rate = r;
    return true;
}

// Windowed-sinc resampler (Blackman window, 12 taps per side).  When downsampling the
// kernel is widened by src/dst, which low-passes the signal instead of aliasing it.
std::vector<int16_t> Pspsnd::resample(const std::vector<int16_t>& pcm, uint32_t src, uint32_t dst,
                                      ProgressFn progress, void* ctx) {
    if (src == dst || pcm.empty() || src == 0 || dst == 0) return pcm;
    const double kPi = 3.14159265358979323846;
    const int HALF = 12;
    double ratio = (double)dst / (double)src;          // output step, in input samples
    double cutoff = ratio < 1.0 ? ratio : 1.0;         // relative to input Nyquist
    size_t n = (size_t)((double)pcm.size() * ratio);
    std::vector<int16_t> out;
    out.reserve(n);
    const long last = (long)pcm.size() - 1;
    for (size_t i = 0; i < n; ++i) {
        if (progress && (i & 16383) == 0)
            progress(12 + (int)(10ull * i / (n ? n : 1)), PROG_RESAMPLE, ctx);
        double x = (double)i / ratio;
        long i0 = (long)x;
        double acc = 0.0, wsum = 0.0;
        for (int k = -HALF + 1; k <= HALF; ++k) {
            long idx = i0 + k;
            if (idx < 0 || idx > last) continue;
            double t = x - (double)idx;                 // distance, in input samples
            double a = t * cutoff;
            double s = (a > -1e-9 && a < 1e-9) ? 1.0 : std::sin(kPi * a) / (kPi * a);
            double u = t / (double)HALF;
            double w = 0.42 + 0.5 * std::cos(kPi * u) + 0.08 * std::cos(2 * kPi * u);
            double h = s * w * cutoff;
            acc += (double)pcm[(size_t)idx] * h;
            wsum += h;
        }
        double v = wsum != 0.0 ? acc / wsum : 0.0;
        if (v > 32767.0) v = 32767.0;
        if (v < -32768.0) v = -32768.0;
        out.push_back((int16_t)(v < 0 ? v - 0.5 : v + 0.5));
    }
    return out;
}

bool Pspsnd::extract_wav(int seg, int index, const std::string& out, size_t* ns, std::string* err) {
    const Sample* s = find(seg, index);
    if (!s) {
        if (err) *err = "sample not found";
        return false;
    }
    auto raw = frames(*s);
    auto pcm = decode(raw.data(), raw.size());
    if (ns) *ns = pcm.size();
    return dump(out, wav_bytes(pcm, s->rate), err);
}

bool Pspsnd::extract_wav_looped(int seg, int index, const std::string& out, int loops,
                                size_t* ns, std::string* err) {
    if (loops <= 0) return extract_wav(seg, index, out, ns, err);
    const Sample* s = find(seg, index);
    if (!s) {
        if (err) *err = "sample not found";
        return false;
    }
    auto raw = frames(*s);
    auto pcm = decode(raw.data(), raw.size());
    if (s->has_loop) {
        const size_t b = s->loop_start_sample();
        const size_t e = (size_t)s->loop_end_sample() + 1;  // exclusive
        if (b < e && e <= pcm.size()) {
            std::vector<int16_t> out_pcm;
            out_pcm.reserve(pcm.size() + (e - b) * (size_t)loops);
            out_pcm.insert(out_pcm.end(), pcm.begin(), pcm.begin() + (std::ptrdiff_t)b);
            for (int k = 0; k < loops; ++k) {
                out_pcm.insert(out_pcm.end(), pcm.begin() + (std::ptrdiff_t)b,
                               pcm.begin() + (std::ptrdiff_t)e);
            }
            out_pcm.insert(out_pcm.end(), pcm.begin() + (std::ptrdiff_t)e, pcm.end());
            pcm.swap(out_pcm);
        }
    }
    if (ns) *ns = pcm.size();
    return dump(out, wav_bytes(pcm, s->rate), err);
}

bool Pspsnd::replace_wav(int seg, int index, const std::string& wav, size_t* written, std::string* err) {
    const Sample* s = find(seg, index);
    if (!s) {
        if (err) *err = "sample not found";
        return false;
    }
    std::vector<int16_t> pcm;
    uint32_t rate = 0;
    if (!read_wav(wav, &pcm, &rate, err)) return false;
    pcm = resample(pcm, rate, s->rate);
    auto raw = encode(pcm);
    if (raw.size() > s->size) {
        if (err) {
            char buf[160];
            std::snprintf(buf, sizeof buf,
                          "encoded %zu bytes > original %u bytes (re-layout not supported)",
                          raw.size(), s->size);
            *err = buf;
        }
        return false;
    }
    raw.resize(s->size, 0);
    std::copy(raw.begin(), raw.end(), data.begin() + (std::ptrdiff_t)s->abs_off);
    if (written) *written = s->size;
    return true;
}

bool Pspsnd::replace_silence(int seg, int index, size_t* written, std::string* err) {
    const Sample* s = find(seg, index);
    if (!s) {
        if (err) *err = "sample not found";
        return false;
    }
    std::fill(data.begin() + (std::ptrdiff_t)s->abs_off,
              data.begin() + (std::ptrdiff_t)(s->abs_off + s->size), 0);
    if (written) *written = s->size;
    return true;
}

// ---------------------------------------------------------------- VAGp
std::vector<uint8_t> Pspsnd::wrap_vagp(const uint8_t* frames, size_t n, uint32_t rate,
                                       const std::string& name, bool normalize_flags) {
    std::vector<uint8_t> body(frames, frames + n);
    if (normalize_flags) {
        for (size_t p = 0; p + 15 < body.size(); p += 16)
            if (body[p + 1] == 7) body[p + 1] = 0;
    }
    std::vector<uint8_t> v(0x30, 0);          // VAGp header
    std::memcpy(v.data(), "VAGp", 4);
    auto put32at = [&](size_t off, uint32_t x) {
        v[off] = (uint8_t)(x & 0xFF);
        v[off + 1] = (uint8_t)((x >> 8) & 0xFF);
        v[off + 2] = (uint8_t)((x >> 16) & 0xFF);
        v[off + 3] = (uint8_t)((x >> 24) & 0xFF);
    };
    put32at(0x04, 0x20);                      // version
    put32at(0x08, 0x00);                      // reserved
    put32at(0x0C, (uint32_t)body.size());     // payload bytes
    put32at(0x10, rate);                      // sampling rate
    for (size_t i = 0; i < name.size() && 0x14 + i < 0x30; ++i) v[0x14 + i] = (uint8_t)name[i];
    v.insert(v.end(), body.begin(), body.end());
    return v;
}

bool Pspsnd::unwrap_vag(const std::vector<uint8_t>& blob, std::vector<uint8_t>* frames, uint32_t* rate) {
    if (blob.size() < 0x30) return false;
    if (std::memcmp(blob.data(), "VAGp", 4) && std::memcmp(blob.data(), "VAGi", 4) &&
        std::memcmp(blob.data(), "VAG1", 4))
        return false;
    if (rate) *rate = rd32(&blob[0x10]);
    if (frames) frames->assign(blob.begin() + 0x30, blob.end());
    return true;
}

// ---------------------------------------------------------------- report
std::string Report::to_json() const {
    std::ostringstream os;
    os << "{\n  \"ok\": " << (ok() ? "true" : "false") << ",\n  \"sections\": " << sections
       << ",\n  \"samples\": " << samples << ",\n  \"problems\": [";
    for (size_t i = 0; i < problems.size(); ++i) {
        if (i) os << ", ";
        os << "\"" << json_escape(problems[i]) << "\"";
    }
    os << "]\n}";
    return os.str();
}

Report Pspsnd::check() const {
    Report r;
    r.sections = sections.size();
    for (const auto& sec : sections) {
        r.samples += sec.samples.size();
        if (sec.audio_base > sec.end) {
            char buf[96];
            std::snprintf(buf, sizeof buf, "section %d: audio base beyond section end", sec.index);
            r.problems.push_back(buf);
        }
        if (sec.content_len && !raw) {
            uint32_t maxend = 0;
            for (const auto& s : sec.samples)
                if (s.off + s.size > maxend) maxend = s.off + s.size;
            if ((sec.content_len % 64) != 0) {
                char buf[96];
                std::snprintf(buf, sizeof buf, "section %d: content length not 64-aligned", sec.index);
                r.problems.push_back(buf);
            }
            if (sec.desc2_present && !sec.desc2_ok && maxend) {
                // The engine truncates the copied sample area at desc2_len, so a record
                // reaching past it reads outside the heap page (audible as noise).
                char buf[128];
                std::snprintf(buf, sizeof buf,
                              "section %d: desc2 length %u is smaller than audio end %u",
                              sec.index, sec.desc2_len, maxend);
                r.problems.push_back(buf);
            } else if (sec.desc2_ok) {
                if ((sec.desc2_len % 0x20) != 0 || (sec.desc2_off % 0x20) != 0) {
                    char buf[96];
                    std::snprintf(buf, sizeof buf, "section %d: desc2 not 32-aligned", sec.index);
                    r.problems.push_back(buf);
                }
                if (sec.desc2_off + sec.desc2_len > sec.content_len) {
                    char buf[96];
                    std::snprintf(buf, sizeof buf, "section %d: desc2 crosses section end", sec.index);
                    r.problems.push_back(buf);
                }
            } else if (maxend && ((sec.content_len - maxend) % 16) != 0) {
                char buf[96];
                std::snprintf(buf, sizeof buf, "section %d: audio base not 16-aligned", sec.index);
                r.problems.push_back(buf);
            }
        }
        for (const auto& s : sec.samples) {
            if (s.abs_off + s.size > sec.end) {
                char buf[96];
                std::snprintf(buf, sizeof buf, "section %d sample %d crosses section end", sec.index, s.index);
                r.problems.push_back(buf);
            }
        }
    }
    return r;
}

std::vector<std::pair<uint32_t, size_t>> Pspsnd::rate_stats() const {
    std::map<uint32_t, size_t> m;
    for (const auto& sec : sections)
        for (const auto& s : sec.samples) m[s.rate]++;
    return std::vector<std::pair<uint32_t, size_t>>(m.begin(), m.end());
}

}  // namespace ipsaudio

// ---------------------------------------------------------------------------
static inline void put32(std::vector<uint8_t>& v, size_t off, uint32_t x) {
    if (v.size() < off + 4) v.resize(off + 4, 0);
    v[off] = (uint8_t)(x & 0xFF);
    v[off + 1] = (uint8_t)((x >> 8) & 0xFF);
    v[off + 2] = (uint8_t)((x >> 16) & 0xFF);
    v[off + 3] = (uint8_t)((x >> 24) & 0xFF);
}

namespace ipsaudio {
static inline void put32(std::vector<uint8_t>& v, size_t off, uint32_t x) {
    if (v.size() < off + 4) v.resize(off + 4, 0);
    v[off] = (uint8_t)(x & 0xFF);
    v[off + 1] = (uint8_t)((x >> 8) & 0xFF);
    v[off + 2] = (uint8_t)((x >> 16) & 0xFF);
    v[off + 3] = (uint8_t)((x >> 24) & 0xFF);
}

// Relayout: rebuild the whole file with the canonical section layout and a refreshed
// container index, so a longer sample never shifts the following audio.
//
// The engine addresses audio through the entry-header descriptors (see Section), so a
// rebuilt section has to write both descriptors and place the audio where desc2 says:
//   records -> gap -> audio -> tail pad
//   desc2_off = align32(records_end);  desc2_len = align32(maxend)
//   desc1_off = 0x20; desc1_len = desc2_off - 0x20
//   content   = align64(desc2_off + desc2_len)
// This matches every original section (2123 of 2123 well-formed ones).

bool Pspsnd::replace_wav_auto(int seg, int index, const std::string& wav, size_t* written,
                              bool* rebuilt, std::string* err) {
    if (rebuilt) *rebuilt = false;
    std::vector<int16_t> pcm;
    uint32_t rate = 0;
    if (!read_wav(wav, &pcm, &rate, err)) return false;
    const Sample* sp = find(seg, index);
    if (!sp) {
        if (err) *err = "sample not found";
        return false;
    }
    if (rate != sp->rate) pcm = resample(pcm, rate, sp->rate);
    std::vector<uint8_t> fr = encode(pcm);
    if (fr.size() < 16) fr.resize(16, 0);
    fr.resize((fr.size() + 15) / 16 * 16, 0);
    if (fr.size() == sp->size) {
        over.erase({seg, index});
        over_rate.erase({seg, index});
        rate_only.erase({seg, index});
        return replace_wav(seg, index, wav, written, err);
    }
    rate_only.erase({seg, index});
    over_rate.erase({seg, index});
    over[{seg, index}] = fr;
    if (written) *written = fr.size();
    if (rebuilt) *rebuilt = true;
    return true;
}

bool Pspsnd::replace_wav_relayout(int seg, int index, const std::string& wav, size_t* written,
                                  std::string* err) {
    std::vector<int16_t> pcm;
    uint32_t rate = 0;
    if (!read_wav(wav, &pcm, &rate, err)) return false;
    const Sample* sp = find(seg, index);
    if (!sp) {
        if (err) *err = "sample not found";
        return false;
    }
    if (rate != sp->rate) pcm = resample(pcm, rate, sp->rate);
    auto fr = encode(pcm);
    if (fr.size() < 16) fr.resize(16, 0);
    fr.resize((fr.size() + 15) / 16 * 16, 0);
    rate_only.erase({seg, index});
    over_rate.erase({seg, index});
    over[{seg, index}] = fr;
    if (written) *written = fr.size();
    return true;
}

// ---------------------------------------------------------------- deferred edits
// One replacement = read WAV (any layout) -> mono 16-bit -> resample to the *original*
// sample's rate -> per-frame optimised PS-ADPCM.  The result is only kept in `over`;
// the container is untouched until commit() rebuilds the index once for all edits.
bool Pspsnd::stage_wav(int seg, int index, const std::string& wav, StageInfo* info,
                       std::string* err, bool keep_rate, uint32_t custom_rate,
                       ProgressFn progress, void* ctx, const LoudnessCond* loudness,
                       LoudnessResult* loudness_result) {
    const Sample* sp = find(seg, index);
    if (!sp) {
        if (err) *err = "sample not found";
        return false;
    }
    if (loudness_result) *loudness_result = LoudnessResult();
    if (custom_rate != 0 && (custom_rate < 4000 || custom_rate > 96000)) {
        if (err) *err = "unsupported sample rate (4000..96000 Hz)";
        return false;
    }
    std::vector<int16_t> pcm;
    uint32_t rate = 0;
    WavInfo wi;
    if (progress) progress(2, PROG_READ, ctx);
    if (!read_wav(wav, &pcm, &rate, err, &wi)) return false;
    if (progress) progress(12, PROG_READ, ctx);
    if (loudness && loudness->enabled && !pcm.empty()) {
        const LoudnessResult lr = loudness_apply(pcm, 1, rate, *loudness);
        if (loudness_result) *loudness_result = lr;
        logf("loudness: seg %d #%d %s", seg, index, loudness_describe(lr).c_str());
    }
    const uint32_t dst_rate = custom_rate ? custom_rate : ((keep_rate && rate) ? rate : sp->rate);
    StageInfo si;
    si.src_rate = rate;
    si.dst_rate = dst_rate;
    si.src_channels = wi.channels;
    si.src_bits = wi.bits;
    si.src_format = wi.format;
    si.src_frames = pcm.size();
    si.old_bytes = sp->size;
    if (progress) progress(12, PROG_RESAMPLE, ctx);
    if (rate != dst_rate) pcm = resample(pcm, rate, dst_rate, progress, ctx);
    if (dst_rate != sp->rate)
        over_rate[{seg, index}] = dst_rate;
    else
        over_rate.erase({seg, index});
    si.dst_frames = pcm.size();
    if (progress) progress(24, PROG_ENCODE, ctx);
    std::vector<uint8_t> fr = encode_best(pcm, progress, ctx);
    if (fr.size() < 16) fr.resize(16, 0);
    fr.resize((fr.size() + 15) / 16 * 16, 0);
    si.raw_bytes = fr.size();
    // v0.16.7: the loop in effect right now can live in the staged (pending) audio - an
    // A-B edit or an earlier import - rather than in the stored sample fields; prefer the
    // staged markers and fall back to the stored ones.  Keep the loop (scaled onto the new
    // frame count) in both cases.
    bool have_loop = sp->has_loop;
    int64_t loop_sf = sp->loop_start_frame;
    int64_t loop_ef = sp->loop_end_frame;
    int64_t oldn = (int64_t)(sp->size / 16);
    {
        const auto oit = over.find({seg, index});
        if (oit != over.end() && oit->second.size() >= 32) {
            Sample tmp = *sp;
            scan_loop(oit->second.data(), oit->second.size(), &tmp);
            have_loop = tmp.has_loop;
            loop_sf = tmp.loop_start_frame;
            loop_ef = tmp.loop_end_frame;
            oldn = (int64_t)(oit->second.size() / 16);
        }
    }
    if (have_loop && fr.size() >= 32) {
        const int64_t newn = (int64_t)(fr.size() / 16);
        int64_t ns = oldn > 1 ? (int64_t)((loop_sf * newn + oldn / 2) / oldn) : 0;
        int64_t ne = oldn > 1 ? (int64_t)((loop_ef * newn + oldn / 2) / oldn) : newn - 1;
        if (ns < 0) ns = 0;
        if (ne >= newn) ne = newn - 1;
        if (ne < ns) ne = ns;
        write_loop_flags(fr, ns, ne);
        logf("stage: kept loop %lld..%lld -> %lld..%lld frames", (long long)loop_sf,
             (long long)loop_ef, (long long)ns, (long long)ne);
    }
    rate_only.erase({seg, index});
    over[{seg, index}] = std::move(fr);
    if (progress) progress(98, PROG_WRITE, ctx);
    if (info) *info = si;
    logf("stage: seg %d #%d %u Hz %u ch %u bit -> %u Hz, %zu -> %zu frames, %zu bytes (was %u)",
         seg, index, si.src_rate, si.src_channels, si.src_bits, si.dst_rate, si.src_frames,
         si.dst_frames, si.raw_bytes, si.old_bytes);
    return true;
}

bool Pspsnd::stage_silence(int seg, int index, StageInfo* info, std::string* err) {
    const Sample* sp = find(seg, index);
    if (!sp) {
        if (err) *err = "sample not found";
        return false;
    }
    StageInfo si;
    si.src_rate = si.dst_rate = sp->rate;
    si.old_bytes = sp->size;
    // One silent frame plus the terminator: valid, minimal, and still a legal sample.
    std::vector<int16_t> zero(28, 0);
    std::vector<uint8_t> fr = encode(zero, 0, 0);
    fr.resize((fr.size() + 15) / 16 * 16, 0);
    si.dst_frames = 28;
    si.raw_bytes = fr.size();
    rate_only.erase({seg, index});
    over[{seg, index}] = std::move(fr);
    if (info) *info = si;
    return true;
}

// Changes only the sampling rate of one existing sample: resample its current audio to
// `new_rate`, re-encode it, re-apply the loop markers (scaled into the new frame count)
// and stage it.  This is the "custom rate" edit applied to the selected sample without
// replacing its audio, i.e. what the Rate field on the SND page is for.
//
// The base audio is the pending audio when anything is staged for that sample (a WAV
// replacement, a previous rate change or an edited loop), otherwise the original stored
// bytes.  Setting the rate back to the stored one removes a rate-only edit completely,
// leaving the sample untouched (pending() drops back to 0); a rate that already matches
// the pending audio is a no-op.
bool Pspsnd::stage_rate(int seg, int index, uint32_t new_rate, StageInfo* info,
                        std::string* err, ProgressFn progress, void* ctx) {
    if (err) err->clear();
    const Sample* sp = find(seg, index);
    if (!sp) {
        if (err) *err = "sample not found";
        return false;
    }
    if (new_rate < 4000 || new_rate > 96000) {
        if (err) *err = "unsupported sample rate (4000..96000 Hz)";
        return false;
    }
    const std::pair<int, int> key{seg, index};
    const bool had_rate_only = rate_only.count(key) > 0;
    const bool had_audio = over.find(key) != over.end();
    if (had_rate_only && new_rate == sp->rate) {
        // Back to the stored rate: the rate-only edit is no edit at all.
        unstage(seg, index);
        logf("stage_rate: seg %d #%d back to original %u Hz (unstaged)", seg, index,
             (unsigned)new_rate);
        if (info) {
            StageInfo si;
            si.src_rate = sp->rate;
            si.dst_rate = new_rate;
            si.old_bytes = sp->size;
            *info = si;
        }
        return true;
    }
    std::vector<uint8_t> src;
    uint32_t src_rate = sp->rate ? sp->rate : 22050;
    if (had_audio) {
        // Build on the pending audio (staged WAV / previous rate change / edited loop) so
        // an edit is never undone by a later one; an unstaged sample is read from disk.
        src = over[key];
        const auto orr = over_rate.find(key);
        if (orr != over_rate.end() && orr->second) src_rate = orr->second;
    } else {
        src = frames(*sp);
    }
    if (src.size() < 16) {
        if (err) *err = "sample data missing";
        return false;
    }
    StageInfo si;
    si.src_rate = src_rate;
    si.dst_rate = new_rate;
    si.old_bytes = sp->size;
    if (new_rate == src_rate) {
        // Already playing at that rate: nothing to resample.
        if (info) *info = si;
        return true;
    }
    if (progress) progress(2, PROG_READ, ctx);
    std::vector<int16_t> pcm = decode(src.data(), src.size());
    if (pcm.empty()) {
        if (err) *err = "sample cannot be decoded";
        return false;
    }
    si.src_frames = pcm.size();
    if (progress) progress(12, PROG_RESAMPLE, ctx);
    pcm = resample(pcm, src_rate, new_rate, progress, ctx);
    si.dst_frames = pcm.size();
    if (progress) progress(24, PROG_ENCODE, ctx);
    std::vector<uint8_t> fr = encode_best(pcm, progress, ctx);
    if (fr.size() < 16) fr.resize(16, 0);
    fr.resize((fr.size() + 15) / 16 * 16, 0);
    si.raw_bytes = fr.size();
    // Loop markers travel with the pending audio (staged WAV, edited loop or stored loop),
    // so scan the source bytes rather than trusting the Sample's stored fields.
    Sample lsrc = *sp;
    scan_loop(src.data(), src.size(), &lsrc);
    if (lsrc.has_loop && fr.size() >= 32) {
        // Re-apply the pending audio's loop markers (a staged WAV carries its own, an
        // untouched sample carries its stored ones), scaled into the new frame count.
        const int64_t oldn = (int64_t)(src.size() / 16);
        const int64_t newn = (int64_t)(fr.size() / 16);
        int64_t ns = oldn > 1 ? (int64_t)(((int64_t)lsrc.loop_start_frame * newn + oldn / 2) / oldn) : 0;
        int64_t ne = oldn > 1 ? (int64_t)(((int64_t)lsrc.loop_end_frame * newn + oldn / 2) / oldn) : newn - 1;
        if (ns < 0) ns = 0;
        if (ne >= newn) ne = newn - 1;
        if (ne < ns) ne = ns;
        write_loop_flags(fr, ns, ne);
        logf("stage_rate: kept loop %lld..%lld -> %lld..%lld frames",
             (long long)lsrc.loop_start_frame, (long long)lsrc.loop_end_frame, (long long)ns,
             (long long)ne);
    }
    over[key] = std::move(fr);
    if (new_rate != sp->rate)
        over_rate[key] = new_rate;
    else
        over_rate.erase(key);
    if (had_audio)
        rate_only.erase(key);
    else
        rate_only.insert(key);
    if (progress) progress(98, PROG_WRITE, ctx);
    if (info) *info = si;
    logf("stage_rate: seg %d #%d %u Hz -> %u Hz, %zu -> %zu frames, %zu bytes (was %u)", seg,
         index, si.src_rate, si.dst_rate, si.src_frames, si.dst_frames, si.raw_bytes,
         (unsigned)si.old_bytes);
    return true;
}

void Pspsnd::unstage(int seg, int index) {
    over.erase({seg, index});
    over_rate.erase({seg, index});
    rate_only.erase({seg, index});
}

bool Pspsnd::staged(int seg, int index) const {
    return over.find({seg, index}) != over.end();
}

bool Pspsnd::commit(const std::string& out, size_t* bytes, std::string* err,
                    ProgressFn progress, void* ctx) {
    std::vector<uint8_t> nb;
    if (progress) progress(8, PROG_WRITE, ctx);
    if (!rebuild(&nb, err)) return false;
    if (progress) progress(45, PROG_WRITE, ctx);
    if (!dump(out, nb, err)) return false;
    if (bytes) *bytes = nb.size();
    if (progress) progress(80, PROG_WRITE, ctx);
    logf("commit: %zu staged edit(s) -> '%s' (%zu bytes)", over.size(), out.c_str(), nb.size());
    // Re-read so the UI sees the new sizes and offsets; edits are now part of the file.
    std::string lerr;
    if (!load(out, &lerr)) {
        if (err) *err = "written, but reloading failed: " + lerr;
        return false;
    }
    over.clear();
    over_rate.clear();
    rate_only.clear();
    if (progress) progress(100, PROG_DONE, ctx);
    return true;
}

bool Pspsnd::append_sample(int seg, const std::string& wav, uint32_t rate, int64_t loop_start,
                           int64_t loop_end, std::string* err, ProgressFn progress,
                           void* ctx, const LoudnessCond* loudness,
                           LoudnessResult* loudness_result) {
    if (loudness_result) *loudness_result = LoudnessResult();
    if (raw) {
        if (err) *err = "a raw single-section file cannot hold extra samples";
        return false;
    }
    Section* sec = nullptr;
    for (auto& s : sections)
        if (s.index == seg) sec = &s;
    if (!sec) {
        if (err) *err = "no such section: " + std::to_string(seg);
        return false;
    }
    std::vector<int16_t> pcm;
    uint32_t src_rate = 0;
    if (progress) progress(2, PROG_READ, ctx);
    if (!read_wav(wav, &pcm, &src_rate, err, nullptr)) return false;
    if (progress) progress(12, PROG_READ, ctx);
    if (loudness && loudness->enabled && !pcm.empty()) {
        const LoudnessResult lr = loudness_apply(pcm, 1, src_rate, *loudness);
        if (loudness_result) *loudness_result = lr;
        logf("loudness: append seg %d %s", seg, loudness_describe(lr).c_str());
    }
    if (rate == 0) rate = src_rate;
    if (rate < 4000 || rate > 96000) {
        if (err) *err = "unsupported sample rate";
        return false;
    }
    if (progress) progress(12, PROG_RESAMPLE, ctx);
    if (src_rate != rate) pcm = resample(pcm, src_rate, rate, progress, ctx);
    if (progress) progress(24, PROG_ENCODE, ctx);
    std::vector<uint8_t> bytes = encode_best(pcm, progress, ctx);
    if (bytes.empty()) {
        if (err) *err = "cannot encode";
        return false;
    }
    while (bytes.size() % 16) bytes.push_back(0);

    const int new_index = (int)sec->last + 1;
    Sample sp;
    sp.seg = seg;
    sp.index = new_index;
    sp.rate = rate;
    sp.size = (uint32_t)bytes.size();
    sp.off = 0;
    sp.abs_off = 0;
    sp.has_loop = false;
    if (loop_end > loop_start && loop_start >= 0) {
        const uint32_t frames = (uint32_t)(bytes.size() / 16);
        int64_t sf = loop_start / 28;
        int64_t ef = loop_end / 28;
        if (sf < 0) sf = 0;
        if (ef >= (int64_t)frames) ef = (int64_t)frames - 1;
        if (sf <= ef && ef >= 0) {
            write_loop_flags(bytes, (uint32_t)sf, (uint32_t)ef);
            sp.has_loop = true;
            sp.loop_start_frame = (uint32_t)sf;
            sp.loop_end_frame = (uint32_t)ef;
        }
    }
    sec->last = (uint32_t)new_index;
    sec->samples.push_back(sp);
    over[std::make_pair(seg, new_index)] = std::move(bytes);
    if (progress) progress(98, PROG_WRITE, ctx);
    logf("append: seg %d #%d rate=%u pcm=%zu", seg, new_index, rate, pcm.size());
    return true;
}

// v0.16.7: re-render a sample that append_sample() created.  The entry stays at the same
// index and keeps its rate and loop markers; only the staged audio bytes are replaced.
bool Pspsnd::restage_appended(int seg, int index, const std::string& wav, int64_t loop_start,
                              int64_t loop_end, std::string* err, ProgressFn progress,
                              void* ctx, const LoudnessCond* loudness,
                              LoudnessResult* loudness_result) {
    if (loudness_result) *loudness_result = LoudnessResult();
    const Sample* sp = find(seg, index);
    if (!sp) {
        if (err) *err = "no such sample";
        return false;
    }
    if (over.find({seg, index}) == over.end()) {
        if (err) *err = "sample has no staged audio to re-render";
        return false;
    }
    std::vector<int16_t> pcm;
    uint32_t src_rate = 0;
    if (progress) progress(2, PROG_READ, ctx);
    if (!read_wav(wav, &pcm, &src_rate, err, nullptr)) return false;
    if (progress) progress(12, PROG_READ, ctx);
    if (loudness && loudness->enabled && !pcm.empty()) {
        const LoudnessResult lr = loudness_apply(pcm, 1, src_rate, *loudness);
        if (loudness_result) *loudness_result = lr;
        logf("loudness: restage seg %d #%d %s", seg, index, loudness_describe(lr).c_str());
    }
    const uint32_t rate = sp->rate ? sp->rate : src_rate;
    if (rate < 4000 || rate > 96000) {
        if (err) *err = "unsupported sample rate";
        return false;
    }
    if (progress) progress(12, PROG_RESAMPLE, ctx);
    if (src_rate != rate) pcm = resample(pcm, src_rate, rate, progress, ctx);
    if (progress) progress(24, PROG_ENCODE, ctx);
    std::vector<uint8_t> bytes = encode_best(pcm, progress, ctx);
    if (bytes.size() < 16) {
        if (err) *err = "cannot encode";
        return false;
    }
    while (bytes.size() % 16) bytes.push_back(0);
    Sample* mut = const_cast<Sample*>(sp);
    mut->has_loop = false;
    if (loop_end > loop_start && loop_start >= 0) {
        const uint32_t frames = (uint32_t)(bytes.size() / 16);
        int64_t sf = loop_start / 28;
        int64_t ef = loop_end / 28;
        if (sf < 0) sf = 0;
        if (ef >= (int64_t)frames) ef = (int64_t)frames - 1;
        if (sf <= ef && ef >= 0) {
            write_loop_flags(bytes, (uint32_t)sf, (uint32_t)ef);
            mut->has_loop = true;
            mut->loop_start_frame = (uint32_t)sf;
            mut->loop_end_frame = (uint32_t)ef;
        }
    }
    mut->size = (uint32_t)bytes.size();
    over[{seg, index}] = std::move(bytes);
    if (progress) progress(98, PROG_WRITE, ctx);
    logf("restage: seg %d #%d rate=%u pcm=%zu loop=%d", seg, index, rate, pcm.size(),
         (int)mut->has_loop);
    return true;
}

bool Pspsnd::restore_sample_meta(int seg, int index, uint32_t in_rate, uint32_t in_size,
                                 bool has_loop, uint32_t loop_start_frame,
                                 uint32_t loop_end_frame, std::string* err) {
    if (seg < 0 || seg >= (int)sections.size()) {
        if (err) *err = "bad section index";
        return false;
    }
    if (index < 0) {
        if (err) *err = "bad sample index";
        return false;
    }
    Section& sec = sections[(size_t)seg];
    Sample sp;
    sp.seg = seg;
    sp.index = index;
    sp.rate = in_rate;
    sp.size = in_size;
    sp.off = 0;
    sp.abs_off = 0;
    sp.has_loop = has_loop;
    sp.loop_start_frame = has_loop ? loop_start_frame : 0;
    sp.loop_end_frame = has_loop ? loop_end_frame : 0;
    bool replaced = false;
    for (Sample& s : sec.samples) {
        if (s.index == index) {
            s = sp;
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        sec.samples.push_back(sp);
        std::sort(sec.samples.begin(), sec.samples.end(),
                  [](const Sample& a, const Sample& b) { return a.index < b.index; });
    }
    if ((int)sec.last < index) sec.last = (uint32_t)index;
    logf("restore_sample_meta: seg %d #%d rate=%u size=%u loop=%d", seg, index, in_rate, in_size,
         (int)has_loop);
    return true;
}

bool Pspsnd::rebuild(std::vector<uint8_t>* out, std::string* err) const {
    if (sections.empty()) {
        if (err) *err = "nothing loaded";
        return false;
    }
    const size_t n = sections.size();
    std::vector<uint8_t> body;
    std::vector<uint32_t> table(n + 1, 0);
    size_t start = ((0x14 + 4 * (n + 1)) + 2047) & ~(size_t)2047;
    const size_t body_start = start;
    for (size_t i = 0; i < n; ++i) {
        const Section& sec = sections[i];
        // Sections that were not touched are copied through verbatim (only their position
        // changes), so untouched audio and headers stay byte-identical to the original.
        bool touched = false;
        for (const auto& kv : over)
            if (kv.first.first == sec.index) { touched = true; break; }
        if (!touched) {
            size_t clen = sec.content_len ? sec.content_len : (sec.end - sec.start);
            if (sec.start + clen > data.size()) {
                if (err) *err = "bad section";
                return false;
            }
            std::vector<uint8_t> keep(data.begin() + (ptrdiff_t)sec.start,
                                      data.begin() + (ptrdiff_t)(sec.start + clen));
            size_t padded = (keep.size() + 2047) & ~(size_t)2047;
            keep.resize(padded, 0);
            body.insert(body.end(), keep.begin(), keep.end());
            uint32_t lo = (uint32_t)(clen / 64);
            if (lo > mask) lo = mask;
            table[i] = ((uint32_t)(start / chunk) << shift) | lo;
            start += padded;
            continue;
        }
        const size_t hdr_end = sec.ppva + 0x20;
        if (hdr_end > data.size() || sec.start > hdr_end) {
            if (err) *err = "bad section";
            return false;
        }
        std::vector<uint8_t> buf(data.begin() + (ptrdiff_t)sec.start,
                                 data.begin() + (ptrdiff_t)hdr_end);
        const uint32_t base = sec.rec_base;
        const uint32_t last = sec.last;
        const size_t nrec = (size_t)(last - base + 1);
        // The record count lives in the PPVA header; append_sample() grows it, so it has
        // to be written back here or a reload would drop the new records.  The base
        // field (+0x10) is already copied from the original header above.
        if (sec.ppva + 0x14 + 4 <= data.size() && sec.ppva >= sec.start)
            put32(buf, (size_t)(sec.ppva - sec.start) + 0x14, sec.last);
        const size_t recs = nrec * 16;
        buf.resize((hdr_end - sec.start) + recs, 0);
        for (uint32_t j = 0; j < nrec; ++j) {
            size_t r = (hdr_end - sec.start) + 16ull * j;
            put32(buf, r + 0, 0xFFFFFFFFu);
            put32(buf, r + 4, 0xFFFFFFFFu);
            put32(buf, r + 8, 0xFFFFFFFFu);
            put32(buf, r + 12, 0xFFFFFFFFu);
        }
        std::vector<std::vector<uint8_t>> blobs(nrec);
        uint32_t maxend = 0;
        for (uint32_t j = 0; j < nrec; ++j) {
            const uint32_t k = base + j;
            const Sample* sp = nullptr;
            for (const auto& x : sec.samples)
                if (x.index == (int)k) { sp = &x; break; }
            if (!sp) continue;
            auto it = over.find({sec.index, (int)k});
            if (it != over.end()) {
                blobs[j] = it->second;
            } else {
                if (sp->abs_off + sp->size > data.size()) continue;
                blobs[j].assign(data.begin() + (ptrdiff_t)sp->abs_off,
                                data.begin() + (ptrdiff_t)(sp->abs_off + sp->size));
            }
            maxend += (uint32_t)blobs[j].size();
        }
        // Canonical original layout: records -> gap -> audio -> tail pad, described by the
        // entry header (see Section): desc2_off = align32(records_end),
        // desc2_len = align32(maxend), content = align64(desc2_off + desc2_len).
        // The engine copies desc2 by these fields, so a rebuilt section must write them.
        const size_t records_end = buf.size();
        const size_t desc2_off = (records_end + 31) & ~(size_t)31;
        const uint32_t desc2_len = (maxend + 31) & ~31u;
        if ((desc2_off / 0x20) > 0xFFFFu || (desc2_len / 0x20) > 0xFFFFu) {
            if (err) *err = "section too large for the entry header descriptors";
            return false;
        }
        const size_t content = (desc2_off + desc2_len + 63) & ~(size_t)63;
        put32(buf, 4, (1u << 16) | (uint32_t)((desc2_off - 0x20) / 0x20));
        put32(buf, 8, ((uint32_t)(desc2_off / 0x20) << 16) | (uint32_t)(desc2_len / 0x20));
        buf.resize(desc2_off, 0);
        uint32_t cursor = 0;
        for (uint32_t j = 0; j < nrec; ++j) {
            const uint32_t k = base + j;
            if (blobs[j].empty()) continue;
            const Sample* sp = nullptr;
            for (const auto& x : sec.samples)
                if (x.index == (int)k) { sp = &x; break; }
            if (!sp) continue;
            size_t r = (hdr_end - sec.start) + 16ull * j;
            put32(buf, r + 0, cursor);
            {
        const auto ov = over_rate.find({sec.index, (int)k});
        put32(buf, r + 4, ov == over_rate.end() ? sp->rate : ov->second);
    }
            put32(buf, r + 8, (uint32_t)blobs[j].size());
            put32(buf, r + 12, 0xFFFFFFFFu);
            buf.insert(buf.end(), blobs[j].begin(), blobs[j].end());
            cursor += (uint32_t)blobs[j].size();
        }
        if (buf.size() != desc2_off + maxend || desc2_off + desc2_len > content) {
            if (err) *err = "internal: audio layout mismatch";
            return false;
        }
        buf.resize(content, 0);
        size_t padded = (content + 2047) & ~(size_t)2047;
        buf.resize(padded, 0);
        body.insert(body.end(), buf.begin(), buf.end());
        uint32_t lo = (uint32_t)(content / 64);
        if (lo > mask) lo = mask;
        table[i] = ((uint32_t)(start / chunk) << shift) | lo;
        start += padded;
    }
    table[n] = ((uint32_t)(start / chunk) << shift) | 1u;
    size_t total = start + chunk;
    out->assign(total, 0);
    std::memcpy(&(*out)[0], &data[0], 0x14);
    for (size_t i = 0; i <= n; ++i) put32(*out, 0x14 + 4 * i, table[i]);
    if (!body.empty()) std::memcpy(&(*out)[body_start], body.data(), body.size());
    return true;
}

std::string diag_report(const std::string& path) {
    Pspsnd ps;
    std::string err;
    logf("diag: start '%s'", path.c_str());
    bool ok = ps.load(path, &err);
    std::ostringstream o;
    o << "file      : " << path << "\n";
    o << "loaded    : " << (ok ? "yes" : "NO") << "\n";
    if (!ok) o << "error     : " << err << "\n";
    o << "sections  : " << ps.sections.size() << "\n";
    o << "raw       : " << (ps.raw ? "yes (single section by sniffing)" : "no") << "\n";
    size_t ns = 0;
    for (const Section& s : ps.sections) ns += s.samples.size();
    o << "samples   : " << ns << "\n";
    if (!ps.data.empty()) {
        o << "size      : " << ps.data.size() << "\n";
        o << "first64   : " << hex_dump(ps.data.data(), ps.data.size(), 64) << "\n";
    }
    o << "count     : " << ps.count << "\n";
    o << "chunk     : " << ps.chunk << "\n";
    o << "scale     : " << ps.scale << "\n";
    o << "shift     : " << ps.shift << "\n";
    o << "mask      : 0x" << std::hex << ps.mask << std::dec << "\n";
    for (size_t i = 0; i < ps.sections.size() && i < 8; ++i) {
        const Section& s = ps.sections[i];
        o << "sec " << s.index << "  start=" << s.start << " end=" << s.end
          << " pphd=" << s.pphd << " pptn=" << s.pptn << " ppva=" << s.ppva
          << " clen=" << s.content_len << " last=" << s.last
          << " abase=" << s.audio_base << " samples=" << s.samples.size() << "\n";
    }
    if (ps.sections.size() > 8) o << "... (" << (ps.sections.size() - 8) << " more sections)\n";
    o << "log       : " << log_path() << "\n";
    logf("diag: done ok=%d sections=%zu", (int)ok, ps.sections.size());
    return o.str();
}

}  // namespace ipsaudio
