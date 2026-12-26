// SPDX-License-Identifier: LGPL-2.1-or-later
/* YLP-W00, AP stereo only. See verified/resources/speaker-sp4-*.md. */
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "ladspa.h"

enum { LEFT, RIGHT, OUT_L, OUT_R, STANDARD, LATENCY, PORTS };
enum { RATE = 48000, FADE = RATE / 50, TICK = 8, HOLD = 24, BANDS = 4,
       BEFORE = 6, EQ1 = 8, AFTER = 6, QUIET = 960, TAIL = 200 };

struct coeff {
	double b0, b1, b2, a1, a2;
};

struct history {
	double z1, z2;
};

/* Pole Q (not the RBJ peaking parameter). For a bell change only the
 * damping of the zeros. Coefficients are designed once at graph creation.
 */
enum shape { HIGH_PASS, LOW_PASS, ALL_PASS, BELL };

static struct coeff design(enum shape type, double hz, double q, double db)
{
	double w = 6.283185307179586 * hz / RATE;
	double c = cos(w), a = sin(w) / (2 * q), s = 1 / (1 + a);
	struct coeff b = { .a1 = -2 * c * s, .a2 = (1 - a) * s };

	switch (type) {
	case HIGH_PASS:
		b.b0 = b.b2 = (1 + c) * s / 2;
		b.b1 = -2 * b.b0;
		break;
	case LOW_PASS:
		b.b0 = b.b2 = (1 - c) * s / 2;
		b.b1 = 2 * b.b0;
		break;
	case ALL_PASS:
		b.b0 = b.a2;
		b.b1 = b.a1;
		b.b2 = 1;
		break;
	case BELL:
		a *= pow(10, db / 20);
		b.b0 = (1 + a) * s;
		b.b1 = b.a1;
		b.b2 = (1 - a) * s;
		break;
	}
	return b;
}

static inline double run(const struct coeff *b, struct history *z, double x)
{
	double y = x * b->b0 + z->z1;

	z->z1 = x * b->b1 - y * b->a1 + z->z2;
	z->z2 = x * b->b2 - y * b->a2;
	return y;
}

/* Only used on finite DSP values after input validation. Avoid
 * repeated libm calls on the audio thread without fast-math. */
static inline double maximum(double a, double b) { return a > b ? a : b; }
static inline double minimum(double a, double b) { return a < b ? a : b; }

#include "mec.h"
#include "piano.h"

enum { SLICE = RATE / 1000, PREVIEW = 2 * SLICE,
       ADVANCE = P_DELAY, SPAN = WINDOW - ADVANCE, GROUP = WINDOW / SPAN,
       DELAY = PREVIEW + X_DELAY + V_DELAY + 2*P_DELAY - ADVANCE };

_Static_assert(WINDOW % SPAN == 0 && SPAN > 1 && P_DELAY < WINDOW &&
	       PREVIEW % DIV == 0 && ADVANCE % DIV == 0 && ADVANCE / DIV < 121, "invalid Piano schedule");

struct correction {
	double base, extra;
};

struct guard {
	struct predictor predictor, correction;
	struct peak_hold predicted, slope, bass, rest;
	double low, high;
	double previous, movement, change;
	bool tracking;
	struct peak_hold hold, reference, excursion, difference, before_hp, after_hp;
	double dry, model;
	double before, after;
	struct correction queue[PREVIEW];
	unsigned int pos;
	double peak, delta, limit, gain, step;
};

struct split {
	struct coeff lp, ap;
};

struct crossover {
	struct history lp[2], ap;
};

struct envelope {
	double peak, window, last;
	double request, db, gain, step, linear;
	bool adjusting;
	struct history smooth;
};

struct lift {
	double weight, target, step;
};

struct path {
	struct history pre[1 + EQ1], align[2];
	struct envelope band[BANDS];
	struct crossover mid, low, high;
};

struct channel {
	struct mec mec;
	struct guard guard;
	struct history extra[AFTER], post[AFTER];
	struct lift lift;
	struct path base, quiet;
	bool active;
	unsigned int tick, hold, silent, fade;
};

