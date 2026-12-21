/* See embed.h. The functions of UADE's IPC answer from memory here instead of reading a socket. */
#include "sysconfig.h"
#include "sysdeps.h"
#include "options.h"
#include "uae_ctx.h"
#include "binary_deduper.h"
#include "uade_logging.h"
#include <uade/amifilemagic.h>
#include <uade/ossupport.h>
#include <uade/uade.h>

#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>

#undef malloc
#undef calloc
#undef realloc
#undef free
#undef strdup
#undef exit
#undef abort
#undef fprintf
#undef printf

void uadecore_embedded(struct uae_ctx *ctx);

/* --- one run --------------------------------------------------------------------------------- */

struct block { struct block *next, *previous; size_t size; size_t padding; };

struct uade_embed_run {
	const struct uade_embed_host *host;
	struct block blocks; /* everything the core has allocated */
	jmp_buf out;
	int step, files, frames;
};

static _Thread_local struct uade_embed_run *current;

void uade_embed_exit(void) { longjmp(current->out, 1); }

void *uade_embed_malloc(size_t n)
{
	struct block *b = n < ((size_t) 1 << 30) ? malloc(sizeof(struct block) + n) : NULL;
	if (b == NULL)
		uade_embed_exit();
	b->size = n;
	b->next = current->blocks.next;
	b->previous = &current->blocks;
	b->next->previous = b;
	current->blocks.next = b;
	return b + 1;
}

void uade_embed_free(void *p)
{
	struct block *b;
	if (p == NULL)
		return;
	b = (struct block *) p - 1;
	b->previous->next = b->next;
	b->next->previous = b->previous;
	free(b);
}

void *uade_embed_calloc(size_t n, size_t size)
{
	void *p;
	if (size && n > ((size_t) 1 << 30) / size)
		uade_embed_exit();
	p = uade_embed_malloc(n * size);
	memset(p, 0, n * size);
	return p;
}

void *uade_embed_realloc(void *old, size_t n)
{
	void *p = uade_embed_malloc(n);
	if (old != NULL) {
		const size_t had = ((struct block *) old - 1)->size;
		memcpy(p, old, had < n ? had : n);
		uade_embed_free(old);
	}
	return p;
}

char *uade_embed_strdup(const char *s)
{
	const size_t n = strlen(s) + 1;
	return memcpy(uade_embed_malloc(n), s, n);
}

void uade_embed_print(const char *format, ...)
{
	char text[512];
	va_list values;
	if (current == NULL || current->host == NULL)
		return;
	va_start(values, format);
	vsnprintf(text, sizeof text, format, values);
	va_end(values);
	current->host->text(current->host->user, "log", text);
}

size_t uade_embed_strlcpy(char *to, const char *from, size_t size)
{
	const size_t n = strlen(from);
	if (size) {
		const size_t take = n < size ? n : size - 1;
		memcpy(to, from, take);
		to[take] = 0;
	}
	return n;
}

void *uade_embed_memmem(const void *in, size_t in_size, const void *what, size_t size)
{
	const char *p = in;
	size_t i;
	for (i = 0; size <= in_size && i <= in_size - size; i++)
		if (!memcmp(p + i, what, size))
			return (void *) (p + i);
	return NULL;
}

int uade_embed_run(const struct uade_embed_host *host)
{
	struct uade_embed_run run;
	memset(&run, 0, sizeof run);
	run.host = host;
	run.blocks.next = run.blocks.previous = &run.blocks;
	current = &run;
	if (!setjmp(run.out)) {
		struct uae_ctx *ctx = uade_embed_calloc(1, sizeof *ctx);
		ctx->host = host;
		ctx->uade.ipc.run = &run;
		uadecore_embedded(ctx);
	}
	while (run.blocks.next != &run.blocks)
		uade_embed_free(run.blocks.next + 1);
	current = NULL;
	return run.frames ? 0 : -1;
}

_Thread_local int uade_embed_has_synth_file;

