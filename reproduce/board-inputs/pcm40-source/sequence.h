/* SPDX-License-Identifier: GPL-2.0-only */
#include "chip.h"

/* PAL 69d04 / 6a088. The first observation seeds the history. */
static int filtered16(int raw, int *avg, int *applied, int step)
{
	if (state.vdd_index == U32_MAX)
		return *applied = *avg = raw;
	*avg = ((s64)*avg + raw) / 2;
	if (abs((s64)*avg - *applied) >= step)
		*applied = *avg;
	return *applied;
}

static int hoc16(int row, bool init)
{
	int i;

	state.hoc_ok = 0;
	for (i = 0; i < 6; i++) {
		u8 p[16] = {i%2,0x38,12,0};

		memcpy(p+4,hoc_words,8);
		put_unaligned_le32(init ? 1000 : thermal[row].coeff[i],p+12);
		TRY(sia16(i,p,sizeof(p),false));
		if (!init)
			state.hoc_ok |= BIT(i);
	}
	return 0;
}

/* PAL separates supply sampling from PCM. Keep the stricter short-burst
 * midpoint gate. The worker owns only a private pair, never GPR or gain.
 * The caller joins even on an early return from the period transaction. */
struct sample30 {
	struct timing40 timing;
	bool scheduled;
	struct work_struct work;
	int temp, uv, rc;
	s64 read_us;
	bool ready;
};
static struct sample30 mid30;

static void sample30_work(struct work_struct *work)
{
	struct sample30 *m = container_of(work, struct sample30, work);
	ktime_t start = ktime_get();

	int rc;

	m->timing.delay = ktime_us_delta(start, m->timing.queued);
	rc = get_temp(&m->temp);

	if (!rc)
		rc = get_uv(&m->uv);
	WRITE_ONCE(m->rc, rc);
	if (rc)
		signal_slot();
	m->read_us = ktime_us_delta(ktime_get(), start);
	m->timing.service = m->read_us;
}

/* First table threshold met, like the 6a0dc loop. Never substitute a
 * hard-coded battery voltage or an all-zero row on a failed read. */
static int voltage16(bool send)
{
	int uv, row, i, temp, t;
	bool first = state.vdd_index == U32_MAX;

	if (send && !first) {
		if (!state.period || state.period % 4 || !mid30.ready || mid30.rc)
			return -ENODATA;
		mid30.ready = false;
		temp = mid30.temp;
		uv = mid30.uv;
	} else {
		TRY(get_temp(&temp));
		TRY(get_uv(&uv));
	}
	if (send) {
		temp = filtered16(temp,&state.temp_avg,&state.temp_applied,temp_step);
		uv = filtered16(uv,&state.uv_avg,&state.uv_applied,vdd_step);
	}
	for (t = 0; t < ARRAY_SIZE(thermal); ++t)
		if (temp >= thermal[t].threshold)
			break;
	if (t == ARRAY_SIZE(thermal))
		return -ERANGE;
	for (row = 0; row < ARRAY_SIZE(vdd); ++row)
		if (uv >= vdd[row].threshold)
			break;
	if (row == ARRAY_SIZE(vdd))
		return -ERANGE;
	if (!send)
		return 0;
	/* Temperature update before VDD, as in PAL's timer handler. */
	/* Keep all four-period reads and immediate row transitions. Only
	 * repeat an unchanged coefficient at PAL's timer cadence. */
	if (first || wr37.temp_row != t || state.hoc_ok != 63 ||
	    ktime_compare(ktime_get(), wr37.refresh) >= 0) {
		TRY(hoc16(t,false));
		wr37.hoc_updates++;
		wr37.temp_row = t;
		if (first || ktime_compare(ktime_get(), wr37.refresh) >= 0)
			wr37.refresh = ktime_add_ms(ktime_get(), first ? 120 : 5000);
	}
	if (state.vdd_index == row)
		return 0;
	state.vdd_ok = 0;
	for (i = 0; i < 6; i++) {
		u8 p[28] = {i%2,0x39,24,0};

		put_unaligned_le32(vdd[row].value[i],p+4);
		memset(p+8,0xff,20);
		TRY(sia16(i,p,sizeof(p),false));
		/* Never accept the write buffer as evidence of a read. */
		memset(p+4,0,24);
		TRY(sia16(i,p,sizeof(p),true));
		if (get_unaligned_le32(state.get+4) != vdd[row].effective_input[i])
			return -EUCLEAN;
		state.vdd_ok |= BIT(i);
	}
	if (first) {
		/* 686cc / 6a2d4: one initialization after the first VDD pass.
		 * 6e4b58 resets the ratio. Reapply the regular temperature
		 * update now instead of leaving the short burst uncompensated. */
		TRY(hoc16(t,true));
		TRY(hoc16(t,false));
	}
	state.vdd_index = row;
	return 0;
}

