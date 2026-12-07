// Colour marks for PSPSND samples and PSPBGM tracks ("to change", "to
// investigate", "interesting").
//
// Like the labels, marks live in a sidecar file next to the container
// ("<data>.marks.txt") so that moving the container keeps them, and so they stay
// hand-editable:
//
//   # IndexPSPAudioEditor marks v1
//   pspsnd<TAB>5<TAB>1<TAB>2
//   bgm<TAB>15<TAB>-1<TAB>3
//
// The value is 1..3 (1 = to change, 2 = to investigate, 3 = interesting);
// anything else means "no mark".
#pragma once

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace ipsaudio {

class Marks {
public:
    // kind: "pspsnd" (index = segment, sub = sample) or "bgm" (index = track,
    // sub = -1).  Returns 0 when there is no mark.
    int get(const char* kind, int index, int sub = -1) const;
    void set(const char* kind, int index, int sub, int value);
    void erase(const char* kind, int index, int sub = -1);
    std::size_t size() const { return items_.size(); }

    struct Entry {
        std::string kind;
        int index = 0;
        int sub = -1;
        int value = 0;
    };
    std::vector<Entry> entries() const;
    bool dirty() const { return dirty_; }

    // "<data>.marks.txt"; an empty data path yields an empty string.
    static std::string path_for(const std::string& data_path);

    bool load(const std::string& data_path);
    bool save(const std::string& data_path, std::string* err = nullptr);

private:
    std::map<std::string, int> items_;  // key = "kind\tindex\tsub"
    bool dirty_ = false;
};

}  // namespace ipsaudio