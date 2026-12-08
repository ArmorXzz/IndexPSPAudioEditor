// Web UI mode: a local HTTP server plus a small JSON API.  The browser window is
// only the front-end; every format operation still goes through the C++ core.
#include <winsock2.h>
#include <ws2tcpip.h>

#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "bgm.hpp"
#include "embedded.hpp"
#include "i18n.hpp"
#include "http_server.hpp"
#include "log.hpp"
#include "marks.hpp"
#include "notes.hpp"
#include "pspsnd.hpp"
#include "snd_names.hpp"
#include "audio_other.hpp"
#include "webui_assets.hpp"
#include "webui.hpp"

namespace ipsaudio {
namespace {

struct WebState {
    Pspsnd ps;
    Psbgm bg;
    Marks marks;
    Notes notes;
    std::string path;      // container currently open
    std::string snd_path;
    std::string bgm_path;
    OtherScan other;       // "Other" page: folder/file scan of arbitrary audio
    int tab = 0;           // 0 = PSPSND page, 1 = PSPBGM page, 2 = Other
};

WebState* g_w = nullptr;

std::string narrow(const std::wstring& w) { return wide_to_utf8(w); }
std::wstring widen(const std::string& s) { return utf8_to_wide(s); }

std::string dir_of(const std::string& p) {
    const std::size_t k = p.find_last_of("\\/");
    return k == std::string::npos ? std::string() : p.substr(0, k + 1);
}

// ------------------------------------------------------------------ JSON in
std::string json_str(const std::string& body, const char* key) {
    const std::string pat = std::string("\"") + key + "\"";
    std::size_t p = body.find(pat);
    if (p == std::string::npos) return std::string();
    p = body.find(':', p + pat.size());
    if (p == std::string::npos) return std::string();
    ++p;
    while (p < body.size() && (body[p] == ' ' || body[p] == '\t')) ++p;
    if (p >= body.size()) return std::string();
    if (body[p] == '"') {
        ++p;
        std::string out;
        while (p < body.size() && body[p] != '"') {
            if (body[p] == '\\' && p + 1 < body.size()) {
                const char c = body[++p];
                switch (c) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'u': {
                        if (p + 4 < body.size()) {
                            const unsigned v = (unsigned)std::strtoul(body.substr(p + 1, 4).c_str(), nullptr, 16);
                            p += 4;
                            if (v < 0x80) out += (char)v;
                            else if (v < 0x800) {
                                out += (char)(0xC0 | (v >> 6));
                                out += (char)(0x80 | (v & 0x3F));
                            } else {
                                out += (char)(0xE0 | (v >> 12));
                                out += (char)(0x80 | ((v >> 6) & 0x3F));
                                out += (char)(0x80 | (v & 0x3F));
                            }
                        }
                        break;
                    }
                    default: out += c;
                }
                ++p;
            } else {
                out += body[p++];
            }
        }
        return out;
    }
    const std::size_t e = body.find_first_of(",}", p);
    return body.substr(p, (e == std::string::npos ? body.size() : e) - p);
}

long long json_num(const std::string& body, const char* key, long long def) {
    const std::string v = json_str(body, key);
    if (v.empty()) return def;
    return std::strtoll(v.c_str(), nullptr, 10);
}

// Times may be given as "12345" (samples), "1.714" (seconds) or "0:01.714".
bool parse_time(const std::string& text, double* out) {
    if (text.empty()) return false;
    const std::size_t c = text.find(':');
    if (c != std::string::npos) {
        const double m = std::atof(text.substr(0, c).c_str());
        const double s = std::atof(text.substr(c + 1).c_str());
        *out = m * 60.0 + s;
        return true;
    }
    *out = std::atof(text.c_str());
    return true;
}

// -------------------------------------------------------------------- misc

// Folder picker for the "Other" page.  SHBrowseForFolderW is old but needs no COM
// initialisation and works from any thread.
std::string pick_folder(const wchar_t* title, bool* ok) {
    if (ok) *ok = false;
    BROWSEINFOW bi = {};
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_USENEWUI;
    LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return std::string();
    wchar_t buf[MAX_PATH * 4] = {};
    const bool got = SHGetPathFromIDListW(pidl, buf) != FALSE;
    CoTaskMemFree(pidl);
    if (!got) return std::string();
    if (ok) *ok = true;
    return narrow(buf);
}

std::string pick_file(bool save, const wchar_t* filter, const wchar_t* def_ext, bool* ok) {
    wchar_t buf[MAX_PATH * 2] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = GetForegroundWindow();
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH * 2;
    ofn.lpstrDefExt = def_ext;
    ofn.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST) | OFN_PATHMUSTEXIST;
    const BOOL r = save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (ok) *ok = r == TRUE;
    return r == TRUE ? narrow(buf) : std::string();
}

