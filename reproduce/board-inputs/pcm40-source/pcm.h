// SPDX-License-Identifier: GPL-2.0-only
#include "gain.h"
/* ALSA owns the ring. Only the bounded, coherent staging buffer reaches GPR. */
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>
#include <linux/ktime.h>

static struct snd_card *card36;
static struct snd_pcm_substream *stream36;
static bool active36, fault36;
static unsigned int pos36, cycles36;
static int armed36;
static bool retired36;
static void playback36(struct work_struct *);
static DECLARE_WORK(work36, playback36);
#ifdef VIRTUAL16
static int inject;
module_param(inject, int, 0600);
#endif

static int arm_set36(const char *v, const struct kernel_param *kp)
{
	int val;
	if (kstrtoint(v,10,&val) || (val!=0 && val!=1))
		return -EINVAL;
	if (val && (retired36 || !card36 || READ_ONCE(fault36)))
		return -EIO;
	WRITE_ONCE(armed36,val);
	signal_slot();
	if (!val)
		flush_work(&work36);
	return 0;
}
static const struct kernel_param_ops arm_ops36 = {
	.set = arm_set36, .get = param_get_int,
};
module_param_cb(armed, &arm_ops36, &armed36, 0600);
static int retire_set36(const char *v, const struct kernel_param *kp)
{
	if (!sysfs_streq(v,"1") || !card36 || retired36)
		return -EINVAL;
	if (READ_ONCE(armed36) || READ_ONCE(active36) || work_busy(&work36) ||
	    (cycles36 && !state.ready))
		return -EBUSY;
	retired36=true;
	snd_card_disconnect(card36);
	return 0;
}
static const struct kernel_param_ops retire_ops36 = { .set=retire_set36 };
module_param_cb(retire, &retire_ops36, NULL, 0200);
module_param_named(cycles, cycles36, uint, 0444);
module_param_named(failed, fault36, bool, 0444);

static const struct snd_pcm_hardware hw36 = {
	.info=SNDRV_PCM_INFO_MMAP | SNDRV_PCM_INFO_MMAP_VALID |
	      SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_BLOCK_TRANSFER |
	      SNDRV_PCM_INFO_BATCH | SNDRV_PCM_INFO_DRAIN_TRIGGER |
	      SNDRV_PCM_INFO_SYNC_APPLPTR | SNDRV_PCM_INFO_NO_REWINDS,
	.formats=SNDRV_PCM_FMTBIT_S16_LE,
	.rates=SNDRV_PCM_RATE_48000, .rate_min=48000, .rate_max=48000,
	.channels_min=2, .channels_max=2,
	.period_bytes_min=PERIOD16, .period_bytes_max=PERIOD16,
	.periods_min=4, .periods_max=32, .buffer_bytes_max=PERIOD16*32,
};

static bool requested36(void)
{
	return READ_ONCE(active36) && READ_ONCE(armed36) && !READ_ONCE(fault36);
}

// SPDX-License-Identifier: GPL-2.0-only
/* A hardware period stays 384 frames. Each half is independently committed.
 * submitted includes the first half of an unpublished ALSA period. */
#define PACKET_FRAMES (CHUNK38 / 4)
static int ack_slot(struct snd_pcm_substream *sub)
{
	signal_slot();
	return 0;
}

static int packet_frames(snd_pcm_sframes_t avail, unsigned int held,
			 unsigned int size, bool draining)
{
	if (avail < 0 || avail > size || avail < held)
		return -EPIPE;
	avail -= held;
	if (avail >= PACKET_FRAMES)
		return PACKET_FRAMES;
	return draining ? avail : -EAGAIN;
}

