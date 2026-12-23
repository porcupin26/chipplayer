// ChipPlayer's own: what the chip shows to the outside.
#pragma once
#include "../EmuStructs.h"
enum { K054539_RESET_FLAGS = 0, K054539_REVERSE_STEREO = 1, K054539_DISABLE_REVERB = 2, K054539_UPDATE_AT_KEYON = 4 }; // cfg.flags
extern const DEV_DECL sndDev_K054539;
