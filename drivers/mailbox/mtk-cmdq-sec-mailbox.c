// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/io.h>
#include <linux/mailbox_controller.h>
#include <linux/of_platform.h>
#include <linux/sched/clock.h>
#include <linux/timer.h>

#include <linux/mailbox/mtk-cmdq-sec-mailbox.h>

#define CMDQ_THR_EXEC_CNT_PA		(0x28)

#define ADDR_METADATA_MAX_COUNT_ORIGIN	(8)
#define CMDQ_TIMEOUT_DEFAULT		(1000)

struct cmdq_sec_task {
	struct cmdq_task		task;

	/* secure CMDQ */
	bool				reset_exec;
	u32				wait_cookie;
	u64				engine_flag;
	s32				scenario;
	u64				trigger;
	u64				exec_time;
	struct work_struct		exec_work;
};

struct cmdq_sec_thread {
	struct cmdq_thread		thread;

	/* secure CMDQ */
	struct device			*dev;
	u32				idx;
	struct timer_list		timeout;
	u32				timeout_ms;
	struct work_struct		timeout_work;
	u32				wait_cookie;
	u32				next_cookie;
	u32				task_cnt;
	struct workqueue_struct		*task_exec_wq;
};

/**
 * struct cmdq_sec_context - CMDQ secure context structure.
 * @tgid: tgid of process context.
 * @state: state of inter-world communicatiom.
 * @iwc_msg: buffer for inter-world communicatiom message.
 * @tee_ctx: context structure for tee vendor.
 *
 * Note it is not global data, each process has its own cmdq_sec_context.
 */
struct cmdq_sec_context {
	u32				tgid;
	enum cmdq_iwc_state_enum	state;
	void				*iwc_msg;
	struct cmdq_sec_tee_context	tee_ctx;
};

/**
 * struct cmdq_sec_shared_mem - shared memory between normal and secure world
 * @va: virtual address of share memory.
 * @pa: physical address of share memory.
 * @size: size of share memory.
 *
 */
struct cmdq_sec_shared_mem {
	void				*va;
	dma_addr_t			pa;
	u32				size;
};

struct cmdq_sec {
	struct device			dev;
	const struct gce_sec_plat	*pdata;
	void __iomem			*base;
	phys_addr_t			base_pa;
	struct cmdq_sec_thread		*sec_thread;
	struct cmdq_client		*clt;
	struct cmdq_pkt			clt_pkt;

	atomic_t			path_res;
	struct cmdq_sec_shared_mem	*shared_mem;
	struct cmdq_sec_context		*context;
	struct iwc_cmdq_cancel_task_t	cancel;

	struct workqueue_struct		*timeout_wq;
	u64				sec_invoke;
	u64				sec_done;

	bool				notify_run;
	struct work_struct		irq_notify_work;
	struct workqueue_struct		*notify_wq;
	/* mutex for cmdq_sec_thread excuting cmdq_sec_task */
	struct mutex			exec_lock;
};

static atomic_t cmdq_path_res = ATOMIC_INIT(0);

static int cmdq_sec_task_submit(struct cmdq_sec *cmdq, struct cmdq_sec_task *sec_task,
				const u32 iwc_cmd, const u32 thrd_idx, void *data);

int cmdq_sec_insert_backup_cookie(struct cmdq_pkt *pkt)
{
	struct cmdq_client *cl = (struct cmdq_client *)pkt->cl;
	struct cmdq_thread *thread = ((struct mbox_chan *)(cl->chan))->con_priv;
	struct cmdq_sec_thread *sec_thread = container_of(thread, struct cmdq_sec_thread, thread);
	struct cmdq_sec *cmdq = container_of(sec_thread->dev, struct cmdq_sec, dev);
	struct cmdq_operand left, right;
	dma_addr_t addr;

	if (!cmdq->shared_mem)
		return -EFAULT;

	dev_dbg(&cmdq->dev, "%s %d: pkt:%p thread:%u gce:%#lx",
		__func__, __LINE__, pkt, sec_thread->idx,
		(unsigned long)cmdq->base_pa);

	addr = (u32)(cmdq->base_pa + CMDQ_THR_BASE +
		CMDQ_THR_SIZE * sec_thread->idx + CMDQ_THR_EXEC_CNT_PA);

	cmdq_pkt_assign(pkt, CMDQ_THR_SPR_IDX1, CMDQ_ADDR_HIGH(addr));
	cmdq_pkt_read_s(pkt, CMDQ_THR_SPR_IDX1, CMDQ_ADDR_LOW(addr), CMDQ_THR_SPR_IDX1);

	left.reg = true;
	left.idx = CMDQ_THR_SPR_IDX1;
	right.reg = false;
	right.value = 1;
	cmdq_pkt_logic_command(pkt, CMDQ_THR_SPR_IDX1, &left, CMDQ_LOGIC_ADD, &right);

	addr = cmdq->shared_mem->pa + CMDQ_SEC_SHARED_THR_CNT_OFFSET +
		sec_thread->idx * sizeof(u32);

	cmdq_pkt_assign(pkt, CMDQ_THR_SPR_IDX2, CMDQ_ADDR_HIGH(addr));
	cmdq_pkt_write_s(pkt, CMDQ_THR_SPR_IDX2, CMDQ_ADDR_LOW(addr), CMDQ_THR_SPR_IDX1);
	cmdq_pkt_set_event(pkt, cmdq->pdata->cmdq_event);

	return 0;
}
EXPORT_SYMBOL_GPL(cmdq_sec_insert_backup_cookie);

