// IndexPSPSNDEditor - PSPSND (PSP SOUND) container, pure C++17, no dependencies.
#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include <map>
#include <utility>

namespace ipsnd {

struct Sample {
    int seg = 0;
    int index = 0;
    uint32_t off = 0;    // relative to section audio base
    uint32_t rate = 0;
    uint32_t size = 0;   // bytes of PS-ADPCM data
    size_t abs_off = 0;  // absolute file offset
};

struct Section {
    int index = 0;
    size_t start = 0, end = 0;
    size_t pphd = 0, pptn = 0, ppva = 0;
    uint32_t va_size = 0, last = 0;
    uint32_t content_len = 0;  // section payload length from the container table (*64 bytes)
    size_t audio_base = 0;
    std::vector<Sample> samples;
};

struct Report {
    size_t sections = 0;
    size_t samples = 0;
    std::vector<std::string> problems;
    bool ok() const { return problems.empty(); }
    std::string to_json() const;
};

class Pspsnd {
public:
    bool load(const std::string& path, std::string* err = nullptr);
    bool save(const std::string& path, std::string* err = nullptr) const;
    // Content sniffing fallback: locate PPHD/PPVA anywhere in the file (no name/extension check).
    bool load_raw_section();
    std::string sniff_message() const;
    uint32_t count = 0, chunk = 0, scale = 0, shift = 0, mask = 0;
    std::vector<uint8_t> data;
    std::vector<Section> sections;
    std::string path;
    bool raw = false;  // loaded by content sniffing (single raw section, no container table)

    const Section& section(int seg) const { return sections.at((size_t)seg); }
    const Sample* find(int seg, int index) const;
    std::vector<uint8_t> frames(const Sample& s) const;

    // PS-ADPCM
    static std::vector<int16_t> decode(const uint8_t* raw, size_t n);
    static std::vector<uint8_t> encode(const std::vector<int16_t>& pcm, int filt = 4, int shiftv = 8);

    // WAV
    static std::vector<uint8_t> wav_bytes(const std::vector<int16_t>& pcm, uint32_t rate);
    static bool read_wav(const std::string& path, std::vector<int16_t>* pcm, uint32_t* rate,
                         std::string* err = nullptr);
    static std::vector<int16_t> resample(const std::vector<int16_t>& pcm, uint32_t src, uint32_t dst);

    bool extract_wav(int seg, int index, const std::string& out, size_t* nsamples, std::string* err);
    bool replace_wav(int seg, int index, const std::string& wav, size_t* written, std::string* err);
    bool replace_silence(int seg, int index, size_t* written, std::string* err);
    // Same length -> in-place (replace_wav); different length -> full rebuild + index refresh.
    bool replace_wav_auto(int seg, int index, const std::string& wav, size_t* written,
                          bool* rebuilt, std::string* err);

    // VAGp wrapper (0x30-byte header) for cross-checking with MFAudio / PSound
    static std::vector<uint8_t> wrap_vagp(const uint8_t* frames, size_t n, uint32_t rate,
                                          const std::string& name = "sample",
                                          bool normalize_flags = false);
    static bool unwrap_vag(const std::vector<uint8_t>& blob, std::vector<uint8_t>* frames,
                           uint32_t* rate);

    // --- relayout support -------------------------------------------------
    // Audio starts at (section_len - max(off+size)); verified on 2124 sections
    // (always 16-byte aligned). Rebuild writes a canonical layout and refreshes
    // the container index so everything after a longer sample stays valid.
    std::map<std::pair<int, int>, std::vector<uint8_t>> over;
    bool rebuild(std::vector<uint8_t>* out, std::string* err) const;
    bool replace_wav_relayout(int seg, int index, const std::string& wav,
                              size_t* written, std::string* err);
    Report check() const;
    std::vector<std::pair<uint32_t, size_t>> rate_stats() const;
};

// Human readable report for `diag`: what the loader saw and why it stopped.
// Also appended to the run log, so a user can send either one.
std::string diag_report(const std::string& path);

}  // namespace ipsnd
