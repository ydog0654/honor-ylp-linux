/* SPDX-License-Identifier: GPL-2.0-only */
static const char * const buses[] = {
	"/soc@0/geniqup@9c0000/i2c@990000", "/soc@0/geniqup@1ac0000/i2c@1a8c000",
};
static int claim_addresses(void)
{
	struct session16 *s = &state;
	int i;

	for (i = 0; i < 6; ++i) {
		struct i2c_client *c = i2c_new_dummy_device(s->adapter[i/3],address[i]);

		if (IS_ERR(c))
			return PTR_ERR(c);
		s->client[i] = c;
	}
	return 0;
}

static void release_addresses(void)
{
	int i;

	for (i = 5; i >= 0; --i)
		if (state.client[i]) {
			i2c_unregister_device(state.client[i]);
			state.client[i] = NULL;
		}
}
#ifdef VIRTUAL16
static int connect16(void);
static void disconnect16(void);
static int get_uv(int *uv);
static int get_temp(int *temp);
static int boost16(int i, int high);
static int reset16(int group, bool active);
static int va16(bool active);
static int clock16(bool active);
#else
#include "provider.h"

static int get_temp(int *temp)
{
	union power_supply_propval v;

	TRY(power_supply_get_property(state.battery, POWER_SUPPLY_PROP_TEMP, &v));
	*temp = v.intval;
	return 0;
}

static int get_uv(int *uv)
{
	union power_supply_propval v;
	int rc = power_supply_get_property(state.battery, POWER_SUPPLY_PROP_VOLTAGE_NOW, &v);

	if (rc || v.intval <= 0)
		return rc ?: -ENODATA;
	*uv = v.intval;
	return 0;
}

/* After prepare17 only. Keep the original strict output check. */
static int boost16(int i, int high)
{
	int side = i/3;
	struct spmi_device *pm = state.pm[side];
	unsigned int base = 0x8800 + 0x100*(boost_pin[i]-1), val;
	struct regmap *map;
	int rc = -ENODEV;

	if (!boost_pin[i] || !pm)
		return -EINVAL;
	device_lock(&pm->dev);
	map = dev_get_regmap(&pm->dev,NULL);
	if (!pm->dev.driver || !map)
		goto out;
	if (high < 0) {
		/* Exactly the observation predicates from the prior volume. */
		rc = regmap_read_bypassed(map,base+4,&val);
		if (rc || val != 0x10)
			goto mismatch;
		rc = regmap_read_bypassed(map,base+5,&val);
		if (rc || val < 0x10 || val > 0x15)
			goto mismatch;
		rc = regmap_read_bypassed(map,base+0x46,&val);
		if (rc || !(val & BIT(7)))
			goto mismatch;
		rc = regmap_read_bypassed(map,base+0x40,&val);
		if (rc || (val & 3) != 1)
			goto mismatch;
		rc = regmap_read_bypassed(map,base+0x41,&val);
		if (rc || (val & 7) != side)
			goto mismatch;
	} else {
		rc = regmap_update_bits(map,base+0x44,BIT(7),high ? BIT(7) : 0);
		if (rc)
			goto out;
	}
	rc = regmap_read_bypassed(map,base+0x44,&val);
	if (rc || (val & 0x8f) != (high > 0 ? 0x80 : 0))
		goto mismatch;
	goto out;
mismatch:
	rc = rc ?: -EUCLEAN;
out:
	device_unlock(&pm->dev);
	return rc;
}

static int reset16(int group, bool active)
{
	struct gpio_desc *line = state.rst[group];
	int raw = active ^ group;

	TRY(gpiod_direction_output_raw(line,raw));
	if (active && group)
		usleep_range(5000,6000);
	return !gpiod_get_direction(line) && gpiod_get_raw_value_cansleep(line) == raw ? 0 : -EIO;
}

static int va16(bool active)
{
	return pinctrl_select_state(state.ctrl,active ? state.active : state.idle);
}
static int clock16(bool active)
{
	return q6prm_set_lpass_clock(&state.prm->dev, 0x208,
				     LPASS_CLK_ATTRIBUTE_COUPLE_NO, Q6PRM_LPASS_CLK_ROOT_DEFAULT,
				     active ? 48000 * 8 * 32 : 0);
}

static struct platform_device *lookup16(const char *compatible)
{
	struct device_node *np = of_find_compatible_node(NULL,NULL,compatible);
	struct platform_device *d = np ? of_find_device_by_node(np) : NULL;

	of_node_put(np);
	return d;
}