static int cmdq_sec_realloc_addr_list(struct cmdq_pkt *pkt, const u32 count)
{
	struct cmdq_sec_data *sec_data = (struct cmdq_sec_data *)pkt->sec_data;
	void *prev = (void *)(unsigned long)sec_data->addr_metadatas, *curr;

	if (count <= sec_data->addr_metadata_max_cnt)
		return 0;

	curr = kcalloc(count, sizeof(*sec_data), GFP_KERNEL);
	if (!curr)
		return -ENOMEM;

	if (count && sec_data->addr_metadatas)
		memcpy(curr, prev, sizeof(*sec_data) * sec_data->addr_metadata_max_cnt);

	kfree(prev);

	sec_data->addr_metadatas = (uintptr_t)curr;
	sec_data->addr_metadata_max_cnt = count;
	return 0;
}

void cmdq_sec_pkt_free_sec_data(struct cmdq_pkt *pkt)
{
	kfree(pkt->sec_data);
}
EXPORT_SYMBOL_GPL(cmdq_sec_pkt_free_sec_data);

int cmdq_sec_pkt_alloc_sec_data(struct cmdq_pkt *pkt)
{
	struct cmdq_sec_data *sec_data;

	if (pkt->sec_data)
		return 0;

	sec_data = kzalloc(sizeof(*sec_data), GFP_KERNEL);
	if (!sec_data)
		return -ENOMEM;

	pkt->sec_data = (void *)sec_data;

	return 0;
}
EXPORT_SYMBOL_GPL(cmdq_sec_pkt_alloc_sec_data);

static int cmdq_sec_append_metadata(struct cmdq_pkt *pkt,
				    const enum cmdq_iwc_addr_metadata_type type,
				    const u64 base, const u32 offset, const u32 size,
				    const u32 port)
{
	struct cmdq_sec_data *sec_data;
	struct iwc_cmdq_addr_metadata_t *meta;
	int idx, max, ret;

	pr_debug("[%s %d] pkt:%p type:%u base:%#llx offset:%#x size:%#x port:%#x",
		 __func__, __LINE__, pkt, type, base, offset, size, port);

	ret = cmdq_sec_pkt_alloc_sec_data(pkt);
	if (ret < 0)
		return ret;

	sec_data = (struct cmdq_sec_data *)pkt->sec_data;
	idx = sec_data->addr_metadata_cnt;
	if (idx >= CMDQ_IWC_MAX_ADDR_LIST_LENGTH) {
		pr_err("idx:%u reach over:%u", idx, CMDQ_IWC_MAX_ADDR_LIST_LENGTH);
		return -EFAULT;
	}

	if (!sec_data->addr_metadata_max_cnt)
		max = ADDR_METADATA_MAX_COUNT_ORIGIN;
	else if (idx >= sec_data->addr_metadata_max_cnt)
		max = sec_data->addr_metadata_max_cnt * 2;
	else
		max = sec_data->addr_metadata_max_cnt;

	ret = cmdq_sec_realloc_addr_list(pkt, max);
	if (ret)
		return ret;

	if (!sec_data->addr_metadatas) {
		pr_info("addr_metadatas is missing");

		meta = kzalloc(sizeof(*meta), GFP_KERNEL);
		if (!meta)
			return -ENOMEM;

		sec_data->addr_metadatas = (uintptr_t)(void *)meta;
	}
	meta = (struct iwc_cmdq_addr_metadata_t *)(uintptr_t)sec_data->addr_metadatas;

	meta[idx].instr_idx = pkt->cmd_buf_size / CMDQ_INST_SIZE - 1;
	meta[idx].type = type;
	meta[idx].base_handle = base;
	meta[idx].offset = offset;
	meta[idx].size = size;
	meta[idx].port = port;
	sec_data->addr_metadata_cnt += 1;
	return 0;
}

int cmdq_sec_pkt_set_data(struct cmdq_pkt *pkt, const u64 dapc_engine,
			  const u64 port_sec_engine, const enum cmdq_sec_scenario scenario)
{
	struct cmdq_sec_data *sec_data;
	int ret;

	if (!pkt) {
		pr_err("invalid pkt:%p", pkt);
		return -EINVAL;
	}

	ret = cmdq_sec_pkt_alloc_sec_data(pkt);
	if (ret < 0)
		return ret;

	pr_debug("[%s %d] pkt:%p sec_data:%p dapc:%llu port_sec:%llu scen:%u",
		 __func__, __LINE__, pkt, pkt->sec_data, dapc_engine, port_sec_engine, scenario);

	sec_data = (struct cmdq_sec_data *)pkt->sec_data;
	sec_data->engs_need_dapc |= dapc_engine;
	sec_data->engs_need_sec_port |= port_sec_engine;
	sec_data->scenario = scenario;

	return 0;
}
EXPORT_SYMBOL_GPL(cmdq_sec_pkt_set_data);

int cmdq_sec_pkt_write(struct cmdq_pkt *pkt, u32 addr, u64 base,
		       const enum cmdq_iwc_addr_metadata_type type,
		       const u32 offset, const u32 size, const u32 port)
{
	int ret;

	ret = cmdq_pkt_assign(pkt, CMDQ_THR_SPR_IDX0, addr);
	if (ret)
		return ret;

	ret = cmdq_pkt_write_s_reg_value(pkt, CMDQ_THR_SPR_IDX0, (u32)base);
	if (ret)
		return ret;

	return cmdq_sec_append_metadata(pkt, type, base, offset, size, port);
}
EXPORT_SYMBOL_GPL(cmdq_sec_pkt_write);

