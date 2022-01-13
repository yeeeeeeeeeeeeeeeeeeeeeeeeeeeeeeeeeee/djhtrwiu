<<<<<<< HEAD   (bb0380 CHROMIUM: iwl7000: Fix MCC set country command)
=======
// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 */

#include <linux/arm-smccc.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/iommu.h>
#include <linux/iopoll.h>
#include <linux/irq.h>
#include <linux/module.h>
#include <linux/remoteproc.h>
#include <linux/time64.h>
#include <linux/of_platform.h>
#include <linux/pm_domain.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc/mtk-apu.h>
#include <linux/remoteproc/mtk-apu-config.h>
#include <linux/sched/clock.h>
#include <linux/soc/mediatek/mtk_sip_svc.h>
#include <linux/time64.h>
#include <linux/workqueue.h>

/* cmd */
enum {
	DPIDLE_CMD_LOCK_IPI = 0x5a00,
	DPIDLE_CMD_UNLOCK_IPI = 0x5a01,
	DPIDLE_CMD_PDN_UNLOCK = 0x5a02,
};

/* ack */
enum {
	DPIDLE_ACK_OK = 0,
	DPIDLE_ACK_LOCK_BUSY,
	DPIDLE_ACK_POWER_DOWN_FAIL,
};

static struct work_struct *apu_pwr_work;
static struct workqueue_struct *apu_pwr_wq;

static const struct apu_ipi mt81xx_ipi_attrs[APU_IPI_MAX] = {
		   [APU_IPI_INIT] = {
			   .name = "init",
			   .direction = IPI_APU_INITIATE,
			   .ack = IPI_WITHOUT_ACK,
		   },
		   [APU_IPI_NS_SERVICE] = {
			   .name = "name-service",
			   .direction = IPI_APU_INITIATE,
			   .ack = IPI_WITHOUT_ACK,
		   },
		   [APU_IPI_DEEP_IDLE] = {
			   .name = "deep_idle",
			   .direction = IPI_APU_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_CTRL_RPMSG] = {
			   .name = "apu-ctrl-rpmsg",
			   .direction = IPI_APU_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_MIDDLEWARE] = {
			   .name = "apu-mdw-rpmsg",
			   .direction = IPI_HOST_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_REVISER_RPMSG] = {
			   .name = "apu-reviser-rpmsg",
			   .direction = IPI_HOST_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_PWR_TX] = {
			   .name = "apupwr-tx-rpmsg",
			   .direction = IPI_HOST_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_PWR_RX] = {
			   .name = "apupwr-rx-rpmsg",
			   .direction = IPI_APU_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_MDLA_TX] = {
			   .name = "mdla-tx-rpmsg",
			   .direction = IPI_HOST_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_MDLA_RX] = {
			   .name = "mdla-rx-rpmsg",
			   .direction = IPI_APU_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_TIMESYNC] = {
			   .name = "apu-timesync",
			   .direction = IPI_APU_INITIATE,
			   .ack = IPI_WITH_ACK,
		   },
		   [APU_IPI_EDMA_TX] = {
			   .name = "apu-edma-rpmsg",
			   .direction = IPI_HOST_INITIATE,
			   .ack = IPI_WITHOUT_ACK,
		   },
		   [APU_IPI_MNOC_TX] = {
			   .name = "apu-mnoc-rpmsg",
			   .direction = IPI_HOST_INITIATE,
			   .ack = IPI_WITHOUT_ACK,
		   },
};

static void apu_reset_mcu(struct mtk_apu *apu)
{
	u32 reg;

	/* assert mcu reset */
	reg = ioread32(apu->md32_sysctrl);
	iowrite32(reg & ~0x1, apu->md32_sysctrl);
	mdelay(10);
	iowrite32(reg | 0x1, apu->md32_sysctrl);
}

static int apu_start_mcu(struct mtk_apu *apu)
{
	struct arm_smccc_res ares;

	iowrite32(0xEA9, apu->md32_sysctrl);
	arm_smccc_smc(MTK_SIP_APUSYS_CONTROL, MTK_SIP_APU_START_MCU,
		      0, 0, 0, 0, 0, 0, &ares);
	if (ares.a0)
		dev_err(apu->dev, "start mcu fail: %lu\n", ares.a0);

	return 0;
}

static int apu_stop_mcu(struct mtk_apu *apu)
{
	struct arm_smccc_res ares;

	arm_smccc_smc(MTK_SIP_APUSYS_CONTROL, MTK_SIP_APU_STOP_MCU,
		      0, 0, 0, 0, 0, 0, &ares);
	if (ares.a0)
		dev_err(apu->dev, "stop mcufail: %lu\n", ares.a0);

	return 0;
}

