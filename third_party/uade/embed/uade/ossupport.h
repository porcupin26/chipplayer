#ifndef UADE_EMBED_OSSUPPORT_H
#define UADE_EMBED_OSSUPPORT_H
#include <stddef.h>
#include <string.h>
#include <strings.h>
#include <uade/sysincludes.h>
#undef strlcpy
#define strlcpy uade_embed_strlcpy
size_t uade_embed_strlcpy(char *to, const char *from, size_t size);
#undef memmem
#define memmem uade_embed_memmem
void *uade_embed_memmem(const void *in, size_t in_size, const void *what, size_t size);
#endif