static int take_slot(struct snd_pcm_substream *sub, unsigned int held, int slot)
{
	struct snd_pcm_runtime *r = sub->runtime;
	int count = packet_frames(snd_pcm_playback_hw_avail(r), held,
				  r->buffer_size, r->state == SNDRV_PCM_STATE_DRAINING);
	s16 *dst = wr37.stage + slot * PACKET_FRAMES * 2;
	const s16 *src = (const s16 *)r->dma_area +
		2 * ((pos36 + held) % r->buffer_size);
	int i;

	if (count <= 0)
		return count;
	for (i = 0; i < count * 2; i++) {
		dst[i] = ylp_pcm_sample(src[i]);
		wr37.nonzero += !!dst[i];
		wr37.peak = max_t(u32, wr37.peak, abs((int)dst[i]));
	}
	memset(dst + 2 * count, 0, (PACKET_FRAMES - count) * 4);
	return count;
}

/* Only the data worker moves this cursor. Completions can arrive in either
 * order. Accounting contiguous completions must not gate the next write. */
static int serve36(struct snd_pcm_substream *sub)
{
	unsigned int held = 0, completed = 0;
	bool xrun = false;
	int rc = 0;

	BUILD_BUG_ON(SAMPLES16 != 2 * PACKET_FRAMES);
	while (requested36()) {
		unsigned int cursor = wr37.sent & 1;
		struct slot38 *slot = &wr37.slot[cursor];
		int seq = atomic_read(&slot_seq);
		int n;

		rc = packet_fault();
		if (rc)
			break;
		snd_pcm_stream_lock_irq(sub);
		while (completed < wr37.sent &&
		       !READ_ONCE(wr37.slot[completed & 1].busy)) {
			completed++;
			if (!(completed & 1) && held >= SAMPLES16) {
				held -= SAMPLES16;
				WRITE_ONCE(pos36, (pos36 + SAMPLES16) % sub->runtime->buffer_size);
				snd_pcm_period_elapsed_under_stream_lock(sub);
			}
		}
		if (!requested36() || !snd_pcm_running(sub)) {
			snd_pcm_stream_unlock_irq(sub);
			break;
		}
		n = wr37.sent - completed >= 2 ? -EAGAIN : take_slot(sub, held, cursor);
		snd_pcm_stream_unlock_irq(sub);
		if (!n)
			break;
		if (n == -EPIPE || (n == -EAGAIN && completed == wr37.sent)) {
			xrun = true;
			break;
		}
		if (n == -EAGAIN || READ_ONCE(slot->busy)) {
			/* A commit, drain, STOP, fault or WR_DONE wakes us. Timeout
			 * is the existing ownership watchdog, never a packet clock. */
			struct slot38 *old = &wr37.slot[completed & 1];
			s64 left = 500000 - ktime_us_delta(ktime_get(), old->sent);

			if (atomic_read(&slot_seq) != seq)
				continue;
			if (left <= 0) {
				rc = -ETIMEDOUT;
				break;
			}
			wr37.waits++;
			wait_event_timeout(slot_wait, atomic_read(&slot_seq) != seq,
					   max_t(unsigned long, 1, usecs_to_jiffies(left)));
			continue;
		}
		if (!requested36())
			break;
		if (!cursor) {
			if (state.period >= INT_MAX/32)
				return -EOVERFLOW;
			if (state.live != 63 || state.limits != 63 || state.iv != 0x1b ||
			    state.r0 != 15 || state.vdd_ok != 63 || state.hoc_ok != 63 ||
			    state.raised != 0x1b || state.resets != 3 || !state.started || state.lost)
				return -EIO;
		}
		rc = push38(cursor);
		if (rc)
			break;
		held += n;
		if (!cursor)
			begin_pair();
		else {
			PHASE(period28());
			if (state.period == 4)
				PHASE(checkpoint29());
			if (!(state.period % 4))
				PHASE(voltage16(true));
		}
		if (n < PACKET_FRAMES) {
			break;
		}
	}
	if (queued28) {
		int protection = period28();

		if (protection)
			return protection;
	}
	if (rc)
		return rc;
	if (state.period) {
		PHASE(checkpoint29());
		PHASE(reclaim38(&wr37.slot[0]));
		PHASE(reclaim38(&wr37.slot[1]));
		if (wr37.sent != wr37.returned || DIV_ROUND_UP(wr37.sent, 2) != state.period)
			return -EPROTO;
		PHASE(drain27());
	}
	snd_pcm_stream_lock_irq(sub);
	if (requested36() && sub->runtime->state == SNDRV_PCM_STATE_DRAINING && !xrun) {
		if (held)
			WRITE_ONCE(pos36, (pos36 + held) % sub->runtime->buffer_size);
		snd_pcm_stop(sub, SNDRV_PCM_STATE_SETUP);
	}
	snd_pcm_stream_unlock_irq(sub);
	state.step = xrun ? "pcm-underrun" : "complete";
	if (xrun)
		snd_pcm_stop_xrun(sub);
	return 0;
}