static int mt81xx_rproc_start(struct mtk_apu *apu)
{
	apu_reset_mcu(apu);
	apu_start_mcu(apu);

	return 0;
}

static int mt81xx_rproc_resume(struct mtk_apu *apu)
{
	apu_start_mcu(apu);

	return 0;
}

static int mt81xx_rproc_stop(struct mtk_apu *apu)
{
	unsigned long flags;

	spin_lock_irqsave(&apu->reg_lock, flags);
	/* disable apu wdt */
	iowrite32(ioread32(apu->apu_wdt + WDT_CTRL0) & ~WDT_EN,
		  apu->apu_wdt + WDT_CTRL0);
	/* clear wdt interrupt */
	iowrite32(0x1, apu->apu_wdt);
	spin_unlock_irqrestore(&apu->reg_lock, flags);

	/* Hold runstall */
	apu_stop_mcu(apu);
	return 0;
}

static int mt81xx_apu_power_on(struct mtk_apu *apu)
{
	int ret;

	ret = pm_runtime_get_sync(apu->dev);
	if (ret < 0) {
		dev_info(apu->dev,
			 "%s: call to get_sync(dev) failed, ret=%d\n",
			 __func__, ret);
		return ret;
	}

	return 0;
}

static int mt81xx_apu_power_off(struct mtk_apu *apu)
{
	int ret, timeout;
	u32 val;

	/* wait remote power state */
	ret = readl_relaxed_poll_timeout(apu->apu_mbox + REG_MBOX_SPARE(6, 3),
					 val,
					 (val & BIT(0)),
					 10, 25000);
	if (ret) {
		dev_err(apu->dev, "Remote WFI not ready\n");
		return ret;
	}

	ret = pm_runtime_put_sync(apu->dev);
	if (ret) {
		dev_info(apu->dev,
			 "%s: call to put_sync(dev) failed, ret=%d\n",
			 __func__, ret);
		goto error_genpd;
	}

	/* polling APU TOP rpm state till suspended */
	dev_info(apu->dev, "start polling power off\n");
	timeout = 500;
	while (apu->top_genpd && timeout-- > 0)
		msleep(20);
	if (timeout <= 0) {
		dev_info(apu->dev, "%s: polling power off timeout!!\n",
			 __func__);
		apu_ipi_unlock(apu);
		WARN_ON(0);
		ret = -ETIMEDOUT;
		goto error_genpd;
	}

	dev_info(apu->dev, "polling power done\n");

	return 0;

error_genpd:
	pm_runtime_get_sync(apu->dev);

	return ret;
}

static int mt81xx_apu_memmap_init(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	struct platform_device *pdev = to_platform_device(dev);
	struct resource *res;

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "apu_mbox");
	if (!res) {
		dev_info(dev, "%s: apu_mbox get resource fail\n", __func__);
		return -ENODEV;
	}
	apu->apu_mbox = ioremap(res->start, res->end - res->start + 1);
	if (IS_ERR((void const *)apu->apu_mbox)) {
		dev_info(dev, "%s: apu_mbox remap base fail\n", __func__);
		return -ENOMEM;
	}

	res = platform_get_resource_byname(pdev,
					   IORESOURCE_MEM, "md32_sysctrl");
	if (!res) {
		dev_info(dev, "%s: md32_sysctrl get resource fail\n", __func__);
		return -ENODEV;
	}
	apu->md32_sysctrl = ioremap(res->start, res->end - res->start + 1);
	if (IS_ERR((void const *)apu->md32_sysctrl)) {
		dev_info(dev, "%s: md32_sysctrl remap base fail\n", __func__);
		return -ENOMEM;
	}

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "apu_wdt");
	if (!res) {
		dev_info(dev, "%s: apu_wdt get resource fail\n", __func__);
		return -ENODEV;
	}
	apu->apu_wdt = ioremap(res->start, res->end - res->start + 1);
	if (IS_ERR((void const *)apu->apu_wdt)) {
		dev_info(dev, "%s: apu_wdt remap base fail\n", __func__);
		return -ENOMEM;
	}

#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
	apu->md32_debug_apb = ioremap(0x0d19c000, 0x1000);
	if (IS_ERR((void const *)apu->md32_debug_apb)) {
		dev_info(dev, "%s: md32_debug_apb remap base fail\n", __func__);
		return -ENOMEM;
	}

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "md32_tcm");
	if (!res) {
		dev_info(dev, "%s: md32_tcm get resource fail\n", __func__);
		return -ENODEV;
	}
	apu->md32_tcm = ioremap_wc(res->start, res->end - res->start + 1);
	if (IS_ERR((void const *)apu->md32_tcm)) {
		dev_info(dev, "%s: md32_tcm remap base fail\n", __func__);
		return -ENOMEM;
	}
