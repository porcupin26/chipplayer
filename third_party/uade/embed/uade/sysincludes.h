#ifndef UADE_EMBED_SYSINCLUDES_H
#define UADE_EMBED_SYSINCLUDES_H
#include <stdint.h>
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define ntohl(x) ((uint32_t) (x))
#else
#define ntohl(x) __builtin_bswap32((uint32_t) (x))
#endif
#define htonl(x) ntohl(x)
#endif