static void playback36(struct work_struct *work)
{
	struct snd_pcm_substream *sub=stream36;
	int rc;

	if (!requested36())
		return;
	memset(&state,0,sizeof(state));
	memset(&wr37,0,sizeof(wr37));
	memset(&a39,0,sizeof(a39));
	init_completion(&wr37.slot[0].done);
	init_completion(&wr37.slot[1].done);
#ifdef VIRTUAL16
	memset(&f,0,sizeof(f));
	seed17(0);
	if (inject==1)
		f.mode=BAD_GAIN;
	if (inject==2)
		f.fault32=5;
#endif
	init_completion(&state.complete);
	spin_lock_init(&state.lock);
	rc=start16();
	if (!rc)
		rc=serve36(sub);
	/* Don't unmap an outstanding or untrusted DMA completion on error. */
	spin_lock_irq(&state.lock);
	if (wr37.status)
		state.lost = true;
	pr_debug("A40 ring sent=%u done=%u depth=%u waits=%u first_early=%u over8=%u status=%d\n",
		wr37.sent, wr37.returned, wr37.depth, wr37.waits, wr37.early,
		wr37.late, wr37.status);
	spin_unlock_irq(&state.lock);
	stop16(rc);
	{
		const struct timing40 *j = a39.worst.jobs;

		pr_debug("A40 jobs queue_service_join_us bus0=%lld,%lld,%lld bus1=%lld,%lld,%lld supply=%lld,%lld,%lld\n",
			j[0].delay,j[0].service,j[0].join,j[1].delay,j[1].service,j[1].join,
			j[2].delay,j[2].service,j[2].join);
	}
	pr_debug("A40 worst seq=%u gap_us=%lld scan_us=%lld join_us=%lld comp_us=%lld pace_us=%lld credit_us=%lld early_gets=%u\n",
		a39.seq, wr37.max_gap, a39.worst.scan, a39.worst.join, a39.worst.comp,
		a39.worst.pace, a39.worst.credit, a39.early);
	pr_debug("A40 pacing packets=%d gap_sum_us=%lld max_gap_us=%lld over10=%u over11=%u max_wr_us=%lld max_monitor_us=%lld max_join_us=%lld max_comp_us=%lld early_done=%u hoc=%u nonzero=%u peak=%u\n",
		wr37.sent,wr37.total_gap,wr37.max_gap,wr37.over,wr37.over11,wr37.max_done,
		wr37.max_poll,wr37.max_join,wr37.max_supply,wr37.wr_before_poll,
		wr37.hoc_updates,wr37.nonzero,wr37.peak);
	if (rc || !state.ready || state.cleanup || state.closed!=63) {
		pr_err("YLP playback stopped rc=%d cleanup=%d closed=%x\n",rc,state.cleanup,state.closed);
		WRITE_ONCE(fault36,true);
		WRITE_ONCE(armed36,0);
	}
	WRITE_ONCE(cycles36,cycles36+1);
	pr_debug("A40 closed cycle=%u periods=%u fault=%d\n",cycles36,state.period,fault36);
#ifdef VIRTUAL16
	pr_debug("V40 data L=%d R=%d peak=%d,%d eos=%d supply=%d gain=%d\n",
		f.active36[0],f.active36[1],f.max36[0],f.max36[1],f.eos,f.reads30,f.gain);
#endif
	if (READ_ONCE(active36))
		snd_pcm_stop_xrun(sub);
}

