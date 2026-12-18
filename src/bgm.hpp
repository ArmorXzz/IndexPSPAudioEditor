// PSPBGM.BIN: a table of ATRAC3+ RIFF/WAVE tracks.
//
// Container layout (all fields little endian):
//
//   +0x00 u32 count      number of tracks
//   +0x04 u32 chunk      always 2048
//   +0x08 u32 scale      bytes per unit of the size field (16 here)
//   +0x0C u32 shift      right shift applied to the offset field (18 here)
//   +0x10 u32 mask       mask applied to the low half of a table entry
//   +0x14 u32 entries[count]
//
//   entry = ((offset / chunk) << shift) | (capacity / scale)
//
// Each track slot starts on a chunk boundary and holds one complete RIFF file
// (`RIFF <size> WAVE`, then `fmt `/`fact`/[`smpl`]/`data`).  The capacity of a
// slot may be slightly larger than the RIFF image; the next slot starts at
// align(chunk, offset + capacity).
//
// Loop points: `smpl` stores the loop start/end in the decoder's stream
// coordinate system, which is offset by `fact[1]` with respect to the source
// PCM.  This editor exposes and edits them in music coordinates:
//
//   smpl.start = music_start + fact[1]
//   smpl.end   = music_end   + fact[1]
//
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "pspsnd.hpp"

namespace ipsaudio {

struct BgmTrack {
    int index = -1;
    std::size_t off = 0;   // slot start in the container
    std::size_t cap = 0;   // slot capacity
    std::size_t size = 0;  // actual RIFF image size (riff_size + 8)

    bool riff_ok = false;
    std::uint32_t riff_size = 0;
    std::uint16_t format_tag = 0;
    std::uint16_t channels = 0;
    std::uint16_t bits = 0;
    std::uint16_t block_align = 0;
    std::uint32_t rate = 0;
    std::uint32_t avg_bytes = 0;
    bool extensible = false;
    bool atrac3plus = false;

    bool has_fact = false;
    std::uint32_t total_samples = 0;
    std::uint32_t bias = 0;

    bool has_smpl = false;
    std::uint32_t smpl_off = 0;  // offset of the smpl payload inside the RIFF image
    std::uint32_t loop_start = 0;  // raw, bias included
    std::uint32_t loop_end = 0;    // raw, bias included

    std::size_t data_off = 0;
    std::size_t data_size = 0;

    std::uint32_t blocks() const;
    double duration() const;       // total_samples / rate, seconds
    double blocks_duration() const;
    std::uint32_t music_loop_start() const;  // loop_start - bias (0 when absent)
    std::uint32_t music_loop_end() const;
    double intro_seconds() const;
    double loop_seconds() const;
};

class Psbgm {
public:
    static const std::uint32_t kChunk = 2048;
    static const std::uint32_t kScale = 16;
    static const std::uint32_t kShift = 18;
    static const std::uint32_t kMask = 0x3FFFF;

    bool load(const std::string& path, std::string* err = nullptr);
    bool load_memory(std::vector<std::uint8_t> data, std::string* err = nullptr);

    const std::string& path() const { return path_; }
    const std::vector<std::uint8_t>& bytes() const { return data_; }
    std::size_t count() const { return tracks_.size(); }
    const std::vector<BgmTrack>& tracks() const { return tracks_; }
    const BgmTrack* track(int index) const;

    // Raw RIFF image of one track, trimmed to riff_size + 8.
    std::vector<std::uint8_t> track_image(int index) const;
    bool extract(int index, const std::string& out_path, std::string* err = nullptr) const;

    // Loop points in music coordinates (the same units at3tool -loop takes).
    // A track without an smpl chunk gets one inserted (a single forward loop) so
    // loop points can be set on appended or originally one-shot tracks as well.
    bool set_loop(int index, std::uint32_t music_start, std::uint32_t music_end,
                  std::string* err = nullptr);

    // Replaces a track with a complete ATRAC3+ RIFF/WAVE file produced by
    // at3tool (it must carry fmt/fact; smpl is optional).
    bool replace(int index, const std::string& at3_path, std::string* err = nullptr);
    bool replace_bytes(int index, std::vector<std::uint8_t> image, std::string* err = nullptr);

    bool staged(int index) const;
    std::size_t pending() const { return over_.size(); }
    void clear_pending();
    // Drops the staged replacement of one track (no-op when there is none).
    void unstage(int index);
    // Snapshot support: every staged image with its track index, and putting a
    // previously captured image back into the staged map (no container write).
    std::vector<std::pair<int, std::vector<std::uint8_t>>> staged_images() const;
    bool restore_staged(int index, std::vector<std::uint8_t> image,
                        std::string* err = nullptr);

    // Writes the rebuilt container (all staged changes applied at once) and
    // reloads it.
    bool commit(const std::string& out_path, std::string* err = nullptr);
    std::vector<std::uint8_t> rebuild() const;

