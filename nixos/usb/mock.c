// SPDX-License-Identifier: GPL-2.0-only
/* Model parameter transitions. No hardware, traffic or timing model. */
#include <assert.h>
#include <stdbool.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

struct bus { const char *name; } bus = { "gadget" };
struct device {
	const char *name, *driver;
	struct bus *bus;
	struct device *parent;
	int refs;
};
struct device host = { "a600000.usb", "dwc3-qcom" };
struct device aux = { "pmic_glink.power-supply.0", "qcom_battmgr_ro.pmic_glink_power_supply" };
struct power_supply { struct device dev; } supply = {.dev.parent=&aux};
union power_supply_propval { int intval; };
struct ops { bool pullup; } ops = { true };
struct usb_gadget {
	struct device dev;
	const char *name;
	bool connected, deactivated, udc;
	struct ops *ops;
	int state;
} gadget = {
	.dev = {"gadget.0", "configfs-gadget.ylp", &bus, &host},
	.name = "dwc3-gadget", .connected=true, .udc=true, .ops=&ops, .state=1
};
enum { USB_STATE_NOTATTACHED, USB_STATE_CONFIGURED };
struct kernel_param;
enum { POWER_SUPPLY_USB_TYPE_UNKNOWN, POWER_SUPPLY_USB_TYPE_SDP, POWER_SUPPLY_USB_TYPE_DCP,
       POWER_SUPPLY_USB_TYPE_CDP, POWER_SUPPLY_USB_TYPE_C = 5 };
enum { POWER_SUPPLY_PROP_ONLINE, POWER_SUPPLY_PROP_USB_TYPE };
static int raw = 1, pins, pauses, resumes, failure, requests, rpm_vote = 1, rpm_fail;
static unsigned long jiffies;
static bool queued, delay_sample;
static bool native;
struct work_struct;
#define HZ 100
#define time_after_eq(a,b) ((long)((a)-(b)) >= 0)
#define DEFINE_MUTEX(m) int m
#define mutex_lock(m) assert(!(*(m))++)
#define mutex_unlock(m) assert(! --*(m))
#define READ_ONCE(x) (x)
#define DECLARE_DELAYED_WORK(w,f) int w __attribute__((unused))
#define queue_delayed_work(q,w,t) do {assert(!queued && (t)==HZ); queued=true;} while (0)
#define pr_info(...) ((void)0)
#define pr_err(...) ((void)0)
#define dev_name(d) ((d)->name)
#define dev_driver_string(d) ((d)->driver)
#define device_property_read_bool(d, k) ((d) == &host && native && !strcmp(k, "usb-role-switch"))
#define power_supply_get_by_name(n) (&supply)
#define power_supply_put(p) ((void)0)
#define dev_to_usb_gadget(d) (&gadget)
#define get_device(d) ((d)->refs++, (d))
#define put_device(d) do { if (d) assert(--(d)->refs >= 0); } while (0)
#define try_module_get(m) (++pins)
#define module_put(m) assert(--pins == 0)
#define bus_find_device_by_name(b,start,n) get_device(&host)
#define device_find_child(d,k,fn) (fn(&gadget.dev,k) ? get_device(&gadget.dev) : NULL)
#define device_is_registered(d) true
#define cancel_delayed_work(w) do { queued = false; } while (0)
#define device_trylock(d) 1
#define device_unlock(d) ((void)0)
#define pm_runtime_mark_last_busy(d) ((void)0)
#define pm_runtime_allow(d) do { assert(gadget.deactivated && rpm_vote == 1); rpm_vote = 0; } while (0)
#define pm_runtime_resume_and_get(d) (rpm_fail ? -EIO : (++rpm_vote, 0))
#define pm_runtime_put(d) assert(--rpm_vote == 0)
#define pm_runtime_forbid(d) do { assert(rpm_vote == 1); rpm_vote++; } while (0)
#define pm_runtime_put_noidle(d) assert(--rpm_vote == 1)
#define sysfs_emit(buf,...) snprintf(buf,1024,__VA_ARGS__)

static int power_supply_get_property(struct power_supply *psy, int key,
				     union power_supply_propval *v)
{
	requests++;
	if (delay_sample) {
		jiffies++;
		delay_sample = false;
	}
	if (failure == 3)
		return -ETIMEDOUT;
	if (failure == 5)
		return -EHOSTDOWN;
	if (key == POWER_SUPPLY_PROP_ONLINE)
		v->intval = raw >= 0;
	else {
		assert(key == POWER_SUPPLY_PROP_USB_TYPE && raw >= 0);
		v->intval = raw > 8 ? 0 : raw;
		if (failure == 4)
			raw = -1;
	}
	return 0;
}

static int usb_gadget_deactivate(struct usb_gadget *g)
{
	assert(!g->deactivated && ++pauses == resumes + 1 && pins == 1 && rpm_vote == 1);
	if (failure == 1)
		return -ETIMEDOUT;
	g->deactivated = true;
	g->state = USB_STATE_NOTATTACHED;
	return 0;
}

