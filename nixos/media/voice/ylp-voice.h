/* SPDX-License-Identifier: MIT */
#ifndef YLP_VOICE_H
#define YLP_VOICE_H

#include <stdint.h>

#define YLP_VOICE_FRAME 480
#define YLP_NO_NS  (1u << 0)
#define YLP_NO_AGC (1u << 1)

struct ylp_voice;

/*
 * One instance per continuous capture. Call create/destroy off the audio
 * thread and start afresh after any discontinuity. Errors set errno.
 * NULL cal_path masks slot 0 using three-channel spectral coherence.
 * A profile enables measured delay-and-sum instead. Both modes require all three inputs.
 */
struct ylp_voice *ylp_voice_create(const char *cal_path, unsigned flags);
void ylp_voice_destroy(struct ylp_voice *state);

/* 480 frames at 48 kHz. Input interleaved AMIC3/1/5, output mono.
 * No I/O or allocation. On -1 stop and discard this instance. */
int ylp_voice_process(struct ylp_voice *state, const int16_t *input, int16_t *out);

/* Nominal offset in samples relative to slot 0. Excludes upstream buffering. */
float ylp_voice_latency(const struct ylp_voice *state);

/* Optional per-hop diagnostics after uncalibrated NS + AGC processing.
 * Read from the processing thread. Values describe the decision probability,
 * end-of-hop gain, unboosted fill coefficient and remaining hold in hops. */
struct ylp_voice_levels {
	float vad, gain, fill;
	unsigned hold;
};
int ylp_voice_get_levels(const struct ylp_voice *s, struct ylp_voice_levels *out);

#endif