#endif

	return 0;
}

static void mt81xx_apu_memmap_remove(struct mtk_apu *apu)
{
#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
	iounmap(apu->md32_tcm);
	iounmap(apu->md32_debug_apb);
#endif
	iounmap(apu->apu_wdt);
	iounmap(apu->md32_sysctrl);
	iounmap(apu->apu_mbox);
}

static void *apu_da_to_va(struct rproc *rproc, u64 da, size_t len,
			  bool *is_iomem)
{
	void *ptr = NULL;
	struct mtk_apu *apu = (struct mtk_apu *)rproc->priv;

	if (da >= DRAM_OFFSET && da < DRAM_OFFSET + CODE_BUF_SIZE) {
		ptr = apu->code_buf + (da - DRAM_OFFSET);
	} else {
		dev_err(apu->dev, "%s: invalid da: da = 0x%llx, len = %zu\n",
			__func__, da, len);
	}
	return ptr;
}

static int apu_run(struct rproc *rproc)
{
	struct mtk_apu *apu = (struct mtk_apu *)rproc->priv;
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;
	struct device *dev = apu->dev;
	struct apu_run *run = &apu->run;
	struct timespec64 begin, end, delta;
	int ret;

	pm_runtime_get_sync(apu->dev);
	hw_ops->start(apu);

	/* check if boot success */
	ktime_get_ts64(&begin);
	ret = wait_event_interruptible_timeout(run->wq,
					       run->signaled,
					       msecs_to_jiffies(10000));
	ktime_get_ts64(&end);
	if (ret == 0) {
		dev_info(dev, "APU initialization timeout!!\n");
		ret = -ETIME;
		goto stop;
	}
	if (ret == -ERESTARTSYS) {
		dev_info(dev, "wait APU interrupted by a signal!!\n");
		goto stop;
	}

	apu->boot_done = true;
	delta = timespec64_sub(end, begin);
	dev_info(dev, "APU uP boot success. boot time: %llu s, %llu ns\n",
		 (u64)delta.tv_sec, (u64)delta.tv_nsec);

	return 0;

stop:
	hw_ops->stop(apu);

	return ret;
}

static int apu_start(struct rproc *rproc)
{
	return apu_run(rproc);
}

static int apu_attach(struct rproc *rproc)
{
	return apu_run(rproc);
}

static int apu_stop(struct rproc *rproc)
{
	struct mtk_apu *apu = (struct mtk_apu *)rproc->priv;
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;

	hw_ops->stop(apu);

	return 0;
}

static const struct rproc_ops apu_ops = {
	.start		= apu_start,
	.stop		= apu_stop,
	.attach		= apu_attach,
	.da_to_va	= apu_da_to_va,
};

#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
static void apu_deepidle_pwron_dbg_fn(struct work_struct *work)
{
	struct mtk_apu *apu = container_of(work, struct mtk_apu, pwron_dbg_wk);
	struct device *dev = apu->dev;
	int i;

	dev_info(dev, "mbox dummy= 0x%08x 0x%08x 0x%08x 0x%08x\n",
		 ioread32(apu->apu_mbox + REG_MBOX_SPARE(0, 0)),
		 ioread32(apu->apu_mbox + REG_MBOX_SPARE(0, 1)),
		 ioread32(apu->apu_mbox + REG_MBOX_SPARE(0, 2)),
		 ioread32(apu->apu_mbox + REG_MBOX_SPARE(0, 3)));

	usleep_range(0, 1000);
	for (i = 0; i < 5; i++) {
		dev_info(apu->dev, "apu boot: pc=%08x, sp=%08x\n",
			 ioread32(apu->md32_sysctrl + MD32_MON_PC),
			 ioread32(apu->md32_sysctrl + MD32_MON_SP));
		usleep_range(0, 1000);
	}

	dev_info(dev, "%s: MD32_SYS_CTRL = 0x%x\n",
		 __func__, ioread32(apu->md32_sysctrl + MD32_SYS_CTRL));
}
#endif

static int apu_deepidle_send_ack(struct mtk_apu *apu, u32 cmd, u32 ack)
{
	struct dpidle_msg msg;
	int ret;

	msg.cmd = cmd;
	msg.ack = ack;
	ret = apu_ipi_send(apu, APU_IPI_DEEP_IDLE, &msg, sizeof(msg), 0);
	if (ret)
		dev_info(apu->dev,
			 "%s: failed to send ack msg, ack=%d, ret=%d\n",
			 __func__, ack, ret);

	return ret;
}

