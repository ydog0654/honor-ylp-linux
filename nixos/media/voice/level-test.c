/* SPDX-License-Identifier: MIT */
/* Controlled RNNoise decisions isolate the hold and rescue branches. */
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>

#include "level.h"

static int hop(struct level *s, float input, float wet, float vad)
{
	float a[YLP_VOICE_FRAME], b[YLP_VOICE_FRAME];
	int16_t out[YLP_VOICE_FRAME];
	for (int i = 0; i < YLP_VOICE_FRAME; i++) {
		a[i] = input;
		b[i] = wet;
	}
	assert(!level_process(s, a, b, vad, true, true, out));
	for (int i = 0; i < YLP_VOICE_FRAME; i++)
		assert(out[i] >= -30000 && out[i] <= 30000);
	return out[YLP_VOICE_FRAME - 1];
}

int main(void)
{
	struct level s = { .gain = 1 };
	for (int j = 0; j < 60; j++)
		assert(!hop(&s, 20, 0, 0));
	assert(s.floor_ready && s.background > 19 && s.background <= 20);
	/* One false positive cannot open the gain. */
	hop(&s, 20, 18, 1);
	hop(&s, 20, 18, 0);
	assert(hop(&s, 20, 18, 0) == 18 && !s.hold);
	for (int j = 0; j < 30; j++)
		hop(&s, 86, 77, 0.9f);
	assert(hop(&s, 50, 77, 0.9f) > 1200);
	hop(&s, -50, 77, 0);
	/* The model erased a sign-changing ending. Its unamplified rescue
	 * must use the matching dry samples, two hops back. */
	assert(hop(&s, 20, 0, 0) == 30);
	assert(hop(&s, 20, 0, 0) == -30);
	assert(hop(&s, 20, 0, 0) == 0 && s.fill == 0 && s.hold > 0);
	assert(hop(&s, 20, 1, 0) == 1);
	for (int j = 0; j < 25; j++)
		assert(!hop(&s, 20, 0, 0));
	assert(!s.hold && !s.fill);
	/* A new above-floor sound during silence has no rescue path. */
	for (int j = 0; j < 5; j++)
		assert(!hop(&s, 90, 0, 0));
	for (int j = 0; j < 20; j++)
		hop(&s, 86, 77, 1);
	assert(hop(&s, 32000, 32000, 1) <= 30000);
	float x[YLP_VOICE_FRAME] = {0};
	int16_t y[YLP_VOICE_FRAME];
	assert(level_process(&s, x, x, NAN, true, true, y) == -1 && errno == EDOM);
	puts("PASS detector confirmation, aligned ending, hold, residual, ceiling and bad probability");
}