struct tone {
	float *ports[PORTS];
	struct coeff pre[2][BEFORE], full[2][EQ1], post[2][AFTER], smooth, direct, abe[5];
	struct piano_coeff piano;
	struct piano stage[STAGES];
	struct history shared[5];
	struct mec_coeff mec;
	struct split mid, low, high;
	struct channel channel[2];
	double attack[BANDS], release[BANDS], bass_trim, recovery;
	double gain, relax;
	unsigned int mix, primed, sum_silent;
	bool supported, started;
};

static struct split crossover(double hz)
{
	const double q = sqrt(0.5);

	return (struct split) { design(LOW_PASS, hz, q, 0), design(ALL_PASS, hz, q, 0) };
}

static void equalizers(struct tone *t)
{
	/* The alternate path replaces the small V3 bell, never stacks it.
	 * Retain the conservative two-pole-pair HP and V3 low-band trim.
	 */
	t->bass_trim = pow(10, -2.0 / 20);
	t->direct = design(BELL, 150, 6, 7);
	t->abe[0] = design(HIGH_PASS, 60, sqrt(0.5), 0);
	t->abe[1] = design(LOW_PASS, 3500, sqrt(0.5), 0);
	t->abe[2] = design(HIGH_PASS, 50, sqrt(0.5), 0);
	t->abe[3] = design(HIGH_PASS, 400, sqrt(0.5), 0);
	t->abe[4] = design(LOW_PASS, 600, sqrt(0.5), 0);
	for (int ch = 0; ch < 2; ++ch) {
		t->pre[ch][0] = design(BELL, 150, 6, 0.5);
		t->pre[ch][1] = design(HIGH_PASS, 75, 0.64364, 0);
		t->pre[ch][2] = design(HIGH_PASS, 75, 1.55389, 0);
	}
	t->pre[0][3] = design(BELL, 538, 3.96829, -2);
	t->pre[0][4] = design(BELL, 640, 4.45094, -1);
	t->pre[0][5] = design(BELL, 450, 2.52904, -5);
	t->pre[1][3] = design(BELL, 570, 3.17427, -2);
	t->pre[1][4] = design(BELL, 500, 4.76252, -2);
	t->pre[1][5] = (struct coeff) { .b0 = 1 };

	/* Quiet target only, in SP4 EQ1 order. Each shelf has different
	 * pole and zero frequencies. Do not stack either bank on the other. */
	t->full[0][0] = t->pre[0][1];
	t->full[0][1] = t->pre[0][2];
	t->full[0][2] = t->pre[0][3];
	t->full[0][3] = t->pre[0][4];
	t->full[0][4] = section(RATE, 260.0000946, 1.00000033,
				275.4026081, 0.99999954, 1.0010259971);
	t->full[0][5] = t->pre[0][5];
	t->full[0][6] = design(BELL, 1600, 4.46636694, 3);
	t->full[1][0] = t->pre[1][1];
	t->full[1][1] = t->pre[1][2];
	t->full[1][2] = design(BELL, 1180, 5.97583994, 2);
	t->full[1][3] = section(RATE, 260.0000946, 1.00000033,
				267.5905539, 0.99999982, 1.0005053654);
	t->full[1][4] = design(BELL, 3400, 3.86525747, 3);
	t->full[1][5] = t->pre[1][3];
	t->full[1][6] = design(BELL, 10000, 2.17850487, 1);
	t->full[1][7] = t->pre[1][4];

	/* EQ2 as a bank. The 9 kHz bell partially fills adjacent notches.
	 * Never apply it separately. Both complete banks stay below unity.
	 */
	t->post[0][0] = design(BELL, 11200, 1.82011, -13);
	t->post[0][1] = design(BELL, 2300, 2.19197, -1);
	t->post[0][2] = design(BELL, 6500, 2.50147, -1.8);
	t->post[0][3] = design(BELL, 700, 1.41366, -3);
	t->post[0][4] = design(BELL, 9000, 3.11414, 4);
	t->post[0][5] = design(BELL, 7000, 1.09040, -10);
	t->post[1][0] = design(BELL, 7270, 1.66581, -9);
	t->post[1][1] = design(BELL, 470, 2.00344, -6);
	t->post[1][2] = design(BELL, 11600, 4.40279, -7);
	t->post[1][3] = design(BELL, 6500, 3.70846, -1.5);
	t->post[1][4] = design(BELL, 750, 2.51965, -4);
	t->post[1][5] = design(BELL, 600, 2.82878, -3);
}

