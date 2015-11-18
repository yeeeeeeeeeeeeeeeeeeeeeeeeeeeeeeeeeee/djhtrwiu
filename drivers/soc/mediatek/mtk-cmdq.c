/*
 * Copyright (c) 2015 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/dma-mapping.h>
#include <linux/errno.h>
#include <linux/interrupt.h>
#include <linux/iopoll.h>
#include <linux/kernel.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/suspend.h>
#include <linux/workqueue.h>
#include <soc/mediatek/cmdq.h>

#include "mtk-cmdq-debug.h"
#include "mtk-cmdq-private.h"

struct cmdq_event_item {
	enum cmdq_event	event;
	const char	*name;
};

struct cmdq_subsys {
	u32		base_addr;
	int		id;
	const char	*name;
};

static const struct cmdq_event_item cmdq_events[] = {
	/* Display start of frame(SOF) events */
	{CMDQ_EVENT_DISP_OVL0_SOF, "CMDQ_EVENT_DISP_OVL0_SOF"},
	{CMDQ_EVENT_DISP_OVL1_SOF, "CMDQ_EVENT_DISP_OVL1_SOF"},
	{CMDQ_EVENT_DISP_RDMA0_SOF, "CMDQ_EVENT_DISP_RDMA0_SOF"},
	{CMDQ_EVENT_DISP_RDMA1_SOF, "CMDQ_EVENT_DISP_RDMA1_SOF"},
	{CMDQ_EVENT_DISP_RDMA2_SOF, "CMDQ_EVENT_DISP_RDMA2_SOF"},
	{CMDQ_EVENT_DISP_WDMA0_SOF, "CMDQ_EVENT_DISP_WDMA0_SOF"},
	{CMDQ_EVENT_DISP_WDMA1_SOF, "CMDQ_EVENT_DISP_WDMA1_SOF"},
	/* Display end of frame(EOF) events */
	{CMDQ_EVENT_DISP_OVL0_EOF, "CMDQ_EVENT_DISP_OVL0_EOF"},
	{CMDQ_EVENT_DISP_OVL1_EOF, "CMDQ_EVENT_DISP_OVL1_EOF"},
	{CMDQ_EVENT_DISP_RDMA0_EOF, "CMDQ_EVENT_DISP_RDMA0_EOF"},
	{CMDQ_EVENT_DISP_RDMA1_EOF, "CMDQ_EVENT_DISP_RDMA1_EOF"},
	{CMDQ_EVENT_DISP_RDMA2_EOF, "CMDQ_EVENT_DISP_RDMA2_EOF"},
	{CMDQ_EVENT_DISP_WDMA0_EOF, "CMDQ_EVENT_DISP_WDMA0_EOF"},
	{CMDQ_EVENT_DISP_WDMA1_EOF, "CMDQ_EVENT_DISP_WDMA1_EOF"},
	/* Mutex end of frame(EOF) events */
	{CMDQ_EVENT_MUTEX0_STREAM_EOF, "CMDQ_EVENT_MUTEX0_STREAM_EOF"},
	{CMDQ_EVENT_MUTEX1_STREAM_EOF, "CMDQ_EVENT_MUTEX1_STREAM_EOF"},
	{CMDQ_EVENT_MUTEX2_STREAM_EOF, "CMDQ_EVENT_MUTEX2_STREAM_EOF"},
	{CMDQ_EVENT_MUTEX3_STREAM_EOF, "CMDQ_EVENT_MUTEX3_STREAM_EOF"},
	{CMDQ_EVENT_MUTEX4_STREAM_EOF, "CMDQ_EVENT_MUTEX4_STREAM_EOF"},
	/* Display underrun events */
	{CMDQ_EVENT_DISP_RDMA0_UNDERRUN, "CMDQ_EVENT_DISP_RDMA0_UNDERRUN"},
	{CMDQ_EVENT_DISP_RDMA1_UNDERRUN, "CMDQ_EVENT_DISP_RDMA1_UNDERRUN"},
	{CMDQ_EVENT_DISP_RDMA2_UNDERRUN, "CMDQ_EVENT_DISP_RDMA2_UNDERRUN"},
	/* Keep this at the end of HW events */
	{CMDQ_MAX_HW_EVENT_COUNT, "CMDQ_MAX_HW_EVENT_COUNT"},
	/* GPR events */
	{CMDQ_SYNC_TOKEN_GPR_SET_0, "CMDQ_SYNC_TOKEN_GPR_SET_0"},
	{CMDQ_SYNC_TOKEN_GPR_SET_1, "CMDQ_SYNC_TOKEN_GPR_SET_1"},
	{CMDQ_SYNC_TOKEN_GPR_SET_2, "CMDQ_SYNC_TOKEN_GPR_SET_2"},
	{CMDQ_SYNC_TOKEN_GPR_SET_3, "CMDQ_SYNC_TOKEN_GPR_SET_3"},
	{CMDQ_SYNC_TOKEN_GPR_SET_4, "CMDQ_SYNC_TOKEN_GPR_SET_4"},
	/* This is max event and also can be used as mask. */
	{CMDQ_SYNC_TOKEN_MAX, "CMDQ_SYNC_TOKEN_MAX"},
	/* Invalid event */
	{CMDQ_SYNC_TOKEN_INVALID, "CMDQ_SYNC_TOKEN_INVALID"},
};

static const struct cmdq_subsys g_subsys[] = {
	{0x1400, 1, "DISP1"},
	{0x1401, 2, "DISP2"},
	{0x1402, 3, "DISP3"},
};

static int cmdq_clk_enable(struct cmdq *cqctx)
{
	struct device *dev = cqctx->dev;
	int ret;

	ret = clk_prepare_enable(cqctx->clock);
	if (ret) {
		dev_err(dev, "prepare and enable clk:%s fail\n",
			CMDQ_CLK_NAME);
		return ret;
	}

	return 0;
}

static void cmdq_clk_disable(struct cmdq *cqctx)
{
	clk_disable_unprepare(cqctx->clock);
}

const char *cmdq_event_get_name(enum cmdq_event event)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(cmdq_events); i++)
		if (cmdq_events[i].event == event)
			return cmdq_events[i].name;

	return "CMDQ_EVENT_UNKNOWN";
}

static void cmdq_event_set(void __iomem *gce_base_va, enum cmdq_event event)
{
	writel(CMDQ_SYNC_TOKEN_SET | event,
	       gce_base_va + CMDQ_SYNC_TOKEN_UPD_OFFSET);
}

static void cmdq_event_reset(struct cmdq *cqctx)
{
	int i;
	void __iomem *gce_base_va = cqctx->base_va;

	cmdq_clk_enable(cqctx);

	/* set all defined HW events to 0 */
	for (i = 0; i < ARRAY_SIZE(cmdq_events); i++) {
		if (cmdq_events[i].event >= CMDQ_MAX_HW_EVENT_COUNT)
			break;
		writel(cmdq_events[i].event,
		       gce_base_va + CMDQ_SYNC_TOKEN_UPD_OFFSET);
	}

	/* set GPR(resource flags) to 1 */
	cmdq_event_set(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_0);
	cmdq_event_set(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_1);
	cmdq_event_set(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_2);
	cmdq_event_set(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_3);
	cmdq_event_set(gce_base_va, CMDQ_SYNC_TOKEN_GPR_SET_4);

	cmdq_clk_disable(cqctx);
}

static int cmdq_subsys_base_addr_to_id(u32 base_addr)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(g_subsys); i++)
		if (g_subsys[i].base_addr == base_addr)
			return g_subsys[i].id;

	return -EFAULT;
}

static u32 cmdq_subsys_id_to_base_addr(int id)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(g_subsys); i++)
		if (g_subsys[i].id == id)
			return g_subsys[i].base_addr;

	return 0;
}

static const char *cmdq_subsys_base_addr_to_name(u32 base_addr)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(g_subsys); i++)
		if (g_subsys[i].base_addr == base_addr)
			return g_subsys[i].name;

	return NULL;
}

bool cmdq_core_support_sync_non_suspendable(void)
{
	return true;
}

const char *cmdq_core_parse_module_from_reg_addr(u32 reg_addr)
{
	const u32 addr_base_and_page = (reg_addr & 0xfffff000);
	const u32 addr_base_shifted = (reg_addr & 0xffff0000) >> 16;
	const char *module = "CMDQ";
	const char *grp_name;

	/*
	 * for well-known base, we check them with 12-bit mask
	 * defined in mt_reg_base.h
	 */
	switch (addr_base_and_page) {
	case 0x14000000:
		return "MMSYS_CONFIG";
	case 0x1400c000:
		return "DISP_OVL0";
	case 0x1400d000:
		return "DISP_OVL1";
	case 0x1400e000:
		return "DISP_RDMA0";
	case 0x1400f000:
		return "DISP_RDMA1";
	case 0x14010000:
		return "DISP_RDMA2";
	case 0x14011000:
		return "DISP_WDMA0";
	case 0x14012000:
		return "DISP_WDMA1";
	case 0x14013000:
		return "DISP_COLOR0";
	case 0x14014000:
		return "DISP_COLOR1";
	case 0x14015000:
		return "DISP_AAL";
	case 0x14016000:
		return "DISP_GAMMA";
	case 0x14017000:
		return "DISP_MERGE";
	case 0x14018000:
		return "DISP_SPLIT0";
	case 0x14019000:
		return "DISP_SPLIT1";
	case 0x1401a000:
		return "DISP_UFOE";
	case 0x1401b000:
		return "DSI0";
	case 0x1401c000:
		return "DSI1";
	case 0x1401d000:
		return "DPI0";
	case 0x1401e000:
		return "DISP_PWM0";
	case 0x1401f000:
		return "DISP_PWM1";
	case 0x14020000:
		return "MM_MUTEX";
	case 0x14021000:
		return "SMI_LARB0";
	case 0x14022000:
		return "SMI_COMMON";
	case 0x14024000:
		return "DPI1";
	case 0x14025000:
		return "HDMI";
	case 0x14026000:
		return "LVDS";
	case 0x14027000:
		return "SMI_LARB4";
	}

	/*
	 * for other register address we rely on GCE subsys to group them with
	 * 16-bit mask.
	 */
	grp_name = cmdq_subsys_base_addr_to_name(addr_base_shifted);

	if (grp_name != NULL)
		return grp_name;
	else
		return module;
}

static int cmdq_eng_get_thread(u64 flag)
{
	if (flag & BIT_ULL(CMDQ_ENG_DISP_DSI0))
		return 0;
	else if (flag & BIT_ULL(CMDQ_ENG_DISP_DPI0))
		return 1;
	else
		return 2;
}

static const char *cmdq_event_get_module(enum cmdq_event event)
{
	const char *module;

	switch (event) {
	case CMDQ_EVENT_DISP_RDMA0_SOF:
	case CMDQ_EVENT_DISP_RDMA1_SOF:
	case CMDQ_EVENT_DISP_RDMA2_SOF:
	case CMDQ_EVENT_DISP_RDMA0_EOF:
	case CMDQ_EVENT_DISP_RDMA1_EOF:
	case CMDQ_EVENT_DISP_RDMA2_EOF:
	case CMDQ_EVENT_DISP_RDMA0_UNDERRUN:
	case CMDQ_EVENT_DISP_RDMA1_UNDERRUN:
	case CMDQ_EVENT_DISP_RDMA2_UNDERRUN:
		module = "DISP_RDMA";
		break;
	case CMDQ_EVENT_DISP_WDMA0_SOF:
	case CMDQ_EVENT_DISP_WDMA1_SOF:
	case CMDQ_EVENT_DISP_WDMA0_EOF:
	case CMDQ_EVENT_DISP_WDMA1_EOF:
		module = "DISP_WDMA";
		break;
	case CMDQ_EVENT_DISP_OVL0_SOF:
	case CMDQ_EVENT_DISP_OVL1_SOF:
	case CMDQ_EVENT_DISP_OVL0_EOF:
	case CMDQ_EVENT_DISP_OVL1_EOF:
		module = "DISP_OVL";
		break;
	case CMDQ_EVENT_MUTEX0_STREAM_EOF ... CMDQ_EVENT_MUTEX4_STREAM_EOF:
		module = "DISP";
		break;
	default:
		module = "CMDQ";
		break;
	}

	return module;
}

static bool cmdq_eng_is_profile(u64 flag)
{
	/*
	 * need to modify
	 * e.g.
	 * if (flag & BIT_ULL(CMDQ_ENG_DISP_DSI0))
	 *   return true;
	 * else
	 *   return false;
	 */
	return false;
}

void cmdq_core_print_event_seq(struct seq_file *m, struct cmdq *cqctx)
{
	const u32 events[] = {
		CMDQ_EVENT_MUTEX0_STREAM_EOF,
		CMDQ_EVENT_MUTEX1_STREAM_EOF
	};
	int i;

	seq_puts(m, "====== Events =======\n");

	for (i = 0; i < (sizeof(events) / sizeof(u32)); ++i) {
		const u32 e = 0x3ff & events[i];
		u32 event_value;
		void __iomem *gce_base_va = cqctx->base_va;

		writel(e, gce_base_va + CMDQ_SYNC_TOKEN_ID_OFFSET);
		event_value = readl(gce_base_va + CMDQ_SYNC_TOKEN_VAL_OFFSET);
		seq_printf(m, "[EVENT]%s = %d\n",
			   cmdq_event_get_name(e), event_value);
	}
}

void cmdq_core_long_string(bool force_log, char *buf, u32 *offset,
			   int *max_size, const char *string, ...)
{
	int msg_len;
	va_list argptr;
	char *buf_ptr = buf + (*offset);

	if (!force_log)
		return;

	va_start(argptr, string);
	msg_len = vsnprintf(buf_ptr, *max_size, string, argptr);
	*max_size -= msg_len;
	*offset += msg_len;
	va_end(argptr);
}

static void *cmdq_core_alloc_hw_buffer(struct device *dev, size_t size,
				       dma_addr_t *pa, const gfp_t flag)
{
	void *va;

	va = dma_alloc_coherent(dev, size, pa, flag);
	CMDQ_MSG("%s: va:0x%p, pa:0x%llx\n", __func__, va, *pa);
	return va;
}

static void cmdq_core_free_hw_buffer(struct device *dev, size_t size,
				     void *va, dma_addr_t pa)
{
	CMDQ_MSG("%s: va:0x%p, pa:0x%llx\n", __func__, va, pa);
	dma_free_coherent(dev, size, va, pa);
}

static int cmdq_cmd_buf_pool_init(struct cmdq *cqctx)
{
	struct device *dev = cqctx->dev;
	int i;
	int ret = 0;
	struct cmdq_cmd_buf *buf;

	for (i = 0; i < ARRAY_SIZE(cqctx->cmd_buf_pool); i++) {
		buf = &cqctx->cmd_buf_pool[i];
		buf->va = cmdq_core_alloc_hw_buffer(
				dev, CMDQ_CMD_BUF_POOL_BUF_SIZE, &buf->pa,
				GFP_KERNEL);
		if (!buf->va) {
			dev_err(dev, "failed to alloc cmdq_cmd_buf\n");
			ret = -ENOMEM;
			goto fail_alloc;
		}
	}

	return 0;

fail_alloc:
	for (i -= 1; i >= 0 ; i--) {
		buf = &cqctx->cmd_buf_pool[i];
		cmdq_core_free_hw_buffer(dev, CMDQ_CMD_BUF_POOL_BUF_SIZE,
					 buf->va, buf->pa);
	}

	return ret;
}