std::string wav_bytes_for_snd(int a, int b) {
    if (!g_w) return std::string();
    const Sample* s = g_w->ps.find(a, b);
    if (!s) return std::string();
    std::vector<std::uint8_t> raw;
    const auto it = g_w->ps.over.find(std::make_pair(a, b));
    if (it != g_w->ps.over.end()) raw = it->second;
    else if (s->abs_off + s->size <= g_w->ps.data.size())
        raw.assign(g_w->ps.data.begin() + (std::ptrdiff_t)s->abs_off,
                   g_w->ps.data.begin() + (std::ptrdiff_t)(s->abs_off + s->size));
    if (raw.empty()) return std::string();
    std::vector<std::int16_t> pcm = Pspsnd::decode(raw.data(), raw.size());
    const std::vector<std::uint8_t> wav = Pspsnd::wav_bytes(pcm, s->rate);
    return std::string(wav.begin(), wav.end());
}

std::string wav_bytes_for_bgm(int track, const std::string& decoder) {
    if (!g_w) return std::string();
    Psbgm::Decoder d;
    d.path = decoder;
    d.kind = Psbgm::kind_of(decoder);
    if (!d.ok()) return std::string();
    const std::string tmp = dir_of(g_w->path) + "ipsaudio_web_preview.wav";
    std::string err;
    if (!g_w->bg.decode_wav(track, d, tmp, &err)) {
        logf("web: decode failed: %s", err.c_str());
        return std::string();
    }
    std::vector<std::uint8_t> bytes;
    std::FILE* f = std::fopen(tmp.c_str(), "rb");
    if (f) {
        std::fseek(f, 0, SEEK_END);
        const long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n > 0) {
            bytes.resize((std::size_t)n);
            std::fread(bytes.data(), 1, (std::size_t)n, f);
        }
        std::fclose(f);
    }
    std::remove(tmp.c_str());
    return std::string(bytes.begin(), bytes.end());
}

