// SPDX-License-Identifier: LGPL-2.1-or-later
/* YLP-W00 SP4: two distinct stereo analysers. See speaker-sp4-feature.md
 * and speaker-sp4-piano.md. No block-size dependence or audio-thread setup.
 */
#include <stdint.h>

enum { SIBIL, MID, STAGES, WINDOW = 512, FFT = WINDOW / 4, PREDICT = 260,
       P_DELAY = 480, P_HOLD = 1440 };

struct piano_coeff {
	struct coeff low, band, eq[STAGES][3];
	double window[FFT], cosine[FFT/2], sine[FFT/2];
	unsigned char reversed[FFT];
};

struct piano_side {
	double fifo[WINDOW], min, max;
	struct history band, eq[3];
	struct peak_hold peak;
};

struct weight {
	double target, saved, wet;
	unsigned int left;
};

struct piano {
	struct piano_side side[2];
	struct weight weight[2];
	struct history low;
	double data[FFT];
	int32_t forward[PREDICT];
	unsigned int pos, frame;
};

static void piano_init(struct piano_coeff *p)
{
	p->low = design(LOW_PASS, 6000, sqrt(0.5), 0);
	p->band = design(ALL_PASS, 650, 2, 0);
	p->band.b0 = (1 - p->band.a2) / 2;
	p->band.b1 = 0;
	p->band.b2 = -p->band.b0;

	p->eq[SIBIL][0] = design(BELL, 3500, 4.87158653, -4);
	p->eq[SIBIL][1] = design(BELL, 6450, 4.46482359, -4);
	p->eq[SIBIL][2] = design(BELL, 7600, 3.37574002, -6);
	p->eq[MID][0] = design(BELL, 450, 3.18343884, -5.5);
	p->eq[MID][1] = design(BELL, 650, 2.00225539, -6);
	p->eq[MID][2] = design(BELL, 1126, 1.99727198, -6);
	for (int i = 0; i < FFT; ++i) {
		double angle = 6.283185307179586 * i;
		p->window[i] = 0.54 - 0.46*cos(angle/(FFT-1));
		if (i < FFT/2) {
			p->cosine[i] = cos(angle/FFT);
			p->sine[i] = -sin(angle/FFT);
		}
		p->reversed[i] = (i ? p->reversed[i/2] >> 1 : 0) | ((i&1) * (FFT/2));
	}
}

/* Real input, unpacked radix-2 transform. Match the asymmetric bin range
 * and the stock magnitude approximation. The input already includes /16.
 */
static double high_fraction(const struct piano_coeff *p, const double *data)
{
	double re[FFT], im[FFT] = {0}, total = 0, high = 0;
	for (int i = 0; i < FFT; ++i)
		re[p->reversed[i]] = data[i] * p->window[i];
	for (int n = 2; n <= FFT; n *= 2)
		for (int i = 0; i < FFT; i += n)
			for (int j = 0; j < n/2; ++j) {
				int a = i+j, b = a+n/2, k = j*(FFT/n);
				double u = re[b]*p->cosine[k] - im[b]*p->sine[k];
				double v = re[b]*p->sine[k] + im[b]*p->cosine[k];
				re[b] = re[a]-u;
				im[b] = im[a]-v;
				re[a] += u;
				im[a] += v;
			}
	for (int k = 0; k < FFT/2; ++k) {
		double a = fabs(re[k]), b = fabs(im[k]);
		double amp = 0.9375*(maximum(a,b) + 0.5*minimum(a,b));
		double power = floor(amp*amp*16777216 + 0.5);
		total += power;
		if (k >= 42)
			high += power;
	}
	return total >= 18 ? high/total : high/16777216;
}

/* The four reflection steps are sensitive to the fixed-point energy
 * floor (particularly for tonal signals). Match the detector's shifts.
 * Widen before products; only the two accumulator low words are used.
 * Clamping the detector input to +/-8 FS leaves room for four steps
 * of at most 3x each. Audio and the downstream limits are untouched.
 */
static int64_t rounded(int64_t x, int n)
{
	return (x + (INT64_C(1) << (n-1))) >> n;
}

static double reflection(int32_t *f)
{
	const int64_t unit = INT64_C(1) << 30;
	int32_t back[PREDICT];
	int64_t sum = 0;
	memcpy(back, f, sizeof(back));
	for (int order = 0; order < 4; ++order) {
		int64_t cross = 0, energy = 0;
		for (int n = 4; n < PREDICT; ++n) {
			int64_t a = f[n], b = back[n-1];
			cross += rounded((a >> 4)*b, 18);
			energy += rounded(a*a, 18) + rounded(b*b, 18);
		}
		int32_t den = (int32_t)(uint32_t)energy >> 10;
		int32_t num = (int32_t)(uint32_t)cross >> 7;
		int64_t k = den ? (num * (INT64_C(1) << 32)) / den : 0;
		if (k > INT32_MAX) k = INT32_MAX;
		if (k < -0x73333334) k = -0x73333334;
		sum += k == -unit ? 0x1fffffff : (unit-k)*(1 << 22)/(unit+k);
		if (order == 3)
			break;
		for (int n = PREDICT-1; n >= 0; --n) {
			int32_t prev = n ? back[n-1] : 0;
			back[n] = prev - rounded(k*f[n], 30);
			f[n] -= rounded(k*prev, 30);
		}
	}
	if (sum > INT32_MAX) sum = INT32_MAX;
	if (sum < INT32_MIN) sum = INT32_MIN;
	int64_t t = 172*(sum >> 8) - 355005890;
	if (t <= -22*16777216) return -1;
	if (t >= 50*16777216) return 1;
	return rounded(t*(t >= 0 ? 335544 : 762524), 24)/16777216.0;
}

