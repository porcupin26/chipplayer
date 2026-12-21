/* Included before every file of the core. A plug-in must not end its host's process, print, or lose memory, so exit()
 * goes back to uade_embed_run(), which also frees whatever was allocated. */
#ifndef UADE_EMBED_PREFIX_H
#define UADE_EMBED_PREFIX_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <sys/types.h>

struct uae_ctx;
struct uade_embed_host;
void *uade_embed_malloc(size_t);
void *uade_embed_calloc(size_t, size_t);
void *uade_embed_realloc(void *, size_t);
void uade_embed_free(void *);
char *uade_embed_strdup(const char *);
void uade_embed_exit(void) __attribute__((noreturn));
void uade_embed_print(const char *format, ...);

#undef strdup
#define malloc(n) uade_embed_malloc(n)
#define calloc(n, size) uade_embed_calloc(n, size)
#define realloc(p, n) uade_embed_realloc(p, n)
#define free(p) uade_embed_free(p)
#define strdup(s) uade_embed_strdup(s)
#define exit(status) uade_embed_exit()
#define abort() uade_embed_exit()
#define fprintf(stream, ...) uade_embed_print(__VA_ARGS__)
#define printf(...) uade_embed_print(__VA_ARGS__)

/* libxmp has a table of the same name */
#define winsinc_integral uade_winsinc_integral

#endif
