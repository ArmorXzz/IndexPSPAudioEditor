// IndexPSPAudioEditor - automatic loudness matching for imported audio.
// The condition is measured on the 16-bit PCM of the imported file (PSPSND: the
// mono source before resampling; PSPBGM: the stereo source before at3tool) and
// the gain is applied in place, so the encoded result is already within range.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ipsaudio {

// What "automatic loudness" means.  All levels are in dBFS (20*log10 of the
// linear amplitude); the metrics are the RMS (effective) value and the sample
// peak of the imported audio.
struct LoudnessCond {
    bool enabled = true;         // master switch
    bool use_peak = false;       // false = RMS (effective, default), true = peak
    double target_db = -18.0;    // target level in dBFS
    double tolerance_db = 1.0;   // |measured - target| <= tolerance -> no change
    double max_boost_db = 12.0;  // upper clamp of the applied gain (dB)
    double max_cut_db = -24.0;   // lower clamp of the applied gain (dB)
    bool manual = false;         // apply `manual_db` instead of matching the target
    double manual_db = 0.0;      // explicit gain in dB (clamped to [-36, 36])
    bool ceiling = true;         // keep the output peak under `ceiling_db`
    double ceiling_db = -1.0;    // peak ceiling in dBFS
    bool snd_replace = true;     // apply on PSPSND replace
    bool snd_append = true;      // apply on PSPSND append
    bool bgm_replace = true;     // apply on PSPBGM replace
    bool bgm_append = true;      // apply on PSPBGM append
};

struct LoudnessResult {
    bool valid = false;        // false when there was nothing to measure
    bool adjusted = false;     // true when a non-zero gain was applied
    bool in_range = false;     // already within tolerance (nothing to do)
    bool ceiling_hit = false;  // the peak ceiling limited the gain / the output
    double gain_db = 0.0;      // applied gain in dB
    double peak_before_db = -120.0;
    double rms_before_db = -120.0;
    double peak_after_db = -120.0;
    double rms_after_db = -120.0;
};

// 20*log10(linear), floored at -120 dB.
double loudness_to_db(double linear);

// Peak and RMS of interleaved 16-bit PCM.  `samples` counts int16 values
// (frames * channels); `rate` is informational.
LoudnessResult loudness_measure(const int16_t* pcm, size_t samples, size_t channels,
                                uint32_t rate);

// Measures `pcm`, computes the gain required by `cond`, applies it in place and
// returns the result (valid=false for empty input; a disabled condition measures
// but leaves the samples untouched and reports `in_range`).
LoudnessResult loudness_apply(std::vector<int16_t>& pcm, size_t channels, uint32_t rate,
                              const LoudnessCond& cond);

// One-line ASCII description for the log: "+3.2 dB (RMS -21.4 -> -18.2 dBFS)".
std::string loudness_describe(const LoudnessResult& r);

}  // namespace ipsaudio
