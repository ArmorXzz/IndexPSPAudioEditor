// IndexPSPSNDEditor - core implementation (pure C++17).
#include "pspsnd.hpp"

#include "log.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace ipsnd {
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
        sec.last = rd32(&data[sec.ppva + 0x14]);
        // Content length comes from the table entry; audio occupies the tail of the section:
        //   audio_base = section_start + (content_len - max(off+size))
        // Verified on all 2124 sections (base is always 16-byte aligned).
        uint32_t clen = (rd32(&data[0x14 + 4 * i]) & mask) * 64u;
        if (clen == 0 || s + clen > data.size()) clen = (uint32_t)(e - s);
        sec.content_len = clen;
        uint32_t last = sec.last;
        if (last > 64) last = 64;
        uint32_t maxend = 0;
        for (uint32_t k = 0; k <= last; ++k) {
            size_t rec = sec.ppva + 0x20 + 16ull * k;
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
        sec.audio_base = s + (size_t)(clen - maxend);
        uint32_t n = last + 1;
        for (uint32_t k = 0; k < n; ++k) {
            size_t rec = sec.ppva + 0x20 + 16ull * k;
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
            sec.samples.push_back(sp);
        }
        sections.push_back(std::move(sec));
        if (sections.size() <= 5 || (i % 500) == 0) {
            const Section& z = sections.back();
            logf("sec %u: start=%zu end=%zu pphd=%zu pptn=%zu ppva=%zu clen=%u last=%u "
                 "maxend=%u audio_base=%zu samples=%zu",
                 i, z.start, z.end, z.pphd, z.pptn, z.ppva, z.content_len, z.last, maxend,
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
    sec.last = rd32(&data[v + 0x14]);
    uint32_t clen = (uint32_t)(sec.end - sec.start);
    sec.content_len = clen;
    uint32_t last = sec.last;
    if (last > 64) last = 64;
    uint32_t maxend = 0;
    for (uint32_t k = 0; k <= last; ++k) {
        size_t rec = sec.ppva + 0x20 + 16ull * k;
        if (rec + 16 > data.size()) break;
        uint32_t o = rd32(&data[rec]), sz = rd32(&data[rec + 8]);
        if (o == 0xFFFFFFFFu || sz == 0 || sz == 0xFFFFFFFFu) continue;
        if ((uint64_t)o + sz > clen) continue;
        if (o + sz > maxend) maxend = o + sz;
    }
    if (maxend == 0) return false;
    sec.audio_base = sec.start + (size_t)(clen - maxend);
    for (uint32_t k = 0; k <= last; ++k) {
        size_t rec = sec.ppva + 0x20 + 16ull * k;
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
            int x = diff << shiftv;
            if (x > 32767) x = 32767;
            if (x < -32768) x = -32768;
            int n0 = (x >> 12) & 0x0F;
            int sv = n0 << 12;
            if (sv & 0x8000) sv -= 0x10000;
            sv >>= shiftv;
            sv += pred;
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

bool Pspsnd::read_wav(const std::string& p, std::vector<int16_t>* pcm, uint32_t* rate, std::string* err) {
    std::vector<uint8_t> b;
    if (!slurp(p, &b, err)) return false;
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4)) {
        if (err) *err = "not a WAV file";
        return false;
    }
    size_t pos = 12;
    uint32_t r = 44100;
    int ch = 1, bits = 16;
    bool have = false;
    std::vector<int16_t> raw;
    while (pos + 8 <= b.size()) {
        uint32_t sz = rd32(&b[pos + 4]);
        size_t body = pos + 8;
        if (body + sz > b.size()) sz = (uint32_t)(b.size() - body);
        if (!std::memcmp(&b[pos], "fmt ", 4) && sz >= 16) {
            ch = rd16(&b[body + 2]);
            r = rd32(&b[body + 4]);
            bits = rd16(&b[body + 14]);
        } else if (!std::memcmp(&b[pos], "data", 4)) {
            size_t n = sz / 2;
            raw.resize(n);
            for (size_t i = 0; i < n; ++i) raw[i] = (int16_t)rd16(&b[body + 2 * i]);
            have = true;
        }
        pos = body + sz + (sz & 1);
    }
    if (!have) {
        if (err) *err = "no data chunk";
        return false;
    }
    if (bits != 16) {
        if (err) *err = "only 16-bit PCM supported";
        return false;
    }
    if (ch >= 2) {
        std::vector<int16_t> mono;
        mono.reserve(raw.size() / (size_t)ch);
        for (size_t i = 0; i < raw.size(); i += (size_t)ch) mono.push_back(raw[i]);
        raw.swap(mono);
    }
    *pcm = std::move(raw);
    *rate = r;
    return true;
}

std::vector<int16_t> Pspsnd::resample(const std::vector<int16_t>& pcm, uint32_t src, uint32_t dst) {
    if (src == dst || pcm.empty() || src == 0 || dst == 0) return pcm;
    size_t n = (size_t)((double)pcm.size() * dst / src);
    std::vector<int16_t> out;
    out.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        double x = (double)i * src / dst;
        size_t i0 = (size_t)x;
        double f = x - (double)i0;
        int16_t a = pcm[std::min(i0, pcm.size() - 1)];
        int16_t b2 = pcm[std::min(i0 + 1, pcm.size() - 1)];
        out.push_back((int16_t)((double)a + ((double)b2 - a) * f));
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
            if (maxend && ((sec.content_len - maxend) % 16) != 0) {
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

}  // namespace ipsnd

// ---------------------------------------------------------------------------
static inline void put32(std::vector<uint8_t>& v, size_t off, uint32_t x) {
    if (v.size() < off + 4) v.resize(off + 4, 0);
    v[off] = (uint8_t)(x & 0xFF);
    v[off + 1] = (uint8_t)((x >> 8) & 0xFF);
    v[off + 2] = (uint8_t)((x >> 16) & 0xFF);
    v[off + 3] = (uint8_t)((x >> 24) & 0xFF);
}

namespace ipsnd {
static inline void put32(std::vector<uint8_t>& v, size_t off, uint32_t x) {
    if (v.size() < off + 4) v.resize(off + 4, 0);
    v[off] = (uint8_t)(x & 0xFF);
    v[off + 1] = (uint8_t)((x >> 8) & 0xFF);
    v[off + 2] = (uint8_t)((x >> 16) & 0xFF);
    v[off + 3] = (uint8_t)((x >> 24) & 0xFF);
}

// Relayout: rebuild the whole file with a canonical section layout and a refreshed
// container index, so a longer sample never shifts the following audio.
//
// The audio base is derived on load as (content_len - max(off+size)), so a rebuild
// must satisfy that equation *exactly*: no tail padding after the audio, otherwise
// a re-parse would shift every sample by the pad amount.  Every off/size is a
// multiple of 16, hence maxend is too; padding the gap between the record table and
// the audio (0..63 bytes) lets us make content_len a multiple of 64 while keeping
// content_len - maxend == audio_off and audio_off % 16 == 0.
static inline size_t pick_audio_off(size_t records_end, uint32_t maxend) {
    size_t r = (size_t)((64u - (maxend % 64u)) % 64u);
    size_t off = records_end;
    while ((off % 64) != r) ++off;
    return off;
}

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
        return replace_wav(seg, index, wav, written, err);
    }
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
    over[{seg, index}] = fr;
    if (written) *written = fr.size();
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
        const uint32_t last = sec.last;
        const size_t recs = (size_t)(last + 1) * 16;
        buf.resize((hdr_end - sec.start) + recs, 0);
        for (uint32_t k = 0; k <= last; ++k) {
            size_t r = (hdr_end - sec.start) + 16ull * k;
            put32(buf, r + 0, 0xFFFFFFFFu);
            put32(buf, r + 4, 0xFFFFFFFFu);
            put32(buf, r + 8, 0xFFFFFFFFu);
            put32(buf, r + 12, 0xFFFFFFFFu);
        }
        std::vector<std::vector<uint8_t>> blobs((size_t)last + 1);
        uint32_t maxend = 0;
        for (uint32_t k = 0; k <= last; ++k) {
            const Sample* sp = nullptr;
            for (const auto& x : sec.samples)
                if (x.index == (int)k) { sp = &x; break; }
            if (!sp) continue;
            auto it = over.find({sec.index, (int)k});
            if (it != over.end()) {
                blobs[k] = it->second;
            } else {
                if (sp->abs_off + sp->size > data.size()) continue;
                blobs[k].assign(data.begin() + (ptrdiff_t)sp->abs_off,
                                data.begin() + (ptrdiff_t)(sp->abs_off + sp->size));
            }
            maxend += (uint32_t)blobs[k].size();
        }
        // Pad the gap (not the tail) so that content == audio_off + maxend is 64-aligned.
        size_t audio_off = pick_audio_off(buf.size(), maxend);
        buf.resize(audio_off, 0);
        uint32_t cursor = 0;
        for (uint32_t k = 0; k <= last; ++k) {
            if (blobs[k].empty()) continue;
            const Sample* sp = nullptr;
            for (const auto& x : sec.samples)
                if (x.index == (int)k) { sp = &x; break; }
            if (!sp) continue;
            size_t r = (hdr_end - sec.start) + 16ull * k;
            put32(buf, r + 0, cursor);
            put32(buf, r + 4, sp->rate);
            put32(buf, r + 8, (uint32_t)blobs[k].size());
            put32(buf, r + 12, 0xFFFFFFFFu);
            buf.insert(buf.end(), blobs[k].begin(), blobs[k].end());
            cursor += (uint32_t)blobs[k].size();
        }
        size_t content = buf.size();  // must equal audio_off + maxend
        if ((content - audio_off) != (size_t)maxend || (content % 64) != 0) {
            if (err) *err = "internal: audio layout mismatch";
            return false;
        }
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

}  // namespace ipsnd
