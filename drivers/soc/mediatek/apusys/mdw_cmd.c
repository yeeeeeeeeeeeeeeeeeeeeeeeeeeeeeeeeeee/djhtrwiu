// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/sync_file.h>

#include "mdw.h"
#include "mdw_mem.h"

static struct mdw_mem *mdw_cmd_get_mem(uint64_t handle)
{
	struct mdw_mem *m = NULL;

	m = mdw_mem_get(handle);
	if (!m)
		return NULL;

	mdw_mem_dma_map(m);

	return m;
}

static int mdw_cmd_put_mem(struct mdw_mem *m)
{
	return mdw_mem_dma_unmap(m);
}

static void mdw_cmd_put_cmdbufs(struct mdw_fpriv *mpriv, struct mdw_cmd *c)
{
	struct mdw_subcmd_kinfo *ksubcmd = NULL;
	unsigned int i = 0, j = 0;

	if (!c->cmdbufs)
		return;

	/* flush cmdbufs and execinfos */
	apusys_mem_invalidate_kva(c->cmdbufs->vaddr, c->cmdbufs->size);

	for (i = 0; i < c->num_subcmds; i++) {
		ksubcmd = &c->ksubcmds[i];
		for (j = 0; j < ksubcmd->info->num_cmdbufs; j++) {
			if (!ksubcmd->ori_cbs[j])
				continue;

			/* cmdbuf copy out */
			if (ksubcmd->cmdbufs[j].direction != MDW_CB_IN)
				memcpy
				(ksubcmd->ori_cbs[j]->vaddr,
				(void *)ksubcmd->kvaddrs[j],
				ksubcmd->ori_cbs[j]->size
				);

			mdw_cmd_put_mem(ksubcmd->ori_cbs[j]);
			ksubcmd->ori_cbs[j] = NULL;
		}
	}
	mdw_mem_unmap(c->cmdbufs);
	mdw_mem_free(c->cmdbufs);

	c->cmdbufs = NULL;
}

static int mdw_cmd_get_cmdbufs(struct mdw_fpriv *mpriv, struct mdw_cmd *c)
{
	unsigned int i = 0, j = 0, ofs = 0;
	int ret = -EINVAL;
	struct mdw_subcmd_kinfo *ksubcmd = NULL;
	struct mdw_mem *m = NULL;
	struct device *dev = mpriv->mdev->dev;

	if (!c->size_cmdbufs || c->cmdbufs)
		goto out;

	/* alloc cmdbuf by dmabuf */
	c->cmdbufs = mdw_mem_alloc
		(mpriv, c->size_cmdbufs, MDW_DEFAULT_ALIGN,
		(1ULL << MDW_MEM_IOCTL_ALLOC_CACHEABLE |
		1ULL << MDW_MEM_IOCTL_ALLOC_32BIT),
		MDW_MEM_TYPE_INTERNAL);
	if (!c->cmdbufs) {
		dev_err(dev, "mem alloc fail\n");
		ret = -ENOMEM;
		goto out;
	}

	ret = mdw_mem_map(c->cmdbufs);
	if (ret) {
		dev_err(dev, "mem map fail\n");
		mdw_mem_free(c->cmdbufs);
		ret = -ENOMEM;
		goto out;
	}

	/* alloc mem for duplicated cmdbuf */
	for (i = 0; i < c->num_subcmds; i++) {
		ksubcmd = &c->ksubcmds[i];
		for (j = 0; j < ksubcmd->info->num_cmdbufs; j++) {
			/* calc align */
			if (ksubcmd->cmdbufs[j].align)
				ofs = MDW_ALIGN(ofs, ksubcmd->cmdbufs[j].align);
			else
				ofs = MDW_ALIGN(ofs, MDW_DEFAULT_ALIGN);

			/* get mem from handle */
			m = mdw_cmd_get_mem(ksubcmd->cmdbufs[j].handle);
			if (!m) {
				dev_err(dev, "cmd get mem fail\n");
				goto free_cmdbufs;
			}
			/* check mem boundary */
			if (!m->vaddr || ksubcmd->cmdbufs[j].size != m->size) {
				dev_err(dev, "size of cmdbuf is invalid\n");
				goto free_cmdbufs;
			}

			/* cmdbuf copy in */
			if (ksubcmd->cmdbufs[j].direction != MDW_CB_OUT)
				memcpy(c->cmdbufs->vaddr + ofs,
				       m->vaddr,
				       ksubcmd->cmdbufs[j].size);

			/* record buffer info */
			ksubcmd->ori_cbs[j] = m;
			ksubcmd->kvaddrs[j] =
				(uint64_t)(c->cmdbufs->vaddr + ofs);
			ksubcmd->daddrs[j] =
				(uint64_t)(c->cmdbufs->device_va + ofs);
			ofs += ksubcmd->cmdbufs[j].size;
		}
	}
	/* flush cmdbufs */
	apusys_mem_flush_kva(c->cmdbufs->vaddr, c->cmdbufs->size);

	ret = 0;
	goto out;

free_cmdbufs:
	mdw_cmd_put_cmdbufs(mpriv, c);
out:
	return ret;
}

