/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <math.h>
#include <pffft/pffft.h>
#include <stdlib.h>

#include "mask.h"
#include "spectral.h"
#include "ylp-voice.h"

enum {
	HOP = YLP_VOICE_FRAME,
	SIZE = 2 * HOP,
	HZ = 48000 / SIZE,
	LOW = 300 / HZ,
	HIGH = 8000 / HZ,
};

struct cross {
	float re, im;
};

struct moments {
	float power[3];
	struct cross c01, c02, c12;
};

struct spectral {
	PFFFT_Setup *plan;
	_Alignas(16) float time[SIZE], work[SIZE], bins[3][SIZE];
	float window[SIZE], tail[HOP];
	int16_t history[3][HOP];
	struct moments avg[HIGH];
	float gain[HIGH], noise[HIGH];
	unsigned warmup;
};

struct spectral *spectral_create(void)
{
	struct spectral *s = calloc(1, sizeof(*s));
	if (!s)
		return NULL;
	s->plan = pffft_new_setup(SIZE, PFFFT_REAL);
	if (!s->plan) {
		free(s);
		errno = ENOMEM;
		return NULL;
	}
	/* Sine analysis and synthesis. The two squared windows sum to 1. */
	for (int i = 0; i < SIZE; i++)
		s->window[i] = sinf(3.14159265f * (i + 0.5f) / SIZE);
	for (int i = 0; i < HIGH; i++)
		s->gain[i] = 1;
	s->warmup = 4;
	return s;
}

void spectral_destroy(struct spectral *s)
{
	if (s) {
		pffft_destroy_setup(s->plan);
		free(s);
	}
}

static float smooth(float old, float value)
{
	/* 10 ms hop, about 95 ms exponential time constant. */
	float v = 0.9f * old + 0.1f * value;
	return fabsf(v) < 1e-10f ? 0 : v;
}

static float coherence(struct cross *z, const float *a, const float *b, float pa, float pb)
{
	/* Average the complex cross spectrum before taking its magnitude.
	 * A changing relative phase reduces confidence even at equal power. */
	z->re = smooth(z->re, a[0]*b[0] + a[1]*b[1]);
	z->im = smooth(z->im, a[0]*b[1] - a[1]*b[0]);
	/* Unit-RMS white quantisation noise has expected bin power HOP. */
	if (pa <= HOP || pb <= HOP)
		return 0;
	return (z->re*z->re + z->im*z->im) / (pa * pb);
}

static float update(struct spectral *s, int k)
{
	struct moments *m = &s->avg[k];
	float *p = m->power;
	const float *a = s->bins[0] + 2*k;
	const float *b = s->bins[1] + 2*k;
	const float *c = s->bins[2] + 2*k;
	for (int ch = 0; ch < 3; ch++) {
		const float *x = s->bins[ch] + 2*k;
		p[ch] = smooth(p[ch], x[0]*x[0] + x[1]*x[1]);
	}
	float c01 = coherence(&m->c01, a, b, p[0], p[1]);
	float c02 = coherence(&m->c02, a, c, p[0], p[2]);
	float c12 = coherence(&m->c12, b, c, p[1], p[2]);
	if (p[0] <= HOP || s->warmup)
		return 1;
	return mask_gain(k * HZ, p[0] / HOP, c01, c02, c12);
}

bool spectral_process(struct spectral *s, const int16_t *input, float *out, bool ns, bool learn)
{
	for (int ch = 0; ch < 3; ch++) {
		for (int i = 0; i < HOP; i++) {
			int16_t sample = input[3*i + ch];
			s->time[i] = s->history[ch][i] * s->window[i];
			s->time[HOP+i] = sample * s->window[HOP+i];
			s->history[ch][i] = sample;
		}
		pffft_transform_ordered(s->plan, s->time, s->bins[ch],
					s->work, PFFFT_FORWARD);
	}

	/* A single persistent tone can briefly trigger the model at start-up.
	 * Use the existing slot-0 spectrum to qualify gain acquisition only.
	 * Sum the strongest three adjacent 50 Hz bins in the voice band. */
	float sum = 0, strongest = 0, prev = 0, prev2 = 0;

	/* Real ordered layout packs DC and Nyquist together. Leave both,
	 * and frequencies outside the supported band, at unity. */
	float target[HIGH+1];
	int first = ns ? 1 : LOW + 1;
	target[first - 1] = target[HIGH] = 1;
	for (int k = first; k < HIGH; k++) {
		float g = k > LOW ? update(s, k) : 1;
		if (!ns) {
			target[k] = g;
			continue;
		}
		const float *x = s->bins[0] + 2*k;
		float p = x[0]*x[0] + x[1]*x[1];
		sum += p;
		strongest = fmaxf(strongest, p + prev + prev2);
		prev2 = prev;
		prev = p;
		/* A quiet room may be coherent, especially below 800 Hz.
		 * Learn a separate reference spectrum only after 150 ms of
		 * low speech probability. Limit each new observation so that
		 * the start of a word cannot become the noise profile. */
		if (learn || s->noise[k] > 0) {
			float n = s->noise[k];
			if (learn) {
				float limited = fminf(p, 4*n + HOP*256);
				n += 0.04f * (limited - n);
				s->noise[k] = n < 1 ? 0 : n;
			}
			/* Soft, bounded attenuation. Strong bins recover without
			 * requiring spatial agreement or an absolute level. */
			g *= 1 - 0.55f * n / (n + 0.25f * p + HOP);
		}
		target[k] = g;
	}
	if (s->warmup)
		s->warmup--;
	for (int k = first; k < HIGH; k++) {
		/* Neighbour smoothing, slow attenuation and fast recovery. */
		float next = 0.25f * (target[k-1] + 2*target[k] + target[k+1]);
		float step = next < s->gain[k] ? 0.18f : 0.60f;
		s->gain[k] += step * (next - s->gain[k]);
		s->bins[0][2*k] *= s->gain[k];
		s->bins[0][2*k+1] *= s->gain[k];
	}
	pffft_transform_ordered(s->plan, s->bins[0], s->time, s->work, PFFFT_BACKWARD);
	for (int i = 0; i < HOP; i++) {
		out[i] = s->tail[i] + s->time[i] * s->window[i] / SIZE;
		s->tail[i] = s->time[HOP+i] * s->window[HOP+i] / SIZE;
	}
	return strongest < 0.90f * sum;
}
