// ChipPlayer's own: what the chip shows to the outside.
#pragma once
#include "../EmuStructs.h"
typedef struct { DEV_GEN_CFG _genCfg; UINT8 bnkshift, bnkmask; } SEGAPCM_CFG; // how a voice picks its bank of memory
extern const DEV_DECL sndDev_SegaPCM;
enum { SEGAPCM_BANK_256 = 11, SEGAPCM_BANK_512 = 12, SEGAPCM_BANK_12M = 13, SEGAPCM_BANK_MASK7 = 0x70, SEGAPCM_BANK_MASKF = 0xf0, SEGAPCM_BANK_MASKF8 = 0xf8 };