static void cmdq_cmd_buf_pool_uninit(struct cmdq *cqctx)
{
	struct device *dev = cqctx->dev;
	int i;
	struct cmdq_cmd_buf *buf;

	for (i = 0; i < ARRAY_SIZE(cqctx->cmd_buf_pool); i++) {
		buf = &cqctx->cmd_buf_pool[i];
		cmdq_core_free_hw_buffer(dev, CMDQ_CMD_BUF_POOL_BUF_SIZE,
					 buf->va, buf->pa);
		if (atomic_read(&buf->used))
			dev_err(dev,
				"cmdq_cmd_buf[%d] va:0x%p still in use\n",
				i, buf->va);
	}
}

static struct cmdq_cmd_buf *cmdq_cmd_buf_pool_get(struct cmdq *cqctx)
{
	int i;
	struct cmdq_cmd_buf *buf;

	for (i = 0; i < ARRAY_SIZE(cqctx->cmd_buf_pool); i++) {
		buf = &cqctx->cmd_buf_pool[i];
		if (!atomic_cmpxchg(&buf->used, 0, 1)) {
			CMDQ_MSG("cmdq_cmd_buf[%d] va:0x%p\n",
				 i, cqctx->cmd_buf_pool[i].va);
			return buf;
		}
	}

	return NULL;
}

static void cmdq_cmd_buf_pool_put(struct cmdq_cmd_buf *buf)
{
	atomic_set(&buf->used, 0);
}

static int cmdq_subsys_from_phys_addr(struct cmdq *cqctx, u32 cmdq_phys_addr)
{
	u32 base_addr = cmdq_phys_addr >> 16;
	int subsys = cmdq_subsys_base_addr_to_id(base_addr);

	if (subsys < 0)
		dev_err(cqctx->dev,
			"unknown subsys: error=%d, phys=0x%08x\n",
			subsys, cmdq_phys_addr);

	return subsys;
}

/*
 * It's a kmemcache creator for cmdq_task to initialize variables
 * without command buffer.
 */
static void cmdq_task_ctor(void *param)
{
	struct cmdq_task *task = param;

	CMDQ_MSG("%s: 0x%p\n", __func__, param);
	memset(task, 0, sizeof(*task));
	INIT_LIST_HEAD(&task->list_entry);
	task->task_state = TASK_STATE_IDLE;
	task->thread = NULL;
}

static void cmdq_task_free_command_buffer(struct cmdq_task *task)
{
	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;

	if (!task->va_base)
		return;

	if (task->cmd_buf)
		cmdq_cmd_buf_pool_put(task->cmd_buf);
	else
		cmdq_core_free_hw_buffer(dev, task->buf_size, task->va_base,
					 task->mva_base);

	task->va_base = NULL;
	task->mva_base = 0;
	task->buf_size = 0;
	task->command_size = 0;
	task->num_cmd = 0;
	task->cmd_buf = NULL;
}

/*
 * Ensure size of command buffer in the given cmdq_task.
 * Existing buffer data will be copied to new buffer.
 * This buffer is guaranteed to be physically continuous.
 * returns -ENOMEM if cannot allocate new buffer
 */
static int cmdq_task_realloc_command_buffer(struct cmdq_task *task, size_t size)
{
	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;
	void *new_buf = NULL;
	dma_addr_t new_mva_base;
	size_t cmd_size;
	u32 num_cmd;
	struct cmdq_cmd_buf *cmd_buf = NULL;

	if (task->va_base && task->buf_size >= size)
		return 0;

	/* try command pool first */
	if (size <= CMDQ_CMD_BUF_POOL_BUF_SIZE) {
		cmd_buf = cmdq_cmd_buf_pool_get(cqctx);
		if (cmd_buf) {
			new_buf = cmd_buf->va;
			new_mva_base = cmd_buf->pa;
			memset(new_buf, 0, CMDQ_CMD_BUF_POOL_BUF_SIZE);
			CMDQ_LOG("cmdq_cmd_buf 0x%p allocated\n", new_buf);
		}
	}

	if (!new_buf) {
		new_buf = dma_alloc_coherent(dev, size, &new_mva_base,
					     GFP_KERNEL);
		if (!new_buf) {
			dev_err(dev, "realloc cmd buffer of size %zu failed\n",
				size);
			return -ENOMEM;
		} else {
			CMDQ_LOG("buffer 0x%p allocated after reclaim\n",
				 new_buf);
		}
	}

	/* copy and release old buffer */
	if (task->va_base)
		memcpy(new_buf, task->va_base, task->buf_size);

	/*
	 * we should keep track of num_cmd and cmd_size
	 * since they are cleared in free command buffer
	 */
	num_cmd = task->num_cmd;
	cmd_size = task->command_size;
	cmdq_task_free_command_buffer(task);

	/* attach the new buffer */
	task->va_base = new_buf;
	task->mva_base = new_mva_base;
	task->buf_size = cmd_buf ? CMDQ_CMD_BUF_POOL_BUF_SIZE : size;
	task->num_cmd = num_cmd;
	task->command_size = cmd_size;
	task->cmd_buf = cmd_buf;

	CMDQ_MSG("task:0x%p, buffer va:0x%p\n", task, task->va_base);
	return 0;
}

/* allocate and initialize struct cmdq_task and its command buffer */
static struct cmdq_task *cmdq_task_create(struct cmdq *cqctx)
{
	struct device *dev = cqctx->dev;
	struct cmdq_task *task;
	int status;

	task = kmem_cache_alloc(cqctx->task_cache, GFP_KERNEL);
	task->cqctx = cqctx;
	status = cmdq_task_realloc_command_buffer(
			task, CMDQ_INITIAL_CMD_BLOCK_SIZE);
	if (status < 0) {
		dev_err(dev, "allocate command buffer failed\n");
		kmem_cache_free(cqctx->task_cache, task);
		return NULL;
	}
	return task;
}

static long cmdq_dev_get_pa(struct device_node *node, int index)
{
	struct resource res;

	if (of_address_to_resource(node, index, &res) < 0)
		return 0;

	return res.start;
}

static int cmdq_dev_init(struct platform_device *pdev, struct cmdq *cqctx)
{
	struct device *dev = &pdev->dev;
	struct device_node *node = dev->of_node;
	struct resource *res;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	cqctx->base_va = devm_ioremap_resource(dev, res);
	if (IS_ERR(cqctx->base_va)) {
		dev_err(dev, "failed to ioremap gce\n");
		return PTR_ERR(cqctx->base_va);
	}

	cqctx->base_pa = cmdq_dev_get_pa(node, 0);
	if (!cqctx->base_pa) {
		dev_err(dev, "failed to get gce pa\n");
		return -EINVAL;
	}

	cqctx->irq = irq_of_parse_and_map(node, 0);
	if (!cqctx->irq) {
		dev_err(dev, "failed to get irq\n");
		return -EINVAL;
	}

	dev_dbg(dev, "cmdq device: addr:0x%p, pa:0x%lx, va:0x%p, irq:%d\n",
		dev, cqctx->base_pa, cqctx->base_va, cqctx->irq);
	return 0;
}

static void cmdq_task_release_unlocked(struct cmdq_task *task)
{
	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;

	/* This func should be inside cqctx->task_mutex mutex */
	lockdep_assert_held(&cqctx->task_mutex);

	task->task_state = TASK_STATE_IDLE;
	task->thread = NULL;

	if (task->profile_data) {
		cmdq_core_free_hw_buffer(dev,
					 2 * sizeof(u32),
					 task->profile_data,
					 task->profile_data_pa);
		task->profile_data = NULL;
		task->profile_data_pa = 0;
	}

	cmdq_task_free_command_buffer(task);

	/*
	 * move from active/waiting list to free list
	 * todo: shrink free list
	 */
	list_move_tail(&task->list_entry, &cqctx->task_free_list);
}

static void cmdq_task_release_internal(struct cmdq_task *task)
{
	struct cmdq *cqctx = task->cqctx;

	CMDQ_MSG("-->TASK: Release task structure 0x%p begin\n", task);
	mutex_lock(&cqctx->task_mutex);
	cmdq_task_release_unlocked(task);
	mutex_unlock(&cqctx->task_mutex);
	CMDQ_MSG("<--TASK: Release task structure end\n");
}

static struct cmdq_task *cmdq_core_find_free_task(struct cmdq *cqctx)
{
	struct cmdq_task *task;

	mutex_lock(&cqctx->task_mutex);

	/*
	 * Pick from free list first;
	 * create one if there is no free entry.
	 */
	if (list_empty(&cqctx->task_free_list)) {
		task = cmdq_task_create(cqctx);
	} else {
		task = list_first_entry(&cqctx->task_free_list,
					struct cmdq_task, list_entry);
		/* remove from free list */
		list_del_init(&task->list_entry);
	}

	mutex_unlock(&cqctx->task_mutex);

	return task;
}

/* After dropping error task, we have to reorder remaining valid tasks. */
static void cmdq_thread_reorder_task_array(struct cmdq_thread *thread,
					   int prev_id)
{
	int i, j;
	int next_id, search_id;
	int reorder_count = 0;
	struct cmdq_task *task;

	next_id = prev_id + 1;
	for (i = 1; i < (CMDQ_MAX_TASK_IN_THREAD - 1); i++, next_id++) {
		if (next_id >= CMDQ_MAX_TASK_IN_THREAD)
			next_id = 0;

		if (thread->cur_task[next_id])
			break;

		search_id = next_id + 1;
		for (j = (i + 1); j < CMDQ_MAX_TASK_IN_THREAD;
		     j++, search_id++) {
			if (search_id >= CMDQ_MAX_TASK_IN_THREAD)
				search_id = 0;

			if (thread->cur_task[search_id]) {
				thread->cur_task[next_id] =
					thread->cur_task[search_id];
				thread->cur_task[search_id] = NULL;
				CMDQ_LOG("WAIT: reorder slot %d to slot 0%d.\n",
					 search_id, next_id);
				if ((j - i) > reorder_count)
					reorder_count = j - i;

				break;
			}
		}

		task = thread->cur_task[next_id];
		if ((task->va_base[task->num_cmd - 1] == CMDQ_JUMP_BY_OFFSET) &&
		    (task->va_base[task->num_cmd - 2] == CMDQ_JUMP_TO_BEGIN)) {
			/* We reached the last task */
			break;
		}
	}

	thread->next_cookie -= reorder_count;
	CMDQ_MSG("WAIT: nextcookie minus %d.\n", reorder_count);
}

static void cmdq_core_append_command_into_task(struct cmdq_task *task,
					       u32 arg_a,
					       u32 arg_b)
{
	task->va_base[task->num_cmd] = arg_b;
	task->va_base[task->num_cmd+1] = arg_a;
	task->command_size += CMDQ_INST_SIZE;
	task->num_cmd += 2;
}

static void
cmdq_core_insert_backup_instruction(struct cmdq_task *task,
				    const u32 reg_addr,
				    const dma_addr_t write_addr,
				    const enum cmdq_data_register value_reg_id,
				    const enum cmdq_data_register dest_reg_id)
{
	u32 arg_a;
	int subsys_code;

	/*
	 * register to read from
	 * note that we force convert to physical reg address.
	 * if it is already physical address,
	 * it won't be affected (at least on this platform)
	 */
	arg_a = reg_addr;
	/* arg_a = IO_VIRT_TO_PHYS(reg_addr); */
	subsys_code = cmdq_subsys_from_phys_addr(task->cqctx, arg_a);

	/* load into 32-bit GPR (R0-R15) */
	cmdq_core_append_command_into_task(task,
					   (CMDQ_CODE_READ << 24) |
					   (arg_a & 0xffff) |
					   ((subsys_code & 0x1f) << 16) |
					   (2 << 21),	/* 0 1 0 */
					   value_reg_id);

	/*
	 * note that <MOVE> arg_b is 48-bit
	 * so write_addr is split into 2 parts
	 * and we store address in 64-bit GPR (P0-P7)
	 */
	cmdq_core_append_command_into_task(task,
					   (CMDQ_CODE_MOVE << 24) |
#ifdef CONFIG_ARCH_DMA_ADDR_T_64BIT
					   ((write_addr >> 32) & 0xffff) |
#endif
					   ((dest_reg_id & 0x1f) << 16) |
					   (4 << 21),
					   (u32)write_addr);

	/* write to memory */
	cmdq_core_append_command_into_task(task,
					   (CMDQ_CODE_WRITE << 24) |
					   (0 & 0xffff) |
					   ((dest_reg_id & 0x1f) << 16) |
					   (6 << 21),	/* 1 0 */
					   value_reg_id);

	CMDQ_MSG("COMMAND: copy reg:0x%08x to phys:0x%p, GPR(%d, %d)\n",
		 arg_a, &write_addr, value_reg_id, dest_reg_id);
}

static int cmdq_core_sync_command(struct cmdq_task *task,
				  struct cmdq_command *command)
{
#define CMDQ_PROFILE_COMMAND

	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;
	int status;
	size_t extra_buf_size = 0;
	size_t prepend_buf_size = 0;
	size_t size;
	void *src, *dst;
#ifdef CMDQ_PROFILE_COMMAND
	bool profile_cmd = false;
#endif
	u32 copied_before_profile = 0;

	size = task->command_size + CMDQ_INST_SIZE;
	CMDQ_MSG("%s:%d original command size = %zu\n",
		 __func__,  __LINE__, task->command_size);

#ifdef CMDQ_PROFILE_COMMAND
	profile_cmd = task && cmdq_eng_is_profile(task->engine_flag) &&
		      (task->profile_data != NULL);

	if (profile_cmd) {
		/* backup GPT at begin and end */
		extra_buf_size += (CMDQ_INST_SIZE * 3);

		/*
		 * insert after the first MARKER instruction
		 * and first SYNC instruction (if any)
		 */
		prepend_buf_size += 2 * (CMDQ_INST_SIZE * 3);
		if (task->command_size < prepend_buf_size)
			prepend_buf_size = 0;
	}
#endif

	size = task->command_size + prepend_buf_size +
	       extra_buf_size + CMDQ_INST_SIZE;
	status = cmdq_task_realloc_command_buffer(task, size);
	if (status < 0) {
		dev_err(dev, "failed to realloc command buffer\n");
		dev_err(dev, "task=0x%p, request size=%zu\n", task, size);
		return status;
	}

	task->num_cmd = 0;
#ifdef CMDQ_PROFILE_COMMAND
	if (profile_cmd) {
		/*
		 * we copy the 1st "WAIT FOR EOF" instruction,
		 * because this is the point
		 * where we start writing registers!
		 */
		copied_before_profile = 1 * CMDQ_INST_SIZE;

		memcpy(task->va_base + task->num_cmd,
		       command->base,
		       copied_before_profile);
		task->num_cmd =
			copied_before_profile / sizeof(task->va_base[0]);

		/* now we start insert backup instructions */
		CMDQ_MSG("%s:%d\n", __func__, __LINE__);
		CMDQ_MSG("[BACKUP]va=0x%p, pa=0x%p, task=0x%p\n",
			 task->profile_data, &task->profile_data_pa, task);

		cmdq_core_insert_backup_instruction
			(task, CMDQ_APXGPT2_COUNT, task->profile_data_pa,
			 CMDQ_DATA_REG_R0, CMDQ_DATA_REG_P1);
		/* this increases task->command_size */
	}
#endif

	/* copy the commands to our DMA buffer */
	size = command->size - copied_before_profile;
	src = command->base + copied_before_profile;
	dst = task->va_base + task->num_cmd;
	CMDQ_MSG("COMMAND: Copy kernel to 0x%p\n", task->va_base);
	memcpy(dst, src, size);