static void apu_deepidle_work_func(struct work_struct *work)
{
	struct mtk_apu *apu = container_of(work, struct mtk_apu, deepidle_work);
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;
	struct dpidle_msg *msg = &apu->recv_msg;
	int ret;

	switch (msg->cmd) {
	case DPIDLE_CMD_LOCK_IPI:
		ret = apu_ipi_lock(apu);
		if (ret) {
			dev_info(apu->dev, "%s: failed to lock IPI, ret=%d\n",
				 __func__, ret);
			apu_deepidle_send_ack(apu, DPIDLE_CMD_LOCK_IPI,
					      DPIDLE_ACK_LOCK_BUSY);
			return;
		}
		apu_deepidle_send_ack(apu, DPIDLE_CMD_LOCK_IPI,
				      DPIDLE_ACK_OK);
		break;

	case DPIDLE_CMD_UNLOCK_IPI:
		apu_ipi_unlock(apu);
		apu_deepidle_send_ack(apu, DPIDLE_CMD_UNLOCK_IPI,
				      DPIDLE_ACK_OK);
		break;

	case DPIDLE_CMD_PDN_UNLOCK:
		apu_deepidle_send_ack(apu, DPIDLE_CMD_PDN_UNLOCK,
				      DPIDLE_ACK_OK);
		ret = hw_ops->power_off(apu);
		if (ret) {
			dev_info(apu->dev, "failed to power off ret=%d\n", ret);
			apu_ipi_unlock(apu);
			WARN_ON(0);
			return;
		}
		apu_ipi_unlock(apu);
		break;

	default:
		dev_info(apu->dev, "unknown cmd %x\n", msg->cmd);
		break;
	}
}

static void apu_deepidle_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_apu *apu = (struct mtk_apu *)priv;

	memcpy(&apu->recv_msg, data, len);
	queue_work(apu->apu_deepidle_workq, &apu->deepidle_work);
}

static int apu_deepidle_init(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	int ret;

	apu->apu_deepidle_workq = alloc_workqueue("apu_deepidle",
						  WQ_UNBOUND | WQ_HIGHPRI, 0);
	if (!apu->apu_deepidle_workq) {
		dev_info(apu->dev, "%s: failed to allocate rq for deep idle\n",
			 __func__);
		return -ENOMEM;
	}
	INIT_WORK(&apu->deepidle_work, apu_deepidle_work_func);

	ret = apu_ipi_register(apu, APU_IPI_DEEP_IDLE,
			       apu_deepidle_ipi_handler, apu);
	if (ret) {
		dev_info(dev,
			 "%s: failed to register deepidle ipi, ret=%d\n",
			 __func__, ret);
	}
#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
	INIT_WORK(&apu->pwron_dbg_wk, apu_deepidle_pwron_dbg_fn);
#endif

	return ret;
}

static void apu_deepidle_exit(struct mtk_apu *apu)
{
#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
	flush_work(&apu->pwron_dbg_wk);
#endif
	apu_ipi_unregister(apu, APU_IPI_DEEP_IDLE);
	if (apu->apu_deepidle_workq)
		destroy_workqueue(apu->apu_deepidle_workq);
}

void apu_deepidle_power_on_aputop(struct mtk_apu *apu)
{
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;
	struct timespec64 sync_ts;

	if (pm_runtime_suspended(apu->dev)) {
		ktime_get_ts64(&sync_ts);
		apu->conf_buf->time_offset = sync_ts.tv_sec * NSEC_PER_SEC + sync_ts.tv_nsec;
		hw_ops->power_on(apu);

	#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
		schedule_work(&apu->pwron_dbg_wk);
	#endif
	}
}

static void apu_timesync_work_func(struct work_struct *work)
{
	struct mtk_apu *apu = container_of(work, struct mtk_apu, timesync_work);
	int ret;
	struct timespec64 sync_ts;

	ktime_get_ts64(&sync_ts);
	apu->timesync_stamp = sync_ts.tv_sec * NSEC_PER_SEC + sync_ts.tv_nsec;
	ret = apu_ipi_send(apu, APU_IPI_TIMESYNC, &apu->timesync_stamp,
			   sizeof(u64), 0);
	if (ret) {
		dev_err(apu->dev, "timsync ipi fail(%d)\n", ret);
		return;
	}
}

static void apu_timesync_handler(void *data, u32 len, void *priv)
{
	struct mtk_apu *apu = (struct mtk_apu *)priv;

	queue_work(apu->timesync_wq, &apu->timesync_work);
}

