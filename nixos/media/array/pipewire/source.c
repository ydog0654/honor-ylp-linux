/* SPDX-License-Identifier: MIT */
/* Live S16_LE input, one stream and a single clock correction for all slots. */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/utils/dll.h>
#include <spa/utils/result.h>

enum { RATE = 48000, PERIOD = 1920, LIMIT = 6 * PERIOD };

struct source {
	struct pw_main_loop *loop;
	struct pw_stream *stream;
	struct spa_dll dll;
	unsigned char fifo[LIMIT * 6];
	unsigned stride, used, phase, startup;
	bool active, primed, quitting;
	int status;
};

static void finish(struct source *s, const char *error)
{
	if (s->quitting)
		return;
	s->quitting = true;
	if (error) {
		fprintf(stderr, "ylp-pw-source: %s\n", error);
		s->status = 1;
	}
	pw_main_loop_quit(s->loop);
}

static void stop(void *data, int sig)
{
	(void)sig;
	finish(data, NULL);
}

/* Paused sources have no consumer. Keep draining the live pipe, retaining
 * the byte phase only, so a new link starts with a complete, fresh frame. */
static void input(void *data, int fd, uint32_t mask)
{
	struct source *s = data;
	unsigned char buf[PERIOD * 6];
	ssize_t n = read(fd, buf, PERIOD * s->stride);
	if (n < 0) {
		if (errno != EINTR && errno != EAGAIN)
			finish(s, strerror(errno));
		return;
	}
	if (!n || (mask & SPA_IO_ERR)) {
		finish(s, mask & SPA_IO_ERR ? "pipe error" : s->phase ? "partial PCM frame" : NULL);
		return;
	}
	unsigned skip = (s->stride - s->phase) % s->stride;
	s->phase = (s->phase + n) % s->stride;
	if (!s->active)
		return;
	if (s->used)
		skip = 0;
	if (n <= skip)
		return;
	if (n - skip > LIMIT * s->stride - s->used) {
		finish(s, "live FIFO overrun");
		return;
	}
	memcpy(s->fifo + s->used, buf + skip, n - skip);
	s->used += n - skip;
}

static void state(void *data, enum pw_stream_state old, enum pw_stream_state next,
		  const char *error)
{
	struct source *s = data;
	if (next == PW_STREAM_STATE_ERROR || next == PW_STREAM_STATE_UNCONNECTED) {
		finish(s, error ? error : "PipeWire disconnected");
		return;
	}
	if (old == PW_STREAM_STATE_STREAMING)
		pw_stream_flush(s->stream, false);
	s->active = next == PW_STREAM_STATE_STREAMING;
	s->used = 0;
	s->startup = 0;
	s->primed = false;
	spa_dll_init(&s->dll);
}

/* Called on the same main loop as input(). No file I/O or waiting here. */
static void process(void *data)
{
	struct source *s = data;
	struct pw_buffer *b = pw_stream_dequeue_buffer(s->stream);
	if (!b)
		return;
	struct spa_data *d = &b->buffer->datas[0];
	uint64_t frames = b->requested ? b->requested : 480;
	if (!d->data || frames > d->maxsize / s->stride || frames > LIMIT - PERIOD) {
		finish(s, "invalid buffer or quantum");
		return;
	}
	unsigned bytes = frames * s->stride;
	if (!s->primed && s->used < bytes + PERIOD * s->stride) {
		s->startup += frames;
		if (s->startup > RATE) {
			finish(s, "no PCM during startup");
			return;
		}
		memset(d->data, 0, bytes);
	} else {
		if (s->used < bytes) {
			finish(s, "live FIFO underrun");
			return;
		}
		s->primed = true;
		memcpy(d->data, s->fifo, bytes);
		s->used -= bytes;
		memmove(s->fifo, s->fifo + bytes, s->used);

		/* Smooth the 40 ms input bursts. Correct both clock domains via
		 * the PipeWire adapter, never slip a frame on an individual slot. */
		double error = 1.5 * PERIOD - (double)s->used / s->stride;
		spa_dll_set_bw(&s->dll, SPA_DLL_BW_MIN, frames, RATE);
		double ratio = 1.0 / spa_dll_update(&s->dll, error);
		int rc = pw_stream_set_rate(s->stream, SPA_CLAMP(ratio, 0.998, 1.002));
		if (rc < 0 && rc != -ENOTSUP) {
			finish(s, spa_strerror(rc));
			return;
		}
	}
	d->chunk->offset = 0;
	d->chunk->size = bytes;
	d->chunk->stride = s->stride;
	b->size = frames;
	if (pw_stream_queue_buffer(s->stream, b) < 0)
		finish(s, "cannot queue source buffer");
}