static int model16(int i, u8 *model)
{
	memset(model,0,64);
	model[0] = i%2;
	model[1] = 0x2f;
	model[2] = 60;
	model[4] = 0x81;
	TRY(sia16(i,model,64,true));
	if (state.get_len < 24 || get_unaligned_le32(state.get+4) != 0x81)
		return -EBADMSG;
	memcpy(model,state.get,state.get_len);
	return 0;
}

static int iv24(void)
{
	int i;

	/* OEM overrides use the physical control ordinal. SetRe uses independent
	 * OEMINFO order and preserves the two other values from the DSP. */
	for (i = 0; i < 6; i++) {
		if (banks[i].type == 21) {
			TRY(sia16(i,vi_common[i],24,false));
			state.iv |= BIT(i);
		}
	}
	return 0;
}

/* START applies cached models. Snapshot all three pairs before the first
 * override. DSP indexes 4/5 have no OEMINFO override. */
static int tune24(void)
{
	u8 models[6][64];
	int i;

	for (i = 0; i < 6; i++) {
		u32 ref, target = i < 4 ? set_re[i] : nominal24[i];
		bool pass;

		TRY(model16(i,models[i]));
		ref = get_unaligned_le32(models[i]+8);
		pass = ref && (i < 4 ? max(ref,target)-min(ref,target) < 1000 : ref == target);
		pr_debug("A40 model ctl=%d static=%d nonzero=%d match=%d\n",i,i>=4,!!ref,pass);
		if (!pass)
			return -ERANGE;
	}
	for (i = 0; i < 4; i++) {
		u8 m[64], w[64] = {i%2,0x2f,60,0,4};
		put_unaligned_le32(set_re[i],w+8);
		memcpy(w+12,models[i]+12,8);
		TRY(sia16(i,w,64,false));
		TRY(model16(i,m));
		if (get_unaligned_le32(m+8) != set_re[i])
			return -EUCLEAN;
		state.r0 |= BIT(i);
	}
	return voltage16(true);
}

static int health16(int i)
{
	const struct recipe *r = &banks[i];
	struct i2c_client *c = state.client[i];
	u16 mask = 0, pending, enabled, status;
	int j;

	for (j = 0; j < r->nstart; ++j)
		if (r->start[j].op == 1 && r->start[j].reg == 0x11)
			mask = r->start[j].val;
	TRY(rd(c,0x0a,&pending));
	TRY(rd(c,0x11,&enabled));
	TRY(rd(c,1,&status));
	state.enabled29[i] = enabled;
	state.irq29[i] = pending;
	state.status29[i] = status;
	if (!mask || enabled != mask || (enabled & pending) || (status & 15) != 5)
		return -EIO;
	return 0;
}

#include "rx.h"