static int apu_timesync_init(struct mtk_apu *apu)
{
	int ret;

	apu->timesync_wq = alloc_workqueue("apu_timesync",
					   WQ_UNBOUND | WQ_HIGHPRI, 0);
	if (!apu->timesync_wq) {
		dev_info(apu->dev, "%s: failed to allocate wq for timesync\n",
			 __func__);
		return -ENOMEM;
	}
	INIT_WORK(&apu->timesync_work, apu_timesync_work_func);

	ret = apu_ipi_register(apu, APU_IPI_TIMESYNC, apu_timesync_handler,
			       apu);
	if (ret) {
		dev_info(apu->dev, "%s: failed to register IPI\n", __func__);
		destroy_workqueue(apu->timesync_wq);
		apu->timesync_wq = NULL;
		return ret;
	}

	pr_info("%s %d\n", __func__, __LINE__);
	return 0;
}

static void apu_timesync_remove(struct mtk_apu *apu)
{
	apu_ipi_unregister(apu, APU_IPI_TIMESYNC);

	if (apu->timesync_wq)
		destroy_workqueue(apu->timesync_wq);
}

static irqreturn_t apu_wdt_isr(int irq, void *private_data)
{
	unsigned long flags;
	struct mtk_apu *apu = (struct mtk_apu *)private_data;
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;

	spin_lock_irqsave(&apu->reg_lock, flags);
	if (hw_ops->cg_gating)
		hw_ops->cg_gating(apu);

	/* disable apu wdt */
	iowrite32(ioread32(apu->apu_wdt + WDT_CTRL0) & ~WDT_EN,
		  apu->apu_wdt + WDT_CTRL0);
	/* clear wdt interrupt */
	iowrite32(0x1, apu->apu_wdt);
	spin_unlock_irqrestore(&apu->reg_lock, flags);
	disable_irq_nosync(apu->wdt_irq_number);

#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
	schedule_work(&apu->coredump_work);
#endif

	return IRQ_HANDLED;
}

static int apu_excep_init(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	struct platform_device *pdev = to_platform_device(dev);
	u32 irq_type = irq_get_trigger_type(apu->wdt_irq_number);
	int ret = 0;

	apu->wdt_irq_number = platform_get_irq_byname(pdev, "apu_wdt");
	ret = devm_request_irq(dev, apu->wdt_irq_number, apu_wdt_isr,
			       irq_type, "apusys_wdt", apu);
	if (ret < 0)
		dev_err(dev, "%s Failed to request irq %d: %d\n",
			__func__, apu->wdt_irq_number, ret);

	return ret;
}

static void apu_excep_remove(struct mtk_apu *apu)
{
	unsigned long flags;

	spin_lock_irqsave(&apu->reg_lock, flags);
	/* disable apu wdt */
	iowrite32(ioread32(apu->apu_wdt + WDT_CTRL0) & ~WDT_EN,
		  apu->apu_wdt + WDT_CTRL0);
	/* clear wdt interrupt */
	iowrite32(0x1, apu->apu_wdt);
	spin_unlock_irqrestore(&apu->reg_lock, flags);
	disable_irq(apu->wdt_irq_number);
}

#define CONFIG_SIZE (round_up(sizeof(struct config_v1), PAGE_SIZE))
static void apu_config_user_ptr_init(const struct mtk_apu *apu)
{
	struct config_v1 *config;
	struct config_v1_entry_table *entry_table;

	if (!apu || !apu->conf_buf) {
		pr_err("%s: error\n", __func__);
		return;
	}

	config = apu->conf_buf;
	config->header_magic = 0xc0de0101;
	config->header_rev = 0x1;
	config->entry_offset = offsetof(struct config_v1, entry_tbl);
	config->config_size = sizeof(struct config_v1);

	entry_table = (struct config_v1_entry_table *)((void *)config +
		config->entry_offset);

	entry_table->user_entry[0] = offsetof(struct config_v1, user0_data);
	entry_table->user_entry[1] = offsetof(struct config_v1, user1_data);
	entry_table->user_entry[2] = offsetof(struct config_v1, user2_data);
	entry_table->user_entry[3] = offsetof(struct config_v1, user3_data);
	entry_table->user_entry[4] = offsetof(struct config_v1, user4_data);
}

