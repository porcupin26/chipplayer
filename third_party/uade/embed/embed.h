/* Runs the UADE core inside this process. UADE itself starts it as a program of its own and talks to it through a
 * socket; here the same messages are function calls. Written for PaulaReaper, GPL-2.0-or-later like the core. */
#ifndef UADE_EMBED_H
#define UADE_EMBED_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct uade_embed_data { const char *name; const void *data; size_t size; };

/* What happens on Paula. Times are colour clock cycles since the machine started. */
enum uade_embed_event {
	UADE_EMBED_PERIOD,  /* a: the register */
	UADE_EMBED_VOLUME,  /* a: 0..64 */
	UADE_EMBED_DMA,     /* DMA begins to read from address a, b bytes */
	UADE_EMBED_BEGIN,   /* the first of these bytes sounds */
	UADE_EMBED_FETCH,   /* it read the word b at address a */
	UADE_EMBED_RELOAD,  /* the last word is read; next comes address a, b bytes */
	UADE_EMBED_STOP,    /* the channel falls silent */
	UADE_EMBED_DATA,    /* the processor itself supplies the word a */
	UADE_EMBED_ATTACH,  /* a: bit 0 modulates the next channel's volume, bit 1 its period */
	UADE_EMBED_LED      /* a: the filter is on */
};

struct uade_embed_host {
	void *user;
	struct uade_embed_data score, player, module; /* module.data may be null for a program that is its own player */
	const char *const *options;                   /* for the player, ends with null */
	int subsong;                                  /* below zero: the player's own choice */
	int ntsc, speed_hack, ignore_check, no_song_end;
	int frequency;                                /* of the sound passed to audio() */
	const char *resampler;                        /* none, default or sinc */

	/* A file the player asks for. Returns 0 when there is none. The data must stay valid during the run. */
	int (*load)(void *user, const char *name, const void **data, size_t *size);
	/* Sound without any filter, left and right in turn. Anything but 0 ends the run. */
	int (*audio)(void *user, unsigned long cycle, const int16_t *samples, size_t frames);
	/* Called while the player prepares and no sound comes yet. Anything but 0 ends the run. */
	int (*waiting)(void *user, unsigned long cycle);
	void (*paula)(void *user, unsigned long cycle, int channel, enum uade_embed_event what, uint32_t a, uint32_t b);
	void (*memory)(void *user, const uint8_t *chip, size_t size);
	void (*subsongs)(void *user, int first, int last, int current);
	void (*song_end)(void *user, unsigned long cycle, int failed, const char *reason);
	void (*text)(void *user, const char *kind, const char *text);
};

/* Returns 0 when the run was ended by one of the functions above, and -1 when the core gave up. Any number of threads
 * may run one at a time each. */
int uade_embed_run(const struct uade_embed_host *host);

/* UADE's recognition of a file by its content. `kind` needs 16 bytes, and is empty when it is none UADE knows.
 * synth_file: there is a file beside it with .nt or .as added to its name. */
void uade_embed_recognise(const void *data, size_t size, const char *path, int synth_file, char *kind);

#ifdef __cplusplus
}
#endif
#endif
