// SPDX-License-Identifier: LGPL-2.1-or-later
/* Verify the coefficients and curve implementation used by the plugin. */
#include <assert.h>
#include <complex.h>
#include <stdio.h>
#include "tone.c"

static double complex response(struct coeff c, double complex z)
{
	return (c.b0 + z * (c.b1 + z * c.b2)) / (1 + z * (c.a1 + z * c.a2));
}

static void spectral(const struct tone *t)
{
	double max = -100;

	for (int f = 1; f < RATE / 2; ++f) {
		double complex z = cexp(-I * 6.283185307179586 * f / RATE);
		double complex l = response(t->mid.lp, z);
		double complex a = response(t->low.lp, z);
		double complex b = response(t->high.lp, z);
		double complex u = response(t->low.ap, z);
		double complex v = response(t->mid.ap, z);
		double complex w = response(t->high.ap, z);
		double complex p = l*l*w, r = (v-l*l)*u;
		double complex bands[] = {p*a*a, p*(u-a*a), r*b*b, r*(w-b*b)};
		double complex sum = bands[0]+bands[1]+bands[2]+bands[3];

		assert(cabs(sum - u*v*w) < 1e-10 && fabs(cabs(sum)-1) < 1e-10);
		for (int ch = 0; ch < 2; ++ch) {
			double complex pre = 1, post = 1;
			for (int i = 0; i < BEFORE; ++i) pre *= response(t->pre[ch][i], z);
			for (int i = 0; i < AFTER; ++i) post *= response(t->post[ch][i], z);
			assert(cabs(post) < 1.00000001);
			/* Triangle bound for any frozen gain in [0,1] per band. */
			double limit = t->bass_trim * cabs(bands[0]);
			for (int i = 1; i < BANDS; ++i) limit += cabs(bands[i]);
			double bound = cabs(pre*post)*limit;
			assert(bound <= 1.00000001);
			if (f >= 20 && f <= 20000) max = fmax(max, 20 * log10(bound));
		}
	}
	printf("PASS uncompensated LR4, 1 Hz grid, 20 Hz..20 kHz frozen upper bound %.4f dB\n", max);
}

static void dynamics(void)
{
	for (int ch = 0; ch < 2; ++ch)
		for (int j = 0; j < BANDS; ++j) {
			double prev = -1e6;
			for (int i = -12000; i <= 200; ++i) {
				double db = i / 100.0;
				double gain = fmin(0, curve_gain(&curves[j], ch, db));
				assert(isfinite(gain) && gain <= 0);
				assert(db + gain >= prev && (i == -12000 || db + gain - prev <= 0.02001));
				prev = db + gain;
			}
		}
	puts("PASS four continuous monotone level curves on both channels");
}

static void transfer(const struct tone *t)
{
	const struct mec_coeff *m = &t->mec;
	const int freq[] = { 40, 150, 500, 795, 1200 };
	const double ref[] = { 0.574447, 0.463430, 0.562197, 0.724491, 0.348359 };

	for (int i = 0; i < 5; ++i) {
		double complex z = cexp(-I * 6.283185307179586 * freq[i] / RATE);
		double complex u = z*z*z*z;
		double x = 0.01103519835 * cabs(response(m->lp[0], z) * response(m->lp[1], z)
			 * response(m->model[0], u) * response(m->model[1], u));
		assert(fabs(x-ref[i]) < 0.000002);
		if (freq[i] == 150)
			assert(fabs(20*log10(cabs(response(t->direct, z))) - 7) < 1e-8);
		if (freq[i] == 500)
			assert(fabs(20*log10(cabs(response(m->shelf, z))) + 5.99) < 0.01);
	}
	assert(x_loss(0.2) == 0 && x_loss(0.3) == 0.5625);
	assert(fabs(x_loss(0.6) - 4.51545) < 0.00001);
	assert(v_loss(0.8) == 0 && v_loss(1) == 0.25);
	assert(fabs(v_loss(2) - 6.02060) < 0.00001);
	puts("PASS model response, contour, shelf and two soft knees");
}