static double level_weight(double peak, int stage)
{
	double low = stage == SIBIL ? -38 : -30;
	double db = 20*log10(maximum(peak, 7.0/16777216));
	return minimum(1, maximum(0, (db-low)/(-9-low)));
}

static double sibil_weight(double level, double high)
{
	if (level < 0.001)
		return 0;
	double g = high >= 0.221 ? 1 : maximum(0, (high-0.0278)*5.176);
	return g <= 0.1 ? g : g > 0.8 ? level : (g+level)/2;
}

static double mid_weight(double level, double high, double feature)
{
	double f = level < 0.001 ? 0 : feature >= 0.5 ? 1 : maximum(0, (feature+0.53)*0.9709);
	if (high < 1677.0/16777216)
		return level;
	if (high > 201325.0/16777216 || f < 0.003)
		return 0;
	if (level >= 0.7 && f <= 0.1)
		return 0.8*level + 0.2*f;
	if (level > 0.5 && level < 0.7 && f > 0.5)
		return (level+f)/4;
	return (level+f)/2;
}

static void set_weight(struct weight *w, double target)
{
	if (target < w->target && !w->left) {
		w->left = P_HOLD;
		w->saved = w->target;
	} else if (target < w->target) {
		/* On a second falling frame the original counter pauses
		 * for this sample; it does not restart a full hold. */
		++w->left;
	}
	w->target = target;
}

static double wet_ratio(struct weight *w, int stage)
{
	const double rise[] = {0.98347145319, 0.99170124531};
	const double fall[] = {0.99979168177, 0.99983334541};
	double t = w->left ? w->saved : w->target;
	if (w->left)
		--w->left;
	double a = t > w->wet ? rise[stage] : fall[stage];
	w->wet = t + a*(w->wet-t);
	if (fabs(t-w->wet) < 1e-12)
		w->wet = t;
	return w->wet;
}

static void analyse(const struct piano_coeff *p, struct piano *s, int stage)
{
	double level[2];
	for (int i = 0; i < 2; ++i) {
		const struct piano_side *s0 = &s->side[i];
		level[i] = level_weight((s0->min + s0->max)/2, stage);
	}
	double loud = maximum(level[0], level[1]);
	/* A zero level forces both weights to zero for any feature. */
	double high = loud > 0 ? high_fraction(p, s->data) : 0;
	if (stage == SIBIL) {
		set_weight(&s->weight[0], sibil_weight(loud, high));
	} else {
		double feature = high >= 1677.0/16777216 && high <= 201325.0/16777216
			? reflection(s->forward) : 0;
		for (int i = 0; i < 2; ++i)
			set_weight(&s->weight[i], mid_weight(level[i], high, feature));
	}
}

/* Feed the side-chain before delaying the audio. Both stages analyse FL.
 * Only the outer stage shares its resulting mix weight across channels.
 */
static void detect(const struct piano_coeff *p, struct piano *s, int stage,
		  const double audio[2], const bool active[2])
{
	double low = active[0] ? run(&p->low, &s->low, audio[0]/16) : 0;
	if (s->frame % 4 == 0)
		s->data[s->frame/4] = low;
	if (stage == MID && s->frame < PREDICT)
		s->forward[s->frame] = (int32_t)floor(maximum(-8, minimum(8, audio[0]))*1048576 + 0.5);

	for (int i = 0; i < 2; ++i) {
		if (!active[i])
			continue;
		struct piano_side *z = &s->side[i];
		double level = stage == MID ? run(&p->band, &z->band, audio[i]) : audio[i];
		/* A previously inactive side joins the existing stereo
		 * rotation, even if it wakes on the last sample of a hold. */
		z->peak.count = s->pos;
		double peak = hold_peak(&z->peak, fabs(level), P_DELAY);
		z->max = s->frame ? maximum(peak, z->max) : peak;
		z->min = s->frame ? minimum(peak, z->min) : peak;
		z->fifo[s->frame] = audio[i];
	}
	s->pos = (s->pos+1) % P_DELAY;
	if (++s->frame == WINDOW) {
		analyse(p, s, stage);
		s->frame = 0;
	}
}

/* Render logical frame n using the previous window's decision. The
 * audio ring wraps at WINDOW, independent of the peak hold at P_DELAY. */
static void render(const struct piano_coeff *p, struct piano *s, int stage,
		   unsigned int n, double audio[2], const bool active[2])
{
	double wet = wet_ratio(&s->weight[0], stage);
	unsigned int read = (n + WINDOW - P_DELAY) % WINDOW;
	for (int i = 0; i < 2; ++i) {
		if (stage == MID && i == 1)
			wet = wet_ratio(&s->weight[1], stage);
		if (!active[i]) {
			audio[i] = 0;
			continue;
		}
		struct piano_side *z = &s->side[i];
		double dry = z->fifo[read], filtered = dry;
		for (int j = 0; j < 3; ++j)
			filtered = run(&p->eq[stage][j], &z->eq[j], filtered);
		audio[i] = dry + wet*(filtered-dry);
	}
}
