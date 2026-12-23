// ChipPlayer's own: everything stays in the middle.
#pragma once
#include "../stdtype.h"
#define APPLY_PANNING_S(x, pan) (((x) * (pan)) >> 16)
#define APPLY_PANNING_L(x, pan) ((INT32)(((INT64)(x) * (pan)) >> 16))
INLINE void Panning_Centre(INT32 pan[2]) { pan[0] = pan[1] = 1 << 16; }
INLINE void Panning_Calculate(INT32 pan[2], INT16 place) { (void)place; Panning_Centre(pan); }
