// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include "mdw_rv.h"
#include "mdw.h"
#include "mdw_mem.h"

#define MDW_IS_HIGHADDR(addr) (((addr) & 0xffffffff00000000) ? true : false)

struct mdw_rv_cmd *mdw_rv_cmd_create(struct mdw_fpriv *mpriv, struct mdw_cmd *c)
{
	struct mdw_rv_cmd *rc = NULL;
	u32 cb_size = 0, acc_cb = 0, i = 0, j = 0;
	u32 subcmds_ofs = 0, cmdbuf_infos_ofs = 0, adj_matrix_ofs = 0;
	struct mdw_rv_msg_cmd *rmc = NULL;
	struct mdw_rv_msg_sc *rmsc = NULL;
	struct mdw_rv_msg_cb *rmcb = NULL;
	int ret = 0;

	/* check mem address for rv */
	if (MDW_IS_HIGHADDR(c->exec_infos->device_va) ||
	    MDW_IS_HIGHADDR(c->cmdbufs->device_va)) {
		dev_err(mpriv->mdev->dev, "rv dva high addr(0x%llx/0x%llx)\n",
			c->cmdbufs->device_va, c->exec_infos->device_va);
		goto out;
	}

	rc = vzalloc(sizeof(*rc));
	if (!rc)
		goto out;

	init_completion(&rc->s_msg.cmplt);
	/* set start timestamp */
	rc->start_ts_ns = c->start_ts.tv_sec * 1000000000 + c->start_ts.tv_nsec;

	/* calc size and offset */
	rc->c = c;
	cb_size += sizeof(struct mdw_rv_msg_cmd);
	cb_size = MDW_ALIGN(cb_size, MDW_DEFAULT_ALIGN);
	adj_matrix_ofs = cb_size;
	cb_size += (c->num_subcmds * c->num_subcmds * sizeof(uint8_t));
	cb_size = MDW_ALIGN(cb_size, MDW_DEFAULT_ALIGN);
	subcmds_ofs = cb_size;
	cb_size += (c->num_subcmds * sizeof(struct mdw_rv_msg_sc));
	cb_size = MDW_ALIGN(cb_size, MDW_DEFAULT_ALIGN);
	cmdbuf_infos_ofs = cb_size;
	cb_size += (c->num_cmdbufs * sizeof(struct mdw_rv_msg_cb));

	/* allocate communicate buffer */
	rc->cb = mdw_mem_alloc(mpriv, cb_size, MDW_DEFAULT_ALIGN,
			       (1ULL << MDW_MEM_IOCTL_ALLOC_CACHEABLE |
			       1ULL << MDW_MEM_IOCTL_ALLOC_32BIT),
			       MDW_MEM_TYPE_INTERNAL);
	if (!rc->cb) {
		dev_err(mpriv->mdev->dev, "c(0x%llx) alloc cb size(%u) fail\n",
			c->kid, cb_size);
		goto free_rc;
	}

	ret = mdw_mem_map(rc->cb);
	if (ret) {
		dev_err(mpriv->mdev->dev, "c(0x%llx) map cb size(%u) fail\n",
			c->kid, cb_size);
		goto free_mem;
	}

	/* assign cmd info */
	rmc = (struct mdw_rv_msg_cmd *)rc->cb->vaddr;
	rmc->session_id = (uint64_t)c->mpriv;
	rmc->cmd_id = c->kid;
	rmc->exec_infos = c->exec_infos->device_va;
	rmc->exec_size = c->exec_infos->size;
	rmc->priority = c->priority;
	rmc->hardlimit = c->hardlimit;
	rmc->softlimit = c->softlimit;
	rmc->power_save = c->power_save;
	rmc->power_plcy = c->power_plcy;
	rmc->power_dtime = c->power_dtime;
	rmc->app_type = c->app_type;
	rmc->num_subcmds = c->num_subcmds;
	rmc->num_cmdbufs = c->num_cmdbufs;
	rmc->subcmds_offset = subcmds_ofs;
	rmc->cmdbuf_infos_offset = cmdbuf_infos_ofs;
	rmc->adj_matrix_offset = adj_matrix_ofs;

	memcpy((void *)rmc + rmc->adj_matrix_offset, c->adj_matrix,
	       c->num_subcmds * c->num_subcmds * sizeof(uint8_t));

	rmsc = (void *)rmc + rmc->subcmds_offset;
	rmcb = (void *)rmc + rmc->cmdbuf_infos_offset;
	for (i = 0; i < c->num_subcmds; i++) {
		rmsc[i].type = c->subcmds[i].type;
		rmsc[i].suggest_time = c->subcmds[i].suggest_time;
		rmsc[i].vlm_usage = c->subcmds[i].vlm_usage;
		rmsc[i].vlm_ctx_id = c->subcmds[i].vlm_ctx_id;
		rmsc[i].vlm_force = c->subcmds[i].vlm_force;
		rmsc[i].boost = c->subcmds[i].boost;
		rmsc[i].ip_time = c->subcmds[i].ip_time;
		rmsc[i].driver_time = c->subcmds[i].driver_time;
		rmsc[i].bw = c->subcmds[i].bw;
		rmsc[i].turbo_boost = c->subcmds[i].turbo_boost;
		rmsc[i].min_boost = c->subcmds[i].min_boost;
		rmsc[i].max_boost = c->subcmds[i].max_boost;
		rmsc[i].hse_en = c->subcmds[i].hse_en;
		rmsc[i].pack_id = c->subcmds[i].pack_id;
		rmsc[i].num_cmdbufs = c->subcmds[i].num_cmdbufs;
		rmsc[i].cmdbuf_start_idx = acc_cb;

		for (j = 0; j < rmsc[i].num_cmdbufs; j++) {
			rmcb[acc_cb + j].size =
				c->ksubcmds[i].cmdbufs[j].size;
			rmcb[acc_cb + j].device_va =
				c->ksubcmds[i].daddrs[j];
		}
		acc_cb += c->subcmds[i].num_cmdbufs;
	}

	/* clear exec ret */
	c->einfos->c.ret = 0;
	c->einfos->c.sc_rets = 0;

	apusys_mem_flush_kva(rc->cb->vaddr, rc->cb->size);
	apusys_mem_flush_kva(c->exec_infos->vaddr, c->exec_infos->size);

	goto out;

free_mem:
	mdw_mem_free(rc->cb);
free_rc:
	vfree(rc);
	rc = NULL;
out:
	return rc;
}

int mdw_rv_cmd_delete(struct mdw_rv_cmd *rc)
{
	if (!rc)
		return -EINVAL;
	mdw_mem_unmap(rc->cb);
	mdw_mem_free(rc->cb);
	vfree(rc);

	return 0;
}

void mdw_rv_cmd_done(struct mdw_rv_cmd *rc, int ret)
{
	struct mdw_cmd *c = rc->c;

	apusys_mem_invalidate_kva(rc->cb->vaddr, rc->cb->size);
	apusys_mem_invalidate_kva(c->exec_infos->vaddr, c->exec_infos->size);

	mdw_rv_cmd_delete(rc);
	c->complete(c, ret);
}