static unsigned int mdw_cmd_create_infos(struct mdw_fpriv *mpriv,
					 struct mdw_cmd *c)
{
	unsigned int i = 0, j = 0, total_size = 0;
	struct mdw_subcmd_exec_info *sc_einfo = NULL;
	int ret = -ENOMEM;

	c->einfos = c->exec_infos->vaddr;
	if (!c->einfos) {
		dev_err(mpriv->mdev->dev, "invalid exec info addr\n");
		return -EINVAL;
	}
	sc_einfo = &c->einfos->sc;

	for (i = 0; i < c->num_subcmds; i++) {
		c->ksubcmds[i].info = &c->subcmds[i];

		c->ksubcmds[i].ori_cbs = kvzalloc(c->subcmds[i].num_cmdbufs *
			sizeof(c->ksubcmds[i].ori_cbs), GFP_KERNEL);
		if (!c->ksubcmds[i].ori_cbs)
			goto free_cmdbufs;

		c->ksubcmds[i].kvaddrs = kvzalloc(c->subcmds[i].num_cmdbufs *
			sizeof(*c->ksubcmds[i].kvaddrs), GFP_KERNEL);
		if (!c->ksubcmds[i].kvaddrs)
			goto free_cmdbufs;

		c->ksubcmds[i].daddrs = kvzalloc(c->subcmds[i].num_cmdbufs *
			sizeof(*c->ksubcmds[i].daddrs), GFP_KERNEL);
		if (!c->ksubcmds[i].daddrs)
			goto free_cmdbufs;

		c->ksubcmds[i].cmdbufs = kvzalloc(c->subcmds[i].num_cmdbufs *
			sizeof(*c->ksubcmds[i].cmdbufs), GFP_KERNEL);
		if (!c->ksubcmds[i].cmdbufs)
			goto free_cmdbufs;

		if (copy_from_user(c->ksubcmds[i].cmdbufs,
				   (void __user *)c->subcmds[i].cmdbufs,
				   c->subcmds[i].num_cmdbufs *
				   sizeof(*c->ksubcmds[i].cmdbufs)))
			goto free_cmdbufs;

		c->ksubcmds[i].sc_einfo = &sc_einfo[i];

		/* accumulate cmdbuf size with alignment */
		for (j = 0; j < c->subcmds[i].num_cmdbufs; j++) {
			c->num_cmdbufs++;
			if (c->ksubcmds[i].cmdbufs[j].align)
				total_size =
				MDW_ALIGN(total_size,
					  c->ksubcmds[i].cmdbufs[j].align) +
					  c->ksubcmds[i].cmdbufs[j].size;
			else
				total_size += c->ksubcmds[i].cmdbufs[j].size;
		}
	}
	c->size_cmdbufs = total_size;

	ret = mdw_cmd_get_cmdbufs(mpriv, c);
	if (ret)
		goto free_cmdbufs;

	goto out;

free_cmdbufs:
	for (i = 0; i < c->num_subcmds; i++) {
		/* free dvaddrs */
		if (c->ksubcmds[i].daddrs) {
			kvfree(c->ksubcmds[i].daddrs);
			c->ksubcmds[i].daddrs = NULL;
		}
		/* free kvaddrs */
		if (c->ksubcmds[i].kvaddrs) {
			kvfree(c->ksubcmds[i].kvaddrs);
			c->ksubcmds[i].kvaddrs = NULL;
		}
		/* free ori kvas */
		if (c->ksubcmds[i].ori_cbs) {
			kvfree(c->ksubcmds[i].ori_cbs);
			c->ksubcmds[i].ori_cbs = NULL;
		}
		/* free cmdbufs */
		if (c->ksubcmds[i].cmdbufs) {
			kvfree(c->ksubcmds[i].cmdbufs);
			c->ksubcmds[i].cmdbufs = NULL;
		}
	}

out:
	return ret;
}