static int apu_config_setup(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	unsigned long flags;
	int ret;
	struct timespec64 sync_ts;

	apu->conf_buf = dma_alloc_coherent(apu->dev, CONFIG_SIZE,
					   &apu->conf_da, GFP_KERNEL);

	if (!apu->conf_buf || apu->conf_da == 0) {
		dev_info(dev, "%s: dma_alloc_coherent fail\n", __func__);
		return -ENOMEM;
	}
	memset(apu->conf_buf, 0, CONFIG_SIZE);

	apu_config_user_ptr_init(apu);
	spin_lock_irqsave(&apu->reg_lock, flags);
	iowrite32((u32)apu->conf_da, apu->apu_mbox + HOST_CONFIG_ADDR);
	spin_unlock_irqrestore(&apu->reg_lock, flags);

	ktime_get_ts64(&sync_ts);
	apu->conf_buf->time_offset = sync_ts.tv_sec * NSEC_PER_SEC + sync_ts.tv_nsec;
	ret = apu_ipi_config_init(apu);
	if (ret) {
		dev_info(dev, "apu ipi config init failed\n");
		goto out;
	}

#if IS_ENABLED(CONFIG_MTK_APU_VPU)
	ret = vpu_set_init_info(apu->dev, apu->conf_buf);
	if (ret) {
		dev_err(apu->dev, "apu vpu config init failed\n");
		goto out;
	}
#endif

	ret = sw_logger_config_init(apu->conf_buf);
	if (ret) {
		dev_err(dev, "sw logger config init failed\n");
		goto err_sw_logger;
	}

	return 0;

err_sw_logger:
	apu_ipi_config_remove(apu);
out:
	return ret;
}

static void apu_config_remove(struct mtk_apu *apu)
{
	sw_logger_config_remove();
#if IS_ENABLED(CONFIG_MTK_APU_VPU)
	vpu_init_info_remove();
#endif
	apu_ipi_config_remove(apu);
	dma_free_coherent(apu->dev, CONFIG_SIZE,
			  apu->conf_buf, apu->conf_da);
}

static int apu_dram_boot_init(struct mtk_apu *apu)
{
	struct device *dev = apu->dev;
	int ret = 0;
	int map_sg_sz = 0;
	void *domain;
	struct sg_table sgt;
	phys_addr_t pa;
	u32 boundary;
	u64 iova;

	domain = iommu_get_domain_for_dev(apu->dev);
	if (!domain) {
		dev_err(dev, "%s: iommu_get_domain_for_dev fail\n",
			__func__);
		return -ENOMEM;
	}

	/* Allocate code buffer */
	apu->code_buf = dma_alloc_coherent(apu->dev, CODE_BUF_SIZE,
					   &apu->code_da, GFP_KERNEL);
	if (!apu->code_buf || apu->code_da == 0) {
		dev_err(dev, "%s: dma_alloc_coherent fail\n", __func__);
		return -ENOMEM;
	}
	memset(apu->code_buf, 0, CODE_BUF_SIZE);
	boundary = (u32)upper_32_bits(apu->code_da);
	iova = CODE_BUF_DA | ((u64)boundary << 32);

	/* Convert IOVA to sgtable */
	sgt.sgl = NULL;
	ret = dma_get_sgtable(apu->dev, &sgt, apu->code_buf,
			      apu->code_da, CODE_BUF_SIZE);
	if (ret < 0 || !sgt.sgl) {
		dev_err(dev, "get sgtable fail\n");
		return -EINVAL;
	}

	/* Map sg_list to MD32_BOOT_ADDR */
	map_sg_sz = iommu_map_sg(domain, iova, sgt.sgl,
				 sgt.nents, IOMMU_READ | IOMMU_WRITE);
	if (map_sg_sz != CODE_BUF_SIZE)
		return -EINVAL;

	pa = iommu_iova_to_phys(domain, iova + CODE_BUF_SIZE - SZ_4K);
	if (!pa)
		ret = -EPERM;

	return ret;
}

static void apu_dram_boot_remove(struct mtk_apu *apu)
{
	void *domain = iommu_get_domain_for_dev(apu->dev);
	u32 boundary = (u32)upper_32_bits(apu->code_da);
	u64 iova = CODE_BUF_DA | ((u64)boundary << 32);

	if (domain)
		iommu_unmap(domain, iova, CODE_BUF_SIZE);

	dma_free_coherent(apu->dev, CODE_BUF_SIZE, apu->code_buf, apu->code_da);
}

static void apu_power_work_fn(struct work_struct *work)
{
	struct mtk_apu *apu = container_of(work, struct mtk_apu, pwr_work);
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;

	if (!apu->boot_done) {
		pr_info("%s: uP not boot yet, skip pm nfy\n", __func__);
		return;
	}
	hw_ops->stop(apu);
}