/* LR4 low pass and its phase-matched complement. */
static void split(const struct split *f, struct crossover *z, double x,
		  double *low, double *high)
{
	*low = run(&f->lp, &z->lp[1], run(&f->lp, &z->lp[0], x));
	*high = run(&f->ap, &z->ap, x) - *low;
}

struct curve {
	double x[7], y[2][7];
	double radius, makeup, attack_ms, release_ms;
};

static const struct curve curves[BANDS] = {
	{ {0,-15,-24,-40,-60,-75,-120},
	  {{-6,-13,-18,-30,-48,-77,-120}, {-6,-13,-19,-33,-53,-75,-120}}, 4, 2, 20, 37.5 },
	{ {0,-15,-24,-40,-60,-75,-120},
	  {{-5,-14,-19,-34,-53,-78,-120}, {-6,-14,-19,-33,-53,-75,-120}}, 2.5, 1, 2.5, 37.5 },
	{ {0,-15,-24,-40,-70,-80,-120},
	  {{-5,-14,-18,-33,-60,-80,-120}, {-5,-14,-18,-33,-60,-80,-120}}, 5, -2, 1.5, 50 },
	{ {0,-12,-24,-40,-70,-80,-120},
	  {{-5,-11,-20,-33,-62,-80,-120}, {-5,-11,-20,-33,-62,-80,-120}}, 10, 0.5, 1.25, 50 },
};

static double curve_gain(const struct curve *c, int ch, double db)
{
	const double *x = c->x, *y = c->y[ch];
	int i = 1;

	while (i < 6 && db < x[i])
		++i;
	double slope = (y[i] - y[i-1]) / (x[i] - x[i-1]);
	double out = y[i] + slope * (db - x[i]);

	/* Tangent quadratic joins. Shorten overlapping B4 knees locally so
	 * the gain is continuous even for quiet signals near -70 dB.
	 */
	for (int k = i - 1; k <= i; ++k) {
		if (k == 0 || k == 6)
			continue;
		double gap = minimum(x[k-1] - x[k], x[k] - x[k+1]);
		double r = minimum(c->radius, gap / 2);
		if (fabs(db - x[k]) >= r)
			continue;
		double hi = (y[k-1] - y[k]) / (x[k-1] - x[k]);
		double lo = (y[k] - y[k+1]) / (x[k] - x[k+1]);
		double u = db - x[k] + r;
		out = y[k] + lo * (u - r) + (hi - lo) * u * u / (4 * r);
		break;
	}
	return out - db + c->makeup;
}

/* Every 8 input frames, interpolate the next gain without lookahead.
 * Filter the delta from unity so a reset never starts at zero gain.
 */
static void update(struct tone *t, struct envelope *e, int band, int ch,
		   bool rotate, bool quiet)
{
	double last = e->last;
	if (rotate) {
		e->last = e->window;
		e->window = 0;
	} else {
		e->window = maximum(e->window, e->peak);
	}
	e->last = maximum(e->last, e->peak);
	e->peak = 0;
	/* The request is constant while the detector holds the peak.
	 * Keep advancing the attack/release and interpolation clocks. */
	if (e->last != last || !last) {
		double db = 20 * log10(maximum(e->last, 17.0 / 16777216));
		e->request = curve_gain(&curves[band], ch, db);
	}
	/* A positive request can release earlier attenuation on the base
	 * path. Clamp the resulting dB state, not the release destination.
	 * Never bank a positive gain against the next attack. */
	double target = e->request;
	if (!e->adjusting && !e->db && (!target || (!quiet && target > 0)))
		return;
	double old = e->db;
	double speed = target < e->db ? t->attack[band] : t->release[band];

	e->db += (target - e->db) * speed;
	if (fabs(target - e->db) < 1e-9)
		e->db = target;
	if (!quiet)
		e->db = minimum(0, e->db);
	/* Stop the 500 Hz control filter decaying into subnormals after a
	 * loud passage, even when programme audio never falls silent. */
	if (e->db == 0 && fabs(e->gain) < 1e-15 &&
	    fabs(e->smooth.z1) < 1e-15 && fabs(e->smooth.z2) < 1e-15) {
		e->gain = e->step = e->linear = 0;
		e->adjusting = false;
		e->smooth = (struct history) {0};
	} else {
		if (old != e->db || !e->adjusting)
			e->linear = pow(10, e->db / 20) - 1;
		e->step = (e->linear - e->gain) / TICK;
		e->adjusting = true;
	}
}

