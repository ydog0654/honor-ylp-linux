// SPDX-License-Identifier: GPL-2.0-only
/* YLP unified1: follow physical unplug and data-host return locally. */
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/property.h>
#include <linux/reboot.h>
#include <linux/usb/gadget.h>
#include <linux/pm_runtime.h>
#include <linux/utsname.h>
#include <linux/workqueue.h>
#include <generated/utsrelease.h>

#define TARGET UTS_RELEASE
#define ONLINE_ONLY (-2)
#define OFFLINE (-1)
#define ENUM_TIMEOUT (30 * HZ)

enum phase { IDLE, WATCH, PAUSED, ENUMERATING, STOPPED, RELEASED, WAITING, NATIVE };
static enum phase phase;
static DEFINE_MUTEX(lock);
static struct device *bound, *supply_dev;
static unsigned long deadline;
static int pc_type, last_type, last_rc, probe_rc;
static unsigned int streak, gets, edges, wall_samples;
static bool ready, held, need_gap;
static void poll_port(struct work_struct *work);
static DECLARE_DELAYED_WORK(poll_work, poll_port);

static int match_gadget(struct device *d, const void *unused)
{
	return d->bus && !strcmp(d->bus->name, "gadget") &&
	       !strncmp(dev_name(d), "gadget.", 7);
}

static int bind_port(void)
{
	struct device *parent;
	int rc = -EAGAIN;

	parent = bus_find_device_by_name(&platform_bus_type, NULL, "a600000.usb");
	if (!parent)
		return -EAGAIN;
	if (!device_trylock(parent))
		goto out;
	if (parent->driver) {
		if (strcmp(dev_driver_string(parent), "dwc3-qcom"))
			rc = -ESTALE;
		else if (device_property_read_bool(parent, "usb-role-switch"))
			rc = -EALREADY;
		else
			bound = device_find_child(parent, NULL, match_gadget);
	}
	device_unlock(parent);
out:
	put_device(parent);
	return bound ? 0 : rc;
}

/* While watching the PC only ONLINE is needed. Once paused, qualify data
 * with the same class as the original configured PC. A changed
 * ONLINE across USB_TYPE invalidates that sample.
 */
static int sample(int *type)
{
	struct power_supply *psy;
	struct device *aux;
	union power_supply_propval v;
	int rc = -ENODEV;

	psy = power_supply_get_by_name("qcom-battmgr-usb");
	if (!psy)
		return supply_dev ? -ENODEV : -EAGAIN;
	aux = psy->dev.parent;
	if (!aux || (supply_dev && supply_dev != &psy->dev) ||
	    strcmp(dev_name(aux), "pmic_glink.power-supply.0"))
		goto out;
	if (!device_trylock(aux)) {
		rc = -EBUSY;
		goto out;
	}
	if (!aux->driver || strcmp(dev_driver_string(aux),
				  "qcom_battmgr_ro.pmic_glink_power_supply"))
		goto unlock;
	if (!supply_dev)
		supply_dev = get_device(&psy->dev);
	gets++;
	rc = power_supply_get_property(psy, POWER_SUPPLY_PROP_ONLINE, &v);
	if (rc)
		goto unlock;
	/* Once the charger class is stable, wait for a real offline edge. */
	if (!v.intval || phase == WATCH || (phase == PAUSED && need_gap)) {
		*type = v.intval ? ONLINE_ONLY : OFFLINE;
		goto unlock;
	}
	gets++;
	rc = power_supply_get_property(psy, POWER_SUPPLY_PROP_USB_TYPE, &v);
	if (rc)
		goto unlock;
	*type = v.intval;
	gets++;
	rc = power_supply_get_property(psy, POWER_SUPPLY_PROP_ONLINE, &v);
	if (!rc && !v.intval)
		*type = OFFLINE;
unlock:
	device_unlock(aux);
out:
	power_supply_put(psy);
	return rc;
}

/* Called with the bound gadget locked. Never manufacture a USB state. */
static int check_port(struct usb_gadget *g)
{
	if (!device_is_registered(bound))
		return -ESTALE;
	if (phase == WAITING && !bound->driver)
		return -EAGAIN;
	if (!bound->driver || strcmp(dev_driver_string(bound), "configfs-gadget.ylp") ||
	    !bound->parent || strcmp(dev_driver_string(bound->parent), "dwc3-qcom") ||
	    !g->name || strcmp(g->name, "dwc3-gadget") || !g->udc ||
	    !g->ops || !g->ops->pullup || !g->connected ||
	    g->deactivated != (phase == PAUSED))
		return -ESTALE;
	if (phase == PAUSED && READ_ONCE(g->state) != USB_STATE_NOTATTACHED)
		return -EIO;
	return 0;
}