static int pa16(int i)
{
	const struct recipe *r = &banks[i];
	struct i2c_client *c = state.client[i];
	int j, domain = r->type == 7;
	u16 val;

	state.ctl = i;
	if (!(state.resets & BIT(domain))) {
		state.resets |= BIT(domain);
		state.step = "pa-reset";
		TRY(reset16(domain,true));
		/* Cold family identification (sipa_compatible_chips_adapt),
		 * distinct from the already-identified startup path.
		 * Once per rising edge, never pulse a live sibling. */
		if (!domain) {
			ktime_t t = ktime_get();

			usleep_range(1000,1200);
			pr_debug("A40 reset ctl=%d domain=5118 wait_us=%lld\n",
				i,ktime_us_delta(ktime_get(), t));
		}
	}
	if (boost_pin[i]) {
		state.raised |= BIT(i);
		state.step = "pa-boost";
		TRY(boost16(i,1));
	}
	state.step = "pa-id";
	{
		int rc = rd(c,domain ? 6 : 0,&val);

		pr_debug("A40 chip ctl=%d side=%d addr=%02x reg=%u rc=%d\n",
			i,i/3,c->addr,domain ? 6 : 0,rc);
		if (rc)
			return rc;
	}
	if (!domain ? val != 0x3b82 : (val != 0x6190 && val != 0x6191 && val != 0x6200))
		return -ENODEV;
	state.touched |= BIT(i);
	state.step = "pa-init";
	for (j = 0; j < r->ninit; ++j)
		TRY(wr(c,r->init[j].reg,r->init[j].val));
	/* OEM 525ec: the SRAM programming branch is exclusive to type 12. */
	/* snd-audio-cust.ko sipa_reg_init 4a6d0..4a6f4. This is
	 * separate from the group reset settle and the cold ID check. */
	state.step = "pa-defaults-id";
	{
		ktime_t t = ktime_get();
		u16 id = 0;
		s64 elapsed;
		int rc;

		usleep_range(100, 200);
		elapsed = ktime_us_delta(ktime_get(), t);
		rc = rd(c, domain ? 6 : 0, &id);
		if (!rc && id != val)
			rc = -ENODEV;
		pr_debug("A40 defaults ctl=%d reg=%d wait_us=%lld rc=%d\n",
			i, domain ? 6 : 0, elapsed, rc);
		if (rc)
			return rc;
	}
	state.verified31 |= BIT(i);
	state.step = "pa-start";
	TRY(actions(c,r->start,r->nstart,state.edge32[i]));
	state.step = "pa-trim";
	TRY(trim(c,r));
	state.step = "pa-slot";
	TRY(rd(c,0x15,&val));
	if (val != (r->code+8)*257)
		return -EUCLEAN;
	state.step = "pa-health";
	TRY(health16(i));
	state.live |= BIT(i);
	pr_debug("A40 ctl=%d type=%u id=ok route=%u trim=ok irq=ok active=ok\n",i,r->type,r->code);
	return 0;
}

/* Read from each DSP instance and side, never from a common cached ACK.
 * A change is a monitor observation only, not a proof of physical VI polarity. */
/* Each work item owns a different I2C adapter and only reads chip status.
 * The initiating thread remains the sole owner of DSP requests and state. */
struct poll27 {
	struct timing40 timing;
	struct work_struct work;
	int start;
	int failed;
	int rc;
	s64 elapsed;
};

static void poll_bus27(struct work_struct *work)
{
	struct poll27 *p = container_of(work, struct poll27, work);
	ktime_t begin = ktime_get();
	int i, ret;

	p->timing.delay = ktime_us_delta(begin, p->timing.queued);
	for (i = p->start; i < p->start + 3; i++) {
		ret = poll32(i);
		if (ret) {
			p->failed = i;
			WRITE_ONCE(p->rc, ret);
			signal_slot();
			break;
		}
	}
	p->elapsed = ktime_us_delta(ktime_get(), begin);
	p->timing.service = p->elapsed;
}

static int scan39(struct poll27 *jobs, int first, int end)
{
	int i;

	u8 delta = 0;

	if (!first)
		state.limits = 0;
	for (i = first; i < end; ++i) {
		u8 p[300] = {i%2,0x3e,40,1};
		u32 gain;

		if (jobs) {
			int fault = READ_ONCE(jobs[0].rc) ?: READ_ONCE(jobs[1].rc);

			if (fault)
				return fault;
		}
		if (jobs && READ_ONCE(wr37.status))
			return READ_ONCE(wr37.status);
		TRY(sia16(i,p,sizeof(p),true));
		gain = get_unaligned_le32(state.get+28);
		if (!gain || gain >= 0x7f800000)
			return -ERANGE;
		state.limits |= BIT(i);
		if (state.period && state.report_len[i] != state.get_len - 4)
			return -EPROTO;
		state.report_len[i] = state.get_len - 4;
		if (state.period && memcmp(state.report[i],state.get+4,state.report_len[i]))
			delta |= BIT(i);
		memcpy(state.report[i],state.get+4,state.report_len[i]);
	}
	state.changed |= delta;
	if (!state.live) {
		pr_debug("A40 premonitor limits=%x\n",state.limits);
		return 0;
	}
	pr_debug("A40 monitor period=%d limits=%x delta=%x\n",
		state.period, state.limits, delta);
	return 0;
}

/* Single-use module. Workers never touch the DSP completion or PCM. */
static int monitor16(struct poll27 *jobs)
{
	return scan39(jobs, 0, 6);
}

