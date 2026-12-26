/* SPDX-License-Identifier: MIT */
#ifndef YLP_SPECTRAL_H
#define YLP_SPECTRAL_H

#include <stdbool.h>
#include <stdint.h>

struct spectral;
#define INTERNAL __attribute__((visibility("hidden")))
INTERNAL struct spectral *spectral_create(void);
INTERNAL void spectral_destroy(struct spectral *s);
INTERNAL bool spectral_process(struct spectral *s, const int16_t *input, float *out,
			       bool ns, bool learn);
#undef INTERNAL

#endif