    // ATRAC3+ needs an external decoder; the tool ships none.  ffmpeg and
    // Sony's at3tool are both accepted (at3tool already produces exactly
    // fact[0] samples with "-repeat 1").
    enum class DecoderKind { None, Ffmpeg, At3Tool, Embedded };
    struct Decoder {
        std::string path;
        DecoderKind kind = DecoderKind::None;
        bool ok() const { return kind != DecoderKind::None && !path.empty(); }
    };
    // Guesses the backend from the file name ("at3tool" vs everything else).
    static DecoderKind kind_of(const std::string& path);
    // Search order: `preferred` (from the ini file), next to the executable,
    // PATH, then the usual AT9/AT3 converter install folders.
    static Decoder find_decoder(const std::string& exe_dir, const std::string& preferred);

    // Decodes one track to a 16-bit PCM WAV.  Returns false and sets err when
    // no decoder is available or the tool failed.
    // When keep_at3 is non-null the extracted ATRAC3+ RIFF is written to
    // *keep_at3 and kept; otherwise it goes to a temporary next to out_wav and
    // is removed after decoding.
    bool decode_wav(int index, const Decoder& dec, const std::string& out_wav,
                    std::string* err = nullptr, const std::string* keep_at3 = nullptr) const;
    // Same as decode_wav(), but the loop body is repeated `loops` times before
    // the tail: intro + body*loops + tail.  `loops` <= 0 or a track without a
    // `smpl` chunk behaves like decode_wav().
    bool decode_wav_looped(int index, const Decoder& dec, const std::string& out_wav, int loops,
                           std::string* err, const std::string* keep_at3 = nullptr) const;

    // Decode an arbitrary audio file (not necessarily a track of this container)
    // to 16-bit PCM WAV. Used by the "Other" tab, which scans folders of game
    // audio (VAW, WAV, Ogg, MP3, FLAC, ADX, VAG, HCA, ...).
    static bool decode_file(const std::string& src, const Decoder& dec,
                            const std::string& out_wav, std::string* err = nullptr);

    // --- ATRAC3+ encoding ---------------------------------------------------
    // Encoding must go through Sony's at3tool: it is the only tool that writes a
    // bit-exact `fact`/`smpl` pair the game accepts, and it is what produced the
    // retail files.  `find_encoder` only accepts at3tool/at9tool.
    static Decoder find_encoder(const std::string& exe_dir, const std::string& preferred);

    // Converts any supported WAV to `rate` Hz, stereo, 16-bit PCM - the only input
    // format at3tool accepts.  Returns the frame count of the result.
    static bool wav_to_at3_input(const std::string& in_wav, std::uint32_t rate,
                                 const std::string& out_wav, std::uint32_t* frames,
                                 std::string* err,
                                 ProgressFn progress = nullptr, void* ctx = nullptr,
                                 const LoudnessCond* loudness = nullptr,
                                 LoudnessResult* loudness_result = nullptr);

    // Runs `at3tool -e [-loop S E]`.  loop_start / loop_end are PCM sample indexes
    // in the *input* WAV (inclusive on both ends), or negative for no loop.
    static bool encode_at3(const std::string& at3tool, const std::string& wav,
                           const std::string& out_at3, std::int64_t loop_start,
                           std::int64_t loop_end, std::uint32_t* total_samples,
                           std::string* err,
                           ProgressFn progress = nullptr, void* ctx = nullptr);

    // Replaces a track from an arbitrary WAV: converts to the track's own sample
    // rate as 16-bit stereo, encodes with at3tool (writing the loop markers when
    // start/end are valid) and stages the resulting AT3 image.
    bool replace_from_wav(int index, const std::string& wav, const std::string& at3tool,
                          std::int64_t loop_start, std::int64_t loop_end,
                          std::string* err = nullptr,
                          std::uint32_t scale_from_total = 0,
                          ProgressFn progress = nullptr, void* ctx = nullptr,
                          const LoudnessCond* loudness = nullptr,
                          LoudnessResult* loudness_result = nullptr);

    // Appends a brand-new track: the WAV is resampled to `rate`, encoded with at3tool and
    // put at the end of the container.  The table and the container are rebuilt on commit().
    bool append_track(const std::string& wav, std::uint32_t rate, std::int64_t loop_start,
                      std::int64_t loop_end, const std::string& at3tool,
                      std::string* err = nullptr,
                      ProgressFn progress = nullptr, void* ctx = nullptr,
                      const LoudnessCond* loudness = nullptr,
                      LoudnessResult* loudness_result = nullptr);

    // Empty string when the container is consistent, otherwise one line per
    // problem.
    std::string check() const;
    // Quick content sniff: is this buffer a PSPBGM container?
    static bool looks_like(const std::uint8_t* data, std::size_t n);
    // Reads the first bytes of a file and applies looks_like().
    static bool looks_like_file(const std::string& path);

private:
    bool parse(std::string* err);
    void parse_track(BgmTrack* t) const;
    // Parses a standalone RIFF image (used for staged images and appended tracks).
    void parse_image(const std::uint8_t* base, std::size_t avail, BgmTrack* t) const;
    // Re-derives a track's metadata from its current image (staged or stored).
    void refresh_track(int index);

    std::string path_;
    std::vector<std::uint8_t> data_;
    std::vector<BgmTrack> tracks_;
    std::size_t base_count_ = 0;  // tracks present in data_ (before any appended ones)
    std::map<int, std::vector<std::uint8_t>> over_;
    bool raw_ = false;
};

}  // namespace ipsaudio
