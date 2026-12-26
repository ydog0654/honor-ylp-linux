// SPDX-License-Identifier: LGPL-2.1-or-later
/* Stereo front end, instantiated per side. See speaker-sp4-{excursion,voltage}.
 * The model is in normalized audio units. No PA telemetry or hardware limits.
 */
enum { DIV = 4, X_DELAY = 96, V_DELAY = 485 };

struct mec_coeff {
	struct coeff lp[2], model[2], shelf, control;
	double floor;
};

struct peak_hold {
	unsigned int count;
	double current, next;
};

struct detector {
	struct peak_hold hold;
	double loss, gain, step;
};

struct predictor {
	struct history lp[2], model[2];
};

struct mec {
	struct predictor predictor;
	struct history shelf, control;
	struct detector x, v;
	double x_delay[X_DELAY], v_delay[V_DELAY], peak;
	unsigned int xi, vi, phase;
	bool control_active;
};

/* Reconstruct a section from its pole and zero frequencies and Qs.
 * The overall factor is the leading numerator coefficient after normalization.
 */
static struct coeff section(double rate, double fp, double qp, double fz, double qz,
			    double leading)
{
	struct coeff p = design(ALL_PASS, fp * RATE / rate, qp, 0);
	struct coeff z = design(ALL_PASS, fz * RATE / rate, qz, 0);

	return (struct coeff) { leading, leading*z.a1, leading*z.a2, p.a1, p.a2 };
}

static void mec_init(struct mec_coeff *m)
{
	m->lp[0] = design(LOW_PASS, 4000, 0.54119610, 0);
	m->lp[1] = design(LOW_PASS, 4000, 1.30656296, 0);
	m->model[0] = section(RATE/DIV, 885.817562, 1.58397979, 3729.782768,
			      sqrt(0.5), 4.38362730);
	m->model[1] = section(RATE/DIV, 31.741469, 0.61034690, 31.741361,
			      0.45314794, 1.00465940);
	m->shelf = section(RATE, 792.01946, 0.8, 500, 0.8, 0.97606237);
	m->control = design(LOW_PASS, 1000, sqrt(0.5), 0);
	m->floor = pow(10, -8.0/20);
}

/* Both detectors use positive magnitudes here, including positive dB loss.
 * At rotation the sample belongs to current only. Count from zero.
 */
static double hold_peak(struct peak_hold *d, double value, unsigned int period)
{
	if (++d->count == period) {
		d->count = 0;
		d->current = d->next;
		d->next = 0;
	} else {
		d->next = maximum(d->next, value);
	}
	d->current = maximum(d->current, value);
	return d->current;
}

/* Lower edges of the SP4 knees, in model and audio units respectively. */
static const double x_knee = 0.2123837, v_knee = 0.8912509381337456;

static double x_loss(double value)
{
	/* 0.3 is the knee centre in model units, not millimetres. */
	if (value < x_knee)
		return 0;
	double db = 20 * log10(value / 0.3);
	if (db <= -3)
		return 0;
	return db < 3 ? (db+3)*(db+3)/16 : 0.75*db;
}

static double v_loss(double peak)
{
	if (peak <= v_knee)
		return 0;
	double db = 20 * log10(peak);
	return db < 1 ? (db+1)*(db+1)/4 : db;
}

/* Work in gain differences so a cleared history is unity. */
static void interpolate(struct detector *d, double loss)
{
	double target = loss > 0 ? pow(10, -loss/20) - 1 : 0;
	d->step = (target - d->gain) / DIV;
}

/* A separate, undelayed instance can estimate the base signal. Never
 * share histories or a decimator clock with the real output path. */
static double predict(const struct mec_coeff *m, struct predictor *s,
		      double sample, bool tick)
{
	double low = run(&m->lp[0], &s->lp[0], sample);
	low = run(&m->lp[1], &s->lp[1], low);
	if (!tick)
		return 0;
	double model = run(&m->model[0], &s->model[0], 0.01103519835*low);
	return run(&m->model[1], &s->model[1], model);
}

static double displacement(const struct mec_coeff *m, struct mec *s, double sample)
{
	struct detector *x = &s->x;
	/* Take the first low-passed sample of each group, even across blocks. */
	bool tick = s->xi % DIV == 0;
	double model = predict(m, &s->predictor, sample, tick);
	if (tick) {
		double target = hold_peak(&x->hold, x_loss(fabs(model)), 120);
		double alpha = target > x->loss ? 0.84648132324 : 0.99791812897;
		x->loss = target + alpha * (x->loss - target);
		if (x->loss < 1e-10)
			x->loss = 0;
		/* Only the output of the smoother has an 8 dB floor. */
		interpolate(x, minimum(x->loss, 8));
	}
	double dry = s->x_delay[s->xi];
	s->x_delay[s->xi] = sample;
	s->xi = (s->xi + 1) % X_DELAY;
	double shelf = run(&m->shelf, &s->shelf, dry);
	x->gain += x->step;
	/* The predictor, shelf and delay must always see the sample.
	 * At unity only the final division and blend are redundant. */
	if (!x->gain)
		return dry;
	double mix = minimum(1, maximum(0, -x->gain / (1 - m->floor)));
	return dry + mix * (shelf - dry);
}

static double voltage(const struct mec_coeff *m, struct mec *s, double sample)
{
	struct detector *v = &s->v;
	double dry = s->v_delay[s->vi];
	s->v_delay[s->vi] = sample;
	s->vi = (s->vi + 1) % V_DELAY;
	/* Peak of all four samples. Interpolate causally over the next group.
	 * The 485-frame delay is not a multiple of the control period.
	 */
	s->peak = maximum(s->peak, fabs(sample));
	/* control_active is cleared only with the entire control history.
	 * Continue tracking every input peak, phase and hold while idle.
	 * A new request first affects the NEXT sample, even on wake. */
	double out = dry;
	if (s->control_active) {
		v->gain += v->step;
		double g = run(&m->control, &s->control, v->gain);
		out *= minimum(1, maximum(0, 1 + g));
	}
	if (++s->phase == DIV) {
		s->phase = 0;
		double target = v_loss(hold_peak(&v->hold, s->peak, 121));
		s->peak = 0;
		if (!s->control_active && !target)
			return out;
		s->control_active = true;
		if (target > v->loss)
			v->loss = minimum(target, v->loss + 0.07317733765 * (target - v->loss)
				      + 0.01463508606);
		else
			v->loss = maximum(target, v->loss - 0.05624961853);
		interpolate(v, v->loss);
		if (!v->loss && fabs(v->gain) < 1e-15 &&
		    fabs(s->control.z1) < 1e-15 && fabs(s->control.z2) < 1e-15) {
			v->step = v->gain = 0;
			s->control = (struct history) {0};
			s->control_active = false;
		}
	}
	return out;
}
