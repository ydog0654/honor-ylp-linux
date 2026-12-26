/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <errno.h>
#include <locale.h>
#include <math.h>
#include <rnnoise.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ylp-voice.h"
#include "spectral.h"
#include "level.h"

#define PROFILE "YLP-W00/V1/MM3/48000/S16_LE/AMIC315/ADC12/DEC84"
#define HISTORY 256u
#define N YLP_VOICE_FRAME

struct tap {
	unsigned offset;
	float weight[4];
};

struct ylp_voice {
	DenoiseState *ns;
	struct spectral *mask;
	int agc;
	float latency;
	struct level level;
	struct tap tap[3];
	unsigned pos;
	int16_t history[3][HISTORY];
};

static int load_profile(const char *path, float *gain, float *arrival)
{
	static const char *const slot[] = { "AMIC3", "AMIC1", "AMIC5" };
	const char *sep = " \t\r\n";
	char data[512], *next, *word;
	FILE *f = fopen(path, "r");
	if (!f)
		return -1;
	size_t size = fread(data, 1, sizeof(data), f);
	int err = ferror(f);
	if (fclose(f) || err) {
		errno = EIO;
		return -1;
	}
	if (size == sizeof(data) || memchr(data, 0, size))
		goto invalid;
	data[size] = 0;
	word = strtok_r(data, sep, &next);
	if (!word || strcmp(word, PROFILE))
		goto invalid;

	/* The caller may have a locale that uses a decimal comma. */
	locale_t loc = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);
	if (!loc)
		return -1;
	for (int ch = 0; ch < 3; ch++) {
		word = strtok_r(NULL, sep, &next);
		if (!word || strcmp(word, slot[ch]))
			goto malformed;
		float v[3];
		for (int j = 0; j < 3; j++) {
			char *end;
			word = strtok_r(NULL, sep, &next);
			if (!word)
				goto malformed;
			errno = 0;
			v[j] = strtof_l(word, &end, loc);
			if (errno || *end || !isfinite(v[j]))
				goto malformed;
		}
		if (fabsf(v[0]) < 0.25f || fabsf(v[0]) > 4 ||
		    fabsf(v[1]) > 96 || fabsf(v[2]) > 96)
			goto malformed;
		gain[ch] = v[0];
		arrival[ch] = v[1] + v[2];
	}
	if (strtok_r(NULL, sep, &next))
		goto malformed;
	freelocale(loc);
	return 0;

malformed:
	freelocale(loc);
invalid:
	errno = EINVAL;
	return -1;
}

/* Third-order Lagrange interpolation adds one common sample of latency.
 * A positive arrival means later at the microphone, hence less delay here. */
static int configure(struct ylp_voice *s, const char *path)
{
	float gain[3], arrival[3];
	if (load_profile(path, gain, arrival))
		return -1;
	float last = fmaxf(arrival[0], fmaxf(arrival[1], arrival[2]));
	s->latency = 1 + last - arrival[0];
	for (int ch = 0; ch < 3; ch++) {
		float d = last - arrival[ch];
		if (d > 128) {
			errno = ERANGE;
			return -1;
		}
		struct tap *t = &s->tap[ch];
		t->offset = (unsigned)d;
		float x = d - t->offset;
		float g = gain[ch] / 3;
		t->weight[0] = -g * x * (1-x) * (2-x) / 6;
		t->weight[1] = g * (1+x) * (1-x) * (2-x) / 2;
		t->weight[2] = g * (1+x) * x * (2-x) / 2;
		t->weight[3] = -g * (1+x) * x * (1-x) / 6;
	}
	return 0;
}

void ylp_voice_destroy(struct ylp_voice *s)
{
	if (s) {
		spectral_destroy(s->mask);
		free(s->ns); /* preallocated for rnnoise_init() */
		free(s);
	}
}

struct ylp_voice *ylp_voice_create(const char *path, unsigned flags)
{
	if (flags & ~(YLP_NO_NS | YLP_NO_AGC)) {
		errno = EINVAL;
		return NULL;
	}
	struct ylp_voice *s = calloc(1, sizeof(*s));
	if (!s)
		return NULL;
	if (path) {
		if (configure(s, path))
			goto fail;
	} else {
		s->mask = spectral_create();
		if (!s->mask)
			goto fail;
		s->latency = N;
	}
	if (!(flags & YLP_NO_NS)) {
		if (rnnoise_get_frame_size() != N) {
			errno = ENOTSUP;
			goto fail;
		}
		s->ns = malloc(rnnoise_get_size());
		if (!s->ns)
			goto fail;
		if (rnnoise_init(s->ns, NULL)) {
			errno = EIO;
			goto fail;
		}
		/* RNNoise 0.2 combines one delayed spectrum with overlap-add. */
		s->latency += 2 * N;
	}
	s->agc = !(flags & YLP_NO_AGC);
	s->level.gain = 1;
	return s;

fail:
	ylp_voice_destroy(s);
	return NULL;
}

float ylp_voice_latency(const struct ylp_voice *s)
{
	return s->latency;
}

static float beam(struct ylp_voice *s, const int16_t *in)
{
	float sum = 0;
	for (int ch = 0; ch < 3; ch++) {
		const struct tap *t = &s->tap[ch];
		s->history[ch][s->pos] = in[ch];
		for (unsigned j = 0; j < 4; j++) {
			unsigned i = (s->pos - t->offset - j) % HISTORY;
			sum += s->history[ch][i] * t->weight[j];
		}
	}
	s->pos = (s->pos + 1) % HISTORY;
	return sum;
}

int ylp_voice_process(struct ylp_voice *s, const int16_t *input, int16_t *out)
{
	float block[N];
	if (!s || !input || !out) {
		errno = EINVAL;
		return -1;
	}
	bool broad = true;
	if (!s->mask) {
		for (int i = 0; i < N; i++)
			block[i] = beam(s, input + 3*i);
	} else {
		broad = spectral_process(s->mask, input, block, s->ns != NULL,
					 s->level.quiet >= 15);
	}

	if (!s->ns)
		return level_process(&s->level, block, NULL, 1, broad, s->agc, out);

	/* RNNoise expects floating point samples on the signed-16 scale. */
	float clean[N];
	float vad = rnnoise_process_frame(s->ns, clean, block);
	if (!s->mask)
		return level_process(&s->level, clean, NULL, vad, false, s->agc, out);
	return level_process(&s->level, block, clean, vad, broad, s->agc, out);
}

int ylp_voice_get_levels(const struct ylp_voice *s, struct ylp_voice_levels *out)
{
	if (!s || !out || !s->mask || !s->ns || !s->agc) {
		errno = EINVAL;
		return -1;
	}
	out->vad = s->level.decision_vad;
	out->gain = s->level.gain;
	out->fill = s->level.fill;
	out->hold = s->level.hold;
	return 0;
}
