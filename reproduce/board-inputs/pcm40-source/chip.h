/* SPDX-License-Identifier: GPL-2.0-only */
static int rd(struct i2c_client *c, u8 a, u16 *v)
{
	u8 b[2];
	struct i2c_msg m[] = {{c->addr, 0, 1, &a}, {c->addr, I2C_M_RD, 2, b}};
	int ret = i2c_transfer(c->adapter, m, 2);

	if (ret != 2)
		return ret < 0 ? ret : -EIO;
	*v = get_unaligned_be16(b);
	return 0;
}

static int wr(struct i2c_client *c, u8 a, u16 v)
{
	u8 b[] = {a, v >> 8, v};
	int ret = i2c_master_send(c, b, sizeof(b));

	return ret == 3 ? 0 : ret < 0 ? ret : -EIO;
}

static int actions(struct i2c_client *c, const struct operation *row, int n, u16 *edge)
{
	u16 v;

	int seen = 0;

	for (; n; n--, row++) {
		switch (row->op) {
		case 0:
		case 2:
			TRY(rd(c, row->reg, &v));
			if (edge && row->reg == 8 && seen < 2)
				edge[seen++] = v;
			if (row->op == 2 && ((v ^ row->val) & row->mask))
				return -EUCLEAN;
			break;
		case 1:
			if (row->mask != 0xffff)
				return -EINVAL;
			TRY(wr(c, row->reg, row->val));
			break;
		default:
			return -EINVAL;
		}
		if (row->us)
			usleep_range(row->us, row->us + 100);
	}
	return 0;
}

static u8 crc(const u8 *b, int n)
{
	u8 v = 0;
	int j;

	while (n--) {
		v ^= *b++;
		for (j = 0; j < 8; j++)
			v = v & 1 ? (v >> 1) ^ 0x8c : v >> 1;
	}
	return v;
}

static int trim(struct i2c_client *c, const struct recipe *r)
{
	u8 packed[14] = {};
	u16 v;
	int i, b, pos = 0, n = r->type == 7 ? 9 : 13;

	for (i = 0; i < r->ntrim; i++) {
		TRY(rd(c, r->mask[i].reg, &v));
		for (b = 15; b >= 0; b--) {
			if (!(r->mask[i].val & BIT(b)))
				continue;
			if (pos >= sizeof(packed) * 8)
				return -EINVAL;
			packed[pos / 8] |= ((v >> b) & 1) << (7 - pos % 8);
			pos++;
		}
	}
	if (pos != (n + 1) * 8)
		return -EINVAL;
	if (crc(packed, n) == packed[n])
		return 0;
	if (r->type == 7) {
		/* OEM second check only changes the scratch copy. */
		packed[3] = 0;
		packed[4] &= 4;
		if (crc(packed, n) == packed[n])
			return 0;
	}
	return -EBADMSG;
}
