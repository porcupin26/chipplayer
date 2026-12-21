// The few things all parts of the Amiga side share.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace pr {

constexpr int voices = 4, maxVolume = 64, maxSteps = 512;
enum class Model { A500, A1200, Direct };

// Signed 8-bit samples, as they lie in the Amiga's chip memory. They are played once from start to end. After that
// the loop repeats, or there is silence when its length is zero.
struct Sample {
    std::string name;
    std::vector<int8_t> data;
    uint32_t loopStart = 0, loopLength = 0;
    double rate = periodRate;  // samples per second at MIDI note 60

    static constexpr double periodRate = 3546895. / 428; // ProTracker's C-2
    bool operator==(const Sample& o) const { return data == o.data && loopStart == o.loopStart && loopLength == o.loopLength && rate == o.rate && name == o.name; }
};

// A value for each tick. After the last step it continues at `loop`. loop == size() holds the last step.
template <class T> struct Lane {
    std::vector<T> steps;
    int loop = 0;
    int size() const { return int(steps.size()); }
};
}
