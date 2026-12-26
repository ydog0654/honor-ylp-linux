/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <math.h>
#include <string.h>

#include "level.h"

#define N YLP_VOICE_FRAME

static float clamp(float x, float lo, float hi)
{
	return fminf(hi, fmaxf(lo, x));
}

/* Compare the denoiser output against the matching input hop, never against
 * a different syllable. RNNoise 0.2 emits the spectrum from the previous
 * analysis with another hop of overlap-add. Its probability can lead the
 * audio, so keep it across the hop boundary. */
static float speech_gain(struct level *s, float dry, float clean, float vad,
			 float *fill, float *limit)
{
	float probability = fmaxf(vad, s->previous_vad);
	s->decision_vad = s->previous_vad;
	s->previous_vad = vad;
	float fraction = clean / fmaxf(1, dry);
	bool evidence = s->decision_vad >= 0.55f && fraction >= 0.10f &&
			clean > fmaxf(3, 2 * s->residual) && s->broad[s->head];
	if (!evidence)
		s->hits = 0;
	else if (s->hits < 2)
		s->hits++;
	if (s->hits >= 2) {
		s->hold = 24;
		/* Estimate the level of the utterance, not each consonant. */
		s->envelope = fmaxf(clean, 0.97f * s->envelope);
	} else if (s->hold) {
		s->hold--;
	} else {
		s->envelope = 0;
	}

	/* Learn backgrounds only in pauses. An isolated probability dip
	 * must not train either noise estimator on a word ending. */
	if (!s->hold && probability < 0.15f) {
		if (s->quiet < 100)
			s->quiet++;
		if (s->quiet >= 15)
			s->floor_ready = true;
		float step = s->quiet < 20 ? 0.15f : 0.04f;
		s->background += step * (dry - s->background);
		s->residual += step * (clean - s->residual);
	} else {
		s->quiet = 0;
	}

	/* Cap even the start of the ramp near the noise floor. Never
	 * magnify the last couple of S16 counts during the hold. */
	float excess = clean - fmaxf(2, 1.4f * s->residual + 0.03f * dry);
	*limit = 1 + 15 * clamp(excess / (1 + 0.10f * dry), 0, 1);
	*fill = 0;
	if (!s->hold)
		return 1;

	/* If RNNoise drops a short ending with energy above the learned
	 * floor, return a limited amount of the aligned spatial output.
	 * This contribution never goes through the speech gain. */
	float floor = fmaxf(4, s->background);
	float above = clamp((dry / floor - 1.20f) / 0.65f, 0, 1);
	float lost = clamp(1 - fraction * 4, 0, 1);
	if (s->floor_ready)
		*fill = 0.6f * above * lost;

	/* Keep the level estimate through short gaps, but continuously
	 * withdraw gain from noise-only residuals during the hold. */
	float support = clamp(excess / (1 + 0.20f * dry), 0, 1);
	float target = clamp(2048 / fmaxf(1, s->envelope), 0.25f, 16);
	return 1 + support * (target - 1);
}

int level_process(struct level *s, const float *input, const float *clean,
		  float vad, bool broad, bool agc, int16_t *out)
{
	float *delayed = s->dry[s->head];
	const float *signal = clean ? clean : input;
	float power = 0, dry_power = 0, peak = 0;
	for (int i = 0; i < N; i++) {
		power += signal[i] * signal[i];
		peak = fmaxf(peak, fabsf(signal[i]));
		if (clean)
			dry_power += delayed[i] * delayed[i];
	}
	if (!isfinite(vad) || !isfinite(power) || !isfinite(dry_power)) {
		errno = EDOM;
		return -1;
	}

	float rms = sqrtf(power / N);
	float start = s->gain, end = 1, fill = 0;
	if (clean) {
		float limit;
		float goal = speech_gain(s, sqrtf(dry_power / N), rms, vad, &fill, &limit);
		start = fminf(start, limit);
		if (agc)
			end = start + (goal > start ? 0.28f : 0.42f) * (goal - start);
	} else if (agc) {
		/* Keep measured-beam mode and explicit NS bypass unchanged.
		 * The latter has no model and supplies unit probability. */
		float goal = vad >= 0.5f && rms >= 164 ? clamp(4096 / rms, 0.25f, 4) : 1;
		end = clamp(goal, start * 0.9772f, start * 1.0046f);
	}

	if (agc) {
		/* Reserve space for a possible release of the unboosted path. */
		float reserve = 0;
		if (fill > 0 || s->fill > 0) {
			for (int i = 0; i < N; i++)
				reserve = fmaxf(reserve, fabsf(delayed[i]));
			reserve *= fmaxf(fill, s->fill);
		}
		float ceiling = fmaxf(0, 30000 - reserve) / fmaxf(1, peak);
		start = fminf(start, ceiling);
		end = fminf(end, ceiling);
	}
	for (int i = 0; i < N; i++) {
		float t = (i + 1) / (float)N;
		float sample = signal[i] * (start + (end - start) * t);
		if (clean)
			sample += delayed[i] * (s->fill + (fill - s->fill) * t);
		out[i] = (int16_t)lrintf(clamp(sample, agc ? -30000 : -32768,
					       agc ? 30000 : 32767));
	}
	s->gain = end;
	s->fill = fill;
	if (clean) {
		memcpy(delayed, input, N * sizeof(*input));
		s->broad[s->head] = broad;
		s->head ^= 1;
	}
	return 0;
}
