#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define printf(...) ((void) 0)
#include "hvl_tables.c"
#include "hvl_replay.c"
#undef printf
#include "tap.h"

struct hvl_tap { struct hvl_tune *tune; uint8 *copy; double position[MAX_CHANNELS]; };

struct hvl_tap *hvl_tap_open(const void *data, size_t size)
{
	static int ready = 0; /* the caller opens one at a time */
	struct hvl_tap *t;
	const uint8 *b = data;
	int i, j;
	/* The parser trusts every count in the file. Behind a short file it finds zeros, for as far as it could ever go. */
	const size_t room = size + (2u << 20);
	if (size < 16 || size > (1u << 20) || (memcmp(b, "THX", 3) && memcmp(b, "HVL", 3)))
		return NULL;
	if (b[10] > 64 || b[10] == 0 || b[12] > 64 || (((b[6] & 0x0f) << 8) | b[7]) == 0)
		return NULL;
	if (!ready) { hvl_InitReplayer(); ready = 1; }
	if ((t = calloc(1, sizeof *t)) == NULL || (t->copy = calloc(1, room)) == NULL) { free(t); return NULL; }
	memcpy(t->copy, data, size);
	t->tune = hvl_ParseTune(t->copy, (uint32) size, 44100, 0);
	if (t->tune == NULL) { hvl_tap_close(t); return NULL; }
	/* Notes index a table of 60, and a position may name a track that the file does not have. */
	for (i = 0; i <= t->tune->ht_TrackNr; i++)
		for (j = 0; j < t->tune->ht_TrackLength; j++)
			if (t->tune->ht_Tracks[i][j].stp_Note > 60) t->tune->ht_Tracks[i][j].stp_Note = 60;
	for (i = 0; i < t->tune->ht_PositionNr; i++)
		for (j = 0; j < MAX_CHANNELS; j++)
			if (j >= t->tune->ht_Channels || t->tune->ht_Positions[i].pos_Track[j] > t->tune->ht_TrackNr) {
				t->tune->ht_Positions[i].pos_Track[j] = 0;
				t->tune->ht_Positions[i].pos_Transpose[j] = 0;
			}
	for (i = 1; i <= t->tune->ht_InstrumentNr; i++) {
		struct hvl_instrument *in = &t->tune->ht_Instruments[i];
		if (in->ins_WaveLength > 5) in->ins_WaveLength = 5;
		for (j = 0; j < in->ins_PList.pls_Length; j++)
			if (in->ins_PList.pls_Entries[j].ple_Waveform > 4) in->ins_PList.pls_Entries[j].ple_Waveform = 4;
	}
	return t;
}
void hvl_tap_close(struct hvl_tap *t)
{
	if (t->tune) hvl_FreeTune(t->tune);
	free(t->copy);
	free(t);
}
int hvl_tap_channels(const struct hvl_tap *t) { return t->tune->ht_Channels; }
int hvl_tap_songs(const struct hvl_tap *t) { return t->tune->ht_SubsongNr + 1; }
int hvl_tap_instruments(const struct hvl_tap *t) { return t->tune->ht_InstrumentNr; }
const char *hvl_tap_name(const struct hvl_tap *t, int i) { return i ? t->tune->ht_Instruments[i].ins_Name : t->tune->ht_Name; }
double hvl_tap_rate(const struct hvl_tap *t) { return 50. * t->tune->ht_SpeedMultiplier; }

int hvl_tap_start(struct hvl_tap *t, int song)
{
	memset(t->position, 0, sizeof t->position);
	return hvl_InitSubsong(t->tune, song);
}
int hvl_tap_tick(struct hvl_tap *t, struct hvl_tap_voice *out)
{
	struct hvl_tune *ht = t->tune;
	int i;
	for (i = 0; i < ht->ht_Channels; i++) { /* what the last tick has played, at the speed of Paula */
		const struct hvl_voice *v = &ht->ht_Voices[i];
		if (v->vc_VoicePeriod > 0)
			t->position[i] += AMIGA_PAULA_PAL_CLK / (double) v->vc_VoicePeriod / hvl_tap_rate(t);
		while (t->position[i] >= HVL_TAP_WAVE)
			t->position[i] -= HVL_TAP_WAVE;
		ht->ht_Voices[i].vc_SamplePos = 1; /* a new note sets it to 0 */
	}
	hvl_play_irq(ht);
	for (i = 0; i < ht->ht_Channels; i++) {
		const struct hvl_voice *v = &ht->ht_Voices[i];
		if (v->vc_SamplePos == 0)
			t->position[i] = 0;
		out[i].wave = v->vc_VoiceBuffer;
		out[i].position = (int) t->position[i];
		out[i].period = v->vc_VoicePeriod;
		out[i].volume = v->vc_VoiceVolume > 64 ? 64 : v->vc_VoiceVolume;
		out[i].pan = v->vc_Pan;
		out[i].started = v->vc_Started;
		out[i].instrument = v->vc_Instrument ? (int) (v->vc_Instrument - ht->ht_Instruments) : 0;
		out[i].note = v->vc_TrackPeriod ? v->vc_TrackPeriod + v->vc_Transpose : 0;
	}
	return !ht->ht_SongEndReached;
}