	/* re-adjust num_cmd according to command_size */
	task->num_cmd = task->command_size / sizeof(task->va_base[0]);
	CMDQ_MSG("%s:%d cmd num=%d, base=0x%p, size=%zu\n",
		 __func__,  __LINE__,
		 task->num_cmd, task->va_base, task->command_size);

	return 0;
}

static struct cmdq_task *cmdq_core_acquire_task(struct cmdq_command *command,
						struct cmdq_task_cb *cb)
{
	struct cmdq *cqctx = command->cqctx;
	struct device *dev = cqctx->dev;
	struct cmdq_task *task;

	CMDQ_MSG("-->TASK: acquire task begin CMD: 0x%p, size: %zu, Eng: 0x%016llx\n",
		 command->base, command->size,
		 command->engine_flag);

	task = cmdq_core_find_free_task(cqctx);
	if (!task) {
		dev_err(dev, "can't acquire task info\n");
		return NULL;
	}

	/* initialize field values */
	task->engine_flag = command->engine_flag;
	task->task_state = TASK_STATE_WAITING;
	task->reorder = 0;
	task->thread = NULL;
	task->irq_flag = 0x0;
	if (cb)
		task->cb = *cb;
	else
		memset(&task->cb, 0, sizeof(task->cb));

	/* profile data */
	if (cmdq_eng_is_profile(task->engine_flag)) {
		task->profile_data =
			 cmdq_core_alloc_hw_buffer
				(dev, 2 * sizeof(u32),
				 &task->profile_data_pa, GFP_KERNEL);
	} else {
		task->profile_data = NULL;
	}

	/* profile timers */
	memset(&task->trigger, 0, sizeof(task->trigger));
	memset(&task->begin_wait, 0, sizeof(task->begin_wait));
	memset(&task->got_irq, 0, sizeof(task->got_irq));
#ifdef CMDQ_CORE_PROFILE_WAKE_UP
	memset(&task->send_wake_up, 0, sizeof(task->send_wake_up));
	memset(&task->receive_wake_up, 0, sizeof(task->receive_wake_up));
#endif
	memset(&task->waked_up, 0, sizeof(task->waked_up));

	task->command_size = command->size;

	/* store caller info for debug */
	if (current) {
		task->caller_pid = current->pid;
		memcpy(task->caller_name, current->comm, sizeof(current->comm));
	}

	if (cmdq_core_sync_command(task, command) < 0) {
		dev_err(dev, "fail to sync command\n");
		cmdq_task_release_internal(task);
		return NULL;
	}

	/* insert into waiting list to process */
	if (task) {
		task->submit = sched_clock();
		mutex_lock(&cqctx->task_mutex);
		list_add_tail(&task->list_entry, &cqctx->task_wait_list);
		mutex_unlock(&cqctx->task_mutex);
	}

	CMDQ_MSG("<--TASK: acquire task 0x%p end\n", task);
	return task;
}

void cmdq_thread_writel(struct cmdq_thread *thread, u32 value, u32 offset)
{
	writel(value, thread->base + offset);
}

u32 cmdq_thread_readl(struct cmdq_thread *thread, u32 offset)
{
	return readl(thread->base + offset);
}

u32 cmdq_thread_get_cookie(struct cmdq_thread *thread)
{
	return cmdq_thread_readl(thread, CMDQ_THR_EXEC_CNT_OFFSET) &
			CMDQ_COOKIE_MASK;
}

static struct cmdq_thread *cmdq_thread_get(struct cmdq *cqctx, u64 flag)
{
	int tid = cmdq_eng_get_thread(flag);
	struct cmdq_thread *thread = &cqctx->thread[tid];
	u32 next_cookie;

	/* make sure the found thread has enough space for the task */
	if (thread->task_count >= CMDQ_MAX_TASK_IN_THREAD) {
		CMDQ_MSG("THREAD: tid=%d task count=%d full\n",
			 thread->id, thread->task_count);
		return NULL;
	}

	next_cookie = thread->next_cookie % CMDQ_MAX_TASK_IN_THREAD;
	if (thread->cur_task[next_cookie]) {
		CMDQ_MSG("THREAD: tid=%d next_cookie=%d already has task\n",
			 thread->id, thread->next_cookie);
		return NULL;
	}

	CMDQ_MSG("THREAD: find a free thread, tid=%d flag=0x%llx\n", tid, flag);


	CMDQ_MSG("-->CLOCK: enable, tid=%d, begin\n", tid);
	cmdq_clk_enable(cqctx);
	CMDQ_MSG("<--CLOCK: enable, tid=%d, end\n", tid);
	atomic_inc(&cqctx->thread_usage);
	return thread;
}

static void cmdq_thread_put(struct cmdq *cqctx, struct cmdq_thread *thread)
{
	if (WARN_ON(thread == NULL))
		return;

	CMDQ_MSG("-->CLOCK: disable, tid=%d, begin\n", thread->id);
	cmdq_clk_disable(cqctx);
	CMDQ_MSG("<--CLOCK: disable, tid=%d, end\n", thread->id);
	atomic_dec(&cqctx->thread_usage);
}

static int cmdq_thread_suspend(struct cmdq *cqctx, struct cmdq_thread *thread)
{
	u32 enabled;
	u32 status;

	/* write suspend bit */
	cmdq_thread_writel(thread, CMDQ_THR_SUSPEND,
			   CMDQ_THR_SUSPEND_TASK_OFFSET);

	/* If already disabled, treat as suspended successful. */
	enabled = cmdq_thread_readl(thread, CMDQ_THR_ENABLE_TASK_OFFSET);
	if (!(enabled & CMDQ_THR_ENABLED)) {
		CMDQ_LOG("[WARNING] thread %d suspend not effective, enable=%d\n",
			 thread->id, enabled);
		return 0;
	}

	/* poll suspended status */
	if (readl_poll_timeout_atomic(thread->base +
				      CMDQ_THR_CURR_STATUS_OFFSET,
				      status,
				      status & CMDQ_THR_STATUS_SUSPENDED,
				      0, 10)) {
		dev_err(cqctx->dev, "Suspend HW thread %d failed\n",
			thread->id);
		return -EFAULT;
	}

	return 0;
}

static void cmdq_thread_resume(struct cmdq_thread *thread)
{
	cmdq_thread_writel(thread, CMDQ_THR_RESUME,
			   CMDQ_THR_SUSPEND_TASK_OFFSET);
}

static int cmdq_thread_reset(struct cmdq *cqctx, struct cmdq_thread *thread)
{
	void __iomem *gce_base_va = cqctx->base_va;
	u32 warm_reset;

	CMDQ_MSG("reset HW thread(%d)\n", thread->id);

	cmdq_thread_writel(thread, CMDQ_THR_WARM_RESET,
			   CMDQ_THR_WARM_RESET_OFFSET);

	if (readl_poll_timeout_atomic(thread->base + CMDQ_THR_WARM_RESET_OFFSET,
				      warm_reset,
				      !(warm_reset & CMDQ_THR_WARM_RESET),
				      0, 10)) {
		dev_err(cqctx->dev, "Reset HW thread %d failed\n", thread->id);
		return -EFAULT;
	}

	writel(CMDQ_THR_SLOT_CYCLES, gce_base_va + CMDQ_THR_SLOT_CYCLES_OFFSET);
	return 0;
}

static int cmdq_thread_disable(struct cmdq *cqctx, struct cmdq_thread *thread)
{
	CMDQ_MSG("disable HW thread(%d)\n", thread->id);
	cmdq_thread_reset(cqctx, thread);
	cmdq_thread_writel(thread, CMDQ_THR_DISABLED,
			   CMDQ_THR_ENABLE_TASK_OFFSET);
	return 0;
}

u32 *cmdq_task_get_pc_and_inst(const struct cmdq_task *task,
			       u32 insts[2])
{
	struct cmdq *cqctx = task->cqctx;
	struct cmdq_thread *thread = task->thread;
	unsigned long pc_pa;
	u8 *pc_va;
	u8 *cmd_end;

	memset(insts, 0, sizeof(u32) * 2);

	if (!task->va_base) {
		dev_err(cqctx->dev, "get pc failed since invalid param,\n");
		dev_err(cqctx->dev, "task:0x%p, task->va_base:0x%p, thread:%d\n",
			task, task->va_base, thread->id);
		return NULL;
	}

	pc_pa = cmdq_thread_readl(thread, CMDQ_THR_CURR_ADDR_OFFSET);
	pc_va = (u8 *)task->va_base + (pc_pa - task->mva_base);
	cmd_end = (u8 *)(task->va_base + task->num_cmd - 1);

	if ((u8 *)task->va_base <= pc_va && pc_va <= cmd_end) {
		if (pc_va < cmd_end) {
			/* get arg_a and arg_b */
			insts[0] = readl(pc_va);
			insts[1] = readl(pc_va + 4);
		} else {
			/* get arg_a and arg_b of previous cmd */
			insts[0] = readl(pc_va - 8);
			insts[1] = readl(pc_va - 4);
		}
	} else {
		return NULL;
	}

	return (u32 *)pc_va;
}

u32 cmdq_core_subsys_to_reg_addr(u32 arg_a)
{
	int id = (arg_a & CMDQ_ARG_A_SUBSYS_MASK) >> CMDQ_SUBSYS_SHIFT;
	u32 offset = (arg_a & 0xffff);
	u32 base_addr = cmdq_subsys_id_to_base_addr(id);

	return (base_addr << CMDQ_SUBSYS_SHIFT) | offset;
}

const char *cmdq_core_parse_op(u32 op_code)
{
	switch (op_code) {
	case CMDQ_CODE_POLL:
		return "POLL";
	case CMDQ_CODE_WRITE:
		return "WRIT";
	case CMDQ_CODE_WFE:
		return "WFE ";
	case CMDQ_CODE_READ:
		return "READ";
	case CMDQ_CODE_MOVE:
		return "MOVE";
	case CMDQ_CODE_JUMP:
		return "JUMP";
	case CMDQ_CODE_EOC:
		return "EOC ";
	}
	return NULL;
}

static bool cmdq_core_verify_command_end(struct device *dev, u32 *va_base,
					 size_t cmd_size, u32 num_cmd,
					 const char *tag)
{
	/* make sure we have sufficient command to parse */
	if (!va_base || cmd_size < (2 * CMDQ_INST_SIZE)) {
		dev_err(dev, "[%s][CMD] doesn't have sufficient commands\n",
			tag);
		return false;
	}

	/* make sure EOC enable IRQ */
	if ((va_base[num_cmd - 4] & 0x1) != 1) {
		dev_err(dev, "[%s][CMD] doesn't enable IRQ (%08x:%08x)\n",
			tag, va_base[num_cmd - 4], va_base[num_cmd - 3]);
		return false;
	}

	/* make sure the command is ended by EOC + JUMP */
	if ((va_base[num_cmd - 3] >> CMDQ_OP_CODE_SHIFT) != CMDQ_CODE_EOC ||
	    (va_base[num_cmd - 1] >> CMDQ_OP_CODE_SHIFT) != CMDQ_CODE_JUMP) {
		dev_err(dev,
			"[%s][CMD] doesn't end in EOC+JUMP (%08x:%08x, %08x:%08x)\n",
			tag, va_base[num_cmd - 4], va_base[num_cmd - 3],
			va_base[num_cmd - 2], va_base[num_cmd - 1]);
		return false;
	}

	return true;
}

static bool cmdq_core_verfiy_desc_command_end(struct cmdq_command *command)
{
	struct device *dev;
	u32 num_cmd;
	bool valid;

	dev = command->cqctx->dev;
	num_cmd = command->size / sizeof(u32);
	valid = cmdq_core_verify_command_end(dev, command->base,
					     command->size, num_cmd,
					     "DESC");

	if (!valid)
		dev_err(dev, "invalid command 0x%p\n", command);

	return valid;
}

static bool cmdq_core_verfiy_task_command_end(const struct cmdq_task *task)
{
	struct device *dev;
	bool valid;

	dev = task->cqctx->dev;
	valid = cmdq_core_verify_command_end(dev, task->va_base,
					     task->command_size, task->num_cmd,
					     "TASK");

	if (!valid)
		dev_err(dev, "invalid task 0x%p\n", task);

	return valid;
}

static void cmdq_core_fill_task_record(struct cmdq_record *cqr,
				       const struct cmdq_task *task,
				       struct cmdq_thread *thread)
{
	u32 begin, end;

	if (cqr && task) {
		cqr->user = task->caller_pid;
		cqr->thread = thread->id;
		cqr->reorder = task->reorder;
		cqr->engine_flag = task->engine_flag;

		if (!task->profile_data) {
			cqr->write_time_ns = 0;
		} else {
			/* command exec time, each count is 76ns */
			u32 *addr = (u32 *)task->profile_data;

			begin = readl(addr);
			end = readl(addr + 1);
			cqr->write_time_ns = (end - begin) * 76;
			cqr->write_time_ns_begin = (begin) * 76;
			cqr->write_time_ns_end = (end) * 76;
		}

		/* record time */
		cqr->submit = task->submit;
		cqr->trigger = task->trigger;
		cqr->got_irq = task->got_irq;
		cqr->begin_wait = task->begin_wait;
		cqr->waked_up = task->waked_up;
#ifdef CMDQ_CORE_PROFILE_WAKE_UP
		cqr->send_wake_up = task->send_wake_up;
		cqr->receive_wake_up = task->receive_wake_up;
#endif
	}
}

/* need thread because sometimes task doesn't insert into task successfully */
static void cmdq_core_track_task_record(struct cmdq_task *task,
					struct cmdq_thread *thread)
{
	struct cmdq_record *cqr;
	unsigned long flags;
	unsigned long long done;
	struct cmdq *cqctx = task->cqctx;

	done = sched_clock();

	spin_lock_irqsave(&cqctx->record_lock, flags);

	cqr = &cqctx->record[cqctx->last_id];
	cmdq_core_fill_task_record(cqr, task, thread);
	cqr->done = done;

	/* only record unacceptable running time */
	if (cqr->done - cqr->submit < CMDQ_CORE_RECORD_MIN_TIME) {
		spin_unlock_irqrestore(&cqctx->record_lock, flags);
		return;
	}

	cqctx->last_id++;
	if (cqctx->last_id >= CMDQ_MAX_RECORD_COUNT)
		cqctx->last_id = 0;

	cqctx->rec_num++;
	if (cqctx->rec_num >= CMDQ_MAX_RECORD_COUNT)
		cqctx->rec_num = CMDQ_MAX_RECORD_COUNT;

	spin_unlock_irqrestore(&cqctx->record_lock, flags);
}

static void
cmdq_core_copy_error_task_instruction(struct cmdq_error_task_item *err_task,
				      const struct cmdq_task *task)
{
	int i;

	err_task->task = task;
	err_task->command_size = task->command_size;
	err_task->trigger = task->trigger;
	if (err_task->va_base)
		return;

	err_task->va_base = kmalloc(task->command_size, GFP_KERNEL);
	if (!err_task->va_base)
		return;

	memset(err_task->va_base, 0, task->command_size);

	for (i = 0; i < (task->command_size) / 4; i++)
		err_task->va_base[i] = task->va_base[i];
}