static int connect16(void)
{
	struct session16 *s = &state;
	struct device_node *np;
	struct of_phandle_args args;
	struct device *dev;
	gpr_device_t *svc;
	int i;

	s->pins = lookup16("honor,ylp-audio16");
	s->prm = lookup16("qcom,q6prm-lpass-clocks");
	s->dais = lookup16("qcom,q6apm-dais");
	if (!s->pins || !s->dais || !s->prm || !device_is_bound(&s->dais->dev) ||
	    !device_is_bound(&s->prm->dev))
		return -ENODEV;
	dev = &s->dais->dev;
	if (!dev->parent || !dev->parent->parent ||
	    !of_device_is_compatible(dev->parent->parent->of_node,"qcom,gpr") ||
	    !of_device_is_compatible(dev->parent->of_node,"qcom,q6apm") ||
	    !device_is_bound(dev->parent) || !s->prm->dev.parent ||
	    !of_device_is_compatible(s->prm->dev.parent->of_node,"qcom,q6prm"))
		return -ENODEV;
	svc = to_apr_device(dev->parent);
	if (svc->domain_id != GPR_DOMAIN_ID_ADSP || svc->svc_id != GPR_APM_MODULE_IID)
		return -ENODEV;
	TRY(of_parse_phandle_with_fixed_args(dev->of_node,"iommus",1,0,&args));
	s->sid = args.args[0] & 0xf;
	of_node_put(args.np);
	if (args.args[0] != 0x1001 || !device_iommu_mapped(dev))
		return -ENODEV;
	s->port = gpr_alloc_port(svc,dev,received,s);
	if (IS_ERR(s->port))
		return PTR_ERR(s->port);
	s->pcm = dma_alloc_coherent(dev, ALLOC16, &s->dma, GFP_KERNEL);
	if (!s->pcm)
		return -ENOMEM;
	if (upper_32_bits(s->dma) || !IS_ALIGNED(s->dma,4096))
		return -ERANGE;
	s->phys = (u64)s->sid << 32 | s->dma;
	s->battery = power_supply_get_by_name("qcom-battmgr-bat");
	if (!s->battery)
		return -ENODEV;
	s->ctrl = pinctrl_get(&s->pins->dev);
	if (IS_ERR(s->ctrl))
		return PTR_ERR(s->ctrl);
	s->active = pinctrl_lookup_state(s->ctrl,"va-active");
	s->idle = pinctrl_lookup_state(s->ctrl,"va-idle");
	if (IS_ERR(s->active) || IS_ERR(s->idle))
		return -ENODEV;
	for (i = 0; i < 2; i++) {
		static const char * const pmic[] = {
			"/soc@0/arbiter@c400000/spmi@c426000/pmic@3",
			"/soc@0/arbiter@c400000/spmi@c426000/pmic@5",
		};

		np = of_find_node_by_path(buses[i]);
		if (!np || !of_property_read_bool(np,"honor,ylp-audio15-observe") ||
		    of_get_child_count(np)) {
			of_node_put(np);
			return -ENODEV;
		}
		s->adapter[i] = i2c_get_adapter_by_fwnode(of_fwnode_handle(np));
		of_node_put(np);
		if (!s->adapter[i] || !i2c_check_functionality(s->adapter[i],I2C_FUNC_I2C))
			return -ENODEV;
		np = of_find_node_by_path(pmic[i]);
		for (int k = 3 * i; k < 3 * i + 2; k++) {
			int rc = provider33(np, 3 + 2 * i, boost_pin[k],
					    &s->pins->dev, &s->claim33[k]);

			pr_debug("A40 owner ctl=%d pin=%u rc=%d\n", k, boost_pin[k], rc);
			if (rc) {
				of_node_put(np);
				return rc;
			}
		}
		s->pm[i] = spmi_find_device_by_of_node(np);
		of_node_put(np);
		if (!s->pm[i] || s->pm[i]->usid != 3+2*i)
			return -ENODEV;
		s->rst[i] = gpiod_get_index(&s->pins->dev,"reset",i,GPIOD_ASIS);
		if (IS_ERR(s->rst[i]))
			return PTR_ERR(s->rst[i]);
	}
	return claim_addresses();
}

static void disconnect16(void)
{
	struct session16 *s = &state;
	int i;

	release_addresses();
	for (i = 5; i >= 0; i--)
		if (s->claim33[i]) {
			gpiod_put(s->claim33[i]);
			s->claim33[i] = NULL;
		}
	for (i = 1; i >= 0; i--) {
		if (!IS_ERR_OR_NULL(s->rst[i]))
			gpiod_put(s->rst[i]);
		if (s->pm[i])
			spmi_device_put(s->pm[i]);
		if (s->adapter[i])
			i2c_put_adapter(s->adapter[i]);
	}
	if (s->battery)
		power_supply_put(s->battery);
	if (!IS_ERR_OR_NULL(s->ctrl))
		pinctrl_put(s->ctrl);
	if (!IS_ERR_OR_NULL(s->port))
		gpr_free_port(s->port);
	if (s->pcm)
		dma_free_coherent(&s->dais->dev, ALLOC16, s->pcm, s->dma);
	if (s->dais)
		put_device(&s->dais->dev);
	if (s->prm)
		put_device(&s->prm->dev);
	if (s->pins)
		put_device(&s->pins->dev);
}
#endif