void uade_embed_recognise(const void *data, size_t size, const char *path, int synth_file, char *kind)
{
	/* It looks a little past the end of short files. */
	const size_t room = size + 65536;
	unsigned char *copy = calloc(1, room);
	struct uade_embed_run run;
	kind[0] = 0;
	uade_embed_has_synth_file = synth_file;
	if (copy == NULL)
		return;
	memcpy(copy, data, size);
	memset(&run, 0, sizeof run);
	run.blocks.next = run.blocks.previous = &run.blocks;
	current = &run;
	if (!setjmp(run.out))
		uade_filemagic(copy, size, kind, size, path, 0);
	else
		kind[0] = 0;
	while (run.blocks.next != &run.blocks)
		uade_embed_free(run.blocks.next + 1);
	current = NULL;
	free(copy);
}

/* --- messages from the host to the core ------------------------------------------------------- */

static int number(struct uade_msg *um, enum uade_msgtype type, uint32_t a, uint32_t b, int count)
{
	um->msgtype = type;
	um->size = 4 * count;
	write_be_u32(um->data, a);
	if (count > 1)
		write_be_u32(um->data + 4, b);
	return 1;
}

int uade_receive_message(struct uade_msg *um, size_t maxbytes, struct uade_ipc *ipc)
{
	struct uade_embed_run *run = ipc->run;
	const struct uade_embed_host *h = run->host;
	(void) maxbytes; /* every caller has room for the longest one */
	for (;;) {
		const int step = run->step++;
		um->size = 0;
		switch (step) {
		case 0: if (!h->ignore_check) break; um->msgtype = UADE_COMMAND_IGNORE_CHECK; return 1;
		case 1: if (!h->no_song_end) break; um->msgtype = UADE_COMMAND_SONG_END_NOT_POSSIBLE; return 1;
		case 2: return number(um, UADE_COMMAND_FILTER, 0, 0, 2);
		case 3: um->msgtype = UADE_COMMAND_SET_RESAMPLING_MODE; strcpy((char *) um->data, h->resampler); um->size = strlen(h->resampler) + 1; return 1;
		case 4: if (!h->speed_hack) break; um->msgtype = UADE_COMMAND_SPEED_HACK; return 1;
		case 5: if (!h->ntsc) break; um->msgtype = UADE_COMMAND_SET_NTSC; return 1;
		case 6: return number(um, UADE_COMMAND_SET_FREQUENCY, h->frequency, 0, 1);
		case 7: if (h->subsong < 0) break; return number(um, UADE_COMMAND_SET_SUBSONG, h->subsong, 0, 1);
		case 8: run->frames = 1; return number(um, UADE_COMMAND_READ, h->frequency / 25 * 4, 0, 1);
		case 9: um->msgtype = UADE_COMMAND_TOKEN; return 1;
		default:
			if (h->options && h->options[step - 10]) {
				um->msgtype = UADE_COMMAND_SET_PLAYER_OPTION;
				um->size = 1 + uade_embed_strlcpy((char *) um->data, h->options[step - 10], 200);
				return 1;
			}
			uade_embed_exit();
		}
	}
}

int uade_receive_string(char *s, enum uade_msgtype type, size_t size, struct uade_ipc *ipc)
{
	(void) type;
	(void) ipc;
	uade_embed_strlcpy(s, "score", size);
	return 1;
}
int uade_receive_short_message(enum uade_msgtype type, struct uade_ipc *ipc) { (void) type; (void) ipc; return 0; }

static struct uade_file *file(const char *name, const void *data, size_t size)
{
	struct uade_file *f = uade_embed_calloc(1, sizeof *f);
	if (name != NULL)
		f->name = uade_embed_strdup(name);
	if (data != NULL) {
		f->data = uade_embed_malloc(size);
		memcpy(f->data, data, size);
		f->size = size;
	}
	return f;
}
void uade_file_free(struct uade_file *f)
{
	if (f == NULL)
		return;
	uade_embed_free(f->name);
	uade_embed_free(f->data);
	uade_embed_free(f);
}

