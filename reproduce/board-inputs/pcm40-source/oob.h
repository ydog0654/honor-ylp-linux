/* SPDX-License-Identifier: GPL-2.0-only */
/* YLP-W00 only. One calibration record per APM command, in stock order.
 * The coherent allocation has a separate map lifetime before FE setup.
 * A returned GLINK intent does not give the host ownership of this buffer.
 */
static int config18(void)
{
	static const u32 * const records[] = { g0, g1, g2, cfg0f };
	static const u32 pid[] = { 0x1800ea04, 0x1800ea0d, 0x1800ea0e, 0x1800ea0f };
	struct session16 *s = &state;
	unsigned int i, next = 0;

	static_assert(sizeof(g0) == 4632 && sizeof(g1) == sizeof(g0) &&
		      sizeof(g2) == sizeof(g0) && sizeof(cfg0f) == sizeof(g0));
	static_assert(sizeof(g0) <= ALLOC16 && APM_CMD_HDR_SIZE == 16 && GPR_HDR_SIZE == 24);
	if (!s->graph || s->handle || !s->pcm || !IS_ALIGNED(s->phys, 4096) ||
	    s->started || s->prepared || s->staging || s->lost)
		return -EINVAL;

	for (i = 0; i < ARRAY_SIZE(cfg); ++i) {
		const struct item16 *item = &cfg[i];
		const u32 *p = item->data;
		struct apm_cmd_header hdr;
		int rc;

		if (item->len <= 256) {
			TRY(BASIC(1, APM_CMD_SET_CFG, p, item->len));
			continue;
		}
		if (next >= ARRAY_SIZE(records) || p != records[next] ||
		    item->len != sizeof(g0) || p[0] != AP16 || p[1] != pid[next] ||
		    p[2] != sizeof(g0) - 16 || p[3])
			return -EINVAL;

		if (!next) {
			s->staging = true;
			memset(s->pcm, 0, ALLOC16);
			rc = map16();
			if (rc) {
				s->staging = s->lost;
				return rc;
			}
		}
		if (!s->handle)
			return -EPROTO;
		hdr.payload_address_lsw = lower_32_bits(s->phys);
		hdr.payload_address_msw = upper_32_bits(s->phys);
		hdr.mem_map_handle = s->handle;
		hdr.payload_size = item->len;
		memcpy(s->pcm, p, item->len);
		dma_wmb();
		rc = exchange18(1, APM_CMD_SET_CFG, GPR_BASIC_RSP_RESULT, &hdr, sizeof(hdr), true);
		if (rc)
			return rc;
		dma_rmb();
		/* A changed header or a per-parameter error stops the sequence. */
		if (memcmp(s->pcm, p, 12))
			return -EPROTO;
		if (get_unaligned_le32((u8 *)s->pcm + 12))
			return -EREMOTEIO;
		pr_debug("A40 protection=%u bytes=%d token=%u result=0\n", next, item->len, s->token);
		if (++next == ARRAY_SIZE(records)) {
			rc = unmap16();
			if (rc) {
				/* The release was already attempted. Retain ownership
				 * on failure and never repeat it from stop16().
				 */
				s->lost = true;
				return rc;
			}
		}
	}
	return next == ARRAY_SIZE(records) && !s->handle && !s->staging ? 0 : -EPROTO;
}
