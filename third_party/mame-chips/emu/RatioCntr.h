// ChipPlayer's own: a counter in 32.32 fixed point that steps by a ratio.
#pragma once
#include "../stdtype.h"
typedef struct { UINT64 inc, val; } RATIO_CNTR;
INLINE void RC_SET_RATIO(RATIO_CNTR* c, UINT32 mul, UINT32 div) { c->inc = (((UINT64)mul << 32) + div / 2) / div; }
INLINE void RC_STEP(RATIO_CNTR* c) { c->val += c->inc; }
INLINE UINT32 RC_GET_VAL(const RATIO_CNTR* c) { return (UINT32)(c->val >> 32); }
INLINE void RC_STEPS(RATIO_CNTR* c, UINT32 n) { c->val += c->inc * n; }
INLINE void RC_MASK(RATIO_CNTR* c) { c->val &= 0xffffffffu; }
INLINE void RC_RESET(RATIO_CNTR* c) { c->val = 0; }