std::string embedded_decoder() {
    static std::string cached;
    if (!cached.empty()) return cached;
    char exe[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    const std::string dir = dir_of(exe);
    std::string err;
    const std::wstring wp = extract_embedded_decoder(widen(dir), &err);
    const std::string p = wp.empty() ? std::string() : wide_to_utf8(wp);
    if (!p.empty() && GetFileAttributesW(widen(p).c_str()) != INVALID_FILE_ATTRIBUTES) cached = p;
    return cached;
}

// Same decoder, expressed as a Decoder for the generic file paths.
Psbgm::Decoder other_decoder() {
    Psbgm::Decoder d;
    d.path = embedded_decoder();
    if (!d.path.empty()) d.kind = Psbgm::DecoderKind::Embedded;
    return d;
}

// ------------------------------------------------------------------- rows
std::string name_or_empty(const char* p) { return p ? std::string(p) : std::string(); }

std::string rows_json() {
    if (!g_w) return "{\"kind\":\"snd\",\"rows\":[],\"total\":0,\"sections\":0,\"path\":\"\"}";
    const bool bgm = g_w->tab == 1;
    const std::string kind = bgm ? "bgm" : "snd";
    std::string out = "{\"kind\":\"" + kind + "\",\"path\":\"" + json_escape(g_w->path) + "\",";
    out += "\"sections\":" + std::to_string(bgm ? 0 : (int)g_w->ps.sections.size()) + ",";
    const std::size_t total = bgm ? g_w->bg.count() : 0;
    const std::size_t total_snd = bgm ? 0 : g_w->ps.sample_count();
    out += "\"total\":" + std::to_string(bgm ? total : total_snd) + ",\"rows\":[";
    bool first = true;
    if (bgm) {
        for (std::size_t i = 0; i < g_w->bg.count(); ++i) {
            const BgmTrack* t = g_w->bg.track((int)i);
            if (!t) continue;
            if (!first) out += ",";
            first = false;
            out += "{\"i\":" + std::to_string(i) + ",\"ord\":" + std::to_string(i + 1);
            out += ",\"a\":" + std::to_string(i) + ",\"b\":-1,\"ch\":" + std::to_string(t->channels);
            out += ",\"rate\":" + std::to_string(t->rate) + ",\"bytes\":" + std::to_string(t->size);
            out += ",\"dur\":" + std::to_string(t->rate ? (double)t->total_samples / t->rate : 0.0);
            out += ",\"hasLoop\":" + std::string(t->has_smpl ? "true" : "false");
            out += ",\"loopA\":" + std::to_string(t->rate ? (double)t->music_loop_start() / t->rate : 0.0);
            out += ",\"loopB\":" + std::to_string(t->rate ? (double)t->music_loop_end() / t->rate : 0.0);
            out += ",\"staged\":" + std::string(g_w->bg.staged((int)i) ? "true" : "false");
            out += ",\"applied\":false";
            const int mk = g_w->marks.get("bgm", (int)i, -1);
            out += ",\"mark\":" + std::to_string(mk);
            out += ",\"name\":\"" +
                   json_escape(name_or_empty(ipsaudio::bgm_name_at((int)i))) + "\"";
            out += ",\"note\":\"" + json_escape(wide_to_utf8(g_w->notes.get("bgm", (int)i, -1))) + "\"}";
        }
    } else {
        int ord = 0;  // running row number (1-based) shown in the first column
        for (const Section& sec : g_w->ps.sections) {
            for (const Sample& s : sec.samples) {
                if (!first) out += ",";
                first = false;
                const bool staged = g_w->ps.over.count(std::make_pair(s.seg, s.index)) > 0;
                out += "{\"i\":" + std::to_string(s.seg * 1000 + s.index) + ",\"ord\":";
                out += std::to_string(++ord);
                out += ",\"a\":" + std::to_string(s.seg) + ",\"b\":" + std::to_string(s.index);
                out += ",\"ch\":1,\"rate\":" + std::to_string(s.rate) + ",\"bytes\":" + std::to_string(s.size);
                out += ",\"dur\":" + std::to_string(s.rate ? (double)s.frames() / s.rate : 0.0);
                out += ",\"hasLoop\":" + std::string(s.has_loop ? "true" : "false");
                out += ",\"loopA\":" + std::to_string(s.rate ? (double)s.loop_start_sample() / s.rate : 0.0);
                out += ",\"loopB\":" + std::to_string(s.rate ? (double)s.loop_end_sample() / s.rate : 0.0);
                out += ",\"staged\":" + std::string(staged ? "true" : "false");
                out += ",\"applied\":false";
                const int mk = g_w->marks.get("pspsnd", s.seg, s.index);
                // Real cue names: DAT10 cue -> PPTN program -> PPVA record (aliases joined).
                out += ",\"name\":\"" +
                       json_escape(ipsaudio::snd_sample_names(s.seg, s.index)) + "\"";
                out += ",\"mark\":" + std::to_string(mk);
                out += ",\"note\":\"" +
                       json_escape(wide_to_utf8(g_w->notes.get("pspsnd", s.seg, s.index))) + "\"}";
            }
        }
    }
    out += "]}";
    return out;
}

// ------------------------------------------------------------------ handler
HttpResponse handle(const HttpRequest& req) {
    HttpResponse res;
    const std::string& p = req.path;
    if (req.method == "GET" && (p == "/" || p == "/index.html")) {
        res.content_type = "text/html; charset=utf-8";
        res.body = kIndexHtml;
        return res;
    }
    if (req.method == "GET" && p == "/app.css") {
        res.content_type = "text/css; charset=utf-8";
        res.body = kAppCss;
        return res;
    }
    if (req.method == "GET" && p == "/app.js") {
        res.content_type = "application/javascript; charset=utf-8";
        res.body = kAppJs;
        return res;
    }
    if (p == "/api/rows") {
        res.body = rows_json();
        return res;
    }
    if (p == "/api/quit") {
        res.body = "{\"ok\":true}";
        http_stop();
        return res;
    }

    if (p == "/api/other/pick") {
        const bool folder = json_str(req.body, "folder") == "true";
        bool ok = false;
        std::string path;
        if (folder) {
            path = pick_folder(L"Select a folder with audio files", &ok);
        } else {
            path = pick_file(false,
                             L"Audio (*.wav;*.vaw;*.ogg;*.mp3;*.flac;*.m4a;*.wma;*.adx;*.vag;*.hca)\0"
                             L"*.wav;*.vaw;*.ogg;*.mp3;*.flac;*.m4a;*.wma;*.adx;*.vag;*.hca\0"
                             L"All files\0*.*\0\0",
                             L"wav", &ok);
        }
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"path\":\"" +
                   json_escape(path) + "\"}";
        return res;
    }
    if (p == "/api/other/scan") {
        const std::string path = json_str(req.body, "path");
        std::string err;
        OtherScan scan;
        const bool ok = other_scan(path, &scan, &err);
        if (ok) {
            g_w->other = scan;
            g_w->tab = 2;
        }
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"count\":" +
                   std::to_string(g_w->other.entries.size()) + ",\"error\":\"" +
                   json_escape(err) + "\"}";
        return res;
    }
    if (p == "/api/other/rows") {
        res.body = g_w->other.to_json();
        return res;
    }
    if (p == "/api/other/export") {
        const std::string si = json_str(req.body, "index");
        const std::string out = json_str(req.body, "path");
        const long idx = si.empty() ? -1 : std::strtol(si.c_str(), nullptr, 10);
        std::string err;
        bool ok = false;
        if (idx >= 0 && (std::size_t)idx < g_w->other.entries.size() && !out.empty()) {
            const OtherEntry& e = g_w->other.entries[(std::size_t)idx];
            if (e.direct_wav) {
                ok = other_export(e, out, &err);
            } else {
                ok = other_decode(e, other_decoder(), out, &err);
            }
        } else {
            err = "bad index or path";
        }
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"error\":\"" +
                   json_escape(err) + "\"}";
        return res;
    }
    if (p == "/api/pick") {
        const std::string kind = json_str(req.body, "kind");
        bool ok = false;
        std::string path;
        if (kind == "wav")
            path = pick_file(false,
                             L"Audio (*.wav)\0*.wav\0All files\0*.*\0\0", L"wav", &ok);
        else if (kind == "save")
            path = pick_file(true, L"PSPSND / PSPBGM (*.BIN)\0*.BIN\0All files\0*.*\0\0", L"BIN",
                             &ok);
        else
            path = pick_file(false,
                             L"PSPSND / PSPBGM (*.BIN)\0*.BIN\0All files\0*.*\0\0", L"BIN", &ok);
        res.body = "{\"ok\":true,\"path\":\"" + json_escape(path) + "\"}";
        return res;
    }
    if (p == "/api/open") {
        const std::string path = json_str(req.body, "path");
        std::string err;
        bool ok = false;
        if (Psbgm::looks_like_file(path)) {
            ok = g_w->bg.load(path, &err);
            if (ok) {
                g_w->tab = 1;
                g_w->bgm_path = path;
                g_w->path = path;
            }
        } else {
            ok = g_w->ps.load(path, &err);
        if (ok) ipsaudio::snd_index_build(g_w->ps);
            if (ok) {
                g_w->tab = 0;
                g_w->snd_path = path;
                g_w->path = path;
            }
        }
        if (ok) {
            g_w->marks = Marks();
            g_w->notes = Notes();
            g_w->marks.load(path);
            g_w->notes.load(path);
        }
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"error\":\"" +
                   json_escape(err) + "\"}";
        return res;
    }
    if (p == "/api/tab") {
        const std::string kind = json_str(req.body, "kind");
        const int want = (kind == "bgm") ? 1 : 0;
        if (want == 1 && !g_w->bgm_path.empty()) {
            g_w->tab = 1;
            g_w->path = g_w->bgm_path;
            g_w->marks.load(g_w->path);
            g_w->notes.load(g_w->path);
        } else if (want == 0 && !g_w->snd_path.empty()) {
            g_w->tab = 0;
            g_w->path = g_w->snd_path;
            g_w->marks.load(g_w->path);
            g_w->notes.load(g_w->path);
        }
        res.body = "{\"ok\":true,\"tab\":\"" + std::string(g_w->tab ? "bgm" : "snd") + "\"}";
        return res;
    }
    if (p == "/api/audio") {
        // Query string parameters: /api/audio?a=SEG&b=IDX  or  ?track=N
        const std::string qa = req.param("a"), qb = req.param("b"), qt = req.param("track");
        const long long a = qa.empty() ? -1 : std::strtoll(qa.c_str(), nullptr, 10);
        const long long b = qb.empty() ? -1 : std::strtoll(qb.c_str(), nullptr, 10);
        const long long track = qt.empty() ? -1 : std::strtoll(qt.c_str(), nullptr, 10);
        const std::string qo = req.param("other");
        const long long other = qo.empty() ? -1 : std::strtoll(qo.c_str(), nullptr, 10);
        std::string wav;
        if (other >= 0 && (std::size_t)other < g_w->other.entries.size()) {
            const OtherEntry& e = g_w->other.entries[(std::size_t)other];
            if (e.direct_wav) {
                std::vector<std::uint8_t> payload;
                std::string e2;
                if (other_payload(e, &payload, &e2))
                    wav.assign((const char*)payload.data(), payload.size());
            } else {
                const std::string tmp = dir_of(g_w->path) + "ipsaudio_other_preview.wav";
                std::string e2;
                if (other_decode(e, other_decoder(), tmp, &e2)) {
                    std::FILE* f = std::fopen(tmp.c_str(), "rb");
                    if (f) {
                        char buf[65536];
                        std::size_t n = 0;
                        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) wav.append(buf, n);
                        std::fclose(f);
                    }
                    std::remove(tmp.c_str());
                }
            }
        }
        if (track >= 0) wav = wav_bytes_for_bgm((int)track, embedded_decoder());
        else if (a >= 0 && b >= 0) wav = wav_bytes_for_snd((int)a, (int)b);
        if (wav.empty()) {
            res.status = 404;
            res.body = "{\"error\":\"cannot decode\"}";
            return res;
        }
        res.content_type = "audio/wav";
        res.body = std::move(wav);
        return res;
    }
    if (p == "/api/loop") {
        const std::string sa = json_str(req.body, "loopA"), sb = json_str(req.body, "loopB");
        double a = 0, b = 0;
        const bool has = parse_time(sa, &a) && parse_time(sb, &b) && b > a;
        std::string err;
        bool ok = false;
        if (g_w->tab == 1) {
            const int track = (int)json_num(req.body, "track", -1);
            const BgmTrack* t = g_w->bg.track(track);
            if (!t) return HttpResponse{200, "application/json", "{\"ok\":false,\"error\":\"no track\"}", false};
            if (!has) {
                ok = g_w->bg.set_loop(track, -1, -1, &err);
            } else {
                ok = g_w->bg.set_loop(track, (std::int64_t)(a * t->rate), (std::int64_t)(b * t->rate) - 1, &err);
            }
        } else {
            const int seg = (int)json_num(req.body, "a", -1);
            const int idx = (int)json_num(req.body, "b", -1);
            const Sample* s = g_w->ps.find(seg, idx);
            if (!s)
                return HttpResponse{200, "application/json", "{\"ok\":false,\"error\":\"no sample\"}", false};
            if (!has) {
                ok = g_w->ps.set_sample_loop(seg, idx, -1, -1, &err);
            } else {
                const std::int64_t sf = (std::int64_t)(a * s->rate) / 28;
                const std::int64_t ef = (std::int64_t)(b * s->rate) / 28 - 1;
                ok = g_w->ps.set_sample_loop(seg, idx, sf, ef, &err);
            }
        }
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"error\":\"" +
                   json_escape(err) + "\"}";
        return res;
    }
    if (p == "/api/append" || p == "/api/replace") {
        std::string wav = json_str(req.body, "wav");
        if (wav.empty()) wav = json_str(req.body, "path");
        const long long rate = json_num(req.body, "rate", 0);
        const std::string sa = json_str(req.body, "loopA"), sb = json_str(req.body, "loopB");
        double la = 0, lb = 0;
        const bool has_loop = parse_time(sa, &la) && parse_time(sb, &lb) && lb > la;
        std::string err;
        bool ok = false;
        if (g_w->tab == 1) {
            Psbgm::Decoder enc = Psbgm::find_encoder(dir_of(g_w->path), std::string());
            if (!enc.ok()) enc = Psbgm::find_encoder(dir_of(embedded_decoder()), std::string());
            const std::string tool = enc.ok() ? enc.path : embedded_decoder();
            if (p == "/api/append") {
                ok = g_w->bg.append_track(wav, (std::uint32_t)(rate ? rate : 44100), has_loop ? (std::int64_t)(la * 44100) : -1,
                                          has_loop ? (std::int64_t)(lb * 44100) - 1 : -1, tool, &err);
            } else {
                const int track = (int)json_num(req.body, "track", -1);
                const BgmTrack* t = g_w->bg.track(track);
                if (!t) return HttpResponse{200, "application/json", "{\"ok\":false,\"error\":\"no track\"}", false};
                ok = g_w->bg.replace_from_wav(track, wav, tool,
                                              has_loop ? (std::int64_t)(la * t->rate) : -1,
                                              has_loop ? (std::int64_t)(lb * t->rate) - 1 : -1, &err);
            }
        } else {
            if (p == "/api/append") {
                ok = g_w->ps.append_sample((int)json_num(req.body, "a", 0), wav, (std::uint32_t)rate,
                                           has_loop ? (std::int64_t)(la * (rate ? rate : 22050)) : -1,
                                           has_loop ? (std::int64_t)(lb * (rate ? rate : 22050)) - 1 : -1,
                                           &err);
            } else {
                const int seg = (int)json_num(req.body, "a", -1);
                const int idx = (int)json_num(req.body, "b", -1);
                bool rebuilt = false;
                std::size_t written = 0;
                ok = g_w->ps.replace_wav_auto(seg, idx, wav, &written, &rebuilt, &err);
            }
        }
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"error\":\"" +
                   json_escape(err) + "\"}";
        return res;
    }
    if (p == "/api/revert") {
        bool ok = true;
        if (g_w->tab == 1) g_w->bg.unstage((int)json_num(req.body, "track", -1));
        else g_w->ps.unstage((int)json_num(req.body, "a", -1), (int)json_num(req.body, "b", -1));
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") + "}";
        return res;
    }
    if (p == "/api/note") {
        const std::string text = json_str(req.body, "text");
        const std::string kind = g_w->tab == 1 ? "bgm" : "pspsnd";
        const int a = g_w->tab == 1 ? (int)json_num(req.body, "track", -1) : (int)json_num(req.body, "a", -1);
        const int b = g_w->tab == 1 ? -1 : (int)json_num(req.body, "b", -1);
        g_w->notes.set(kind.c_str(), a, b, widen(text));
        g_w->notes.save(g_w->path);
        res.body = "{\"ok\":true}";
        return res;
    }
    if (p == "/api/mark") {
        const int v = (int)json_num(req.body, "value", 0);
        const std::string kind = g_w->tab == 1 ? "bgm" : "pspsnd";
        const int a = g_w->tab == 1 ? (int)json_num(req.body, "track", -1) : (int)json_num(req.body, "a", -1);
        const int b = g_w->tab == 1 ? -1 : (int)json_num(req.body, "b", -1);
        if (v == 0) g_w->marks.erase(kind.c_str(), a, b);
        else g_w->marks.set(kind.c_str(), a, b, v);
        g_w->marks.save(g_w->path);
        res.body = "{\"ok\":true}";
        return res;
    }
    if (p == "/api/save") {
        const std::string out = json_str(req.body, "path");
        std::string err;
        bool ok = false;
        std::size_t bytes = 0;
        if (g_w->tab == 1) {
            ok = g_w->bg.commit(out, &err);
            bytes = g_w->bg.bytes().size();
            if (ok) g_w->bgm_path = out;
        } else {
            ok = g_w->ps.commit(out, &bytes, &err);
            if (ok) g_w->snd_path = out;
        }
        if (ok) {
            g_w->path = out;
            g_w->notes.save(out);
            g_w->marks.save(out);
        }
        res.body = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"bytes\":" +
                   std::to_string(bytes) + ",\"error\":\"" + json_escape(err) + "\"}";
        return res;
    }
    res.status = 404;
    res.body = "{\"error\":\"not found\"}";
    return res;
}