static void predictors(const struct tone *t)
{
	struct mec s = {0};
	for (int period = 120; period <= 121; ++period) {
		for (int offset = 0; offset < period; offset += period-1) {
			struct peak_hold h = {0};
			int active = 0;
			for (int i = 0; i < 3*period; ++i)
				active += hold_peak(&h, i == offset, period) > 0;
			assert(active == (offset ? period : 2*period-1));
		}
	}
	for (int i = 0; i < 3000; ++i) {
		double x = displacement(&t->mec, &s, i ? 0 : 0.01);
		double v = voltage(&t->mec, &s, x);
		assert(x == (i == X_DELAY ? 0.01 : 0));
		assert(v == (i == X_DELAY + V_DELAY ? 0.01 : 0));
	}
	s = (struct mec) {0};
	double loss = 0;
	for (int i = 0; i < 12000; ++i) {
		double x = i < 1200 ? 2 : 0;
		double out = voltage(&t->mec, &s, x);
		if (i == V_DELAY) assert(fabs(out - 1) < 0.0001);
		double y = displacement(&t->mec, &s, x);
		if (i == 10079) {
			assert(s.x.hold.current == 0 && s.x.loss > 0);
			loss = s.x.loss;
		}
		if (i == 1199) {
			assert(fabs(s.v.loss - 6.0206) < 0.0001);
			assert(s.x.loss > 8 && fabs(y - 2*t->mec.floor) < 0.0002);
		}
	}
	/* The last 40 ms of release must follow the measured one-pole
	 * decay after the preceding hold finishes, independent of its phase. */
	assert(!s.v.loss && fabs(s.x.loss/loss - exp(-40/39.986)) < 0.0001);
	puts("PASS preview, rotation, voltage attack and model recovery");
}

/* Force the reference to run the voltage filter even at exact unity.
 * Cover each peak phase, the release tail and the next attack. */
static void control_wake(const struct tone *t)
{
	for (int phase = 0; phase < DIV; ++phase) {
		struct mec fast = {0}, always = {0};
		int wakes = 0;
		for (int i = 0; i < 10000; ++i) {
			bool idle = !fast.control_active;
			double x = i % 5000 == 400+phase ? 1.6 : 0.7;
			always.control_active = true;
			double a = voltage(&t->mec, &fast, x);
			double b = voltage(&t->mec, &always, x);
			assert(a == b && fast.v.loss == always.v.loss);
			if (idle && fast.control_active) {
				assert(i % 5000 == 403);
				++wakes;
			}
		}
		assert(wakes == 2 && !fast.control_active);
	}
	puts("PASS unity, four voltage peak phases, release and second attack");
}

/* Absolute impulse sums for the actual coefficient banks. A decimator
 * output at k uses sum_i m[i] * lp[4*k-4*i]. Interleave four histories
 * to include all four possible input phases in the same L1 bound. */
