// PSPBGM container tests.  Run with a retail PSPBGM.BIN:
//
//   bgm_test.exe "<path to PSPBGM.BIN>"
//
// Without an argument the synthetic checks still run.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "../src/bgm.hpp"
#include "../src/notes.hpp"
#include "../src/pspsnd.hpp"

using ipsaudio::Psbgm;
using ipsaudio::Notes;

namespace {

int g_fail = 0;
int g_checks = 0;

void check(bool cond, const char* what) {
    ++g_checks;
    if (!cond) {
        ++g_fail;
        std::printf("  FAIL %s\n", what);
    }
}

void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    b[at + 0] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
    b[at + 2] = static_cast<std::uint8_t>(v >> 16);
    b[at + 3] = static_cast<std::uint8_t>(v >> 24);
}

// Minimal ATRAC3+ RIFF: fmt (52 B), fact, smpl, tiny data.
std::vector<std::uint8_t> make_at3(std::uint32_t samples, std::uint32_t bias,
                                  std::uint32_t loop_start, std::uint32_t loop_end,
                                  std::size_t data_bytes, bool with_smpl = true) {
    const std::size_t smpl_len = with_smpl ? 60 : 0;
    const std::size_t body = 4 + (8 + 52) + (8 + 8) + (with_smpl ? 8 + smpl_len : 0) + 8 +
                             data_bytes;
    std::vector<std::uint8_t> b(8 + body, 0);
    std::memcpy(b.data(), "RIFF", 4);
    put32(b, 4, static_cast<std::uint32_t>(b.size() - 8));
    std::memcpy(b.data() + 8, "WAVE", 4);
    std::size_t p = 12;
    std::memcpy(b.data() + p, "fmt ", 4);
    put32(b, p + 4, 52);
    const std::size_t f = p + 8;
    b[f + 0] = 0xFE;  // 0xFFFE
    b[f + 1] = 0xFF;
    b[f + 2] = 2;  // channels
    put32(b, f + 4, 44100);
    put32(b, f + 8, 16021);
    b[f + 12] = 744 & 0xFF;
    b[f + 13] = 744 >> 8;
    b[f + 14] = 0;
    b[f + 15] = 0;
    b[f + 16] = 34;  // cbSize
    const std::uint8_t guid[16] = {0xBF, 0xAA, 0x23, 0xE9, 0x58, 0xCB, 0x71, 0x44,
                                   0xA1, 0x19, 0xFF, 0xFA, 0x01, 0xE4, 0xCE, 0x62};
    std::memcpy(b.data() + f + 24, guid, 16);
    p = f + 52;
    std::memcpy(b.data() + p, "fact", 4);
    put32(b, p + 4, 8);
    put32(b, p + 8, samples);
    put32(b, p + 12, bias);
    p += 16;
    if (with_smpl) {
        std::memcpy(b.data() + p, "smpl", 4);
        put32(b, p + 4, 60);
        const std::size_t s = p + 8;
        put32(b, s + 8, 22676);
        put32(b, s + 12, 60);
        put32(b, s + 28, 1);
        put32(b, s + 32, 24);
        put32(b, s + 36 + 0, 0);
        put32(b, s + 36 + 4, 0);
        put32(b, s + 36 + 8, loop_start);
        put32(b, s + 36 + 12, loop_end);
        put32(b, s + 36 + 16, 0);
        put32(b, s + 36 + 20, 0);
        p += 68;
    }
    std::memcpy(b.data() + p, "data", 4);
    put32(b, p + 4, static_cast<std::uint32_t>(data_bytes));
    return b;
}

}  // namespace