/* Release the wrapper only after the UDC confirms disconnect. */
static int pause_port(struct usb_gadget *g, bool require_offline)
{
	int rc;

	edges++;
	rc = usb_gadget_deactivate(g);
	if (rc)
		return rc;
	if (!g->deactivated || READ_ONCE(g->state) != USB_STATE_NOTATTACHED)
		return -EIO;
	need_gap = require_offline;
	streak = 0;
	phase = PAUSED;
	pm_runtime_mark_last_busy(bound->parent);
	pm_runtime_allow(bound->parent);
	return 0;
}

static int advance(int type)
{
	struct usb_gadget *g = dev_to_usb_gadget(bound);
	int rc;

	if (!streak || type != last_type) {
		pr_info("ylp_usb_auto_c phase=%u class=%d udc=%u gets=%u\n",
			phase, type, READ_ONCE(g->state), gets);
		last_type = type;
		streak = 0;
	}
	streak++;
	switch (phase) {
	case WAITING:
		if (READ_ONCE(g->state) == USB_STATE_CONFIGURED) {
			if (type == OFFLINE || type == POWER_SUPPLY_USB_TYPE_UNKNOWN)
				return -EAGAIN;
			if (type != POWER_SUPPLY_USB_TYPE_SDP &&
			    type != POWER_SUPPLY_USB_TYPE_CDP &&
			    type != POWER_SUPPLY_USB_TYPE_C)
				return -ENOLINK;
			if (!try_module_get(THIS_MODULE))
				return -ENODEV;
			held = true;
			pc_type = type;
			phase = WATCH;
			break;
		}
		/* Cold boot without a configured PC host: pause gadget and
		 * allow DWC3 runtime suspend immediately until a host attaches.
		 */
		if (READ_ONCE(g->state) != USB_STATE_NOTATTACHED ||
		    type == POWER_SUPPLY_USB_TYPE_SDP || type == POWER_SUPPLY_USB_TYPE_CDP)
			return -EAGAIN;
		if (type != OFFLINE && type != POWER_SUPPLY_USB_TYPE_DCP &&
		    type != POWER_SUPPLY_USB_TYPE_UNKNOWN && type != POWER_SUPPLY_USB_TYPE_C)
			return -ENOLINK;
		if (!try_module_get(THIS_MODULE))
			return -ENODEV;
		held = true;
		return pause_port(g, type != OFFLINE);
	case WATCH:
		if (type == OFFLINE && streak >= 2)
			return pause_port(g, false);
		break;
	case PAUSED:
		/* Once another source has settled, never treat in-place
		 * reclassification as a cable change.
		 */
		if (type == OFFLINE) {
			if (streak >= 2)
				need_gap = false;
			break;
		}
		if (type == ONLINE_ONLY)
			break;
		if (pc_type ? (type != pc_type) :
		    (type != POWER_SUPPLY_USB_TYPE_SDP &&
		     type != POWER_SUPPLY_USB_TYPE_CDP &&
		     type != POWER_SUPPLY_USB_TYPE_C)) {
			wall_samples++;
			if (streak >= 3)
				need_gap = true;
			break;
		}
		/* A debounced PC return is enough to try enumeration. */
		if (need_gap || streak < 3)
			break;
		edges++;
		/* Restore the wrapper and re-pin the entire enumeration window. */
		rc = pm_runtime_resume_and_get(bound->parent);
		if (rc < 0)
			return rc;
		rc = usb_gadget_activate(g);
		if (rc) {
			/* DWC3 still owns its halt check before any PHY exit. */
			pm_runtime_put(bound->parent);
			return rc;
		}
		pm_runtime_forbid(bound->parent);
		pm_runtime_put_noidle(bound->parent);
		if (g->deactivated || !g->connected)
			return -EIO;
		deadline = jiffies + ENUM_TIMEOUT;
		phase = ENUMERATING;
		break;
	case ENUMERATING:
		if (type == OFFLINE) {
			if (streak >= 2)
				return pause_port(g, false);
			break;
		}
		/* Recheck after the supply reads, including at the deadline. */
		if (READ_ONCE(g->state) == USB_STATE_CONFIGURED) {
			if (!pc_type && (type == POWER_SUPPLY_USB_TYPE_SDP ||
					 type == POWER_SUPPLY_USB_TYPE_CDP ||
					 type == POWER_SUPPLY_USB_TYPE_C))
				pc_type = type;
			if (!pc_type)
				break;
			probe_rc = 0;
			need_gap = false;
			streak = 0;
			phase = WATCH;
			break;
		}
		if (type != POWER_SUPPLY_USB_TYPE_SDP &&
		    type != POWER_SUPPLY_USB_TYPE_CDP &&
		    type != POWER_SUPPLY_USB_TYPE_C)
			return pause_port(g, true);
		if ((pc_type && type != pc_type) || time_after_eq(jiffies, deadline)) {
			/* Never try a second activation on the same attachment. */
			rc = pause_port(g, true);
			if (rc)
				return rc;
			if (type != POWER_SUPPLY_USB_TYPE_C ||
			    (pc_type && pc_type != POWER_SUPPLY_USB_TYPE_C)) {
				probe_rc = pc_type && type != pc_type ? -ENOLINK : -ETIMEDOUT;
				return probe_rc;
			}
		}
		break;
	default:
		return -EINVAL;
	}
	return 0;
}

