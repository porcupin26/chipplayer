// The Super Nintendo: .spc files, which hold the memory of its sound processor at one moment. Its program and its sound chip share
// that memory, so the whole of it runs along while the tune plays.
#pragma once
#include "arcade/atari.h"
#include "arcade/chips.h"

namespace ar {
bool isSpc(const std::vector<uint8_t>&);
std::string readSpc(const std::vector<uint8_t>&, const AtariOptions&, Recording&, core::Progress* = nullptr);
std::unique_ptr<Chip> snesChip(const Part&);
}
