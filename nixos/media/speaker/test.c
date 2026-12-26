// SPDX-License-Identifier: LGPL-2.1-or-later
/* Link against the actual LADSPA object; no audio device is opened. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "ladspa.h"

enum { BLOCK = 384, RATE = 48000, DELAY = 96 + 480 + 96 + 480 + 485 - 480 };
static float left[BLOCK], right[BLOCK], a[BLOCK], b[BLOCK], mode, latency;
static const LADSPA_Descriptor *d;
static LADSPA_Handle h;

static void open_plugin(unsigned int rate)
{
	h = d->instantiate(d, rate);
	assert(h);
	float *ports[] = {left, right, a, b, &mode, &latency};
	for (int i = 0; i < 6; ++i)
		d->connect_port(h, i, ports[i]);
}

static void dry(void)
{
	assert(!memcmp(left, a, sizeof(a)) && !memcmp(right, b, sizeof(b)));
}

static void measure(unsigned int hz, float level, double db[2], int polarity)
{
	double energy[2] = {0}, ref = 0, real = 0, imag = 0;

	d->activate(h);
	for (int k = 0; k < 75; ++k) {
		for (int j = 0; j < BLOCK; ++j) {
			left[j] = level * sin(6.283185307179586 * hz * (k * BLOCK + j) / RATE);
			right[j] = polarity*left[j];
		}
		d->run(h, BLOCK);
		for (int j = 0; j < BLOCK; ++j) {
			assert(isfinite(a[j]) && fabs(a[j]) <= 1);
			assert(isfinite(b[j]) && fabs(b[j]) <= 1);
			if (k >= 50) {
				if (hz == 75 || hz == 150) {
					double w = 6.283185307179586 * hz * (k * BLOCK + j) / RATE;
					real += a[j]*cos(w);
					imag += a[j]*sin(w);
				}
				ref += (double)left[j] * left[j];
				energy[0] += (double)a[j] * a[j];
				energy[1] += (double)b[j] * b[j];
			}
		}
	}
	/* Integer cycles in the final 200 ms. Check gain modulation
	 * through the quiet-to-normal transition in the digital domain. */
	if ((hz == 75 || hz == 150) && level > 0.01 && level < 0.064) {
		double fundamental = (real*real+imag*imag) / (25*BLOCK/2);
		double residual = sqrt(fabs(energy[0]/fundamental - 1));
		printf("%u Hz %+.1f dBFS residual %.5f%%\n", hz, 20*log10(level), 100*residual);
		assert(residual < 0.0001);
	}
	d->deactivate(h);
	for (int ch = 0; ch < 2; ++ch)
		db[ch] = 10 * log10(energy[ch] / ref);
}

static void response(void)
{
	static const int hz[] = {40,75,100,150,250,500,520,700,1000,1200,1600,
				 3400,6000,7100,9000,11200,16000};
	double quiet[2], loud[2];

	mode = 0;
	measure(520, 1, quiet, 1);
	assert(quiet[0] == 0 && quiet[1] == 0);
	mode = 1;
	puts("     Hz    -40 dBFS L/R      0 dBFS L/R    (dB)");
	for (unsigned int i = 0; i < sizeof(hz) / sizeof(hz[0]); ++i) {
		measure(hz[i], 0.01f, quiet, 1);
		measure(hz[i], 1, loud, 1);
		printf("%7d %8.3f %8.3f %8.3f %8.3f\n", hz[i], quiet[0], quiet[1], loud[0], loud[1]);
		for (int ch = 0; ch < 2; ++ch) {
			assert(isfinite(quiet[ch]) && isfinite(loud[ch]));
			assert(quiet[ch] < (hz[i] <= 250 ? 20 : 9.55) && loud[ch] <= 0.001);
			if (hz[i] == 1600) assert(quiet[ch] > 6 && quiet[ch] < 9);
			if (hz[i] == 3400) assert(quiet[ch] > 5 && quiet[ch] < 9.5);
			if (hz[i] == 40) assert(quiet[ch] < -18 && quiet[ch] > -23);
			if (hz[i] == 100) assert(quiet[ch] > 12);
			if (hz[i] == 150)
				assert(quiet[ch] > 17 && fabs(loud[ch] - (ch ? -4.443 : -4.411)) < 0.01);
			if (hz[i] == 7100) assert(quiet[ch] < -0.8 && quiet[ch] > -2.4);
			if (hz[i] == 150 || hz[i] == 3400 || hz[i] == 16000)
				assert(loud[ch] < quiet[ch] - 2);
		}
		if (hz[i] == 500) {
			double opposite[2];
			measure(500, 0.01f, opposite, -1);
			printf("500 Hz opposite phase %+.3f / %+.3f dB\n", opposite[0], opposite[1]);
			for (int side = 0; side < 2; ++side)
				assert(quiet[side] - opposite[side] > 2.5);
		}
		if (hz[i] == 520) assert(quiet[0] - quiet[1] > 2.8);
	}
}