static int tick(bool *retry)
{
	enum phase before = phase;
	struct usb_gadget *g;
	int rc, type = OFFLINE;

	if (!bound) {
		rc = bind_port();
		/* Older root filesystems can still ask us to arm. Stay idle. */
		if (rc == -EALREADY) {
			phase = NATIVE;
			return 0;
		}
		if (rc) {
			*retry = rc == -EAGAIN;
			return rc;
		}
	}
	rc = sample(&type);
	if (rc) {
		/* The paired supply distinguishes no sample or no submission
		 * from a retired channel or a submitted transaction timeout.
		 */
		*retry = rc == -ENODATA || rc == -EHOSTDOWN || rc == -EAGAIN || rc == -EBUSY;
		return rc;
	}
	if (!device_trylock(bound)) {
		*retry = true;
		return -EBUSY;
	}
	g = dev_to_usb_gadget(bound);
	rc = check_port(g);
	if (!rc)
		rc = advance(type);
	if (rc && phase == WAITING && !held && rc == -EAGAIN)
		*retry = true;
	if (rc && before == ENUMERATING && phase == PAUSED)
		*retry = true;
	device_unlock(bound);
	if (!rc && phase != before)
		pr_info("ylp_usb_auto_c phase=%u edges=%u gets=%u\n", phase, edges, gets);
	return rc;
}

/* lock protects parameters and the only worker. The self-reference lasts
 * across cable changes. Only a stop before the first edge permits release.
 */
static int step(void)
{
	bool retry = false;

	last_rc = tick(&retry);
	if (phase == NATIVE)
		return 0;
	if (last_rc && !retry) {
		phase = STOPPED;
		pr_err("ylp_usb_auto_c stopped rc=%d edges=%u gets=%u\n", last_rc, edges, gets);
		return last_rc;
	}
	if (retry)
		streak = 0;
	queue_delayed_work(system_freezable_wq, &poll_work, HZ);
	return 0;
}

static void poll_port(struct work_struct *work)
{
	mutex_lock(&lock);
	if (ready && phase != RELEASED)
		step();
	mutex_unlock(&lock);
}

static int command(const char *val, const struct kernel_param *kp)
{
	int rc = -EINVAL;

	mutex_lock(&lock);
	if (ready && phase == IDLE && !strcmp(val, "arm\n")) {
		phase = WAITING;
		rc = step();
	} else if (phase == WAITING && !strcmp(val, "release\n")) {
		phase = RELEASED;
		cancel_delayed_work(&poll_work);
		put_device(supply_dev);
		put_device(bound);
		supply_dev = NULL;
		bound = NULL;
		rc = 0;
	} else if (held && phase == STOPPED && !edges &&
		   !strcmp(val, "release\n")) {
		phase = RELEASED;
		held = false;
		module_put(THIS_MODULE);
		rc = 0;
	}
	mutex_unlock(&lock);
	return rc;
}

static int status(char *buf, const struct kernel_param *kp)
{
	int len;

	mutex_lock(&lock);
	len = sysfs_emit(buf,
			 "phase=%u rc=%d edges=%u held=%u pc=%d class=%d other=%u gap_needed=%u gets=%u probe_rc=%d\n",
			 phase, last_rc, edges, held, pc_type, last_type, wall_samples,
			 need_gap, gets, probe_rc);
	mutex_unlock(&lock);
	return len;
}

static const struct kernel_param_ops control = { .set = command, .get = status };
module_param_cb(control, &control, NULL, 0600);

static int stop_worker(struct notifier_block *nb, unsigned long event, void *data)
{
	mutex_lock(&lock);
	ready = false;
	mutex_unlock(&lock);
	cancel_delayed_work_sync(&poll_work);
	return NOTIFY_DONE;
}

static struct notifier_block shutdown_nb = { .notifier_call = stop_worker };

static int __init port_init(void)
{
	int rc;

	if (strcmp(init_utsname()->release, TARGET))
		return -ENODEV;
	rc = register_reboot_notifier(&shutdown_nb);
	if (rc)
		return rc;
	ready = true;
	return 0;
}

static void __exit port_exit(void)
{
	unregister_reboot_notifier(&shutdown_nb);
	cancel_delayed_work_sync(&poll_work);
	put_device(supply_dev);
	put_device(bound);
}
module_init(port_init);
module_exit(port_exit);
MODULE_LICENSE("GPL");
MODULE_INFO(ylp_target, TARGET);
MODULE_DESCRIPTION("YLP unified1 cable-driven gadget detach and host return");
