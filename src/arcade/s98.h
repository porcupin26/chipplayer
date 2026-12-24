// .s98 files: what a program wrote to the sound chips of a Japanese home computer, the PC-88 and PC-98 above all.
#pragma once
#include "arcade/vgm.h"

namespace ar {
bool isS98(const std::vector<uint8_t>&);
std::string readS98(const std::vector<uint8_t>&, Recording&);
}