static u32 cmdq_sec_get_cookie(struct cmdq_sec *cmdq, u32 idx)
{
	return *(u32 *)(cmdq->shared_mem->va +
		CMDQ_SEC_SHARED_THR_CNT_OFFSET + idx * sizeof(u32));
}

static void cmdq_sec_task_done(struct cmdq_sec_task *sec_task, int sta)
{
	struct cmdq_cb_data data;

	data.sta = sta;
	data.pkt = sec_task->task.pkt;

	pr_debug("%s sec_task:%p pkt:%p err:%d",
		 __func__, sec_task, sec_task->task.pkt, sta);

	mbox_chan_received_data(sec_task->task.thread->chan, &data);

	list_del_init(&sec_task->task.list_entry);
	kfree(sec_task);
}

static bool cmdq_sec_irq_handler(struct cmdq_sec_thread *sec_thread,
				 const u32 cookie, const int err)
{
	struct cmdq_sec_task *sec_task;
	struct cmdq_task *task, *temp, *cur_task = NULL;
	struct cmdq_sec *cmdq = container_of(sec_thread->dev, struct cmdq_sec, dev);
	unsigned long flags;
	int done;

	spin_lock_irqsave(&sec_thread->thread.chan->lock, flags);
	if (sec_thread->wait_cookie <= cookie)
		done = cookie - sec_thread->wait_cookie + 1;
	else if (sec_thread->wait_cookie == (cookie + 1) % CMDQ_MAX_COOKIE_VALUE)
		done = 0;
	else
		done = CMDQ_MAX_COOKIE_VALUE - sec_thread->wait_cookie + 1 + cookie + 1;

	list_for_each_entry_safe(task, temp, &sec_thread->thread.task_busy_list, list_entry) {
		if (!done)
			break;

		sec_task = container_of(task, struct cmdq_sec_task, task);
		cmdq_sec_task_done(sec_task, err);

		if (sec_thread->task_cnt)
			sec_thread->task_cnt -= 1;

		done--;
	}

	cur_task = list_first_entry_or_null(&sec_thread->thread.task_busy_list,
					    struct cmdq_task, list_entry);
	if (err && cur_task) {
		spin_unlock_irqrestore(&sec_thread->thread.chan->lock, flags);

		sec_task = container_of(cur_task, struct cmdq_sec_task, task);

		/* for error task, cancel, callback and done */
		memset(&cmdq->cancel, 0, sizeof(cmdq->cancel));
		cmdq_sec_task_submit(cmdq, sec_task, CMD_CMDQ_IWC_CANCEL_TASK,
				     sec_thread->idx, &cmdq->cancel);

		cmdq_sec_task_done(sec_task, err);

		spin_lock_irqsave(&sec_thread->thread.chan->lock, flags);

		task = list_first_entry_or_null(&sec_thread->thread.task_busy_list,
						struct cmdq_task, list_entry);
		if (cur_task == task)
			cmdq_sec_task_done(sec_task, err);
		else
			dev_err(&cmdq->dev, "task list changed");

		/*
		 * error case stop all task for secure,
		 * since secure tdrv always remove all when cancel
		 */
		while (!list_empty(&sec_thread->thread.task_busy_list)) {
			cur_task = list_first_entry(&sec_thread->thread.task_busy_list,
						    struct cmdq_task, list_entry);

			sec_task = container_of(cur_task, struct cmdq_sec_task, task);
			cmdq_sec_task_done(sec_task, -ECONNABORTED);
		}
	} else if (err) {
		dev_dbg(&cmdq->dev, "error but all task done, check notify callback");
	}

	if (list_empty(&sec_thread->thread.task_busy_list)) {
		sec_thread->wait_cookie = 0;
		sec_thread->next_cookie = 0;
		sec_thread->task_cnt = 0;
		__raw_writel(0, (void __iomem *)cmdq->shared_mem->va +
			     CMDQ_SEC_SHARED_THR_CNT_OFFSET +
			     sec_thread->idx * sizeof(u32));
		spin_unlock_irqrestore(&sec_thread->thread.chan->lock, flags);
		del_timer(&sec_thread->timeout);
		return true;
	}

	sec_thread->wait_cookie = cookie % CMDQ_MAX_COOKIE_VALUE + 1;

	mod_timer(&sec_thread->timeout, jiffies + msecs_to_jiffies(sec_thread->timeout_ms));
	spin_unlock_irqrestore(&sec_thread->thread.chan->lock, flags);

	return false;
}

static void cmdq_sec_irq_notify_work(struct work_struct *work_item)
{
	struct cmdq_sec *cmdq = container_of(work_item, struct cmdq_sec, irq_notify_work);
	int i;

	mutex_lock(&cmdq->exec_lock);

	for (i = 0; i <= cmdq->pdata->secure_thread_nr; i++) {
		struct cmdq_sec_thread *sec_thread = &cmdq->sec_thread[i];
		u32 cookie = cmdq_sec_get_cookie(cmdq, sec_thread->idx);

		if (cookie < sec_thread->wait_cookie || !sec_thread->task_cnt)
			continue;

		cmdq_sec_irq_handler(sec_thread, cookie, 0);
	}

	mutex_unlock(&cmdq->exec_lock);
}