static double band_gain(struct tone *t, struct envelope *e, double sample, bool quiet)
{
	e->peak = maximum(e->peak, fabs(sample));
	if (!e->adjusting)
		return 1;
	e->gain += e->step;
	double g = maximum(0, 1 + run(&t->smooth, &e->smooth, e->gain));
	return quiet ? g : minimum(1, g);
}

/* Keep the broadband impulse bounds as fallbacks. For the signed
 * correction d, also measure its SPC prediction and peak first
 * difference. The absolute sum of (SIBIL-1)/(1-z^-1) bounds the
 * unknown SIBIL contribution by 1.43 times that difference. Similarly
 * split the excursion shelf into its DC gain and a first difference.
 * See costs() in test-profile.c. These are feed-forward estimates over
 * held windows, not feedback from either downstream limiter. */
static const double x_cost = 1.78 * 1.04;
static const double v_cost = 1.78 * 1.73 * 2.05;

static double weight_limit(double x, double v, double dx, double dv)
{
	return minimum(dx > x ? x/dx : 1, dv > v ? v/dv : 1);
}

/* Relax the broadband estimate only where the actual first band
 * dominates. Keep the old budget at/below half power through the HP. */
static double support(double low, double high, double hp)
{
	if (low <= high || 2*hp*hp <= 1)
		return 0;
	double ratio = high / low;
	return (1 - ratio*ratio) * (2*hp*hp - 1);
}

static double allowance(double peak, double dry, double model, double delta,
			double predicted, double slope, double bass)
{
	if (peak >= v_knee || model >= x_knee || !dry)
		return 0;
	double share = dry / peak;
	double x = (x_knee - model) * share;
	double v = (v_knee - peak) * share;
	double broad = weight_limit(x, v, x_cost * delta, v_cost * delta);
	if (!bass || broad == 1)
		return broad;

	/* Normalize a slice ramp to [0,1]. Its slope adds at most D/48
	 * to the first difference. Decompose the ramp as 1/2 +/- 1/2:
	 * for the centre use the actual signed prediction, for the
	 * variable part retain the full detector impulse estimate. */
	double rate = slope + delta/SLICE;
	double sibil = 1.43 * rate;
	double shelf = maximum(delta, 0.399 * delta + 6.10 * rate);
	double dx = minimum(x_cost * delta, (predicted + 1.04*delta)/2 + 1.04*sibil);
	double dv = minimum(v_cost * delta, 2.05 * (shelf + 1.73*sibil));
	double narrow = weight_limit(x, v, dx, dv);
	return broad + bass*(narrow - broad);
}

/* Preview each 1 ms slice and its successor. Both ends of the ramp are
 * bounded by the slice's own limit, even on a single full-scale impulse.
 * The proxy sees the undelayed base before Piano. The original MEC still
 * measures the actual mix after the relevant Piano stage in each case. */