static void cmdq_core_attach_error_task(const struct cmdq_task *task)
{
	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;

	/* register error record */
	if (cqctx->err_num < CMDQ_MAX_ERROR_COUNT) {
		struct cmdq_error *err =
			 &cqctx->error[cqctx->err_num];

		cmdq_core_fill_task_record(&err->error_rec, task,
					   task->thread);
		err->ts_nsec = local_clock();
	}

	dev_err(dev, "task error - error:%d task:0x%p\n", cqctx->err_num, task);
	cmdq_core_dump_error_task(task);

	cqctx->err_num++;
}

static void cmdq_core_parse_error(struct cmdq_task *task,
				  const char **module_name, int *flag,
				  u32 *inst_a, u32 *inst_b)
{
	int irq_flag = task->irq_flag;
	u32 insts[2] = { 0 };
	const char *module;

	/*
	 * other cases, use instruction to judge
	 * because engine flag are not sufficient
	 */
	if (cmdq_task_get_pc_and_inst(task, insts)) {
		u32 op, arg_a, arg_b;
		u32 addr;

		op = insts[1] >> CMDQ_OP_CODE_SHIFT;
		arg_a = insts[1] & CMDQ_ARG_A_MASK;
		arg_b = insts[0];

		switch (op) {
		case CMDQ_CODE_POLL:
		case CMDQ_CODE_WRITE:
			addr = cmdq_core_subsys_to_reg_addr(arg_a);
			module = cmdq_core_parse_module_from_reg_addr(addr);
			break;
		case CMDQ_CODE_WFE:
			/* arg_a is the event id */
			module = cmdq_event_get_module((enum cmdq_event)arg_a);
			break;
		case CMDQ_CODE_READ:
		case CMDQ_CODE_MOVE:
		case CMDQ_CODE_JUMP:
		case CMDQ_CODE_EOC:
		default:
			module = "CMDQ";
			break;
		}
	} else {
		module = "CMDQ";
	}

	/* fill output parameter */
	*module_name = module;
	*flag = irq_flag;
	*inst_a = insts[1];
	*inst_b = insts[0];
}

static void cmdq_thread_insert_task_by_cookie(struct cmdq_thread *thread,
					      struct cmdq_task *task,
					      int cookie)
{
	thread->wait_cookie = cookie;
	thread->next_cookie = cookie + 1;
	if (thread->next_cookie > CMDQ_MAX_COOKIE_VALUE)
		thread->next_cookie = 0;

	/* first task, so set to 1 */
	thread->task_count = 1;

	thread->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD] = task;
}

static int cmdq_thread_remove_task_by_index(struct cmdq_thread *thread,
					    int index,
					    enum cmdq_task_state new_state)
{
	struct cmdq_task *task;
	struct device *dev;

	task = thread->cur_task[index];
	if (!task) {
		pr_err("%s: remove fail, task:%d on thread:0x%p is NULL\n",
		       __func__, index, thread);
		return -EINVAL;
	}
	dev = task->cqctx->dev;

	/*
	 * note timing to switch a task to done_status(_ERROR, _KILLED, _DONE)
	 * is aligned with thread's taskcount change
	 * check task status to prevent double clean-up thread's taskcount
	 */
	if (task->task_state != TASK_STATE_BUSY) {
		dev_err(dev, "remove task failed\n");
		dev_err(dev, "state:%d. thread:%d, task:%d, new_state:%d\n",
			task->task_state, thread->id, index, new_state);
		return -EINVAL;
	}

	if (thread->task_count == 0) {
		dev_err(dev, "no task to remove\n");
		dev_err(dev, "thread:%d, index:%d\n", thread->id, index);
		return -EINVAL;
	}

	CMDQ_MSG("remove task, slot[%d], target state: %d\n",
		 index, new_state);

	task->task_state = new_state;
	thread->cur_task[index] = NULL;
	thread->task_count--;

	return 0;
}

static int cmdq_thread_force_remove_task(struct cmdq_task *task)
{
	struct cmdq *cqctx = task->cqctx;
	struct cmdq_thread *thread = task->thread;
	int status;
	int cookie;
	struct cmdq_task *exec_task;

	status = cmdq_thread_suspend(cqctx, thread);

	cmdq_thread_writel(thread, CMDQ_THR_NO_TIMEOUT,
			   CMDQ_THR_INST_CYCLES_OFFSET);

	/* The cookie of the task currently being processed */
	cookie = cmdq_thread_get_cookie(thread) + 1;

	exec_task = thread->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD];
	if (exec_task == task) {
		dma_addr_t eoc_pa = task->mva_base + task->command_size - 16;

		/* The task is executed now, set the PC to EOC for bypass */
		cmdq_thread_writel(thread, eoc_pa, CMDQ_THR_CURR_ADDR_OFFSET);

		thread->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD] = NULL;
		task->task_state = TASK_STATE_KILLED;
	} else {
		int i, j;
		u32 *task_base, *exec_task_base;

		j = thread->task_count;
		for (i = cookie; j > 0; j--, i++) {
			i %= CMDQ_MAX_TASK_IN_THREAD;

			exec_task = thread->cur_task[i];
			if (!exec_task)
				continue;

			task_base = task->va_base;
			exec_task_base = exec_task->va_base;
			if ((exec_task_base[exec_task->num_cmd - 1] ==
			     CMDQ_JUMP_BY_OFFSET) &&
			    (exec_task_base[exec_task->num_cmd - 2] ==
			     CMDQ_JUMP_TO_BEGIN)) {
				/* reached the last task */
				break;
			}

			if (exec_task_base[exec_task->num_cmd - 2] ==
			    task->mva_base) {
				/* fake EOC command */
				exec_task_base[exec_task->num_cmd - 2] =
					CMDQ_EOC_IRQ_EN;
				exec_task_base[exec_task->num_cmd - 1] =
					CMDQ_CODE_EOC << CMDQ_OP_CODE_SHIFT;

				/* bypass the task */
				exec_task_base[exec_task->num_cmd] =
					task_base[task->num_cmd - 2];
				exec_task_base[exec_task->num_cmd + 1] =
					task_base[task->num_cmd - 1];

				i = (i + 1) % CMDQ_MAX_TASK_IN_THREAD;

				thread->cur_task[i] = NULL;
				task->task_state = TASK_STATE_KILLED;
				status = 0;
				break;
			}
		}
	}

	return status;
}

static struct cmdq_task *cmdq_thread_search_task_by_pc(
		const struct cmdq_thread *thread, u32 pc)
{
	struct cmdq_task *task;
	int i;

	for (i = 0; i < CMDQ_MAX_TASK_IN_THREAD; i++) {
		task = thread->cur_task[i];
		if (task &&
		    pc >= task->mva_base &&
		    pc <= task->mva_base + task->command_size)
			break;
	}

	return task;
}

static int cmdq_core_wait_task_done_with_timeout_impl(struct cmdq_task *task,
						      int tid)
{
	int wait_q;
	unsigned long flags;
	int retry;
	struct cmdq_error_task_item *err_task_item;
	const unsigned long out = msecs_to_jiffies(CMDQ_PREDUMP_TIMEOUT_MS);
	struct cmdq *cqctx = task->cqctx;
	void __iomem *gce_base_va = cqctx->base_va;

	/*
	 * timeout wait & make sure this task is finished.
	 * task->task_state flag is updated in IRQ handlers
	 * (cmdq_core_handle_done)
	 */
	retry = 0;
	wait_q = wait_event_timeout(cqctx->wait_queue[tid],
				    (task->task_state != TASK_STATE_BUSY &&
				     task->task_state != TASK_STATE_WAITING),
				    out);

	/* if SW-timeout, pre-dump hang instructions */
	while (!wait_q && retry < CMDQ_PREDUMP_RETRY_COUNT) {
		CMDQ_LOG("==========[CMDQ] timeout predump(%d) task[0x%p], trigger[%lld]==========\n",
			 retry, task, task->trigger);

		if (!retry) {
			struct cmdq_error_task *err_task = &cqctx->error_task;

			/* dump task instructions */
			CMDQ_LOG("------------task[0x%p] trigger[%lld] dump begin------------\n",
				 task, task->trigger);
			cmdq_core_dump_instructions((u64 *)(task->va_base),
						    task->command_size,
						    LOG_LEVEL_LOG);
			CMDQ_LOG("------------task[0x%p] trigger[%lld] dump finish------------\n",
				 task, task->trigger);
			if (err_task->err_task_count < CMDQ_MAX_ERROR_COUNT) {
				/* copy error task to error task buffer */
				err_task_item = &err_task->error_task_buffer
						[cqctx->err_num];
				cmdq_core_copy_error_task_instruction
					(err_task_item, task);
				err_task->err_task_count++;
			}
		}

		++retry;

		spin_lock_irqsave(&cqctx->exec_lock, flags);
		cmdq_core_dump_status(gce_base_va, "INFO");
		cmdq_core_dump_pc(task, "INFO");
		spin_unlock_irqrestore(&cqctx->exec_lock, flags);

		/* wait again */
		wait_q = wait_event_timeout
				(cqctx->wait_queue[tid],
				 (task->task_state != TASK_STATE_BUSY &&
				  task->task_state != TASK_STATE_WAITING),
				 out);
	}

#ifdef CMDQ_CORE_PROFILE_WAKE_UP
	task->receive_wake_up = sched_clock();
#endif

	return wait_q;
}

/*
 * Re-fetch thread's command buffer
 * Use Case:
 *     If SW modifies command buffer content after SW configed commands to GCE,
 *     SW should notify GCE to re-fetch commands in order to
 *     prevent inconsistent command buffer content between DRAM and GCE's SRAM.
 */
static void cmdq_core_invalidate_hw_fetched_buffer(struct cmdq *cqctx,
						   struct cmdq_thread *thread)
{
	u32 pc;

	/*
	 * Setting HW thread PC will invoke that
	 * GCE (CMDQ HW) gives up fetched command buffer,
	 * and fetch command from DRAM to GCE's SRAM again.
	 */
	pc = cmdq_thread_readl(thread, CMDQ_THR_CURR_ADDR_OFFSET);
	cmdq_thread_writel(thread, pc, CMDQ_THR_CURR_ADDR_OFFSET);
}

static int cmdq_task_insert_into_thread(struct cmdq_task *task, int loop)
{
	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;
	struct cmdq_thread *thread = task->thread;
	struct cmdq_task *prev_task;
	int index, prev;
	u32 *prev_task_base;

	/* find previous task and then link this task behind it */

	index = thread->next_cookie % CMDQ_MAX_TASK_IN_THREAD;
	prev = (index + CMDQ_MAX_TASK_IN_THREAD - 1) % CMDQ_MAX_TASK_IN_THREAD;

	prev_task = thread->cur_task[prev];

	/* maybe the job is killed, search a new one */
	for (; !prev_task && loop > 1; loop--) {
		dev_err(dev,
			"prev_task is NULL, prev:%d, loop:%d, index:%d\n",
			prev, loop, index);

		prev--;
		if (prev < 0)
			prev = CMDQ_MAX_TASK_IN_THREAD - 1;

		prev_task = thread->cur_task[prev];
	}

	if (!prev_task) {
		dev_err(dev,
			"invalid prev_task index:%d, loop:%d\n",
			index, loop);
		return -EFAULT;
	}

	CMDQ_MSG("insert task(0x%p) into thread(%d) order(%d)\n",
		 task, thread->id, index);

	/* insert this task */
	thread->cur_task[index] = task;
	/* let previous task jump to this new task */
	prev_task_base = prev_task->va_base;
	prev_task_base[prev_task->num_cmd - 1] = CMDQ_JUMP_BY_PA;
	prev_task_base[prev_task->num_cmd - 2] = task->mva_base;

	/* re-fetch command buffer again. */
	cmdq_core_invalidate_hw_fetched_buffer(cqctx, thread);

	return 0;
}

static int cmdq_task_exec_async_impl(struct cmdq_task *task,
				     struct cmdq_thread *thread)
{
	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;
	int status;
	unsigned long flags;
	int loop;
	int minimum;
	int cookie;
	char long_msg[CMDQ_LONGSTRING_MAX];
	u32 msg_offset;
	int msg_max_size;

	long_msg[0] = '\0';
	msg_offset = 0;
	msg_max_size = CMDQ_LONGSTRING_MAX;
	cmdq_core_long_string(false, long_msg, &msg_offset, &msg_max_size,
			      "-->EXEC: task 0x%p on thread %d begin, VABase: 0x%p, mva_base: 0x%p,",
			      task, thread->id, task->va_base, &task->mva_base);
	cmdq_core_long_string(false, long_msg, &msg_offset, &msg_max_size,
			      " Size: %d, buf_size: %d, flag:0x%llx\n",
			      task->command_size, task->buf_size,
			      task->engine_flag);
	if (msg_offset > 0)
		CMDQ_MSG("%s", long_msg);

	status = 0;
	task->trigger = sched_clock();

	spin_lock_irqsave(&cqctx->exec_lock, flags);

	/* update task's thread info */
	task->thread = thread;
	task->irq_flag = 0;
	task->task_state = TASK_STATE_BUSY;

