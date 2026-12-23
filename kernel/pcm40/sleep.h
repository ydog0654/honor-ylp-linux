/* SPDX-License-Identifier: GPL-2.0-only */
/* Included by pcm.h after the playback worker and ALSA callbacks. */
#include <linux/suspend.h>
#include <linux/ylp_sleep.h>

static struct snd_pcm *sleep_pcm36;
static unsigned int sleep_cycles36;

module_param_named(sleep_cycles, sleep_cycles36, uint, 0444);
module_param_named(sleep_held, sleep_held36, bool, 0444);

static int sleep_notify36(struct notifier_block *nb, unsigned long event, void *data)
{
	int ret;

	if (event == PM_POST_SUSPEND) {
		/* Also called on veto. A failed awake kick leaves START closed. */
		guard(spinlock_irqsave)(&gate36);
		sleep_pcm36->no_device_suspend = false;
		WRITE_ONCE(sleep_held36, false);
		return NOTIFY_OK;
	}
	if (event != PM_SUSPEND_PREPARE)
		return NOTIFY_DONE;

	/* Exclude START without racing the worker into an XRUN. Let ALSA
	 * change the stream state and request the stop under its own lock.
	 */
	scoped_guard(spinlock_irqsave, &gate36) {
		if (sleep_held36 || blocked36)
			return notifier_from_errno(-EBUSY);
		if (fault36)
			return notifier_from_errno(-EIO);
		WRITE_ONCE(sleep_held36, true);
	}

	ret = snd_pcm_suspend_all(sleep_pcm36);
	if (!ret && READ_ONCE(active36))
		ret = -EBUSY;
	/* A concurrent DROP may already have claimed sync_stop. Join it
	 * outside both locks. ALSA does not forward the worker's errors.
	 */
	if (!ret)
		flush_work(&work36);

	guard(spinlock_irqsave)(&gate36);
	if (!ret && (fault36 || (cycles36 && (!state.ready || state.cleanup ||
					     state.lost || state.closed != state.touched))))
		ret = -EIO;
	if (!ret && (blocked36 || READ_ONCE(active36)))
		ret = -EBUSY;
	if (ret) {
		/* The rejecting notifier does not receive a compensating POST. */
		WRITE_ONCE(sleep_held36, false);
		return notifier_from_errno(ret);
	}

	/* Skip the generic PCM device callback only for the transition we
	 * actually own. No RESUME capability: users prepare and start anew.
	 */
	sleep_pcm36->no_device_suspend = true;
	WRITE_ONCE(sleep_cycles36, sleep_cycles36 + 1);
	return NOTIFY_OK;
}

static struct notifier_block sleep_nb36 = {
	.notifier_call = sleep_notify36,
	.priority = 1, /* Before QSH on PREPARE and after awake on POST. */
};

static int register_sleep_card36(struct snd_pcm *pcm, struct snd_card *card)
{
	unsigned int flags = lock_system_sleep();
	int ret;

	sleep_pcm36 = pcm;
	ret = blocking_notifier_chain_register(&ylp_stream_chain, &sleep_nb36);
	if (!ret) {
		ret = snd_card_register(card);
		if (ret)
			blocking_notifier_chain_unregister(&ylp_stream_chain, &sleep_nb36);
	}
	unlock_system_sleep(flags);
	return ret;
}