static void mdw_cmd_delete_infos(struct mdw_fpriv *mpriv, struct mdw_cmd *c)
{
	unsigned int i = 0;

	mdw_cmd_put_cmdbufs(mpriv, c);

	for (i = 0; i < c->num_subcmds; i++) {
		/* free dvaddrs */
		if (c->ksubcmds[i].daddrs) {
			kvfree(c->ksubcmds[i].daddrs);
			c->ksubcmds[i].daddrs = NULL;
		}
		/* free kvaddrs */
		if (c->ksubcmds[i].kvaddrs) {
			kvfree(c->ksubcmds[i].kvaddrs);
			c->ksubcmds[i].kvaddrs = NULL;
		}
		/* free ori kvas */
		if (c->ksubcmds[i].ori_cbs) {
			kvfree(c->ksubcmds[i].ori_cbs);
			c->ksubcmds[i].ori_cbs = NULL;
		}
		/* free cmdbufs */
		if (c->ksubcmds[i].cmdbufs) {
			kvfree(c->ksubcmds[i].cmdbufs);
			c->ksubcmds[i].cmdbufs = NULL;
		}
	}
}

static const char *mdw_fence_get_driver_name(struct dma_fence *fence)
{
	return "apu_mdw";
}

static const char *mdw_fence_get_timeline_name(struct dma_fence *fence)
{
	struct mdw_fence *f =
		container_of(fence, struct mdw_fence, base_fence);

	return dev_name(f->mdev->misc_dev.this_device);
}

static bool mdw_fence_enable_signaling(struct dma_fence *fence)
{
	return true;
}

static void mdw_fence_release(struct dma_fence *fence)
{
	struct mdw_fence *mf =
		container_of(fence, struct mdw_fence, base_fence);

	kvfree(mf);
}

static const struct dma_fence_ops mdw_fence_ops = {
	.get_driver_name =  mdw_fence_get_driver_name,
	.get_timeline_name =  mdw_fence_get_timeline_name,
	.enable_signaling =  mdw_fence_enable_signaling,
	.wait = dma_fence_default_wait,
	.release =  mdw_fence_release,
};

static int mdw_fence_init(struct mdw_cmd *c)
{
	int ret = 0;

	c->fence = kvzalloc(sizeof(*c->fence), GFP_KERNEL);
	if (!c->fence)
		return -ENOMEM;

	c->fence->mdev = c->mpriv->mdev;
	dma_fence_init(&c->fence->base_fence, &mdw_fence_ops,
		       &c->fence->lock, 0, 0);
	spin_lock_init(&c->fence->lock);

	return ret;
}

static int mdw_cmd_run(struct mdw_fpriv *mpriv, struct mdw_cmd *c)
{
	struct mdw_device *mdev = mpriv->mdev;
	int ret = 0;

	ktime_get_ts64(&c->start_ts);
	ret = mdev->dev_funcs->run_cmd(mpriv, c);
	if (ret) {
		dev_err(mpriv->mdev->dev, "run cmd(0x%llx/0x%llx) fail(%d)\n",
			(uint64_t)c->mpriv, c->kid, ret);

		dma_fence_set_error(&c->fence->base_fence, ret);
		dma_fence_signal(&c->fence->base_fence);
		dma_fence_put(&c->fence->base_fence);
	}

	return ret;
}

static void mdw_cmd_delete(struct mdw_cmd *c)
{
	struct mdw_fpriv *mpriv = c->mpriv;

	mdw_cmd_delete_infos(c->mpriv, c);
	mdw_cmd_put_mem(c->exec_infos);
	kvfree(c->adj_matrix);
	kvfree(c->ksubcmds);
	kvfree(c->subcmds);
	mutex_lock(&mpriv->mtx);
	list_del(&c->u_item);
	mutex_unlock(&mpriv->mtx);
	kvfree(c);

	mpriv->put(mpriv);
}