	if (thread->task_count <= 0) {
		CMDQ_MSG("EXEC: new HW thread(%d)\n", thread->id);
		if (cmdq_thread_reset(cqctx, thread) < 0) {
			spin_unlock_irqrestore(&cqctx->exec_lock, flags);
			return -EFAULT;
		}

		cmdq_thread_writel(thread, CMDQ_THR_NO_TIMEOUT,
				   CMDQ_THR_INST_CYCLES_OFFSET);

		CMDQ_MSG("EXEC: set HW thread(%d) pc:0x%p\n",
			 thread->id, &task->mva_base);
		cmdq_thread_writel(thread, task->mva_base,
				   CMDQ_THR_CURR_ADDR_OFFSET);
		cmdq_thread_writel(thread, task->mva_base + task->command_size,
				   CMDQ_THR_END_ADDR_OFFSET);
		cmdq_thread_writel(thread, CMDQ_THR_PRIORITY,
				   CMDQ_THR_CFG_OFFSET);
		cmdq_thread_writel(thread, CMDQ_THR_IRQ_EN,
				   CMDQ_THR_IRQ_ENABLE_OFFSET);

		minimum = cmdq_thread_get_cookie(thread);
		cmdq_thread_insert_task_by_cookie(
				thread, task, (minimum + 1));

		/* verify that we don't corrupt EOC + JUMP pattern */
		cmdq_core_verfiy_task_command_end(task);

		/* enable HW thread */
		CMDQ_MSG("enable HW thread(%d)\n", thread->id);
		cmdq_thread_writel(thread, CMDQ_THR_ENABLED,
				   CMDQ_THR_ENABLE_TASK_OFFSET);
	} else {
		unsigned long curr_pa, end_pa;

		CMDQ_MSG("EXEC: reuse HW thread(%d), task_count:%d\n",
			 thread->id, thread->task_count);

		status = cmdq_thread_suspend(cqctx, thread);
		if (status < 0) {
			spin_unlock_irqrestore(&cqctx->exec_lock, flags);
			return status;
		}

		cmdq_thread_writel(thread, CMDQ_THR_NO_TIMEOUT,
				   CMDQ_THR_INST_CYCLES_OFFSET);

		cookie = thread->next_cookie;

		/*
		 * Boundary case tested: EOC have been executed,
		 *                       but JUMP is not executed
		 * Thread PC: 0x9edc0dd8, End: 0x9edc0de0,
		 * Curr Cookie: 1, Next Cookie: 2
		 * PC = END - 8, EOC is executed
		 * PC = END - 0, All CMDs are executed
		 */

		curr_pa = cmdq_thread_readl(thread, CMDQ_THR_CURR_ADDR_OFFSET);
		end_pa = cmdq_thread_readl(thread, CMDQ_THR_END_ADDR_OFFSET);
		if ((curr_pa == end_pa - 8) || (curr_pa == end_pa - 0)) {
			long_msg[0] = '\0';
			msg_offset = 0;
			msg_max_size = CMDQ_LONGSTRING_MAX;
			cmdq_core_long_string(true, long_msg,
					      &msg_offset, &msg_max_size,
					      "EXEC: Set HW thread(%d) pc from 0x%08x(end:0x%08x) to 0x%p,",
					      thread->id, curr_pa, end_pa,
					      &task->mva_base);
			cmdq_core_long_string(true, long_msg,
					      &msg_offset, &msg_max_size,
					      " oriNextCookie:%d, oriTaskCount:%d\n",
					      cookie, thread->task_count);
			if (msg_offset > 0)
				CMDQ_LOG("%s", long_msg);

			/* set to task directly */
			cmdq_thread_writel(thread, task->mva_base,
					   CMDQ_THR_CURR_ADDR_OFFSET);
			cmdq_thread_writel(thread,
					   task->mva_base + task->command_size,
					   CMDQ_THR_END_ADDR_OFFSET);
			thread->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD] = task;
			thread->task_count++;
		} else {
			CMDQ_MSG("Connect new task's MVA to previous one\n");

			/* Current task that shuld be processed */
			minimum = cmdq_thread_get_cookie(thread) + 1;
			if (minimum > CMDQ_MAX_COOKIE_VALUE)
				minimum = 0;

			/* Calculate loop count to adjust the tasks' order */
			if (minimum <= cookie)
				loop = cookie - minimum;
			else
				/* Counter wrapped */
				loop = (CMDQ_MAX_COOKIE_VALUE - minimum + 1) +
				       cookie;

			CMDQ_MSG("Reorder task in range [%d, %d] with count %d\n",
				 minimum, cookie, loop);

			/*
			 * .note thread->task_count--
			 *       when remove task from thread in ISR
			 * .In mutlple SW clients or async case,
			 *  clients may continue submit tasks
			 *  with overlap engines
			 *  it's okey 0 = abs(thread->next_cookie, THR_CNT+1) when
			 *      .submit task_1, trigger GCE
			 *      .submit task_2:
			 *          .GCE exec task1 done
			 *          .task_2 lock exec lock
			 *                  when insert task to thread
			 *          .task 1's IRQ
			 */

			if (loop < 0) {
				cmdq_core_dump_task_in_thread(cqctx,
							      thread,
							      true,
							      true,
							      false);

				long_msg[0] = '\0';
				msg_offset = 0;
				msg_max_size = CMDQ_LONGSTRING_MAX;
				cmdq_core_long_string
					(true, long_msg,
					 &msg_offset, &msg_max_size,
					 "Invalid task count(%d) in thread %d for reorder,",
					 loop, thread->id);
				cmdq_core_long_string
					(true, long_msg,
					 &msg_offset, &msg_max_size,
					 " next_cookie:%d, next_cookieHW:%d, task:0x%p\n",
					 thread->next_cookie, minimum, task);
				if (msg_offset > 0)
					dev_err(dev, "%s", long_msg);

				spin_unlock_irqrestore(&cqctx->exec_lock,
						       flags);
				return -EFAULT;
			}

			if (loop > CMDQ_MAX_TASK_IN_THREAD) {
				CMDQ_LOG("loop = %d, execeed max task in thread",
					 loop);
				loop %= CMDQ_MAX_TASK_IN_THREAD;
			}
			CMDQ_MSG("Reorder %d tasks for performance begin\n",
				 loop);

			status = cmdq_task_insert_into_thread(task, loop);
			if (status < 0) {
				spin_unlock_irqrestore(
						&cqctx->exec_lock, flags);
				dev_err(dev,
					"invalid task state for reorder.\n");
				return status;
			}

			smp_mb(); /* modify jump before enable thread */

			cmdq_thread_writel(thread,
					   task->mva_base + task->command_size,
					   CMDQ_THR_END_ADDR_OFFSET);
			thread->task_count++;
		}

		thread->next_cookie++;
		if (thread->next_cookie > CMDQ_MAX_COOKIE_VALUE)
			thread->next_cookie = 0;

		/* verify that we don't corrupt EOC + JUMP pattern */
		cmdq_core_verfiy_task_command_end(task);

		/* resume HW thread */
		cmdq_thread_resume(thread);
	}

	spin_unlock_irqrestore(&cqctx->exec_lock, flags);

	CMDQ_MSG("<--EXEC: status: %d\n", status);

	return status;
}

static void cmdq_core_handle_error(struct cmdq *cqctx,
				   struct cmdq_thread *thread, int value,
				   unsigned long long *got_irq)
{
	struct device *dev = cqctx->dev;
	struct cmdq_task *task;
	int cookie;
	int count;
	int inner;
	int status;
	u32 curr_pa, end_pa;

	curr_pa = cmdq_thread_readl(thread, CMDQ_THR_CURR_ADDR_OFFSET);
	end_pa = cmdq_thread_readl(thread, CMDQ_THR_END_ADDR_OFFSET);

	dev_err(dev, "IRQ: error thread=%d, flag=0x%x\n", thread->id, value);
	dev_err(dev, "IRQ: Thread PC: 0x%08x, End PC:0x%08x\n",
		curr_pa, end_pa);

	cookie = cmdq_thread_get_cookie(thread);

	/*
	 * we assume error happens BEFORE EOC
	 * because it wouldn't be error if this interrupt is issue by EOC.
	 * so we should inc by 1 to locate "current" task
	 */
	cookie++;

	/* set the issued task to error state */
	cmdq_core_dump_task_in_thread(cqctx, thread, true, true, true);
	if (thread->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD]) {
		task = thread->cur_task[cookie % CMDQ_MAX_TASK_IN_THREAD];
		task->got_irq = *got_irq;
		task->irq_flag = value;
		cmdq_core_attach_error_task(task);
		cmdq_thread_remove_task_by_index(
				thread, cookie % CMDQ_MAX_TASK_IN_THREAD,
				TASK_STATE_ERROR);
	} else {
		dev_err(dev,
			"IRQ: can not find task in %s, pc:0x%08x, end_pc:0x%08x\n",
			__func__, curr_pa, end_pa);
		if (thread->task_count <= 0) {
			/*
			 * suspend HW thread first,
			 * so that we work in a consistent state
			 * outer function should acquire spinlock:
			 *   cqctx->exec_lock
			 */
			status = cmdq_thread_suspend(cqctx, thread);
			if (status < 0)
				dev_err(dev, "IRQ: suspend HW thread failed!");

			cmdq_thread_disable(cqctx, thread);
			dev_err(dev,
				"IRQ: there is no task for thread (%d) %s\n",
				thread->id, __func__);
		}
	}

	/* set the remain tasks to done state */
	if (thread->wait_cookie <= cookie) {
		count = cookie - thread->wait_cookie + 1;
	} else if ((cookie + 1) % CMDQ_MAX_COOKIE_VALUE ==
			thread->wait_cookie) {
		count = 0;
		CMDQ_MSG("IRQ: duplicated cookie: wait cookie:%d, hw cookie:%d",
			 thread->wait_cookie, cookie);
	} else {
		/* counter wrapped */
		count = (CMDQ_MAX_COOKIE_VALUE - thread->wait_cookie + 1) +
			(cookie + 1);
		dev_err(dev,
			"IRQ: counter wrapped: wait cookie:%d, hw cookie:%d, count=%d",
			thread->wait_cookie, cookie, count);
	}

	for (inner = (thread->wait_cookie % CMDQ_MAX_TASK_IN_THREAD); count > 0;
	     count--, inner++) {
		if (inner >= CMDQ_MAX_TASK_IN_THREAD)
			inner = 0;

		if (thread->cur_task[inner]) {
			task = thread->cur_task[inner];
			task->got_irq = *got_irq;
			task->irq_flag = 0;	/* don't know irq flag */
			/* still call isr_cb to prevent lock */
			if (task->cb.isr_cb)
				task->cb.isr_cb(task->cb.isr_data);
			cmdq_thread_remove_task_by_index(
					thread, inner, TASK_STATE_DONE);
		}
	}

	thread->wait_cookie = cookie + 1;
	if (thread->wait_cookie > CMDQ_MAX_COOKIE_VALUE)
		thread->wait_cookie -= (CMDQ_MAX_COOKIE_VALUE + 1);
			/* min cookie value is 0 */

	wake_up(&cqctx->wait_queue[thread->id]);
}

static void cmdq_core_handle_done(struct cmdq *cqctx,
				  struct cmdq_thread *thread, int value,
				  unsigned long long *got_irq)
{
	struct device *dev = cqctx->dev;
	int cookie = cmdq_thread_get_cookie(thread);
	int count;
	int i;
	struct cmdq_task *task;

	CMDQ_MSG("Done: thread %d got cookie: %d\n", thread->id, cookie);

	if (thread->wait_cookie <= cookie) {
		count = cookie - thread->wait_cookie + 1;
	} else if ((cookie + 1) % CMDQ_MAX_COOKIE_VALUE ==
			thread->wait_cookie) {
		count = 0;
		CMDQ_MSG("IRQ: duplicated cookie: wait cookie:%d, hw cookie:%d",
			 thread->wait_cookie, cookie);
	} else {
		/* counter wrapped */
		count = (CMDQ_MAX_COOKIE_VALUE - thread->wait_cookie + 1) +
			(cookie + 1);
		dev_err(dev,
			"IRQ: counter wrapped: wait cookie:%d, hw cookie:%d, count=%d",
			thread->wait_cookie, cookie, count);
	}

	for (i = (thread->wait_cookie % CMDQ_MAX_TASK_IN_THREAD); count > 0;
	     count--, i++) {
		if (i >= CMDQ_MAX_TASK_IN_THREAD)
			i = 0;

		if (thread->cur_task[i]) {
			task = thread->cur_task[i];
			task->got_irq = *got_irq;
			task->irq_flag = value;
#ifdef CMDQ_CORE_PROFILE_WAKE_UP
			task->send_wake_up = sched_clock();
#endif
			if (task->cb.isr_cb)
				task->cb.isr_cb(task->cb.isr_data);
			cmdq_thread_remove_task_by_index(
					thread, i, TASK_STATE_DONE);
		}
	}

	thread->wait_cookie = cookie + 1;
	if (thread->wait_cookie > CMDQ_MAX_COOKIE_VALUE)
		thread->wait_cookie -= (CMDQ_MAX_COOKIE_VALUE + 1);
			/* min cookie value is 0 */

	wake_up(&cqctx->wait_queue[thread->id]);
}

static void cmdq_core_handle_irq(struct cmdq *cqctx, int tid)
{
	struct device *dev = cqctx->dev;
	struct cmdq_thread *thread = &cqctx->thread[tid];
	unsigned long flags = 0L;
	unsigned long long got_irq;
	int value;
	int enabled;
	int cookie;

	got_irq = sched_clock();

	/*
	 * normal execution, marks tasks done and remove from thread
	 * also, handle "loop CB fail" case
	 */
	spin_lock_irqsave(&cqctx->exec_lock, flags);

	/*
	 * it is possible for another CPU core
	 * to run "release task" right before we acquire the spin lock
	 * and thus reset / disable this HW thread
	 * so we check both the IRQ flag and the enable bit of this thread
	 */
	value = cmdq_thread_readl(thread, CMDQ_THR_IRQ_STATUS_OFFSET);
	if (!(value & CMDQ_THR_IRQ_MASK)) {
		dev_err(dev,
			"IRQ: thread %d got interrupt but IRQ flag is 0x%08x\n",
			thread->id, value);
		spin_unlock_irqrestore(&cqctx->exec_lock, flags);
		return;
	}

	enabled = cmdq_thread_readl(thread, CMDQ_THR_ENABLE_TASK_OFFSET);
	if (!(enabled & CMDQ_THR_ENABLED)) {
		dev_err(dev,
			"IRQ: thread %d got interrupt already disabled 0x%08x\n",
			thread->id, enabled);
		spin_unlock_irqrestore(&cqctx->exec_lock, flags);
		return;
	}

	/* read HW cookie here for printing message */
	cookie = cmdq_thread_get_cookie(thread);

	/*
	 * Move the reset IRQ before read HW cookie
	 * to prevent race condition and save the cost of suspend
	 */
	cmdq_thread_writel(thread, ~value, CMDQ_THR_IRQ_STATUS_OFFSET);

	CMDQ_MSG("IRQ: thread %d got interrupt, after reset, and IRQ flag is 0x%08x, cookie: %d\n",
		 tid, value, cookie);

	if (value & CMDQ_THR_IRQ_ERROR)
		cmdq_core_handle_error(cqctx, thread, value, &got_irq);
	else if (value & CMDQ_THR_IRQ_DONE)
		cmdq_core_handle_done(cqctx, thread, value, &got_irq);

	spin_unlock_irqrestore(&cqctx->exec_lock, flags);
}

static int cmdq_core_resumed_notifier(struct cmdq *cqctx)
{
	unsigned long flags = 0L;

	CMDQ_MSG("[RESUME] %s\n", __func__);

	cmdq_event_reset(cqctx);

	spin_lock_irqsave(&cqctx->thread_lock, flags);

	CMDQ_MSG("[RESUME] thread_usage=%d\n",
		 atomic_read(&cqctx->thread_usage));

	cqctx->suspended = false;

	/*
	 * during suspending, there may be queued tasks.
	 * we should process them if any.
	 */
	queue_work(cqctx->task_consume_wq,
		   &cqctx->task_consume_wait_queue_item);

	spin_unlock_irqrestore(&cqctx->thread_lock, flags);

	return 0;
}

static int cmdq_task_exec_async(struct cmdq_task *task,
				struct cmdq_thread *thread)
{
	struct device *dev = task->cqctx->dev;
	int status;

	if (!cmdq_core_verfiy_task_command_end(task))
		return -EFAULT;

	status = cmdq_task_exec_async_impl(task, thread);
	if (status >= 0)
		return status;

	if ((task->task_state == TASK_STATE_KILLED) ||
	    (task->task_state == TASK_STATE_ERROR)) {
		dev_err(dev, "cmdq_task_exec_async_impl fail\n");
		return -EFAULT;
	}

	return 0;
}

int cmdq_core_get_time_in_ms(unsigned long long start, unsigned long long end)
{
	unsigned long long _duration = end - start;

	do_div(_duration, 1000000);
	return (int)_duration;
}

