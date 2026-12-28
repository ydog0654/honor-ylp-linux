#include "data38.h"
/* SPDX-License-Identifier: GPL-2.0-only */
static int received(const struct gpr_resp_pkt *r, void *priv, int err)
{
	struct session16 *s = priv;
	const struct gpr_hdr *h = &r->hdr;
	const u8 *p = r->payload;
	unsigned long flags;
	u32 op = h->opcode;
	int rc = -EPROTO, n = r->payload_size;

	spin_lock_irqsave(&s->lock, flags);
	for (int i = 0; i < 2; i++) {
		struct slot38 *slot = &wr37.slot[i];

		if (slot->busy && h->token == slot->token) {
			received38(slot, r, err);
			goto leave;
		}
	}
	if (!s->waiting || h->token != s->token)
		goto leave;
	if (err || h->src_domain != GPR_DOMAIN_ID_ADSP || h->dest_domain != GPR_DOMAIN_ID_APPS ||
	    h->src_port != s->destination || h->dest_port != s->port->id ||
	    n < 4 || !p || h->hdr_size < GPR_PKT_HEADER_WORD_SIZE || h->pkt_size != h->hdr_size * 4 + n)
		goto finish;
	if (op == GPR_BASIC_EVT_ACCEPTED && get_unaligned_le32(p) == s->command) {
		s->accepted = true;
		goto leave;
	}
	if (op == GPR_BASIC_RSP_RESULT) {
		if (n != 8 || get_unaligned_le32(p) != s->command)
			goto finish;
		s->response = get_unaligned_le32(p+4);
		if (s->response)
			rc = -EREMOTEIO;
		else if (s->expect == op)
			rc = 0;
		else
			goto leave;
		goto finish;
	}
	if (op != s->expect)
		goto finish;
	s->response = get_unaligned_le32(p);
	switch (op) {
	case APM_CMD_RSP_GET_SPF_STATE:
		rc = s->response == 1 ? 0 : -EHOSTDOWN;
		break;
	case APM_CMD_RSP_SHARED_MEM_MAP_REGIONS:
		if (n == 4 && s->response) {
			s->handle = s->response;
			rc = 0;
		}
		break;
	case APM_CMD_RSP_GET_CFG:
		if (s->response) {
			rc = -EREMOTEIO;
			break;
		}
		if (s->reading_spr) {
			if ((n != 48 && n != 52) || get_unaligned_le32(p+4) != 0x4165 ||
			    get_unaligned_le32(p+8) != 0x0800113d || get_unaligned_le32(p+12) != 28)
				break;
			if (get_unaligned_le32(p+16)) {
				rc = -EREMOTEIO;
				break;
			}
			s->session_us = get_unaligned_le64(p+20);
			s->absolute_us = get_unaligned_le64(p+28);
			s->stream_ts = get_unaligned_le64(p+36);
			s->time_flags = get_unaligned_le32(p+44);
			rc = 0;
			break;
		}
		if (s->level_iid) {
			if ((n != 24 && n != 28) || get_unaligned_le32(p+4) != s->level_iid ||
			    get_unaligned_le32(p+8) != s->query_pid || get_unaligned_le32(p+12) != 4)
				break;
			if (get_unaligned_le32(p+16)) {
				rc = -EREMOTEIO;
				break;
			}
			s->level = get_unaligned_le32(p+20);
			rc = 0;
			break;
		}
		rc = get19(s, p, n);
		break;
	case DATA_CMD_WR_SH_MEM_EP_EOS_RENDERED:
		if (s->command != DATA_CMD_WR_SH_MEM_EP_EOS ||
		    n != sizeof(struct data_cmd_wr_sh_mem_ep_eos_rendered))
			break;
		s->end_iid = get_unaligned_le32(p);
		s->end_status = get_unaligned_le32(p+4);
		if (s->end_status == 2)
			rc = -ENODATA;
		else if (s->end_status == 1)
			rc = s->end_iid == 0x4023 ? 0 : -ENXIO;
		break;

	}
finish:
	s->waiting = false;
	s->status = rc;
	complete(&s->complete);
leave:
	spin_unlock_irqrestore(&s->lock, flags);
	return 0;
}
#ifdef VIRTUAL16
static int emulate(const struct gpr_pkt *pkt);
#endif