static double guarded(struct guard *g, const struct mec_coeff *m,
		      double input, double base, double extra, double relax)
{
	bool tick = g->pos % DIV == 0;
	double model = predict(m, &g->predictor, base, tick);
	if (extra)
		g->tracking = true;
	double change = g->tracking ? predict(m, &g->correction, extra, tick) : 0;
	g->movement = maximum(g->movement, fabs(extra - g->previous));
	g->previous = extra;
	g->change = maximum(g->change, fabs(change));
	g->model = maximum(g->model, fabs(model));
	g->dry = maximum(g->dry, fabs(base));
	struct correction delayed = g->queue[g->pos];
	double out = delayed.base + g->gain * delayed.extra;
	g->queue[g->pos] = (struct correction) {base, extra};
	g->gain = maximum(0, minimum(1, g->gain + g->step));
	g->peak = maximum(g->peak, maximum(fabs(input), fabs(base)));
	g->delta = maximum(g->delta, fabs(extra));
	if (++g->pos % SLICE == 0) {
		/* All ratios use synchronous 20 ms rotations. */
		double peak = hold_peak(&g->hold, g->peak, 20);
		double dry = hold_peak(&g->reference, g->dry, 20);
		double excursion = hold_peak(&g->excursion, g->model, 20);
		double delta = hold_peak(&g->difference, g->delta, 20);
		double predicted = hold_peak(&g->predicted, g->change, 20);
		double slope = hold_peak(&g->slope, g->movement, 20);
		double low = hold_peak(&g->bass, g->low, 20);
		double high = hold_peak(&g->rest, g->high, 20);
		g->low = g->high = 0;
		/* The base can keep playing indefinitely after the
		 * correction has stopped. Drain its predictor without
		 * chasing subnormal tails. The peak holds keep rotating. */
		if (g->tracking && !g->delta && g->change < 1e-20) {
			g->correction = (struct predictor) {0};
			g->tracking = false;
		}
		g->movement = g->change = 0;
		g->dry = g->model = 0;
		/* When the two 75 Hz sections are rejecting most of the
		 * signal, don't let low-level makeup undo that rejection.
		 * Scale only the difference, never apply a second HP.
		 * Twenty ms covers a 40 Hz half-cycle. */
		double before = hold_peak(&g->before_hp, g->before, 20);
		double after = hold_peak(&g->after_hp, g->after, 20);
		double hp = after < before ? after / before : 1;
		double limit = hp * allowance(peak, dry, excursion, delta, predicted,
					    slope, support(low, high, hp));
		g->before = g->after = 0;
		/* Snap exactly to the constraint at the slice boundary, even
		 * after rounding in 48 steps down to zero. */
		g->gain = minimum(g->gain, g->limit);
		double end = minimum(g->limit, limit);
		g->step = (end - g->gain) / SLICE;
		if (g->step > 0)
			g->step *= relax;
		g->limit = limit;
		g->peak = g->delta = 0;
		if (g->pos == PREVIEW)
			g->pos = 0;
	}
	return out;
}

/* Only the ABE branch mixes channels. Use the original odd and even
 * terms inside the existing correction budget. No integer wraparound.
 */
static double common(struct tone *t, double left, double right)
{
	double x = 0.3*(left+right);
	/* A sustained side-only signal can leave both channels playing
	 * indefinitely after the common filter has decayed to silence. */
	if (x == 0) {
		if (t->sum_silent == WINDOW)
			return 0;
		if (++t->sum_silent == WINDOW) {
			for (int i = 0; i < 5; ++i)
				if (fabs(t->shared[i].z1) > 1e-20 || fabs(t->shared[i].z2) > 1e-20)
					t->sum_silent = 0;
			if (t->sum_silent == WINDOW) {
				memset(t->shared, 0, sizeof(t->shared));
				return 0;
			}
		}
	} else {
		t->sum_silent = 0;
	}
	for (int i = 0; i < 3; ++i)
		x = run(&t->abe[i], &t->shared[i], x);
	x += x*fabs(x)*(0.125 + 0.5*x);
	for (int i = 3; i < 5; ++i)
		x = run(&t->abe[i], &t->shared[i], x);
	return x;
}

static void divide(const struct tone *t, struct path *s, double x,
		   double bands[BANDS])
{
	double lo, hi;
	split(&t->mid, &s->mid, x, &lo, &hi);
	lo = run(&t->high.ap, &s->align[0], lo);
	hi = run(&t->low.ap, &s->align[1], hi);
	split(&t->low, &s->low, lo, &bands[0], &bands[1]);
	split(&t->high, &s->high, hi, &bands[2], &bands[3]);
}

