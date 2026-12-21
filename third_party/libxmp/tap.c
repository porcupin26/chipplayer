#include "src/common.h"
#include "src/player.h"
#include "src/mixer.h"
#include "src/hio.h"
#include "src/depackers/depacker.h"
#include "src/tempfile.h"
#include "tap.h"

int xmp_tap_voices(xmp_context opaque, struct xmp_tap_voice *out, int room)
{
	struct context_data *ctx = (struct context_data *) opaque;
	struct player_data *p = &ctx->p;
	struct module_data *m = &ctx->m;
	int i, n = p->virt.maxvoc < room ? p->virt.maxvoc : room;
	for (i = 0; i < n; i++) {
		const struct mixer_voice *vi = &p->virt.voice_array[i];
		struct xmp_tap_voice *v = &out[i];
		memset(v, 0, sizeof *v);
		v->channel = vi->chn < 0 || vi->smp < 0 || vi->smp >= m->mod.smp || m->mod.xxs[vi->smp].data == NULL ? -1 : vi->root;
		if (v->channel < 0)
			continue;
		v->started = vi->started;
		v->background = vi->chn != vi->root;
		v->instrument = vi->ins;
		v->sample = vi->smp;
		v->note = vi->note;
		v->volume = m->mvolbase > 0 && m->mvol != m->mvolbase ? vi->vol * m->mvol / m->mvolbase : vi->vol;
		v->pan = vi->pan == PAN_SURROUND ? 0 : vi->pan;
		v->silent = (vi->flags & SAMPLE_PAUSED) != 0;
		v->rate = vi->period > 0 ? C4_PERIOD * m->xtra[vi->smp].c5spd / vi->period : 0;
		v->position = vi->pos0;
	}
	return n;
}

double xmp_tap_frame_seconds(xmp_context opaque)
{
	struct context_data *ctx = (struct context_data *) opaque;
	return ctx->m.time_factor * ctx->m.rrate / ctx->p.bpm / 1000;
}
double xmp_tap_sample_rate(xmp_context opaque, int sample) { return ((struct context_data *) opaque)->m.xtra[sample].c5spd; }
int xmp_tap_led(xmp_context opaque) { return ((struct context_data *) opaque)->p.filter; }
int xmp_tap_amiga(xmp_context opaque)
{
	struct module_data *m = &((struct context_data *) opaque)->m;
	return IS_AMIGA_MOD();
}
int xmp_tap_sustain_loop(xmp_context opaque, int sample, int *start, int *end, int *both_ways)
{
	struct module_data *m = &((struct context_data *) opaque)->m;
	if (!(m->mod.xxs[sample].flg & XMP_SAMPLE_SLOOP))
		return 0;
	*start = m->xtra[sample].sus;
	*end = m->xtra[sample].sue;
	*both_ways = (m->mod.xxs[sample].flg & XMP_SAMPLE_SLOOP_BIDIR) != 0;
	return 1;
}

int xmp_tap_unpack(const void *data, long size, void **out, long *out_size)
{
	HIO_HANDLE *h = hio_open_const_mem(data, size);
	char *temporary = NULL;
	int ok = 0;
	if (h == NULL)
		return 0;
	if (libxmp_decrunch(h, NULL, &temporary) >= 0) {
		const long n = hio_size(h);
		if (n > 0 && (n != size || hio_get_underlying_memory(h) != data) && n < (64L << 20) && (*out = malloc(n)) != NULL) {
			hio_seek(h, 0, SEEK_SET);
			ok = hio_read(*out, 1, n, h) == (size_t) n;
			*out_size = n;
			if (!ok)
				free(*out);
		}
	}
	hio_close(h);
	unlink_temp_file(temporary);
	return ok;
}
