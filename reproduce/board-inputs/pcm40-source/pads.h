/* SPDX-License-Identifier: GPL-2.0-only */
/* PMH0110 LV/MV GPIO. Only safe inputs or the exact existing idle output.
 * Keep the observation and the fresh, locked pre-write check identical. */
struct pad17 {
	unsigned int type, subtype, en, mode, vin, out;
};

static bool idle17(const struct pad17 *p, int side)
{
	return (p->en & BIT(7)) && (p->mode & 3) == 1 &&
	       (p->vin & 7) == side && !(p->out & 0x8f);
}

static int eligible17(const struct pad17 *p, int side)
{
	if (p->type != 0x10 || p->subtype < 0x10 || p->subtype > 0x15 ||
	    (side && p->subtype == 0x10))
		return -EOPNOTSUPP;
	if (idle17(p, side))
		return 0;
	/* Do not change VIN or source on a driven output. No analog or
	 * bidirectional takeovers. A stale latch on an input is not a level. */
	if ((p->mode & 3) || (p->out & 15))
		return -EUCLEAN;
	return 0;
}

#ifndef VIRTUAL16
static int sample17(struct regmap *map, unsigned int base, struct pad17 *p)
{
	int rc;

	rc = regmap_read_bypassed(map, base + 4, &p->type);
	if (!rc)
		rc = regmap_read_bypassed(map, base + 5, &p->subtype);
	if (!rc)
		rc = regmap_read_bypassed(map, base + 0x46, &p->en);
	if (!rc)
		rc = regmap_read_bypassed(map, base + 0x40, &p->mode);
	if (!rc)
		rc = regmap_read_bypassed(map, base + 0x41, &p->vin);
	if (!rc)
		rc = regmap_read_bypassed(map, base + 0x44, &p->out);
	return rc;
}
#endif
