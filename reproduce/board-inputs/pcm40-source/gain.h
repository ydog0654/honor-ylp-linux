// SPDX-License-Identifier: GPL-2.0-only
/* The speaker adapter already applied the media control. Never multiply
 * twice or take an absolute value in s16 (-32768 must survive intact).
 */
static inline short ylp_pcm_sample(short sample)
{
	return sample;
}