static void cmdq_sec_irq_notify_callback(struct mbox_client *cl, void *mssg)
{
	struct cmdq_cb_data *data = (struct cmdq_cb_data *)mssg;
	struct cmdq_sec *cmdq = container_of(data->pkt, struct cmdq_sec, clt_pkt);

	if (work_pending(&cmdq->irq_notify_work)) {
		dev_dbg(&cmdq->dev, "%s last notify callback working", __func__);
		return;
	}

	queue_work(cmdq->notify_wq, &cmdq->irq_notify_work);
}

static int cmdq_sec_irq_notify_start(struct cmdq_sec *cmdq)
{
	int err;
	dma_addr_t dma_addr;
	struct cmdq_thread *thread;

	if (cmdq->notify_run)
		return 0;

	cmdq->clt = cmdq_mbox_create(cmdq->pdata->mbox->dev, 0);
	if (!cmdq->clt || IS_ERR(cmdq->clt)) {
		dev_err(&cmdq->dev, "clt mbox_create failed clt:%p", cmdq->clt);
		return -EINVAL;
	}
	cmdq_mbox_set_thread_timeout(cmdq->clt->chan, ~0);
	cmdq->clt->client.rx_callback = cmdq_sec_irq_notify_callback;

	cmdq->clt_pkt.va_base = kzalloc(PAGE_SIZE, GFP_KERNEL);
	if (!cmdq->clt_pkt.va_base) {
		dev_err(&cmdq->dev, "clt_pkt cmdq_pkt_create failed");
		return -ENOMEM;
	}

	cmdq->clt_pkt.buf_size = PAGE_SIZE;
	cmdq->clt_pkt.cl = (void *)cmdq->clt;

	dma_addr = dma_map_single(cmdq->pdata->mbox->dev, cmdq->clt_pkt.va_base,
				  cmdq->clt_pkt.buf_size, DMA_TO_DEVICE);
	if (dma_mapping_error(cmdq->pdata->mbox->dev, dma_addr)) {
		dev_err(cmdq->pdata->mbox->dev, "dma map failed, size=%lu\n", PAGE_SIZE);
		kfree(cmdq->clt_pkt.va_base);
		return -ENOMEM;
	}
	cmdq->clt_pkt.pa_base = dma_addr;

	INIT_WORK(&cmdq->irq_notify_work, cmdq_sec_irq_notify_work);

	cmdq_pkt_wfe(&cmdq->clt_pkt, cmdq->pdata->cmdq_event, true);
	cmdq_pkt_finalize_loop(&cmdq->clt_pkt);
	dma_sync_single_for_device(cmdq->pdata->mbox->dev,
				   cmdq->clt_pkt.pa_base,
				   cmdq->clt_pkt.cmd_buf_size,
				   DMA_TO_DEVICE);
	err = mbox_send_message(cmdq->clt->chan, &cmdq->clt_pkt);
	mbox_client_txdone(cmdq->clt->chan, 0);
	if (err < 0) {
		dev_err(&cmdq->dev, "%s failed:%d", __func__, err);
		dma_unmap_single(cmdq->pdata->mbox->dev, cmdq->clt_pkt.pa_base,
				 cmdq->clt_pkt.buf_size, DMA_TO_DEVICE);
		kfree(cmdq->clt_pkt.va_base);
		cmdq_mbox_destroy(cmdq->clt);

		return err;
	}

	cmdq->notify_run = true;
	thread = (struct cmdq_thread *)cmdq->clt->chan->con_priv;
	dev_dbg(&cmdq->dev, "%s thread:%d success!", __func__, thread->idx);

	return 0;
}

static int cmdq_sec_session_init(struct cmdq_sec_context *context)
{
	int err = 0;

	if (context->state >= IWC_SES_OPENED) {
		pr_debug("session opened:%u", context->state);
		return 0;
	}

	switch (context->state) {
	case IWC_INIT:
		err = cmdq_sec_init_context(&context->tee_ctx);
		if (err)
			return err;
		context->state = IWC_CONTEXT_INITED;
	fallthrough;
	case IWC_CONTEXT_INITED:
		if (context->iwc_msg) {
			pr_err("iwcMessage not NULL:%p", context->iwc_msg);
			return -EINVAL;
		}

		err = cmdq_sec_allocate_wsm(&context->tee_ctx, &context->iwc_msg,
					    sizeof(struct iwc_cmdq_message_t));
		if (err)
			return err;

		context->state = IWC_WSM_ALLOCATED;
	fallthrough;
	case IWC_WSM_ALLOCATED:
		err = cmdq_sec_open_session(&context->tee_ctx, context->iwc_msg);
		if (err)
			return err;

		context->state = IWC_SES_OPENED;
	fallthrough;
	default:
		break;
	}

	return 0;
}

static int cmdq_sec_fill_iwc_msg(struct cmdq_sec_context *context,
				 struct cmdq_sec_task *sec_task, u32 thrd_idx)
{
	struct iwc_cmdq_message_t *iwc_msg = NULL;
	struct cmdq_sec_data *data = (struct cmdq_sec_data *)sec_task->task.pkt->sec_data;
	u32 size = 0, *instr;

	iwc_msg = (struct iwc_cmdq_message_t *)context->iwc_msg;

	if (sec_task->task.pkt->cmd_buf_size + 4 * CMDQ_INST_SIZE > CMDQ_TZ_CMD_BLOCK_SIZE) {
		pr_err("sec_task:%p size:%zu > %u",
		       sec_task, sec_task->task.pkt->cmd_buf_size, CMDQ_TZ_CMD_BLOCK_SIZE);
		return -EFAULT;
	}