static struct poll27 jobs28[2];
static bool queued28;

static int qualify28(void)
{
	int i;

	for (i = 0; i < 6; ++i) {
		state.ctl = i;
		TRY(health16(i));
		state.step = "pa-rx";
		TRY(rx32(i));
		state.step = "qualify28()";
		/* OEM DAI mute=0 reads back boost on the 5118 family.
		 * No GPIO write or extra chip_on is implied on unmute. */
		if (boost_pin[i]) {
			int rc;

			state.step = "pa-boost-read";
			rc = pin17(i, ACTIVE31);
			pr_debug("A40 boost_check ctl=%d rc=%d\n", i, rc);
			if (rc)
				return rc;
			state.step = "qualify28()";
		}
	}
	return monitor16(NULL);
}

static void polling28(void)
{
	int i;

	for (i = 0; i < 2; ++i) {
		struct poll27 *job = &jobs28[i];

		job->start = 3*i;
		job->rc = 0;
		INIT_WORK(&job->work, poll_bus27);
		job->timing.queued = ktime_get();
		queue_work(system_highpri_wq, &job->work);
	}
	/* One pair per four periods. Advance only sensor I/O; apply at
	 * the same boundary, never carry a result into a later group. */
	if (state.period % 4 == 0) {
		mid30.ready = false;
		mid30.read_us = 0;
		mid30.rc = -EINPROGRESS;
		INIT_WORK(&mid30.work, sample30_work);
		mid30.scheduled = true;
		mid30.timing.queued = ktime_get();
		queue_work(system_unbound_wq, &mid30.work);
	}
	queued28 = true;
}

// SPDX-License-Identifier: GPL-2.0-only
static int pending39(bool supply)
{
	int rc = READ_ONCE(wr37.status) ?: READ_ONCE(jobs28[0].rc) ?:
		 READ_ONCE(jobs28[1].rc);

	if (!rc && supply) {
		int err = READ_ONCE(mid30.rc);

		if (err != -EINPROGRESS)
			rc = err;
	}
	return rc;
}

// SPDX-License-Identifier: GPL-2.0-only
/* GETs use the control token. WR uses a disjoint token namespace and never
 * touches the GET completion. Start all protection lanes on the first WR.
 * A full six-channel result is mandatory before the next pair. */
static int scan_status;
static void scan_pair(struct work_struct *work)
{
	ktime_t start = ktime_get();
	int rc = scan39(jobs28, 0, 6);

	wr37.max_poll = max(wr37.max_poll, ktime_us_delta(ktime_get(), start));
	WRITE_ONCE(scan_status, rc);
	if (rc)
		signal_slot();
}
static DECLARE_WORK(scan_work, scan_pair);

static int packet_fault(void)
{
	if (queued28)
		return READ_ONCE(scan_status) ?: pending39(mid30.scheduled);
	return READ_ONCE(wr37.status) ?: (mid30.scheduled &&
		READ_ONCE(mid30.rc) != -EINPROGRESS ? READ_ONCE(mid30.rc) : 0);
}

static void begin_pair(void)
{
	polling28();
	state.period++;
	WRITE_ONCE(scan_status, 0);
	queue_work(system_highpri_wq, &scan_work);
}

static int period28(void)
{
	bool midpoint = !(state.period % 4);
	ktime_t t = ktime_get(), join_start;
	s64 dsp_us = 0;
	int i, rc;

	flush_work(&scan_work);
	rc = packet_fault();
	if (!rc && state.limits != 63)
		rc = -EPROTO;
	join_start = ktime_get();
	for (i = 0; i < 2; ++i) {
		struct poll27 *job = &jobs28[i];

		ktime_t before = ktime_get();

		flush_work(&job->work);
		job->timing.join = ktime_us_delta(ktime_get(), before);
		a39.span.jobs[i] = job->timing;
		if (job->rc) {
			state.ctl = job->failed;
			pr_err("A40 chip-fault ctl=%d rc=%d\n", state.ctl, job->rc);
			if (!rc)
				rc = job->rc;
		}
	}
	if (!rc)
		rc = pending39(mid30.scheduled);
	if (midpoint && !rc) {
		ktime_t before = ktime_get();
		s64 join;

		flush_work(&mid30.work);
		mid30.scheduled = false;
		join = ktime_us_delta(ktime_get(), before);
		mid30.timing.join = join;
		a39.span.jobs[2] = mid30.timing;
		if (!rc && mid30.rc)
			rc = mid30.rc;
		mid30.ready = !rc;
		pr_debug("A40 supply sampled read_us=%lld join_us=%lld read_rc=%d ready=%d period_rc=%d\n",
			mid30.read_us, join, mid30.rc, mid30.ready, rc);
	}
	a39.span.join = ktime_us_delta(ktime_get(), join_start);
	wr37.max_join = max(wr37.max_join, ktime_us_delta(ktime_get(), t));
	queued28 = false;
	for (i = 0; i < 6; i++)
		if (!rc && state.polls[i] != state.period)
			rc = -EPROTO;
	pr_debug("A40 watch period=%d buses_us=%lld,%lld dsp_us=%lld total_us=%lld rc=%d\n",
		state.period, jobs28[0].elapsed, jobs28[1].elapsed, dsp_us,
		ktime_us_delta(ktime_get(), t), rc);
	return rc;
}

