// Loads a SID tune, runs it on an emulated C64, and records what it does to the SID.
#pragma once
#include "chip.h"
#include "core/progress.h"
#include <array>
#include <functional>
#include <atomic>
#include <string>
#include <vector>

namespace sr {

struct SidWrite { uint32_t cycle; uint8_t chip, reg, value; };

// The register writes of a tune
struct Recording {
    std::vector<SidWrite> writes;
    uint32_t start = 0;  // the machine powers up until this cycle, unheard
    uint32_t cycles = 0;
    int chips = 1;
    ChipConfig config;
};

struct TuneInfo {
    std::string title, author, released;
    int songs = 1, song = 1;
    bool is8580 = false, ntsc = false;
    int chips = 1;
    double playRate = 50;  // player calls per second, as measured
};

// What one voice, and the filter, were set to at the end of a player tick.
struct VoiceFrame { uint16_t freq = 0, pulse = 0; uint8_t control = 0, ad = 0, sr = 0; bool trigger = false; };
struct Frame { VoiceFrame voice[voices]; uint16_t cutoff = 0; uint8_t routing = 0, volume = 0; };

struct TuneAnalysis {
    TuneInfo info;
    Recording recording;
    std::vector<std::vector<Frame>> frames; // per chip, per tick
    std::vector<uint32_t> tickCycles;       // when each tick began
    std::array<bool, 32> dense{};           // registers that play samples, written far more often than once per tick
    bool ended = false;                     // it fell silent before the time was up
    std::string error;
};

using core::Progress;

constexpr size_t maxTuneSize = 1 << 20;

// song 0 is the tune's default. Returns false and sets `error` when the data is not a playable tune.
// `partial` is given all that has been recorded so far, each time another `every` seconds are there.
bool analyseTune(const std::vector<uint8_t>& file, int song, double seconds, TuneAnalysis& out, Progress* progress = nullptr,
                 double every = 0, const std::function<void(TuneAnalysis&&)>& partial = {});
}
