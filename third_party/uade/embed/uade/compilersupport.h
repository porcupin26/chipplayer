#ifndef UADE_EMBED_COMPILERSUPPORT_H
#define UADE_EMBED_COMPILERSUPPORT_H
#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)
#endif