static void cmdq_core_consume_waiting_list(struct work_struct *work)
{
	struct list_head *p, *n = NULL;
	bool thread_acquired;
	unsigned long long consume_time;
	int waiting_time_ms;
	bool need_log;
	char long_msg[CMDQ_LONGSTRING_MAX];
	u32 msg_offset;
	int msg_max_size;
	bool need_print_log;
	struct cmdq *cqctx = container_of(work, struct cmdq,
					  task_consume_wait_queue_item);
	struct device *dev = cqctx->dev;

	/*
	 * when we're suspending,
	 * do not execute any tasks. delay & hold them.
	 */
	if (cqctx->suspended)
		return;

	consume_time = sched_clock();

	mutex_lock(&cqctx->task_mutex);

	thread_acquired = false;

	/* scan and remove (if executed) waiting tasks */
	list_for_each_safe(p, n, &cqctx->task_wait_list) {
		struct cmdq_task *task;
		struct cmdq_thread *thread = NULL;
		int status;

		task = list_entry(p, struct cmdq_task, list_entry);

		long_msg[0] = '\0';
		msg_offset = 0;
		msg_max_size = CMDQ_LONGSTRING_MAX;
		need_print_log = cmdq_core_should_print_msg(LOG_LEVEL_MSG);
		cmdq_core_long_string(need_print_log, long_msg, &msg_offset,
				      &msg_max_size,
				      "-->THREAD: try acquire thread for task: 0x%p,",
				      task);
		cmdq_core_long_string(need_print_log, long_msg, &msg_offset,
				      &msg_max_size,
				      " flag: 0x%llx, begin\n",
				      task->engine_flag);
		if (msg_offset > 0)
			CMDQ_MSG("%s", long_msg);

		waiting_time_ms = cmdq_core_get_time_in_ms(
				task->submit, consume_time);
		need_log = waiting_time_ms >= CMDQ_PREDUMP_TIMEOUT_MS;
		/* acquire HW thread */
		thread = cmdq_thread_get(cqctx, task->engine_flag);
		if (!thread) {
			/* have to wait, remain in wait list */
			CMDQ_MSG("<--THREAD: acquire thread fail, need to wait\n");
			if (need_log) {
				/* task wait too long */
				long_msg[0] = '\0';
				msg_offset = 0;
				msg_max_size = CMDQ_LONGSTRING_MAX;
				need_print_log = cmdq_core_should_print_msg
							(LOG_LEVEL_ERR);
				cmdq_core_long_string(need_print_log,
						      long_msg,
						      &msg_offset,
						      &msg_max_size,
						      "acquire thread pre-dump for task: 0x%p,",
						      task);
				cmdq_core_long_string(need_print_log,
						      long_msg,
						      &msg_offset,
						      &msg_max_size,
						      " flag: 0x%llx,",
						      task->engine_flag);
				cmdq_core_long_string(need_print_log,
						      long_msg,
						      &msg_offset,
						      &msg_max_size,
						      " submit:%#llx, state=%d\n",
						      task->submit,
						      task->task_state);
				if (msg_offset > 0)
					CMDQ_MSG("%s", long_msg);
			}
			continue;
		}

		/* some task is ready to run */
		thread_acquired = true;

		/*
		 * start execution
		 * remove from wait list and put into active list
		 */
		list_move_tail(&task->list_entry,
			       &cqctx->task_active_list);

		CMDQ_MSG("<--THREAD: acquire thread w/flag: 0x%llx on thread(%d): 0x%p end\n",
			 task->engine_flag, thread->id, thread);

		/* run task on thread */
		status = cmdq_task_exec_async(task, thread);
		if (status < 0) {
			dev_err(dev, "%s fail, release task 0x%p\n",
				__func__, task);
			cmdq_core_track_task_record(task, thread);
			cmdq_thread_put(cqctx, thread);
			task->thread = NULL;
			cmdq_task_release_unlocked(task);
			task = NULL;
		}
	}

	if (thread_acquired) {
		/*
		 * notify some task's sw thread to change their waiting state.
		 * (if they have already called cmdq_task_wait_and_release())
		 */
		wake_up_all(&cqctx->thread_dispatch_queue);
	}

	mutex_unlock(&cqctx->task_mutex);
}

static int cmdq_core_submit_task_async(struct cmdq_command *command,
				       struct cmdq_task **task_out,
				       struct cmdq_task_cb *cb)
{
	struct cmdq *cqctx = command->cqctx;

	cmdq_core_verfiy_desc_command_end(command);

	if (cqctx->regular_count) {
		int i = cmdq_eng_get_thread(command->engine_flag);

		cqctx->task_count[i]++;
	}

	CMDQ_MSG("-->SUBMIT_ASYNC: cmd 0x%p begin\n", command->base);

	/* creates a new task and put into tail of waiting list */
	*task_out = cmdq_core_acquire_task(command, cb);

	if (!(*task_out))
		return -EFAULT;

	/*
	 * Consume the waiting list.
	 * This may or may not execute the task, depending on available threads.
	 */
	cmdq_core_consume_waiting_list(&cqctx->task_consume_wait_queue_item);

	CMDQ_MSG("<--SUBMIT_ASYNC: task: 0x%p end\n", command->base);
	return 0;
}

static int cmdq_core_release_task(struct cmdq_task *task)
{
	struct cmdq *cqctx = task->cqctx;
	struct cmdq_thread *thread = task->thread;
	unsigned long flags;
	int status;

	CMDQ_MSG("<--TASK: %s 0x%p begin\n", __func__, task);

	if (thread) {
		/* this task is being executed (or queueed) on a hw thread */

		/* get sw lock first to ensure atomic access hw */
		spin_lock_irqsave(&cqctx->exec_lock, flags);
		smp_mb();	/* make sure atomic access hw */

		status = cmdq_thread_force_remove_task(task);
		if (thread->task_count > 0)
			cmdq_thread_resume(thread);

		spin_unlock_irqrestore(&cqctx->exec_lock, flags);
		wake_up(&cqctx->wait_queue[thread->id]);
	}

	cmdq_core_track_task_record(task, thread);
	cmdq_thread_put(cqctx, thread);
	task->thread = NULL;
	cmdq_task_release_internal(task);

	CMDQ_MSG("-->TASK: %s 0x%p end\n", __func__, task);
	return 0;
}

struct cmdq_task_error_report {
	bool throw_err;
	const char *module;
	u32 inst_a;
	u32 inst_b;
	u32 irq_flag;
};

static int cmdq_task_handle_error_result(
		struct cmdq_task *task, int wait_q,
		struct cmdq_task_error_report *error_report)
{
	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;
	struct cmdq_thread *thread = task->thread;
	int status = 0;
	int i;
	bool is_err = false;
	struct cmdq_task *next_task;
	struct cmdq_task *prev_task;
	int cookie;
	unsigned long thread_pc;

	dev_err(dev,
		"task(0x%p) state is not TASK_STATE_DONE, but %d.\n",
		task, task->task_state);

	/*
	 * Oops, that task is not done.
	 * We have several possible error cases:
	 * 1. task still running (hang / timeout)
	 * 2. IRQ pending (done or error/timeout IRQ)
	 * 3. task's SW thread has been signaled (e.g. SIGKILL)
	 */

	/*
	 * suspend HW thread first,
	 * so that we work in a consistent state
	 */
	status = cmdq_thread_suspend(cqctx, thread);
	if (status < 0)
		error_report->throw_err = true;

	/* The cookie of the task currently being processed */
	cookie = cmdq_thread_get_cookie(thread) + 1;
	thread_pc = cmdq_thread_readl(thread, CMDQ_THR_CURR_ADDR_OFFSET);

	/* process any pending IRQ */
	error_report->irq_flag = cmdq_thread_readl(thread,
			CMDQ_THR_IRQ_STATUS_OFFSET);
	if (error_report->irq_flag & CMDQ_THR_IRQ_ERROR)
		cmdq_core_handle_error(cqctx, thread, error_report->irq_flag,
				       &task->waked_up);
	else if (error_report->irq_flag & CMDQ_THR_IRQ_DONE)
		cmdq_core_handle_done(cqctx, thread, error_report->irq_flag,
				      &task->waked_up);

	cmdq_thread_writel(thread, ~error_report->irq_flag,
			   CMDQ_THR_IRQ_STATUS_OFFSET);

	/* check if this task has finished after handling pending IRQ */
	if (task->task_state == TASK_STATE_DONE)
		return 0;

	/* Then decide we are SW timeout or SIGNALed (not an error) */
	if (!wait_q) {
		/* SW timeout and no IRQ received */
		is_err = true;

		/*
		 * if we reach here, we're in errornous state.
		 * print error log immediately.
		 */
		cmdq_core_attach_error_task(task);

		dev_err(dev, "SW timeout of task 0x%p on thread %d\n",
			task, thread->id);
		error_report->throw_err = true;
		cmdq_core_parse_error(task,
				      &error_report->module,
				      &error_report->irq_flag,
				      &error_report->inst_a,
				      &error_report->inst_b);
		status = -ETIMEDOUT;
	} else if (wait_q < 0) {
		/*
		 * Task is killed.
		 * Not an error, but still need to remove.
		 */
		is_err = false;

		if (wait_q == -ERESTARTSYS)
			dev_err(dev,
				"Task 0x%p KILLED by wait_q = -ERESTARTSYS\n",
				task);
		else if (wait_q == -EINTR)
			dev_err(dev,
				"Task 0x%p KILLED by wait_q = -EINTR\n",
				task);
		else
			dev_err(dev,
				"Task 0x%p KILLED by wait_q = %d\n",
				task, wait_q);

		status = wait_q;
	}

	if (task->task_state == TASK_STATE_BUSY) {
		/*
		 * if task_state is BUSY,
		 * this means we did not reach EOC,
		 * did not have error IRQ.
		 * - remove the task from thread.cur_task[]
		 * - and decrease thread.task_count
		 * NOTE: after this,
		 * the cur_task will not contain link to task anymore.
		 * and task should become TASK_STATE_ERROR
		 */

		/* we find our place in thread->cur_task[]. */
		for (i = 0; i < CMDQ_MAX_TASK_IN_THREAD; i++) {
			if (thread->cur_task[i] == task) {
				/* update task_count and cur_task[] */
				cmdq_thread_remove_task_by_index(
						thread, i, is_err ?
						TASK_STATE_ERROR :
						TASK_STATE_KILLED);
				break;
			}
		}
	}

	next_task = NULL;

	/* find task's jump destination or no next task */
	if (task->va_base[task->num_cmd - 1] == CMDQ_JUMP_BY_PA)
		next_task = cmdq_thread_search_task_by_pc(
				thread,
				task->va_base[task->num_cmd - 2]);
	else
		CMDQ_MSG("No next task: LAST instruction : (0x%08x, 0x%08x)\n",
			 task->va_base[task->num_cmd - 1],
			 task->va_base[task->num_cmd - 2]);

	/*
	 * Then, we try remove task from the chain of thread->cur_task.
	 * . if HW PC falls in task range
	 * . HW EXEC_CNT += 1
	 * . thread.wait_cookie += 1
	 * . set HW PC to next task head
	 * . if not, find previous task
	 *                (whose jump address is task->mva_base)
	 * . check if HW PC points is not at the EOC/JUMP end
	 * . change jump to fake EOC(no IRQ)
	 * . insert jump to next task head and increase cmd buffer size
	 * . if there is no next task, set HW End Address
	 */
	if (task->num_cmd && thread_pc >= task->mva_base &&
	    thread_pc <= (task->mva_base + task->command_size)) {
		if (next_task) {
			/* cookie already +1 */
			cmdq_thread_writel(thread, cookie,
					   CMDQ_THR_EXEC_CNT_OFFSET);
			thread->wait_cookie = cookie + 1;
			cmdq_thread_writel(thread, next_task->mva_base,
					   CMDQ_THR_CURR_ADDR_OFFSET);
			CMDQ_MSG("WAIT: resume task 0x%p from err\n",
				 next_task);
		}
	} else {
		prev_task = NULL;
		for (i = 0; i < CMDQ_MAX_TASK_IN_THREAD; i++) {
			u32 *prev_va, *curr_va;
			u32 prev_num, curr_num;

			prev_task = thread->cur_task[i];
			if (!prev_task)
				continue;

			prev_va = prev_task->va_base;
			prev_num = prev_task->num_cmd;
			if (!prev_num)
				continue;

			curr_va = task->va_base;
			curr_num = task->num_cmd;

			/* find which task JUMP into task */
			if (prev_va[prev_num - 2] == task->mva_base &&
			    prev_va[prev_num - 1] == CMDQ_JUMP_BY_PA) {
				/* Copy Jump instruction */
				prev_va[prev_num - 2] =
					curr_va[curr_num - 2];
				prev_va[prev_num - 1] =
					curr_va[curr_num - 1];

				if (next_task)
					cmdq_thread_reorder_task_array(
							thread, i);

				CMDQ_MSG("WAIT: modify jump to 0x%08x (prev:0x%p, task:0x%p)\n",
					 task->va_base[task->num_cmd-2],
					 prev_task, task);

				/*
				 * Give up fetched command,
				 * invoke CMDQ HW to re-fetch command.
				 */
				cmdq_core_invalidate_hw_fetched_buffer(
						cqctx, thread);

				break;
			}
		}
	}

	return status;
}

static int cmdq_task_wait_result(struct cmdq_task *task, int wait_q)
{
	struct cmdq *cqctx = task->cqctx;
	struct cmdq_thread *thread = task->thread;
	int status = 0;
	unsigned long flags;
	struct cmdq_task_error_report error_report = { 0 };

	/*
	 * Note that although we disable IRQ, HW continues to execute
	 * so it's possible to have pending IRQ
	 */
	spin_lock_irqsave(&cqctx->exec_lock, flags);

	if (task->task_state != TASK_STATE_DONE)
		status = cmdq_task_handle_error_result(
				task, wait_q, &error_report);

	if (thread->task_count <= 0)
		cmdq_thread_disable(cqctx, thread);
	else
		cmdq_thread_resume(thread);

	spin_unlock_irqrestore(&cqctx->exec_lock, flags);

	if (error_report.throw_err) {
		u32 op = error_report.inst_a >> CMDQ_OP_CODE_SHIFT;

		switch (op) {
		case CMDQ_CODE_WFE:
			dev_err(cqctx->dev,
				"%s in CMDQ IRQ:0x%02x, INST:(0x%08x, 0x%08x), OP:WAIT EVENT:%s\n",
				error_report.module, error_report.irq_flag,
				error_report.inst_a, error_report.inst_b,
				cmdq_event_get_name(error_report.inst_a &
						    CMDQ_ARG_A_MASK));
			break;
		default:
			dev_err(cqctx->dev,
				"%s in CMDQ IRQ:0x%02x, INST:(0x%08x, 0x%08x), OP:%s\n",
				error_report.module, error_report.irq_flag,
				error_report.inst_a, error_report.inst_b,
				cmdq_core_parse_op(op));
			break;
		}
	}

	return status;
}

static int cmdq_task_wait_done(struct cmdq_task *task)
{
	struct cmdq *cqctx = task->cqctx;
	struct device *dev = cqctx->dev;
	int wait_q;
	unsigned long timeout = msecs_to_jiffies(
			CMDQ_ACQUIRE_THREAD_TIMEOUT_MS);
	int status;

	/*
	 * wait for acquire thread
	 * (this is done by cmdq_core_consume_waiting_list);
	 */
	wait_q = wait_event_timeout(
			cqctx->thread_dispatch_queue,
			task->thread, timeout);

	if (!wait_q) {
		mutex_lock(&cqctx->task_mutex);

		/*
		 * it's possible that the task was just consumed now.
		 * so check again.
		 */
		if (!task->thread) {
			/*
			 * Task may have released,
			 * or starved to death.
			 */
			dev_err(dev,
				"task(0x%p) timeout with invalid thread\n",
				task);

			cmdq_core_dump_task(task);
			cmdq_core_dump_task_with_engine_flag(
					cqctx, task->engine_flag);

			/*
			 * remove from waiting list,
			 * so that it won't be consumed in the future
			 */
			list_del_init(&task->list_entry);

			mutex_unlock(&cqctx->task_mutex);
			return -EINVAL;
		}

		/* valid thread, so we keep going */
		mutex_unlock(&cqctx->task_mutex);
	}

	/* start to wait */
	task->begin_wait = sched_clock();
	CMDQ_MSG("-->WAIT: task 0x%p on thread %d timeout: %d(ms) begin\n",
		 task, task->thread->id,
		 jiffies_to_msecs(CMDQ_DEFAULT_TIMEOUT_MS));
	wait_q = cmdq_core_wait_task_done_with_timeout_impl(
			task, task->thread->id);

	/*
	 * wake up!
	 * so the maximum total waiting time would be
	 * CMDQ_PREDUMP_TIMEOUT_MS * CMDQ_PREDUMP_RETRY_COUNT
	 */
	task->waked_up = sched_clock();
	CMDQ_MSG("WAIT: task 0x%p waitq=%d state=%d\n",
		 task, wait_q, task->task_state);

	status = cmdq_task_wait_result(task, wait_q);

	CMDQ_MSG("<--WAIT: task 0x%p on thread %d end\n",
		 task, task->thread->id);

	return status;
}