static int apu_power_genpd_notifier(struct notifier_block *nb,
				    unsigned long event, void *data)
{
	struct mtk_apu *apu = container_of(apu_pwr_work,
					   struct mtk_apu, pwr_work);

	switch (event) {
	case GENPD_NOTIFY_OFF:
		apu->top_genpd = false;
		pr_info("%s: apu top off\n", __func__);
		queue_work(apu_pwr_wq, apu_pwr_work);
		break;
	case GENPD_NOTIFY_ON:
		apu->top_genpd = true;
		pr_info("%s: apu top on\n", __func__);
		break;
	default:
		break;
	}

	return NOTIFY_OK;
}

static struct notifier_block apu_genpd_nb = {
	.notifier_call = apu_power_genpd_notifier,
};

static int apu_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct rproc *rproc;
	struct mtk_apu *apu;
	struct mtk_apu_platdata *data;
	struct mtk_apu_hw_ops *hw_ops;
	char *fw_name = "mrv.elf";
	int ret = 0;

	data = (struct mtk_apu_platdata *)of_device_get_match_data(dev);
	if (!data) {
		dev_info(dev, "%s: of_device_get_match_data fail\n", __func__);
		return -EINVAL;
	}
	hw_ops = &data->ops;

	rproc = rproc_alloc(dev,
			    np->name,
			    &apu_ops,
			    fw_name,
			    sizeof(struct mtk_apu));

	if (!rproc) {
		dev_info(dev, "unable to allocate remoteproc\n");
		return -ENOMEM;
	}

	if (data->flags & F_AUTO_BOOT)
		rproc->auto_boot = true;
	else
		rproc->auto_boot = false;

	apu = (struct mtk_apu *)rproc->priv;
	apu->rproc = rproc;
	apu->dev = dev;
	apu->platdata = data;
	platform_set_drvdata(pdev, apu);
	spin_lock_init(&apu->reg_lock);

	/* detect mandaotry platform data*/
	if (!hw_ops->apu_memmap_init || !hw_ops->apu_memmap_remove ||
	    !hw_ops->start || !hw_ops->stop ||
	    !hw_ops->power_on || !hw_ops->power_off ||
	    !apu->platdata->ipi_attrs) {
		WARN_ON(1);
		return -EINVAL;
	}

	pm_runtime_enable(&pdev->dev);
	pm_runtime_get_sync(&pdev->dev);

	ret = dma_set_mask_and_coherent(apu->dev, DMA_BIT_MASK(64));
	if (ret) {
		pr_info("%s: dma_set_mask_and_coherent fail(%d)\n",
			__func__, ret);
		goto out_free_rproc;
	}

	ret = hw_ops->apu_memmap_init(apu);
	if (ret)
		goto remove_apu_memmap;

	ret = apu_config_setup(apu);
	if (ret)
		goto remove_apu_config_setup;

	ret = apu_dram_boot_init(apu);
	if (ret)
		goto remove_apu_dram_boot;

	ret = apu_ipi_init(pdev, apu);
	if (ret)
		goto remove_apu_ipi;

	if (data->flags & F_AUTO_BOOT) {
		ret = apu_deepidle_init(apu);
		if (ret < 0)
			goto remove_apu_deepidle;
	}

	ret = apu_timesync_init(apu);
	if (ret)
		goto remove_apu_timesync;

#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
	ret = apu_coredump_init(apu);
	if (ret)
		goto remove_apu_coredump;

	ret = apu_procfs_init(pdev);
	if (ret)
		goto remove_apu_procfs;
#endif

	ret = apu_excep_init(apu);
	if (ret < 0)
		goto remove_apu_excep;

	if (data->flags & F_PRELOAD_FIRMWARE)
		rproc->state = RPROC_DETACHED;

	ret = rproc_add(rproc);
	if (ret < 0) {
		dev_info(dev, "boot fail ret:%d\n", ret);
		goto remove_apu_excep;
	}

	if (hw_ops->init) {
		ret = hw_ops->init(apu);
		if (ret)
			goto del_rproc;
	}

	apu_pwr_wq = alloc_workqueue("apu_pwr_wq",
				     WQ_UNBOUND | WQ_HIGHPRI, 0);
	if (!apu_pwr_wq) {
		dev_info(dev, "%s: failed to allocate wq for rv power\n",
			 __func__);
		goto del_rproc;
	}
	INIT_WORK(&apu->pwr_work, apu_power_work_fn);
	apu_pwr_work = &apu->pwr_work;

	pm_runtime_put_sync(&pdev->dev);
	dev_pm_genpd_add_notifier(dev, &apu_genpd_nb);

	return 0;

del_rproc:
	rproc_del(rproc);

