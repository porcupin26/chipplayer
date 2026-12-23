// ChipPlayer's own: what the chip shows to the outside.
#pragma once
#include "../EmuStructs.h"
extern DEV_DEF devDef_RF5C68_MAME;
typedef void (*SAMPLE_END_CB)(void* param, int channel);
void rf5c68_set_sample_end_callback(void*, SAMPLE_END_CB, void* param);
