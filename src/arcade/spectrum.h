// Tunes of the ZX Spectrum and its kin: programs in .ay files, the files of eight trackers, and .vtx and .psg, which are lists of
// what was written to the sound chip.
#pragma once
#include "arcade/atari.h"

namespace ar {
bool isSpectrum(const std::vector<uint8_t>&, const std::string& name);
std::string readSpectrum(const std::vector<uint8_t>&, const std::string& name, const AtariOptions&, Recording&, core::Progress* = nullptr);
}