static int usb_gadget_activate(struct usb_gadget *g)
{
	assert((raw == 1 || raw == 3 || raw == 5) && g->deactivated &&
	       ++resumes == pauses && pins == 1 && rpm_vote == 1);
	if (failure == 2)
		return -EIO;
	g->deactivated = false;
	return 0;
}
#include "port.inc"

static void feed(int value, int count)
{
	while (count--) {
		assert(queued && held && pins == 1);
		queued = false;
		jiffies += HZ;
		raw = value;
		poll_port(NULL);
		assert(gets == requests);
	}
}

#define CASE(s) (!strcmp(argv[1], s))
int main(int argc, char **argv)
{
	char buf[1024];
	assert(argc == 2 && command("arm\n", NULL) == -EINVAL && !requests);
	ready = true;
	if (CASE("native")) {
		native = true;
		assert(!command("arm\n", NULL) && phase == NATIVE);
		assert(!bound && !supply_dev && !host.refs && !queued && !held);
		assert(!gets && !requests && !edges && !pins && !pauses && !resumes);
		assert(command("arm\n", NULL) == -EINVAL);
		printf("PASS native owner has no legacy polling or PM changes\n");
		return 0;
	}
	if (CASE("cold_offline") || CASE("cold_wall") || CASE("cold_typec") ||
	    CASE("cold_cancel") || CASE("cold_timeout") || CASE("cold_cross")) {
		gadget.state = USB_STATE_NOTATTACHED;
		raw = CASE("cold_wall") ? 2 : (CASE("cold_typec") ? 5 : -1);
		int rc = command("arm\n", NULL);
		assert(!rc && phase == PAUSED && !pc_type && !rpm_vote &&
		       pauses == 1 && !resumes && pins == 1 && queued);
		assert(need_gap == (raw != -1));
		if (CASE("cold_offline")) {
			feed(2, 3);
			assert(phase == PAUSED && need_gap && !resumes && !rpm_vote);
			feed(-1, 2);
			assert(!need_gap);
			feed(1, 3);
			assert(phase == ENUMERATING && resumes == 1 && rpm_vote == 1);
			gadget.state = USB_STATE_CONFIGURED;
			feed(1, 1);
			assert(phase == WATCH && pc_type == 1 && rpm_vote == 1);
			feed(-1, 2);
			assert(phase == PAUSED && pauses == 2 && !rpm_vote);
		} else if (CASE("cold_wall")) {
			feed(2, 5);
			assert(phase == PAUSED && need_gap && !resumes && !rpm_vote);
			feed(-1, 2);
			assert(!need_gap);
			feed(3, 3);
			assert(phase == ENUMERATING && resumes == 1 && rpm_vote == 1);
			gadget.state = USB_STATE_CONFIGURED;
			feed(3, 1);
			assert(phase == WATCH && pc_type == 3 && rpm_vote == 1);
		} else if (CASE("cold_typec")) {
			feed(5, 5);
			assert(phase == PAUSED && need_gap && !resumes && !rpm_vote);
			feed(-1, 2);
			assert(!need_gap);
			feed(5, 3);
			assert(phase == ENUMERATING && resumes == 1 && rpm_vote == 1);
			gadget.state = USB_STATE_CONFIGURED;
			feed(5, 1);
			assert(phase == WATCH && pc_type == 5 && rpm_vote == 1);
		} else if (CASE("cold_cancel")) {
			feed(5, 3);
			assert(phase == ENUMERATING && resumes == 1 && rpm_vote == 1);
			feed(-1, 2);
			assert(phase == PAUSED && !pc_type && !need_gap && pauses == 2 && !rpm_vote);
			feed(1, 3);
			assert(phase == ENUMERATING && resumes == 2 && rpm_vote == 1);
			gadget.state = USB_STATE_CONFIGURED;
			feed(1, 1);
			assert(phase == WATCH && pc_type == 1 && rpm_vote == 1);
		} else {
			feed(5, 3);
			assert(phase == ENUMERATING && resumes == 1 && rpm_vote == 1);
			delay_sample = CASE("cold_cross");
			jiffies = deadline - HZ - delay_sample;
			feed(5, 1);
			assert(phase == PAUSED && !pc_type && need_gap &&
			       pauses == 2 && !rpm_vote && queued);
			feed(-1, 2);
			assert(!need_gap);
			feed(1, 3);
			assert(phase == ENUMERATING && resumes == 2 && rpm_vote == 1);
			gadget.state = USB_STATE_CONFIGURED;
			feed(1, 1);
			assert(phase == WATCH && pc_type == 1 && rpm_vote == 1);
		}
		assert(status(buf, NULL) > 0 && gets == requests);
		printf("PASS %s %s", argv[1], buf);
		return 0;
	}
	if (CASE("unsupported"))
		raw = 6;
	if (!strncmp(argv[1], "typec", 5))
		raw = 5;
	if (CASE("cdp"))
		raw = 3;
	int pc = raw;
	int rc = command("arm\n", NULL);
	assert(command("arm\n", NULL) == -EINVAL && gets == 3);
	if (CASE("unsupported")) {
		assert(rc == -ENOLINK && phase == STOPPED && !pins);
		goto end;
	}
	assert(!rc && phase == WATCH && pins == 1);
	assert(command("release\n", NULL) == -EINVAL);
	feed(-1, 1);
	feed(pc, 2);
	assert(!edges && last_type == ONLINE_ONLY);
	if (CASE("soccp_sleep")) {
		feed(-1, 1);
		failure = 5;
		feed(-1, 2);
		assert(!edges && !streak && last_rc == -EHOSTDOWN && phase == WATCH);
		failure = 0;
	}
	if (CASE("missed")) {
		feed(9, 10);
		feed(pc, 601);
		assert(!edges && phase == WATCH);
		failure = 3;
		feed(pc, 1);
		assert(phase == STOPPED && !command("release\n", NULL) && !pins);
		goto end;
	}
	if (CASE("detach_error"))
		failure = 1;
	feed(-1, 2);
	assert(edges == 1 && pauses == 1);
	if (failure == 1) {
		assert(last_rc == -ETIMEDOUT);
		goto failed;
	}
	assert(phase == PAUSED && gadget.state == USB_STATE_NOTATTACHED);
	if (CASE("soccp_sleep")) {
		feed(pc, 2);
		failure = 5;
		feed(pc, 2);
		assert(!resumes && !streak && last_rc == -EHOSTDOWN && phase == PAUSED);
		failure = 0;
	}
	if (CASE("supply_error")) {
		failure = 3;
		feed(pc, 1);
		assert(last_rc == -ETIMEDOUT && !resumes);
		goto failed;
	}
	if (CASE("typec_dcp") || CASE("typec_unknown")) {
		feed(CASE("typec_unknown") ? 9 : 2, 5);
		assert(need_gap && !resumes);
		feed(pc, 3);
		feed(-1, 1);
		feed(pc, 4);
		assert(need_gap && !resumes);
		feed(-1, 2);
		assert(!need_gap);
	}
	if (CASE("wall")) {
		feed(9, 10);
		feed(2, 10);
		feed(5, 3);
		feed(pc, 4);
		assert(!resumes && need_gap && wall_samples == 3);
		feed(-1, 2);
		assert(!need_gap);
	}
	feed(pc, 2);
	failure = 4;
	feed(pc, 1);
	assert(!resumes && last_type == OFFLINE && phase == PAUSED);
	failure = CASE("activate_error") ? 2 : 0;
	feed(pc, 3);
	assert(edges == 2 && resumes == 1);
	if (failure == 2) {
		assert(last_rc == -EIO && !rpm_vote && gadget.deactivated);
		goto failed;
	}
	assert(phase == ENUMERATING && command("release\n", NULL) == -EINVAL);
	if (CASE("no_config") || CASE("known_cross")) {
		delay_sample = CASE("known_cross");
		jiffies = deadline - HZ - delay_sample;
		feed(pc, 1);
		assert(last_rc == -ETIMEDOUT && probe_rc == -ETIMEDOUT && queued &&
		       phase == PAUSED && !rpm_vote && need_gap && gadget.deactivated);
		feed(pc, 45);
		assert(probe_rc == -ETIMEDOUT && !rpm_vote && resumes == 1);
		feed(-1, 2);
		feed(pc, 3);
		assert(phase == ENUMERATING && resumes == 2 && rpm_vote);
	}
	gadget.state = USB_STATE_CONFIGURED;
	feed(pc, 1);
	assert(phase == WATCH && !last_rc && held);
	assert(command("release\n", NULL) == -EINVAL);
	feed(pc, 601);
	feed(-1, 2);
	if (CASE("typec_timeout") || CASE("typec_cancel") || CASE("typec_wall")) {
		feed(pc, 3);
		assert(phase == ENUMERATING && rpm_vote);
		if (CASE("typec_cancel")) {
			feed(-1, 2);
		} else {
			if (CASE("typec_wall"))
				feed(2, 1);
			else {
				jiffies = deadline;
				feed(pc, 1);
			}
			assert(need_gap);
			feed(pc, 40);
			assert(resumes == 2);
			feed(-1, 2);
		}
		assert(phase == PAUSED && !need_gap && !rpm_vote);
	} else if (pc != 5) {
		feed(2, 603);
		feed(-1, 2);
	}
	feed(pc, 3);
	assert(phase == ENUMERATING && edges == 2 * resumes && resumes == pauses && resumes >= 2);
	gadget.state = USB_STATE_CONFIGURED;
	feed(pc, 1);
	assert(phase == WATCH && held && queued && !last_rc);
	printf("PASS %s two cycles, %u GETs\n", argv[1], gets);
	return 0;
failed:
	assert(phase == STOPPED && held && pins && command("release\n", NULL) == -EINVAL);
end:
	assert(!queued && !host.refs && !lock && command("arm\n", NULL) == -EINVAL);
	assert(status(buf,NULL)>0 && gets == requests);
	printf("PASS %s %s", argv[1], buf);
}