static void levels(void)
{
	static const int tones[] = {40, 75, 98, -98, 150, -150, 500};
	for (size_t i = 0; i < sizeof(tones)/sizeof(*tones); ++i) {
		int polarity = tones[i] < 0 ? -1 : 1, hz = tones[i] * polarity;
		double prev[2] = {-120,-120};
		for (int db = -50; db <= -6; db += db >= -12 && hz >= 98 ? 1 : 2) {
			double gain[2];
			measure(hz, pow(10, db/20.), gain, polarity);
			for (int ch = 0; ch < 2; ++ch) {
				assert(gain[ch]+db > prev[ch]);
				prev[ch] = gain[ch]+db;
				if (db == -6) assert(gain[ch] < 0);
				if (hz == 40) assert(gain[ch] < -18);
				if (hz == 150 && db == -24)
					assert(gain[ch] > 12.8 && gain[ch] < 13.0);
				if (hz == 150 && db == -18)
					assert(gain[ch] > 7.6 && gain[ch] < 7.8);
				if (hz == 150 && db == -12)
					assert(gain[ch] > 3 && gain[ch] < 3.2);
				if (hz == 500 && db == -24)
					assert(fabs(gain[ch] - (ch ? -1.62 : 1.37)) < 0.1);
			}
			if (hz == 150)
				printf("150 Hz polarity %d %d dBFS gain %+.3f / %+.3f dB\n",
				       polarity, db, gain[0], gain[1]);
		}
	}
}

/* SP4 static references with no material downstream attenuation.
 * Allow for sample peaks, knee smoothing and coefficient rounding. */
static void references(void)
{
	const int hz[] = {98, 500, 7100, 150, 150}, db[] = {-60, -50, -40, -50, -40};
	const double expected[][2] = {{18.34, 13.32}, {2.76, -0.77}, {-2.33, -1.02},
				      {22.16, 18.88}, {19.99, 17.93}};
	for (int i = 0; i < 5; ++i) {
		double gain[2];
		measure(hz[i], pow(10, db[i]/20.), gain, -1);
		for (int j = 0; j < 2; ++j)
			assert(fabs(gain[j] - expected[i][j]) < 0.12);
		printf("ref %d Hz opposite %d dBFS gain %+.3f / %+.3f dB\n",
		       hz[i], db[i], gain[0], gain[1]);
	}
}

