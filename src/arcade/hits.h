// When a chip that plays samples begins and ends one, and how fast: read from what is written to it.
#pragma once
#include "arcade/vgm.h"
#include <vector>

namespace ar {
struct Hit { double start, end; float pitch; }; // ticks; a MIDI note, C4 when a sample plays at 8 kHz
std::vector<Hit> hitsOf(const Recording&, const Part&); // in the order of time
}