	if (thrd_idx == CMDQ_INVALID_THREAD) {
		iwc_msg->command.cmd_size = 0;
		iwc_msg->command.metadata.addr_list_length = 0;
		return -EINVAL;
	}

	iwc_msg->command.thread = thrd_idx;
	iwc_msg->command.scenario = sec_task->scenario;
	iwc_msg->command.eng_flag = sec_task->engine_flag;
	size = sec_task->task.pkt->cmd_buf_size;
	memcpy(iwc_msg->command.va_base, sec_task->task.pkt->va_base, size);
	iwc_msg->command.cmd_size += size;

	instr = &iwc_msg->command.va_base[iwc_msg->command.cmd_size / 4 - 4];
	/* Remove IRQ_EN in EOC */
	if (*(u64 *)instr == CMDQ_EOC_CMD)
		instr[0] = 0;
	else
		pr_err("%s %d: find EOC failed: %#x %#x",
		       __func__, __LINE__, instr[1], instr[0]);

	iwc_msg->command.wait_cookie = sec_task->wait_cookie;
	iwc_msg->command.reset_exec = sec_task->reset_exec;

	if (data->addr_metadata_cnt) {
		iwc_msg->command.metadata.addr_list_length = data->addr_metadata_cnt;
		memcpy(iwc_msg->command.metadata.addr_list,
		       (u32 *)(unsigned long)data->addr_metadatas,
		       data->addr_metadata_cnt * sizeof(struct iwc_cmdq_addr_metadata_t));
	}

	iwc_msg->command.metadata.engs_need_dapc = data->engs_need_dapc;
	iwc_msg->command.metadata.engs_need_sec_port = data->engs_need_sec_port;
	iwc_msg->command.normal_task_handle = (unsigned long)sec_task->task.pkt;

	return 0;
}

static int cmdq_sec_session_send(struct cmdq_sec_context *context,
				 struct cmdq_sec_task *sec_task, const u32 iwc_cmd,
				 const u32 thrd_idx, struct cmdq_sec *cmdq)
{
	int err = 0;
	u64 cost;
	struct iwc_cmdq_message_t *iwc_msg = NULL;

	iwc_msg = (struct iwc_cmdq_message_t *)context->iwc_msg;

	memset(iwc_msg, 0, sizeof(*iwc_msg));
	iwc_msg->cmd = iwc_cmd;
	iwc_msg->cmdq_id = cmdq->pdata->hwid;
	iwc_msg->command.thread = thrd_idx;

	switch (iwc_cmd) {
	case CMD_CMDQ_IWC_SUBMIT_TASK:
		err = cmdq_sec_fill_iwc_msg(context, sec_task, thrd_idx);
		if (err)
			return err;
		break;
	case CMD_CMDQ_IWC_CANCEL_TASK:
		iwc_msg->cancel_task.wait_cookie = sec_task->wait_cookie;
		iwc_msg->cancel_task.thread = thrd_idx;
		break;
	case CMD_CMDQ_IWC_PATH_RES_ALLOCATE:
		if (!cmdq->shared_mem || !cmdq->shared_mem->va) {
			dev_err(&cmdq->dev, "%s %d: shared_mem is NULL", __func__, __LINE__);
			return -EFAULT;
		}
		iwc_msg->path_resource.size = cmdq->shared_mem->size;
		iwc_msg->path_resource.share_memoy_pa = cmdq->shared_mem->pa;
		iwc_msg->path_resource.use_normal_irq = 1;
		break;
	default:
		break;
	}

	cmdq->sec_invoke = sched_clock();
	dev_dbg(&cmdq->dev, "%s execute cmdq:%p sec_task:%p command:%u thread:%u cookie:%d",
		__func__, cmdq, sec_task, iwc_cmd, thrd_idx,
		sec_task ? sec_task->wait_cookie : -1);

	/* send message */
	err = cmdq_sec_execute_session(&context->tee_ctx, iwc_cmd, CMDQ_TIMEOUT_DEFAULT);

	cmdq->sec_done = sched_clock();
	cost = div_u64(cmdq->sec_done - cmdq->sec_invoke, 1000000);
	if (cost >= CMDQ_TIMEOUT_DEFAULT)
		dev_err(&cmdq->dev, "%s execute timeout cmdq:%p sec_task:%p cost:%lluus",
			__func__, cmdq, sec_task, cost);
	else
		dev_dbg(&cmdq->dev, "%s execute done cmdq:%p sec_task:%p cost:%lluus",
			__func__, cmdq, sec_task, cost);

	if (err)
		return err;

	context->state = IWC_SES_ON_TRANSACTED;
	return 0;
}

static int cmdq_sec_session_reply(const u32 iwc_cmd, struct iwc_cmdq_message_t *iwc_msg,
				  void *data, struct cmdq_sec_task *sec_task)
{
	struct iwc_cmdq_cancel_task_t *cancel = data;
	struct cmdq_sec_data *sec_data = sec_task->task.pkt->sec_data;

	if (iwc_cmd == CMD_CMDQ_IWC_SUBMIT_TASK && iwc_msg->rsp < 0) {
		/* submit fail case copy status */
		memcpy(&sec_data->sec_status, &iwc_msg->sec_status,
		       sizeof(sec_data->sec_status));
		sec_data->response = iwc_msg->rsp;
	} else if (iwc_cmd == CMD_CMDQ_IWC_CANCEL_TASK && cancel) {
		/* cancel case only copy cancel result */
		memcpy(cancel, &iwc_msg->cancel_task, sizeof(*cancel));
	}

	return iwc_msg->rsp;
}

