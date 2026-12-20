// IndexPSPAudioEditor - PSPSND (PSP SOUND) container, pure C++17, no dependencies.
#pragma once
#include <cstdint>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "loudness.hpp"
#include <utility>

namespace ipsaudio {

// Progress reporting for long operations (WAV import, PS-ADPCM encoding, ATRAC3+
// encoding, container rebuilds).  `percent` runs 0..100 within one operation and
// `stage` is one of the ProgStage values below.
enum ProgStage {
    PROG_READ = 0,      // reading / decoding the source audio
    PROG_RESAMPLE = 1,  // sample-rate conversion
    PROG_ENCODE = 2,    // PS-ADPCM (or ATRAC3+) encoding
    PROG_WRITE = 3,     // rebuilding / writing the container
    PROG_OTHER = 4,
    PROG_DONE = 5,
};
typedef void (*ProgressFn)(int percent, int stage, void* ctx);

struct Sample {
    int seg = 0;
    int index = 0;
    uint32_t off = 0;    // relative to section audio base
    uint32_t rate = 0;
    uint32_t size = 0;   // bytes of PS-ADPCM data
    size_t abs_off = 0;  // absolute file offset

    // Loop points live in the PS-ADPCM frame flags, not in the PPVA record:
    //   frame with flag 0x06 = loop start, frame with flag 0x03 = loop end,
    //   0x02 on the frames in between, 0x00 padding after the end, and a
    //   one-shot sample instead ends with a single 0x07 frame.
    bool has_loop = false;
    uint32_t loop_start_frame = 0;  // index of the 0x06 frame
    uint32_t loop_end_frame = 0;    // index of the 0x03 frame

    uint32_t frames() const { return size / 16; }
    // Sample indices (not frames) for playback / display.
    uint32_t loop_start_sample() const { return loop_start_frame * 28; }
    uint32_t loop_end_sample() const { return loop_end_frame * 28 + 27; }  // inclusive
};

// One PPTN program entry (see Section::programs).
struct SndProgram {
    uint32_t record = 0;    // PPVA record number played by this program
    uint32_t volume = 0;
    uint32_t note_lo = 0;
    uint32_t note_hi = 0;
};

struct Section {
    int index = 0;
    size_t start = 0, end = 0;
    size_t pphd = 0, pptn = 0, ppva = 0;
    uint32_t va_size = 0, last = 0;
    // PPVA header: +0x10 is the *first* valid PPVA record number (the base), +0x14 the
    // last one.  Almost every section has base 0, but four (20, 24, 41, 42) start at
    // record 1: the engine indexes records as (index - base) * 16 and the PPTN tone
    // `record` field holds the absolute record number.  Sample.index is absolute too.
    uint32_t rec_base = 0;
    uint32_t content_len = 0;  // section payload length from the container table (*64 bytes)
    size_t audio_base = 0;
    // Entry-header descriptors (both in 0x20-byte units):
    //   +0x04: desc1_off (always 0x20) | desc1_len (desc2_off - 0x20)
    //   +0x08: desc2_off | desc2_len
    // The engine (Shade_SeRegist in EBOOT) copies [start+desc1_off, +desc1_len) and
    // [start+desc2_off, +desc2_len) into 64-byte-aligned heap pages and addresses a
    // sample as desc2_copy + PPVA.offset.  So the *real* audio base is start+desc2_off,
    // not (content_len - maxend) - those differ on 1534 of the 2124 original sections.
    // desc2_ok = the header fields are usable for that rule.
    uint32_t desc2_off = 0, desc2_len = 0;
    bool desc2_present = false;  // entry header looks like it carries a descriptor pair
    bool desc2_ok = false;
    // PPTN program table: {record, note_lo, note_hi} per program (0x60-byte
    // entries at PPTN+0x20).  DAT10 sound-effect cues select a program by note,
    // and the program's first field is the PPVA record to play.
    std::vector<SndProgram> programs;
    std::vector<Sample> samples;
};

// One PPTN program entry (see Section::programs).

struct Report {
    size_t sections = 0;
    size_t samples = 0;
    std::vector<std::string> problems;
    bool ok() const { return problems.empty(); }
    std::string to_json() const;
};

// What an imported WAV actually was, so the UI can report the conversion it made.
struct WavInfo {
    uint32_t rate = 0;
    uint32_t channels = 0;
    uint32_t bits = 0;     // 8 / 16 / 24 / 32 / 64
    uint32_t format = 0;   // 1 = integer PCM, 3 = IEEE float
    size_t frames = 0;     // per-channel frame count
};

// Result of staging one replacement (nothing is written to the container yet).
struct StageInfo {
    uint32_t src_rate = 0, dst_rate = 0;
    uint32_t src_channels = 0, src_bits = 0, src_format = 0;
    size_t src_frames = 0, dst_frames = 0;  // after resampling
    size_t raw_bytes = 0;                   // encoded PS-ADPCM bytes (incl. terminator)
    size_t old_bytes = 0;                   // bytes currently used by that sample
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

