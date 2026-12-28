// SPDX-License-Identifier: GPL-2.0-only
/* Fixed Audio28 DT, PMH0110 D and F. GPIO numbers in DT are one based. */
#include <linux/gpio/driver.h>
#include <linux/gpio/machine.h>
#include <linux/slab.h>

static int provider33(struct device_node *np, unsigned int sid,
		      unsigned int pin, struct device *consumer,
		      struct gpio_desc **held)
{
	struct device_node *child;
	struct gpio_device *gd;
	struct gpio_desc *expected;
	struct gpio_chip *gc;
	struct gpiod_lookup_table *table;
	char *label;
	u32 reg;
	int rc = -ENODEV;

	if (!((sid == 3 && (pin == 11 || pin == 12)) ||
	      (sid == 5 && (pin == 10 || pin == 9))))
		return -EINVAL;
	if (!np || !of_device_is_available(np) || of_get_child_count(np) != 1 ||
	    !of_device_is_compatible(np, "qcom,pmh0110") ||
	    !of_property_read_bool(np, "honor,ylp-pa6-observe") ||
	    of_property_read_u32(np, "reg", &reg) || reg != sid)
		return -EINVAL;
	child = of_get_child_by_name(np, "gpio");
	if (!child || !of_device_is_available(child) ||
	    !of_device_is_compatible(child, "qcom,pmh0110-gpio") ||
	    !of_property_read_bool(child, "gpio-controller") ||
	    of_property_read_u32(child, "reg", &reg) || reg != 0x8800) {
		of_node_put(child);
		return -EINVAL;
	}
	gd = gpio_device_find_by_fwnode(of_fwnode_handle(child));
	of_node_put(child);
	if (!gd)
		return -ENODEV;
	expected = gpio_device_get_desc(gd, pin - 1);
	gc = gpio_device_get_chip(gd);
	if (IS_ERR_OR_NULL(expected) || !gc)
		goto out;
	if (!consumer) {
		/* Observation only. This sample cannot reserve the pin. */
		label = gpiochip_dup_line_label(gc, pin - 1);
		if (IS_ERR(label)) {
			rc = PTR_ERR(label);
			goto out;
		}
		rc = label ? -EBUSY : 0;
		kfree(label);
		goto out;
	}
	/* Exclusive ASIS descriptor, no GPIO direction or value requested.
	 * Use the exact chip found via OF and verify descriptor identity.
	 * Remove the temporary client lookup immediately after acquisition. */
	table = kzalloc(struct_size(table, table, 2), GFP_KERNEL);
	if (!table) {
		rc = -ENOMEM;
		goto out;
	}
	table->dev_id = dev_name(consumer);
	table->table[0].key = gpio_device_get_label(gd);
	table->table[0].con_id = "ylp-pa33";
	table->table[0].chip_hwnum = pin - 1;
	gpiod_add_lookup_table(table);
	*held = gpiod_get_index(consumer, "ylp-pa33", 0, GPIOD_ASIS);
	gpiod_remove_lookup_table(table);
	kfree(table);
	if (IS_ERR(*held)) {
		rc = PTR_ERR(*held);
		*held = NULL;
	} else if (*held != expected) {
		gpiod_put(*held);
		*held = NULL;
		rc = -EXDEV;
	} else {
		rc = 0;
	}
out:
	gpio_device_put(gd);
	return rc;
}