static const struct pw_stream_events events = {
	.version = PW_VERSION_STREAM_EVENTS,
	.state_changed = state,
	.process = process,
};

int main(int argc, char **argv)
{
	if (argc != 2 || (strcmp(argv[1], "raw") && strcmp(argv[1], "voice"))) {
		fputs("usage: ylp-pw-source raw|voice\n", stderr);
		return 2;
	}
	bool raw = !strcmp(argv[1], "raw");
	struct source s = { .stride = raw ? 6 : 2 };
	struct spa_audio_info_raw audio = {
		.format = SPA_AUDIO_FORMAT_S16_LE, .rate = RATE, .channels = raw ? 3 : 1,
		.position = { raw ? SPA_AUDIO_CHANNEL_AUX0 : SPA_AUDIO_CHANNEL_MONO,
			      SPA_AUDIO_CHANNEL_AUX1, SPA_AUDIO_CHANNEL_AUX2 },
	};
	uint8_t pod[1024];
	struct spa_pod_builder builder = SPA_POD_BUILDER_INIT(pod, sizeof(pod));
	const struct spa_pod *format = spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &audio);
	int flags = fcntl(STDIN_FILENO, F_GETFL);
	if (flags < 0 || fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK) < 0) {
		perror("ylp-pw-source: stdin");
		return 1;
	}
	setenv("PIPEWIRE_AUTOCONNECT", "false", 1);
	pw_init(NULL, NULL);
	s.loop = pw_main_loop_new(NULL);
	if (!s.loop) {
		perror("ylp-pw-source: main loop");
		return 1;
	}
	struct pw_loop *loop = pw_main_loop_get_loop(s.loop);
	struct spa_source *io = pw_loop_add_io(loop, STDIN_FILENO, SPA_IO_IN | SPA_IO_HUP | SPA_IO_ERR,
					      false, input, &s);
	struct spa_source *term = pw_loop_add_signal(loop, SIGTERM, stop, &s);
	struct spa_source *intr = pw_loop_add_signal(loop, SIGINT, stop, &s);
	const char *name = raw ? "ylp.mic3.raw" : "ylp.mic3.voice";
	s.stream = pw_stream_new_simple(loop, name, pw_properties_new(
		PW_KEY_MEDIA_CLASS, "Audio/Source", PW_KEY_NODE_NAME, name,
		PW_KEY_NODE_DESCRIPTION, raw ? "YLP-W00 AMIC3/1/5" : "YLP-W00 Voice",
		PW_KEY_NODE_AUTOCONNECT, "false", PW_KEY_NODE_VIRTUAL, "true",
		PW_KEY_PRIORITY_SESSION, "1", PW_KEY_STREAM_IS_LIVE, "true",
		PW_KEY_STREAM_DONT_REMIX, "true", "channelmix.disable", "true",
		PW_KEY_AUDIO_RATE, "48000", PW_KEY_AUDIO_CHANNELS, raw ? "3" : "1",
		"audio.position", raw ? "[ AUX0 AUX1 AUX2 ]" : "[ MONO ]",
		"adapter.auto-port-config", "{ mode = dsp position = preserve }",
		NULL), &events, &s);
	if (!s.stream || !io || !term || !intr || !format) {
		finish(&s, "source setup failed");
	} else {
		int rc = pw_stream_connect(s.stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
					   PW_STREAM_FLAG_MAP_BUFFERS, &format, 1);
		if (rc >= 0 && !s.quitting)
			rc = pw_main_loop_run(s.loop);
		if (rc < 0)
			finish(&s, spa_strerror(rc));
	}
	s.quitting = true;
	if (io) pw_loop_destroy_source(loop, io);
	if (term) pw_loop_destroy_source(loop, term);
	if (intr) pw_loop_destroy_source(loop, intr);
	if (s.stream) pw_stream_destroy(s.stream);
	pw_main_loop_destroy(s.loop);
	pw_deinit();
	return s.status;
}