static int mdw_cmd_complete(struct mdw_cmd *c, int ret)
{
	struct dma_fence *f = &c->fence->base_fence;

	ktime_get_ts64(&c->end_ts);
	c->einfos->c.total_us =
		(c->end_ts.tv_sec - c->start_ts.tv_sec) * 1000000;
	c->einfos->c.total_us +=
		((c->end_ts.tv_nsec - c->start_ts.tv_nsec) / 1000);

	/* check subcmds return value */
	if (c->einfos->c.sc_rets)
		if (!ret)
			ret = -EIO;

	c->einfos->c.ret = ret;

	if (ret)
		pr_debug("cmd(%p/0x%llx) ret(%d/0x%llx) time(%llu) pid(%d/%d)\n",
			 c->mpriv, c->kid, ret, c->einfos->c.sc_rets,
			 c->einfos->c.total_us, c->pid, c->tgid);

	mdw_cmd_put_cmdbufs(c->mpriv, c);
	if (ret)
		dma_fence_set_error(&c->fence->base_fence, ret);

	dma_fence_signal(f);
	mdw_cmd_delete(c);
	dma_fence_put(f);

	return 0;
}

static void mdw_cmd_trigger_func(struct work_struct *wk)
{
	struct mdw_cmd *c =
		container_of(wk, struct mdw_cmd, t_wk);

	if (c->wait_fence) {
		dma_fence_wait(c->wait_fence, false);
		dma_fence_put(c->wait_fence);
	}

	mdw_cmd_run(c->mpriv, c);
}

static int mdw_cmd_sanity_check(struct mdw_cmd *c)
{
	if (c->priority >= MDW_PRIORITY_MAX ||
	    c->num_subcmds > MDW_SUBCMD_MAX) {
		pr_err("cmd invalid (0x%llx/0x%llx/0x%llx)(%u/%u)\n",
		       c->uid, (uint64_t)c->mpriv, c->kid,
		       c->priority, c->num_subcmds);
		return -EINVAL;
	}

	if (c->exec_infos->size != sizeof(struct mdw_cmd_exec_info) +
		c->num_subcmds * sizeof(struct mdw_subcmd_exec_info)) {
		pr_err("cmd invalid (0x%llx/0x%llx/0x%llx) einfo(%u/%u)\n",
		       c->uid, (uint64_t)c->mpriv, c->kid,
		       c->exec_infos->size,
		       sizeof(struct mdw_cmd_exec_info) +
		       c->num_subcmds * sizeof(struct mdw_subcmd_exec_info));
		return -EINVAL;
	}

	return 0;
}

static int mdw_cmd_sc_sanity_check(struct mdw_cmd *c)
{
	unsigned int i = 0;

	for (i = 0; i < c->num_subcmds; i++) {
		if (c->subcmds[i].type >= MDW_DEV_MAX ||
		    c->subcmds[i].vlm_ctx_id >= MDW_SUBCMD_MAX ||
		    c->subcmds[i].boost > MDW_BOOST_MAX ||
		    c->subcmds[i].pack_id >= MDW_SUBCMD_MAX) {
			pr_err("subcmd(%u) invalid (%u/%u/%u/%u)\n",
			       i, c->subcmds[i].type,
			       c->subcmds[i].boost,
			       c->subcmds[i].pack_id);
			return -EINVAL;
		}
	}

	return 0;
}

static struct mdw_cmd *mdw_cmd_create(struct mdw_fpriv *mpriv,
				      union mdw_cmd_args *args)
{
	struct mdw_cmd_in *in = (struct mdw_cmd_in *)args;
	struct mdw_cmd *c = NULL;

	if (in->exec.num_subcmds > MDW_SUBCMD_MAX) {
		dev_err(mpriv->mdev->dev, "too much subcmds(%u)\n",
			in->exec.num_subcmds);
		goto out;
	}

	c = kvzalloc(sizeof(*c), GFP_KERNEL);
	if (!c)
		goto out;

	c->mpriv = mpriv;
	c->pid = current->pid;
	c->tgid = current->tgid;
	c->kid = (uint64_t)c;
	c->uid = in->exec.uid;
	c->usr_id = in->exec.usr_id;
	c->priority = in->exec.priority;
	c->hardlimit = in->exec.hardlimit;
	c->softlimit = in->exec.softlimit;
	c->power_save = in->exec.power_save;
	c->power_plcy = in->exec.power_plcy;
	c->power_dtime = in->exec.power_dtime;
	c->app_type = in->exec.app_type;
	c->num_subcmds = in->exec.num_subcmds;
	c->exec_infos = mdw_cmd_get_mem(in->exec.exec_infos);
	if (!c->exec_infos) {
		dev_err(mpriv->mdev->dev, "get exec info fail\n");
		goto free_cmd;
	}

	if (mdw_cmd_sanity_check(c)) {
		dev_err(mpriv->mdev->dev, "cmd sanity check fail\n");
		goto free_cmd;
	}

