// ChipPlayer's own: what the chip shows to the outside.
#pragma once
#include "../EmuStructs.h"
enum { SN76496_W_REG = 0, SN76496_W_GGST = 1 };
typedef struct {
    DEV_GEN_CFG _genCfg;
    UINT16 noiseTaps;
    UINT8 shiftRegWidth, negate, clkDiv, ncrPSG, segaPSG, stereo;
    void* t6w28_tone;
} SN76496_CFG;