/* First the player, then the module */
struct uade_file *uade_receive_file(struct uade_ipc *ipc)
{
	const struct uade_embed_host *h = ipc->run->host;
	const struct uade_embed_data *d = ipc->run->files++ ? &h->module : &h->player;
	if (ipc->run->files > 2) /* it wants another song */
		uade_embed_exit();
	return file(d->name, d->data, d->size);
}
struct uade_file *uade_request_amiga_file(const char *name, struct uade_ipc *ipc)
{
	const struct uade_embed_host *h = ipc->run->host;
	const void *data = NULL;
	size_t size = 0;
	return h->load(h->user, name, &data, &size) ? file(name, data, size) : file(name, NULL, 0);
}

int uade_parse_u32_message(uint32_t *a, struct uade_msg *um)
{
	*a = read_be_u32(um->data);
	return um->size != 4;
}
int uade_parse_two_u32s_message(uint32_t *a, uint32_t *b, struct uade_msg *um)
{
	*a = read_be_u32(um->data);
	*b = read_be_u32(um->data + 4);
	return um->size != 8;
}
void uade_check_fix_string(struct uade_msg *um, size_t size) { um->data[size - 1] = 0; }

/* --- and back --------------------------------------------------------------------------------- */

int uade_send_message(struct uade_msg *um, struct uade_ipc *ipc)
{
	const struct uade_embed_host *h = ipc->run->host;
	if (um->msgtype == UADE_REPLY_SUBSONG_INFO)
		h->subsongs(h->user, read_be_u32(um->data), read_be_u32(um->data + 4), read_be_u32(um->data + 8));
	return 0;
}
int uade_send_short_message(enum uade_msgtype type, struct uade_ipc *ipc)
{
	if (type == UADE_REPLY_CANT_PLAY)
		uade_embed_exit();
	(void) ipc;
	return 0;
}
int uade_send_string(enum uade_msgtype type, const char *s, struct uade_ipc *ipc)
{
	const struct uade_embed_host *h = ipc->run->host;
	h->text(h->user, type == UADE_REPLY_PLAYERNAME ? "player" : type == UADE_REPLY_MODULENAME ? "module" : type == UADE_REPLY_FORMATNAME ? "format" : "log", s);
	return 0;
}

/* --- parts of the core that needed another library -------------------------------------------- */

void uade_logging_flush(struct uae_ctx *ctx) { (void) ctx; }
void uade_logging_str(const char *s, struct uae_ctx *ctx) { ctx->host->text(ctx->host->user, "log", s); }
void activate_debugger(struct uae_ctx *ctx) { (void) ctx; }

/* Remembers the positions a player has been to. Coming back to one means that the song repeats. */
struct seen { struct seen *next; size_t size; unsigned char data[]; };
struct binary_deduper { struct seen *slots[4096]; size_t count; };

struct binary_deduper *uade_binary_deduper_create(void) { return uade_embed_calloc(1, sizeof(struct binary_deduper)); }
void uade_binary_deduper_reset(struct binary_deduper *d)
{
	size_t i;
	for (i = 0; i < 4096; i++)
		while (d->slots[i] != NULL) {
			struct seen *s = d->slots[i];
			d->slots[i] = s->next;
			uade_embed_free(s);
		}
	d->count = 0;
}
int uade_binary_deduper_add(struct binary_deduper *d, const void *data, const size_t size)
{
	uint32_t hash = 2166136261u;
	struct seen *s;
	size_t i;
	for (i = 0; i < size; i++)
		hash = (hash ^ ((const unsigned char *) data)[i]) * 16777619u;
	hash = (hash ^ hash >> 12) % 4096;
	for (s = d->slots[hash]; s != NULL; s = s->next)
		if (s->size == size && !memcmp(s->data, data, size))
			return 0;
	if (d->count >= 3600 * 50)
		return 1;
	s = uade_embed_malloc(sizeof *s + size);
	s->size = size;
	memcpy(s->data, data, size);
	s->next = d->slots[hash];
	d->slots[hash] = s;
	d->count++;
	return 1;
}
