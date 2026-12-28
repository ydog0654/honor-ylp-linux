/* SPDX-License-Identifier: GPL-2.0-only */
/* Fresh graph only. The two tail bytes pad the wire packet, never the
 * embedded format. Compare against the OEM graph_prepare packets on virt.
 */
#include "spr.inc"
static int set26(u32 port, const u32 *param, u32 bytes)
{
	int rc;

	if (!state.graph || state.prepared || state.started || state.handle ||
	    state.staging || state.lost || bytes != ALIGN(param[2], 8) + 16)
		return -EINVAL;
	rc = BASIC(port, APM_CMD_SET_CFG, param, bytes);
	pr_debug("A40 format iid=%x pid=%x size=%u wire=%u token=%u rsp=%x rc=%d\n",
		param[0], param[1], param[2], bytes, state.token, state.response, rc);
	return rc;
}

static int format26(void)
{
	/* PCM output: 16 valid bits in 16, Q15, little endian, deinterleaved
	 * unpacked, FL/FR. Rate inherits the 48 kHz input. */
	u32 output[] = {
		0x40bf, 0x08001008, 30, 0, DATA_FORMAT_FIXED_POINT, MEDIA_FMT_ID_PCM,
		18, 16 | PCM_LSB_ALIGNED << 16, 16 | 15 << 16, PCM_LITTLE_ENDIAN | 3 << 16,
		2 << 16, 1 | 2 << 8,
	};
	static const u32 input[] = {
		FE16, PARAM_ID_MEDIA_FORMAT, 30, 0, DATA_FORMAT_FIXED_POINT, MEDIA_FMT_ID_PCM,
		18, 48000, 16 | PCM_LSB_ALIGNED << 16, 16 | 15 << 16,
		PCM_LITTLE_ENDIAN | 2 << 16, 1 | 2 << 8,
	};
	static const u32 path[] = { 0x4165, 0x080010c4, 4, 0, 0x4023, 0 };
	static const u32 reset_time[] = { 0x4165, 0x08001b07, 4, 0, 1, 0 };

	if (state.token != 24)
		return -EPROTO;
	TRY(set26(1, spr_map, sizeof(spr_map)));
	TRY(set26(1, spr_avsync, sizeof(spr_avsync)));
	TRY(set26(1, output, sizeof(output)));
	output[0] = 0x40c0;
	TRY(set26(1, output, sizeof(output)));
	TRY(set26(FE16, input, sizeof(input)));
	TRY(set26(1, path, sizeof(path)));
	return set26(1, reset_time, sizeof(reset_time));
}
