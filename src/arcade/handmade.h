// Small chips written for ChipPlayer: those that came in the cartridges of the Famicom, in its disk system, and in the WonderSwan
#pragma once
#include "arcade/chips.h"
#include "arcade/voices.h"

namespace ar {
std::unique_ptr<Chip> handmadeChip(const Part&);        // null for any other
std::unique_ptr<Reader> handmadeReader(const Part&);
}
