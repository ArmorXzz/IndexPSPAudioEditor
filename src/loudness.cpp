#include "loudness.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ipsaudio {
namespace {

constexpr double kFloorDb = -120.0;

double db_of(double linear) {
    if (!(linear > 1e-6)) return kFloorDb;
    return 20.0 * std::log10(linear);
}

}  // namespace

double loudness_to_db(double linear) { return db_of(linear); }

LoudnessResult loudness_measure(const int16_t* pcm, size_t samples, size_t channels,
                                uint32_t rate) {
    LoudnessResult r;
    (void)channels;
    (void)rate;
    if (!pcm || samples == 0) return r;
    double peak = 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < samples; ++i) {
        const double x = (double)pcm[i] / 32768.0;
        const double a = std::fabs(x);
        if (a > peak) peak = a;
        sum += x * x;
    }
    r.valid = true;
    r.peak_before_db = db_of(peak);
    r.rms_before_db = db_of(std::sqrt(sum / (double)samples));
    r.peak_after_db = r.peak_before_db;
    r.rms_after_db = r.rms_before_db;
    return r;
}

LoudnessResult loudness_apply(std::vector<int16_t>& pcm, size_t channels, uint32_t rate,
                              const LoudnessCond& cond) {
    LoudnessResult r = loudness_measure(pcm.empty() ? nullptr : pcm.data(), pcm.size(), channels,
                                        rate);
    if (!r.valid || !cond.enabled) {
        r.in_range = r.valid;
        return r;
    }
    const double measured = cond.use_peak ? r.peak_before_db : r.rms_before_db;
    double gain = cond.manual ? cond.manual_db : (cond.target_db - measured);
    if (cond.manual) {
        // An explicit gain does not care about the tolerance; the user typed it.
        gain = std::max(-60.0, std::min(36.0, gain));
    } else if (std::fabs(gain) <= cond.tolerance_db + 1e-9) {
        r.in_range = true;
        r.adjusted = false;
        return r;
    } else {
        gain = std::max(cond.max_cut_db, std::min(cond.max_boost_db, gain));
    }
    if (cond.ceiling) {
        const double room = cond.ceiling_db - r.peak_before_db;
        if (gain > room) {
            gain = room;
            r.ceiling_hit = true;
        }
        if (!cond.manual && gain < cond.max_cut_db) gain = cond.max_cut_db;
    }
    if (std::fabs(gain) < 0.05) {
        // The ceiling (or the tolerance) leaves nothing to do.
        r.in_range = true;
        r.adjusted = false;
        return r;
    }
    const double g = std::pow(10.0, gain / 20.0);
    const double lim = cond.ceiling ? std::pow(10.0, cond.ceiling_db / 20.0) * 32768.0 : 32767.0;
    double peak = 0.0;
    double sum = 0.0;
    for (int16_t& v : pcm) {
        double x = (double)v * g;
        if (x > lim) {
            x = lim;
            r.ceiling_hit = true;
        }
        if (x < -lim) {
            x = -lim;
            r.ceiling_hit = true;
        }
        double y = std::round(x);
        if (y > 32767.0) y = 32767.0;
        if (y < -32768.0) y = -32768.0;
        v = (int16_t)y;
        const double a = std::fabs(y / 32768.0);
        if (a > peak) peak = a;
        sum += (y / 32768.0) * (y / 32768.0);
    }
    r.gain_db = gain;
    r.adjusted = true;
    r.peak_after_db = db_of(peak);
    r.rms_after_db = db_of(std::sqrt(sum / (double)pcm.size()));
    return r;
}

std::string loudness_describe(const LoudnessResult& r) {
    if (!r.valid) return "no audio";
    char buf[192];
    const char* metric = "RMS";
    const double before = r.rms_before_db;
    const double after = r.rms_after_db;
    (void)metric;
    if (!r.adjusted && r.in_range) {
        std::snprintf(buf, sizeof(buf), "in range (RMS %.1f dBFS, peak %.1f dBFS)",
                      r.rms_before_db, r.peak_before_db);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%+.2f dB (%s %.2f -> %.2f dBFS, peak %.2f -> %.2f dBFS%s)",
                  r.gain_db, "RMS", before, after, r.peak_before_db, r.peak_after_db,
                  r.ceiling_hit ? ", ceiling hit" : "");
    return buf;
}

}  // namespace ipsaudio
