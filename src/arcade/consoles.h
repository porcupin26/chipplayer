// Tunes of consoles and home computers that are programs: .nsf (NES), .gbs (Game Boy), .hes (PC Engine), .kss (MSX and others) and
// .sgc (Master System, Game Gear, ColecoVision). Each is run ahead of time on its own processor.
#pragma once
#include "arcade/atari.h"

namespace ar {
bool isConsole(const std::vector<uint8_t>&);
std::string readConsole(const std::vector<uint8_t>&, const AtariOptions&, Recording&, core::Progress* = nullptr);
}
