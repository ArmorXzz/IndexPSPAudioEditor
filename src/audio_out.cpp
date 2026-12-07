// IndexPSPAudioEditor - loop-aware waveOut playback (see audio_out.hpp).
#include "audio_out.hpp"

#include <atomic>
#include <cstring>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

namespace ipsaudio {

namespace {

#ifdef _WIN32

constexpr int kBuffers = 4;
constexpr size_t kBufferFrames = 2048;

std::mutex g_mutex;
std::thread g_thread;
std::atomic<bool> g_running{false};
std::atomic<bool> g_playing{false};
std::atomic<uint32_t> g_rate{0};

std::vector<int16_t> g_pcm;   // interleaved
uint32_t g_sample_rate = 44100;
uint16_t g_channels = 1;
size_t g_frames = 0;
size_t g_loop_begin = 0;
size_t g_loop_end = 0;
bool g_loop = false;

struct Player {
    HWAVEOUT dev = nullptr;
    WAVEHDR hdr[kBuffers] = {};
    std::vector<int16_t> buf[kBuffers];
    size_t pos = 0;  // next frame to copy
};

// Fills buffer `index` from the current position, honouring the loop range.
// Returns the number of frames written (0 = nothing left to play).
size_t fill(Player& p, int index) {
    const size_t frame_samples = (size_t)g_channels;
    const size_t frame_bytes = sizeof(int16_t) * frame_samples;
    std::vector<int16_t>& target = p.buf[index];
    target.assign(kBufferFrames * frame_samples, 0);

    size_t written = 0;
    while (written < kBufferFrames) {
        if (g_frames == 0) break;
        if (p.pos >= g_frames) {
            if (!g_loop) break;
            p.pos = g_loop_begin < g_frames ? g_loop_begin : 0;
        }
        size_t take = kBufferFrames - written;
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
    return written;
}

bool queue(Player& p, int index) {
    if (fill(p, index) == 0) return false;
    WAVEHDR& h = p.hdr[index];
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
        if (!queue(p, i)) p.hdr[i].dwBufferLength = 0;
    }

    while (g_running.load()) {
        bool idle = true;
        for (int i = 0; i < kBuffers && g_running.load(); ++i) {
            WAVEHDR& h = p.hdr[i];
            if (h.dwBufferLength == 0) continue;  // retired slot
            if (!(h.dwFlags & WHDR_DONE)) {
                idle = false;
                continue;
            }
            waveOutUnprepareHeader(p.dev, &h, sizeof(h));
            h.dwFlags = 0;
            if (!g_loop && p.pos >= g_frames) {
                h.dwBufferLength = 0;  // nothing left: retire
                continue;
            }
            if (!queue(p, i)) {
                h.dwBufferLength = 0;
                continue;
            }
            idle = false;
        }
        if (idle) break;
        Sleep(5);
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
    g_playing.store(false);
}

#endif  // _WIN32

}  // namespace

bool ao_play(const AudioClip& clip, std::string* err) {
#ifdef _WIN32
    std::lock_guard<std::mutex> lock(g_mutex);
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
    g_rate.store(g_sample_rate);

    WAVEFORMATEX fmt{};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = g_channels;
    fmt.nSamplesPerSec = g_sample_rate;
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = (WORD)(g_channels * 2);
    fmt.nAvgBytesPerSec = g_sample_rate * fmt.nBlockAlign;

    Player* p = new Player();
    MMRESULT r = waveOutOpen(&p->dev, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL);
    if (r != MMSYSERR_NOERROR) {
        delete p;
        if (err) *err = "cannot open the audio output device (waveOutOpen " +
                        std::to_string((int)r) + ")";
        return false;
    }
    g_running.store(true);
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

void ao_stop() {
#ifdef _WIN32
    std::lock_guard<std::mutex> lock(g_mutex);
    stop_locked();
#endif
}

bool ao_playing() { return g_playing.load(); }

uint32_t ao_rate() { return g_rate.load(); }

}  // namespace ipsaudio