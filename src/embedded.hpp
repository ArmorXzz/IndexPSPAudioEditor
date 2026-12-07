// Embedded ATRAC3+ decoder (at3dec.exe, a minimal FFmpeg/LGPL build) that ships
// inside the editor's own resources, so preview needs no external program.
#ifndef IPSAUDIO_EMBEDDED_HPP
#define IPSAUDIO_EMBEDDED_HPP

#include <string>

namespace ipsaudio {

// Writes the embedded decoder next to the given directory (usually the exe
// folder) or to the temp dir, and returns its full path. Returns an empty
// string on failure and fills *err.
std::wstring extract_embedded_decoder(const std::wstring& dir, std::string* err);

// True when this build actually carries the decoder resource.
bool has_embedded_decoder();

}  // namespace ipsaudio

#endif