std::wstring env_path(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2] = {0};
    if (!ExpandEnvironmentStringsW(name, buf, MAX_PATH * 2)) return std::wstring();
    return std::wstring(buf);
}

bool file_exists(const std::wstring& p) {
    return !p.empty() && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring reg_string(HKEY root, const wchar_t* sub, const wchar_t* name) {
    HKEY k = nullptr;
    if (RegOpenKeyExW(root, sub, 0, KEY_READ, &k) != ERROR_SUCCESS) return std::wstring();
    wchar_t buf[MAX_PATH * 4] = {0};
    DWORD type = 0;
    DWORD size = sizeof(buf);
    const LONG rc = RegQueryValueExW(k, name, nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(k);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return std::wstring();
    std::wstring v(buf);
    if (type == REG_EXPAND_SZ) v = env_path(v.c_str());
    return v;
}

// "C:\...\msedge.exe" --single-argument %1  ->  C:\...\msedge.exe
std::wstring exe_from_command(std::wstring cmd) {
    if (cmd.empty()) return std::wstring();
    if (cmd[0] == L'"') {
        const std::size_t e = cmd.find(L'"', 1);
        return e == std::wstring::npos ? std::wstring() : cmd.substr(1, e - 1);
    }
    const std::size_t sp = cmd.find(L' ');
    return sp == std::wstring::npos ? cmd : cmd.substr(0, sp);
}

std::wstring browser_from_registry() {
    // 1) the user's default http handler
    const std::wstring prog = reg_string(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\http\\UserChoice",
        L"ProgId");
    if (!prog.empty()) {
        const std::wstring cmd = reg_string(HKEY_CLASSES_ROOT, (prog + L"\\shell\\open\\command").c_str(),
                                            nullptr);
        const std::wstring exe = exe_from_command(cmd);
        if (file_exists(exe)) return exe;
    }
    // 2) App Paths entries
    const wchar_t* names[] = {L"msedge.exe", L"chrome.exe"};
    const HKEY roots[] = {HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER};
    for (const wchar_t* nm : names) {
        for (HKEY root : roots) {
            const std::wstring sub =
                std::wstring(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\") + nm;
            const std::wstring v = reg_string(root, sub.c_str(), nullptr);
            if (file_exists(v)) return v;
        }
    }
    return std::wstring();
}

std::vector<std::wstring> browser_candidates(const std::wstring& preferred) {
    std::vector<std::wstring> out;
    auto add = [&out](const std::wstring& p) {
        if (p.empty() || !file_exists(p)) return;
        for (const std::wstring& q : out)
            if (_wcsicmp(q.c_str(), p.c_str()) == 0) return;
        out.push_back(p);
    };
    add(preferred);
    add(browser_from_registry());
    const wchar_t* fixed[] = {
        L"%ProgramFiles(x86)%\\Microsoft\\Edge\\Application\\msedge.exe",
        L"%ProgramFiles%\\Microsoft\\Edge\\Application\\msedge.exe",
        L"%LOCALAPPDATA%\\Microsoft\\Edge\\Application\\msedge.exe",
        L"%ProgramFiles%\\Google\\Chrome\\Application\\chrome.exe",
        L"%ProgramFiles(x86)%\\Google\\Chrome\\Application\\chrome.exe",
        L"%LOCALAPPDATA%\\Google\\Chrome\\Application\\chrome.exe",
    };
    for (const wchar_t* c : fixed) add(env_path(c));
    return out;
}

// Creates (or reuses) a profile directory so the app window gets its own process.
std::wstring make_profile_dir(const std::string& override_dir) {
    std::vector<std::wstring> tries;
    if (!override_dir.empty()) tries.push_back(utf8_to_wide(override_dir));
    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    const std::size_t k = dir.find_last_of(L"\\/");
    if (k != std::wstring::npos) dir.resize(k + 1);
    tries.push_back(dir + L"web-profile");
    const std::wstring local = env_path(L"%LOCALAPPDATA%");
    if (!local.empty()) tries.push_back(local + L"\\IndexPSPAudioEditor\\web-profile");
    wchar_t tmp[MAX_PATH] = {0};
    if (GetTempPathW(MAX_PATH, tmp)) tries.push_back(std::wstring(tmp) + L"ipsaudio-web-profile");
    for (const std::wstring& p : tries) {
        if (CreateDirectoryW(p.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) {
            logf("web: profile=%ls", p.c_str());
            return p;
        }
        logf("web: profile %ls unusable (err=%lu)", p.c_str(), GetLastError());
    }
    return std::wstring();
}

bool spawn(const std::wstring& browser, const std::wstring& args, std::string* err) {
    std::wstring cmd = L"\"" + browser + L"\" " + args;
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        const DWORD e = GetLastError();
        logf("web: CreateProcess failed for %ls (err=%lu)", browser.c_str(), e);
        if (err) *err = "cannot start the browser (error " + std::to_string(e) + ")";
        return false;
    }
    logf("web: browser pid=%lu %ls", pi.dwProcessId, browser.c_str());
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool launch_browser(const std::wstring& browser, const std::wstring& url, const std::wstring& profile,
                    bool app_mode, std::string* err) {
    std::wstring args = app_mode ? (L"--app=" + url) : (L"--new-window " + url);
    args += L" --window-size=1400,900 --no-first-run --no-default-browser-check";
    if (!profile.empty()) args += L" --user-data-dir=\"" + profile + L"\"";
    return spawn(browser, args, err);
}

// Minimal HTTP self-test: proves the server side works without any browser.
bool webtest(int port, std::string* report) {
    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        if (report) *report = "webtest: WSAStartup failed\n";
        return false;
    }
    std::string out;
    bool ok = true;
    const std::pair<const char*, const char*> cases[] = {
        {"/", "<!doctype"},
        {"/app.css", ":root"},
        {"/app.js", "/api/rows"},
        {"/api/rows", "\"rows\":"},
    };
    for (const auto& c : cases) {
        SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons((unsigned short)port);
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int st = 0;
        std::size_t got = 0;
        std::string body;
        if (s != INVALID_SOCKET && ::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
            const std::string req = std::string("GET ") + c.first +
                                    " HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n";
            ::send(s, req.data(), (int)req.size(), 0);
            char tmp[8192];
            for (;;) {
                const int n = ::recv(s, tmp, sizeof(tmp), 0);
                if (n <= 0) break;
                body.append(tmp, (std::size_t)n);
            }
            st = body.rfind("HTTP/1.1 200", 0) == 0 ? 200 : 0;
            got = body.size();
        }
        if (s != INVALID_SOCKET) ::closesocket(s);
        const bool hit = st == 200 && body.find(c.second) != std::string::npos;
        char line[256];
        std::snprintf(line, sizeof(line), "webtest: %-12s %s %zu bytes %s\n", c.first,
                      st == 200 ? "200" : "ERR", got, hit ? "OK" : "MISSING-MARKER");
        out += line;
        if (!hit) ok = false;
    }
    WSACleanup();
    if (report) *report = out;
    return ok;
}

}  // namespace

int run_web_ui(const WebOptions& opt) {
    WebState state;
    g_w = &state;
    const std::string& initial_file = opt.initial_file;
    if (!initial_file.empty()) {
        std::string err;
        if (Psbgm::looks_like_file(initial_file)) {
            if (state.bg.load(initial_file, &err)) {
                state.tab = 1;
                state.bgm_path = initial_file;
                state.path = initial_file;
            } else {
                logf("web: cannot open %s: %s", initial_file.c_str(), err.c_str());
            }
        } else if (state.ps.load(initial_file, &err)) {
            snd_index_build(state.ps);
            state.tab = 0;
            state.snd_path = initial_file;
            state.path = initial_file;
        } else {
            logf("web: cannot open %s: %s", initial_file.c_str(), err.c_str());
        }
        if (!state.path.empty()) {
            state.marks.load(state.path);
            state.notes.load(state.path);
        }
    }
    std::string err;
    int want_port = opt.port;
    if (!want_port) {
        if (const char* e = std::getenv("IPSAUDIO_WEB_PORT")) want_port = std::atoi(e);
    }
    const int port = http_listen(handle, &err, want_port);
    if (!port) {
        logf("web: listen failed: %s", err.c_str());
        if (opt.gui) {
            const std::string msg = "无法启动本地服务器：\r\n" + err;
            MessageBoxA(nullptr, msg.c_str(), "IndexPSPAudioEditor", MB_ICONERROR | MB_OK);
        } else {
            std::fprintf(stderr, "web: %s\n", err.c_str());
        }
        return 1;
    }
    const std::string url = "http://127.0.0.1:" + std::to_string(port) + "/";
    logf("web: listening url=%s", url.c_str());
    std::printf("web: %s\n", url.c_str());
    std::fflush(stdout);

    if (opt.webtest) {
        std::string report;
        const bool ok = webtest(port, &report);
        std::printf("%s", report.c_str());
        std::fflush(stdout);
        logf("web: webtest %s", ok ? "passed" : "failed");
        http_stop();
        return ok ? 0 : 2;
    }
    if (opt.no_browser) {
        std::printf("web: --no-browser, open %s yourself\n", url.c_str());
        std::fflush(stdout);
        http_serve_forever();
        return 0;
    }

    std::wstring preferred;
    if (!opt.browser.empty()) preferred = utf8_to_wide(opt.browser);
    if (preferred.empty()) {
        const std::string ini = pref_get(nullptr, "browser");
        if (!ini.empty()) preferred = utf8_to_wide(ini);
    }
    const std::vector<std::wstring> cands = browser_candidates(preferred);
    for (const std::wstring& c : cands) logf("web: candidate %ls", c.c_str());
    std::wstring profile = make_profile_dir(opt.profile);
    const std::wstring wurl = std::wstring(url.begin(), url.end());

    std::string last_err;
    bool launched = false;
    for (const std::wstring& b : cands) {
        logf("web: trying %ls", b.c_str());
        if (launch_browser(b, wurl, profile, true, &last_err)) { launched = true; break; }
        if (launch_browser(b, wurl, profile, false, &last_err)) { launched = true; break; }
    }
    if (!launched) {
        logf("web: no browser accepted the command, falling back to ShellExecute");
        const HINSTANCE rc = ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        launched = (INT_PTR)rc > 32;
        logf("web: ShellExecute -> %d", (int)(INT_PTR)rc);
    }
    if (!launched) {
        const std::string msg = "没能打开浏览器窗口。\r\n\r\n请手动在浏览器里打开：\r\n" + url +
                                "\r\n\r\n日志：" + log_path() + "\r\n\r\n" +
                                (last_err.empty() ? "" : ("原因：" + last_err + "\r\n"));
        logf("web: launch failed: %s", last_err.c_str());
        if (opt.gui) MessageBoxA(nullptr, msg.c_str(), "IndexPSPAudioEditor", MB_ICONWARNING | MB_OK);
        else std::fprintf(stderr, "%s", msg.c_str());
    }
    if (opt.launch_only) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2500));
        http_stop();
        return launched ? 0 : 1;
    }
    http_serve_forever();
    return 0;
}
}  // namespace ipsaudio