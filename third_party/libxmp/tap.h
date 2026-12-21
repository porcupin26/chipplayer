/* Looks into libxmp while it plays: what each of its mixer voices does in the current frame. libxmp's own interface tells
 * the same for channels only, without the voices that ring on in the background. Written for PaulaReaper. */
#ifndef XMP_TAP_H
#define XMP_TAP_H
#include <stddef.h>
#include "libxmp/include/xmp.h"
#ifdef __cplusplus
extern "C" {
#endif

struct xmp_tap_voice {
	unsigned int started; /* changes when the sample starts again */
	int channel;          /* below zero: the voice is free */
	int background;       /* it rings on after a newer note */
	int instrument, sample, note;
	int volume;           /* 0..1024 */
	int pan;              /* -128..127 */
	int silent;           /* the sample is over, or paused */
	double rate;          /* samples per second */
	double position;      /* where this frame begins, in samples */
};
int xmp_tap_voices(xmp_context, struct xmp_tap_voice *voices, int room); /* returns their number */
double xmp_tap_frame_seconds(xmp_context);
double xmp_tap_sample_rate(xmp_context, int sample); /* at the key that plays it unchanged, C-5 */
int xmp_tap_led(xmp_context);
int xmp_tap_amiga(xmp_context); /* it uses Paula's whole periods */
int xmp_tap_sustain_loop(xmp_context, int sample, int *start, int *end, int *both_ways); /* 0 when it has none */

/* Unpacks an archive or a crunched file. The result needs free(). Returns 0 when there was nothing to unpack. */
int xmp_tap_unpack(const void *data, long size, void **out, long *out_size);

#ifdef __cplusplus
}
#endif
#endif
