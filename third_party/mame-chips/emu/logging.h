// ChipPlayer's own: the chips keep their remarks to themselves.
#pragma once
#include "EmuStructs.h"
typedef struct { int unused; } DEV_LOGGER;
#define dev_logger_set(logger, source, func, param) ((void)(func), (void)(param))
#define emu_logf(logger, level, ...) ((void)(logger))