/* Sample only after the two bus workers have completed. No extra chip I/O. */
static int checkpoint29(void)
{
	static const u32 req[12] = { 0x4165, 0x0800113d, 28 };
	struct session16 *s = &state;
	int i, rc;

	if (queued28 || (s->period < 1))
		return -EPROTO;
	s->reading_spr = true;
	s->session_us = s->absolute_us = s->stream_ts = s->time_flags = 0;
	rc = send16(1, APM_CMD_GET_CFG, APM_CMD_RSP_GET_CFG, req, sizeof(req));
	s->reading_spr = false;
	pr_debug("A40 spr p=%u token=%u session_us=%llu absolute_us=%llu ts=%llu flags=%x rc=%d\n",
		s->period, s->token, s->session_us, s->absolute_us, s->stream_ts, s->time_flags, rc);
	for (i = 0; i < 6; i++)
		pr_debug("A40 amp p=%u ctl=%d mask=%x pending=%x status=%x\n", s->period, i,
			s->enabled29[i], s->irq29[i], s->status29[i]);
	return rc;
}

static int drain27(void)
{
	struct data_cmd_wr_sh_mem_ep_eos end = {.policy = WR_SH_MEM_EP_EOS_POLICY_LAST};
	int rc;

	if (!state.period || state.lost || !state.started ||
	    state.live != 63 || state.limits != 63 || state.vdd_ok != 63 ||
	    state.hoc_ok != 63 || state.iv != 0x1b || state.r0 != 15)
		return -EPROTO;
	rc = send16(FE16, DATA_CMD_WR_SH_MEM_EP_EOS,
		    DATA_CMD_WR_SH_MEM_EP_EOS_RENDERED, &end, sizeof(end));
	pr_debug("A40 eos token=%u iid=%x status=%u rc=%d lost=%d\n", state.token,
		state.end_iid, state.end_status, rc, state.lost);
	return rc;
}

static int start16(void)
{
	struct session16 *s = &state;
	int i;

	mid30.ready = false;
	s->vdd_index = U32_MAX;
	PHASE(connect16());
	PHASE(voltage16(false));
	PHASE(prepare17());
	for (i = 0; i < 6; ++i)
		if (boost_pin[i])
			PHASE(boost16(i,-1));
	PHASE(open16());
	PHASE(format26());
	PHASE(mfc22());
	PHASE(set26(1, mix28, sizeof(mix28)));
	PHASE(map16());
	PHASE(iv24());
	s->va = true;
	PHASE(va16(true));
	PHASE(clock16(true));
	s->clock = true;
	PHASE(MANAGE(PREPARE));
	s->prepared = true;
	PHASE(MANAGE(START));
	s->started = true;
	PHASE(levels28());
	PHASE(tune24());
	PHASE(monitor16(NULL));
	if (s->iv != 0x1b || s->r0 != 15 || s->limits != 63 ||
	    s->vdd_ok != 63 || s->hoc_ok != 63 || s->raised || s->resets)
		return -ENODATA;
	pr_debug("A40 configured R0=%x IV=%x models=6 static=30 limits=%x vdd=%x hoc=%x\n",
		s->r0,s->iv,s->limits,s->vdd_ok,s->hoc_ok);
	for (i = 0; i < 6; ++i)
		PHASE(pa16(i));
	PHASE(qualify28());
	if (s->live != 63 || s->iv != 0x1b || s->r0 != 15 || s->limits != 63 || s->vdd_ok != 63 ||
	    s->hoc_ok != 63)
		return -ENODATA;
	return 0;
}

