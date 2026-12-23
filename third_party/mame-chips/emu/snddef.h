// ChipPlayer's own. Every chip's state begins with a DEV_DATA that points back to it.
#pragma once
#include "../stdtype.h"
typedef INT32 DEV_SMPL;
typedef struct { void* chipInf; } DEV_DATA;