static int cmdq_task_wait_and_release(struct cmdq_task *task)
{
	int status;

	if (!task) {
		pr_err("%s err ptr=0x%p\n", __func__, task);
		return -EFAULT;
	}

	if (task->task_state == TASK_STATE_IDLE) {
		pr_err("%s task=0x%p is IDLE\n", __func__, task);
		return -EFAULT;
	}

	/* wait for task finish */
	status = cmdq_task_wait_done(task);
	if (status < 0)
		return status;

	cmdq_core_track_task_record(task, task->thread);

	/* release */
	cmdq_thread_put(task->cqctx, task->thread);
	task->thread = NULL;
	cmdq_task_release_internal(task);

	return status;
}

static void cmdq_core_auto_release_work(struct work_struct *work_item)
{
	struct cmdq_task *task;
	int status;
	struct cmdq_task_cb cb;

	task = container_of(work_item, struct cmdq_task, auto_release_work);
	cb = task->cb;
	status = cmdq_task_wait_and_release(task);
	CMDQ_MSG("[Auto Release] released task=0x%p, statu=%d\n",
		 task, status);

	/* isr fail, so call isr_cb here to prevent lock */
	if (status && cb.isr_cb)
		cb.isr_cb(cb.isr_data);

	if (cb.done_cb) {
		CMDQ_MSG("[Auto Release] call user callback 0x%p with data 0x%p\n",
			 cb.done_cb, cb.done_data);
		cb.done_cb(cb.done_data);
	}
}

static int cmdq_core_auto_release_task(struct cmdq_task *task)
{
	struct cmdq *cqctx = task->cqctx;

	/*
	 * the work item is embeded in task already
	 * but we need to initialized it
	 */
	INIT_WORK(&task->auto_release_work, cmdq_core_auto_release_work);
	queue_work(cqctx->task_auto_release_wq, &task->auto_release_work);
	return 0;
}

static int cmdq_core_submit_task(struct cmdq_command *command)
{
	struct device *dev = command->cqctx->dev;
	int status;
	struct cmdq_task *task;

	CMDQ_MSG("-->SUBMIT: SYNC cmd 0x%p begin\n", command->base);
	status = cmdq_core_submit_task_async(command, &task, NULL);
	if (status < 0) {
		dev_err(dev, "cmdq_core_submit_task_async failed=%d\n", status);
		return status;
	}

	status = cmdq_task_wait_and_release(task);
	if (status < 0) {
		dev_err(dev, "task(0x%p) wait fail\n", task);
		return status;
	}

	CMDQ_MSG("<--SUBMIT: SYNC cmd 0x%p end\n", command->base);
	return 0;
}

static void cmdq_core_deinitialize(struct platform_device *pdev)
{
	struct cmdq *cqctx = platform_get_drvdata(pdev);
	struct list_head *p;
	int i;
	struct list_head *lists[] = {
		&cqctx->task_free_list,
		&cqctx->task_active_list,
		&cqctx->task_wait_list
	};
	struct cmdq_error_task *err_task;

	/*
	 * Directly destroy the auto release WQ
	 * since we're going to release tasks anyway.
	 */
	destroy_workqueue(cqctx->task_auto_release_wq);
	cqctx->task_auto_release_wq = NULL;

	destroy_workqueue(cqctx->task_consume_wq);
	cqctx->task_consume_wq = NULL;

	err_task = &cqctx->error_task;
	for (i = 0; i < CMDQ_MAX_ERROR_COUNT; i++)
		kfree(err_task->error_task_buffer[i].va_base);
	err_task->err_task_count = 0;

	/* release all tasks in both list */
	for (i = 0; i < ARRAY_SIZE(lists); i++) {
		list_for_each(p, lists[i]) {
			struct cmdq_task *task;

			mutex_lock(&cqctx->task_mutex);

			task = list_entry(p, struct cmdq_task, list_entry);

			/* free allocated DMA buffer */
			cmdq_task_free_command_buffer(task);
			kmem_cache_free(cqctx->task_cache, task);
			list_del(p);

			mutex_unlock(&cqctx->task_mutex);
		}
	}

	kmem_cache_destroy(cqctx->task_cache);
	cqctx->task_cache = NULL;

	/* release command buffer pool */
	cmdq_cmd_buf_pool_uninit(cqctx);

	destroy_workqueue(cqctx->print_log_struct.cmdq_print_wq);
	cqctx->print_log_struct.cmdq_print_wq = NULL;
}

bool cmdq_core_clock_is_on(struct cmdq *cqctx)
{
	if (__clk_get_enable_count(cqctx->clock) > 0)
		return 1;
	else
		return 0;
}

static irqreturn_t cmdq_irq_handler(int irq, void *dev)
{
	struct cmdq *cqctx = dev;
	int i;
	u32 irq_status;
	bool handled = false;

	irq_status = readl(cqctx->base_va + CMDQ_CURR_IRQ_STATUS_OFFSET);
	irq_status &= CMDQ_IRQ_MASK;
	for (i = 0;
	     irq_status != CMDQ_IRQ_MASK && i < CMDQ_MAX_THREAD_COUNT;
	     i++) {
		/* STATUS bit set to 0 means IRQ asserted */
		if (irq_status & BIT(i))
			continue;

		/*
		 * We mark irq_status to 1 to denote finished
		 * processing, and we can early-exit if no more
		 * threads being asserted.
		 */
		irq_status |= BIT(i);

		cmdq_core_handle_irq(cqctx, i);
		handled = true;
	}

	if (!handled)
		return IRQ_NONE;

	queue_work(cqctx->task_consume_wq,
		   &cqctx->task_consume_wait_queue_item);
	return IRQ_HANDLED;
}

static int cmdq_core_initialize(struct platform_device *pdev,
				struct cmdq **cqctx)
{
	struct cmdq *lcqctx; /* local cmdq context */
	int i;
	int ret = 0;

	lcqctx = devm_kzalloc(&pdev->dev, sizeof(*lcqctx), GFP_KERNEL);

	/* save dev */
	lcqctx->dev = &pdev->dev;

	/* initial cmdq device related data */
	ret = cmdq_dev_init(pdev, lcqctx);
	if (ret) {
		dev_err(&pdev->dev, "failed to init cmdq device\n");
		goto fail_dev;
	}

	/* initial mutex, spinlock */
	mutex_init(&lcqctx->task_mutex);
	spin_lock_init(&lcqctx->thread_lock);
	spin_lock_init(&lcqctx->exec_lock);
	spin_lock_init(&lcqctx->record_lock);

	/* initial wait queue for notification */
	for (i = 0; i < ARRAY_SIZE(lcqctx->wait_queue); i++)
		init_waitqueue_head(&lcqctx->wait_queue[i]);
	init_waitqueue_head(&lcqctx->thread_dispatch_queue);

	/* some fields has non-zero initial value */
	cmdq_core_set_log_level(CMDQ_CORE_DEFAULT_LOG_LEVEL);
	cmdq_core_set_show_interface(CMDQ_CORE_DEFAULT_SHOW_API);

	/* create task pool */
	lcqctx->task_cache = kmem_cache_create(
			CMDQ_DRIVER_DEVICE_NAME "_task",
			sizeof(struct cmdq_task),
			__alignof__(struct cmdq_task),
			SLAB_POISON | SLAB_HWCACHE_ALIGN | SLAB_RED_ZONE,
			&cmdq_task_ctor);

	/* initialize task lists */
	INIT_LIST_HEAD(&lcqctx->task_free_list);
	INIT_LIST_HEAD(&lcqctx->task_active_list);
	INIT_LIST_HEAD(&lcqctx->task_wait_list);
	INIT_WORK(&lcqctx->task_consume_wait_queue_item,
		  cmdq_core_consume_waiting_list);

	/* initialize command buffer pool */
	ret = cmdq_cmd_buf_pool_init(lcqctx);
	if (ret) {
		dev_err(&pdev->dev, "failed to init command buffer pool\n");
		goto fail_cmd_buf_pool;
	}

	lcqctx->task_auto_release_wq = alloc_ordered_workqueue(
			"%s", WQ_MEM_RECLAIM | WQ_HIGHPRI, "cmdq_auto_release");
	lcqctx->task_consume_wq = alloc_ordered_workqueue(
			"%s", WQ_MEM_RECLAIM | WQ_HIGHPRI, "cmdq_task");

	/* initialize cmdq thread */
	for (i = 0; i < CMDQ_MAX_THREAD_COUNT ; i++) {
		lcqctx->thread[i].id = i;
		lcqctx->thread[i].base = lcqctx->base_va + CMDQ_THR_BASE +
					 CMDQ_THR_SHIFT * i;
	}

	/* initialize cmdq_print */
	lcqctx->print_log_struct.cqctx = lcqctx;
	INIT_WORK(&lcqctx->print_log_struct.cmdq_print_work,
		  cmdq_core_run_print_log);
	lcqctx->print_log_struct.cmdq_print_wq =
		create_singlethread_workqueue("cmdq_print");

	*cqctx = lcqctx;
	return ret;

fail_cmd_buf_pool:
	destroy_workqueue(lcqctx->task_auto_release_wq);
	destroy_workqueue(lcqctx->task_consume_wq);
	kmem_cache_destroy(lcqctx->task_cache);

fail_dev:
	return ret;
}

static int cmdq_rec_realloc_cmd_buffer(struct cmdq_rec *rec, size_t size)
{
	void *new_buf;

	new_buf = krealloc(rec->buf, size, GFP_KERNEL | __GFP_ZERO);
	if (!new_buf)
		return -ENOMEM;
	rec->buf = new_buf;
	rec->buf_size = size;
	return 0;
}

static struct cmdq *cmdq_rec_get_valid_ctx(struct cmdq_rec *rec)
{
	if (!rec) {
		WARN_ON(1);
		return NULL;
	}

	WARN_ON(!rec->cqctx);
	return rec->cqctx;
}

static int cmdq_rec_stop_running_task(struct cmdq_rec *rec)
{
	int status;

	status = cmdq_core_release_task(rec->running_task);
	rec->running_task = NULL;
	return status;
}

int cmdq_rec_create(struct device *dev, u64 engine_flag,
		    struct cmdq_rec **rec_ptr)
{
	struct cmdq *cqctx;
	struct cmdq_rec *rec;
	int ret;

	cqctx = dev_get_drvdata(dev);
	if (!cqctx) {
		dev_err(dev, "cmdq context is NULL\n");
		return -EINVAL;
	}

	CMDQ_API("engine=0x%llx pid=%d\n", engine_flag, current->pid);

	rec = kzalloc(sizeof(*rec), GFP_KERNEL);
	if (!rec)
		return -ENOMEM;

	rec->cqctx = dev_get_drvdata(dev);
	rec->engine_flag = engine_flag;

	ret = cmdq_rec_realloc_cmd_buffer(rec, CMDQ_INITIAL_CMD_BLOCK_SIZE);
	if (ret) {
		kfree(rec);
		return ret;
	}

	*rec_ptr = rec;

	CMDQ_API("success! rec=0x%p\n", rec);

	return 0;
}
EXPORT_SYMBOL(cmdq_rec_create);

static int cmdq_rec_append_command(struct cmdq_rec *rec,
				   enum cmdq_code code,
				   u32 arg_a, u32 arg_b)
{
	struct cmdq *cqctx;
	struct device *dev;
	int subsys;
	u32 *cmd_ptr;
	int ret;

	if (!cmdq_rec_get_valid_ctx(rec))
		return -EFAULT;

	cqctx = rec->cqctx;
	dev = cqctx->dev;
	cmd_ptr = (u32 *)(rec->buf + rec->command_size);

	if (rec->finalized) {
		dev_err(dev,
			"already finalized record(cannot add more command)");
		dev_err(dev, "rec=0x%p, pid=%d\n", rec, current->pid);
		return -EBUSY;
	}

	/* check if we have sufficient buffer size */
	if (unlikely(rec->command_size + CMDQ_INST_SIZE > rec->buf_size)) {
		ret = cmdq_rec_realloc_cmd_buffer(rec, rec->buf_size * 2);
		if (ret)
			return ret;
	}

	/*
	 * we must re-calculate current PC
	 * because we may already insert MARKER inst.
	 */
	cmd_ptr = (u32 *)(rec->buf + rec->command_size);

	CMDQ_MSG("0x%p CMD: 0x%p, op: 0x%02x, arg_a: 0x%08x, arg_b: 0x%08x\n",
		 rec, cmd_ptr, code, arg_a, arg_b);

	switch (code) {
	case CMDQ_CODE_READ:
		/*
		 * arg_a is the HW register address to read from
		 * arg_b is the register id to read into
		 * bit 54: arg_b type, 1 for GPR
		 */
		subsys = cmdq_subsys_from_phys_addr(cqctx, arg_a);
		cmd_ptr[0] = arg_b;
		cmd_ptr[1] = (CMDQ_CODE_READ << CMDQ_OP_CODE_SHIFT) |
			     (arg_a & CMDQ_ARG_A_READ_MASK) |
			     ((subsys & CMDQ_SUBSYS_MASK) << CMDQ_SUBSYS_SHIFT) |
			     CMDQ_READ_TO_GPR;
		break;
	case CMDQ_CODE_MOVE:
		cmd_ptr[0] = arg_b;
		cmd_ptr[1] = (CMDQ_CODE_MOVE << CMDQ_OP_CODE_SHIFT) |
			     (arg_a & CMDQ_ARG_A_MASK);
		break;
	case CMDQ_CODE_POLL:
		subsys = cmdq_subsys_from_phys_addr(cqctx, arg_a);
		if (subsys == -1) {
			dev_err(dev,
				"unsupported memory base address 0x%08x\n",
				arg_a);
			return -EFAULT;
		}
		cmd_ptr[0] = arg_b;
		cmd_ptr[1] = (CMDQ_CODE_POLL << CMDQ_OP_CODE_SHIFT) |
			     (arg_a & CMDQ_ARG_A_POLL_MASK) |
			     ((subsys & CMDQ_SUBSYS_MASK) << CMDQ_SUBSYS_SHIFT);
		break;
	case CMDQ_CODE_WRITE:
		subsys = cmdq_subsys_from_phys_addr(cqctx, arg_a);
		if (subsys < 0) {
			dev_err(dev,
				"unsupported memory base address 0x%08x\n",
				arg_a);
			return -EFAULT;
		}

		cmd_ptr[0] = arg_b;
		cmd_ptr[1] = (CMDQ_CODE_WRITE << CMDQ_OP_CODE_SHIFT) |
			     (arg_a & CMDQ_ARG_A_WRITE_MASK) |
			     ((subsys & CMDQ_SUBSYS_MASK) << CMDQ_SUBSYS_SHIFT);
		break;
	case CMDQ_CODE_JUMP:
		cmd_ptr[0] = arg_b;
		cmd_ptr[1] = (CMDQ_CODE_JUMP << CMDQ_OP_CODE_SHIFT) |
			     (arg_a & CMDQ_ARG_A_MASK);
		break;
	case CMDQ_CODE_WFE:
		/*
		 * bit 0-11: wait_value, 1
		 * bit 15: to_wait, true
		 * bit 16-27: update_value, 0
		 * bit 31: to_update, true
		 */
		cmd_ptr[0] = CMDQ_WFE_UPDATE | CMDQ_WFE_WAIT |
			     CMDQ_WFE_WAIT_VALUE;
		cmd_ptr[1] = (CMDQ_CODE_WFE << CMDQ_OP_CODE_SHIFT) | arg_a;
		break;
	case CMDQ_CODE_CLEAR_EVENT:
		/*
		 * bit 0-11: wait_value, 0
		 * bit 15: to_wait, false
		 * bit 16-27: update_value, 0
		 * bit 31: to_update, true
		 */
		cmd_ptr[0] = CMDQ_WFE_UPDATE;
		cmd_ptr[1] = (CMDQ_CODE_WFE << CMDQ_OP_CODE_SHIFT) | arg_a;
		break;
	case CMDQ_CODE_EOC:
		cmd_ptr[0] = arg_b;
		cmd_ptr[1] = (CMDQ_CODE_EOC << CMDQ_OP_CODE_SHIFT) |
			     (arg_a & CMDQ_ARG_A_MASK);
		break;
	default:
		return -EFAULT;
	}

	rec->command_size += CMDQ_INST_SIZE;

	return 0;
}

