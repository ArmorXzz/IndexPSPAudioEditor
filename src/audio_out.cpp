// IndexPSPAudioEditor - loop-aware waveOut playback with seeking (audio_out.hpp).
#include "audio_out.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace ipsaudio {

namespace {

#ifdef _WIN32

// v0.16.2: 8 x 10 ms buffers give a short queue (the device stays fed while the
// worker still refills within a few ms of each buffer completing), which keeps
// the B->A wrap tight and the start/stop latency low.
constexpr int kBuffers = 8;
// Chosen per clip in ao_play(): about 10 ms per buffer (256..2048 frames).
size_t g_buf_frames = 441;
constexpr size_t kNoSeek = static_cast<size_t>(-1);
HANDLE g_ev = nullptr;        // waveOut completion event (CALLBACK_EVENT)
bool g_timer_active = false;  // timeBeginPeriod(1) is in effect

std::mutex g_mutex;
std::thread g_thread;
std::atomic<bool> g_running{false};
std::atomic<bool> g_playing{false};
std::atomic<uint32_t> g_rate{0};

std::vector<int16_t> g_pcm;  // interleaved
uint32_t g_sample_rate = 44100;
uint16_t g_channels = 1;
size_t g_frames = 0;
size_t g_loop_begin = 0;
size_t g_loop_end = 0;
bool g_loop = false;

std::atomic<size_t> g_play_pos{0};   // frames actually played out of the device
std::atomic<size_t> g_seek{kNoSeek}; // pending seek target (frames)
std::atomic<int> g_transport{0};
std::atomic<bool> g_paused_state{false};     // 0 = none, 1 = pause, 2 = resume

struct Player {
    HWAVEOUT dev = nullptr;
    WAVEHDR hdr[kBuffers] = {};
    std::vector<int16_t> buf[kBuffers];
    size_t pos = 0;  // next frame to copy
    HANDLE ev = nullptr;  // completion event (also passed to waveOutOpen)
};

// Advances a position by `count` frames, wrapping inside the loop range.
size_t advance(size_t pos, size_t count) {
    if (!g_loop || g_loop_end <= g_loop_begin) {
        size_t p = pos + count;
        return p > g_frames ? g_frames : p;
    }
    size_t p = pos;
    size_t left = count;
    while (left > 0) {
        if (p >= g_loop_end) p = g_loop_begin;
        const size_t until = g_loop_end - p;
        const size_t take = left < until ? left : until;
        p += take;
        left -= take;
    }
    if (p >= g_loop_end) p = g_loop_begin;
    return p;
}

// Fills buffer `index` from the current position, honouring the loop range.
// Returns the number of frames written (0 = nothing left to play).
size_t fill(Player& p, int index) {
    const size_t frame_samples = (size_t)g_channels;
    const size_t frame_bytes = sizeof(int16_t) * frame_samples;
    std::vector<int16_t>& target = p.buf[index];
    target.assign(g_buf_frames * frame_samples, 0);

    size_t written = 0;
    while (written < g_buf_frames) {
        if (g_frames == 0) break;
        if (p.pos >= g_frames) {
            if (!g_loop) break;
            p.pos = g_loop_begin < g_frames ? g_loop_begin : 0;
        }
        size_t take = g_buf_frames - written;
        if (g_loop && g_loop_end > g_loop_begin && p.pos < g_loop_end) {
            const size_t until_loop = g_loop_end - p.pos;
            if (take > until_loop) take = until_loop;
        }
        if (take > g_frames - p.pos) take = g_frames - p.pos;
        if (take == 0) break;
        std::memcpy(&target[written * frame_samples], &g_pcm[p.pos * frame_samples],
                    take * frame_bytes);
        written += take;
        p.pos += take;
        if (g_loop && g_loop_end > g_loop_begin && p.pos >= g_loop_end) {
            p.pos = g_loop_begin;
        }
    }

    WAVEHDR& h = p.hdr[index];
    h.lpData = (LPSTR)target.data();
    h.dwBufferLength = (DWORD)(written * frame_bytes);
    h.dwFlags = 0;
    h.dwLoops = 0;
    // h.dwUser is filled in by queue() with the frame this buffer starts at, so
    // the completion handler can report an accurate position across loop wraps.
    return written;
}

bool queue(Player& p, int index, size_t start_frame) {
    if (fill(p, index) == 0) return false;
    WAVEHDR& h = p.hdr[index];
    h.dwUser = (DWORD_PTR)start_frame;
    if (waveOutPrepareHeader(p.dev, &h, sizeof(h)) != MMSYSERR_NOERROR) return false;
    if (waveOutWrite(p.dev, &h, sizeof(h)) != MMSYSERR_NOERROR) {
        waveOutUnprepareHeader(p.dev, &h, sizeof(h));
        return false;
    }
    return true;
}

void worker(Player* pp) {
    Player& p = *pp;
    for (int i = 0; i < kBuffers; ++i) {
        const size_t s = p.pos;
        if (!queue(p, i, s)) p.hdr[i].dwBufferLength = 0;
    }

    while (g_running.load()) {
        // The UI thread can request a seek or a pause/resume; all device calls
        // stay on this thread so the header lifetimes are simple.
        const size_t target = g_seek.exchange(kNoSeek);
        if (target != kNoSeek) {
            waveOutReset(p.dev);
            for (int i = 0; i < kBuffers; ++i) {
                WAVEHDR& h = p.hdr[i];
                if (h.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(p.dev, &h, sizeof(h));
                h.dwFlags = 0;
                h.dwBufferLength = 0;
            }
            p.pos = target < g_frames ? target : (g_loop ? g_loop_begin : 0);
            g_play_pos.store(p.pos);
            for (int i = 0; i < kBuffers; ++i) {
                const size_t s = p.pos;
                if (!queue(p, i, s)) p.hdr[i].dwBufferLength = 0;
            }
            continue;
        }
        const int tr = g_transport.exchange(0);
        if (tr == 1) {
            waveOutPause(p.dev);
            g_paused_state.store(true);
        } else if (tr == 2) {
            waveOutRestart(p.dev);
            g_paused_state.store(false);
        }

        bool idle = true;
        for (int i = 0; i < kBuffers && g_running.load(); ++i) {
            WAVEHDR& h = p.hdr[i];
            if (h.dwBufferLength == 0) continue;  // retired slot
            if (!(h.dwFlags & WHDR_DONE)) {
                idle = false;
                continue;
            }
            waveOutUnprepareHeader(p.dev, &h, sizeof(h));
            const size_t frames = h.dwBufferLength / (sizeof(int16_t) * (size_t)g_channels);
            const size_t from = (size_t)h.dwUser;
            g_play_pos.store(advance(from, frames));
            h.dwFlags = 0;
            if (!g_loop && p.pos >= g_frames) {
                h.dwBufferLength = 0;  // nothing left: retire
                continue;
            }
            const size_t s = p.pos;
            if (!queue(p, i, s)) {
                h.dwBufferLength = 0;
                continue;
            }
            idle = false;
        }
        if (idle) break;
        // Woken by waveOut when a buffer finishes (WOM_DONE); the timeout is
        // only a safety net, so the next buffer is queued without a 5 ms poll
        // delay and the device never runs dry.
        if (p.ev) {
            WaitForSingleObject(p.ev, 4);
        } else {
            Sleep(4);
        }
    }

    waveOutReset(p.dev);
    for (int i = 0; i < kBuffers; ++i) {
        if (p.hdr[i].dwFlags & WHDR_PREPARED) {
            waveOutUnprepareHeader(p.dev, &p.hdr[i], sizeof(p.hdr[i]));
        }
    }
    waveOutClose(p.dev);
    p.dev = nullptr;
    g_playing.store(false);
}

void stop_locked() {
    if (g_thread.joinable()) {
        g_running.store(false);
        g_thread.join();
    }
    if (g_ev) {
        CloseHandle(g_ev);
        g_ev = nullptr;
    }
    if (g_timer_active) {
        timeEndPeriod(1);
        g_timer_active = false;
    }
    g_playing.store(false);
}

#endif  // _WIN32

}  // namespace

bool ao_play(const AudioClip& clip, std::string* err) {
#ifdef _WIN32
    std::lock_guard<std::mutex> lock(g_mutex);
    g_paused_state.store(false);
    stop_locked();
    if (clip.pcm.empty() || clip.rate == 0 || clip.channels == 0) {
        if (err) *err = "nothing to play";
        return false;
    }

    g_pcm = clip.pcm;
    g_sample_rate = clip.rate;
    g_channels = clip.channels;
    g_frames = clip.frames ? clip.frames : clip.pcm.size() / clip.channels;
    g_loop = clip.loop && clip.loop_end > clip.loop_begin && clip.loop_begin < g_frames;
    g_loop_begin = g_loop ? clip.loop_begin : 0;
    g_loop_end = g_loop ? (clip.loop_end > g_frames ? g_frames : clip.loop_end) : g_frames;
    if (g_loop_end <= g_loop_begin) g_loop = false;
    g_buf_frames = (size_t)g_sample_rate / 100;  // ~10 ms per buffer
    if (g_buf_frames < 256) g_buf_frames = 256;
    if (g_buf_frames > 2048) g_buf_frames = 2048;
    g_rate.store(g_sample_rate);
    const size_t start = clip.start_frame < g_frames ? clip.start_frame
                                                     : (g_loop ? g_loop_begin : 0);
    g_play_pos.store(start);
    g_seek.store(kNoSeek);
    g_transport.store(0);

    WAVEFORMATEX fmt{};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = g_channels;
    fmt.nSamplesPerSec = g_sample_rate;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = (WORD)(g_channels * 2);
    fmt.nAvgBytesPerSec = g_sample_rate * fmt.nBlockAlign;

    Player* p = new Player();
    p->pos = start;
    p->ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    timeBeginPeriod(1);
    g_timer_active = true;
    MMRESULT r = waveOutOpen(&p->dev, WAVE_MAPPER, &fmt, (DWORD_PTR)p->ev, 0,
                             p->ev ? CALLBACK_EVENT : CALLBACK_NULL);
    if (r != MMSYSERR_NOERROR) {
        if (p->ev) CloseHandle(p->ev);
        delete p;
        timeEndPeriod(1);
        g_timer_active = false;
        if (err) *err = "cannot open the audio output device (waveOutOpen " +
                        std::to_string((int)r) + ")";
        return false;
    }
    g_running.store(true);
    g_paused_state.store(false);
    g_playing.store(true);
    g_thread = std::thread(worker, p);
    (void)err;
    return true;
#else
    (void)clip;
    if (err) *err = "playback requires Windows";
    return false;
#endif
}

bool ao_paused() { return g_paused_state.load(); }

void ao_stop() {
#ifdef _WIN32
    std::lock_guard<std::mutex> lock(g_mutex);
    stop_locked();
#endif
}

bool ao_playing() { return g_playing.load(); }

uint32_t ao_rate() { return g_rate.load(); }

uint32_t ao_length() {
#ifdef _WIN32
    return (uint32_t)g_frames;
#else
    return 0;
#endif
}

uint32_t ao_position() {
#ifdef _WIN32
    const size_t p = g_play_pos.load();
    return (uint32_t)(p > g_frames ? g_frames : p);
#else
    return 0;
#endif
}

bool ao_seek(uint32_t frame) {
#ifdef _WIN32
    if (!g_playing.load()) return false;
    if (frame > g_frames) frame = (uint32_t)g_frames;
    g_seek.store((size_t)frame);
    return true;
#else
    (void)frame;
    return false;
#endif
}

void ao_pause() {
#ifdef _WIN32
    if (g_playing.load()) g_transport.store(1);
#endif
}

void ao_resume() {
#ifdef _WIN32
    if (g_playing.load()) g_transport.store(2);
#endif
}

bool ao_levels(double* peak_db, double* rms_db) {
#ifdef _WIN32
    if (!g_playing.load()) return false;
    const size_t ch = (size_t)(g_channels ? g_channels : 1);
    const size_t total_frames = g_frames;
    if (total_frames == 0 || g_pcm.size() < total_frames * ch) return false;
    // ~40 ms window ending at the current playback position (the first 40 ms
    // while the position is still 0).  Interleaved: all channels count.
    const size_t win = std::max<size_t>(1, (size_t)g_sample_rate / 25);
    size_t end = g_play_pos.load();
    if (end > total_frames) end = total_frames;
    size_t begin = end > win ? end - win : 0;
    if (end - begin < 2) {
        begin = 0;
        end = total_frames < win ? total_frames : win;
    }
    const size_t first = begin * ch;
    const size_t last = end * ch;
    double peak = 0.0;
    double sum = 0.0;
    const size_t n = last - first;
    if (n == 0) return false;
    for (size_t i = first; i < last; ++i) {
        const double x = (double)g_pcm[i] / 32768.0;
        const double a = x < 0 ? -x : x;
        if (a > peak) peak = a;
        sum += x * x;
    }
    const auto db = [](double lin) {
        return lin > 1e-6 ? 20.0 * std::log10(lin) : -120.0;
    };
    if (peak_db) *peak_db = db(peak);
    if (rms_db) *rms_db = db(std::sqrt(sum / (double)n));
    return true;
#else
    (void)peak_db;
    (void)rms_db;
    return false;
#endif
}

}  // namespace ipsaudio