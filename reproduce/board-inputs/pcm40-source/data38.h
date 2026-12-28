// SPDX-License-Identifier: GPL-2.0-only
#define CHUNK38 (192 * 4)
static DECLARE_WAIT_QUEUE_HEAD(slot_wait);
static atomic_t slot_seq = ATOMIC_INIT(0);
static int packet_fault(void);
static void signal_slot(void)
{
	atomic_inc(&slot_seq);
	wake_up_all(&slot_wait);
}
struct slot38 {
	struct completion done;
	bool busy;
	u32 token;
	u64 addr;
	ktime_t sent;
};
static struct data37 {
	struct slot38 slot[2];
	s16 stage[CHUNK38];
	int status, temp_row;
	ktime_t refresh;
	u32 over, over11, wr_before_poll, hoc_updates, nonzero, peak;
	u32 sent, returned, depth, waits, late, early;
	s64 max_gap, max_done, max_poll, max_join, max_supply, total_gap;
} wr37;

/* Under state.lock. A stale token never returns a credit. */
static void received38(struct slot38 *slot, const struct gpr_resp_pkt *r, int err)
{
	const struct gpr_hdr *h = &r->hdr;
	const u8 *p = r->payload;
	u32 n = r->payload_size;
	s64 age = ktime_us_delta(ktime_get(), slot->sent);
	int rc = -EPROTO;

	if (err || !p || n < 4 || h->src_domain != GPR_DOMAIN_ID_ADSP ||
	    h->dest_domain != GPR_DOMAIN_ID_APPS || h->src_port != FE16 ||
	    h->dest_port != state.port->id || h->hdr_size < GPR_PKT_HEADER_WORD_SIZE ||
	    h->pkt_size != h->hdr_size * 4 + n)
		goto done;
	if (h->opcode == GPR_BASIC_EVT_ACCEPTED &&
	    get_unaligned_le32(p) == DATA_CMD_WR_SH_MEM_EP_DATA_BUFFER_V2)
		return;
	if (h->opcode == GPR_BASIC_RSP_RESULT && n == 8 &&
	    get_unaligned_le32(p) == DATA_CMD_WR_SH_MEM_EP_DATA_BUFFER_V2) {
		if (!get_unaligned_le32(p + 4))
			return; /* not WR_DONE */
		rc = -EREMOTEIO;
	} else if (h->opcode == DATA_CMD_RSP_WR_SH_MEM_EP_DATA_BUFFER_DONE_V2 &&
		   n == sizeof(struct data_cmd_rsp_wr_sh_mem_ep_data_buffer_done_v2) &&
		   get_unaligned_le64(p) == slot->addr &&
		   get_unaligned_le32(p + 8) == state.handle) {
		rc = get_unaligned_le32(p + 12) || get_unaligned_le32(p + 28) ?
			-EREMOTEIO : 0;
	}
done:
	wr37.max_done = max(wr37.max_done, age);
	if (age > 500000)
		rc = -ETIMEDOUT;
	if (rc && !wr37.status)
		WRITE_ONCE(wr37.status, rc);
	if (!rc)
		wr37.returned++;
	if (wr37.sent == 1)
		wr37.early++;
	if (!rc)
		WRITE_ONCE(slot->busy, false);
	signal_slot();
	complete(&slot->done);
}
