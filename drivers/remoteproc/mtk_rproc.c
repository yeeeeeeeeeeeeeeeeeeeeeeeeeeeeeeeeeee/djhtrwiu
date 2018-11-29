// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.

#include <linux/clk.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/platform_data/mtk_rproc.h>
#include <linux/platform_device.h>
#include <linux/remoteproc.h>

#include "remoteproc_internal.h"

#define MT8183_SW_RSTN			0x0
#define MT8183_SW_RSTN_BIT		BIT(0)
#define MT8183_SCP_TO_HOST		0x1C
#define MT8183_SCP_IPC_INT_BIT		BIT(0)
#define MT8183_SCP_WDT_INT_BIT		BIT(8)
#define MT8183_HOST_TO_SCP		0x28
#define MT8183_HOST_IPC_INT_BIT		BIT(0)
#define MT8183_SCP_SRAM_PDN		0x402C

#define INIT_TIMEOUT_MS		2000
#define IPI_TIMEOUT_MS		2000
#define SCP_FW_VER_LEN		16

#define MAX_CODE_SIZE 0x500000

struct scp_wdt_handler {
	void (*reset_func)(void *);
	void *priv;
};

struct scp_wdt {
	struct scp_wdt_handler handler[SCP_RST_MAX];
	struct work_struct ws;
	struct workqueue_struct *wq;
};

struct scp_run {
	u32 signaled;
	char fw_ver[SCP_FW_VER_LEN];
	unsigned int dec_capability;
	unsigned int enc_capability;
	wait_queue_head_t wq;
};

struct scp_ipi_desc {
	ipi_handler_t handler;
	const char *name;
	void *priv;
};

struct mtk_rproc {
	struct device *dev;
	struct rproc *rproc;
	struct clk *clk;
	void __iomem *reg_base;
	void __iomem *sram_base;
	size_t sram_size;

	struct share_obj *recv_buf;
	struct share_obj *send_buf;
	struct scp_run run;
	struct scp_wdt wdt;
	struct mutex scp_mutex; /* for protecting mtk_rproc data structure */
	struct scp_ipi_desc ipi_desc[IPI_MAX];
	bool ipi_id_ack[IPI_MAX];
	wait_queue_head_t ack_wq;

	void __iomem *cpu_addr;
	phys_addr_t phys_addr;
	size_t dram_size;
};

/**
 * struct share_obj - SRAM buffer shared with
 *		      AP and SCP
 *
 * @id:		IPI id
 * @len:	share buffer length
 * @share_buf:	share buffer data
 */
struct share_obj {
	s32 id;
	u32 len;
	unsigned char share_buf[288];
};

int scp_ipi_register(struct platform_device *pdev,
			    enum ipi_id id,
			    ipi_handler_t handler,
			    const char *name,
			    void *priv)
{
	struct mtk_rproc *mproc = platform_get_drvdata(pdev);
	struct scp_ipi_desc *ipi_desc;

	if (!mproc) {
		dev_err(&pdev->dev, "scp device is not ready\n");
		return -EPROBE_DEFER;
	}

	if (id < 0 ||  id >= IPI_MAX || handler == NULL) {
		dev_err(&pdev->dev, "register scp ipi id %d with invalid arguments\n",
			id);
		return -EINVAL;
	} else {
		ipi_desc = mproc->ipi_desc;
		ipi_desc[id].name = name;
		ipi_desc[id].handler = handler;
		ipi_desc[id].priv = priv;
		return 0;
	}
}
EXPORT_SYMBOL_GPL(scp_ipi_register);