static void costs(const struct tone *t)
{
	struct history eq[STAGES][3] = {0}, shelf = {0};
	struct history lp[2] = {0}, phase[DIV][2] = {0};
	double bank[STAGES] = {0}, contour = 0, detector = 0;
	double sibil = 0, shelf_step = 0, sibil_cost = 0, shelf_cost = 0;
	double dc = creal(response(t->mec.shelf, 1));
	const struct mec_coeff *m = &t->mec;
	for (int i = 0; i < 16384; ++i) {
		double pulse = i == 0;
		for (int k = 0; k < STAGES; ++k) {
			double y = pulse;
			for (int j = 0; j < 3; ++j)
				y = run(&t->piano.eq[k][j], &eq[k][j], y);
			bank[k] += fabs(y);
			if (k == SIBIL) {
				sibil += y - pulse;
				sibil_cost += fabs(sibil);
			}
		}
		double h = run(&m->shelf, &shelf, pulse);
		contour += fabs(h);
		shelf_step += h - dc*pulse;
		shelf_cost += fabs(shelf_step);
		double x = run(&m->lp[0], &lp[0], pulse);
		x = run(&m->lp[1], &lp[1], x);
		struct history *z = phase[i % DIV];
		x = run(&m->model[0], &z[0], 0.01103519835*x);
		detector += fabs(run(&m->model[1], &z[1], x));
	}
	assert(sibil_cost < 1.43 && dc > 0 && dc < 0.399 && shelf_cost < 6.10);
	printf("PASS step residuals SIBIL %.7f shelf %.7f DC %.7f\n",
	       sibil_cost, shelf_cost, dc);
	assert(bank[SIBIL] < 1.78 && detector < 1.04);
	assert(contour < 1.73 && bank[MID] < 2.05);
	assert(bank[SIBIL]*detector < x_cost && bank[SIBIL]*contour*bank[MID] < v_cost);
	printf("PASS L1 sibil %.7f detector %.7f shelf %.7f mid %.7f\n",
	       bank[SIBIL], detector, contour, bank[MID]);
}

static void mixed(struct tone *t)
{
	const double w = 6.283185307179586 / RATE;
	double max_delta = 0;
	reset(t);
	for (int n = 0; n < RATE; ++n) {
		double level = n < 12000 ? 0.01 : n < 24000 ? 0.2 : n < 36000 ? 0.75 : 0.01;
		double a = level*(0.60*cos(150*w*n) + 0.30*sin(650*w*n) + 0.10*cos(5000*w*n));
		double b = level*(0.60*cos(150*w*n) - 0.40*cos(795*w*n));
		if (n == 18047)
			a = 1;
		double pair[] = {a,b};
		for (int i = 0; i < 2; ++i) {
			const struct guard *g = &t->channel[i].guard;
			struct correction q = g->queue[g->pos];
			double delta = q.extra * g->gain;
			assert(fabs(delta) <= v_knee / 2.05 + 1e-12);
			assert(fabs(q.base+delta) <= fmax(v_knee, fabs(q.base)) + 1e-12);
			if (n >= 18000+PREVIEW && n < 18048+PREVIEW)
				assert(fabs(delta) < 1e-12);
			max_delta = fmax(fabs(delta), max_delta);
		}
		stereo(t, pair);
		assert(isfinite(pair[0]) && isfinite(pair[1]));
	}
	assert(max_delta > 0.02);
	printf("PASS mixed signal, unilateral transient and return, max delta %.6f\n", max_delta);
	reset(t);
}

static void recovery(struct tone *t)
{
	struct envelope b[BANDS] = {0};
	assert(playing(t, LEFT, 0.01));
	for (int i = 0; i < BANDS; ++i) {
		struct envelope *q = &t->channel[LEFT].quiet.band[i];
		double m = curves[i].makeup;
		assert(q->db == m && !q->gain && !q->adjusting);
		q->peak = 0.01;
		update(t, q, i, LEFT, false, true);
		double expected = m + (curve_gain(&curves[i], LEFT, -40)-m)*t->release[i];
		assert(fabs(q->db - expected) < 1e-10);
		assert(fabs(q->step*TICK - (pow(10, expected/20)-1)) < 1e-12);
	}
	/* The base recovers towards the full request but cannot cross unity. */
	b[2].db = -1;
	b[2].adjusting = true;
	b[2].peak = 0.01;
	update(t, &b[2], 2, LEFT, false, false);
	assert(b[2].db > -1+t->release[2] && b[2].db < 0);
	b[2].db = -1e-6;
	update(t, &b[2], 2, LEFT, false, false);
	assert(!b[2].db && !b[2].linear);
	reset(t);
	puts("PASS first makeup, base release and unity ceiling");
}

