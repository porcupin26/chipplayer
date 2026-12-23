// ChipPlayer's own: what the chip shows to the outside.
#pragma once
#include "../EmuStructs.h"
typedef struct _nesapu_state nesapu_state;
UINT8 nes_apu_read(void*, UINT8);
void nes_apu_write(void*, UINT8, UINT8);
void nes_apu_update(void*, UINT32, DEV_SMPL**);
void* device_start_nesapu(UINT32 clock, UINT32 rate);
void device_stop_nesapu(void*);
void device_reset_nesapu(void*);
void nesapu_set_rom(void*, const UINT8*);
void nesapu_set_mute_mask(void*, UINT32);
UINT32 nesapu_get_mute_mask(void*);
void nesapu_set_options(void*, UINT32);
void nesapu_set_panning(void*, INT16, INT16, INT16, INT16, INT16);