int scp_ipi_send(struct platform_device *pdev,
		      enum ipi_id id, void *buf,
		      unsigned int len,
		      unsigned int wait)
{
	struct mtk_rproc *mproc = platform_get_drvdata(pdev);
	struct share_obj *send_obj = mproc->send_buf;
	unsigned long timeout;
	int ret = 0;

	if (id <= IPI_SCP_INIT || id >= IPI_MAX ||
	    len > sizeof(send_obj->share_buf) || !buf) {
		dev_err(mproc->dev, "failed to send ipi message\n");
		return -EINVAL;
	}

	ret = clk_prepare_enable(mproc->clk);
	if (ret) {
		dev_err(mproc->dev, "failed to enable clock\n");
		return ret;
	}

	mutex_lock(&mproc->scp_mutex);

	 /* Wait until SCP receives the last command */
	timeout = jiffies + msecs_to_jiffies(IPI_TIMEOUT_MS);
	do {
		if (time_after(jiffies, timeout)) {
			dev_err(mproc->dev, "scp_ipi_send: IPI timeout!\n");
			ret = -EIO;
			goto mut_unlock;
		}
	} while (readl(mproc->reg_base + MT8183_HOST_TO_SCP));

	memcpy(send_obj->share_buf, buf, len);
	send_obj->len = len;
	send_obj->id = id;

	mproc->ipi_id_ack[id] = false;
	/* send the command to SCP */
	writel(MT8183_HOST_IPC_INT_BIT, mproc->reg_base + MT8183_HOST_TO_SCP);

	mutex_unlock(&mproc->scp_mutex);

	if (wait) {
		/* wait for SCP's ACK */
		timeout = msecs_to_jiffies(IPI_TIMEOUT_MS);
		ret = wait_event_timeout(mproc->ack_wq,
					 mproc->ipi_id_ack[id],
					 timeout);
		mproc->ipi_id_ack[id] = false;
		if (ret == 0) {
			dev_err(mproc->dev, "scp ipi %d ack time out !", id);
			ret = -EIO;
			goto clock_disable;
		}
	}

	return 0;

mut_unlock:
	mutex_unlock(&mproc->scp_mutex);
clock_disable:
	clk_disable_unprepare(mproc->clk);

	return ret;
}
EXPORT_SYMBOL_GPL(scp_ipi_send);

static void scp_wdt_reset_func(struct work_struct *ws)
{
	struct scp_wdt *wdt = container_of(ws, struct scp_wdt, ws);
	struct mtk_rproc *mproc = container_of(wdt, struct mtk_rproc, wdt);
	struct scp_wdt_handler *handler = wdt->handler;
	int index, val, ret;
	dev_info(mproc->dev, "scp reset\n");
	ret = clk_prepare_enable(mproc->clk);
	if (ret) {
		dev_err(mproc->dev, "[SCP] wdt enables clock failed %d\n", ret);
		return;
	}
	val = readl(mproc->reg_base + MT8183_SW_RSTN);
	val &= ~MT8183_SW_RSTN_BIT;
	writel(val, mproc->reg_base + MT8183_SW_RSTN);
	clk_disable_unprepare(mproc->clk);
	for (index = 0; index < SCP_RST_MAX; index++) {
		if (handler[index].reset_func) {
			handler[index].reset_func(handler[index].priv);
			dev_dbg(mproc->dev, "wdt handler func %d\n", index);
		}
	}
	rproc_report_crash(mproc->rproc, RPROC_WATCHDOG);
}

int scp_wdt_reg_handler(struct platform_device *pdev,
				void wdt_reset(void *),
				void *priv,
				enum rst_id id)
{
	struct mtk_rproc *mproc = platform_get_drvdata(pdev);
	struct scp_wdt_handler *handler;
	if (!mproc) {
		dev_err(&pdev->dev, "scp device is not ready\n");
		return -EPROBE_DEFER;
	}
	handler = mproc->wdt.handler;
	if (id >= 0 && id < SCP_RST_MAX && wdt_reset) {
		dev_dbg(mproc->dev, "wdt register id %d\n", id);
		mutex_lock(&mproc->scp_mutex);
		handler[id].reset_func = wdt_reset;
		handler[id].priv = priv;
		mutex_unlock(&mproc->scp_mutex);
		return 0;
	}
	dev_err(mproc->dev, "register scp wdt handler failed\n");
	return -EINVAL;
}
EXPORT_SYMBOL_GPL(scp_wdt_reg_handler);