static double front(struct tone *t, int ch, double x, double sum, double peak)
{
	struct channel *s = &t->channel[ch];
	double bands[BANDS], alt[BANDS], out = 0, extra = 0;
	double normal = run(&t->pre[ch][0], &s->base.pre[0], x);
	double direct = run(&t->direct, &s->quiet.pre[0], x);
	if (s->silent >= QUIET)
		sum *= maximum(0, 1 - (s->silent - QUIET + 1.0)/TAIL);
	direct = 1.2*(direct + sum);
	for (int i = 1; i < BEFORE-ch; ++i)
		normal = run(&t->pre[ch][i], &s->base.pre[i], normal);
	s->guard.before = maximum(s->guard.before, fabs(direct));
	for (int i = 0; i < 2; ++i)
		direct = run(&t->full[ch][i], &s->quiet.pre[i+1], direct);
	s->guard.after = maximum(s->guard.after, fabs(direct));
	for (int i = 2; i < EQ1-1+ch; ++i)
		direct = run(&t->full[ch][i], &s->quiet.pre[i+1], direct);
	divide(t, &s->base, normal, bands);
	divide(t, &s->quiet, direct, alt);
	/* Use the same four crossover signals as the independent DRC.
	 * Do not mistake cancellation across upper bands for silence. */
	s->guard.low = maximum(s->guard.low, fabs(alt[0]));
	s->guard.high = maximum(s->guard.high, fabs(alt[1]) + fabs(alt[2]) + fabs(alt[3]));

	/* The quiet path estimates its own levels after ABE and EQ1.
	 * Each net gain includes makeup once. Neither the base headroom
	 * trim nor the old partial lift belongs in the quiet target. */
	bool tick = ++s->tick == TICK;
	struct lift *l = &s->lift;
	l->weight += l->step;
	double want = 0;
	for (int j = 0; j < BANDS; ++j) {
		struct envelope *e = &s->base.band[j], *q = &s->quiet.band[j];
		double g = band_gain(t, e, bands[j], false);
		if (j == 0)
			g *= t->bass_trim;
		out += g * bands[j];
		extra += band_gain(t, q, alt[j], true) * alt[j];
		if (tick) {
			/* A 4 ms hold can miss consecutive absolute peaks
			 * near 75 Hz. Only the quiet B1 envelope spans two
			 * rotations, covering the 6.67 ms half-cycle. */
			bool rotate = s->hold % HOLD == 0;
			update(t, e, j, ch, rotate, false);
			update(t, q, j, ch, j ? rotate : s->hold == 2*HOLD, true);
			/* Fixed makeup alone must not open the noise floor.
			 * A positive dynamic request in any band qualifies. */
			double m = curves[j].makeup;
			want = maximum(want, (q->request-m) / fabs(m));
		}
	}
	extra = l->weight * (extra-out);
	if (tick) {
		want = minimum(1, want);
		double rate = want < l->target ? t->attack[0] : t->release[0];
		l->target += (want - l->target) * rate;
		if (fabs(want - l->target) < 1e-9)
			l->target = want;
		l->step = (l->target - l->weight) / TICK;
		s->tick = 0;
		s->hold = s->hold == 2*HOLD ? 1 : s->hold + 1;
	}
	for (int j = 0; j < AFTER; ++j) {
		out = run(&t->post[ch][j], &s->post[j], out);
		extra = run(&t->post[ch][j], &s->extra[j], extra);
	}
	if (tick && !l->target) {
		for (int i = 0; i < AFTER; ++i)
			if (fabs(s->extra[i].z1) < 1e-20 && fabs(s->extra[i].z2) < 1e-20)
				s->extra[i] = (struct history) {0};
	}
	return guarded(&s->guard, &t->mec, peak, out, extra, t->relax);
}

static bool playing(struct tone *t, int ch, double x)
{
	struct channel *s = &t->channel[ch];
	if (x != 0) {
		if (!s->active) {
			/* This side missed only zeros. Align both independent
			 * MEC detector clocks, including a mid-window join. */
			unsigned int r = t->stage[SIBIL].frame;
			unsigned int ahead = r < SPAN ? (GROUP-1)*r : WINDOW-r;
			s->mec.xi = ahead % X_DELAY;
			/* A join just after the burst skips a whole
			 * zero-valued 120-tick rotation. */
			s->mec.x.hold.count = ((ahead+DIV-1) / DIV) % 120;
			s->mec.v.hold.count = ADVANCE / DIV;
			/* SP4 smooths the dynamic dB change from zero, then adds
			 * fixed makeup. Store their sum, starting at makeup, but
			 * keep the previous linear interpolation point at unity. */
			for (int j = 0; j < BANDS; ++j)
				s->quiet.band[j].db = curves[j].makeup;
			s->active = true;
		}
		s->silent = 0;
	} else if (!s->active) {
		return false;
	} else {
		++s->silent;
	}
	/* Drain every lookahead before fading. Retire a channel once.
	 * Never route the common signal into an inactive side.
	 */
	if (s->silent > QUIET + DELAY) {
		if (++s->fade == TAIL) {
			*s = (struct channel) { .hold = 1 };
			for (int i = 0; i < STAGES; ++i) {
				struct piano *p = &t->stage[i];
				p->side[ch] = (struct piano_side) {0};
				if (i == MID)
					p->weight[ch] = (struct weight) {0};
				if (ch == LEFT)
					p->low = (struct history) {0};
			}
			if (!t->channel[1-ch].active) {
				t->sum_silent = WINDOW;
				memset(t->shared, 0, sizeof(t->shared));
				memset(t->stage, 0, sizeof(t->stage));
			}
			return false;
		}
	} else if (s->fade) {
		--s->fade;
	}
	return true;
}