    // Total number of samples over all sections.
    std::size_t sample_count() const {
        std::size_t n = 0;
        for (const Section& s : sections) n += s.samples.size();
        return n;
    }
    std::vector<uint8_t> frames(const Sample& s) const;

    // PS-ADPCM
    static std::vector<int16_t> decode(const uint8_t* raw, size_t n);
    // v0.17.1: decodes every frame of a staged VAG buffer, loop markers (0x06/0x03) included
    // and stopping only at the 0x07 terminator.  Used to rebuild the re-gain source of audio
    // restored from a snapshot so its frame count (and loop points / length) stay intact.
    static std::vector<int16_t> decode_all(const uint8_t* raw, size_t n);
    static std::vector<uint8_t> encode(const std::vector<int16_t>& pcm, int filt = 4, int shiftv = 8);
    // Per-frame search over the 5 prediction filters and 13 shift values: picks the
    // combination with the lowest reconstruction error for that frame.  Same output
    // format as encode() (16-byte frames + the 00 07 terminator frame).
    static std::vector<uint8_t> encode_best(const std::vector<int16_t>& pcm,
                                            ProgressFn progress = nullptr, void* ctx = nullptr);

    // Frame-flag helpers: PS-ADPCM loop markers live in byte 1 of every 16-byte frame.
    static void scan_loop(const uint8_t* raw, size_t n, Sample* sample);
    // Rewrites the loop markers of one sample (staged, no container bytes are written yet).
    // startFrame < 0 disables the loop (single 0x07 terminator instead).
    bool set_sample_loop(int seg, int index, int64_t startFrame, int64_t endFrame,
                         std::string* err);

    // Appends a new sample at the end of one section (a new PPVA record is created and
    // the section is re-laid out).  `rate` 0 means "keep the WAV's own rate".  The loop
    // points are PS-ADPCM sample indices (not frames); pass end <= start for one-shot.
    // Everything is staged: call commit()/rebuild() to refresh the container index.
    bool append_sample(int seg, const std::string& wav, uint32_t rate, int64_t loop_start,
                       int64_t loop_end, std::string* err = nullptr,
                       ProgressFn progress = nullptr, void* ctx = nullptr,
                       const LoudnessCond* loudness = nullptr,
                       LoudnessResult* loudness_result = nullptr);

    // v0.16.7: re-renders a sample that append_sample() created from its source WAV
    // (used when the loudness condition changes after import).  The staged bytes of
    // `index` are replaced in place; the sample keeps its rate, size and loop markers
    // (loop_start / loop_end are PS-ADPCM sample indices, like append_sample()).
    bool restage_appended(int seg, int index, const std::string& wav, int64_t loop_start,
                          int64_t loop_end, std::string* err = nullptr,
                          ProgressFn progress = nullptr, void* ctx = nullptr,
                          const LoudnessCond* loudness = nullptr,
                          LoudnessResult* loudness_result = nullptr);

    // Restores the metadata of a sample created by append_sample() (used when a
    // snapshot is restored on top of a freshly loaded container: the audio bytes
    // themselves are restored through `over`, this recreates the PPVA record and
    // keeps the section's sample list sorted by index).
    bool restore_sample_meta(int seg, int index, uint32_t rate, uint32_t size, bool has_loop,
                             uint32_t loop_start_frame, uint32_t loop_end_frame,
                             std::string* err = nullptr);