struct platform_device *scp_get_plat_device(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *scp_node;
	struct platform_device *scp_pdev;

	scp_node = of_parse_phandle(dev->of_node, "mediatek,rproc", 0);
	if (!scp_node) {
		dev_err(dev, "can't get scp node\n");
		return NULL;
	}

	scp_pdev = of_find_device_by_node(scp_node);
	if (WARN_ON(!scp_pdev)) {
		dev_err(dev, "scp pdev failed\n");
		of_node_put(scp_node);
		return NULL;
	}

	return scp_pdev;
}
EXPORT_SYMBOL_GPL(scp_get_plat_device);

static void scp_init_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_rproc *mproc = (struct mtk_rproc *)priv;
	struct scp_run *run = (struct scp_run *)data;

	mproc->run.signaled = run->signaled;
	strncpy(mproc->run.fw_ver, run->fw_ver, SCP_FW_VER_LEN);
	mproc->run.dec_capability = run->dec_capability;
	mproc->run.enc_capability = run->enc_capability;
	dev_err(mproc->dev, "ipi_init (%d, %16s, %d, %d)\n",
		mproc->run.signaled, mproc->run.fw_ver,
		mproc->run.dec_capability, mproc->run.enc_capability);
	wake_up_interruptible(&mproc->run.wq);
}

static void scp_ipi_handler(struct mtk_rproc *mproc)
{
	struct share_obj *rcv_obj = mproc->recv_buf;
	struct scp_ipi_desc *ipi_desc = mproc->ipi_desc;
	char tmp_data[288];

	if (rcv_obj->id < IPI_MAX && ipi_desc[rcv_obj->id].handler) {
		memcpy_fromio(tmp_data, &rcv_obj->share_buf, rcv_obj->len);
		ipi_desc[rcv_obj->id].handler(&tmp_data[0],
					      rcv_obj->len,
					      ipi_desc[rcv_obj->id].priv);
		mproc->ipi_id_ack[rcv_obj->id] = true;
		wake_up(&mproc->ack_wq);
	} else {
		dev_err(mproc->dev, "No such ipi id = %d\n", rcv_obj->id);
	}
}

static int scp_ipi_init(struct mtk_rproc *mproc)
{
	size_t recv_offset = 0x7F800;
	size_t send_offset = recv_offset + sizeof(struct share_obj);

	/* Disable SCP to host interrupt */
	writel(MT8183_SCP_IPC_INT_BIT, mproc->reg_base + MT8183_SCP_TO_HOST);

	/* shared buffer initialization */
	mproc->recv_buf = (__force struct share_obj *)(mproc->sram_base +
						recv_offset);
	mproc->send_buf = (__force struct share_obj *)(mproc->sram_base +
						send_offset);
	memset_io(mproc->recv_buf, 0, sizeof(mproc->recv_buf));
	memset_io(mproc->send_buf, 0, sizeof(mproc->send_buf));

	return 0;
}

static irqreturn_t scp_irq_handler(int irq, void *priv)
{
	struct mtk_rproc *mproc = priv;
	u32 scp_to_host;

	scp_to_host = readl(mproc->reg_base + MT8183_SCP_TO_HOST);
	if (scp_to_host & MT8183_SCP_IPC_INT_BIT) {
		scp_ipi_handler(mproc);
	} else {
		dev_err(mproc->dev, "scp watchdog timeout! 0x%x", scp_to_host);
		queue_work(mproc->wdt.wq, &mproc->wdt.ws);
	}

	/* SCP won't send another interrupt until we set SCP_TO_HOST to 0. */
	writel(MT8183_SCP_IPC_INT_BIT | MT8183_SCP_WDT_INT_BIT,
	       mproc->reg_base + MT8183_SCP_TO_HOST);

	return IRQ_HANDLED;
}

