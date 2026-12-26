/* SPDX-License-Identifier: MIT */
#ifndef YLP_LEVEL_H
#define YLP_LEVEL_H

#include <stdbool.h>
#include "ylp-voice.h"

/* State belongs to one stream. No audio or detector history crosses a reset. */
struct level {
	float dry[2][YLP_VOICE_FRAME];
	unsigned head, hold, quiet, hits;
	bool broad[2], floor_ready;
	float previous_vad, decision_vad, background, residual, envelope;
	float gain, fill;
};

__attribute__((visibility("hidden")))
int level_process(struct level *s, const float *input, const float *clean,
		  float vad, bool broad, bool agc, int16_t *out);

#endif
