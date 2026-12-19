// IndexPSPAudioEditor - C++ self tests (no framework).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "json.hpp"
#include "loudness.hpp"
#include "pspsnd.hpp"
#include "snd_names.hpp"

namespace {

int g_fail = 0;

void check(bool cond, const char* what) {
    if (!cond) {
        std::printf("  FAIL %s\n", what);
        ++g_fail;
    }
}

bool write_file(const char* path, const std::vector<uint8_t>& v) {
    std::FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    std::fwrite(v.data(), 1, v.size(), f);
    std::fclose(f);
    return true;
}

// Build a minimal but valid PSPSND image in memory: 2 sections, 1 sample each.
std::vector<uint8_t> make_fixture() {
    const size_t kSecBytes = 0x2000;
    std::vector<uint8_t> d(kSecBytes * 2 + 0x800, 0);
    auto put32 = [&](size_t off, uint32_t v) {
        d[off] = (uint8_t)(v & 0xFF);
        d[off + 1] = (uint8_t)((v >> 8) & 0xFF);
        d[off + 2] = (uint8_t)((v >> 16) & 0xFF);
        d[off + 3] = (uint8_t)((v >> 24) & 0xFF);
    };
    put32(0, 3);         // count (2 sections + sentinel)
    put32(4, 2048);      // chunk
    put32(8, 64);        // scale
    put32(12, 15);       // shift
    put32(16, 0x7FFF);   // mask
    // table entry e -> byte offset (e >> 15) * 2048
    put32(0x14, (uint32_t)(0u << 15));
    put32(0x18, (uint32_t)((kSecBytes / 2048) << 15));
    put32(0x1C, (uint32_t)(((kSecBytes * 2) / 2048) << 15));

    for (int s = 0; s < 2; ++s) {
        size_t seg = (size_t)s * kSecBytes;
        std::memcpy(&d[seg + 0x20], "PPHD", 4);
        put32(seg + 0x24, 0x38);
        put32(seg + 0x20 + 0x14, 0x100);  // PPTN
        put32(seg + 0x20 + 0x18, 0x180);  // PPVA dir header
        size_t ppva = seg + 0x20 + 0x180;
        std::memcpy(&d[ppva], "PPVA", 4);
        put32(ppva + 4, 40);
        put32(ppva + 8, 16);
        put32(ppva + 0x0C, 0xFFFFFFFF);
        put32(ppva + 0x10, 0);
        put32(ppva + 0x14, 0);         // last index
        put32(ppva + 0x20, 0);         // off
        put32(ppva + 0x24, 22050);     // rate
        put32(ppva + 0x28, 64);        // size (4 frames)
        put32(ppva + 0x2C, 0);
        // audio at seg + 0x800, 4 silent frames
        for (int f = 0; f < 4; ++f) d[seg + 0x800 + (size_t)f * 16] = 0x00;
    }
    return d;
}

}  // namespace

