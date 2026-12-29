// A wavetable that belongs to one sound: made from the synth's own output or from an audio file, and saved inside the patch text.
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ichor {

struct TableData {
    std::string name;                         // for the interface, one line, no '|'
    int frames = 0;                           // 1..64
    int harmonics = 0;                        // stored per frame, 1..1023
    std::vector<uint8_t> amp, phase;          // frames * harmonics each, harmonic 1 first; see TableData.cpp for the scales
    bool operator==(const TableData&) const = default;

    bool valid() const;
    std::string toText() const;               // one line: name | frames x harmonics | base64
    bool fromText(std::string_view);          // false and unchanged if damaged; never trusts sizes it reads
};

} // namespace ichor