static int exchange18(u32 dst, u32 cmd, u32 expect, const void *buf, int n,
		      bool descriptor)
{
	struct session16 *s = &state;
	struct gpr_pkt *p;
	unsigned long irq, waited = 0;
	bool raw = descriptor || cmd == DATA_CMD_WR_SH_MEM_EP_EOS ||
		   cmd == APM_CMD_SHARED_MEM_MAP_REGIONS || cmd == APM_CMD_SHARED_MEM_UNMAP_REGIONS;
	int ret, bytes, tx;

	if (descriptor && (!s->staging || !s->handle || cmd != APM_CMD_SET_CFG ||
			   dst != 1 || expect != GPR_BASIC_RSP_RESULT || n != APM_CMD_HDR_SIZE))
		return -EINVAL;

	if (READ_ONCE(s->lost))
		return -ENOLINK;
	spin_lock_irqsave(&s->lock, irq);
	s->token++;
	spin_unlock_irqrestore(&s->lock, irq);
	p = raw ? audioreach_alloc_pkt(n, cmd, s->token, s->port->id, dst) :
		  audioreach_alloc_cmd_pkt(n, cmd, s->token, s->port->id, dst);
	if (IS_ERR(p))
		return PTR_ERR(p);
	bytes = p->hdr.pkt_size;
	if (n)
		memcpy((u8 *)p + bytes - n, buf, n);
	spin_lock_irqsave(&s->lock, irq);
	reinit_completion(&s->complete);
	s->destination = dst;
	s->command = cmd;
	s->expect = expect;
	s->response = U32_MAX;
	s->accepted = false;
	s->waiting = true;
	spin_unlock_irqrestore(&s->lock, irq);
#ifdef VIRTUAL16
	ret = emulate(p);
#else
	ret = gpr_send_port_pkt(s->port, p);
#endif
	tx = ret;
	kfree(p);
	if (ret == bytes)
		waited = wait_for_completion_timeout(&s->complete, msecs_to_jiffies(500));
	spin_lock_irqsave(&s->lock, irq);
	s->waiting = false;
	ret = ret < 0 ? ret : ret != bytes ? -EIO : !waited ? -ETIMEDOUT : s->status;
	if (ret == -EPROTO || ret == -ETIMEDOUT || ret == -EIO)
		WRITE_ONCE(s->lost, true);
	spin_unlock_irqrestore(&s->lock, irq);
	if (s->staging || cmd == APM_CMD_GRAPH_CLOSE || cmd == APM_CMD_GRAPH_START || cmd == APM_CMD_GRAPH_STOP || cmd == APM_CMD_GRAPH_PREPARE || ret)
		pr_debug("A40 op=%x token=%u bytes=%d oob=%d tx=%d accepted=%d final=%d rsp=%x rc=%d held=%d\n",
			cmd, s->token, bytes, descriptor, tx, s->accepted, !!waited,
			cmd == APM_CMD_SHARED_MEM_MAP_REGIONS ? !!s->handle : s->response,
			ret, s->lost);
	if (ret)
		pr_err("A40 gpr op=%x dst=%x token=%u rc=%d\n", cmd, dst, s->token, ret);
	return ret;
}
static int send16(u32 dst, u32 cmd, u32 expect, const void *buf, int n)
{
	return exchange18(dst, cmd, expect, buf, n, false);
}
#define BASIC(dst, op, b, n) send16(dst, op, GPR_BASIC_RSP_RESULT, b, n)
#define MANAGE(op) BASIC(1, APM_CMD_GRAPH_##op, close_graph, sizeof(close_graph))

static int map16(void)
{
	/* As in q6apm.c the map/unmap payload begins directly after GPR.
	 * The pinned allocator includes a further zeroed APM header in size. */
	struct {
		struct apm_cmd_shared_mem_map_regions map;
		struct apm_shared_map_region_payload region;
		struct apm_cmd_header padding;
	} __packed m = {
		.map = { APM_MEMORY_MAP_SHMEM8_4K_POOL, 1, 0 },
		.region = { lower_32_bits(state.phys), upper_32_bits(state.phys), ALLOC16 },
	};
	return send16(1, APM_CMD_SHARED_MEM_MAP_REGIONS, APM_CMD_RSP_SHARED_MEM_MAP_REGIONS,
		      &m, sizeof(m));
}

static int unmap16(void)
{
	u32 req[1 + APM_CMD_HDR_SIZE/4] = { state.handle };

	TRY(BASIC(1, APM_CMD_SHARED_MEM_UNMAP_REGIONS, req, sizeof(req)));
	state.handle = 0;
	if (state.staging) {
		memset(state.pcm, 0, ALLOC16);
		state.staging = false;
	}
	return 0;
}

#include "oob.h"

static int open16(void)
{
	TRY(send16(1, APM_CMD_GET_SPF_STATE, APM_CMD_RSP_GET_SPF_STATE, NULL, 0));
	TRY(BASIC(1, APM_CMD_GRAPH_OPEN, open_graph, sizeof(open_graph)));
	state.graph = true;
	return config18();
}

#include "format.h"

#include "submit38.h"

/* Private parameter framing. The caller never supplies a module or a PID. */
static int sia16(int i, const u8 *body, int n, bool get)
{
	u32 req[4+76] = { AP16, 0, n, 0 };

	if (n < 4 || n > 300 || get_unaligned_le16(body+2) + 4 != n)
		return -EINVAL;
	if ((unsigned int)i >= 6 || (!state.started && body[1] != 1) ||
	    (body[1] == 0x2f && i >= 4 && !get))
		return -EINVAL;
	req[1] = groups[i/2];
	memcpy(req+4, body, n);
	state.ctl = i;
	if (!get)
		return BASIC(1, APM_CMD_SET_CFG, req, 16+ALIGN(n,8));
	state.query_pid = req[1];
	state.query_len = n;
	state.get_len = 0;
	state.query_select = req[4];
	memset(state.get, 0, sizeof(state.get));
	return send16(1, APM_CMD_GET_CFG, APM_CMD_RSP_GET_CFG, req, 16+ALIGN(n,8));
}
