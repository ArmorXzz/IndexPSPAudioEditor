// User-supplied labels for PSPSND samples and PSPBGM tracks.
//
// The labels live in a sidecar file next to the container ("<data>.notes.txt")
// so that copying the container to another folder keeps its labels, and so the
// file stays hand-editable in any text editor.
//
// File format (UTF-8, tab separated):
//
//   # IndexPSPAudioEditor notes v1
//   pspsnd<TAB>5<TAB>1<TAB>title theme
//   bgm<TAB>15<TAB>loop body
//
// Both the label text and the path are escaped with a backslash scheme, so a
// label may contain tabs and newlines.
#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace ipsaudio {

std::wstring utf8_to_wide(const std::string& s);
std::string wide_to_utf8(const std::wstring& s);

class Notes {
public:
    // kind: "pspsnd" (index = segment, sub = sample) or "bgm" (index = track,
    // sub = -1).  Returns an empty string when there is no label.
    std::wstring get(const char* kind, int index, int sub = -1) const;
    void set(const char* kind, int index, int sub, const std::wstring& text);
    void erase(const char* kind, int index, int sub = -1);
    std::size_t size() const { return items_.size(); }
    // Everything stored, in key order: kind, index, sub, label.
    struct Entry {
        std::string kind;
        int index = 0;
        int sub = -1;
        std::wstring label;
    };
    std::vector<Entry> entries() const;
    bool dirty() const { return dirty_; }

    // "<data>.notes.txt"; an empty data path yields an empty string.
    static std::string path_for(const std::string& data_path);

    // A missing sidecar is not an error: it simply means "no labels yet".
    bool load(const std::string& data_path);
    bool save(const std::string& data_path, std::string* err = nullptr);

private:
    std::map<std::string, std::wstring> items_;  // key = "kind\tindex\tsub"
    bool dirty_ = false;
};

}  // namespace ipsaudio
