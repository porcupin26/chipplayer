// ChipPlayer's own: small things that the chips share.
#pragma once
#include "EmuStructs.h"
#include <stdbool.h>
#include <stddef.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define logerror(...) ((void)0)
#define CHP_GET_INF_PTR(info) (((DEV_DATA*)(info))->chipInf)
#define SRATE_CUSTOM_HIGHEST(mode, rate, custom) do { if ((mode) == DEVRI_SRMODE_CUSTOM || ((mode) == DEVRI_SRMODE_HIGHEST && (rate) < (custom))) (rate) = (custom); } while (0)
INLINE void INIT_DEVINF(DEV_INFO* info, DEV_DATA* data, UINT32 rate, const DEV_DEF* def) { info->dataPtr = data; info->sampleRate = rate; info->devDef = def; }
INLINE UINT32 pow2_mask(UINT32 size) { // all ones, enough for any offset below `size`
    UINT32 mask = 0;
    while (size > 1 && mask < size - 1) mask = mask << 1 | 1;
    return mask;
}
