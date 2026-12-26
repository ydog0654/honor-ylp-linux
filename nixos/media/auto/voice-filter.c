/* SPDX-License-Identifier: LGPL-2.1-or-later */
#include <ladspa.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <ylp-voice.h>

enum { AUX0, AUX1, AUX2, MONO, LATENCY, PORTS };
enum { HOP = YLP_VOICE_FRAME };

struct filter {
	float *port[PORTS];
	struct ylp_voice *voice;
	unsigned pos;
	bool failed;
	float latency;
	int16_t input[3 * HOP], output[HOP];
};

static LADSPA_Handle create(const LADSPA_Descriptor *desc, unsigned long rate)
{
	(void)desc;
	if (rate != 48000)
		return NULL;
	struct filter *f = calloc(1, sizeof(*f));
	if (!f)
		return NULL;
	/* Uncalibrated AMIC3/1/5 coherence mask, RNNoise and AGC. */
	f->voice = ylp_voice_create(NULL, 0);
	if (!f->voice) {
		free(f);
		return NULL;
	}
	f->latency = HOP + ylp_voice_latency(f->voice);
	return f;
}

static void connect_port(LADSPA_Handle h, unsigned long port, float *data)
{
	struct filter *f = h;
	f->port[port] = data;
}

/* PipeWire resets the graph on pause with processing disabled. Never
 * retain a partial block, overlap, recurrent or gain state across users. */
static void deactivate(LADSPA_Handle h)
{
	struct filter *f = h;
	ylp_voice_destroy(f->voice);
	f->voice = NULL;
	f->pos = 0;
	memset(f->input, 0, sizeof(f->input));
	memset(f->output, 0, sizeof(f->output));
}

static void activate(LADSPA_Handle h)
{
	struct filter *f = h;
	if (!f->voice)
		f->voice = ylp_voice_create(NULL, 0);
	/* LADSPA has no error return on reactivation. Fail closed. */
	f->failed = !f->voice;
	if (f->port[LATENCY])
		*f->port[LATENCY] = f->latency;
}

static int16_t pcm(float v)
{
	if (!isfinite(v))
		return 0;
	if (v >= INT16_MAX / 32768.0f)
		return INT16_MAX;
	if (v <= -1)
		return INT16_MIN;
	return (int16_t)lrintf(v * 32768);
}

static void process(LADSPA_Handle h, unsigned long n)
{
	struct filter *f = h;
	float **p = f->port;
	if (p[LATENCY])
		*p[LATENCY] = f->latency;

	/* Drain the previous hop while filling the next one. The extra hop
	 * of latency is constant across all quantum sizes and changes. */
	unsigned long i = 0;
	while (i < n && !f->failed) {
		for (unsigned ch = 0; ch < 3; ch++)
			f->input[3 * f->pos + ch] = pcm(p[ch][i]);
		p[MONO][i++] = f->output[f->pos] / 32768.0f;
		if (++f->pos == HOP) {
			f->pos = 0;
			if (ylp_voice_process(f->voice, f->input, f->output))
				f->failed = true;
		}
	}
	if (i < n)
		memset(p[MONO] + i, 0, (n - i) * sizeof(float));
}

static void cleanup(LADSPA_Handle h)
{
	deactivate(h);
	free(h);
}

static const LADSPA_Descriptor filter = {
	.UniqueID = 885019,
	.Label = "ylp_voice",
	.Name = "YLP-W00 three-microphone voice capture",
	.Maker = "YLP",
	.Copyright = "LGPL-2.1-or-later",
	.PortCount = PORTS,
	.PortDescriptors = (const LADSPA_PortDescriptor[]) {
		LADSPA_PORT_AUDIO | LADSPA_PORT_INPUT,
		LADSPA_PORT_AUDIO | LADSPA_PORT_INPUT,
		LADSPA_PORT_AUDIO | LADSPA_PORT_INPUT,
		LADSPA_PORT_AUDIO | LADSPA_PORT_OUTPUT,
		LADSPA_PORT_CONTROL | LADSPA_PORT_OUTPUT,
	},
	.PortNames = (const char *[]) { "AUX0", "AUX1", "AUX2", "MONO", "latency" },
	.PortRangeHints = (const LADSPA_PortRangeHint[PORTS]) {
		[LATENCY] = { LADSPA_HINT_INTEGER | LADSPA_HINT_BOUNDED_BELOW |
			LADSPA_HINT_BOUNDED_ABOVE, 0, 4 * HOP },
	},
	.instantiate = create,
	.connect_port = connect_port,
	.activate = activate,
	.run = process,
	.deactivate = deactivate,
	.cleanup = cleanup,
};

const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
	return index ? NULL : &filter;
}
