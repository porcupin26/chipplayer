// ChipPlayer's own: what the chip shows to the outside.
#pragma once
#include "../EmuStructs.h"
typedef struct {
    DEV_GEN_CFG _genCfg;
    UINT8 divider;                      // of the clock: 0 is 1024, 1 is 768, 2 is 512
    UINT8 adpcmBits, outputBits;        // of a step, 3 or 4, and of what comes out, 10 or 12
} MSM6258_CFG;
#define OPT_MSM6258_FORCE_12BIT 1
extern const DEV_DECL sndDev_MSM6258;