static int mtk_rproc_load(struct rproc *rproc, const struct firmware *fw)
{
	const struct mtk_rproc *mproc = rproc->priv;
	struct device *dev = mproc->dev;
	int ret;

	ret = clk_prepare_enable(mproc->clk);
	if (ret) {
		dev_err(dev, "failed to enable clocks\n");
		return ret;
	}

	writel(0x0, mproc->reg_base + MT8183_SCP_SRAM_PDN);

	memcpy(mproc->sram_base, fw->data, fw->size);
	return ret;
}

static int mtk_rproc_start(struct rproc *rproc)
{
	struct mtk_rproc *mproc = (struct mtk_rproc *)rproc->priv;
	struct device *dev = mproc->dev;
	struct scp_run *run;
	u32 val;
	int ret;

	ret = clk_prepare_enable(mproc->clk);
	if (ret) {
		dev_err(dev, "failed to enable clocks\n");
		return ret;
	}

	val = readl(mproc->reg_base + MT8183_SW_RSTN);
	val |= MT8183_SW_RSTN_BIT;
	writel(val, mproc->reg_base + MT8183_SW_RSTN);

	run = &mproc->run;

	ret = wait_event_interruptible_timeout(
					run->wq,
					run->signaled,
					msecs_to_jiffies(INIT_TIMEOUT_MS));

	if (ret == 0) {
		dev_err(dev, "wait scp initialization timeout!\n");
		return -ETIME;
	}
	if (ret == -ERESTARTSYS) {
		dev_err(dev, "wait scp interrupted by a signal!\n");
		return -ERESTARTSYS;
	}
	dev_info(dev, "scp is ready. Fw version %s\n", run->fw_ver);

	return 0;
}

static void *mtk_rproc_da_to_va(struct rproc *rproc, u64 da, int len)
{
	struct mtk_rproc *mproc = (struct mtk_rproc *)rproc->priv;
	int offset;

	if (da < mproc->sram_size) {
		offset = da;
		if (offset > 0 && ((offset + len) < mproc->sram_size)) {
			return (__force void *)(mproc->sram_base + offset);
		}
	} else if (da > mproc->sram_size && da < (mproc->sram_size + MAX_CODE_SIZE)) {
		offset = da - mproc->sram_size;
		if (offset > 0 && (offset + len) < MAX_CODE_SIZE) {
			return mproc->cpu_addr + offset;
		}
	} else {
		offset = da - mproc->phys_addr;
		if (offset > 0 && (offset + len) < (mproc->dram_size - MAX_CODE_SIZE)) {
			return mproc->cpu_addr + offset;
		}
	}

	return NULL;
}

static int mtk_rproc_stop(struct rproc *rproc)
{
	struct mtk_rproc *mproc = (struct mtk_rproc *)rproc->priv;
	u32 val;

	val = readl(mproc->reg_base + MT8183_SW_RSTN);
	val &= ~MT8183_SW_RSTN_BIT;
	writel(val, mproc->reg_base + MT8183_SW_RSTN);

	clk_disable_unprepare(mproc->clk);

	return 0;
}

static const struct rproc_ops mtk_rproc_ops = {
	.start		= mtk_rproc_start,
	.stop		= mtk_rproc_stop,
	.load		= mtk_rproc_load,
	.da_to_va	= mtk_rproc_da_to_va,
};

void *scp_mapping_dm_addr(struct platform_device *pdev, u32 mem_addr)
{
	struct mtk_rproc *mproc = platform_get_drvdata(pdev);
	void *ptr = NULL;

	ptr = mtk_rproc_da_to_va(mproc->rproc, mem_addr, 0);

	if (ptr)
		return ptr;
	else
		return ERR_PTR(-EINVAL);
}
EXPORT_SYMBOL_GPL(scp_mapping_dm_addr);

#if SCP_RESERVED_MEM

phys_addr_t scp_mem_base_phys;
phys_addr_t scp_mem_base_virt;
phys_addr_t scp_mem_size;

