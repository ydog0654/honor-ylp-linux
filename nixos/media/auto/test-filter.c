/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <assert.h>
#include <dlfcn.h>
#include <ladspa.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <ylp-voice.h>

enum { HOP = YLP_VOICE_FRAME, N = 64 * HOP + 97 };
static float input[3][N], expected[N], output[N];

static void reference(void)
{
	struct ylp_voice *v = ylp_voice_create(NULL, 0);
	int16_t block[3 * HOP], mono[HOP];
	unsigned nonzero = 0;
	assert(v && ylp_voice_latency(v) == 3 * HOP);
	for (int start = 0; start + HOP <= N; start += HOP) {
		for (int j = 0; j < HOP; j++) {
			int i = start + j;
			for (int ch = 0; ch < 3; ch++) {
				int16_t sample = 4800 * sin(0.032 * (i - ch)) +
						 1900 * sin((0.17 + ch * 0.021) * i);
				input[ch][i] = sample / 32768.0f;
				block[3 * j + ch] = sample;
			}
		}
		/* Exercise finite clipping and non-finite input sanitization. */
		if (!start) {
			input[0][0] = 0.999999f;
			input[1][0] = -1.5f;
			input[2][0] = NAN;
			block[0] = INT16_MAX;
			block[1] = INT16_MIN;
			block[2] = 0;
		}
		assert(!ylp_voice_process(v, block, mono));
		for (int j = 0; j < HOP && start + HOP + j < N; j++) {
			expected[start + HOP + j] = mono[j] / 32768.0f;
			nonzero += mono[j] != 0;
		}
	}
	assert(nonzero);
	ylp_voice_destroy(v);
}

int main(void)
{
	void *so = dlopen("./ylp_voice.so", RTLD_NOW);
	assert(so);
	LADSPA_Descriptor_Function get = (LADSPA_Descriptor_Function)dlsym(so, "ladspa_descriptor");
	assert(get && !get(1));
	const LADSPA_Descriptor *d = get(0);
	const char *names[] = { "AUX0", "AUX1", "AUX2", "MONO", "latency" };
	assert(d && !strcmp(d->Label, "ylp_voice") && d->PortCount == 5);
	for (unsigned p = 0; p < d->PortCount; p++)
		assert(!strcmp(d->PortNames[p], names[p]));
	assert(!d->instantiate(d, 44100));
	LADSPA_Handle h = d->instantiate(d, 48000);
	assert(h);
	reference();

	float delay;
	d->connect_port(h, 4, &delay);
	/* Reactivate with a partial hop pending each time. Rebind audio
	 * buffers on each call and exercise an in-place host on the last run. */
	for (int pass = 0; pass < 3; pass++) {
		const unsigned sizes[] = { 1, 479, 480, 481, 1024, 128, 4096, 37 };
		float *out = pass == 2 ? input[1] : output;
		delay = -1;
		d->activate(h);
		assert(delay == 4 * HOP);
		for (unsigned i = 0, k = 0; i < N; k++) {
			unsigned n = pass ? sizes[k % (sizeof(sizes) / sizeof(*sizes))] : 480;
			if (n > N - i)
				n = N - i;
			for (int ch = 0; ch < 3; ch++)
				d->connect_port(h, ch, input[ch] + i);
			d->connect_port(h, 3, out + i);
			d->run(h, 0);
			d->run(h, n);
			assert(delay == 4 * HOP);
			for (unsigned j = 0; j < n; j++)
				assert(out[i + j] == expected[i + j]);
			i += n;
		}
		d->deactivate(h);
	}
	d->cleanup(h);
	dlclose(so);
	puts("ylp_voice: 3 activations, variable quantum, in-place, 1920 samples latency, exact DSP match");
	return 0;
}
