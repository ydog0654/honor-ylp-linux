struct timing40 {
	ktime_t queued;
	s64 delay, service, join;
};
struct span39 {
	struct timing40 jobs[3];
	s64 scan, join, comp, pace, credit;
};
static struct {
	struct span39 span, worst;
	u32 seq, early;
} a39;

// SPDX-License-Identifier: GPL-2.0-only
/* One worker. Only wait when the next circular slot is still owned by DSP.
 * Error exits must reach the chip mute/reset path without waiting for DSP. */
static int reclaim38(struct slot38 *slot)
{
	unsigned long flags;
	s64 left;
	int rc;

	spin_lock_irqsave(&state.lock, flags);
	if (slot->busy && !wr37.status) {
		left = 500000 - ktime_us_delta(ktime_get(), slot->sent);
		wr37.waits++;
		spin_unlock_irqrestore(&state.lock, flags);
		if (left > 0)
			wait_for_completion_timeout(&slot->done, max_t(unsigned long, 1, usecs_to_jiffies(left)));
		spin_lock_irqsave(&state.lock, flags);
		if (slot->busy && !wr37.status)
			WRITE_ONCE(wr37.status, -ETIMEDOUT);
	}
	rc = wr37.status;
	spin_unlock_irqrestore(&state.lock, flags);
	return rc;
}

static int push38(unsigned int i)
{
	struct session16 *s = &state;
	struct slot38 *slot = &wr37.slot[i];
	u64 addr = s->phys + i * CHUNK38;
	struct apm_data_cmd_wr_sh_mem_ep_data_buffer_v2 wr = {
		.buf_addr_lsw = lower_32_bits(addr), .buf_addr_msw = upper_32_bits(addr),
		.mem_map_handle = s->handle, .buf_size = CHUNK38,
	};
	struct gpr_pkt *p;
	unsigned long flags;
	int bytes, tx, rc;
	s64 gap;

	BUILD_BUG_ON(PERIOD16 != 2*CHUNK38);
	if (READ_ONCE(s->lost) || !s->handle || !s->started || s->staging)
		return -ENOLINK;
	a39.span.credit = ktime_get();
	rc = reclaim38(slot);
	a39.span.credit = ktime_us_delta(ktime_get(), a39.span.credit);
	if (rc)
		return rc;
	memcpy(s->pcm + i*CHUNK38, (u8 *)wr37.stage + i*CHUNK38, CHUNK38);
	p = audioreach_alloc_pkt(sizeof(wr), DATA_CMD_WR_SH_MEM_EP_DATA_BUFFER_V2,
				BIT(31) | (wr37.sent + 1), s->port->id, FE16);
	if (IS_ERR(p))
		return PTR_ERR(p);
	bytes = p->hdr.pkt_size;
	memcpy((u8 *)p + bytes - sizeof(wr), &wr, sizeof(wr));
	spin_lock_irqsave(&s->lock, flags);
	rc = packet_fault();
	if (rc || slot->busy || READ_ONCE(s->lost)) {
		rc = rc ?: -EIO;
		spin_unlock_irqrestore(&s->lock, flags);
		kfree(p);
		return rc;
	}
	reinit_completion(&slot->done);
	slot->addr = addr;
	slot->token = p->hdr.token;
	slot->sent = ktime_get();
	WRITE_ONCE(slot->busy, true);
	wr37.sent++;
	wr37.depth = max(wr37.depth, wr37.sent - wr37.returned);
	spin_unlock_irqrestore(&s->lock, flags);
	if (wr37.sent > 1) {
		gap = ktime_us_delta(slot->sent, s->last_write);
		wr37.total_gap += gap;
		if (gap > wr37.max_gap) {
			wr37.max_gap = gap;
			a39.worst = a39.span;
			a39.seq = wr37.sent;
		}
		wr37.over += gap > 10000;
		wr37.over11 += gap > 11000;
		wr37.late += gap > 8000;
	}
	a39.span = (struct span39){};
	s->last_write = slot->sent;
	dma_wmb();
#ifdef VIRTUAL16
	tx = emulate(p);
#else
	tx = gpr_send_port_pkt(s->port, p);
#endif
	kfree(p);
	if (tx != bytes) {
		WRITE_ONCE(s->lost, true);
		return tx < 0 ? tx : -EIO;
	}
	return READ_ONCE(wr37.status);
}

