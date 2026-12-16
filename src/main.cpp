// IndexPSPAudioEditor - command line front end (pure C++17).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "audio_other.hpp"
#include "bgm.hpp"
#include "embedded.hpp"
#include "log.hpp"
#include "notes.hpp"
#include "pspsnd.hpp"
#include "snd_names.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

void usage(const char* prog) {
    std::printf(
        "IndexPSPAudioEditor (C++ build)\n"
        "usage: %s <file> <command> [options]\n"
        "PSPSND commands:\n"
        "  check                            structural report (JSON)\n"
        "  list [--seg N]                   list sections / samples\n"
        "  dump --seg N --idx N -o OUT.wav [--loop N]\n"
        "                                   export a sample as WAV (--loop repeats the loop)\n"
        "  repl --seg N --idx N (--wav IN.wav | --silence) [--keep-rate] [--rate R] [-o OUT.BIN]\n"
        "                                   replace sample; rebuilds the index when the\n"
        "                                   new data differs in length (--same = in place,\n"
        "                                   --relayout = always rebuild).  --rate R resamples\n"
        "                                   to R Hz and stores R in the PPVA entry; given\n"
        "                                   without --wav/--silence it only changes the rate\n"
        "                                   of the existing audio (4000..96000)\n"
        "  rebuild -o OUT.BIN               canonical relayout of the whole file\n"
        "  vag  --seg N --idx N -o OUT.vag  wrap sample as VAGp\n"
        "  unwrap IN.vag -o OUT.raw         strip VAGp header\n"
        "  diag                             print what the loader saw (also appended to the log)\n"
        "  sndnames [--q TERM] [--bgm] [--limit N]\n"
        "                                   DAT12 cue names (name <-> section/sample)\n"
        "\nPSPBGM commands:\n"
        "  bgmcheck                         structural report of all tracks\n"
        "  bgmlist [--json]                 track table (rate, length, loop points)\n"
        "  bgmextract --idx N -o OUT.at3    export the track's RIFF/WAVE image\n"
        "  bgmwav --idx N -o OUT.wav [--decoder PATH] [--loop N]\n"
        "                                   (--loop repeats the loop body N times)\n"
        "                                   decode a track to WAV (built-in decoder)\n"
        "  bgmloop --idx N --start S --end E -o OUT.BIN\n"
        "                                   set loop points (music samples, 0 based)\n"
        "  bgmreplace --idx N --at3 IN.at3 -o OUT.BIN\n"
        "  bgmreplace --idx N --wav IN.wav [--loop S E] [--at3tool PATH] -o OUT.BIN\n"
        "  bgmencode --wav IN.wav [--rate R] [--loop S E] [--at3tool PATH] -o OUT.at3\n"
        "  other-list <file|folder> [--json]\n"
        "  other-wav <file> -o OUT.wav [--decoder PATH]\n"
        "                                   replace a track with an at3tool output\n"
        "  bgmrebuild -o OUT.BIN            rewrite the container unchanged\n"
        "\nShared:\n"
        "  info                             show what the file was detected as\n"
        "  notes                            list stored labels\n"
        "  note-set <pspsnd A [B] | bgm A> <text>\n"
        "  note-get <pspsnd A [B] | bgm A>\n"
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

// Reads "--loop S E" (two integers after one switch).
bool opt_pair(int argc, char** argv, const char* name, int* a, int* b) {
    for (int i = 2; i + 2 < argc; ++i) {
        if (name == std::string(argv[i])) {
            *a = std::atoi(argv[i + 1]);
            *b = std::atoi(argv[i + 2]);
            return true;
        }
    }
    return false;
}

std::string dir_of(const std::string& path) {
    const std::size_t k = path.find_last_of("\\/");
    return k == std::string::npos ? std::string(".") : path.substr(0, k);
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

bool write_all(const std::string& path, const std::vector<std::uint8_t>& data) {
#ifdef _WIN32
    std::wstring w = ipsaudio::utf8_to_wide(path);
    FILE* f = _wfopen(w.c_str(), L"wb");
#else
    FILE* f = std::fopen(path.c_str(), "wb");
#endif
    if (!f) return false;
    const bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    std::fclose(f);
    return ok;
}

// Reads the first bytes of a file to decide which container it is.
enum class Kind { Unknown, Pspsnd, Psbgm };

Kind sniff(const std::string& path) {
    std::vector<std::uint8_t> head(0x2000, 0);
    std::size_t got = 0;
#ifdef _WIN32
    std::wstring w = ipsaudio::utf8_to_wide(path);
    FILE* f = _wfopen(w.c_str(), L"rb");
    if (!f) {
        const int n = MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0);
        if (n > 0) {
            w.assign(static_cast<std::size_t>(n), L'\0');
            MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &w[0], n);
            f = _wfopen(w.c_str(), L"rb");
        }
    }
#else
    FILE* f = std::fopen(path.c_str(), "rb");
#endif
    if (!f) return Kind::Unknown;
    got = std::fread(head.data(), 1, head.size(), f);
    std::fclose(f);
    head.resize(got);
    if (ipsaudio::Psbgm::looks_like(head.data(), head.size())) return Kind::Psbgm;
    if (got >= 0x18) {
        const std::uint32_t chunk = head[4] | (head[5] << 8) | (head[6] << 16) | (head[7] << 24u);
        if (chunk == 2048 || got >= 0x14) return Kind::Pspsnd;
    }
    return Kind::Unknown;
}


int run_bgm(const std::string& file, const std::string& cmd, int argc, char** argv) {
    ipsaudio::Psbgm bgm;
    std::string err;
    if (!bgm.load(file, &err)) return fail(err);

    if (cmd == "info") {
        std::printf("file      %s\nkind      PSPBGM container\nsize      %zu bytes\ntracks    %zu\n",
                    file.c_str(), bgm.bytes().size(), bgm.count());
        return 0;
    }

    if (cmd == "bgmcheck") {
        const std::string rep = bgm.check();
        std::printf("%s", rep.empty() ? "ok\n" : rep.c_str());
        return rep.empty() ? 0 : 3;
    }

    if (cmd == "bgmlist") {
        const bool json = has(argc, argv, "--json");
        if (json) std::printf("[\n");
        for (const auto& t : bgm.tracks()) {
            const std::wstring note = ipsaudio::Notes().get("bgm", t.index);
            (void)note;
            if (json) {
                std::printf(
                    "%s  {\"index\":%d,\"off\":%zu,\"cap\":%zu,\"size\":%zu,\"rate\":%u,"
                    "\"samples\":%u,\"bias\":%u,\"has_loop\":%s,\"loop_start\":%u,"
                    "\"loop_end\":%u,\"duration\":%.3f}",
                    t.index ? "," : "", t.index, t.off, t.cap, t.size, t.rate, t.total_samples,
                    t.bias, t.has_smpl ? "true" : "false", t.music_loop_start(),
                    t.music_loop_end(), t.duration());
            } else {
                std::printf("track %-2d @0x%-8zX %6zu B  %5u Hz  %7.3fs", t.index, t.off, t.size,
                            t.rate, t.duration());
                if (t.has_smpl) {
                    std::printf("  loop %u..%u (%.3fs intro, %.3fs body)", t.music_loop_start(),
                                t.music_loop_end(), t.intro_seconds(), t.loop_seconds());
                } else {
                    std::printf("  (no loop)");
                }
                std::printf("\n");
            }
        }
        if (json) std::printf("]\n");
        return 0;
    }

    if (cmd == "bgmextract" || cmd == "bgmwav") {
        int idx = -1, loops = 0;
        std::string out;
        opt_int(argc, argv, "--loop", &loops);
        if (!opt_int(argc, argv, "--idx", &idx) || !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        if (cmd == "bgmextract") {
            if (!bgm.extract(idx, out, &err)) return fail(err);
            const ipsaudio::BgmTrack* t = bgm.track(idx);
            std::printf("wrote %s  %zu bytes  %u Hz%s\n", out.c_str(), t->size, t->rate,
                        t->atrac3plus ? "  ATRAC3plus" : "");
            return 0;
        }
        std::string ff;
        if (!opt(argc, argv, "--decoder", &ff) && !opt(argc, argv, "--ffmpeg", &ff)) {
            std::string exe = argc ? argv[0] : "indexpspaudio";
            const std::size_t p = exe.find_last_of("\\/");
            exe = p == std::string::npos ? std::string(".") : exe.substr(0, p);
            ipsaudio::Psbgm::Decoder dec;
        {
            std::string e2;
            const std::wstring p2 = ipsaudio::extract_embedded_decoder(ipsaudio::utf8_to_wide(exe), &e2);
            if (!p2.empty()) {
                dec.path = ipsaudio::wide_to_utf8(p2);
                dec.kind = ipsaudio::Psbgm::DecoderKind::Embedded;
            }
        }
        if (!dec.ok()) dec = ipsaudio::Psbgm::find_decoder(exe, std::string());
            if (!dec.ok()) {
                return fail("no ATRAC3+ decoder found (pass --decoder PATH to ffmpeg.exe or at3tool.exe)");
            }
            if (!(loops > 0 ? bgm.decode_wav_looped(idx, dec, out, loops, &err)
                            : bgm.decode_wav(idx, dec, out, &err)))
                return fail(err);
            std::printf("wrote %s (decoded with %s)%s\n", out.c_str(), dec.path.c_str(),
                        loops > 0 ? "  loop repeated" : "");
            return 0;
        }
        if (ff.empty()) return fail("--decoder needs a path");
        ipsaudio::Psbgm::Decoder dec;
        if (!ff.empty()) {
            dec.path = ff;
            dec.kind = ipsaudio::Psbgm::kind_of(ff);
        } else {
            std::string e2;
            const std::wstring p2 = ipsaudio::extract_embedded_decoder(std::wstring(), &e2);
            if (!p2.empty()) {
                dec.path = ipsaudio::wide_to_utf8(p2);
                dec.kind = ipsaudio::Psbgm::DecoderKind::Embedded;
            }
        }
        if (!dec.ok()) dec = ipsaudio::Psbgm::find_decoder(std::string(), ff);
        if (!dec.ok()) return fail("cannot use the given decoder");
        if (!bgm.decode_wav(idx, dec, out, &err)) return fail(err);
        std::printf("wrote %s (decoded with %s)\n", out.c_str(), dec.path.c_str());
        return 0;
    }

    if (cmd == "bgmloop") {
        int idx = -1, start = -1, end = -1;
        std::string out;
        if (!opt_int(argc, argv, "--idx", &idx) || !opt_int(argc, argv, "--start", &start) ||
            !opt_int(argc, argv, "--end", &end) || !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        if (!bgm.set_loop(idx, static_cast<std::uint32_t>(start), static_cast<std::uint32_t>(end),
                          &err))
            return fail(err);
        if (!bgm.commit(out, &err)) return fail(err);
        const ipsaudio::BgmTrack* t = bgm.track(idx);
        std::printf("wrote %s  loop %u..%u (%.3fs intro, %.3fs body)\n", out.c_str(),
                    t->music_loop_start(), t->music_loop_end(), t->intro_seconds(),
                    t->loop_seconds());
        return 0;
    }

    if (cmd == "bgmreplace") {
        int idx = -1, ls = -1, le = -1;
        std::string at3, out, wav, at3tool;
        const bool has_wav = opt(argc, argv, "--wav", &wav);
        if (!opt_int(argc, argv, "--idx", &idx) || !opt(argc, argv, "-o", &out) ||
            (!has_wav && !opt(argc, argv, "--at3", &at3))) {
            usage(argv[0]);
            return 2;
        }
        if (has_wav) {
            opt_pair(argc, argv, "--loop", &ls, &le);
            if (!opt(argc, argv, "--at3tool", &at3tool)) {
                const ipsaudio::Psbgm::Decoder d = ipsaudio::Psbgm::find_encoder(dir_of(file), "");
                at3tool = d.ok() ? d.path : std::string();
            }
            if (at3tool.empty()) return fail("at3tool.exe not found (pass --at3tool PATH)");
            if (!bgm.replace_from_wav(idx, wav, at3tool, ls, le, &err)) return fail(err);
            if (!bgm.commit(out, &err)) return fail(err);
            const ipsaudio::BgmTrack* t2 = bgm.track(idx);
            std::printf("wrote %s  track %d <- %s (encoded)  %zu bytes  loop %u..%u\n", out.c_str(),
                        idx, wav.c_str(), t2 ? t2->size : 0,
                        t2 ? t2->music_loop_start() : 0, t2 ? t2->music_loop_end() : 0);
            return 0;
        }
        if (!bgm.replace(idx, at3, &err)) return fail(err);
        if (!bgm.commit(out, &err)) return fail(err);
        std::printf("wrote %s  track %d <- %s  %zu bytes\n", out.c_str(), idx, at3.c_str(),
                    bgm.track(idx)->size);
        return 0;
    }

    if (cmd == "bgmencode") {
        std::string wav, out, at3tool;
        int rate = 44100, ls = -1, le = -1;
        if (!opt(argc, argv, "--wav", &wav) || !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        opt_int(argc, argv, "--rate", &rate);
        opt_pair(argc, argv, "--loop", &ls, &le);
        if (!opt(argc, argv, "--at3tool", &at3tool)) {
            const ipsaudio::Psbgm::Decoder d = ipsaudio::Psbgm::find_encoder(dir_of(file), "");
            at3tool = d.ok() ? d.path : std::string();
        }
        if (at3tool.empty()) return fail("at3tool.exe not found (pass --at3tool PATH)");
        const std::string tmp = out + ".tmp.wav";
        std::uint32_t frames = 0;
        if (!ipsaudio::Psbgm::wav_to_at3_input(wav, static_cast<std::uint32_t>(rate), tmp, &frames,
                                               &err))
            return fail(err);
        std::uint32_t total = 0;
        if (!ipsaudio::Psbgm::encode_at3(at3tool, tmp, out, ls, le, &total, &err)) return fail(err);
        std::printf("wrote %s  frames %u  fact[0] %u  loop %d..%d\n", out.c_str(), frames, total,
                    ls, le);
        return 0;
    }

    if (cmd == "bgmappend") {
        std::string wav, out, at3tool;
        int rate = 44100, ls = -1, le = -1;
        if (!opt(argc, argv, "--wav", &wav) || !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        opt_int(argc, argv, "--rate", &rate);
        opt_pair(argc, argv, "--loop", &ls, &le);
        if (!opt(argc, argv, "--at3tool", &at3tool)) {
            const ipsaudio::Psbgm::Decoder d = ipsaudio::Psbgm::find_encoder(dir_of(file), "");
            at3tool = d.ok() ? d.path : std::string();
        }
        if (at3tool.empty()) return fail("at3tool.exe not found (pass --at3tool PATH)");
        const std::size_t before = bgm.count();
        if (!bgm.append_track(wav, static_cast<std::uint32_t>(rate), ls, le, at3tool, &err))
            return fail(err);
        if (!bgm.commit(out, &err)) return fail(err);
        std::printf("wrote %s  tracks %zu -> %zu  (new track %zu)\n", out.c_str(), before,
                    bgm.count(), bgm.count() - 1);
        return 0;
    }

    if (cmd == "bgmrebuild") {
        std::string out;
        if (!opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        const std::vector<std::uint8_t> nb = bgm.rebuild();
        if (nb.empty()) return fail("nothing to write");
        if (!write_all(out, nb)) return fail("cannot write " + out);
        std::printf("wrote %s  %zu bytes  tracks %zu\n", out.c_str(), nb.size(), bgm.count());
        return 0;
    }

    usage(argv[0]);
    return 2;
}

}  // namespace

#ifdef _WIN32
// Console output is ANSI; our strings are UTF-8 -> convert so CJK paths print.
static std::string to_console(const std::string& utf8) {
    if (utf8.empty()) return utf8;
    const int wn = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    if (wn <= 0) return utf8;  // not UTF-8: already ANSI, print as-is
    if (wn <= 0) return utf8;
    std::wstring w((size_t)wn, L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &w[0], wn);
    const int an = ::WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (an <= 0) return utf8;
    std::string a((size_t)an, '\0');
    ::WideCharToMultiByte(CP_ACP, 0, w.c_str(), (int)w.size(), &a[0], an, nullptr, nullptr);
    return a;
}
#else
static std::string to_console(const std::string& s) { return s; }
#endif

int cmd_sndnames(ipsaudio::Pspsnd& ps, int argc, char** argv) {
    std::string q;
    std::string csv_path;
    bool bgm_only = false;
    opt(argc, argv, "--q", &q);
    opt(argc, argv, "--csv", &csv_path);
    if (has(argc, argv, "--bgm")) bgm_only = true;
    if (bgm_only) {
        for (int t = 0; t < ipsaudio::bgm_name_count(); ++t) {
            const char* nm = ipsaudio::bgm_name_at(t);
            if (!nm || !*nm) continue;
            if (!q.empty() && !ipsaudio::snd_name_contains(nm, q.c_str())) continue;
            std::printf("BGM%-2d %s\n", t, nm);
        }
        return 0;
    }
    // Resolve every DAT10 cue the way the engine does and print cue -> sample.
    // The engine walks the whole PPTN tone list for a cue note, so one cue can hit
    // more than one record (variant pairs) - report every match.
    const int n = ipsaudio::snd_cue_count();
    const ipsaudio::Cue* cues = ipsaudio::snd_cues();
    int resolved = 0, silent = 0, missing = 0;
    FILE* f = nullptr;
    if (!csv_path.empty()) {
        if (fopen_s(&f, csv_path.c_str(), "wb") != 0 || !f) {
            std::fprintf(stderr, "cannot write %s\n", csv_path.c_str());
            return 1;
        }
        std::fprintf(f, "index,name,kind,section,note,record,real_index,rate,bytes,dur,state\n");
    }
    auto csv_row = [&](int i, const ipsaudio::Cue& c, int sec, int record,
                       const ipsaudio::Section* se, const char* state) {
        if (!f) return;
        int real_index = -1;
        const ipsaudio::Sample* sp = nullptr;
        if (se && record >= 0) {
            int k = 0;
            for (const ipsaudio::Sample& z : se->samples) {
                if (z.index == record) { sp = &z; real_index = k; break; }
                ++k;
            }
        }
        std::fprintf(f, "%d,%s,%d,%d,%d,%d,%d,%u,%u,%.3f,%s\n", i, c.name, (int)c.kind,
                     sec, (int)c.note, record, real_index,
                     sp ? sp->rate : 0u, sp ? sp->size : 0u,
                     (sp && sp->rate) ? (double)(sp->size / 16) * 28.0 / (double)sp->rate : 0.0,
                     sp ? "mapped" : state);
    };
    for (int i = 0; i < n; ++i) {
        const ipsaudio::Cue& c = cues[i];
        if (!q.empty() && !ipsaudio::snd_name_contains(c.name, q.c_str())) continue;
        const int sec = (int)c.section_id - 1;
        const ipsaudio::Section* s =
            sec >= 0 && sec < (int)ps.sections.size() ? &ps.sections[sec] : nullptr;
        if (!s) {
            ++missing;
            std::printf("%4d  %-28s -> (unresolved: no-section)\n", i, c.name);
            csv_row(i, c, sec, -1, nullptr, "no-section");
            continue;
        }
        std::vector<int> records;
        if (c.kind == 1) {
            records.push_back((int)c.note);  // voice: the note is the PPVA record number
        } else {
            for (const ipsaudio::SndProgram& pr : s->programs)
                if (pr.note_lo <= c.note && c.note <= pr.note_hi) records.push_back((int)pr.record);
        }
        if (records.empty()) {
            ++missing;
            std::printf("%4d  %-28s -> (unresolved: note-out-of-range)\n", i, c.name);
            csv_row(i, c, sec, -1, s, "note-out-of-range");
            continue;
        }
        bool any_real = false;
        for (int record : records) {
            const ipsaudio::Sample* hit = nullptr;
            for (const ipsaudio::Sample& sp : s->samples)
                if (sp.index == record) { hit = &sp; break; }
            if (hit) any_real = true;
            std::printf("%4d  %-28s -> section %d record %d%s\n", i, c.name, sec, record,
                        hit ? "" : " (empty-record)");
            csv_row(i, c, sec, record, s, hit ? "mapped" : "empty-record");
        }
        if (any_real) ++resolved; else ++silent;
    }
    std::printf("cues %d  resolved %d  empty %d  unresolved %d\n", n, resolved, silent, missing);
    if (f) {
        std::fclose(f);
        std::printf("csv -> %s\n", csv_path.c_str());
    }
    return 0;
}

int main(int argc, char** argv) {
    ipsaudio::log_init(argc ? argv[0] : "indexpspaudio");
    if (argc < 3) {
        usage(argc ? argv[0] : "indexpspaudio");
        return 2;
    }
    {
        // Allow "file command" as well as "command file" for the read-only verbs.
        const std::string a1 = argv[1];
        const bool a1_is_cmd =
            (a1 == "check" || a1 == "list" || a1 == "dump" || a1 == "repl" || a1 == "vag" ||
             a1 == "rebuild" || a1 == "diag" || a1 == "sndnames" || a1 == "info" || a1 == "bgmcheck" ||
             a1 == "bgmlist" || a1 == "bgmextract" || a1 == "bgmwav" || a1 == "bgmloop" ||
             a1 == "bgmreplace" || a1 == "bgmrebuild" || a1 == "bgmencode" || a1 == "notes" || a1 == "note-set" ||
             a1 == "note-get" || a1 == "other-list" || a1 == "other-wav");
        if (a1_is_cmd && argc > 2) {
            char* t = argv[1];
            argv[1] = argv[2];
            argv[2] = t;
        }
    }
    const std::string file = argv[1];
    const std::string cmd = argv[2];

    if (cmd == "gui") {
        std::fprintf(stderr, "gui: this build has no Win32 GUI (build with the GUI target)\n");
        return 2;
    }

    // Labels work for both container types and do not need the file to parse.
    if (cmd == "notes" || cmd == "note-set" || cmd == "note-get") {
        ipsaudio::Notes notes;
        notes.load(file);
        if (cmd == "notes") {
            std::printf("%zu label(s) in %s\n", notes.size(),
                        ipsaudio::Notes::path_for(file).c_str());
            for (const auto& e : notes.entries()) {
                std::printf("  %s %d", e.kind.c_str(), e.index);
                if (e.sub >= 0) std::printf(" #%d", e.sub);
                std::printf("  %s\n", ipsaudio::wide_to_utf8(e.label).c_str());
            }
            return 0;
        }
        std::string kind;
        int a = -1, b = -1;
        std::string text;
        int first = 3;
        // "note-set <file> [pspsnd|bgm] A [B] <text>"; the kind may be omitted.
        if (first < argc) {
            const std::string maybe = argv[first];
            if (maybe == "pspsnd" || maybe == "bgm") {
                kind = maybe;
                first += 1;
            }
        }
        if (kind.empty()) kind = (sniff(file) == Kind::Psbgm) ? "bgm" : "pspsnd";
        if (first >= argc) {
            usage(argv[0]);
            return 2;
        }
        a = std::atoi(argv[first]);
        int next = first + 1;
        b = -1;
        if (next < argc) {
            char* end = nullptr;
            const long v = std::strtol(argv[next], &end, 10);
            if (end && *end == '\0' && end != argv[next]) {
                b = static_cast<int>(v);
                ++next;
            }
        }
        if (cmd == "note-set") {
            text.clear();
            for (int i = next; i < argc; ++i) {
                if (i > next) text += ' ';
                text += argv[i];
            }
        }
        if (cmd == "note-get") {
            const std::wstring v = notes.get(kind.c_str(), a, b);
            std::printf("%s\n", ipsaudio::wide_to_utf8(v).c_str());
            return 0;
        }
        notes.set(kind.c_str(), a, b, ipsaudio::utf8_to_wide(text));
        std::string err;
        if (!notes.save(file, &err)) return fail(err);
        std::printf("saved %s\n", ipsaudio::Notes::path_for(file).c_str());
        return 0;
    }

    const Kind kind = sniff(file);
    if (cmd == "other-list" || cmd == "other-wav") {
        

// "Other" tab: a folder or a single file of arbitrary audio formats.
        ipsaudio::OtherScan scan;
        std::string err;
        if (!ipsaudio::other_scan(file, &scan, &err)) return fail(err);
        if (cmd == "other-list") {
            if (has(argc, argv, "--json")) {
                std::printf("%s\n", scan.to_json().c_str());
                return 0;
            }
            std::printf("root      %s (%s)\nfiles     %zu (skipped %zu)\n", to_console(scan.root).c_str(),
                        scan.is_dir ? "folder" : "file", scan.entries.size(), scan.skipped.size());
            std::printf("%-28s %-7s %8s %7s %6s %5s %9s\n", "name", "format", "rate", "ch",
                        "bits", "off", "duration");
            for (const auto& e : scan.entries) {
                std::printf("%-28s %-7s %8u %7u %6u %5u %9.3f\n", to_console(e.name).c_str(),
                            e.kind_name.c_str(), e.rate, e.channels, e.bits, e.payload_off,
                            e.duration);
            }
            return 0;
        }
        std::string out;
        if (!opt(argc, argv, "-o", &out)) out.clear();
        if (out.empty()) {
            usage(argv[0]);
            return 2;
        }
        const ipsaudio::OtherEntry* pick = nullptr;
        for (const auto& e : scan.entries) {
            if (e.name == file || e.path == file) pick = &e;
        }
        if (!pick && scan.entries.size() == 1) pick = &scan.entries.front();
        if (!pick) {
            return fail("other-wav needs a single file (this path scanned " +
                        std::to_string(scan.entries.size()) + " entries)");
        }
        if (pick->direct_wav) {
            if (!ipsaudio::other_export(*pick, out, &err)) return fail(err);
            std::printf("copied %s (%s, %u Hz, %u ch) -> %s\n", pick->name.c_str(),
                        pick->kind_name.c_str(), pick->rate, pick->channels, out.c_str());
            return 0;
        }
        std::string decpath;
        if (!opt(argc, argv, "--decoder", &decpath)) decpath.clear();
        ipsaudio::Psbgm::Decoder dec = ipsaudio::Psbgm::find_decoder(dir_of(file), decpath);
        if (!dec.ok()) {
            const std::wstring tmpd = std::wstring();
            (void)tmpd;
            std::string e2;
            const std::wstring wp = ipsaudio::extract_embedded_decoder(std::wstring(), &e2);
            if (!wp.empty()) {
                dec.path = ipsaudio::wide_to_utf8(wp);
                dec.kind = ipsaudio::Psbgm::DecoderKind::Embedded;
            }
        }
        if (!ipsaudio::other_decode(*pick, dec, out, &err)) return fail(err);
        std::printf("decoded %s (%s) -> %s\n", pick->name.c_str(), pick->kind_name.c_str(),
                    out.c_str());
        return 0;
    }
    if (kind == Kind::Psbgm) return run_bgm(file, cmd, argc, argv);
    if (kind == Kind::Unknown) return fail("cannot identify '" + file + "'");

    if (cmd == "info") {
        ipsaudio::Pspsnd probe;
        std::string e;
        const bool ok = probe.load(file, &e);
        std::printf("file      %s\nkind      %s\nsize      %zu bytes\nloaded    %s\n",
                    file.c_str(), probe.raw ? "PSPSND (raw section)" : "PSPSND container",
                    probe.data.size(), ok ? "yes" : ("no: " + e).c_str());
        return 0;
    }

    if (cmd == "diag") {
        std::printf("%s", ipsaudio::diag_report(file).c_str());
        return 0;
    }

    ipsaudio::Pspsnd ps;
    std::string err;
    if (!ps.load(file, &err)) return fail(err);
    ipsaudio::snd_index_build(ps);

    if (cmd == "check") {
        ipsaudio::Report r = ps.check();
        std::printf("%s\n", r.to_json().c_str());
        for (auto& kv : ps.rate_stats())
            std::printf("  rate %u Hz : %zu samples\n", kv.first, kv.second);
        return r.ok() ? 0 : 3;
    }

    if (cmd == "sndnames") return cmd_sndnames(ps, argc, argv);

    if (cmd == "list") {
        int want = -1;
        opt_int(argc, argv, "--seg", &want);
        for (const auto& sec : ps.sections) {
            if (want >= 0 && sec.index != want) continue;
            std::printf("section %d @0x%zX  samples %zu  audio 0x%zX..0x%zX\n", sec.index, sec.start,
                        sec.samples.size(), sec.audio_base,
                        sec.samples.empty()
                            ? sec.audio_base
                            : sec.samples.back().abs_off + sec.samples.back().size);
            for (const auto& s : sec.samples) {
                const double dur = (double)s.size / 16.0 * 28.0 / (s.rate ? s.rate : 1);
                const std::string nm = ipsaudio::snd_sample_label(sec.index, s.index, 3);
                std::printf("  #%-2d off=%-7u rate=%-6u size=%-7u %.2fs  %s\n", s.index, s.off,
                            s.rate, s.size, dur, nm.empty() ? "-" : nm.c_str());
            }
        }
        return 0;
    }

    if (cmd == "dump") {
        int seg = -1, idx = -1, loops = 0;
        std::string out;
        if (!opt_int(argc, argv, "--seg", &seg) || !opt_int(argc, argv, "--idx", &idx) ||
            !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        opt_int(argc, argv, "--loop", &loops);
        std::size_t n = 0;
        if (!(loops > 0 ? ps.extract_wav_looped(seg, idx, out, loops, &n, &err)
                        : ps.extract_wav(seg, idx, out, &n, &err)))
            return fail(err);
        std::printf("wrote %s  %zu samples  %u Hz%s\n", out.c_str(), n, ps.find(seg, idx)->rate,
                    loops > 0 ? "  loop repeated" : "");
        return 0;
    }

    if (cmd == "append") {
        std::string wav, out;
        int seg = 0, rate = 0, ls = -1, le = -1;
        if (!opt_int(argc, argv, "--seg", &seg) || !opt(argc, argv, "--wav", &wav) ||
            !opt(argc, argv, "-o", &out)) {
            usage(argv[0]);
            return 2;
        }
        opt_int(argc, argv, "--rate", &rate);
        opt_pair(argc, argv, "--loop", &ls, &le);
        if (!ps.append_sample(seg, wav, static_cast<std::uint32_t>(rate), ls, le, &err))
            return fail(err);
        std::size_t bytes = 0;
        if (!ps.commit(out, &bytes, &err)) return fail(err);
        std::printf("wrote %s  section %d  new sample  %zu bytes total\n", out.c_str(), seg, bytes);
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
        const bool silence = has(argc, argv, "--silence");
        const bool force_same = has(argc, argv, "--same");
        const bool force_relayout = has(argc, argv, "--relayout");
        const bool keep_rate = has(argc, argv, "--keep-rate");
        int rate_opt = 0;
        const bool has_rate = opt_int(argc, argv, "--rate", &rate_opt);
        if (has_rate && (rate_opt < 4000 || rate_opt > 96000)) {
            usage(argv[0]);
            return 2;
        }
        const bool has_wav = opt(argc, argv, "--wav", &wav);
        bool do_rebuild = false;
        std::size_t n = 0;
        if (force_same) {
            if (silence) {
                if (!ps.replace_silence(seg, idx, &n, &err)) return fail(err);
            } else {
                if (!has_wav) {
                    usage(argv[0]);
                    return 2;
                }
                if (!ps.replace_wav(seg, idx, wav, &n, &err)) return fail(err);
            }
            if (!ps.save(out, &err)) return fail(err);
        } else if (has_rate && !silence && !has_wav && !force_relayout) {
            // Rate-only edit: resample the existing audio to --rate, store that rate in
            // the PPVA entry and leave the audio itself otherwise untouched.
            ipsaudio::StageInfo si;
            if (!ps.stage_rate(seg, idx, (std::uint32_t)rate_opt, &si, &err)) return fail(err);
            n = si.raw_bytes;
            do_rebuild = true;
        } else {
            if (silence) {
                const ipsaudio::Sample* sp = ps.find(seg, idx);
                if (!sp) return fail("sample not found");
                if (has_rate) {
                    // Silence at the requested rate (the duration follows the new rate).
                    std::vector<uint8_t> zeros(sp->size, 0);
                    ps.over[{seg, idx}] = zeros;
                    ipsaudio::StageInfo si;
                    if (!ps.stage_rate(seg, idx, (std::uint32_t)rate_opt, &si, &err))
                        return fail(err);
                    n = si.raw_bytes;
                } else {
                    std::vector<uint8_t> zeros(sp->size, 0);
                    ps.over[{seg, idx}] = zeros;
                    n = zeros.size();
                }
            } else {
                if (!has_wav) {
                    usage(argv[0]);
                    return 2;
                }
                if (keep_rate) {
                    // Encode at the WAV's own rate and store that rate in the PPVA
                    // entry, so a low-rate sample can be upgraded to a higher rate.
                    ipsaudio::StageInfo si;
                    if (!ps.stage_wav(seg, idx, wav, &si, &err, true)) return fail(err);
                    n = si.raw_bytes;
                } else if (has_rate) {
                    // Resample the WAV to --rate and store that rate in the PPVA entry.
                    ipsaudio::StageInfo si;
                    if (!ps.stage_wav(seg, idx, wav, &si, &err, false, (std::uint32_t)rate_opt))
                        return fail(err);
                    n = si.raw_bytes;
                } else if (force_relayout) {
                    if (!ps.replace_wav_relayout(seg, idx, wav, &n, &err)) return fail(err);
                } else {
                    bool rebuilt = false;
                    if (!ps.replace_wav_auto(seg, idx, wav, &n, &rebuilt, &err)) return fail(err);
                    if (!rebuilt) {
                        if (!ps.save(out, &err)) return fail(err);
                        ipsaudio::Pspsnd back0;
                        std::string e0;
                        if (!back0.load(out, &e0))
                            return fail("written file does not re-parse: " + e0);
                        ipsaudio::Report r0 = back0.check();
                        std::printf(
                            "wrote %s  %zu bytes (in place)  check: sections %zu samples %zu "
                            "problems %zu\n",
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
            if (!write_all(out, nb)) return fail("cannot write " + out);
        }
        ipsaudio::Pspsnd back;
        std::string e2;
        if (!back.load(out, &e2)) return fail("written file does not re-parse: " + e2);
        ipsaudio::Report r = back.check();
        std::printf("wrote %s  %zu bytes  check: sections %zu samples %zu problems %zu\n",
                    out.c_str(), n, r.sections, r.samples, r.problems.size());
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
        if (!write_all(out, nb)) return fail("cannot write " + out);
        ipsaudio::Pspsnd back;
        std::string e2;
        if (!back.load(out, &e2)) return fail("written file does not re-parse: " + e2);
        ipsaudio::Report r = back.check();
        std::printf("wrote %s  %zu bytes  check: sections %zu samples %zu problems %zu\n",
                    out.c_str(), nb.size(), r.sections, r.samples, r.problems.size());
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
        const ipsaudio::Sample* s = ps.find(seg, idx);
        if (!s) return fail("sample not found");
        auto raw = ps.frames(*s);
        auto blob = ipsaudio::Pspsnd::wrap_vagp(
            raw.data(), raw.size(), s->rate,
            "seg" + std::to_string(seg) + "_" + std::to_string(idx));
        if (!write_all(out, blob)) return fail("cannot write " + out);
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