static struct scp_reserve_mblock scp_reserve_mblock[] = {
	{
		.num = ISP_MEM_ID,
		.start_phys = 0x0,
		.start_virt = 0x0,
		.size = 0x1400000,  /*20MB*/
	},
};

int scp_reserve_mem_init(struct mtk_rproc *mproc)
{
	enum scp_reserve_mem_id_t id;
	phys_addr_t accumlate_memory_size = 0;

	scp_mem_base_phys = (phys_addr_t) (mproc->phys_addr + MAX_CODE_SIZE);
	scp_mem_size = (phys_addr_t) (mproc->dram_size - MAX_CODE_SIZE);

	dev_info(mproc->dev, "phys:0x%llx - 0x%llx (0x%llx)\n", scp_mem_base_phys,
			scp_mem_base_phys + scp_mem_size, scp_mem_size);
	accumlate_memory_size = 0;
	for (id = 0; id < NUMS_MEM_ID; id++) {
		scp_reserve_mblock[id].start_phys = scp_mem_base_phys + accumlate_memory_size;
		accumlate_memory_size += scp_reserve_mblock[id].size;
		dev_info(mproc->dev, "[reserve_mem:%d]: phys:0x%llx - 0x%llx (0x%llx)\n", id,
			scp_reserve_mblock[id].start_phys,
			scp_reserve_mblock[id].start_phys + scp_reserve_mblock[id].size,
			scp_reserve_mblock[id].size);
	}
	return 0;
}

phys_addr_t scp_get_reserve_mem_phys(enum scp_reserve_mem_id_t id)
{
	if (id >= NUMS_MEM_ID) {
		pr_err("[SCP] no reserve memory for %d", id);
		return 0;
	} else
		return scp_reserve_mblock[id].start_phys;
}
EXPORT_SYMBOL_GPL(scp_get_reserve_mem_phys);

phys_addr_t scp_get_reserve_mem_virt(enum scp_reserve_mem_id_t id)
{
	if (id >= NUMS_MEM_ID) {
		pr_err("[SCP] no reserve memory for %d", id);
		return 0;
	} else
		return scp_reserve_mblock[id].start_virt;
}
EXPORT_SYMBOL_GPL(scp_get_reserve_mem_virt);

phys_addr_t scp_get_reserve_mem_size(enum scp_reserve_mem_id_t id)
{
	if (id >= NUMS_MEM_ID) {
		pr_err("[SCP] no reserve memory for %d", id);
		return 0;
	} else
		return scp_reserve_mblock[id].size;
}
EXPORT_SYMBOL_GPL(scp_get_reserve_mem_size);
#endif

static int scp_alloc_memory_region(struct mtk_rproc *mproc)
{
	struct device_node *node;
	struct resource r;
	int ret;

	node = of_parse_phandle(mproc->dev->of_node, "memory-region", 0);
	if (!node) {
		dev_err(mproc->dev, "no memory-region specified\n");
		return -EINVAL;
	}

	ret = of_address_to_resource(node, 0, &r);
	if (ret)
		return ret;

	mproc->phys_addr = r.start;
	mproc->dram_size = resource_size(&r);
	mproc->cpu_addr = devm_ioremap_wc(mproc->dev, mproc->phys_addr, mproc->dram_size);

	if (!mproc->cpu_addr) {
		dev_err(mproc->dev, "unable to map memory region: %pa+%zx\n",
			&r.start, mproc->dram_size);
		return -EBUSY;
	}

#if SCP_RESERVED_MEM
	scp_reserve_mem_init(mproc);
#endif
	return 0;
}

