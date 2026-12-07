// IndexPSPAudioEditor - tiny append-only logger (no dependencies).
#pragma once
#include <cstddef>
#include <string>

namespace ipsaudio {

// Initialises the log next to the executable (falls back to %TEMP%).
// Safe to call more than once; later calls are ignored.
void log_init(const char* argv0);
const std::string& log_path();

// printf-style, always appends a newline.
void logf(const char* fmt, ...);

// "50 53 50 53 ..." up to `max` bytes.
std::string hex_dump(const void* data, size_t n, size_t max = 64);

}  // namespace ipsaudio