static void boundaries(void)
{
	d->activate(h);
	for (int i = 0; i < BLOCK; ++i) {
		left[i] = i % 43 < 22 ? 1 : -1;
		right[i] = -left[i] / 2;
	}
	for (int k = 0; k < 10; ++k) {
		mode = k != 1 && k < 7;
		d->run(h, BLOCK);
		for (int i = 0; i < BLOCK; ++i) {
			assert(fabs(a[i]) <= 1 && fabs(b[i]) <= 1);
			if (!k) assert(a[i] == 0 && b[i] == 0);
			if (k >= 2 && k < 7 && (k - 2) * BLOCK + i + 1 >= RATE / 50)
				assert(fmax(fabs(a[i]), fabs(b[i])) <= 32767.0 / 32768);
		}
	}
	for (int i = RATE / 50 - 2 * BLOCK - 1; i < BLOCK; ++i)
		assert(a[i] == left[i] && b[i] == right[i]);
	d->run(h, BLOCK);
	dry();
	mode = 1;
	memset(right, 0, sizeof(right));
	for (int k = 0; k < 6; ++k) {
		d->run(h, BLOCK);
		for (int i = 0; i < BLOCK; ++i) assert(b[i] == 0);
	}
	memset(left, 0, sizeof(left));
	/* Drain the wet lookahead as well as the silence ramp. The
	 * retirement point is in the middle of the last callback. */
	const int end = DELAY + 960 + 200;
	for (int i = 0; i < end; i += BLOCK) {
		d->run(h, BLOCK);
		for (int j = 0; j < BLOCK; ++j)
			if (i+j+1 >= end) assert(!a[j] && !b[j]);
	}
	d->run(h, BLOCK);
	dry();
	left[BLOCK - 1] = 1;
	d->run(h, BLOCK);
	d->deactivate(h);
	d->activate(h);
	memset(left, 0, sizeof(left));
	d->run(h, BLOCK);
	dry();
	d->deactivate(h);
}

/* Control-rate decimation, peak windows, IIR and fade must survive arbitrary
 * PipeWire block sizes. Exercise a hot-to-quiet step on the same handle.
 */
static void partition(void)
{
	float ref[2][13 * BLOCK];
	mode = 1;
	for (int pass = 0; pass < 2; ++pass) {
		d->activate(h);
		for (int offset = 0; offset < 13 * BLOCK;) {
			int n = pass ? 101 : BLOCK;
			if (offset + n > 13 * BLOCK) n = 13 * BLOCK - offset;
			for (int i = 0; i < n; ++i) {
				int k = offset + i;
				left[i] = (k < 1600 ? 0.97 : 0.01) * sin(0.073 * k);
				right[i] = 0.95 * cos(1.03 * k);
			}
			if (offset <= 1100 && offset+n > 1100) left[1100-offset] = NAN;
			d->run(h, n);
			for (int i = 0; i < n; ++i) {
				if (!pass) {
					ref[0][offset+i] = a[i];
					ref[1][offset+i] = b[i];
				} else {
					assert(a[i] == ref[0][offset+i] && b[i] == ref[1][offset+i]);
				}
			}
			offset += n;
		}
		d->deactivate(h);
	}
}

static void startup(void)
{
	memset(left, 0, sizeof(left));
	memset(right, 0, sizeof(right));
	mode = 1;
	d->activate(h);
	assert(latency == DELAY);
	left[0] = 0.25;
	for (int k = 0; k <= DELAY; k += BLOCK) {
		d->run(h, BLOCK);
		left[0] = 0;
		for (int j = 0; j < BLOCK; ++j) {
			assert(!b[j]);
			if (k+j < DELAY) assert(!a[j]);
			if (k+j == DELAY) assert(a[j] > 0.01);
		}
	}
	/* Cancel a live switch during priming. No pending audio on re-entry. */
	d->activate(h);
	mode = 0;
	d->run(h, BLOCK);
	assert(latency == 0);
	mode = 1;
	left[0] = 1;
	d->run(h, BLOCK);
	dry();
	left[0] = 0;
	mode = 0;
	d->run(h, BLOCK);
	dry();
	mode = 1;
	for (int k = 0; k < 6; ++k) {
		d->run(h, BLOCK);
		dry();
	}
	d->deactivate(h);
}

int main(void)
{
	setbuf(stdout, NULL);
	d = ladspa_descriptor(0);
	assert(d && !ladspa_descriptor(1) && d->PortCount == 6 && !strcmp(d->PortNames[5], "latency"));
	open_plugin(RATE);
	response();
	levels();
	references();
	boundaries();
	startup();
	partition();
	d->cleanup(h);
	open_plugin(44100);
	d->activate(h);
	assert(latency == 0);
	d->run(h, BLOCK);
	dry();
	d->deactivate(h);
	d->cleanup(h);
	puts("PASS stereo EQ, four-band compression, peaks, independent silence, block boundaries, fade and bypass");
}
