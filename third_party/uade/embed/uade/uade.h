#ifndef UADE_EMBED_UADE_H
#define UADE_EMBED_UADE_H
#include <stddef.h>
#include <uade/uadeutils.h>
struct uade_file { char *name; void *data; size_t size; };
void uade_file_free(struct uade_file *f);
#endif