/* Overlap both Piano delays. In the first 32 ticks render 16 outer
 * samples per tick. Their latest input is 16*r+15-480 <= r; store
 * the current input first for equality at r=31. At r=0 MID must
 * read the new SPC output at index 0. At r=31 MID must consume
 * the last old weight BEFORE its detector publishes the next one.
 * Outer weights only change at r=511, long after the burst. */
static void overlap(struct tone *t, double audio[2], const bool active[2])
{
	struct piano *outer = &t->stage[SIBIL], *inner = &t->stage[MID];
	unsigned int r = outer->frame;
	double out[2];

	detect(&t->piano, outer, SIBIL, audio, active);
	if (r == SPAN-1)
		render(&t->piano, inner, MID, r + ADVANCE, out, active);
	if (r < SPAN) {
		for (int j = 0; j < GROUP; ++j) {
			double pair[2];
			render(&t->piano, outer, SIBIL, GROUP*r+j, pair, active);
			for (int i = 0; i < 2; ++i)
				if (active[i])
					pair[i] = displacement(&t->mec, &t->channel[i].mec, pair[i]);
			detect(&t->piano, inner, MID, pair, active);
		}
	}
	if (r != SPAN-1)
		render(&t->piano, inner, MID, r + ADVANCE, out, active);
	for (int i = 0; i < 2; ++i)
		audio[i] = active[i] ? voltage(&t->mec, &t->channel[i].mec, out[i]) : 0;
}

static void stereo(struct tone *t, double audio[2])
{
	bool active[2];
	for (int i = 0; i < 2; ++i)
		active[i] = playing(t, i, audio[i]);
	if (!active[0] && !active[1])
		return;

	double peak = maximum(fabs(audio[0]), fabs(audio[1]));
	double sum = common(t, audio[0], audio[1]);
	for (int i = 0; i < 2; ++i)
		if (active[i])
			audio[i] = front(t, i, audio[i], sum, peak);
	overlap(t, audio, active);
	for (int i = 0; i < 2; ++i) {
		if (!active[i])
			continue;
		struct channel *s = &t->channel[i];
		if (s->fade)
			audio[i] *= (double)(TAIL - s->fade) / TAIL;
	}
}

static void reset(LADSPA_Handle handle)
{
	struct tone *t = handle;

	memset(t->channel, 0, sizeof(t->channel));
	memset(t->stage, 0, sizeof(t->stage));
	memset(t->shared, 0, sizeof(t->shared));
	t->channel[0].hold = t->channel[1].hold = 1;
	t->gain = 1;
	t->mix = t->primed = 0;
	t->sum_silent = WINDOW;
	t->started = false;
}

/* PipeWire samples the LADSPA latency output at graph activation. */
static void activate(LADSPA_Handle handle)
{
	struct tone *t = handle;
	reset(t);
	if (t->ports[LATENCY])
		*t->ports[LATENCY] = t->supported && *t->ports[STANDARD] >= 0.5f ? DELAY : 0;
}

static LADSPA_Handle create(const LADSPA_Descriptor *desc, unsigned long rate)
{
	(void)desc;
	struct tone *t = calloc(1, sizeof(*t));
	if (!t)
		return NULL;
	/* Keep the preceding volume graph available on foreign formats. */
	t->supported = rate == RATE;
	if (!t->supported)
		return t;
	equalizers(t);
	mec_init(&t->mec);
	piano_init(&t->piano);
	t->relax = 1 - exp(-1.0 / curves[0].release_ms);
	t->mid = crossover(1200);
	t->low = crossover(250);
	t->high = crossover(6000);
	t->smooth = design(LOW_PASS, 500, sqrt(0.5), 0);
	for (int i = 0; i < BANDS; ++i) {
		t->attack[i] = 1 - exp(-1000.0 * TICK / (RATE * curves[i].attack_ms));
		t->release[i] = 1 - exp(-1000.0 * TICK / (RATE * curves[i].release_ms));
	}
	t->recovery = 1 - exp(-1.0 / FADE);
	reset(t);
	return t;
}

