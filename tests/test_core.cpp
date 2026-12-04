// IndexPSPSNDEditor - C++ self tests (no framework).
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "pspsnd.hpp"

namespace {

int g_fail = 0;

void check(bool cond, const char* what) {
    if (!cond) {
        std::printf("  FAIL %s\n", what);
        ++g_fail;
    }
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
    std::printf("IndexPSPSNDEditor C++ tests\n");

    // --- ADPCM -----------------------------------------------------
    {
        uint8_t frame[16] = {0x40, 0x00};  // shift 0, filter 4
        for (int i = 2; i < 16; ++i) frame[i] = (uint8_t)(i * 17);
        auto pcm = ipsnd::Pspsnd::decode(frame, sizeof frame);
        check(pcm.size() == 28, "decode 28 samples per frame");
        check(pcm.size() == 28 && pcm[0] == (int16_t)((frame[2] & 0x0F) << 12), "first nibble low first");
    }
    {
        std::vector<int16_t> pcm(28 * 40);
        for (size_t i = 0; i < pcm.size(); ++i)
            pcm[i] = (int16_t)(8000.0 * std::sin(2.0 * 3.14159265358979 * 440.0 * (double)i / 22050.0));
        auto enc = ipsnd::Pspsnd::encode(pcm);
        check(enc.size() == pcm.size() / 28 * 16, "encode size");
        auto dec = ipsnd::Pspsnd::decode(enc.data(), enc.size());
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
        auto w = ipsnd::Pspsnd::wav_bytes(pcm, 22050);
        check(w.size() == 44 + pcm.size() * 2, "wav size");
        FILE* f = std::fopen("t_pcm.wav", "wb");
        std::fwrite(w.data(), 1, w.size(), f);
        std::fclose(f);
        std::vector<int16_t> back;
        uint32_t rate = 0;
        std::string err;
        check(ipsnd::Pspsnd::read_wav("t_pcm.wav", &back, &rate, &err), "read_wav");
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
        ipsnd::Pspsnd ps;
        std::string err;
        check(ps.load("t_pspsnd.bin", &err), "fixture load");
        check(ps.sections.size() == 2, "fixture sections");
        auto r = ps.check();
        check(r.ok(), "fixture check clean");
        check(r.samples == 2, "fixture sample count");
        const ipsnd::Sample* s = ps.find(0, 0);
        check(s && s->rate == 22050, "fixture sample rate");
        size_t n = 0;
        check(ps.extract_wav(0, 0, "t_out.wav", &n, &err), "fixture extract");
        check(n == 4 * 28, "fixture wav samples");
        check(ps.replace_silence(0, 0, &n, &err), "fixture replace silence");
        check(ps.save("t_mod.bin", &err), "fixture save");
        ipsnd::Pspsnd back;
        check(back.load("t_mod.bin", &err) && back.check().ok(), "fixture re-read");
        std::remove("t_pspsnd.bin");
        std::remove("t_mod.bin");
        std::remove("t_out.wav");
    }

    // --- VAG -------------------------------------------------------
    {
        std::vector<uint8_t> frames(64, 0);
        for (int i = 0; i < 4; ++i) frames[(size_t)i * 16 + 1] = 7;
        auto blob = ipsnd::Pspsnd::wrap_vagp(frames.data(), frames.size(), 22050, "x", true);
        check(blob.size() == 0x30 + frames.size(), "vagp size");
        check(!std::memcmp(blob.data(), "VAGp", 4), "vagp magic");
        std::vector<uint8_t> out;
        uint32_t rate = 0;
        check(ipsnd::Pspsnd::unwrap_vag(blob, &out, &rate), "vagp unwrap");
        check(rate == 22050 && out.size() == frames.size(), "vagp payload");
        check(out[1] == 0, "vagp normalised flags");
    }

    // --- optional real file ---------------------------------------
    if (argc > 1) {
        ipsnd::Pspsnd ps;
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
            const ipsnd::Sample* s = ps.find(5, 1);
            check(s && s->rate == 22045 && s->size == 38064, "real sample 5/1 layout");
            if (s) {
                auto raw = ps.frames(*s);
                auto pcm = ipsnd::Pspsnd::decode(raw.data(), raw.size());
                check(pcm.size() == 66612, "real sample 5/1 decodes 66612 samples");
                size_t n = 0;
                if (ps.extract_wav(5, 1, "t_real.wav", &n, &err)) {
                    check(n == 66612, "real extract length");
                    std::remove("t_real.wav");
                } else {
                    check(false, "real extract");
                }
            }
        }
    } else {
        std::printf("  (skip real-file test: pass PSPSND.BIN as argv[1])\n");
    }

    if (g_fail) {
        std::printf("FAILED: %d check(s)\n", g_fail);
        return 1;
    }
    std::printf("OK: all checks passed\n");
    return 0;
}