static int open36(struct snd_pcm_substream *sub)
{
	if (READ_ONCE(fault36) || READ_ONCE(retired36))
		return -EIO;
	sub->runtime->hw=hw36;
	return snd_pcm_hw_constraint_integer(sub->runtime,SNDRV_PCM_HW_PARAM_PERIODS);
}
static int wait36(struct snd_pcm_substream *sub)
{
	WRITE_ONCE(active36,false);
	signal_slot();
	flush_work(&work36);
	return 0;
}
static int prepare36(struct snd_pcm_substream *sub)
{
	wait36(sub);
	if (READ_ONCE(fault36))
		return -EIO;
	WRITE_ONCE(pos36,0);
	stream36=sub;
	return 0;
}
static int trigger36(struct snd_pcm_substream *sub, int cmd)
{
	switch(cmd) {
	case SNDRV_PCM_TRIGGER_START:
		if (READ_ONCE(fault36) || !READ_ONCE(armed36))
			return -EACCES;
		WRITE_ONCE(active36,true);
		if (!queue_work(system_unbound_wq,&work36)) {
			WRITE_ONCE(active36,false);
			return -EBUSY;
		}
		return 0;
	case SNDRV_PCM_TRIGGER_DRAIN:
		signal_slot();
		return 0;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		WRITE_ONCE(active36,false);
		signal_slot();
		return 0;
	}
	return -EINVAL;
}
static snd_pcm_uframes_t pointer36(struct snd_pcm_substream *sub)
{
	return READ_ONCE(pos36);
}
static const struct snd_pcm_ops ops36={
	.open=open36,.close=wait36,.ioctl=snd_pcm_lib_ioctl,.prepare=prepare36,
	.trigger=trigger36,.sync_stop=wait36,.pointer=pointer36, .ack=ack_slot,
};

static int __init init36(void)
{
	struct snd_pcm *pcm;
	struct snd_card *card;
	struct device *parent;
	int rc;
#ifdef VIRTUAL16
	if (!of_machine_is_compatible("linux,dummy-virt"))
		return -ENODEV;
#else
	if (!of_machine_is_compatible("honor,ylp-w00"))
		return -ENODEV;
#endif
	parent=root_device_register("ylp_spk40");
	if (IS_ERR(parent))
		return PTR_ERR(parent);
	rc=snd_card_new(parent,-1,"YLPSpk40",THIS_MODULE,0,&card);
	if (rc<0) {
		root_device_unregister(parent);
		return rc;
	}
	strscpy(card->driver,"YLPSpk40");
	strscpy(card->shortname,"YLP-W00 Speakers");
	strscpy(card->longname,"YLP-W00 Six Internal Speakers");
	rc=snd_pcm_new(card,"YLP Stereo",0,1,0,&pcm);
	if (rc<0)
		goto err;
	strscpy(pcm->name,"Six Speakers");
	snd_pcm_set_ops(pcm,SNDRV_PCM_STREAM_PLAYBACK,&ops36);
	rc=snd_pcm_set_managed_buffer_all(pcm,SNDRV_DMA_TYPE_VMALLOC,NULL,0,0);
	if (rc<0)
		goto err;
	rc=snd_card_register(card);
	if (rc<0)
		goto err;
	card36=card;
	pr_debug("A40 registered index=%d armed=0\n",card->number);
	return 0;
err:
	snd_card_free(card);
	root_device_unregister(parent);
	return rc;
}
MODULE_VERSION("slot192");
module_init(init36);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("YLP-W00 six protected speakers, ALSA playback");