static void correction(const struct tone *t)
{
	struct guard g = {0};
	assert(!allowance(0, 0, 0, 1, 0, 0, 1) && !allowance(0.1, 0, 0, 1, 0, 0, 1));
	assert(!allowance(v_knee, 0.1, 0, 1, 0, 0, 1));
	assert(!allowance(0.1, 0.1, x_knee, 1, 0, 0, 1));
	assert(!support(0, 0, 1) && !support(1, 2, 1) && !support(1, 0, 0.7));
	assert(support(1, 0, 1) == 1);
	double broad = allowance(0.1, 0.1, 0.05, 1, 0.46, 0.02, 0);
	double bass = allowance(0.1, 0.1, 0.05, 1, 0.46, 0.02, 1);
	assert(bass > broad && fabs(broad - (x_knee-0.05)/x_cost) < 1e-12);
	assert(allowance(0.1, 0.1, 0.05, 1, 0.46, 2, 1) == broad);
	assert(allowance(0.1, 0.1, 0.05, 1, 0.7, 0.02, 1) < bass);
	assert(allowance(0.8, 0.8, 0, 1, 0, 0, 1) < allowance(0.4, 0.4, 0, 1, 0, 0, 1));
	for (int i = 0; i < RATE; ++i) {
		const int hit = RATE/2 + SLICE - 1;
		double a = i < 3*RATE/4 ? 0.02 : 0.12;
		double y = guarded(&g, &t->mec, i == hit ? 1 : 0.01, 0.01, a, t->relax)
			 - (i >= PREVIEW ? 0.01 : 0);
		assert(y >= 0 && y <= x_knee / x_cost + 1e-12);
		if (i == 20000) assert(y > 0.0199);
		if (i == RATE-1) assert(y > 0.10 && y < 0.12);
		if (i >= hit + PREVIEW - SLICE+1 && i <= hit + PREVIEW + 19*SLICE)
			assert(y < 1e-12);
	}
	assert(g.tracking);
	for (int i = 0; i < RATE/2; ++i)
		guarded(&g, &t->mec, 0.01, 0.01, 0, t->relax);
	assert(!g.tracking && !g.predicted.current && !g.difference.current);
	guarded(&g, &t->mec, 0.01, 0.01, 0.01, t->relax);
	assert(g.tracking && g.change > 0);
	puts("PASS last-frame withdrawal and predictor tail drain/re-entry");
}

static void single(struct tone *t, double sample)
{
	double audio[] = {sample, 0};
	stereo(t, audio);
	assert(audio[1] == 0);
}

static void harmonics(struct tone *t)
{
	double x[3] = {0}, y[3] = {0};
	const double w = 6.283185307179586 * 250/RATE;
	for (int n = 0; n < 9600; ++n) {
		double sample = 0.1*cos(w*n);
		double shared = common(t, sample, sample);
		double direct = run(&t->direct, &t->channel[0].quiet.pre[0], sample);
		if (n < 4800)
			continue;
		for (int k = 0; k < 3; ++k) {
			double v = 1.2*(direct+shared);
			x[k] += v*cos(w*n*(k+1));
			y[k] += v*sin(w*n*(k+1));
		}
	}
	double fundamental = hypot(x[0], y[0]);
	assert(fabs(20*log10(fundamental/240) - 0.886) < 0.01);
	assert(fabs(20*log10(hypot(x[1], y[1])/fundamental) + 67.76) < 0.1);
	assert(fabs(20*log10(hypot(x[2], y[2])/fundamental) + 67.39) < 0.1);
	reset(t);
	for (int n = 0; n < 512; ++n)
		assert(!common(t, cos(w*n), -cos(w*n)));
	common(t, 0.5, 0.5);
	for (int n = 0; n < RATE; ++n)
		common(t, 0.25, -0.25);
	assert(t->sum_silent == WINDOW);
	puts("PASS isolated ABE fundamental, H2, H3 and anti-phase cancellation");
}

