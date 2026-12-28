/* SPDX-License-Identifier: GPL-2.0-only */
#include "pads.h"
enum action17 { CHECK17, INIT17, READY17, END17, ACTIVE31 };
#ifdef VIRTUAL16
#include "fixture.h"
#else
#include <linux/gpio/driver.h>
#include <linux/pinctrl/machine.h>
#include <linux/pinctrl/pinconf-generic.h>

/* MSM implements group configuration only. Use a temporary consumer with
 * exactly two group maps. Do not replace the live VA consumer's state. */
static int electrical17(void)
{
	static unsigned long cfg17[] = {
		PIN_CONF_PACKED(PIN_CONFIG_BIAS_PULL_DOWN, 1),
		PIN_CONF_PACKED(PIN_CONFIG_DRIVE_STRENGTH, 2),
	};
	struct device *dev;
	struct pinctrl *ctrl;
	struct pinctrl_state *st;
	struct gpio_chip *gc = gpiod_to_chip(state.rst[0]);
	const char *name;
	int rc;

	if (!gc || !gc->parent || gc != gpiod_to_chip(state.rst[1]) ||
	    !of_device_is_compatible(gc->parent->of_node, "qcom,kaanapali-tlmm") ||
	    gpiod_hwgpio(state.rst[0]) != 173 || gpiod_hwgpio(state.rst[1]) != 176)
		return -ENODEV;
	name = dev_name(gc->parent);
	dev = root_device_register("ylp-audio17-rst");
	if (IS_ERR(dev))
		return PTR_ERR(dev);
	{
		struct pinctrl_map maps[] = {
			PIN_MAP_CONFIGS_GROUP(dev_name(dev), "reset-idle", name, "gpio173", cfg17),
			PIN_MAP_CONFIGS_GROUP(dev_name(dev), "reset-idle", name, "gpio176", cfg17),
		};

		rc = pinctrl_register_mappings(maps, ARRAY_SIZE(maps));
		if (!rc) {
			ctrl = pinctrl_get(dev);
			if (IS_ERR(ctrl)) {
				rc = PTR_ERR(ctrl);
			} else {
				st = pinctrl_lookup_state(ctrl, "reset-idle");
				rc = IS_ERR(st) ? PTR_ERR(st) : pinctrl_select_state(ctrl, st);
				pinctrl_put(ctrl);
			}
			pinctrl_unregister_mappings(maps);
		}
	}
	root_device_unregister(dev);
	return rc;
}

static int line17(int g, int *dir, int *raw)
{
	*dir = gpiod_get_direction(state.rst[g]);
	if (*dir < 0)
		return *dir;
	*raw = gpiod_get_raw_value_cansleep(state.rst[g]);
	return *raw < 0 ? *raw : 0;
}

static int apply17(int g)
{
	return gpiod_direction_output_raw(state.rst[g], g);
}

struct io17 {
	struct regmap *map;
	unsigned int base;
};

static int fetch17(struct io17 *io, struct pad17 *p)
{
	return sample17(io->map, io->base, p);
}

static int write17(struct io17 *io, unsigned int reg, unsigned int mask,
		   unsigned int value)
{
	unsigned int got;

	TRY(regmap_update_bits(io->map, io->base + reg, mask, value));
	TRY(regmap_read_bypassed(io->map, io->base + reg, &got));
	return (got & mask) == value ? 0 : -EUCLEAN;
}
#endif

static int transition17(int i, struct io17 *io, enum action17 how)
{
	struct pad17 p;
	int side = i / 3;

	TRY(fetch17(io, &p));
	if (how == ACTIVE31) {
		/* Read only. Check the high latch, then reuse the exact
		 * type, normal source, enable, direction and VIN predicates. */
		if (!(p.out & BIT(7)))
			return -EUCLEAN;
		p.out &= ~BIT(7);
		TRY(eligible17(&p, side));
		return idle17(&p, side) ? 0 : -EUCLEAN;
	}
	TRY(eligible17(&p, side));
	if (idle17(&p, side) || how == CHECK17)
		return 0;
	if (how == END17 && !state.pins_ready)
		return 0; /* Aborted before OE. Still a verified input. */
	if (how != INIT17)
		return -EUCLEAN;

	/* Only from digital input. Program the inactive output first. No
	 * D/F change to other GPIO registers, drive strength or regulators. */
	TRY(write17(io, 0x44, 0x8f, 0));
	TRY(write17(io, 0x41, 7, side));
	TRY(fetch17(io, &p));
	if ((p.mode & 3) || (p.vin & 7) != side || (p.out & 0x8f))
		return -EUCLEAN;
	TRY(write17(io, 0x40, 3, 1));
	if (!(p.en & BIT(7)))
		TRY(write17(io, 0x46, BIT(7), BIT(7)));
	TRY(fetch17(io, &p));
	return idle17(&p, side) ? 0 : -EUCLEAN;
}

static int pin17(int i, enum action17 how)
{
#ifdef VIRTUAL16
	struct io17 io = { .i = i };

	return transition17(i, &io, how);
#else
	struct spmi_device *dev = state.pm[i / 3];
	struct io17 io = { .base = 0x8800 + 0x100 * (boost_pin[i] - 1) };
	int rc = -ENODEV;

	device_lock(&dev->dev);
	io.map = dev_get_regmap(&dev->dev, NULL);
	if (dev->dev.driver && io.map)
		rc = transition17(i, &io, how);
	device_unlock(&dev->dev);
	return rc;
#endif
}

static int lines17(enum action17 how)
{
	int g, dir, raw;

	for (g = 0; g < 2; g++) {
		if (how == INIT17)
			TRY(apply17(g));
		TRY(line17(g, &dir, &raw));
		if (dir == 1 && (how == CHECK17 || (how == END17 && !state.pins_ready)))
			continue;
		if (dir || raw != g) {
			pr_err("A40 reset17 group=%d stage=%d dir=%d raw=%d\n", g, how, dir, raw);
			return -EUCLEAN;
		}
	}
	return 0;
}

static int boosts17(enum action17 how)
{
	int i, rc, first = 0;

	for (i = 0; i < ARRAY_SIZE(boost_pin); i++) {
		if (!boost_pin[i])
			continue;
		rc = pin17(i, how);
		if (rc) {
			pr_err("A40 boost17 ctl=%d stage=%d rc=%d\n", i, how, rc);
			if (how != END17)
				return rc;
			if (!first)
				first = rc;
		}
	}
	return first;
}

static int prepare17(void)
{
	TRY(lines17(CHECK17));
	TRY(boosts17(CHECK17));
	state.pins_checked = true;
	TRY(electrical17());
	TRY(lines17(INIT17));
	TRY(boosts17(INIT17));
	TRY(lines17(READY17));
	TRY(boosts17(READY17));
	state.pins_ready = true;
	pr_debug("A40 pins17 reset=3 low=1b verified=1\n");
	return 0;
}

static int finish17(void)
{
	int rc, line;

	if (!state.pins_checked)
		return 0;
	rc = boosts17(END17);
	line = lines17(END17);
	pr_debug("A40 pins17 stop boost=%d reset=%d ready=%d\n", rc, line, state.pins_ready);
	return rc ?: line;
}