int main(int argc, char** argv) {
    std::printf("IndexPSP audio - BGM tests\n");

    // Synthetic container: two tracks, the second without smpl.
    {
        Psbgm b;
        const std::vector<std::uint8_t> t0 = make_at3(100000, 0, 0, 99999, 744 * 2);
        const std::vector<std::uint8_t> t1 = make_at3(5000, 2048, 0, 0, 744, false);
        const std::size_t n = 2;
        std::size_t pos = 0x14 + 4 * (n + 1);
        pos = (pos + 2047) / 2048 * 2048;
        std::vector<std::size_t> off(n, 0), cap(n, 0);
        for (std::size_t i = 0; i < n; ++i) {
            const auto& img = i == 0 ? t0 : t1;
            off[i] = pos;
            cap[i] = (img.size() + 15) / 16 * 16;
            pos = (pos + cap[i] + 2047) / 2048 * 2048;
        }
        std::vector<std::uint8_t> blob(pos, 0);
        put32(blob, 0, static_cast<std::uint32_t>(n));
        put32(blob, 4, 2048);
        put32(blob, 8, 16);
        put32(blob, 12, 18);
        put32(blob, 16, 0x3FFFF);
        for (std::size_t i = 0; i < n; ++i) {
            put32(blob, 0x14 + 4 * i,
                  static_cast<std::uint32_t>((off[i] / 2048) << 18 | (cap[i] / 16)));
            const auto& img = i == 0 ? t0 : t1;
            std::memcpy(blob.data() + off[i], img.data(), img.size());
        }
        std::string err;
        check(b.load_memory(blob, &err), "synthetic: load");
        check(b.count() == 2, "synthetic: track count");
        check(b.check().empty(), "synthetic: check clean");
        check(b.tracks()[0].atrac3plus && b.tracks()[0].has_smpl, "synthetic: fmt/smpl parsed");
        check(b.tracks()[0].loop_start == 0 && b.tracks()[0].loop_end == 99999,
              "synthetic: loop values");
        check(!b.tracks()[1].has_smpl, "synthetic: second track has no smpl");
        // Rebuild must be byte identical for an untouched container.
        check(b.rebuild() == blob, "synthetic: rebuild is byte identical");
        // Same-value loop edit must also stay byte identical.
        check(b.set_loop(0, b.tracks()[0].music_loop_start(), b.tracks()[0].music_loop_end(),
                         &err),
              "synthetic: set_loop same values");
        check(b.rebuild() == blob, "synthetic: same-value loop keeps file identical");
        check(b.set_loop(0, 500, 99999, &err), "synthetic: set_loop new values");
        check(b.set_loop(1, 100, 4000, &err), "synthetic: set_loop adds smpl to smpl-less track");
        check(b.tracks()[1].has_smpl, "synthetic: smpl chunk added by set_loop");
        check(b.tracks()[1].music_loop_start() == 100 && b.tracks()[1].music_loop_end() == 4000,
              "synthetic: added loop values visible");
        check(b.set_loop(0, 900, 800, &err) == false, "synthetic: set_loop rejects start > end");
        check(b.set_loop(0, 0, 200000, &err) == false, "synthetic: set_loop rejects end >= total");
        const std::vector<std::uint8_t> after = b.rebuild();
        Psbgm b2;
        check(b2.load_memory(after, &err), "synthetic: reload rebuilt");
        check(b2.tracks()[0].music_loop_start() == 500, "synthetic: loop start persisted");
        check(b2.tracks()[0].music_loop_end() == 99999, "synthetic: loop end persisted");
        check(b2.tracks()[1].has_smpl && b2.tracks()[1].music_loop_start() == 100 &&
                  b2.tracks()[1].music_loop_end() == 4000,
              "synthetic: added smpl survives rebuild");
        // Replacing track 1 with track 0's image must keep the container valid.
        check(b2.replace_bytes(1, t0, &err), "synthetic: replace track");
        check(b2.pending() == 1, "synthetic: pending count");
        const std::vector<std::uint8_t> after2 = b2.rebuild();
        Psbgm b3;
        check(b3.load_memory(after2, &err), "synthetic: reload after replace");
        check(b3.tracks()[1].size == t0.size(), "synthetic: replaced size");
        check(b3.check().empty(), "synthetic: check clean after replace");
        check(b2.replace_bytes(0, std::vector<std::uint8_t>(12, 0), &err) == false,
              "synthetic: replace rejects non-RIFF");
    }

    // Notes round-trip (no container needed).
    {
        const std::string base = "t_notes_probe.bin";
        std::remove((base + ".notes.txt").c_str());
        ipsaudio::Notes n;
        check(n.load(base), "notes: load missing sidecar is fine");
        check(n.get("pspsnd", 5, 1).empty(), "notes: empty by default");
        n.set("pspsnd", 5, 1, ipsaudio::utf8_to_wide("标题 音乐\t含制表符"));
        n.set("bgm", 15, -1, ipsaudio::utf8_to_wide("loop body"));
        std::string err;
        check(n.save(base, &err), "notes: save");
        ipsaudio::Notes n2;
        check(n2.load(base), "notes: reload");
        check(n2.get("pspsnd", 5, 1) == ipsaudio::utf8_to_wide("标题 音乐\t含制表符"),
              "notes: tab preserved");
        check(n2.get("bgm", 15, -1) == ipsaudio::utf8_to_wide("loop body"), "notes: bgm entry");
        n2.set("pspsnd", 5, 1, L"");
        check(n2.get("pspsnd", 5, 1).empty(), "notes: erase by empty text");
        check(n2.save(base, &err), "notes: save after erase");
        std::remove((base + ".notes.txt").c_str());
    }

    if (argc < 2) {
        std::printf("  (skip real-file test: pass PSPBGM.BIN as argv[1])\n");
        std::printf("%s: %d checks, %d failed\n", g_fail ? "FAILED" : "OK", g_checks, g_fail);
        return g_fail ? 1 : 0;
    }

    // Real container.
    {
        Psbgm b;
        std::string err;
        check(b.load(argv[1], &err), "real: load");
        check(b.count() == 40, "real: 40 tracks");
        const std::string bad = b.check();
        if (!bad.empty()) std::printf("%s", bad.c_str());
        check(bad.empty(), "real: check clean");
        check(b.tracks()[15].atrac3plus, "real: track 15 is ATRAC3plus");
        check(b.tracks()[15].rate == 44100, "real: 44.1 kHz");
        check(b.tracks()[15].block_align == 744, "real: block align 744");
        check(b.tracks()[15].total_samples == 442986, "real: track 15 total samples");
        check(b.tracks()[15].bias == 3608, "real: track 15 bias");
        check(b.tracks()[15].music_loop_start() == 26473, "real: track 15 loop start");
        check(b.tracks()[15].music_loop_end() == 202871, "real: track 15 loop end");
        check(!b.tracks()[11].has_smpl, "real: track 11 plays once");
        // Byte-identical rebuild of the retail file.
        const std::vector<std::uint8_t> rebuilt = b.rebuild();
        check(rebuilt == b.bytes(), "real: rebuild is byte identical");
        // Loop edit then compare every other byte.
        check(b.set_loop(15, 30000, 180000, &err), "real: set_loop");
        const std::vector<std::uint8_t> edited = b.rebuild();
        std::size_t diff = 0, first = 0;
        for (std::size_t i = 0; i < edited.size() && i < b.bytes().size(); ++i) {
            if (edited[i] != b.bytes()[i]) {
                if (diff == 0) first = i;
                ++diff;
            }
        }
        check(edited.size() == b.bytes().size(), "real: loop edit keeps size");
        // Only the loop start/end fields may move; bytes that happen to be equal
        // in both values simply do not show up as differences.
        const std::size_t loop_field =
            b.tracks()[15].off + static_cast<std::size_t>(b.tracks()[15].smpl_off) + 36 + 8;
        check(diff >= 2 && diff <= 8, "real: loop edit touches the two loop fields");
        check(first >= loop_field && first < loop_field + 8, "real: loop edit only inside smpl");
        // Extract / replace round-trip on a small track.
        Psbgm c;
        check(c.load(argv[1], &err), "real: reload for replace");
        const std::vector<std::uint8_t> img11 = c.track_image(11);
        check(!img11.empty(), "real: extract image");
        check(c.replace_bytes(11, img11, &err), "real: replace with its own image");
        check(c.rebuild() == c.bytes(), "real: identity replace keeps file identical");
        check(c.replace_bytes(11, c.track_image(12), &err), "real: replace with another track");
        const std::vector<std::uint8_t> mixed = c.rebuild();
        Psbgm d;
        check(d.load_memory(mixed, &err), "real: reload mixed container");
        check(d.check().empty(), "real: mixed container check clean");
        check(d.tracks()[11].size == c.track_image(12).size(), "real: mixed size applied");
        check(d.tracks()[12].size == c.track_image(12).size(), "real: neighbour untouched");
    }

    // WAV export: the extracted AT3 must be cleaned up (wide/UTF-8 paths!) unless
    // the caller asks to keep it (keep_at3).  Needs an at3dec binary: the test
    // target does not embed the decoder resource.
    {
        namespace fs = std::filesystem;
        std::string dec_path;
        for (const char* cand : {"tools/at3dec.exe", "build/ipsaudio_at3dec.exe", "at3dec.exe"}) {
            std::error_code ec0;
            if (fs::exists(fs::u8path(cand), ec0)) {
                dec_path = cand;
                break;
            }
        }
        if (dec_path.empty()) {
            std::printf("  (skip decode/keep_at3 checks: no at3dec.exe found)\n");
        } else {
            Psbgm::Decoder dec;
            dec.path = dec_path;
            dec.kind = Psbgm::DecoderKind::Embedded;
            // A non-ASCII directory is the case where std::remove() used to fail
            // and leave "*.wav.src.at3" behind.
            const std::string dir = "build/tmp/bgm_test_音效解包";
            std::error_code ec;
            fs::create_directories(fs::u8path(dir), ec);
            Psbgm b;
            std::string err;
            check(b.load(argv[1], &err), "decode: load container");

            // 1) keep_at3: the AT3 is written next to the WAV and kept.
            const std::string wav1 = dir + "/测试_keep.wav";
            const std::string at3 = dir + "/测试_keep.at3";
            fs::remove(fs::u8path(wav1), ec);
            fs::remove(fs::u8path(at3), ec);
            bool ok1 = b.decode_wav(15, dec, wav1, &err, &at3);
            if (!ok1) std::printf("    err1: %s\n", err.c_str());
            check(ok1, "decode: wav + keep_at3");
            check(fs::exists(fs::u8path(wav1), ec) && fs::file_size(fs::u8path(wav1), ec) > 44,
                  "decode: wav written");
            check(fs::exists(fs::u8path(at3), ec) && fs::file_size(fs::u8path(at3), ec) > 100,
                  "decode: AT3 kept");
            check(!fs::exists(fs::u8path(wav1 + ".src.at3"), ec),
                  "decode: no temp AT3 next to wav");

            // 2) default (keep_at3 == nullptr): the temp AT3 must be removed.
            const std::string wav2 = dir + "/测试_temp.wav";
            fs::remove(fs::u8path(wav2), ec);
            bool ok2 = b.decode_wav(15, dec, wav2, &err);
            if (!ok2) std::printf("    err2: %s\n", err.c_str());
            check(ok2, "decode: wav (temp AT3)");
            check(fs::exists(fs::u8path(wav2), ec), "decode: temp wav written");
            check(!fs::exists(fs::u8path(wav2 + ".src.at3"), ec),
                  "decode: temporary AT3 removed (UTF-8 path)");

            // 3) looped export: keep_at3 is honoured and the loop temp is removed.
            const std::string wav3 = dir + "/测试_loop.wav";
            const std::string at3b = dir + "/测试_loop.at3";
            fs::remove(fs::u8path(wav3), ec);
            fs::remove(fs::u8path(at3b), ec);
            // loops = 2 so the spliced body carries two loop passes and is
            // measurably longer than the plain decode (loops = 1 equals the
            // original body length and would make the size check meaningless).
            bool ok3 = b.decode_wav_looped(15, dec, wav3, 2, &err, &at3b);
            if (!ok3) std::printf("    err3: %s\n", err.c_str());
            check(ok3, "decode: looped + keep_at3");
            check(fs::exists(fs::u8path(at3b), ec), "decode: looped AT3 kept");
            check(!fs::exists(fs::u8path(wav3 + ".loop.tmp.wav"), ec),
                  "decode: loop temp wav removed");
            check(fs::file_size(fs::u8path(wav3), ec) > fs::file_size(fs::u8path(wav1), ec),
                  "decode: looped wav is longer");
        }
    }

    std::printf("%s: %d checks, %d failed\n", g_fail ? "FAILED" : "OK", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