static int cmdq_sec_task_submit(struct cmdq_sec *cmdq, struct cmdq_sec_task *sec_task,
				const u32 iwc_cmd, const u32 thrd_idx, void *data)
{
	struct cmdq_sec_context *context;
	int err = 0;

	if (!cmdq->context) {
		context = kzalloc(sizeof(*cmdq->context), GFP_ATOMIC);
		if (!context)
			return -ENOMEM;

		cmdq->context = context;
		cmdq->context->state = IWC_INIT;
		cmdq->context->tgid = current->tgid;
	}

	if (cmdq->context->state == IWC_INIT)
		cmdq_sec_setup_tee_context(&cmdq->context->tee_ctx);

	err = cmdq_sec_session_init(cmdq->context);
	if (err) {
		dev_err(&cmdq->dev, "%s %d: cmdq_sec_session_init fail: %d",
			__func__, __LINE__, err);
		return err;
	}

	err = cmdq_sec_irq_notify_start(cmdq);
	if (err) {
		dev_err(&cmdq->dev, "%s %d: cmdq_sec_irq_notify_start fail: %d",
			__func__, __LINE__, err);
		return err;
	}

	err = cmdq_sec_session_send(cmdq->context, sec_task, iwc_cmd, thrd_idx, cmdq);
	if (err) {
		dev_err(&cmdq->dev, "%s %d: iwc_cmd:%d err:%d sec_task:%p thread:%u gce:%#lx",
			__func__, __LINE__, iwc_cmd, err, sec_task, thrd_idx,
			(unsigned long)cmdq->base_pa);
		return err;
	}

	err = cmdq_sec_session_reply(iwc_cmd, cmdq->context->iwc_msg, data, sec_task);
	if (err) {
		dev_err(&cmdq->dev, "%s %d: cmdq_sec_session_reply fail: %d",
			__func__, __LINE__, err);
		return err;
	}

	return 0;
}

static void cmdq_sec_task_exec_work(struct work_struct *work_item)
{
	struct cmdq_sec_task *sec_task = container_of(work_item,
						      struct cmdq_sec_task, exec_work);
	struct cmdq_sec_thread *sec_thread = container_of(sec_task->task.thread,
							 struct cmdq_sec_thread, thread);
	struct cmdq_sec *cmdq = container_of(sec_thread->dev, struct cmdq_sec, dev);
	struct cmdq_sec_data *data;
	unsigned long flags;
	int err;

	dev_dbg(&cmdq->dev, "%s gce:%#lx sec_task:%p pkt:%p thread:%u",
		__func__, (unsigned long)cmdq->base_pa,
		sec_task, sec_task->task.pkt, sec_thread->idx);

	if (!sec_task->task.pkt->sec_data) {
		dev_err(&cmdq->dev, "pkt:%p without sec_data", sec_task->task.pkt);
		return;
	}
	data = (struct cmdq_sec_data *)sec_task->task.pkt->sec_data;

	mutex_lock(&cmdq->exec_lock);

	spin_lock_irqsave(&sec_thread->thread.chan->lock, flags);
	if (!sec_thread->task_cnt) {
		mod_timer(&sec_thread->timeout, jiffies +
			  msecs_to_jiffies(sec_thread->timeout_ms));
		sec_thread->wait_cookie = 1;
		sec_thread->next_cookie = 1;
		sec_thread->task_cnt = 0;
		__raw_writel(0, (void __iomem *)cmdq->shared_mem->va +
			     CMDQ_SEC_SHARED_THR_CNT_OFFSET + sec_thread->idx * sizeof(u32));
	}

	sec_task->reset_exec = sec_thread->task_cnt ? false : true;
	sec_task->wait_cookie = sec_thread->next_cookie;
	sec_thread->next_cookie = (sec_thread->next_cookie + 1) % CMDQ_MAX_COOKIE_VALUE;
	list_add_tail(&sec_task->task.list_entry, &sec_thread->thread.task_busy_list);
	sec_thread->task_cnt += 1;
	spin_unlock_irqrestore(&sec_thread->thread.chan->lock, flags);
	sec_task->trigger = sched_clock();

	if (!atomic_cmpxchg(&cmdq_path_res, 0, 1)) {
		err = cmdq_sec_task_submit(cmdq, NULL, CMD_CMDQ_IWC_PATH_RES_ALLOCATE,
					   CMDQ_INVALID_THREAD, NULL);
		if (err) {
			atomic_set(&cmdq_path_res, 0);
			goto task_end;
		}
	}

	if (sec_thread->task_cnt > CMDQ_MAX_TASK_IN_SECURE_THREAD) {
		dev_err(&cmdq->dev, "task_cnt:%u cannot more than %u sec_task:%p thread:%u",
			sec_thread->task_cnt, CMDQ_MAX_TASK_IN_SECURE_THREAD,
			sec_task, sec_thread->idx);
		err = -EMSGSIZE;
		goto task_end;
	}

	err = cmdq_sec_task_submit(cmdq, sec_task, CMD_CMDQ_IWC_SUBMIT_TASK,
				   sec_thread->idx, NULL);
	if (err)
		dev_err(&cmdq->dev, "cmdq_sec_task_submit err:%d sec_task:%p thread:%u",
			err, sec_task, sec_thread->idx);

task_end:
	if (err) {
		struct cmdq_cb_data cb_data;

		cb_data.sta = err;
		cb_data.pkt = sec_task->task.pkt;
		mbox_chan_received_data(sec_thread->thread.chan, &cb_data);

		spin_lock_irqsave(&sec_thread->thread.chan->lock, flags);
		if (!sec_thread->task_cnt)
			dev_err(&cmdq->dev, "thread:%u task_cnt:%u cannot below zero",
				sec_thread->idx, sec_thread->task_cnt);
		else
			sec_thread->task_cnt -= 1;

		sec_thread->next_cookie = (sec_thread->next_cookie - 1 +
			CMDQ_MAX_COOKIE_VALUE) % CMDQ_MAX_COOKIE_VALUE;
		list_del(&sec_task->task.list_entry);
		dev_dbg(&cmdq->dev, "gce:%#lx err:%d sec_task:%p pkt:%p",
			(unsigned long)cmdq->base_pa, err, sec_task, sec_task->task.pkt);
		dev_dbg(&cmdq->dev, "thread:%u task_cnt:%u wait_cookie:%u next_cookie:%u",
			sec_thread->idx, sec_thread->task_cnt,
			sec_thread->wait_cookie, sec_thread->next_cookie);
		spin_unlock_irqrestore(&sec_thread->thread.chan->lock, flags);

		kfree(sec_task);
	}

	mutex_unlock(&cmdq->exec_lock);
}