static int mtk_rproc_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct mtk_rproc *mproc;
	struct rproc *rproc;
	struct resource *res;
	char *fw_name = "scp.img";
	int ret;

	rproc = rproc_alloc(dev,
			    np->name,
			    &mtk_rproc_ops,
			    fw_name,
			    sizeof(*mproc));
	if (!rproc) {
		dev_err(dev, "unable to allocate remoteproc\n");
		return -ENOMEM;
	}
	rproc->auto_boot = false;

	mproc = (struct mtk_rproc *)rproc->priv;
	mproc->rproc = rproc;
	mproc->dev = dev;
	platform_set_drvdata(pdev, mproc);

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "sram");
	mproc->sram_base = devm_ioremap_resource(dev, res);
	mproc->sram_size = resource_size(res);
	if (IS_ERR((__force void *)mproc->sram_base)) {
		dev_err(dev, "Failed to parse and map sram memory\n");
		ret = PTR_ERR((__force void *)mproc->sram_base);
		goto free_rproc;
	}

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "cfg");
	mproc->reg_base = devm_ioremap_resource(dev, res);
	if (IS_ERR((__force void *)mproc->reg_base)) {
		dev_err(dev, "Failed to parse and map cfg memory\n");
		ret = PTR_ERR((__force void *)mproc->reg_base);
		goto free_rproc;
	}

	ret = scp_alloc_memory_region(mproc);
	if (ret)
		goto free_rproc;

	mproc->clk = devm_clk_get(dev, "main");
	if (IS_ERR(mproc->clk)) {
		dev_err(dev, "Failed to get clock\n");
		ret = PTR_ERR(mproc->clk);
		goto free_rproc;
	}

	ret = clk_prepare_enable(mproc->clk);
	if (ret) {
		dev_err(dev, "failed to enable clocks\n");
		goto free_rproc;
	}

	ret = scp_ipi_init(mproc);
	clk_disable_unprepare(mproc->clk);
	if (ret) {
		dev_err(dev, "Failed to init ipi\n");
		goto free_rproc;
	}

	/* register scp initialization IPI */
	ret = scp_ipi_register(pdev,
			       IPI_SCP_INIT,
			       scp_init_ipi_handler,
			       "scp_init",
			       mproc);
	if (ret) {
		dev_err(dev, "Failed to register IPI_SCP_INIT\n");
		goto free_rproc;
	}

	ret = devm_request_irq(dev,
			       platform_get_irq(pdev, 0),
			       scp_irq_handler,
			       0,
			       pdev->name,
			       mproc);

	if (ret) {
		dev_err(dev, "failed to request irq\n");
		goto free_rproc;
	}

	/* SCP watchdog */
	mproc->wdt.wq = create_singlethread_workqueue("scp_wdt");
	if (!mproc->wdt.wq) {
		dev_err(dev, "initialize wdt workqueue failed\n");
		ret = -ENOMEM;
		goto free_rproc;
	}
	INIT_WORK(&mproc->wdt.ws, scp_wdt_reset_func);
	mutex_init(&mproc->scp_mutex);

	init_waitqueue_head(&mproc->run.wq);
	init_waitqueue_head(&mproc->ack_wq);

	ret = rproc_add(rproc);
	if (ret)
		goto destroy_mutex;

	if (IS_ENABLED(CONFIG_OF) && dev->of_node) {
		ret = devm_of_platform_populate(dev);
		if (ret) {
			dev_err(dev, "Failed to register sub-devices\n");
			goto destroy_mutex;
		}
	}

	return 0;

destroy_mutex:
	mutex_destroy(&mproc->scp_mutex);
	destroy_workqueue(mproc->wdt.wq);
free_rproc:
	rproc_free(rproc);

	return ret;
}

static int mtk_rproc_remove(struct platform_device *pdev)
{
	struct mtk_rproc *mproc = platform_get_drvdata(pdev);

	rproc_del(mproc->rproc);
	rproc_free(mproc->rproc);

	return 0;
}

static const struct of_device_id mtk_rproc_of_match[] = {
	{ .compatible = "mediatek,mt8183-rproc"},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_rproc_of_match);

static struct platform_driver mtk_rproc_driver = {
	.probe = mtk_rproc_probe,
	.remove = mtk_rproc_remove,
	.driver = {
		.name = "mtk-rproc",
		.of_match_table = of_match_ptr(mtk_rproc_of_match),
	},
};

module_platform_driver(mtk_rproc_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek remote processor control driver");
