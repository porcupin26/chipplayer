// Music of the Sharp X68000: .mdx files, scores for a driver called MXDRV, and .pdx files with the samples to them.
// A score has eight voices for the YM2151, and one for samples, or eight of those with a driver that mixes them.
#pragma once
#include "arcade/atari.h"

namespace ar {
bool isMdx(const std::vector<uint8_t>&, const std::string& name);
std::string pdxOf(const std::vector<uint8_t>& mdx); // the name of the file with its samples, with .pdx at the end; empty when it needs none
std::string readMdx(const std::vector<uint8_t>&, const std::vector<uint8_t>* pdx, const AtariOptions&, Recording&, core::Progress* = nullptr);
}
