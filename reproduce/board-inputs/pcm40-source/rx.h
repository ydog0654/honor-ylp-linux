// SPDX-License-Identifier: GPL-2.0-only
/* Two families program these words at different stages. Only compare the
 * bits changed by on/off for 0x13. This is not a measured acoustic mute. */
static int rx32(int i)
{
	const struct recipe *r = &banks[i];
	u16 want[4] = {}, got[4] = {};
	unsigned int have = 0, diff = 0;
	int j;

	for (j = 0; j < r->ninit; j++) {
		unsigned int k = r->init[j].reg - 0x13;

		if (k < 4) {
			want[k] = r->init[j].val;
			have |= BIT(k);
		}
	}
	for (j = 0; j < r->nstart; j++) {
		const struct operation *op = &r->start[j];
		unsigned int k = op->reg - 0x13;

		if (op->op == 1 && k < 4 && op->mask == 0xffff) {
			want[k] = op->val;
			have |= BIT(k);
		}
	}
	if (have != 15 || r->stop[2].reg != 0x13 || r->stop[2].op != 1 ||
	    (want[0] ^ r->stop[2].val) != 5 || want[2] != (8 + r->code) * 257)
		return -EPROTO;
	for (j = 0; j < 4; j++) {
		int rc = rd(state.client[i], 0x13 + j, &got[j]);

		if (rc) {
			pr_err("A40 rx-read ctl=%d reg=%x rc=%d\n", i, 0x13 + j, rc);
			return rc;
		}
		if ((got[j] ^ want[j]) & (j ? 0xffff : 5))
			diff |= BIT(j);
	}
	pr_debug("A40 rx ctl=%d code=%u cmd=%x cfg_diff=%x startup8=%x,%x base=%x\n",
		i, r->code, got[0] & 5, diff, state.edge32[i][0], state.edge32[i][1],
		state.irq29[i]);
	return diff ? -EUCLEAN : 0;
}

/* No extra I2C during writes. Preserve latched startup separately. Only
 * compare consecutive samples of the same chip on its own adapter worker. */
static int poll32(int i)
{
	u16 last = state.irq29[i], now;
	int rc = health16(i);

	if (rc) {
		pr_err("A40 health ctl=%d rc=%d\n", i, rc);
		return rc;
	}
	now = state.irq29[i];
	state.raw32[i][state.polls[i]++ % PERIODS16] = now;
	if (now & ~last & 0x84) {
		pr_err("A40 link-error ctl=%d wr=%u prev=%x raw=%x noclk=%u tdmerr=%u\n",
		       i, state.n32[i], last, now, !!(now & ~last & 4), !!(now & ~last & 128));
		return -ENOLINK;
	}
	return 0;
}