    // WAV: accepts integer PCM 8/16/24/32 and IEEE float 32/64, any channel count.
    // Output is always mono 16-bit; extra channels are averaged (not dropped).
    static bool read_wav(const std::string& path, std::vector<int16_t>* pcm, uint32_t* rate,
                         std::string* err = nullptr, WavInfo* info = nullptr);
    static std::vector<uint8_t> wav_bytes(const std::vector<int16_t>& pcm, uint32_t rate);
    static std::vector<int16_t> resample(const std::vector<int16_t>& pcm, uint32_t src, uint32_t dst,
                                         ProgressFn progress = nullptr, void* ctx = nullptr);
    // Converts one sample of a WAV data chunk to 16-bit scale.  `format` is the real
    // format tag (1 = PCM, 3 = IEEE float) and `bits` its depth; used by the encoder
    // path to read stereo sources.
    static int16_t int16_of(const uint8_t* p, uint32_t format, uint32_t bits);

    bool extract_wav(int seg, int index, const std::string& out, size_t* nsamples, std::string* err);
    // Same as extract_wav(), but repeats the loop body `loops` times:
    //   [0, loop_start) + [loop_start, loop_end] * loops + (loop_end, end]
    // `loops` <= 0 (or a sample without loop points) behaves like extract_wav().
    bool extract_wav_looped(int seg, int index, const std::string& out, int loops,
                            size_t* nsamples, std::string* err);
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

    // --- deferred editing ------------------------------------------------
    // Replacements are staged (encoded, kept in memory) and only written when
    // commit() runs, so the container index is rebuilt once for the whole session
    // and no earlier edit can be invalidated by a later one.
    // keep_rate = encode the WAV at its own rate and record that rate, instead of
    // resampling it down to the sample's original rate (used to raise the stored
    // sampling rate of a sample).
    // custom_rate != 0 = resample the WAV to exactly that rate and store it there
    // (0 means "match the original sample" unless keep_rate is set).
    bool stage_wav(int seg, int index, const std::string& wav, StageInfo* info,
                   std::string* err, bool keep_rate = false, uint32_t custom_rate = 0,
                   ProgressFn progress = nullptr, void* ctx = nullptr,
                   const LoudnessCond* loudness = nullptr,
                   LoudnessResult* loudness_result = nullptr);
    bool stage_silence(int seg, int index, StageInfo* info, std::string* err);
    // Rate-only edit of one existing sample: decode its current audio (the staged audio
    // when one is pending, otherwise the original) and resample it to new_rate, keeping
    // the loop markers proportional to the new frame count, then stage the result.
    // A sample whose only pending edit is a rate change goes back to untouched when
    // new_rate equals its stored rate.  Returns false on a bad rate / missing sample.
    bool stage_rate(int seg, int index, uint32_t new_rate, StageInfo* info, std::string* err,
                    ProgressFn progress = nullptr, void* ctx = nullptr);
    void unstage(int seg, int index);
    bool staged(int seg, int index) const;
    size_t pending() const { return over.size(); }
    void clear_pending() { over.clear(); over_rate.clear(); rate_only.clear(); }
    // rebuild() + write to `out` + reload from it (so sizes/rates refresh in the UI).
    bool commit(const std::string& out, size_t* bytes, std::string* err,
                ProgressFn progress = nullptr, void* ctx = nullptr);

    // --- relayout support -------------------------------------------------
    // Audio starts at (section_len - max(off+size)); verified on 2124 sections
    // (always 16-byte aligned). Rebuild writes a canonical layout and refreshes
    // the container index so everything after a longer sample stays valid.
    std::map<std::pair<int, int>, std::vector<uint8_t>> over;
    // Sample rate override written into the PPVA entry on rebuild (imports made at a
    // rate different from the original sample: keep-rate / custom rate).
    std::map<std::pair<int, int>, uint32_t> over_rate;
    // Samples whose staged audio came from stage_rate() alone (rate change of the
    // original audio).  Used to undo the change cleanly when the rate goes back to the
    // original one, and to resample from the original instead of a previous result.
    std::set<std::pair<int, int>> rate_only;
    bool rebuild(std::vector<uint8_t>* out, std::string* err) const;
    bool replace_wav_relayout(int seg, int index, const std::string& wav,
                              size_t* written, std::string* err);
    Report check() const;
    std::vector<std::pair<uint32_t, size_t>> rate_stats() const;
};

// Human readable report for `diag`: what the loader saw and why it stopped.
// Also appended to the run log, so a user can send either one.
std::string diag_report(const std::string& path);

}  // namespace ipsaudio