static int cmdq_sec_mbox_send_data(struct mbox_chan *chan, void *data)
{
	struct cmdq_pkt *pkt = (struct cmdq_pkt *)data;
	struct cmdq_sec_data *sec_data = (struct cmdq_sec_data *)pkt->sec_data;
	struct cmdq_thread *thread = (struct cmdq_thread *)chan->con_priv;
	struct cmdq_sec_thread *sec_thread = container_of(thread, struct cmdq_sec_thread, thread);
	struct cmdq_sec_task *sec_task;

	if (!sec_data)
		return -EINVAL;

	sec_task = kzalloc(sizeof(*sec_task), GFP_ATOMIC);
	if (!sec_task)
		return -ENOMEM;

	sec_task->task.pkt = pkt;
	sec_task->task.thread = thread;
	sec_task->scenario = sec_data->scenario;
	sec_task->engine_flag = sec_data->engs_need_dapc | sec_data->engs_need_sec_port;

	INIT_WORK(&sec_task->exec_work, cmdq_sec_task_exec_work);
	queue_work(sec_thread->task_exec_wq, &sec_task->exec_work);

	return 0;
}

static void cmdq_sec_thread_timeout(struct timer_list *t)
{
	struct cmdq_sec_thread *sec_thread = from_timer(sec_thread, t, timeout);
	struct cmdq_sec *cmdq = container_of(sec_thread->dev, struct cmdq_sec, dev);

	if (!work_pending(&sec_thread->timeout_work))
		queue_work(cmdq->timeout_wq, &sec_thread->timeout_work);
}

static void cmdq_sec_task_timeout_work(struct work_struct *work_item)
{
	struct cmdq_sec_thread *sec_thread = container_of(work_item,
							  struct cmdq_sec_thread, timeout_work);
	struct cmdq_sec *cmdq = container_of(sec_thread->dev, struct cmdq_sec, dev);
	struct cmdq_task *task;
	struct cmdq_sec_task *sec_task;
	unsigned long flags;
	u64 duration;
	u32 cookie;

	mutex_lock(&cmdq->exec_lock);

	spin_lock_irqsave(&sec_thread->thread.chan->lock, flags);
	if (list_empty(&sec_thread->thread.task_busy_list)) {
		dev_err(&cmdq->dev, "thread:%u task_list is empty", sec_thread->idx);
		spin_unlock_irqrestore(&sec_thread->thread.chan->lock, flags);
		goto done;
	}

	task = list_first_entry(&sec_thread->thread.task_busy_list,
				struct cmdq_task, list_entry);
	sec_task = container_of(task, struct cmdq_sec_task, task);
	duration = div_u64(sched_clock() - sec_task->trigger, 1000000);
	if (duration < sec_thread->timeout_ms) {
		mod_timer(&sec_thread->timeout, jiffies +
			  msecs_to_jiffies(sec_thread->timeout_ms - duration));
		spin_unlock_irqrestore(&sec_thread->thread.chan->lock, flags);
		goto done;
	}

	cookie = cmdq_sec_get_cookie(cmdq, sec_thread->idx);
	spin_unlock_irqrestore(&sec_thread->thread.chan->lock, flags);

	dev_err(&cmdq->dev, "%s duration:%llu cookie:%u thread:%u",
		__func__, duration, cookie, sec_thread->idx);
	cmdq_sec_irq_handler(sec_thread, cookie, -ETIMEDOUT);

done:
	mutex_unlock(&cmdq->exec_lock);
}

static int cmdq_sec_mbox_startup(struct mbox_chan *chan)
{
	struct cmdq_thread *thread = (struct cmdq_thread *)chan->con_priv;
	struct cmdq_sec_thread *sec_thread = container_of(thread,
							  struct cmdq_sec_thread, thread);
	char name[20];

	snprintf(name, sizeof(name), "task_exec_wq_%u", sec_thread->idx);
	sec_thread->task_exec_wq = create_singlethread_workqueue(name);

	return 0;
}

