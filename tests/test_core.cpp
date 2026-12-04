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
        check(enc.size() == pcm.size() / 28 * 16 + 16, "encode size (audio frames + terminator)");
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

    // --- rebuild / relayout ---------------------------------------
    {
        auto img = make_fixture();
        write_file("t_r0.bin", img);
        ipsnd::Pspsnd a;
        std::string err;
        check(a.load("t_r0.bin", &err), "rebuild: load fixture");
        std::vector<uint8_t> r1;
        check(a.rebuild(&r1, &err), "rebuild: first pass");
        write_file("t_r1.bin", r1);
        ipsnd::Pspsnd b;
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
        const ipsnd::Sample* s0 = b.find(0, 0);
        const ipsnd::Sample* s1 = b.find(1, 0);
        check(s0 && s1, "relayout: fixture samples present");
        if (!s0 || !s1) {
            std::remove("t_r0.bin");
            std::remove("t_r1.bin");
            return g_fail ? 1 : 0;
        }
        auto fr0 = b.frames(*s0);
        std::vector<int16_t> pcm0 = ipsnd::Pspsnd::decode(fr0.data(), fr0.size());
        std::vector<int16_t> longPcm = pcm0;
        longPcm.insert(longPcm.end(), pcm0.begin(), pcm0.end());
        auto wavLong = ipsnd::Pspsnd::wav_bytes(longPcm, s0->rate);
        write_file("t_long.wav", wavLong);
        auto keep1 = b.frames(*s1);
        size_t written = 0;
        check(b.replace_wav_relayout(0, 0, "t_long.wav", &written, &err), "relayout: replace");
        std::vector<uint8_t> r3;
        check(b.rebuild(&r3, &err), "relayout: rebuild");
        write_file("t_r3.bin", r3);
        ipsnd::Pspsnd c;
        check(c.load("t_r3.bin", &err), "relayout: reload");
        check(c.check().ok(), "relayout: check clean");
        const ipsnd::Sample* c1 = c.find(1, 0);
        check(c1 && c.frames(*c1) == keep1, "relayout: untouched sample bytes identical");
        const ipsnd::Sample* c0 = c.find(0, 0);
        check(c0 && c0->size == s0->size * 2 + 16, "relayout: edited sample grew 2x");

        std::remove("t_r0.bin");
        std::remove("t_r1.bin");
        std::remove("t_r3.bin");
        std::remove("t_long.wav");
    }

    // --- edit order must not matter (no index drift) ---------------
    {
        std::string err;
        write_file("t_fix.bin", make_fixture());
        std::vector<int16_t> pa(600), pb(200);
        for (size_t i = 0; i < pa.size(); ++i) pa[i] = (int16_t)(std::sin((double)i * 0.07) * 7000.0);
        for (size_t i = 0; i < pb.size(); ++i) pb[i] = (int16_t)(std::sin((double)i * 0.11) * 3000.0);
        write_file("t_ord_a.wav", ipsnd::Pspsnd::wav_bytes(pa, 22050));
        write_file("t_ord_b.wav", ipsnd::Pspsnd::wav_bytes(pb, 22050));

        std::vector<uint8_t> va, vb;
        for (int pass = 0; pass < 2; ++pass) {
            ipsnd::Pspsnd p;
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

            // canonical rebuild must keep every sample's frames byte-identical
            std::vector<uint8_t> r1;
            if (!ps.rebuild(&r1, &err)) {
                check(false, "real rebuild");
            } else {
                write_file("t_real_r.bin", r1);
                ipsnd::Pspsnd rb;
                if (!rb.load("t_real_r.bin", &err)) {
                    check(false, "real rebuild reload");
                } else {
                    auto rr = rb.check();
                    check(rr.ok(), "real rebuild check clean");
                    check(rr.sections == 2124 && rr.samples == 2923, "real rebuild counts");
                    size_t diff = 0, cmp = 0;
                    for (const auto& sec : ps.sections)
                        for (const auto& smp : sec.samples) {
                            const ipsnd::Sample* o = rb.find(smp.seg, smp.index);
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
                    const ipsnd::Sample* t = rb.find(5, 1);
                    if (t) {
                        auto raw = rb.frames(*t);
                        auto pcm = ipsnd::Pspsnd::decode(raw.data(), raw.size());
                        auto twice = pcm;
                        twice.insert(twice.end(), pcm.begin(), pcm.end());
                        write_file("t_real_long.wav", ipsnd::Pspsnd::wav_bytes(twice, t->rate));
                        size_t w = 0;
                        if (!rb.replace_wav_relayout(5, 1, "t_real_long.wav", &w, &err)) {
                            check(false, "real relayout replace");
                        } else {
                            std::vector<uint8_t> r2;
                            if (!rb.rebuild(&r2, &err)) {
                                check(false, "real relayout rebuild");
                            } else {
                                write_file("t_real_mod.bin", r2);
                                ipsnd::Pspsnd md;
                                if (!md.load("t_real_mod.bin", &err)) {
                                    check(false, "real relayout reload");
                                } else {
                                    size_t bad = 0, seen = 0;
                                    for (const auto& sec : ps.sections)
                                        for (const auto& smp : sec.samples) {
                                            if (smp.seg == 5 && smp.index == 1) continue;
                                            const ipsnd::Sample* o = md.find(smp.seg, smp.index);
                                            if (!o || md.frames(*o) != ps.frames(smp)) ++bad;
                                            ++seen;
                                        }
                                    std::printf(
                                        "  relayout: %zu other samples, %zu changed, new size %zu\n",
                                        seen, bad, r2.size());
                                    check(bad == 0, "real relayout only touches the edited sample");
                                    const ipsnd::Sample* e = md.find(5, 1);
                                    check(e && e->size == t->size * 2 + 16, "real relayout sample grew 2x");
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
