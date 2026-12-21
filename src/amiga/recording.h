// What a module does to Paula: every change with its time, kept so the original can be heard next to its instruments.
#pragma once
#include "patch.h"
#include <cstdint>
#include <vector>

namespace pr {

constexpr double palClock = 3546895, ntscClock = 3579545; // Paula counts its periods with this

enum class Event : uint8_t {
    Start,   // value: a sample. It plays from `extra` on, and repeats as a whole until something else follows.
    Next,    // value: the sample that follows when the current one has run through
    Swap,    // value: a sample that takes over at once, at the place the other had come to
    Stop,
    Period,  // value: colour clocks per sample step, times 256
    Volume,  // value: 0..64
    Pan,     // value: 0 is left, 128 the middle, 256 right
    Attach,  // value: bit 0 modulates the next channel's volume, bit 1 its period
    Led,     // value: the filter is on
};
struct PaulaEvent { uint32_t cycle; Event type; uint8_t channel; uint32_t value, extra; };

struct Recording {
    std::vector<Sample> samples;     // their rate says nothing here
    std::vector<PaulaEvent> events;  // by time
    uint32_t cycles = 0;
    int channels = voices;           // Paula has four; modules with more use several
    bool ntsc = false;
    bool dma = false;                // the chip itself reads the samples, so shortestPeriod holds
    double clock() const { return ntsc ? ntscClock : palClock; }
};
// Paula reads one word for each voice in a line of the screen, 227 clocks. With shorter periods it repeats words, which
// comes to the same speed as this one.
constexpr double shortestPeriod = 113.5;
constexpr int maxChannels = 128;
// Where the Amiga puts its channels: 1 and 4 on the left, 2 and 3 on the right
constexpr bool onRight(int channel) { return (channel & 3) == 1 || (channel & 3) == 2; }
}
