/* Plays AHX and HivelyTracker songs tick by tick and tells what each voice does. Written for PaulaReaper. */
#ifndef HVL_TAP_H
#define HVL_TAP_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#define HVL_TAP_WAVE 0x280
struct hvl_tap_voice {
	const signed char *wave;  /* HVL_TAP_WAVE samples that repeat */
	int position;             /* where the tick begins in them */
	int period, volume;       /* as Paula takes them */
	int pan;                  /* 0..255 */
	unsigned int started;     /* changes with each new note */
	int instrument, note;     /* from 1; 0 when there is none */
};
struct hvl_tap;
struct hvl_tap *hvl_tap_open(const void *data, size_t size); /* null when it is no such song */
void hvl_tap_close(struct hvl_tap *);
int hvl_tap_channels(const struct hvl_tap *);
int hvl_tap_songs(const struct hvl_tap *);
int hvl_tap_instruments(const struct hvl_tap *);
const char *hvl_tap_name(const struct hvl_tap *, int instrument); /* 0: the song's */
double hvl_tap_rate(const struct hvl_tap *);                      /* ticks per second */
int hvl_tap_start(struct hvl_tap *, int song);
int hvl_tap_tick(struct hvl_tap *, struct hvl_tap_voice *voices); /* 0 once the song is over. Room for 16 voices. */
#ifdef __cplusplus
}
#endif
#endif