/* Serial reference. Both stages publish a decision only after the
 * current sample has consumed the old one. */
static void piano(const struct piano_coeff *p, struct piano *s, int stage,
		  double audio[2], const bool active[2])
{
	double pair[2];
	render(p, s, stage, s->frame, pair, active);
	detect(p, s, stage, audio, active);
	memcpy(audio, pair, sizeof(pair));
}

static void schedule(struct tone *t)
{
	const double w = 6.283185307179586 / RATE;
	/* Cover both halves of a window, including mid-group joins. */
	const int join[] = {0, SPAN-1, SPAN, SPAN+3, 93, 511};
	for (size_t k = 0; k < sizeof(join)/sizeof(*join); ++k) {
		struct piano ref[STAGES] = {0};
		struct mec mec[2] = {0};
		double buffer[ADVANCE][2] = {0};
		reset(t);
		for (int n = 0; n < RATE/2; ++n) {
			bool active[] = {playing(t, 0, 1), playing(t, 1, n >= join[k])};
			double v = n < 7601 ? 2 : n < 14500 ? 0.003 : 1.2;
			double a = v*(cos(w*650*n) + cos(w*5000*n)/24);
			double b = active[1] ? v*(cos(w*150*n) - sin(w*6900*n)) : 0;
			double input[] = {a,b}, serial[] = {a,b};
			overlap(t, input, active);
			piano(&t->piano, &ref[SIBIL], SIBIL, serial, active);
			for (int i = 0; i < 2; ++i)
				if (active[i])
					serial[i] = displacement(&t->mec, &mec[i], serial[i]);
			piano(&t->piano, &ref[MID], MID, serial, active);
			for (int i = 0; i < 2; ++i) {
				double y = active[i] ? voltage(&t->mec, &mec[i], serial[i]) : 0;
				assert(fabs(y - buffer[n % ADVANCE][i]) < 1e-12);
				buffer[n % ADVANCE][i] = input[i];
			}
		}
	}
	reset(t);
	puts("PASS serial Piano + MEC vs overlapped output, including late joins");
}

static void eq1(const struct tone *t)
{
	const int freq[] = {98, 150, 500, 1000, 7100, 10000};
	const double ref[][2] = {{2.85,2.35}, {2.10,1.62}, {-4.79,-2.97},
				 {-0.04,0.39}, {0.01,0.33}, {0,1.03}};
	for (int i = 0; i < 6; ++i) {
		double complex z = cexp(-I * 6.283185307179586 * freq[i] / RATE);
		for (int ch = 0; ch < 2; ++ch) {
			double complex h = 1;
			for (int j = 0; j < EQ1-1+ch; ++j)
				h *= response(t->full[ch][j], z);
			assert(fabs(20*log10(cabs(h)) - ref[i][ch]) < 0.011);
		}
	}
	puts("PASS both full quiet EQ1 banks against SP4 response");
}