static void note16(int rc)
{
	if (rc && !state.cleanup)
		state.cleanup = rc;
}

static void stop16(int reason)
{
	struct session16 *s = &state;
	int i, rc;

	/* Never issue another data command. Failed links go to the board
	 * fallback first; no waiting on the failed DSP before reaching reset. */
	if (!reason && s->started && !s->lost) {
		rc = MANAGE(STOP);
		if (!rc)
			s->started = false;
		note16(rc);
	}
	for (i = 0; i < 6; ++i) {
		u16 v = 0xffff;
		int chip_rc = 0, boost_rc = 0;

		if (!(s->touched & BIT(i)))
			goto release32;
		/* Already off before chip_on? Confirm mode without a live-only
		 * shutdown transaction. Nonzero or unreadable stays unconfirmed. */
		rc = 0;
		if (s->verified31 & BIT(i))
			rc = actions(s->client[i],banks[i].stop,3,NULL);
		if (!rc)
			rc = rd(s->client[i],1,&v);
		if (!rc && (v & 15))
			rc = -EUCLEAN;
		if (!rc)
			s->closed |= BIT(i);
		chip_rc = rc;
		note16(chip_rc);
release32:
		if (s->raised & BIT(i)) {
			boost_rc = boost16(i,0);
			if (!boost_rc)
				s->raised &= ~BIT(i);
			note16(boost_rc);
		}
		if (s->touched & BIT(i))
			pr_debug("A40 off32 ctl=%d mode=%x chip_rc=%d boost_rc=%d\n",
				i, v & 15, chip_rc, boost_rc);
	}
	/* One owner for both domains, all sibling outputs participate in shutdown. */
	for (i = 1; i >= 0; --i)
		if (s->resets & BIT(i)) {
			rc = reset16(i,false);
			if (!rc)
				s->resets &= ~BIT(i);
			note16(rc);
		}
	/* A partial group may own a battery read. Isolate the PAs before
	 * waiting for it, but always join before releasing power_supply. */
	if (mid30.scheduled) {
		flush_work(&mid30.work);
		mid30.scheduled = false;
		if (mid30.rc != reason)
			note16(mid30.rc);
	}
	/* PA isolation precedes the final ownership check even on a fault. */
	if (reason && !s->lost && wr37.sent) {
		if (s->resets || s->closed != 63 ||
		    reclaim38(&wr37.slot[0]) || reclaim38(&wr37.slot[1]) ||
		    wr37.sent != wr37.returned)
			s->lost = true;
	}
	if (reason && s->started && !s->lost) {
		rc = MANAGE(STOP);
		if (!rc)
			s->started = false;
		note16(rc);
	}
	if (!s->lost && !s->started && s->handle)
		note16(unmap16());
	if (!s->lost && !s->started && !s->handle && s->graph) {
		rc = MANAGE(CLOSE);
		if (!rc)
			s->graph = false;
		note16(rc);
	}
	if (s->clock && !s->lost && !s->started && !s->graph && !s->handle) {
		rc = clock16(false);
		if (!rc)
			s->clock = false;
		note16(rc);
	}
	if (s->va && !s->clock && !s->lost && !s->started && !s->graph && !s->handle) {
		rc = va16(false);
		if (!rc)
			s->va = false;
		note16(rc);
	}
	note16(finish17());
	for (i = 0; i < 6; i++) {
		const u16 *h = s->raw32[i];

		if (s->polls[i])
			pr_debug("A40 link ctl=%d count=%u raw=%x,%x,%x,%x,%x,%x,%x,%x\n",
				i, s->polls[i], h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
	}
	s->ready = !s->lost && !s->cleanup && !s->started && !s->handle &&
		   !s->graph && !s->clock && !s->va && !s->raised && !s->resets;
	if (s->ready)
		disconnect16();
	pr_debug("A40 reports vdd=%x hoc=%x changed=%x DSP-order-only\n",
		s->vdd_ok,s->hoc_ok,s->changed);
	pr_debug("A40 result step=%s route=%d first=%d cleanup=%d periods=%u live=%x limits=%x off=%x boost=%x resets=%x held=%d\n",
		s->step,s->ctl,reason,s->cleanup,s->period,s->live,s->limits,s->closed,
		s->raised,s->resets,!s->ready);
}
