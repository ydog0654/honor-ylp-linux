/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "ylp-voice.h"

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error ylp-voice raw PCM requires a little-endian host
#endif

static int run(struct ylp_voice *s, bool stream, bool levels)
{
	size_t skip = stream ? 0 : (size_t)lroundf(ylp_voice_latency(s));
	size_t pending = 0;
	bool eof = false;
	do {
		int16_t in[3 * YLP_VOICE_FRAME] = {0};
		int16_t out[YLP_VOICE_FRAME];
		if (!eof) {
			size_t bytes = fread(in, 1, sizeof(in), stdin);
			if (ferror(stdin))
				return -1;
			if (bytes % (3 * sizeof(int16_t))) {
				errno = EINVAL;
				return -1;
			}
			pending += bytes / (3 * sizeof(int16_t));
			eof = feof(stdin);
			if (!pending && eof)
				break;
		}
		if (ylp_voice_process(s, in, out))
			return -1;
		size_t start = skip < YLP_VOICE_FRAME ? skip : YLP_VOICE_FRAME;
		skip -= start;
		size_t count = YLP_VOICE_FRAME - start;
		if (count > pending)
			count = pending;
		if (fwrite(out + start, sizeof(*out), count, stdout) != count)
			return -1;
		if (levels && count) {
			struct ylp_voice_levels info;
			if (ylp_voice_get_levels(s, &info) ||
			    fprintf(stderr, "level %.6f %.6f %.6f %u\n",
				    info.vad, info.gain, info.fill, info.hold) < 0)
				return -1;
		}
		pending -= count;
	} while (!eof || pending);
	return 0;
}

int main(int argc, char **argv)
{
	unsigned flags = 0;
	const char *path = NULL;
	bool stream = false, levels = false;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--cal") && !path && i+1 < argc)
			path = argv[++i];
		else if (!strcmp(argv[i], "--no-ns"))
			flags |= YLP_NO_NS;
		else if (!strcmp(argv[i], "--no-agc"))
			flags |= YLP_NO_AGC;
		else if (!strcmp(argv[i], "--levels"))
			levels = true;
		else if (!strcmp(argv[i], "--stream"))
			stream = true;
		else {
			fprintf(stderr, "usage: ylp-voice [--cal FILE] "
				"[--no-ns] [--no-agc] [--stream] [--levels]\n"
				"48 kHz S16_LE, stdin AMIC3/1/5 interleaved, stdout mono\n");
			return strcmp(argv[i], "--help") ? 2 : 0;
		}
	}
	if (levels && (stream || path || flags)) {
		fprintf(stderr, "ylp-voice: --levels requires aligned, uncalibrated NS + AGC\n");
		return 2;
	}
	struct ylp_voice *s = ylp_voice_create(path, flags);
	if (!s) {
		perror("ylp-voice: options, calibration or RNNoise");
		return 1;
	}
	fprintf(stderr, "ylp-voice: %s, latency %.3f samples, %s\n",
		path ? "calibrated array" : "three-channel spectral mask",
		ylp_voice_latency(s), stream ? "causal" : "aligned");
	setbuf(stdin, NULL);
	setbuf(stdout, NULL);
	int rc = run(s, stream, levels);
	if (rc)
		perror("ylp-voice: PCM processing");
	ylp_voice_destroy(s);
	return rc ? 1 : 0;
}
