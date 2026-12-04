// IndexPSPSNDEditor - command line front end (pure C++17).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "pspsnd.hpp"
#include "log.hpp"

namespace {

void usage(const char* prog) {
    std::printf(
        "IndexPSPSNDEditor (C++ build)\n"
        "usage: %s <file> <command> [options]\n\n"
        "commands:\n"
        "  check                            structural report (JSON)\n"
        "  list [--seg N]                   list sections / samples\n"
        "  dump --seg N --idx N -o OUT.wav  export sample as WAV\n"
        "  repl --seg N --idx N (--wav IN.wav | --silence) -o OUT.BIN\n"
        "                                   replace sample; rebuilds the index when the\n"
        "                                   new data differs in length (--same = in place,\n"
        "                                   --relayout = always rebuild)\n"
        "  rebuild -o OUT.BIN                canonical relayout of the whole file\n"
        "  vag  --seg N --idx N -o OUT.vag  wrap sample as VAGp\n"
        "  unwrap IN.vag -o OUT.raw         strip VAGp header\n"
        "  diag                             print what the loader saw (also appended to the log)\n"
        "  gui                              open the Win32 GUI (if built)\n",
        prog);
}

bool opt(int argc, char** argv, const char* name, std::string* out) {
    for (int i = 0; i + 1 < argc; ++i)
        if (!std::strcmp(argv[i], name)) {
            *out = argv[i + 1];
            return true;
        }
    return false;
}

bool opt_int(int argc, char** argv, const char* name, int* out) {
    std::string s;
    if (!opt(argc, argv, name, &s)) return false;
    *out = std::atoi(s.c_str());
    return true;
}

bool has(int argc, char** argv, const char* name) {
    for (int i = 0; i < argc; ++i)
        if (!std::strcmp(argv[i], name)) return true;
    return false;
}

int fail(const std::string& msg) {
    std::fprintf(stderr, "error: %s\n", msg.c_str());
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    ipsnd::log_init(argc ? argv[0] : "indexpspsnd");
    if (argc < 3) {
        usage(argc ? argv[0] : "indexpspsnd");
        return 2;
    }
    {
        std::string a1 = argv[1], a2 = (argc > 2) ? argv[2] : "";
        bool a1_is_cmd = (a1 == "check" || a1 == "list" || a1 == "dump" ||
                          a1 == "repl" || a1 == "vag" || a1 == "rebuild" || a1 == "diag");
        if (a1_is_cmd && argc > 2) { char* t = argv[1]; argv[1] = argv[2]; argv[2] = t; }
    }
    std::string file = argv[1];
    std::string cmd = argv[2];

    if (cmd == "diag") {
        std::printf("%s", ipsnd::diag_report(file).c_str());
        return 0;
    }

    if (cmd == "gui") {
        std::fprintf(stderr, "gui: this build has no Win32 GUI (build with -DIPSND_GUI=ON)\n");
        return 2;
    }

    ipsnd::Pspsnd ps;
    std::string err;
    if (!ps.load(file, &err)) return fail(err);

    if (cmd == "check") {
        ipsnd::Report r = ps.check();
        std::printf("%s\n", r.to_json().c_str());
        for (auto& kv : ps.rate_stats()) std::printf("  rate %u Hz : %zu samples\n", kv.first, kv.second);
        return r.ok() ? 0 : 3;
    }

    if (cmd == "list") {
        int want = -1;
        opt_int(argc, argv, "--seg", &want);
        for (const auto& sec : ps.sections) {
            if (want >= 0 && sec.index != want) continue;
            std::printf("section %d @0x%zX  samples %zu  audio 0x%zX..0x%zX\n", sec.index, sec.start,
                        sec.samples.size(), sec.audio_base,
                        sec.samples.empty() ? sec.audio_base
                                            : sec.samples.back().abs_off + sec.samples.back().size);
            for (const auto& s : sec.samples) {
                double dur = (double)s.size / 16.0 * 28.0 / (s.rate ? s.rate : 1);
                std::printf("  #%-2d off=%-7u rate=%-6u size=%-7u %.2fs\n", s.index, s.off, s.rate, s.size, dur);
            }
        }
        return 0;
    }

    if (cmd == "dump") {
        int seg = -1, idx = -1;
        std::string out;
        if (!opt_int(argc, argv, "--seg", &seg) || !opt_int(argc, argv, "--idx", &idx) ||
            !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        size_t n = 0;
        if (!ps.extract_wav(seg, idx, out, &n, &err)) return fail(err);
        std::printf("wrote %s  %zu samples  %u Hz\n", out.c_str(), n, ps.find(seg, idx)->rate);
        return 0;
    }

    if (cmd == "repl") {
        int seg = -1, idx = -1;
        std::string out, wav;
        if (!opt_int(argc, argv, "--seg", &seg) || !opt_int(argc, argv, "--idx", &idx) ||
            !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        bool silence = has(argc, argv, "--silence");
        bool force_same = has(argc, argv, "--same");
        bool force_relayout = has(argc, argv, "--relayout");
        bool do_rebuild = false;
        size_t n = 0;
        if (force_same) {
            if (silence) {
                if (!ps.replace_silence(seg, idx, &n, &err)) return fail(err);
            } else {
                if (!opt(argc, argv, "--wav", &wav)) {
                    usage(argv[0]);
                    return 2;
                }
                if (!ps.replace_wav(seg, idx, wav, &n, &err)) return fail(err);
            }
            if (!ps.save(out, &err)) return fail(err);
        } else {
            // default: shorter/longer samples rebuild the container index
            if (silence) {
                const ipsnd::Sample* sp = ps.find(seg, idx);
                if (!sp) return fail("sample not found");
                std::vector<uint8_t> zeros(sp->size, 0);
                ps.over[{seg, idx}] = zeros;
                n = zeros.size();
            } else {
                if (!opt(argc, argv, "--wav", &wav)) {
                    usage(argv[0]);
                    return 2;
                }
                if (force_relayout) {
                    if (!ps.replace_wav_relayout(seg, idx, wav, &n, &err)) return fail(err);
                } else {
                    bool rebuilt = false;
                    if (!ps.replace_wav_auto(seg, idx, wav, &n, &rebuilt, &err)) return fail(err);
                    if (!rebuilt) {  // identical size: plain in-place write
                        if (!ps.save(out, &err)) return fail(err);
                        ipsnd::Pspsnd back0;
                        std::string e0;
                        if (!back0.load(out, &e0)) return fail("written file does not re-parse: " + e0);
                        ipsnd::Report r0 = back0.check();
                        std::printf("wrote %s  %zu bytes (in place)  check: sections %zu samples %zu problems %zu\n",
                                    out.c_str(), n, r0.sections, r0.samples, r0.problems.size());
                        return r0.ok() ? 0 : 3;
                    }
                }
            }
            do_rebuild = true;
        }
        if (do_rebuild) {
            std::vector<uint8_t> nb;
            if (!ps.rebuild(&nb, &err)) return fail(err);
            std::FILE* f = std::fopen(out.c_str(), "wb");
            if (!f) return fail("cannot write " + out);
            std::fwrite(nb.data(), 1, nb.size(), f);
            std::fclose(f);
        }
        ipsnd::Pspsnd back;
        std::string e2;
        if (!back.load(out, &e2)) return fail("written file does not re-parse: " + e2);
        ipsnd::Report r = back.check();
        std::printf("wrote %s  %zu bytes  check: sections %zu samples %zu problems %zu\n", out.c_str(), n,
                    r.sections, r.samples, r.problems.size());
        return r.ok() ? 0 : 3;
    }

    if (cmd == "rebuild") {
        std::string out;
        if (!opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        std::vector<uint8_t> nb;
        if (!ps.rebuild(&nb, &err)) return fail(err);
        std::FILE* f = std::fopen(out.c_str(), "wb");
        if (!f) return fail("cannot write " + out);
        std::fwrite(nb.data(), 1, nb.size(), f);
        std::fclose(f);
        ipsnd::Pspsnd back;
        std::string e2;
        if (!back.load(out, &e2)) return fail("written file does not re-parse: " + e2);
        ipsnd::Report r = back.check();
        std::printf("wrote %s  %zu bytes  check: sections %zu samples %zu problems %zu\n", out.c_str(),
                    nb.size(), r.sections, r.samples, r.problems.size());
        return r.ok() ? 0 : 3;
    }

    if (cmd == "vag") {
        int seg = -1, idx = -1;
        std::string out;
        if (!opt_int(argc, argv, "--seg", &seg) || !opt_int(argc, argv, "--idx", &idx) ||
            !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        const ipsnd::Sample* s = ps.find(seg, idx);
        if (!s) return fail("sample not found");
        auto raw = ps.frames(*s);
        auto blob = ipsnd::Pspsnd::wrap_vagp(raw.data(), raw.size(), s->rate,
                                             "seg" + std::to_string(seg) + "_" + std::to_string(idx));
        FILE* f = std::fopen(out.c_str(), "wb");
        if (!f) return fail("cannot write " + out);
        std::fwrite(blob.data(), 1, blob.size(), f);
        std::fclose(f);
        std::printf("wrote %s  %zu bytes  %u Hz  frames=%zu\n", out.c_str(), blob.size(), s->rate,
                    raw.size() / 16);
        return 0;
    }

    if (cmd == "unwrap") {
        std::string in, out;
        if (!opt(argc, argv, "-i", &in) && argc > 3) in = argv[3];
        if (!opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        (void)in;
        return fail("unwrap: use --i/--o (not implemented in this build)");
    }

    usage(argv[0]);
    return 2;
}
