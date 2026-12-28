/* SPDX-License-Identifier: GPL-2.0-only */
/* Audio22: stock low latency stream MFC tag 0xc0000019.
 * These are PAL channel labels, not a physical amplifier assignment. */
static int mfc22(void)
{
	static const struct {
		u32 iid, pid, bytes, error, rate;
		u16 width, channels, labels[8];
	} config = {
		0x40c8, 0x08001024, 24, 0, 48000,
		32, 8, { 1, 2, 3, 4, 5, 7, 8, 9 },
	};
	int rc;

	static_assert(sizeof(config) == 40);
	if (!state.graph || state.prepared || state.handle || state.token != 31)
		return -EPROTO;
	rc = BASIC(1, APM_CMD_SET_CFG, &config, sizeof(config));
	pr_debug("A40 mfc=40c8 rate=48000 bits=32 channels=8 token=%u rsp=%x rc=%d\n",
		state.token, state.response, rc);
	return rc;
}