static int cmdq_sec_mbox_flush(struct mbox_chan *chan, unsigned long timeout)
{
	struct cmdq_thread *thread = (struct cmdq_thread *)chan->con_priv;
	struct cmdq_sec_thread *sec_thread = container_of(thread,
							  struct cmdq_sec_thread, thread);
	struct cmdq_sec *cmdq = container_of(sec_thread->dev, struct cmdq_sec, dev);
	u32 cookie = 0;

	mutex_lock(&cmdq->exec_lock);

	if (list_empty(&thread->task_busy_list)) {
		mutex_unlock(&cmdq->exec_lock);
		return 0;
	}

	cookie = cmdq_sec_get_cookie(cmdq, sec_thread->idx);
	if (cookie >= sec_thread->wait_cookie && sec_thread->task_cnt > 0)
		cmdq_sec_irq_handler(sec_thread, cookie, -ECONNABORTED);

	mutex_unlock(&cmdq->exec_lock);
	return 0;
}

static void cmdq_sec_mbox_shutdown(struct mbox_chan *chan)
{
	cmdq_sec_mbox_flush(chan, 0);
}

static const struct mbox_chan_ops cmdq_sec_mbox_chan_ops = {
	.send_data = cmdq_sec_mbox_send_data,
	.startup = cmdq_sec_mbox_startup,
	.shutdown = cmdq_sec_mbox_shutdown,
	.flush = cmdq_sec_mbox_flush,
};

struct cmdq_sec_mailbox cmdq_sec_mbox = {
	.ops = &cmdq_sec_mbox_chan_ops,
};

static int cmdq_sec_probe(struct platform_device *pdev)
{
	int i;
	struct cmdq_sec *cmdq;
	struct device *dev = &pdev->dev;
	struct resource *res;

	cmdq = devm_kzalloc(dev, sizeof(*cmdq), GFP_KERNEL);
	if (!cmdq)
		return -ENOMEM;

	cmdq->dev = pdev->dev;
	cmdq->pdata = (struct gce_sec_plat *)pdev->dev.platform_data;
	if (!cmdq->pdata) {
		dev_err(dev, "no valid gce platform data!\n");
		return -EINVAL;
	}

	cmdq->base = cmdq->pdata->base;
	res = platform_get_resource(to_platform_device(cmdq->pdata->mbox->dev),
				    IORESOURCE_MEM, 0);
	if (IS_ERR(cmdq->base)) {
		dev_err(dev, "devm_platform_get_and_ioremap_resource failed!\n");
		return PTR_ERR(cmdq->base);
	}

	cmdq->base_pa = res->start;

	cmdq->sec_thread = devm_kcalloc(dev, cmdq->pdata->secure_thread_nr,
					sizeof(*cmdq->sec_thread), GFP_KERNEL);
	if (!cmdq->sec_thread)
		return -ENOMEM;

	mutex_init(&cmdq->exec_lock);
	for (i = 0; i < cmdq->pdata->secure_thread_nr; i++) {
		u32  idx = i + cmdq->pdata->secure_thread_min;

		cmdq->sec_thread[i].dev = &cmdq->dev;
		cmdq->sec_thread[i].thread.idx = idx;
		cmdq->sec_thread[i].idx = cmdq->sec_thread[i].thread.idx;
		cmdq->sec_thread[i].thread.base = cmdq->base + CMDQ_THR_BASE + CMDQ_THR_SIZE * idx;
		cmdq->sec_thread[i].timeout_ms = CMDQ_TIMEOUT_DEFAULT;
		INIT_LIST_HEAD(&cmdq->sec_thread[i].thread.task_busy_list);
		cmdq->pdata->mbox->chans[idx].con_priv = (void *)&cmdq->sec_thread[i].thread;
		dev_dbg(dev, "re-assign chans[%d] as secure thread\n", idx);
		timer_setup(&cmdq->sec_thread[i].timeout, cmdq_sec_thread_timeout, 0);
		INIT_WORK(&cmdq->sec_thread[i].timeout_work, cmdq_sec_task_timeout_work);
	}

	cmdq->notify_wq = create_singlethread_workqueue("mtk_cmdq_sec_notify_wq");
	cmdq->timeout_wq = create_singlethread_workqueue("mtk_cmdq_sec_timeout_wq");

	cmdq->shared_mem = devm_kzalloc(dev, sizeof(*cmdq->shared_mem), GFP_KERNEL);
	if (!cmdq->shared_mem)
		return -ENOMEM;

	cmdq->shared_mem->va = dma_alloc_coherent(dev, PAGE_SIZE,
						  &cmdq->shared_mem->pa, GFP_KERNEL);
	cmdq->shared_mem->size = PAGE_SIZE;

	platform_set_drvdata(pdev, cmdq);

	return 0;
}

static int cmdq_sec_remove(struct platform_device *pdev)
{
	struct cmdq_sec *cmdq = platform_get_drvdata(pdev);

	if (cmdq->context)
		cmdq_sec_free_wsm(&cmdq->context->tee_ctx, &cmdq->context->iwc_msg);

	return 0;
}

static struct platform_driver cmdq_sec_drv = {
	.probe = cmdq_sec_probe,
	.remove = cmdq_sec_remove,
	.driver = {
		.name = "mtk-cmdq-sec",
	},
};

static int __init cmdq_sec_init(void)
{
	return platform_driver_register(&cmdq_sec_drv);
}

static void __exit cmdq_sec_exit(void)
{
	platform_driver_unregister(&cmdq_sec_drv);
}

module_init(cmdq_sec_init);
module_exit(cmdq_sec_exit);

MODULE_LICENSE("GPL");
