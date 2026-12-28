/* SPDX-License-Identifier: GPL-2.0-only */
/* A19: size of the SIA callback body vs capacity including the selector.
 * Keep the GPR, module, PID, response, parameter status, direction and
 * selector gates. Never use tail padding or the request as reply data. */
static int get19(struct session16 *s, const u8 *p, int n)
{
	u32 cap = s->query_len, want = s->query_select;
	u32 iid = 0, pid = 0, size = 0, err = 0, sel = 0;
	int reason = 1, rc = -EPROTO;

	if (n < 24)
		goto log;
	iid = get_unaligned_le32(p + 4);
	pid = get_unaligned_le32(p + 8);
	size = get_unaligned_le32(p + 12);
	err = get_unaligned_le32(p + 16);
	sel = get_unaligned_le32(p + 20);
	if (iid != AP16 || pid != s->query_pid) {
		reason = 2;
		goto log;
	}
	if (err) {
		reason = 3;
		rc = -EREMOTEIO;
		goto log;
	}
	if (sel != want || (sel >> 16) + 4 != cap ||
	    (unsigned int)s->ctl >= 6 || (sel & 255) != s->ctl % 2 || pid != groups[s->ctl/2] ||
	    !((cap == 64 && ((sel >> 8) & 255) == 0x2f) ||
	      (cap == 28 && ((sel >> 8) & 255) == 0x39) ||
	      (cap == 300 && ((sel >> 8) & 255) == 0x3e))) {
		reason = 4;
		goto log;
	}
	if (size != cap && size != cap - 4) {
		reason = 5;
		if (!size && n == 20 + cap)
			rc = -ENODATA;
		goto log;
	}
	/* APM can return the declared body, the full capacity or its aligned
	 * span. Require a complete valid read for every field we consume. */
	if (n - 20 != size && n - 20 != cap && n - 20 != ALIGN(cap, 8)) {
		reason = 6;
		goto log;
	}
	s->get_len = min_t(u32, cap, n - 20);
	memcpy(s->get, p+20, s->get_len);
	reason = 0;
	rc = 0;
log:
	if (rc || s->query_len == 64 || s->query_len == 28 || (s->query_len == 300 && !s->period))
		pr_debug("A40 get token=%u ctl=%d n=%d cap=%u declared=%u iid_ok=%d pid_ok=%d sel_ok=%d err=%x reason=%d rc=%d\n",
			s->token, s->ctl, n, cap, size, iid == AP16, pid == s->query_pid,
			want == sel, err, reason, rc);
	return rc;
}