static void features(struct tone *t)
{
	const double w = 6.283185307179586/RATE;
	const bool active[] = {true, true};
	struct piano *s = &t->stage[MID];
	for (int i = 0; i < WINDOW; ++i) {
		double v = round(4194304*(sin(650*w*i) + sin(5000*w*i)/24));
		double audio[2] = {v/16777216, 0.0001*sin(650*w*i)};
		piano(&t->piano, s, MID, audio, active);
		if (i < P_DELAY) assert(!audio[0] && !audio[1]);
	}
	double h = high_fraction(&t->piano, s->data);
	assert(fabs(h - 19513.0/16777216) < 0.00002);
	/* Cold min is zero. The first level is the midpoint, not max. */
	assert(!s->side[0].min && fabs(s->side[0].max - 0.2504722) < 1e-6);
	assert(fabs(s->weight[0].target - 0.329202) < 1e-5 && !s->weight[1].target);
	int32_t forward[PREDICT];
	for (int n = 0; n < PREDICT; ++n) {
		double v = round(4194304*(sin(650*w*n) + sin(5000*w*n)/24));
		forward[n] = (int32_t)floor(v/16+0.5);
	}
	assert(reflection(forward) == 4025640.0/16777216);
	double peak = pow(10, -18.0/20);
	assert(fabs(sibil_weight(level_weight(peak, SIBIL), 0.15) - 0.661081) < 1e-5);
	assert(fabs(mid_weight(level_weight(peak, MID), 0.005, 0.2) - 0.320046) < 1e-5);
	assert(mid_weight(1, 0.15, 0) == 0);
	struct weight z = { .wet = 1, .target = 1 };
	set_weight(&z, 0);
	for (int n = 0; n < P_HOLD; ++n) assert(wet_ratio(&z, MID) == 1);
	assert(wet_ratio(&z, MID) < 1);
	reset(t);
	for (int n = 0; n < 3*WINDOW; ++n) {
		double audio[] = {0.2*sin(5000*w*n), 0.2*sin(5000*w*n)};
		piano(&t->piano, &t->stage[SIBIL], SIBIL, audio, active);
		assert(audio[0] == audio[1]);
	}
	assert(t->stage[SIBIL].weight[0].wet > 0.7);
	reset(t);
	puts("PASS Piano spectrum, reflection, two mixing laws, hold and stereo link");
}

static void late_channel(struct tone *t)
{
	const bool left[] = {true, false}, both[] = {true, true};
	struct piano *s = &t->stage[SIBIL];
	for (int i = 1; i <= 2*P_DELAY; ++i) {
		double a[] = {0.1, i == P_DELAY ? 0.5 : 0};
		piano(&t->piano, s, SIBIL, a, i < P_DELAY ? left : both);
		assert(s->side[1].peak.current == (i >= P_DELAY && i < 2*P_DELAY ? 0.5 : 0));
		assert(a[1] == (i == 2*P_DELAY ? 0.5 : 0));
	}
	reset(t);
	/* A loud signal on either side closes the ABE path on both.
	 * After unilateral retirement, the other side must not bleed in. */
	for (int n = 0; n < RATE/4; ++n) {
		double x = 0.008*sin(6.283185307179586 * 500*n/RATE);
		double a[] = {x, n < RATE/8 ? x : 0};
		if (n == 4800)
			a[0] = 1;
		stereo(t, a);
		if (n == 4700)
			assert(t->channel[1].guard.gain > 0.8);
		if (n == 4900)
			assert(!t->channel[0].guard.gain && !t->channel[1].guard.gain);
		if (n > RATE/8+DELAY+QUIET+TAIL)
			assert(!a[1] && !t->channel[1].active);
	}
	reset(t);
	puts("PASS late stereo peak rotation, unilateral silence and joint correction ceiling");
}

int main(void)
{
	struct tone *t = create(&tone, RATE);
	assert(t);
	spectral(t);
	eq1(t);
	schedule(t);
	dynamics();
	transfer(t);
	predictors(t);
	control_wake(t);
	costs(t);
	recovery(t);
	correction(t);
	mixed(t);
	harmonics(t);
	features(t);
	late_channel(t);
	for (int n = 0; n < 960; ++n)
		single(t, sin(n * 0.02));
	for (int n = 0; n < QUIET + DELAY + TAIL - 1; ++n)
		single(t, 0);
	assert(t->channel[0].fade == TAIL - 1);
	single(t, 0.05);
	assert(t->channel[0].fade == TAIL - 2);
	for (int n = 0; n < QUIET + DELAY + TAIL; ++n)
		single(t, 0);
	assert(!t->channel[0].active);
	for (int n = 0; n < TAIL; ++n)
		single(t, n % 2 == 0 ? 0.05 : 0);
	assert(t->channel[0].fade == 0);
	puts("PASS interrupted tail, restart and zero crossings");
	free(t);
}
