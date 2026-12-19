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
    // v0.16.2: first frame to play (default 0).  The A-B preview starts at A so
    // the loop is heard immediately instead of after the intro.
    size_t start_frame = 0;
};

// Starts playback, replacing anything that was already playing.  Returns false with a
// message when no output device is available.  The clip is copied, so the caller may
// free it immediately.
bool ao_play(const AudioClip& clip, std::string* err);

// Stops playback and waits for the worker to exit.
void ao_stop();

bool ao_playing();

// True while the device is paused with ao_pause().
bool ao_paused();

// Sample rate of the current (or last) clip, for the status bar.
uint32_t ao_rate();

// Total frames of the current clip and the position reached so far (frames that
// have actually left the output device).  Both are 0 when nothing is loaded.
uint32_t ao_length();
uint32_t ao_position();

// Jumps to `frame`.  Returns false when nothing is playing.  The jump is performed
// by the playback thread, so it takes effect within one buffer (~25 ms).
bool ao_seek(uint32_t frame);

// Pauses / resumes the device without dropping the queued audio.
void ao_pause();
void ao_resume();

// Level meter (Audition-style): peak and RMS (effective) value in dBFS of a
// short window just before the current playback position (~40 ms).  Returns
// false when nothing is playing or no level is available.
bool ao_levels(double* peak_db, double* rms_db);

}  // namespace ipsaudio