int main(int argc, char** argv) {
    std::printf("IndexPSPAudioEditor C++ tests\n");

    // --- ADPCM -----------------------------------------------------
    {
        uint8_t frame[16] = {0x40, 0x00};  // shift 0, filter 4
        for (int i = 2; i < 16; ++i) frame[i] = (uint8_t)(i * 17);
        auto pcm = ipsaudio::Pspsnd::decode(frame, sizeof frame);
        check(pcm.size() == 28, "decode 28 samples per frame");
        check(pcm.size() == 28 && pcm[0] == (int16_t)((frame[2] & 0x0F) << 12), "first nibble low first");
    }
    {
        std::vector<int16_t> pcm(28 * 40);
        for (size_t i = 0; i < pcm.size(); ++i)
            pcm[i] = (int16_t)(8000.0 * std::sin(2.0 * 3.14159265358979 * 440.0 * (double)i / 22050.0));
        auto enc = ipsaudio::Pspsnd::encode(pcm);
        check(enc.size() == pcm.size() / 28 * 16 + 16, "encode size (audio frames + terminator)");
        auto dec = ipsaudio::Pspsnd::decode(enc.data(), enc.size());
        check(dec.size() == pcm.size(), "roundtrip length");
        long long sig = 0, err = 0;
        for (size_t i = 0; i < pcm.size(); ++i) {
            long long a = pcm[i], b = dec[i];
            sig += a * a;
            err += (a - b) * (a - b);
        }
        double snr = err ? 10.0 * std::log10((double)sig / (double)err) : 99.0;
        std::printf("  encode/decode SNR %.1f dB\n", snr);
        check(snr > 8.0, "roundtrip SNR > 8 dB");
    }

    // --- WAV -------------------------------------------------------
    {
        std::vector<int16_t> pcm = {0, 100, -100, 32767, -32768};
        auto w = ipsaudio::Pspsnd::wav_bytes(pcm, 22050);
        check(w.size() == 44 + pcm.size() * 2, "wav size");
        FILE* f = std::fopen("t_pcm.wav", "wb");
        std::fwrite(w.data(), 1, w.size(), f);
        std::fclose(f);
        std::vector<int16_t> back;
        uint32_t rate = 0;
        std::string err;
        check(ipsaudio::Pspsnd::read_wav("t_pcm.wav", &back, &rate, &err), "read_wav");
        check(rate == 22050, "wav rate");
        check(back == pcm, "wav roundtrip");
        std::remove("t_pcm.wav");
    }

    // --- container -------------------------------------------------
    {
        auto img = make_fixture();
        FILE* f = std::fopen("t_pspsnd.bin", "wb");
        std::fwrite(img.data(), 1, img.size(), f);
        std::fclose(f);
        ipsaudio::Pspsnd ps;
        std::string err;
        check(ps.load("t_pspsnd.bin", &err), "fixture load");
        check(ps.sections.size() == 2, "fixture sections");
        auto r = ps.check();
        check(r.ok(), "fixture check clean");
        check(r.samples == 2, "fixture sample count");
        const ipsaudio::Sample* s = ps.find(0, 0);
        check(s && s->rate == 22050, "fixture sample rate");
        size_t n = 0;
        check(ps.extract_wav(0, 0, "t_out.wav", &n, &err), "fixture extract");
        check(n == 4 * 28, "fixture wav samples");
        check(ps.replace_silence(0, 0, &n, &err), "fixture replace silence");
        check(ps.save("t_mod.bin", &err), "fixture save");
        ipsaudio::Pspsnd back;
        check(back.load("t_mod.bin", &err) && back.check().ok(), "fixture re-read");
        std::remove("t_pspsnd.bin");
        std::remove("t_mod.bin");
        std::remove("t_out.wav");
    }

    // --- keep-rate replacement -------------------------------------
    {
        auto img = make_fixture();
        write_file("t_kr.bin", img);
        std::vector<int16_t> pcm(4410, 0);  // 0.1 s of silence
        auto w = ipsaudio::Pspsnd::wav_bytes(pcm, 44100);
        FILE* f = std::fopen("t_kr.wav", "wb");
        std::fwrite(w.data(), 1, w.size(), f);
        std::fclose(f);

        // Default import: the WAV is resampled to the sample's own rate.
        {
            ipsaudio::Pspsnd ps;
            std::string err;
            check(ps.load("t_kr.bin", &err), "keeprate: load");
            ipsaudio::StageInfo si;
            check(ps.stage_wav(0, 0, "t_kr.wav", &si, &err, false), "keeprate: stage default");
            std::vector<uint8_t> nb;
            check(ps.rebuild(&nb, &err), "keeprate: rebuild default");
            write_file("t_kr_d.bin", nb);
            ipsaudio::Pspsnd back;
            check(back.load("t_kr_d.bin", &err) && back.check().ok(), "keeprate: reread default");
            const ipsaudio::Sample* s0 = back.find(0, 0);
            check(s0 && s0->rate == 22050, "keeprate: default keeps the original rate");
        }

        // --keep-rate: the WAV's own rate is written into the PPVA entry.
        {
            ipsaudio::Pspsnd ps;
            std::string err;
            check(ps.load("t_kr.bin", &err), "keeprate: load 2");
            ipsaudio::StageInfo si;
            check(ps.stage_wav(0, 0, "t_kr.wav", &si, &err, true), "keeprate: stage 44100");
            std::vector<uint8_t> nb;
            check(ps.rebuild(&nb, &err), "keeprate: rebuild 44100");
            write_file("t_kr_k.bin", nb);
            ipsaudio::Pspsnd back;
            check(back.load("t_kr_k.bin", &err) && back.check().ok(), "keeprate: reread 44100");
            const ipsaudio::Sample* s0 = back.find(0, 0);
            check(s0 && s0->rate == 44100, "keeprate: 44100 stored");
        }

        std::remove("t_kr.bin");
        std::remove("t_kr.wav");
        std::remove("t_kr_d.bin");
        std::remove("t_kr_k.bin");
    }

    // --- custom sample rate + rebuilt entry descriptors (desc2) --------
    {
        auto img = make_fixture();
        write_file("t_rd.bin", img);
        std::vector<int16_t> pcm(4410, 0);  // 0.1 s of silence
        auto w = ipsaudio::Pspsnd::wav_bytes(pcm, 44100);
        FILE* f = std::fopen("t_rd.wav", "wb");
        std::fwrite(w.data(), 1, w.size(), f);
        std::fclose(f);
        auto rd = [](const std::vector<uint8_t>& d, size_t o) {
            return (uint32_t)d[o] | ((uint32_t)d[o + 1] << 8) | ((uint32_t)d[o + 2] << 16) |
                   ((uint32_t)d[o + 3] << 24);
        };

        // Custom rate: encode at 32000 Hz and store 32000 in the PPVA entry, then check
        // the rebuilt entry header follows the same rules as the original game files
        // (desc2_off = align32(records_end), desc2_len = align32(maxend), content =
        // align64(desc2_off + desc2_len)).
        {
            ipsaudio::Pspsnd ps;
            std::string err;
            check(ps.load("t_rd.bin", &err), "desc2: load");
            ipsaudio::StageInfo si;
            check(ps.stage_wav(0, 0, "t_rd.wav", &si, &err, false, 32000), "customrate: stage");
            check(si.dst_rate == 32000, "customrate: StageInfo dst rate");
            std::vector<uint8_t> nb;
            check(ps.rebuild(&nb, &err), "customrate: rebuild");
            write_file("t_rd_k.bin", nb);
            ipsaudio::Pspsnd back;
            check(back.load("t_rd_k.bin", &err), "customrate: reread");
            const ipsaudio::Sample* s0 = back.find(0, 0);
            check(s0 && s0->rate == 32000, "customrate: 32000 stored");
            check(back.check().ok(), "customrate: check clean");
            const ipsaudio::Section& sec = back.section(0);
            const uint32_t e4 = rd(back.data, sec.start + 4);
            const uint32_t e8 = rd(back.data, sec.start + 8);
            uint32_t maxend = 0;
            for (const auto& x : sec.samples) maxend = std::max(maxend, x.off + x.size);
            check(sec.desc2_present && sec.desc2_ok, "desc2: header parsed and usable on reload");
            check(sec.desc2_off ==
                      (((sec.ppva + 0x20 + (sec.last + 1) * 16 + 31) & ~(size_t)31) - sec.start),
                  "desc2: off == align32(records_end)");
            check(sec.desc2_len == ((maxend + 31) & ~31u), "desc2: len == align32(maxend)");
            check(sec.content_len ==
                      ((sec.desc2_off + sec.desc2_len + 63) & ~(size_t)63),
                  "desc2: content == align64(desc2_off+desc2_len)");
            check((e4 >> 16) == 1 && (e4 & 0xFFFFu) * 0x20u == sec.desc2_off - 0x20,
                  "desc2: raw desc1 covers [0x20, desc2_off)");
            check((e8 >> 16) * 0x20u == sec.desc2_off && (e8 & 0xFFFFu) * 0x20u == sec.desc2_len,
                  "desc2: raw desc2 matches parsed off/len");
            check(sec.audio_base == sec.start + sec.desc2_off,
                  "desc2: audio base == start + desc2_off");
        }
        // An out-of-range custom rate must be rejected instead of stored.
        {
            ipsaudio::Pspsnd ps;
            std::string err;
            check(ps.load("t_rd.bin", &err), "customrate: load bad");
            ipsaudio::StageInfo si;
            check(!ps.stage_wav(0, 0, "t_rd.wav", &si, &err, false, 1234),
                  "customrate: 1234 Hz rejected");
            check(ps.pending() == 0, "customrate: nothing staged after rejection");
        }
        std::remove("t_rd.bin");
        std::remove("t_rd.wav");
        std::remove("t_rd_k.bin");
    }

    // --- live custom rate edit (stage_rate: no WAV import) ---------------
    {
        auto img = make_fixture();
        write_file("t_sr.bin", img);
        std::vector<int16_t> pcm(4410, 0);  // 0.1 s of silence
        auto w = ipsaudio::Pspsnd::wav_bytes(pcm, 44100);
        FILE* f = std::fopen("t_sr.wav", "wb");
        std::fwrite(w.data(), 1, w.size(), f);
        std::fclose(f);

        // Rate-only edit: resamples the stored audio and stages it (with the new rate in
        // over_rate), so Apply / Save can persist a rate change without a WAV import.
        {
            ipsaudio::Pspsnd ps;
            std::string err;
            check(ps.load("t_sr.bin", &err), "stagerate: load");
            ipsaudio::StageInfo si;
            check(ps.stage_rate(0, 0, 32000, &si, &err), "stagerate: stage 32000");
            check(si.src_rate == 22050 && si.dst_rate == 32000, "stagerate: StageInfo rates");
            check(ps.staged(0, 0) && ps.pending() == 1, "stagerate: staged pending");
            const auto ov = ps.over_rate.find({0, 0});
            check(ov != ps.over_rate.end() && ov->second == 32000, "stagerate: over_rate 32000");
            check(ps.find(0, 0) && ps.find(0, 0)->rate == 22050,
                  "stagerate: stored rate untouched until commit");
            check(ps.over.count({0, 0}) && ps.over[{0, 0}].size() >= 16,
                  "stagerate: resampled bytes staged");
            // Re-selecting the same rate is a no-op and keeps the staged edit.
            check(ps.stage_rate(0, 0, 32000, &si, &err), "stagerate: same rate no-op");
            check(ps.staged(0, 0) && ps.pending() == 1, "stagerate: still staged");
            // A loop set on the pending audio survives a further rate change (scaled).
            check(ps.set_sample_loop(0, 0, 1, 2, &err), "stagerate: loop on staged audio");
            check(ps.stage_rate(0, 0, 16000, &si, &err), "stagerate: stage 16000");
            check(si.src_rate == 32000 && si.dst_rate == 16000, "stagerate: resampled from 32000");
            std::vector<uint8_t> nb;
            check(ps.rebuild(&nb, &err), "stagerate: rebuild");
            write_file("t_sr_k.bin", nb);
            ipsaudio::Pspsnd back;
            check(back.load("t_sr_k.bin", &err), "stagerate: reread");
            check(back.check().ok(), "stagerate: check clean");
            const ipsaudio::Sample* b0 = back.find(0, 0);
            check(b0 && b0->rate == 16000, "stagerate: 16000 persisted");
            check(b0 && b0->has_loop && b0->loop_start_frame <= b0->loop_end_frame &&
                      b0->loop_end_frame < b0->size / 16,
                  "stagerate: loop survives resampling");
        }

        // A stored loop keeps looping after a rate change, scaled into the new frame count.
        {
            ipsaudio::Pspsnd ps;
            std::string err;
            check(ps.load("t_sr.bin", &err), "stagerate: load stored loop");
            check(ps.set_sample_loop(0, 0, 1, 2, &err), "stagerate: set stored loop");
            ipsaudio::StageInfo si;
            check(ps.stage_rate(0, 0, 32000, &si, &err), "stagerate: rate with stored loop");
            std::vector<uint8_t> nb;
            check(ps.rebuild(&nb, &err), "stagerate: rebuild stored loop");
            write_file("t_sr_l.bin", nb);
            ipsaudio::Pspsnd back;
            check(back.load("t_sr_l.bin", &err) && back.check().ok(), "stagerate: loop reload");
            const ipsaudio::Sample* b0 = back.find(0, 0);
            check(b0 && b0->has_loop, "stagerate: stored loop preserved across rate change");
            if (b0 && b0->has_loop) {
                check(b0->loop_start_frame > 1 && b0->loop_end_frame > b0->loop_start_frame &&
                          b0->loop_end_frame < b0->size / 16,
                      "stagerate: stored loop scaled into new frame count");
            }
        }

        // Back to the sample's own rate: the rate-only edit disappears completely.
        {
            ipsaudio::Pspsnd ps;
            std::string err;
            check(ps.load("t_sr.bin", &err), "stagerate: load undo");
            ipsaudio::StageInfo si;
            check(ps.stage_rate(0, 0, 32000, &si, &err), "stagerate: stage for undo");
            check(ps.pending() == 1, "stagerate: pending before undo");
            check(ps.stage_rate(0, 0, 22050, &si, &err), "stagerate: back to original");
            check(!ps.staged(0, 0), "stagerate: unstaged on original rate");
            check(ps.pending() == 0 && ps.over_rate.empty(), "stagerate: nothing left pending");
            // Out-of-range rates are rejected and stage nothing.
            check(!ps.stage_rate(0, 0, 3999, &si, &err) && ps.pending() == 0,
                  "stagerate: 3999 rejected");
            check(!ps.stage_rate(0, 0, 96001, &si, &err) && ps.pending() == 0,
                  "stagerate: 96001 rejected");
            check(!ps.stage_rate(7, 0, 32000, &si, &err), "stagerate: missing sample rejected");
        }

        // A WAV import followed by a rate edit: the rate edit resamples the staged WAV,
        // the custom rate wins over the WAV's rate, and importing another WAV drops it.
        {
            ipsaudio::Pspsnd ps;
            std::string err;
            check(ps.load("t_sr.bin", &err), "stagerate: load combo");
            ipsaudio::StageInfo si;
            check(ps.stage_wav(0, 0, "t_sr.wav", &si, &err, false, 44100),
                  "stagerate: stage wav 44100");
            check(ps.over_rate.count({0, 0}) && ps.over_rate[{0, 0}] == 44100,
                  "stagerate: wav custom rate recorded");
            check(ps.stage_rate(0, 0, 32000, &si, &err), "stagerate: rate on staged wav");
            check(si.src_rate == 44100 && si.dst_rate == 32000,
                  "stagerate: resampled from wav rate");
            check(ps.over_rate[{0, 0}] == 32000, "stagerate: 32000 wins over 44100");
            check(ps.pending() == 1, "stagerate: combo one pending edit");
            std::vector<uint8_t> nb;
            check(ps.rebuild(&nb, &err), "stagerate: rebuild combo");
            write_file("t_sr_c.bin", nb);
            ipsaudio::Pspsnd back;
            check(back.load("t_sr_c.bin", &err) && back.check().ok(),
                  "stagerate: combo reload");
            check(back.find(0, 0) && back.find(0, 0)->rate == 32000,
                  "stagerate: combo 32000 persisted");
            // Importing another WAV drops the pending rate change.
            check(ps.stage_wav(0, 0, "t_sr.wav", &si, &err, false, 0),
                  "stagerate: wav again");
            check(ps.over_rate.empty(), "stagerate: wav import resets custom rate");
            check(ps.pending() == 1, "stagerate: still one pending edit");
        }

        std::remove("t_sr.bin");
        std::remove("t_sr.wav");
        std::remove("t_sr_k.bin");
        std::remove("t_sr_l.bin");
        std::remove("t_sr_c.bin");
    }

    // --- rebuild / relayout ---------------------------------------
    {
        auto img = make_fixture();
        write_file("t_r0.bin", img);
        ipsaudio::Pspsnd a;
        std::string err;
        check(a.load("t_r0.bin", &err), "rebuild: load fixture");
        std::vector<uint8_t> r1;
        check(a.rebuild(&r1, &err), "rebuild: first pass");
        write_file("t_r1.bin", r1);
        ipsaudio::Pspsnd b;
        check(b.load("t_r1.bin", &err), "rebuild: reload");
        check(b.check().ok(), "rebuild: check clean");
        std::vector<uint8_t> r2;
        check(b.rebuild(&r2, &err), "rebuild: second pass");
        check(r1 == r2, "rebuild: byte-idempotent");

        // audio base congruence on every section
        bool cong = true;
        for (const auto& sec : b.sections) {
            uint32_t maxend = 0;
            for (const auto& s : sec.samples)
                if (s.off + s.size > maxend) maxend = s.off + s.size;
            if ((sec.content_len % 64) != 0) cong = false;
            if (maxend && ((sec.content_len - maxend) % 16) != 0) cong = false;
        }
        check(cong, "rebuild: content_len % 64 == 0 and base % 16 == 0");

        // longer replacement: only the edited sample changes
        const ipsaudio::Sample* s0 = b.find(0, 0);
        const ipsaudio::Sample* s1 = b.find(1, 0);
        check(s0 && s1, "relayout: fixture samples present");
        if (!s0 || !s1) {
            std::remove("t_r0.bin");
            std::remove("t_r1.bin");
            return g_fail ? 1 : 0;
        }
        auto fr0 = b.frames(*s0);
        std::vector<int16_t> pcm0 = ipsaudio::Pspsnd::decode(fr0.data(), fr0.size());
        std::vector<int16_t> longPcm = pcm0;
        longPcm.insert(longPcm.end(), pcm0.begin(), pcm0.end());
        auto wavLong = ipsaudio::Pspsnd::wav_bytes(longPcm, s0->rate);
        write_file("t_long.wav", wavLong);
        auto keep1 = b.frames(*s1);
        size_t written = 0;
        check(b.replace_wav_relayout(0, 0, "t_long.wav", &written, &err), "relayout: replace");
        std::vector<uint8_t> r3;
        check(b.rebuild(&r3, &err), "relayout: rebuild");
        write_file("t_r3.bin", r3);
        ipsaudio::Pspsnd c;
        check(c.load("t_r3.bin", &err), "relayout: reload");
        check(c.check().ok(), "relayout: check clean");
        const ipsaudio::Sample* c1 = c.find(1, 0);
        check(c1 && c.frames(*c1) == keep1, "relayout: untouched sample bytes identical");
        const ipsaudio::Sample* c0 = c.find(0, 0);
        check(c0 && c0->size == s0->size * 2 + 16, "relayout: edited sample grew 2x");

        std::remove("t_r0.bin");
        std::remove("t_r1.bin");
        std::remove("t_r3.bin");
        std::remove("t_long.wav");
    }

    // --- WAV import: bit depths, float, channel downmix ---------------
    {
        // Builds a RIFF/WAVE file by hand so every layout we claim to support is
        // actually exercised: 8/16/24/32-bit integer, 32/64-bit float, 1/2 channels.
        auto make_wav = [](uint32_t rate, uint32_t ch, uint32_t bits, uint32_t tag,
                           const std::vector<double>& unit) {
            uint32_t bytes = bits / 8;
            uint32_t frames = (uint32_t)(unit.size() / ch);
            std::vector<uint8_t> d;
            auto p32 = [&](uint32_t v) {
                d.push_back((uint8_t)(v & 0xFF));
                d.push_back((uint8_t)((v >> 8) & 0xFF));
                d.push_back((uint8_t)((v >> 16) & 0xFF));
                d.push_back((uint8_t)((v >> 24) & 0xFF));
            };
            auto p16 = [&](uint16_t v) {
                d.push_back((uint8_t)(v & 0xFF));
                d.push_back((uint8_t)(v >> 8));
            };
            auto s4 = [&](const char* s) { d.insert(d.end(), s, s + 4); };
            s4("RIFF");
            p32(0);
            s4("WAVE");
            s4("fmt ");
            p32(16);
            p16((uint16_t)tag);
            p16((uint16_t)ch);
            p32(rate);
            p32(rate * ch * bytes);
            p16((uint16_t)(ch * bytes));
            p16((uint16_t)bits);
            s4("data");
            p32((uint32_t)(frames * ch * bytes));
            for (double u : unit) {
                if (tag == 3 && bits == 32) {
                    float f = (float)u;
                    uint32_t x;
                    std::memcpy(&x, &f, 4);
                    p32(x);
                } else if (tag == 3 && bits == 64) {
                    uint64_t x;
                    std::memcpy(&x, &u, 8);
                    p32((uint32_t)(x & 0xFFFFFFFFu));
                    p32((uint32_t)(x >> 32));
                } else if (bits == 8) {
                    d.push_back((uint8_t)((int)(u * 127.0) + 128));
                } else if (bits == 16) {
                    p16((uint16_t)(int16_t)(int)(u * 32767.0));
                } else if (bits == 24) {
                    int32_t v = (int32_t)(u * 8388607.0);
                    d.push_back((uint8_t)(v & 0xFF));
                    d.push_back((uint8_t)((v >> 8) & 0xFF));
                    d.push_back((uint8_t)((v >> 16) & 0xFF));
                } else {
                    p32((uint32_t)(int32_t)(u * 2147483647.0));
                }
            }
            d[4] = (uint8_t)((d.size() - 8) & 0xFF);
            d[5] = (uint8_t)(((d.size() - 8) >> 8) & 0xFF);
            d[6] = (uint8_t)(((d.size() - 8) >> 16) & 0xFF);
            d[7] = (uint8_t)(((d.size() - 8) >> 24) & 0xFF);
            return d;
        };

        // mono 16-bit at a non-44100 rate must come back bit-exact with its own rate
        std::vector<double> mono(64);
        for (size_t i = 0; i < mono.size(); ++i) mono[i] = std::sin((double)i * 0.3) * 0.8;
        write_file("t_w16.wav", make_wav(32000, 1, 16, 1, mono));
        std::vector<int16_t> pcm;
        uint32_t rate = 0;
        std::string err;
        ipsaudio::WavInfo wi;
        check(ipsaudio::Pspsnd::read_wav("t_w16.wav", &pcm, &rate, &err, &wi), "wav16 read");
        check(rate == 32000 && wi.bits == 16 && wi.channels == 1, "wav16 info");
        check(pcm.size() == mono.size(), "wav16 frame count");
        std::remove("t_w16.wav");

        // 24-bit mono
        write_file("t_w24.wav", make_wav(22050, 1, 24, 1, mono));
        check(ipsaudio::Pspsnd::read_wav("t_w24.wav", &pcm, &rate, &err, &wi), "wav24 read");
        check(wi.bits == 24 && pcm.size() == mono.size(), "wav24 info");
        std::remove("t_w24.wav");

        // 32-bit integer mono
        write_file("t_w32.wav", make_wav(22050, 1, 32, 1, mono));
        check(ipsaudio::Pspsnd::read_wav("t_w32.wav", &pcm, &rate, &err, &wi), "wav32 read");
        check(wi.bits == 32 && pcm.size() == mono.size(), "wav32 info");
        std::remove("t_w32.wav");

        // 8-bit unsigned mono
        write_file("t_w8.wav", make_wav(22050, 1, 8, 1, mono));
        check(ipsaudio::Pspsnd::read_wav("t_w8.wav", &pcm, &rate, &err, &wi), "wav8 read");
        check(wi.bits == 8 && pcm.size() == mono.size(), "wav8 info");
        std::remove("t_w8.wav");

        // 32-bit float mono and 64-bit float stereo
        write_file("t_wf32.wav", make_wav(48000, 1, 32, 3, mono));
        check(ipsaudio::Pspsnd::read_wav("t_wf32.wav", &pcm, &rate, &err, &wi), "wavf32 read");
        check(wi.format == 3 && rate == 48000 && pcm.size() == mono.size(), "wavf32 info");
        std::remove("t_wf32.wav");

        write_file("t_wf64.wav", make_wav(48000, 1, 64, 3, mono));
        check(ipsaudio::Pspsnd::read_wav("t_wf64.wav", &pcm, &rate, &err, &wi), "wavf64 read");
        check(wi.bits == 64 && pcm.size() == mono.size(), "wavf64 info");
        std::remove("t_wf64.wav");

        // stereo must be *averaged*, not "take the left channel": feed L=+0.5, R=-0.5
        std::vector<double> st;
        for (size_t i = 0; i < 32; ++i) {
            st.push_back(0.5);
            st.push_back(-0.5);
        }
        write_file("t_wst.wav", make_wav(44100, 2, 16, 1, st));
        check(ipsaudio::Pspsnd::read_wav("t_wst.wav", &pcm, &rate, &err, &wi), "wavstereo read");
        check(wi.channels == 2 && pcm.size() == 32, "wavstereo info");
        int maxabs = 0;
        for (int16_t v : pcm) maxabs = std::max(maxabs, std::abs((int)v));
        check(maxabs <= 2, "wavstereo downmix averages L/R");
        std::remove("t_wst.wav");

        // 44.1 kHz stereo -> 22.05 kHz mono, then encoded: the staged sample must carry
        // the *original* rate and the resampled frame count.
        std::vector<double> music(4410);
        for (size_t i = 0; i < music.size(); ++i)
            music[i] = 0.6 * std::sin((double)i * 0.05) + 0.3 * std::sin((double)i * 0.011);
        std::vector<double> musicSt;
        for (double v : music) {
            musicSt.push_back(v);
            musicSt.push_back(v);
        }
        write_file("t_wres.wav", make_wav(44100, 2, 16, 1, musicSt));
        write_file("t_fix2.bin", make_fixture());
        ipsaudio::Pspsnd ps;
        check(ps.load("t_fix2.bin", &err), "stage: load fixture");
        const ipsaudio::Sample* s0 = ps.find(0, 0);
        check(s0 && s0->rate == 22050, "stage: fixture rate");
        ipsaudio::StageInfo si;
        size_t data_before = ps.data.size();
        auto data_copy = ps.data;
        check(ps.stage_wav(0, 0, "t_wres.wav", &si, &err), "stage: wav");
        check(si.src_rate == 44100 && si.dst_rate == 22050, "stage: rate conversion reported");
        check(si.src_channels == 2 && si.src_bits == 16, "stage: source layout reported");
        check(si.dst_frames > 2100 && si.dst_frames < 2300, "stage: resampled to ~half");
        check(ps.data.size() == data_before && ps.data == data_copy, "stage: container untouched");
        check(ps.pending() == 1 && ps.staged(0, 0), "stage: pending bookkeeping");

        // staging twice for the same sample replaces the earlier staged bytes
        check(ps.stage_wav(0, 0, "t_wres.wav", &si, &err), "stage: restage");
        check(ps.pending() == 1, "stage: restage keeps one entry");

        // render and re-read: the committed sample must decode to the resampled length
        std::vector<uint8_t> outb;
        check(ps.rebuild(&outb, &err), "stage: rebuild");
        write_file("t_stage.bin", outb);
        ipsaudio::Pspsnd rp;
        check(rp.load("t_stage.bin", &err), "stage: reload");
        const ipsaudio::Sample* r0 = rp.find(0, 0);
        check(r0 && r0->size == si.raw_bytes, "stage: encoded size written");
        check(rp.check().ok(), "stage: check clean");

        // --- deferred commit: two edits, one rebuild -------------------
        ipsaudio::Pspsnd dp;
        check(dp.load("t_fix2.bin", &err), "defer: load");
        std::vector<int16_t> pa(600), pb(200);
        for (size_t i = 0; i < pa.size(); ++i) pa[i] = (int16_t)(std::sin((double)i * 0.07) * 7000.0);
        for (size_t i = 0; i < pb.size(); ++i) pb[i] = (int16_t)(std::sin((double)i * 0.11) * 3000.0);
        write_file("t_d_a.wav", ipsaudio::Pspsnd::wav_bytes(pa, 22050));
        write_file("t_d_b.wav", ipsaudio::Pspsnd::wav_bytes(pb, 22050));
        check(dp.stage_wav(0, 0, "t_d_a.wav", &si, &err), "defer: stage A");
        check(dp.stage_wav(1, 0, "t_d_b.wav", &si, &err), "defer: stage B");
        check(dp.pending() == 2, "defer: two pending");
        size_t bytes = 0;
        check(dp.commit("t_defer.bin", &bytes, &err), "defer: commit");
        check(dp.pending() == 0, "defer: commit clears pending");
        check(dp.find(0, 0) && dp.find(1, 0), "defer: reloaded samples");
        check(dp.find(0, 0)->size > 0 && dp.find(1, 0)->size > 0, "defer: sizes present");
        check(dp.check().ok(), "defer: committed file clean");

        // reverting a staged edit must leave the container untouched
        ipsaudio::Pspsnd vp;
        check(vp.load("t_fix2.bin", &err), "revert: load");
        auto before = vp.data;
        check(vp.stage_wav(0, 0, "t_d_a.wav", &si, &err), "revert: stage");
        vp.unstage(0, 0);
        check(vp.pending() == 0 && vp.data == before, "revert: unstage restores nothing to do");

        std::remove("t_fix2.bin");
        std::remove("t_stage.bin");
        std::remove("t_defer.bin");
        std::remove("t_wres.wav");
        std::remove("t_d_a.wav");
        std::remove("t_d_b.wav");
    }

    // --- optimised encoder must not be worse than the fixed one --------
    {
        std::vector<int16_t> music(4000);
        for (size_t i = 0; i < music.size(); ++i)
            music[i] = (int16_t)(5000.0 * std::sin((double)i * 0.02) +
                                 2500.0 * std::sin((double)i * 0.31));
        auto fixed = ipsaudio::Pspsnd::encode(music);
        auto best = ipsaudio::Pspsnd::encode_best(music);
        check(fixed.size() == best.size(), "encode_best: same frame count");
        auto pf = ipsaudio::Pspsnd::decode(fixed.data(), fixed.size());
        auto pb2 = ipsaudio::Pspsnd::decode(best.data(), best.size());
        double ef = 0.0, eb = 0.0, sig = 0.0;
        for (size_t i = 0; i < music.size() && i < pf.size() && i < pb2.size(); ++i) {
            ef += (double)(music[i] - pf[i]) * (music[i] - pf[i]);
            eb += (double)(music[i] - pb2[i]) * (music[i] - pb2[i]);
            sig += (double)music[i] * music[i];
        }
        double snr_f = ef ? 10.0 * std::log10(sig / ef) : 99.0;
        double snr_b = eb ? 10.0 * std::log10(sig / eb) : 99.0;
        std::printf("  encode_best: fixed %.1f dB, searched %.1f dB\n", snr_f, snr_b);
        check(snr_b >= snr_f, "encode_best: not worse than fixed filter/shift");
        check(snr_b > 20.0, "encode_best: SNR > 20 dB");
    }

    // --- resampler: 44.1k -> 22.05k halves the frame count --------------
    {
        std::vector<int16_t> in(4410);
        for (size_t i = 0; i < in.size(); ++i)
            in[i] = (int16_t)(8000.0 * std::sin((double)i * 0.05));
        auto down = ipsaudio::Pspsnd::resample(in, 44100, 22050);
        check(down.size() == in.size() / 2 || down.size() == in.size() / 2 + 1,
              "resample: half the frames");
        auto same = ipsaudio::Pspsnd::resample(in, 22050, 22050);
        check(same == in, "resample: identity when rates match");
        // A 1 kHz tone must survive decimation (no aliasing blow-up) with sane amplitude.
        int peak = 0;
        for (size_t i = 100; i < down.size() - 100; ++i) peak = std::max(peak, std::abs((int)down[i]));
        check(peak > 5000 && peak <= 8200, "resample: amplitude preserved");
    }

    // --- edit order must not matter (no index drift) ---------------
    {
        std::string err;
        write_file("t_fix.bin", make_fixture());
        std::vector<int16_t> pa(600), pb(200);
        for (size_t i = 0; i < pa.size(); ++i) pa[i] = (int16_t)(std::sin((double)i * 0.07) * 7000.0);
        for (size_t i = 0; i < pb.size(); ++i) pb[i] = (int16_t)(std::sin((double)i * 0.11) * 3000.0);
        write_file("t_ord_a.wav", ipsaudio::Pspsnd::wav_bytes(pa, 22050));
        write_file("t_ord_b.wav", ipsaudio::Pspsnd::wav_bytes(pb, 22050));

        std::vector<uint8_t> va, vb;
        for (int pass = 0; pass < 2; ++pass) {
            ipsaudio::Pspsnd p;
            check(p.load("t_fix.bin", &err), "order: load fixture");
            std::string e2;
            size_t w = 0;
            bool rb = false;
            const char* toS0 = "t_ord_a.wav";
            const char* toS1 = "t_ord_b.wav";
            if (pass == 0) {
                check(p.replace_wav_auto(0, 0, toS0, &w, &rb, &e2), "order: edit A");
                check(p.replace_wav_auto(1, 0, toS1, &w, &rb, &e2), "order: edit B");
            } else {
                check(p.replace_wav_auto(1, 0, toS1, &w, &rb, &e2), "order: edit B first");
                check(p.replace_wav_auto(0, 0, toS0, &w, &rb, &e2), "order: edit A second");
            }
            std::vector<uint8_t> out;
            check(p.rebuild(&out, &e2), "order: rebuild");
            (pass == 0 ? va : vb) = out;
        }
        if (va != vb) {
            std::printf("  order: sizes %zu vs %zu\n", va.size(), vb.size());
            size_t i = 0;
            while (i < va.size() && i < vb.size() && va[i] == vb[i]) ++i;
            std::printf("  order: first diff at %zu\n", i);
            if (i + 32 < va.size() && i + 32 < vb.size()) {
                std::printf("  order: A");
                for (size_t k = 0; k < 32; ++k) std::printf(" %02X", va[i + k]);
                std::printf("\n  order: B");
                for (size_t k = 0; k < 32; ++k) std::printf(" %02X", vb[i + k]);
                std::printf("\n");
            }
        }
        check(va == vb, "order: byte-identical regardless of edit order");
        std::remove("t_fix.bin");
        std::remove("t_ord_a.wav");
        std::remove("t_ord_b.wav");
    }

    // --- VAG -------------------------------------------------------
    {
        std::vector<uint8_t> frames(64, 0);
        for (int i = 0; i < 4; ++i) frames[(size_t)i * 16 + 1] = 7;
        auto blob = ipsaudio::Pspsnd::wrap_vagp(frames.data(), frames.size(), 22050, "x", true);
        check(blob.size() == 0x30 + frames.size(), "vagp size");
        check(!std::memcmp(blob.data(), "VAGp", 4), "vagp magic");
        std::vector<uint8_t> out;
        uint32_t rate = 0;
        check(ipsaudio::Pspsnd::unwrap_vag(blob, &out, &rate), "vagp unwrap");
        check(rate == 22050 && out.size() == frames.size(), "vagp payload");
        check(out[1] == 0, "vagp normalised flags");
    }

    // --- optional real file ---------------------------------------
    if (argc > 1) {
        ipsaudio::Pspsnd ps;
        std::string err;
        if (!ps.load(argv[1], &err)) {
            std::printf("  FAIL real file: %s\n", err.c_str());
            ++g_fail;
        } else {
            auto r = ps.check();
            std::printf("  real file: sections %zu samples %zu problems %zu\n", r.sections, r.samples,
                        r.problems.size());
            check(r.ok(), "real file check clean");
            check(r.sections == 2124 && r.samples == 2923, "real file counts 2124/2923");
            const ipsaudio::Sample* s = ps.find(5, 1);
            check(s && s->rate == 22045 && s->size == 38064, "real sample 5/1 layout");
            if (s) {
                auto raw = ps.frames(*s);
                auto pcm = ipsaudio::Pspsnd::decode(raw.data(), raw.size());
                const size_t want51 =
                    s->has_loop ? (size_t)(s->loop_end_frame + 1) * 28 : 66612;
                std::printf("  real sample 5/1: has_loop=%d decoded=%zu samples\n",
                            (int)s->has_loop, pcm.size());
                check(pcm.size() == want51, "real sample 5/1 decodes up to its loop end");
                size_t n = 0;
                if (ps.extract_wav(5, 1, "t_real.wav", &n, &err)) {
                    check(n == want51, "real extract length");
                    std::remove("t_real.wav");
                } else {
                    check(false, "real extract");
                }
            }

            // canonical rebuild must keep every sample's frames byte-identical
            std::vector<uint8_t> r1;
            if (!ps.rebuild(&r1, &err)) {
                check(false, "real rebuild");
            } else {
                write_file("t_real_r.bin", r1);
                ipsaudio::Pspsnd rb;
                if (!rb.load("t_real_r.bin", &err)) {
                    check(false, "real rebuild reload");
                } else {
                    auto rr = rb.check();
                    check(rr.ok(), "real rebuild check clean");
                    check(rr.sections == 2124 && rr.samples == 2923, "real rebuild counts");
                    size_t diff = 0, cmp = 0;
                    for (const auto& sec : ps.sections)
                        for (const auto& smp : sec.samples) {
                            const ipsaudio::Sample* o = rb.find(smp.seg, smp.index);
                            if (!o) {
                                ++diff;
                                continue;
                            }
                            ++cmp;
                            if (rb.frames(*o) != ps.frames(smp)) ++diff;
                        }
                    std::printf("  rebuild: compared %zu samples, %zu differ\n", cmp, diff);
                    check(diff == 0, "real rebuild keeps all samples byte-identical");

                    // 2x length replacement on 5/1 -> only that sample changes
                    const ipsaudio::Sample* t = rb.find(5, 1);
                    if (t) {
                        auto raw = rb.frames(*t);
                        auto pcm = ipsaudio::Pspsnd::decode(raw.data(), raw.size());
                        auto twice = pcm;
                        twice.insert(twice.end(), pcm.begin(), pcm.end());
                        write_file("t_real_long.wav", ipsaudio::Pspsnd::wav_bytes(twice, t->rate));
                        size_t w = 0;
                        if (!rb.replace_wav_relayout(5, 1, "t_real_long.wav", &w, &err)) {
                            check(false, "real relayout replace");
                        } else {
                            std::vector<uint8_t> r2;
                            if (!rb.rebuild(&r2, &err)) {
                                check(false, "real relayout rebuild");
                            } else {
                                write_file("t_real_mod.bin", r2);
                                ipsaudio::Pspsnd md;
                                if (!md.load("t_real_mod.bin", &err)) {
                                    check(false, "real relayout reload");
                                } else {
                                    size_t bad = 0, seen = 0;
                                    for (const auto& sec : ps.sections)
                                        for (const auto& smp : sec.samples) {
                                            if (smp.seg == 5 && smp.index == 1) continue;
                                            const ipsaudio::Sample* o = md.find(smp.seg, smp.index);
                                            if (!o || md.frames(*o) != ps.frames(smp)) ++bad;
                                            ++seen;
                                        }
                                    std::printf(
                                        "  relayout: %zu other samples, %zu changed, new size %zu\n",
                                        seen, bad, r2.size());
                                    check(bad == 0, "real relayout only touches the edited sample");
                                    const ipsaudio::Sample* e = md.find(5, 1);
                                    check(e && e->size >= t->size * 2 - 32 &&
                                              e->size <= t->size * 2 + 32,
                                          "real relayout sample grew 2x (loop marker kept)");
                                    check(md.check().ok(), "real relayout check clean");
                                }
                                std::remove("t_real_mod.bin");
                            }
                        }
                        std::remove("t_real_long.wav");
                    }
                }
                std::remove("t_real_r.bin");
            }

            // --- stage several WAVs, commit once (delayed index rebuild) ------
            {
                const ipsaudio::Sample* s51 = ps.find(5, 1);
                const ipsaudio::Sample* s470 = ps.find(47, 0);
                check(s51 && s470, "stage: locate 5/1 and 47/0");
                if (s51 && s470) {
                    auto before51 = ps.frames(*s51);
                    auto before470 = ps.frames(*s470);
                    // commit() reloads the container, so every Sample pointer above dangles
                    // afterwards; remember what has to survive the round-trip.
                    const uint32_t orig_rate = s51->rate;
                    const uint32_t orig_size = s51->size;
                    const ipsaudio::Sample* s00 = ps.find(0, 0);
                    std::vector<uint8_t> before00 = s00 ? ps.frames(*s00) : std::vector<uint8_t>();
                    auto pcm51 = ipsaudio::Pspsnd::decode(before51.data(), before51.size());

                    // 44.1 kHz stereo 16-bit source: exercises resample and downmix. Both
                    // channels carry the same signal so the 16-bit mono downmix stays
                    // bit-equivalent to the source and the SNR below measures the codec only
                    // (the averaging itself is covered by the synthetic down-mix test above).
                    auto up = ipsaudio::Pspsnd::resample(pcm51, s51->rate, 44100);
                    std::vector<int16_t> st(up.size() * 2);
                    for (size_t i = 0; i < up.size(); ++i) {
                        st[i * 2] = up[i];
                        st[i * 2 + 1] = up[i];
                    }
                    std::vector<uint8_t> w(44 + st.size() * 2, 0);
                    auto p16 = [&](size_t off, uint16_t v) { w[off] = (uint8_t)v; w[off + 1] = (uint8_t)(v >> 8); };
                    auto p32 = [&](size_t off, uint32_t v) {
                        p16(off, (uint16_t)v);
                        p16(off + 2, (uint16_t)(v >> 16));
                    };
                    std::memcpy(&w[0], "RIFF", 4);
                    p32(4, (uint32_t)(w.size() - 8));
                    std::memcpy(&w[8], "WAVE", 4);
                    std::memcpy(&w[12], "fmt ", 4);
                    p32(16, 16);
                    w[20] = 1;
                    w[22] = 2;
                    p32(24, 44100);
                    p32(28, 44100 * 4);
                    w[32] = 4;
                    w[34] = 16;
                    std::memcpy(&w[36], "data", 4);
                    p32(40, (uint32_t)(st.size() * 2));
                    for (size_t i = 0; i < st.size(); ++i) p16(44 + i * 2, (uint16_t)st[i]);
                    write_file("t_st51.wav", w);

                    auto pcm470 = ipsaudio::Pspsnd::decode(before470.data(), before470.size());
                    write_file("t_st47.wav", ipsaudio::Pspsnd::wav_bytes(pcm470, s470->rate));

                    ipsaudio::StageInfo si{};
                    std::string e2;
                    check(ps.stage_wav(5, 1, "t_st51.wav", &si, &e2), "stage: 44.1k stereo -> 5/1");
                    check(si.src_rate == 44100 && si.src_channels == 2 && si.src_bits == 16 &&
                              si.dst_rate == orig_rate,
                          "stage: reports source format and target rate");
                    check(si.dst_frames > 0 &&
                              si.raw_bytes == ((si.dst_frames + 27) / 28) * 16 + 16,
                          "stage: encoded as 16-byte PS-ADPCM frames + terminator");
                    check(ps.pending() == 1 && ps.staged(5, 1), "stage: pending bookkeeping");
                    check(ps.frames(*s51) == before51, "stage: container bytes untouched");
                    check(!ps.staged(5, 0), "stage: neighbour not marked");
                    {
                        // Quality of the whole pipeline on real audio: 44.1 kHz stereo source
                        // -> downmix -> 22.045 kHz -> PS-ADPCM -> decode.
                        auto it = ps.over.find({5, 1});
                        if (it != ps.over.end()) {
                            auto back = ipsaudio::Pspsnd::decode(it->second.data(), it->second.size());
                            size_t n = std::min(back.size(), pcm51.size());
                            double sig = 0.0, err = 0.0;
                            for (size_t i = 0; i < n; ++i) {
                                double a = (double)pcm51[i], b = (double)back[i];
                                sig += a * a;
                                err += (a - b) * (a - b);
                            }
                            double snr = (err > 1e-9 && sig > 1e-9) ? 10.0 * std::log10(sig / err) : 99.0;
                            std::printf("  stage: real sample pipeline SNR %.1f dB (%zu samples)\n", snr, n);
                            check(snr > 11.0, "stage: pipeline keeps real audio recognisable");
                        } else {
                            check(false, "stage: staged bytes present");
                        }
                    }

                    check(ps.stage_wav(47, 0, "t_st47.wav", &si, &e2), "stage: 47/0");
                    check(ps.pending() == 2, "stage: two pending");
                    check(ps.stage_wav(47, 0, "t_st47.wav", &si, &e2) && ps.pending() == 2,
                          "stage: re-stage replaces");
                    ps.unstage(5, 1);
                    check(!ps.staged(5, 1) && ps.pending() == 1, "unstage: drops the entry");
                    check(ps.frames(*s51) == before51, "unstage: container still untouched");
                    check(ps.stage_wav(5, 1, "t_st51.wav", &si, &e2), "stage: 5/1 again");

                    size_t bytes = 0;
                    check(ps.commit("t_stage.bin", &bytes, &e2), "commit: write rebuilt file");
                    check(ps.pending() == 0 && !ps.staged(5, 1), "commit: pending cleared");
                    check(ps.sections.size() == 2124, "commit: reloaded container");
                    const ipsaudio::Sample* n51 = ps.find(5, 1);
                    check(n51 && n51->rate == orig_rate, "commit: sample keeps original rate");
                    (void)orig_size;
                    if (n51) {
                        auto raw = ps.frames(*n51);
                        auto pcm = ipsaudio::Pspsnd::decode(raw.data(), raw.size());
                        double want = (double)pcm51.size();
                        check(pcm.size() > want * 0.98 && pcm.size() < want * 1.02,
                              "commit: edited sample has original duration");
                    }
                    const ipsaudio::Sample* n470 = ps.find(47, 0);
                    check(n470 && ps.frames(*n470) != before470, "commit: staged 47/0 was rewritten");
                    const ipsaudio::Sample* n00 = ps.find(0, 0);
                    check(n00 && !before00.empty() && ps.frames(*n00) == before00,
                          "commit: untouched samples stay byte-identical");
                    check(ps.check().ok(), "commit: rebuilt container is clean");
                    std::remove("t_stage.bin");
                    std::remove("t_st51.wav");
                    std::remove("t_st47.wav");

                    // --- a base=1 section survives a rebuild (PPVA +0x10) ------------
                    {
                        ipsaudio::Pspsnd bp;
                        std::string e3;
                        check(bp.load(argv[1], &e3), "base: reload for rebuild test");
                        const ipsaudio::Sample* b24 = bp.find(24, 3);
                        check(b24 != nullptr && bp.find(24, 0) == nullptr &&
                                  bp.sections.size() > 24 && bp.sections[24].rec_base == 1,
                              "base: 24/3 exists and section 24 starts at record 1");
                        if (b24) {
                            auto raw = bp.frames(*b24);
                            auto pcm = ipsaudio::Pspsnd::decode(raw.data(), raw.size());
                            write_file("t_base24.wav", ipsaudio::Pspsnd::wav_bytes(pcm, b24->rate));
                            std::vector<std::vector<uint8_t>> keep;
                            bool existed[7] = {false};
                            for (int r = 1; r <= 6; ++r) {
                                const ipsaudio::Sample* z = bp.find(24, r);
                                existed[r] = z != nullptr;
                                keep.push_back(z ? bp.frames(*z) : std::vector<uint8_t>());
                            }
                            ipsaudio::StageInfo si{};
                            std::string e4;
                            check(bp.stage_wav(24, 3, "t_base24.wav", &si, &e4),
                                  "base: stage into 24/3");
                            std::vector<uint8_t> staged;
                            {
                                auto it = bp.over.find({24, 3});
                                if (it != bp.over.end()) staged = it->second;
                            }
                            size_t wb = 0;
                            check(bp.commit("t_base.bin", &wb, &e4), "base: commit base=1 section");
                            ipsaudio::Pspsnd v;
                            check(v.load("t_base.bin", &e4), "base: reload rebuilt file");
                            check(v.sections.size() == 2124, "base: section count kept");
                            if (v.sections.size() > 24) {
                                check(v.sections[24].rec_base == 1, "base: +0x10 base stays 1");
                                check(v.sections[24].last == 6, "base: +0x14 last stays 6");
                                check(v.find(24, 0) == nullptr && v.find(24, 3) != nullptr &&
                                          v.find(24, 6) != nullptr,
                                      "base: records 1..6 round-trip, no record 0");
                                bool others_same = true;
                                for (int r = 1; r <= 6; ++r) {
                                    if (r == 3) continue;
                                    const ipsaudio::Sample* z = v.find(24, r);
                                    if ((z != nullptr) != existed[r]) { others_same = false; continue; }
                                    if (z && v.frames(*z) != keep[(size_t)(r - 1)]) others_same = false;
                                }
                                check(others_same, "base: untouched records stay byte-identical");
                                const ipsaudio::Sample* n3 = v.find(24, 3);
                                check(n3 && !staged.empty() && v.frames(*n3) == staged,
                                      "base: rebuilt record 3 carries the staged audio");
                                check(v.check().ok(), "base: rebuilt container is clean");
                            }
                            std::remove("t_base.bin");
                            std::remove("t_base24.wav");
                        }
                    }

                    // --- loop markers in the frame flags (0x06 start / 0x03 end) -----
                    {
                        ipsaudio::Pspsnd lp;
                        std::string e3;
                        check(lp.load(argv[1], &e3), "loop: reload for loop tests");
                        const ipsaudio::Sample* l51 = lp.find(5, 1);
                        check(l51 && l51->has_loop, "loop: 5/1 carries loop markers");
                        if (l51 && l51->has_loop) {
                            std::printf("  loop: 5/1 start=%u end=%u frames %u/%u\n",
                                        l51->loop_start_sample(), l51->loop_end_sample(),
                                        l51->loop_start_frame, l51->loop_end_frame);
                            check(l51->loop_start_frame > 0 &&
                                      l51->loop_end_frame > l51->loop_start_frame &&
                                      l51->loop_end_sample() < l51->frames() * 28u,
                                  "loop: markers inside the sample");
                            check(lp.set_sample_loop(5, 1, 100, 200, &e3), "loop: set new range");
                            size_t wb = 0;
                            check(lp.commit("t_loop.bin", &wb, &e3), "loop: commit");
                            ipsaudio::Pspsnd v;
                            check(v.load("t_loop.bin", &e3), "loop: reload edited file");
                            const ipsaudio::Sample* v51 = v.find(5, 1);
                            check(v51 && v51->has_loop && v51->loop_start_frame == 100 &&
                                      v51->loop_end_frame == 200,
                                  "loop: markers round-trip through rebuild");
                            std::vector<uint8_t> lraw;
                            if (v51) lraw = v.frames(*v51);
                            check(lraw.size() > 201 * 16 &&
                                      lraw[100 * 16 + 1] == 0x06 && lraw[200 * 16 + 1] == 0x03,
                                  "loop: flag bytes written where asked");
                            check(v.check().ok(), "loop: container still clean");
                            check(lp.set_sample_loop(5, 1, -1, -1, &e3), "loop: disable");
                            check(lp.commit("t_loop2.bin", &wb, &e3), "loop: commit one-shot");
                            ipsaudio::Pspsnd v2;
                            check(v2.load("t_loop2.bin", &e3), "loop: reload one-shot file");
                            const ipsaudio::Sample* v2s = v2.find(5, 1);
                            check(v2s && !v2s->has_loop, "loop: cleared");
                            check(v2.check().ok(), "loop: one-shot container is clean");
                            std::remove("t_loop.bin");
                            std::remove("t_loop2.bin");
                        }
                    }
                }
            }
        }
    // --- DAT10 cue -> PSPSND record mapping -------------------------------
    {
        // (kept inside the real-file block so it only runs with a container)
        check(ipsaudio::snd_cue_count() == 3013, "cues: 3013 DAT10 records");
        ipsaudio::snd_index_build(ps);
        const std::string cursor = ipsaudio::snd_sample_names(0, 0);
        check(cursor.find("SE_SYS_CMN_CURSOR") != std::string::npos, "cues: section 0 record 0");
        check(ipsaudio::snd_sample_names(5, 0).find("SE_INDEX_PNOTE_COUNTUP") != std::string::npos,
              "cues: section 5 record 0");
        check(ipsaudio::snd_sample_names(6, 0).find("SE_HIT_BLOW_A") != std::string::npos,
              "cues: section 6 record 0");
        const std::string adv2 = ipsaudio::snd_sample_names(184, 2);
        check(adv2.find("SE_ADV_02_BLOW2") != std::string::npos &&
                  adv2.find("SE_ADV_05_PUSH") != std::string::npos,
              "cues: aliases share section 184 record 2");
        check(ipsaudio::snd_sample_names(184, 6).find("SE_ADV_08_WALK") != std::string::npos,
              "cues: section 184 record 6");
        check(ipsaudio::snd_sample_names(78, 1).find("VCE_TOMA_CALL_TSUC") != std::string::npos,
              "cues: voice uses the note as the record number");
        // Placeholder aliases ("SE_*_DUMMY*") resolve to a real record for playback but are
        // filtered out of the display name, so a placeholder slot never shows up as a name.
        check(ipsaudio::snd_sample_names(19, 0).find("DUMMY") == std::string::npos,
              "cues: placeholder aliases are filtered from the display name");
        // PPVA record base (+0x10): four sections start at record 1, not 0.
        check(!ps.find(20, 0) && ps.find(20, 1) && ps.find(20, 4),
              "base: section 20 has records 1..4 (base=1)");
        check(ipsaudio::snd_sample_names(20, 4).find("SE_TOMA_ATK_FOOTSTEP") != std::string::npos,
              "base: section 20 record 4");
        check(ipsaudio::snd_sample_names(24, 3).find("SE_ACEL_ATK_KICK") != std::string::npos,
              "base: section 24 record 3");
        check(ipsaudio::snd_sample_names(41, 4).find("SE_ITSU_PART_ROLL_SPEAR") != std::string::npos,
              "base: section 41 record 4");
        check(ipsaudio::snd_sample_names(42, 8).find("SE_KAZA_ATK_POD_BURST") != std::string::npos,
              "base: section 42 record 8");
        // A cue whose note range covers two tone entries names both records: the engine
        // walks the whole PPTN tone list, it does not stop at the first match.
        check(ipsaudio::snd_sample_names(21, 1).find("SE_TOMA_PART_IMGBRK_A") != std::string::npos,
              "aliases: cue covers two tone entries (section 21 records 0 and 1)");
        check(ipsaudio::snd_sample_names(185, 1).find("SE_ADV_51_BREAK1") != std::string::npos,
              "aliases: cue covers two tone entries (section 185 records 0 and 1)");
        // Resolve every cue the way the engine does and compare the totals.
        int resolved = 0, empty = 0, unresolved = 0;
        const ipsaudio::Cue* cues = ipsaudio::snd_cues();
        for (int i = 0; i < ipsaudio::snd_cue_count(); ++i) {
            const ipsaudio::Cue& c = cues[i];
            if (c.section_id == 0xFFFF) { ++unresolved; continue; }
            const int sec = (int)c.section_id - 1;
            if (sec < 0 || sec >= (int)ps.sections.size()) { ++unresolved; continue; }
            const ipsaudio::Section& z = ps.sections[(std::size_t)sec];
            std::vector<int> records;
            if (c.kind == 1) {
                records.push_back((int)c.note);
            } else {
                for (const ipsaudio::SndProgram& pr : z.programs)
                    if (pr.note_lo <= c.note && c.note <= pr.note_hi) records.push_back((int)pr.record);
            }
            if (records.empty()) { ++unresolved; continue; }
            bool any_real = false;
            for (int record : records)
                for (const ipsaudio::Sample& sp : z.samples)
                    if (sp.index == record) any_real = true;
            if (any_real) ++resolved; else ++empty;
        }
        std::printf("  cues: resolved %d empty %d unresolved %d\n", resolved, empty, unresolved);
        // PPTN's header field at +0x14 is the last entry index (not a count), and PPVA
        // records are addressed absolutely (base +0x10 in four sections).  With all-match
        // resolution 2984 cues land on a real record; none points at an empty slot; 29
        // have no program (28 SE_*_DUMMY* aliases + the 0xFFFF terminator).
        check(resolved == 2984, "cues: 2984 cues resolve to a real record");
        check(empty == 0, "cues: no cue points at an empty record slot");
        check(unresolved == 29, "cues: 29 cues have no program (28 DUMMY + terminator)");
        // A footstep section puts 22 aliases on one record; the list cell shows the first
        // three plus a counter, the full list is still available for CSV export.
        const std::string lab = ipsaudio::snd_sample_label(16, 0, 3);
        check(lab.find("SE_FOOT_MUD_WALK00") != std::string::npos,
              "label: keeps the first alias of a shared record");
        check(lab.find("(+19)") != std::string::npos,
              "label: 22 aliases collapse to 3 names + (+19)");
        const std::string full = ipsaudio::snd_sample_names(16, 0);
        check(full.find("SE_FOOT_MUD_DOWN") != std::string::npos,
              "label: the full alias list still contains the last alias");
    }
    } else {
        std::printf("  (skip real-file test: pass PSPSND.BIN as argv[1])\n");
    }

    // ---- v0.16.0: JSON snapshot helpers ----------------------------------------------
    {
        using ipsaudio::json::Value;
        Value root = Value::object();
        root.set("app", Value::string("IndexPSPAudioEditor"));
        root.set("format", Value::number(1));
        root.set("flag", Value::boolean(true));
        Value arr = Value::array();
        arr.push(Value::number(1.5));
        arr.push(Value::string("a\"b\\c\n"));
        arr.push(Value::null());
        root.set("items", arr);
        const std::string text = root.dump(2);
        Value back;
        std::string err;
        check(Value::parse(text, &back, &err), "json: roundtrip parse succeeds");
        check(back.str("app") == "IndexPSPAudioEditor", "json: string field roundtrip");
        check(back.integer("format", 0) == 1, "json: integer field roundtrip");
        check(back.flag("flag", false), "json: flag roundtrip");
        const Value* items = back.find("items");
        check(items && items->is_array() && items->items().size() == 3, "json: array roundtrip");
        if (items && items->is_array() && items->items().size() == 3) {
            check(items->items()[0].as_number() == 1.5, "json: number roundtrip");
            check(items->items()[1].as_string() == "a\"b\\c\n", "json: escaped string roundtrip");
            check(items->items()[2].is_null(), "json: null roundtrip");
        }
        Value bad;
        check(!Value::parse("{oops", &bad, &err), "json: malformed text rejected");
        const std::string raw("hello\0world", 11);
        const std::string enc = ipsaudio::json::b64_encode(
            reinterpret_cast<const uint8_t*>(raw.data()), raw.size());
        std::vector<uint8_t> dec;
        check(ipsaudio::json::b64_decode(enc, &dec) &&
                  std::string(dec.begin(), dec.end()) == raw,
              "json: base64 roundtrip keeps embedded NUL bytes");
    }
    // ---- v0.16.0: automatic loudness matching ----------------------------------------
    {
        auto make_sine = [](double amp, double seconds, uint32_t rate) {
            std::vector<int16_t> pcm((size_t)(rate * seconds));
            for (size_t i = 0; i < pcm.size(); ++i) {
                const double t = (double)i / (double)rate;
                const double v = amp * std::sin(2.0 * 3.14159265358979323846 * 440.0 * t);
                pcm[i] = (int16_t)(v < 0 ? v - 0.5 : v + 0.5);
            }
            return pcm;
        };
        // A quiet 440 Hz tone: RMS gain to the default -18 dBFS target stays inside the
        // 12 dB boost clamp and the -1 dBFS peak ceiling does not interfere.
        {
            std::vector<int16_t> pcm = make_sine(2600.0, 0.5, 22050);
            ipsaudio::LoudnessCond c;
            const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pcm, 1, 22050, c);
            check(r.valid && r.adjusted && !r.ceiling_hit, "loudness: quiet tone is boosted");
            check(std::fabs(r.rms_after_db - c.target_db) <= c.tolerance_db + 0.1,
                  "loudness: RMS lands on the target");
            const ipsaudio::LoudnessResult m =
                ipsaudio::loudness_measure(pcm.data(), pcm.size(), 1, 22050);
            check(std::fabs(m.rms_before_db - c.target_db) <= 0.2,
                  "loudness: applied PCM matches result");
            check(m.peak_before_db <= c.ceiling_db + 0.05, "loudness: peak under the ceiling");
            check(!ipsaudio::loudness_describe(r).empty(), "loudness: describe is not empty");
        }
        // Already in tolerance: the samples are left untouched.
        {
            ipsaudio::LoudnessCond c;
            c.target_db = -20.0;
            c.tolerance_db = 2.0;
            std::vector<int16_t> pcm = make_sine(4634.0, 0.3, 22050);  // RMS about -20 dB
            const std::vector<int16_t> before = pcm;
            const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pcm, 1, 22050, c);
            check(r.valid && r.in_range && !r.adjusted && pcm == before,
                  "loudness: in-tolerance input is left alone");
        }
        // Very quiet input: the gain is clamped to max_boost instead of chasing the target.
        {
            std::vector<int16_t> pcm = make_sine(80.0, 0.4, 22050);
            ipsaudio::LoudnessCond c;
            c.max_boost_db = 6.0;
            const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pcm, 1, 22050, c);
            check(r.valid && r.adjusted && std::fabs(r.gain_db - 6.0) < 0.05,
                  "loudness: boost clamps at max_boost");
        }
        // Very loud input: the gain is clamped to max_cut.
        {
            std::vector<int16_t> pcm = make_sine(26000.0, 0.4, 22050);
            ipsaudio::LoudnessCond c;
            c.max_cut_db = -6.0;
            c.ceiling = false;
            const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pcm, 1, 22050, c);
            check(r.valid && r.adjusted && std::fabs(r.gain_db - (-6.0)) < 0.1,
                  "loudness: cut clamps at max_cut");
        }
        // Peak ceiling wins over the RMS target for a spiky signal.
        {
            std::vector<int16_t> pcm = make_sine(3000.0, 0.4, 22050);
            for (size_t i = 0; i < pcm.size(); i += 2205) pcm[i] = 32000;
            ipsaudio::LoudnessCond c;
            c.target_db = -6.0;
            c.ceiling = true;
            c.ceiling_db = -2.0;
            const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pcm, 1, 22050, c);
            check(r.valid && r.ceiling_hit && r.peak_after_db <= c.ceiling_db + 0.1,
                  "loudness: ceiling stops the gain");
        }
        // Disabled: nothing is measured or changed.
        {
            std::vector<int16_t> pcm = make_sine(2600.0, 0.3, 22050);
            const std::vector<int16_t> before = pcm;
            ipsaudio::LoudnessCond c;
            c.enabled = false;
            const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pcm, 1, 22050, c);
            check(r.valid && r.in_range && !r.adjusted && pcm == before,
                  "loudness: disabled leaves PCM alone");
        }
        // Stereo channels are measured together and scaled by the same gain.
        {
            std::vector<int16_t> pcm = make_sine(1500.0, 0.3, 44100);
            std::vector<int16_t> stereo(pcm.size() * 2);
            for (size_t i = 0; i < pcm.size(); ++i) {
                stereo[2 * i] = pcm[i];
                stereo[2 * i + 1] = pcm[i];
            }
            ipsaudio::LoudnessCond c;
            const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(stereo, 2, 44100, c);
            check(r.valid && r.adjusted &&
                      std::fabs(r.rms_after_db - c.target_db) <= c.tolerance_db + 0.1,
                  "loudness: stereo tone reaches target");
        }

    // manual gain: explicit dB overrides the automatic target, ceiling still applies
    {
        std::vector<int16_t> pm(2000, 1000);
        ipsaudio::LoudnessCond c;
        c.manual = true;
        c.manual_db = 3.0;
        c.ceiling = false;
        const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pm, 1, 22050, c);
        check(r.valid && r.adjusted && !r.in_range, "loudness: manual gain is applied");
        check(std::fabs(r.gain_db - 3.0) < 1e-6, "loudness: manual gain keeps the typed dB");
        check(pm[0] == 1413, "loudness: manual +3 dB scales the PCM");
    }
    {
        // manual gain is still limited by the peak ceiling
        std::vector<int16_t> pm(2000, 30000);
        ipsaudio::LoudnessCond c;
        c.manual = true;
        c.manual_db = 6.0;
        c.ceiling = true;
        c.ceiling_db = -1.0;
        const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pm, 1, 22050, c);
        check(r.valid && r.adjusted && r.ceiling_hit, "loudness: manual gain hits the ceiling");
        check(r.gain_db < 0.0 && r.gain_db > -1.0, "loudness: ceiling limits manual gain");
        check(r.peak_after_db <= c.ceiling_db + 0.05, "loudness: manual output under the ceiling");
    }
    {
        // manual 0 dB: nothing to do, no adjustment reported
        std::vector<int16_t> pm(2000, 4000);
        ipsaudio::LoudnessCond c;
        c.manual = true;
        c.manual_db = 0.0;
        const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pm, 1, 22050, c);
        check(r.valid && !r.adjusted && r.in_range, "loudness: manual 0 dB leaves PCM alone");
        check(pm[0] == 4000, "loudness: manual 0 dB keeps samples");
    }
    {
        // manual wins over a wildly different automatic target
        std::vector<int16_t> pm(2000, 8000);
        ipsaudio::LoudnessCond c;
        c.manual = true;
        c.manual_db = 1.0;
        c.ceiling = false;
        c.target_db = -18.0;
        const ipsaudio::LoudnessResult r = ipsaudio::loudness_apply(pm, 1, 22050, c);
        check(r.valid && r.adjusted && std::fabs(r.gain_db - 1.0) < 1e-6,
              "loudness: manual gain wins over the automatic target");
    }
    }

    if (g_fail) {
        std::printf("FAILED: %d check(s)\n", g_fail);
        return 1;
    }
    std::printf("OK: all checks passed\n");
    return 0;
}