static void connect_port(LADSPA_Handle h, unsigned long port, float *data)
{
	((struct tone *)h)->ports[port] = data;
}

static void process(LADSPA_Handle h, unsigned long n)
{
	struct tone *t = h;
	float **p = t->ports;
	bool on = t->supported && *p[STANDARD] >= 0.5f;
	const double rail = 32767.0 / 32768;
	unsigned long i = 0;

	if (!n)
		return;
	/* No undelayed duplicate attack on cold start. On a live switch
	 * leave dry intact until the entire wet pipeline is primed.
	 */
	if (!on && !t->mix && t->primed)
		reset(t);
	if (p[LATENCY])
		*p[LATENCY] = on ? DELAY : 0;
	for (; i < n && (on || t->mix); ++i) {
		double l = p[LEFT][i], r = p[RIGHT][i];

		if (!isfinite(l) || !isfinite(r)) {
			if (t->started)
				reset(t);
			p[OUT_L][i] = p[OUT_R][i] = 0;
			continue;
		}
		if (!t->started) {
			/* Cold start also applies immediately after a nonfinite
			 * input. Never leak dry data while the delay lines refill. */
			t->primed = DELAY;
			t->mix = FADE;
			t->started = true;
		}
		if (!on)
			--t->mix;
		else if (t->primed < DELAY)
			++t->primed;
		else if (t->mix < FADE)
			++t->mix;
		double wet = (double)t->mix / FADE;
		double audio[] = { l, r };
		stereo(t, audio);
		double a = audio[0], b = audio[1];
		double peak = maximum(fabs(a), fabs(b));

		t->gain += (1 - t->gain) * t->recovery;
		if (peak * t->gain > rail)
			t->gain = rail / peak;
		p[OUT_L][i] = (1 - wet) * l + wet * a * t->gain;
		p[OUT_R][i] = (1 - wet) * r + wet * b * t->gain;
		if (!on && !t->mix) {
			reset(t);
			t->started = true;
		}
	}
	if (i < n) {
		t->started = true;
		for (int ch = 0; ch < 2; ++ch)
			if (p[OUT_L + ch] != p[ch])
				memcpy(p[OUT_L + ch] + i, p[ch] + i, (n - i) * sizeof(float));
	}
}

static const LADSPA_Descriptor tone = {
	.UniqueID = 885018,
	.Label = "ylp_tone",
	.Name = "YLP-W00 stereo speaker EQ and dynamics",
	.Maker = "YLP",
	.Copyright = "LGPL-2.1-or-later",
	.PortCount = PORTS,
	.PortDescriptors = (const LADSPA_PortDescriptor[]) {
		LADSPA_PORT_AUDIO | LADSPA_PORT_INPUT,
		LADSPA_PORT_AUDIO | LADSPA_PORT_INPUT,
		LADSPA_PORT_AUDIO | LADSPA_PORT_OUTPUT,
		LADSPA_PORT_AUDIO | LADSPA_PORT_OUTPUT,
		LADSPA_PORT_CONTROL | LADSPA_PORT_INPUT,
		LADSPA_PORT_CONTROL | LADSPA_PORT_OUTPUT,
	},
	.PortNames = (const char *[]) { "L", "R", "OutL", "OutR", "Standard", "latency" },
	.PortRangeHints = (const LADSPA_PortRangeHint[PORTS]) {
		[STANDARD] = { LADSPA_HINT_TOGGLED | LADSPA_HINT_DEFAULT_0 |
			LADSPA_HINT_BOUNDED_BELOW | LADSPA_HINT_BOUNDED_ABOVE, 0, 1 },
		[LATENCY] = { LADSPA_HINT_INTEGER | LADSPA_HINT_BOUNDED_BELOW |
			LADSPA_HINT_BOUNDED_ABOVE, 0, DELAY },
	},
	.instantiate = create,
	.connect_port = connect_port,
	.activate = activate,
	.run = process,
	.deactivate = reset,
	.cleanup = free,
};

const LADSPA_Descriptor *ladspa_descriptor(unsigned long index)
{
	return index ? NULL : &tone;
}
