// IndexPSPAudioEditor - tiny loop-aware playback engine (winmm waveOut).
// PlaySound() cannot loop a sub-range, so preview and "respect loop points" need a
// streaming player: waveOut with a few small buffers and a position that wraps from
// loop_end back to loop_begin.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ipsaudio {

struct AudioClip {
    std::vector<int16_t> pcm;  // interleaved samples
    uint32_t rate = 44100;
    uint16_t channels = 1;
    size_t frames = 0;  // per channel
    size_t loop_begin = 0;  // frame index, inclusive
    size_t loop_end = 0;    // frame index, exclusive
    bool loop = false;
};

// Starts playback, replacing anything that was already playing.  Returns false with a
// message when no output device is available.  The clip is copied, so the caller may
// free it immediately.
bool ao_play(const AudioClip& clip, std::string* err);

// Stops playback and waits for the worker to exit.
void ao_stop();

bool ao_playing();

// Sample rate of the current (or last) clip, for the status bar.
uint32_t ao_rate();

}  // namespace ipsaudio