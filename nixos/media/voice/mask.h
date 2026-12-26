/* SPDX-License-Identifier: MIT */
#ifndef YLP_MASK_H
#define YLP_MASK_H

/* Map magnitude-squared coherence to evidence for retaining this bin.
 * These knees are soft tuning parameters, not synchronisation tests. */
static inline float evidence(float msc)
{
	if (msc <= 0.10f)
		return 0;
	if (msc >= 0.75f)
		return 1;
	float x = (msc - 0.10f) / 0.65f;
	return x * x * (3 - 2 * x);
}

/* A weak third slot cannot veto a good 0/1 pair. It can independently
 * support slot 0, and agreement with slot 1 strengthens that support.
 * Never mix the waveforms, even if a pair is perfectly anti-correlated. */
static inline float mask_gain(float hz, float power, float c01, float c02, float c12)
{
	if (hz <= 300 || hz >= 8000)
		return 1;
	float depth = 0.5f;
	if (hz < 800)
		depth *= (hz - 300) / 500;
	if (hz > 6000)
		depth *= (8000 - hz) / 2000;
	float third = evidence(c02) * (0.85f + 0.15f * evidence(c12));
	/* Quiet backgrounds were coherent too. Scale only the extra vote
	 * by reference bin power divided by the window energy (S16 units).
	 * No hard level cut and no dependency on starting with silence. */
	third *= power / (power + 16.f * 16.f);
	return 1 - depth * (1 - evidence(c01)) * (1 - third);
}

#endif