remove_apu_excep:
	apu_excep_remove(apu);

#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
remove_apu_procfs:
	apu_procfs_remove(pdev);

remove_apu_coredump:
	apu_coredump_remove(apu);
#endif

remove_apu_timesync:
	apu_timesync_remove(apu);

remove_apu_deepidle:
	apu_deepidle_exit(apu);

remove_apu_ipi:
	apu_ipi_remove(apu);

remove_apu_dram_boot:
	apu_dram_boot_remove(apu);

remove_apu_config_setup:
	apu_config_remove(apu);

remove_apu_memmap:
	hw_ops->apu_memmap_remove(apu);

out_free_rproc:
	pm_runtime_put_sync(&pdev->dev);
	pm_runtime_disable(&pdev->dev);
	rproc_free(rproc);

	return ret;
}

static int apu_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_apu *apu = platform_get_drvdata(pdev);
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;

	if (hw_ops->exit)
		hw_ops->exit(apu);

	dev_pm_genpd_remove_notifier(dev);
	pm_runtime_put_sync(&pdev->dev);
	destroy_workqueue(apu_pwr_wq);
	rproc_del(apu->rproc);
	apu_deepidle_exit(apu);
	apu_excep_remove(apu);
#if IS_ENABLED(CONFIG_MTK_APU_DEBUG)
	apu_procfs_remove(pdev);
	apu_coredump_remove(apu);
#endif
	apu_timesync_remove(apu);
	apu_ipi_remove(apu);
	apu_dram_boot_remove(apu);
	apu_config_remove(apu);
	hw_ops->apu_memmap_remove(apu);
	pm_runtime_disable(dev);
	rproc_free(apu->rproc);

	return 0;
}

const struct mtk_apu_platdata mt8192_platdata = {
	.flags = F_AUTO_BOOT,
	.ipi_attrs = mt81xx_ipi_attrs,
	.ops = {
		.start = mt81xx_rproc_start,
		.stop = mt81xx_rproc_stop,
		.resume = mt81xx_rproc_resume,
		.apu_memmap_init = mt81xx_apu_memmap_init,
		.apu_memmap_remove = mt81xx_apu_memmap_remove,
		.power_on = mt81xx_apu_power_on,
		.power_off = mt81xx_apu_power_off,
	},
};

const struct mtk_apu_platdata mt8195_platdata = {
	.flags = F_AUTO_BOOT,
	.ipi_attrs = mt81xx_ipi_attrs,
	.ops = {
		.start = mt81xx_rproc_start,
		.stop = mt81xx_rproc_stop,
		.resume = mt81xx_rproc_resume,
		.apu_memmap_init = mt81xx_apu_memmap_init,
		.apu_memmap_remove = mt81xx_apu_memmap_remove,
		.power_on = mt81xx_apu_power_on,
		.power_off = mt81xx_apu_power_off,
	},
};

static const struct of_device_id apu_of_match[] = {
	{ .compatible = "mediatek,mt8192-apusys-rv", .data = &mt8192_platdata},
	{ .compatible = "mediatek,mt8195-apusys-rv", .data = &mt8195_platdata},
	{},
};
MODULE_DEVICE_TABLE(of, apu_of_match);

static int apu_runtime_suspend(struct device *dev)
{
	return 0;
}

static int apu_runtime_resume(struct device *dev)
{
	struct mtk_apu *apu = dev_get_drvdata(dev);
	struct mtk_apu_hw_ops *hw_ops = &apu->platdata->ops;

	if (!apu->boot_done)
		return 0;

	if (hw_ops->resume)
		return hw_ops->resume(apu);

	return 0;
}

static const struct dev_pm_ops apu_pm_ops = {
	SET_RUNTIME_PM_OPS(apu_runtime_suspend, apu_runtime_resume, NULL)
	SET_SYSTEM_SLEEP_PM_OPS(pm_runtime_force_suspend,
				pm_runtime_force_resume)
};

static struct platform_driver apu_driver = {
	.probe = apu_probe,
	.remove = apu_remove,
	.driver = {
		.name = "mtk-apu",
		.of_match_table = of_match_ptr(apu_of_match),
		.pm = &apu_pm_ops,
	},
};

static int __init apu_rproc_init(void)
{
	return platform_driver_register(&apu_driver);
}

static void __exit apu_rproc_exit(void)
{
	platform_driver_unregister(&apu_driver);
}

module_init(apu_rproc_init);
module_exit(apu_rproc_exit);
MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek APU control driver");
>>>>>>> CHANGE (b00da0 WIP: soc: mediatek: apu: use ktime_get_ts64 do timesync)
