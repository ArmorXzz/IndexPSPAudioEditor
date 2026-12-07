// audio_other.hpp - "Other" tab backend: scan arbitrary audio files/folders and
// decode anything the bundled FFmpeg build understands.
//
// Two classes of input are handled differently:
//   * formats whose payload is already PCM in a WAV container (plain .wav, and
//     the YuzuSoft .vaw files that carry a 64 byte "cut this" letterhead in
//     front of a real RIFF/WAVE) are exported by copying, byte for byte;
//   * everything else (Ogg, MP3, FLAC, AAC/M4A, WMA, AIFF, CAF, ADX, VAG, HCA,
//     TTA, APE, WV, DSF, ...) is handed to the embedded decoder.
//
// A folder scan is non-recursive per directory entry but walks subdirectories,
// because game audio banks are usually one folder per category (se/, sys/, ...).
#ifndef IPSAUDIO_AUDIO_OTHER_HPP
#define IPSAUDIO_AUDIO_OTHER_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "bgm.hpp"  // Psbgm::Decoder

namespace ipsaudio {

enum class OtherKind {
    Unknown = 0,
    Wav,
    Vaw,
    Ogg,
    Mp3,
    Flac,
    Mp4,
    Wma,
    Aiff,
    Au,
    Caf,
    Adx,
    Vag,
    Hca,
    Tta,
    Ape,
    Wv,
    Dsf,
    Raw,
};

// Human readable label for a kind ("WAV", "VAW", "OGG", ...).
const char* other_kind_name(OtherKind kind);

// Best-effort sniff of a kind from a file header. Never reads more than 64 KiB.
OtherKind other_kind_of(const std::uint8_t* head, std::size_t n);

struct OtherEntry {
    std::string path;       // full path as scanned
    std::string name;       // file name only
    OtherKind kind = OtherKind::Unknown;
    std::string kind_name;  // "WAV" / "VAW" / ...
    std::uint64_t size = 0;
    std::uint32_t payload_off = 0;  // offset of the audio payload inside the file
    std::uint32_t rate = 0;
    std::uint16_t channels = 0;
    std::uint16_t bits = 0;
    std::uint64_t frames = 0;
    double duration = 0.0;  // seconds when known
    bool direct_wav = false;  // payload can be exported by copying
    bool decodable = true;    // false when sniffing found nothing useful
};

struct OtherScan {
    std::string root;
    bool is_dir = false;
    std::vector<OtherEntry> entries;
    std::vector<std::string> skipped;  // files that could not be read
    bool ok() const { return !entries.empty(); }
    std::string to_json() const;
};

// Scan a single file or a directory (recursively). Files that are not audio are
// collected into `skipped` instead of failing the whole scan.
bool other_scan(const std::string& path, OtherScan* out, std::string* err);

// Copy the PCM payload of a direct_wav entry into memory (WAV header included).
bool other_payload(const OtherEntry& entry, std::vector<std::uint8_t>* out, std::string* err);

// Decode an entry to a 16-bit PCM WAV file using the bundled decoder.
bool other_decode(const OtherEntry& entry, const Psbgm::Decoder& decoder,
                  const std::string& out_wav, std::string* err);

// Extract the PCM payload of a direct_wav entry to a .wav file on disk.
bool other_export(const OtherEntry& entry, const std::string& out_wav, std::string* err);

}  // namespace ipsaudio

#endif  // IPSAUDIO_AUDIO_OTHER_HPP