int cmdq_rec_reset(struct cmdq_rec *rec)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	if (rec->running_task)
		cmdq_rec_stop_running_task(rec);

	rec->command_size = 0;
	rec->finalized = false;

	return 0;
}
EXPORT_SYMBOL(cmdq_rec_reset);

int cmdq_rec_write(struct cmdq_rec *rec, u32 value, u32 addr)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	return cmdq_rec_append_command(rec, CMDQ_CODE_WRITE, addr, value);
}
EXPORT_SYMBOL(cmdq_rec_write);

int cmdq_rec_read_to_gpr(struct cmdq_rec *rec, u32 reg,
			 enum cmdq_data_register gpr)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	return cmdq_rec_append_command(rec, CMDQ_CODE_READ, reg, gpr);
}
EXPORT_SYMBOL(cmdq_rec_read_to_gpr);

void __iomem *cmdq_dbg_gpr_addr(struct cmdq_rec *rec,
				enum cmdq_data_register gpr)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return NULL;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	return cqctx->base_va + 0x4 * gpr + 0x80;
}
EXPORT_SYMBOL(cmdq_dbg_gpr_addr);

int cmdq_rec_write_mask(struct cmdq_rec *rec, u32 value,
			u32 addr, u32 mask)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);
	int ret;

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	if (mask != 0xffffffff) {
		ret = cmdq_rec_append_command(rec, CMDQ_CODE_MOVE, 0, ~mask);
		if (ret)
			return ret;

		addr = addr | CMDQ_ENABLE_MASK;
	}

	return cmdq_rec_append_command(rec, CMDQ_CODE_WRITE, addr, value);
}
EXPORT_SYMBOL(cmdq_rec_write_mask);

int cmdq_rec_poll(struct cmdq_rec *rec, u32 value, u32 addr, u32 mask)
{
	int ret;
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p tid=%d\n", rec, current->pid);

	ret = cmdq_rec_append_command(rec, CMDQ_CODE_MOVE, 0, ~mask);
	if (ret)
		return ret;

	ret = cmdq_rec_append_command(rec, CMDQ_CODE_POLL,
				      (addr | CMDQ_ENABLE_MASK), value);
	if (ret)
		return ret;

	return 0;
}
EXPORT_SYMBOL(cmdq_rec_poll);

int cmdq_rec_wait(struct cmdq_rec *rec, enum cmdq_event event)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	if (event == CMDQ_SYNC_TOKEN_INVALID || event >= CMDQ_SYNC_TOKEN_MAX ||
	    event < 0)
		return -EINVAL;

	return cmdq_rec_append_command(rec, CMDQ_CODE_WFE, event, 0);
}
EXPORT_SYMBOL(cmdq_rec_wait);

int cmdq_rec_clear_event(struct cmdq_rec *rec, enum cmdq_event event)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	if (event == CMDQ_SYNC_TOKEN_INVALID || event >= CMDQ_SYNC_TOKEN_MAX ||
	    event < 0)
		return -EINVAL;

	return cmdq_rec_append_command(rec, CMDQ_CODE_CLEAR_EVENT, event, 0);
}
EXPORT_SYMBOL(cmdq_rec_clear_event);

static int cmdq_rec_finalize_command(struct cmdq_rec *rec)
{
	int status;

	if (!cmdq_rec_get_valid_ctx(rec))
		return -EFAULT;

	if (rec->finalized)
		return 0;

	/* insert EOC and generate IRQ for each command iteration */
	status = cmdq_rec_append_command(rec, CMDQ_CODE_EOC,
					 0, CMDQ_EOC_IRQ_EN);
	if (status)
		return status;

	status = cmdq_rec_append_command(rec, CMDQ_CODE_JUMP, 0,
			CMDQ_INST_SIZE); /* JUMP to begin */
	if (status)
		return status;

	rec->finalized = true;

	return 0;
}

static int cmdq_rec_fill_command(struct cmdq_rec *rec,
				 struct cmdq_command *command)
{
	int ret;

	ret = cmdq_rec_finalize_command(rec);
	if (ret)
		return ret;

	command->cqctx = rec->cqctx;
	command->engine_flag = rec->engine_flag;
	command->base = rec->buf;
	command->size = rec->command_size;

	return ret;
}

int cmdq_rec_flush(struct cmdq_rec *rec)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);
	int ret;
	struct cmdq_command command;

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	ret = cmdq_rec_fill_command(rec, &command);
	if (ret)
		return ret;

	return cmdq_core_submit_task(&command);
}
EXPORT_SYMBOL(cmdq_rec_flush);

static int cmdq_rec_flush_async_cb(struct cmdq_rec *rec,
				   cmdq_async_flush_cb isr_cb,
				   void *isr_data,
				   cmdq_async_flush_cb done_cb,
				   void *done_data)
{
	int ret;
	struct cmdq_command command;
	struct cmdq_task *task;
	struct cmdq_task_cb cb;

	ret = cmdq_rec_fill_command(rec, &command);
	if (ret)
		return ret;

	cb.isr_cb = isr_cb;
	cb.isr_data = isr_data;
	cb.done_cb = done_cb;
	cb.done_data = done_data;

	ret = cmdq_core_submit_task_async(&command, &task, &cb);
	if (ret)
		return ret;

	CMDQ_MSG("%s engine: 0x%llx, ", __func__, rec->engine_flag);
	CMDQ_MSG("buffer: 0x%p, size: %zu\n",
		 rec->buf, rec->command_size);

	ret = cmdq_core_auto_release_task(task);

	return ret;
}

int cmdq_rec_flush_async(struct cmdq_rec *rec)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	return cmdq_rec_flush_async_cb(rec, NULL, NULL, NULL, NULL);
}
EXPORT_SYMBOL(cmdq_rec_flush_async);

int cmdq_rec_flush_async_callback(struct cmdq_rec *rec,
				  cmdq_async_flush_cb isr_cb,
				  void *isr_data,
				  cmdq_async_flush_cb done_cb,
				  void *done_data)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	return cmdq_rec_flush_async_cb(rec, isr_cb, isr_data,
				       done_cb, done_data);
}
EXPORT_SYMBOL(cmdq_rec_flush_async_callback);

/* debug */
int cmdq_rec_dump_command(struct cmdq_rec *rec)
{
	int status = 0;
	struct cmdq_task *task;
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return -EFAULT;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	task = rec->running_task;
	if (task) {
		/* running, so dump from core task direct */
		status = cmdq_core_debug_dump_command(task);
	} else {
		/* not running, dump from rec->buf */
		const u32 *cmd_ptr = NULL;
		static char text_buf[128] = { 0 };
		int i = 0;

		CMDQ_LOG("======REC 0x%p command buffer:\n", rec->buf);
		print_hex_dump(KERN_ERR, "", DUMP_PREFIX_ADDRESS, 16, 4,
			       rec->buf, rec->command_size, false);

		CMDQ_LOG("======REC 0x%p command buffer END\n",
			 rec->buf);
		CMDQ_LOG("REC 0x%p command buffer TRANSLATED:\n",
			 rec->buf);
		for (i = 0, cmd_ptr = rec->buf; i < rec->command_size;
		     i += 8, cmd_ptr += 2) {
			cmdq_core_parse_instruction(cmd_ptr, text_buf, 128);
			CMDQ_LOG("%s", text_buf);
		}
		CMDQ_LOG("======REC 0x%p command END\n", rec->buf);

		return 0;
	}

	return status;
}

void cmdq_rec_destroy(struct cmdq_rec *rec)
{
	struct cmdq *cqctx = cmdq_rec_get_valid_ctx(rec);

	if (!cqctx)
		return;

	CMDQ_API("rec=0x%p pid=%d\n", rec, current->pid);

	if (rec->running_task)
		cmdq_rec_stop_running_task(rec);

	kfree(rec->buf);
	kfree(rec);
}
EXPORT_SYMBOL(cmdq_rec_destroy);

static int cmdq_pm_notifier_cb(struct notifier_block *nb, unsigned long event,
			       void *ptr)
{
	struct cmdq *cqctx = container_of(nb, struct cmdq, pm_notifier);

	switch (event) {
	case PM_SUSPEND_PREPARE:
		/*
		 * Going to suspend the system
		 * The next stage is freeze process.
		 * We will queue all request in suspend callback,
		 * so don't care this stage
		 */
		return NOTIFY_DONE;
	case PM_POST_SUSPEND:
		/*
		 * processes had resumed in previous stage
		 * (system resume callback)
		 * resume CMDQ driver to execute.
		 */
		cmdq_core_resumed_notifier(cqctx);
		return NOTIFY_OK;
	default:
		return NOTIFY_DONE;
	}
	return NOTIFY_DONE;
}

static int cmdq_suspend(struct device *dev)
{
	struct cmdq *cqctx;
	unsigned long flags;
	u32 exec_threads;
	int ref_count;
	struct cmdq_task *task;
	struct list_head *p;
	int i;

	cqctx = dev_get_drvdata(dev);
	exec_threads = readl(cqctx->base_va + CMDQ_CURR_LOADED_THR_OFFSET);
	ref_count = atomic_read(&cqctx->thread_usage);

	if (ref_count > 0 || exec_threads & CMDQ_THR_EXECUTING) {
		dev_err(dev,
			"[SUSPEND] other running, kill tasks. threads:0x%08x, ref:%d\n",
			exec_threads, ref_count);

		/*
		 * We need to ensure the system is ready to suspend,
		 * so kill all running CMDQ tasks and release HW engines.
		 */

		/* print active tasks */
		dev_err(dev, "[SUSPEND] active tasks during suspend:\n");
		list_for_each(p, &cqctx->task_active_list) {
			task = list_entry(p, struct cmdq_task, list_entry);
			cmdq_core_dump_task(task);
		}

		/* remove all active task from thread */
		dev_err(dev, "[SUSPEND] remove all active tasks\n");
		list_for_each(p, &cqctx->task_active_list) {
			task = list_entry(p, struct cmdq_task, list_entry);

			if (!task->thread)
				continue;

			spin_lock_irqsave(&cqctx->exec_lock, flags);
			cmdq_thread_force_remove_task(task);
			task->task_state = TASK_STATE_KILLED;
			spin_unlock_irqrestore(&cqctx->exec_lock, flags);

			/*
			 * release all thread and
			 * mark all active tasks as "KILLED"
			 * (so that thread won't release again)
			 */
			dev_err(dev,
				"[SUSPEND] release all threads and HW clocks\n");
			cmdq_thread_put(cqctx, task->thread);
			task->thread = NULL;

			/* release cmdq_task resources */
			cmdq_task_release_internal(task);
		}

		/* disable all HW thread */
		dev_err(dev, "[SUSPEND] disable all HW threads\n");
		for (i = 0; i < CMDQ_MAX_THREAD_COUNT; i++)
			cmdq_thread_disable(cqctx, &cqctx->thread[i]);

		/* reset all cmdq_thread */
		memset(&cqctx->thread[0], 0, sizeof(cqctx->thread));
	}

	spin_lock_irqsave(&cqctx->thread_lock, flags);
	cqctx->suspended = true;
	spin_unlock_irqrestore(&cqctx->thread_lock, flags);

	/* ALWAYS allow suspend */
	return 0;
}

static int cmdq_resume(struct device *dev)
{
	return 0;
}

static int cmdq_probe(struct platform_device *pdev)
{
	struct cmdq *cqctx;
	int ret;

	/* init cmdq context, and save it */
	ret = cmdq_core_initialize(pdev, &cqctx);
	if (ret) {
		dev_err(&pdev->dev, "failed to init cmdq context\n");
		return ret;
	}
	platform_set_drvdata(pdev, cqctx);

	ret = devm_request_irq(&pdev->dev, cqctx->irq, cmdq_irq_handler,
			       IRQF_TRIGGER_LOW | IRQF_SHARED,
			       CMDQ_DRIVER_DEVICE_NAME, cqctx);
	if (ret) {
		dev_err(&pdev->dev, "failed to register ISR (%d)\n", ret);
		goto fail;
	}

	cqctx->clock = devm_clk_get(&pdev->dev, CMDQ_CLK_NAME);
	if (IS_ERR(cqctx->clock)) {
		dev_err(&pdev->dev, "failed to get clk:%s\n", CMDQ_CLK_NAME);
		ret = PTR_ERR(cqctx->clock);
		goto fail;
	}

	/* hibernation and suspend events */
	cqctx->pm_notifier.notifier_call = cmdq_pm_notifier_cb;
	cqctx->pm_notifier.priority = 5;
	ret = register_pm_notifier(&cqctx->pm_notifier);
	if (ret) {
		dev_err(&pdev->dev, "failed to register cmdq pm notifier\n");
		goto fail;
	}

	cmdq_create_debugfs_entries();
	cmdq_event_reset(cqctx);

	return ret;

fail:
	cmdq_core_deinitialize(pdev);
	return ret;
}

static int cmdq_remove(struct platform_device *pdev)
{
	struct cmdq *cqctx = platform_get_drvdata(pdev);
	int status;

	status = unregister_pm_notifier(&cqctx->pm_notifier);
	if (status)
		dev_err(&pdev->dev, "unregister pm notifier failed\n");

	cmdq_core_deinitialize(pdev);
	return 0;
}

static const struct dev_pm_ops cmdq_pm_ops = {
	.suspend = cmdq_suspend,
	.resume = cmdq_resume,
};

static const struct of_device_id cmdq_of_ids[] = {
	{.compatible = "mediatek,mt8173-gce",},
	{}
};

static struct platform_driver cmdq_drv = {
	.probe = cmdq_probe,
	.remove = cmdq_remove,
	.driver = {
		.name = CMDQ_DRIVER_DEVICE_NAME,
		.owner = THIS_MODULE,
		.pm = &cmdq_pm_ops,
		.of_match_table = cmdq_of_ids,
	}
};

builtin_platform_driver(cmdq_drv);