	c->subcmds = kvzalloc(c->num_subcmds * sizeof(*c->subcmds), GFP_KERNEL);
	if (!c->subcmds)
		goto free_cmd;
	if (copy_from_user(c->subcmds, (void __user *)in->exec.subcmd_infos,
			   c->num_subcmds * sizeof(*c->subcmds))) {
		dev_err(mpriv->mdev->dev, "copy subcmds fail\n");
		goto free_subcmds;
	}
	if (mdw_cmd_sc_sanity_check(c)) {
		dev_err(mpriv->mdev->dev, "sc sanity check fail\n");
		goto free_subcmds;
	}

	c->ksubcmds = kvzalloc(c->num_subcmds * sizeof(*c->ksubcmds),
			       GFP_KERNEL);
	if (!c->ksubcmds)
		goto free_subcmds;

	/* adj matrix */
	c->adj_matrix = kvzalloc(c->num_subcmds *
		c->num_subcmds * sizeof(uint8_t), GFP_KERNEL);
	if (!c->adj_matrix)
		goto free_ksubcmds;
	if (copy_from_user(c->adj_matrix, (void __user *)in->exec.adj_matrix,
			   (c->num_subcmds * c->num_subcmds * sizeof(uint8_t)))
			   ) {
		dev_err(mpriv->mdev->dev, "copy adj matrix fail\n");
		goto free_adj;
	}
	if (mdw_cmd_create_infos(mpriv, c)) {
		dev_err(mpriv->mdev->dev, "create cmd info fail\n");
		goto put_execinfo;
	}
	if (mdw_fence_init(c)) {
		dev_err(mpriv->mdev->dev, "cmd init fence fail\n");
		goto delete_infos;
	}

	c->mpriv->get(c->mpriv);
	c->complete = mdw_cmd_complete;
	INIT_WORK(&c->t_wk, &mdw_cmd_trigger_func);
	mutex_lock(&mpriv->mtx);
	list_add_tail(&c->u_item, &mpriv->cmds);
	mutex_unlock(&mpriv->mtx);

	goto out;

delete_infos:
	mdw_cmd_delete_infos(mpriv, c);
put_execinfo:
	mdw_cmd_put_mem(c->exec_infos);
free_adj:
	kvfree(c->adj_matrix);
free_ksubcmds:
	kvfree(c->ksubcmds);
free_subcmds:
	kvfree(c->subcmds);
free_cmd:
	kvfree(c);
	c = NULL;
out:
	return c;
}

static int mdw_cmd_ioctl_run(struct mdw_fpriv *mpriv, union mdw_cmd_args *args)
{
	struct mdw_cmd_in *in = (struct mdw_cmd_in *)args;
	struct mdw_cmd *c = NULL;
	struct sync_file *sync_file = NULL;
	int ret = 0, fd = 0, wait_fd = 0;

	wait_fd = in->exec.fence;

	c = mdw_cmd_create(mpriv, args);
	if (!c) {
		dev_err(mpriv->mdev->dev, "create cmd fail\n");
		ret = -EINVAL;
		goto out;
	}
	memset(args, 0, sizeof(*args));

	fd = get_unused_fd_flags(O_CLOEXEC);
	if (fd < 0) {
		dev_err(mpriv->mdev->dev, "get unused fd fail\n");
		ret = -EINVAL;
		goto delete_cmd;
	}
	sync_file = sync_file_create(&c->fence->base_fence);
	if (!sync_file) {
		dev_err(mpriv->mdev->dev, "create sync file fail\n");
		ret = -ENOMEM;
		goto put_file;
	}

	/* check wait fence from other module */
	c->wait_fence = sync_file_get_fence(wait_fd);
	if (!c->wait_fence)
		ret = mdw_cmd_run(mpriv, c);
	else
		schedule_work(&c->t_wk);

	if (ret)
		goto put_file;

	fd_install(fd, sync_file->file);
	args->out.exec.fence = fd;
	goto out;

delete_cmd:
	mdw_cmd_delete(c);
put_file:
	put_unused_fd(fd);
out:

	return ret;
}

int mdw_cmd_ioctl(struct mdw_fpriv *mpriv, void *data)
{
	union mdw_cmd_args *args = (union mdw_cmd_args *)data;
	int ret = 0;

	switch (args->in.op) {
	case MDW_CMD_IOCTL_RUN:
		ret = mdw_cmd_ioctl_run(mpriv, args);
		break;

	default:
		ret = -EINVAL;
		break;
	}

	return ret;
}
