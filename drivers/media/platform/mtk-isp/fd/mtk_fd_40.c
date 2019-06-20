// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2018 MediaTek Inc.

#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include <linux/platform_data/mtk_scp.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/remoteproc.h>
#include <linux/wait.h>

#include "mtk_fd-dev.h"
#include "mtk_fd-smem.h"

static int mtk_fd_wait_irq(struct mtk_fd_hw *fd_hw)
{
	int timeout;
	struct mtk_fd_dev *fd_dev = mtk_fd_hw_to_dev(fd_hw);
	struct device *dev = &fd_dev->pdev->dev;

	timeout = wait_event_interruptible_timeout
		(fd_hw->wq,
		 (fd_hw->fd_irq_result & FD_IRQ_MASK),
		 usecs_to_jiffies(1 * 1000000));
	if (!timeout) {
		dev_err(dev, "%s timeout, %d\n", __func__,
			fd_hw->fd_irq_result);
		return -EAGAIN;
	} else if (!(fd_hw->fd_irq_result & FD_IRQ_MASK)) {
		dev_err(dev, "%s No IRQ mask:0x%8x\n",
			__func__, fd_hw->fd_irq_result);
		return -EINVAL;
	}

	dev_dbg(dev, "irq_res: 0x%08x\n", fd_hw->fd_irq_result);
	fd_hw->fd_irq_result = 0;

	return 0;
}

static irqreturn_t mtk_fd_irq(int irq, void *data)
{
	struct mtk_fd_hw *fd_hw = (struct mtk_fd_hw *)data;

	fd_hw->fd_irq_result = FD_RD32(fd_hw->fd_base + FD_INT);
	wake_up_interruptible(&fd_hw->wq);

	return IRQ_HANDLED;
}

static int mtk_fd_hw_job_finish(struct mtk_fd_hw *fd_hw,
				struct fd_hw_param *fd_param,
				enum vb2_buffer_state vbf_state)
{
	struct mtk_fd_dev *fd_dev = mtk_fd_hw_to_dev(fd_hw);
	struct device *dev = &fd_dev->pdev->dev;
	struct mtk_fd_pipe *fd_pipe;
	int ret;
	int pipe_id;

	pipe_id = mtk_fd_pipe_get_pipe_from_job_id(fd_param->frame_id);
	fd_pipe = mtk_fd_dev_get_pipe(fd_dev, pipe_id);

	dev_dbg(dev,
		"%s: ready to return buffers, pipe(%d), pipe_job_id(%d)\n",
		__func__, pipe_id, fd_param->frame_id);

	ret = mtk_fd_pipe_job_finish(fd_pipe, fd_param->frame_id, vbf_state);
	if (ret)
		dev_err(dev, "%s: finish CB failed(%d)\n", __func__, ret);

	return ret;
}

static dma_addr_t mtk_fd_hw_alloc_rs_buf(struct mtk_fd_hw *fd_hw)
{
	struct mtk_fd_dev *fd_dev = mtk_fd_hw_to_dev(fd_hw);
	struct device *dev = &fd_dev->pdev->dev;
	void *va;
	dma_addr_t dma_handle;

	va = dma_alloc_coherent(dev, RS_BUF_SIZE_MAX, &dma_handle, GFP_KERNEL);
	if (!va) {
		dev_err(dev, "dma_alloc null va\n");
		return -ENOMEM;
	}
	memset(va, 0, RS_BUF_SIZE_MAX);

	return dma_handle;
}

static int mtk_fd_hw_get_scp_mem(struct mtk_fd_hw *fd_hw,
				 struct fd_buffer *scp_mem)
{
	struct mtk_fd_dev *fd_dev = mtk_fd_hw_to_dev(fd_hw);
	struct device *dev = &fd_dev->pdev->dev;
	dma_addr_t addr;
	u32 size;

	scp_mem->pa = scp_get_reserve_mem_phys(SCP_FD_MEM_ID);
	scp_mem->va = scp_get_reserve_mem_virt(SCP_FD_MEM_ID);
	size = scp_get_reserve_mem_size(SCP_FD_MEM_ID);
	if (!scp_mem->pa || !size)
		return -EPROBE_DEFER;

	dev_info(dev, "scp addr:0x%x size:0x%x\n", scp_mem->pa, size);
	/* get iova address */
	addr = dma_map_page_attrs(dev, phys_to_page(scp_mem->pa), 0,
				  size, DMA_BIDIRECTIONAL,
				  DMA_ATTR_SKIP_CPU_SYNC);
	if (dma_mapping_error(dev, addr)) {
		scp_mem->pa = 0;
		dev_err(dev, "Failed to map scp iova\n");
		return -ENOMEM;
	}
	scp_mem->iova = addr;

	return 0;
}

static int mtk_fd_send_ipi_init(struct mtk_fd_hw *fd_hw,
				struct platform_device *pdev)
{
	struct ipi_message fd_init_msg;
	struct fd_manager_ctx *fd_manager;
	dma_addr_t fd_resize_workbuf;

	fd_init_msg.cmd_id = FD_CMD_INIT;

	fd_init_msg.fd_manager = fd_hw->scp_mem;
	fd_manager = (struct fd_manager_ctx *)fd_init_msg.fd_manager.va;

	fd_resize_workbuf = mtk_fd_hw_alloc_rs_buf(fd_hw);
	if (!fd_resize_workbuf)
		return -ENOMEM;

	fd_manager->rs_result.iova = fd_resize_workbuf;

	return scp_ipi_send(pdev, SCP_IPI_FD_CMD, &fd_init_msg,
			    sizeof(fd_init_msg), 0);
}

static int mtk_fd_send_ipi_cmd(struct platform_device *pdev,
			       struct fd_hw_param *fd_param)
{
	struct ipi_message fd_ipi_msg;

	fd_ipi_msg.cmd_id = FD_CMD_ENQ;
	fd_ipi_msg.fd_param = *fd_param;

	return scp_ipi_send(pdev, SCP_IPI_FD_CMD, &fd_ipi_msg,
			    sizeof(fd_ipi_msg), 0);
}

static int mtk_fd_load_scp(struct mtk_fd_hw *fd_hw)
{
	struct mtk_fd_dev *fd_dev = mtk_fd_hw_to_dev(fd_hw);
	struct device *dev = &fd_dev->pdev->dev;
	phandle rproc_phandle;
	int ret;

	/* init scp */
	fd_hw->scp_pdev = scp_get_pdev(fd_dev->pdev);
	if (!fd_hw->scp_pdev) {
		dev_err(dev, "Failed to get scp device\n");
		return -ENODEV;
	}

	if (of_property_read_u32(fd_dev->pdev->dev.of_node, "mediatek,scp",
				 &rproc_phandle)) {
		dev_err(dev, "Could not get scp device\n");
		return -EINVAL;
	}

	fd_hw->rproc_handle = rproc_get_by_phandle(rproc_phandle);
	if (!fd_hw->rproc_handle) {
		dev_err(dev, "Could not get FD's rproc_handle\n");
		return -EINVAL;
	}
	dev_dbg(dev, "FD rproc_phandle: 0x%pk", fd_hw->rproc_handle);

	ret = rproc_boot(fd_hw->rproc_handle);
	if (ret < 0) {
		/**
		 * Return 0 if downloading firmware successfully,
		 * otherwise it is failed
		 */
		dev_err(dev, "rproc_boot failed\n");
		return -ENODEV;
	}

	return ret;
}

static int mtk_fd_hw_enable(struct mtk_fd_hw *fd_hw)
{
	int ret;

	ret = mtk_fd_load_scp(fd_hw);
	if (ret)
		return ret;

	ret = mtk_fd_send_ipi_init(fd_hw, fd_hw->scp_pdev);
	if (ret)
		return ret;

	return 0;
}

int mtk_fd_hw_job_exec(struct mtk_fd_hw *fd_hw, struct fd_hw_param *fd_param)
{
	struct fd_user_output *fd_output;
	int ret;
	u32 num;

	mutex_lock(&fd_hw->fd_hw_lock);
	fd_hw->state = FD_ENQ;
	ret = mtk_fd_send_ipi_cmd(fd_hw->scp_pdev, fd_param);
	if (ret)
		goto buf_err;
	ret = mtk_fd_wait_irq(fd_hw);
	if (ret)
		goto buf_err;

	num = FD_RD32(fd_hw->fd_base + FD_RESULT);
	FD_WR32(0x0, fd_hw->fd_base + FD_INT_EN);
	fd_output = (struct fd_user_output *)fd_param->fd_user_result.va;
	fd_output->face_number = num;
	fd_hw->state = FD_CBD;
	mutex_unlock(&fd_hw->fd_hw_lock);

	return mtk_fd_hw_job_finish(fd_hw, fd_param, VB2_BUF_STATE_DONE);

buf_err:
	mutex_unlock(&fd_hw->fd_hw_lock);
	mtk_fd_hw_job_finish(fd_hw, fd_param, VB2_BUF_STATE_ERROR);
	return ret;
}

int mtk_fd_hw_connect(struct mtk_fd_hw *fd_hw)
{
	struct mtk_fd_dev *fd_dev = mtk_fd_hw_to_dev(fd_hw);
	struct device *dev = &fd_dev->pdev->dev;
	s32 usercount;

	mutex_lock(&fd_hw->fd_hw_lock);
	usercount = atomic_inc_return(&fd_hw->fd_user_cnt);
	if (usercount == 1) {
		dev_dbg(dev, "%s: mtk_fd_hw_enable\n", __func__);
		pm_runtime_get_sync(&fd_dev->pdev->dev);
		if (mtk_fd_hw_enable(fd_hw)) {
			pm_runtime_put_sync(&fd_dev->pdev->dev);
			atomic_dec_return(&fd_hw->fd_user_cnt);
			mutex_unlock(&fd_hw->fd_hw_lock);
			return -EINVAL;
		}
		fd_hw->state = FD_INI;
	}
	dev_dbg(dev, "%s: usercount = %d", __func__, usercount);
	mutex_unlock(&fd_hw->fd_hw_lock);

	return 0;
}

int mtk_fd_hw_disconnect(struct mtk_fd_hw *fd_hw)
{
	struct mtk_fd_dev *fd_dev = mtk_fd_hw_to_dev(fd_hw);
	struct device *dev = &fd_dev->pdev->dev;
	s32 usercount;

	mutex_lock(&fd_hw->fd_hw_lock);
	usercount = atomic_read(&fd_hw->fd_user_cnt);
	if (usercount == 1) {
		dev_dbg(dev, "%s: mtk_fd_hw_disable\n", __func__);
		if (fd_hw->state == FD_ENQ)
			mtk_fd_wait_irq(fd_hw);
		pm_runtime_put_sync(&fd_dev->pdev->dev);
	}
	dev_dbg(dev, "%s: usercount = %d\n", __func__, usercount);

	atomic_dec_return(&fd_hw->fd_user_cnt);
	mutex_unlock(&fd_hw->fd_hw_lock);

	return 0;
}

static int mtk_fd_probe(struct platform_device *pdev)
{
	struct mtk_fd_dev *fd_dev;
	struct device *dev = &pdev->dev;
	struct mtk_fd_hw *fd_hw;
	struct resource *res;
	int irq;
	int ret;

	fd_dev = devm_kzalloc(&pdev->dev, sizeof(*fd_dev), GFP_KERNEL);
	if (!fd_dev)
		return -ENOMEM;

	dev_set_drvdata(dev, fd_dev);
	fd_hw = &fd_dev->fd_hw;
	fd_dev->pdev = pdev;

	irq = platform_get_irq(pdev, 0);
	if (irq < 0) {
		dev_err(dev, "no IRQ:%d resource info\n", irq);
		return irq;
	}
	ret = devm_request_irq(dev, irq, mtk_fd_irq, IRQF_SHARED,
			       dev_driver_string(dev),
			       fd_hw);
	if (ret) {
		dev_err(dev, "req_irq fail:%d\n", irq);
		return ret;
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	fd_hw->fd_base = devm_ioremap_resource(dev, res);
	if (!fd_hw->fd_base) {
		dev_err(dev, "unable to get fd reg base\n");
		return PTR_ERR(fd_hw->fd_base);
	}

	fd_hw->fd_clk = devm_clk_get(dev, "fd");
	if (IS_ERR(fd_hw->fd_clk)) {
		dev_err(dev, "cannot get fd_clk_img_fd clock\n");
		return PTR_ERR(fd_hw->fd_clk);
	}

	pm_runtime_enable(dev);
	atomic_set(&fd_hw->fd_user_cnt, 0);
	init_waitqueue_head(&fd_hw->wq);
	mutex_init(&fd_hw->fd_hw_lock);
	fd_hw->fd_irq_result = 0;

	ret = mtk_fd_hw_get_scp_mem(fd_hw, &fd_hw->scp_mem);
	if (ret) {
		dev_err(dev, "scp memory init failed: %d\n", ret);
		return ret;
	}

	ret = mtk_fd_reserved_memory_init(fd_dev);
	if (ret) {
		dev_err(dev, "memory init failed: %d\n", ret);
		goto err_init;
	}

	ret = mtk_fd_dev_v4l2_init(fd_dev);
	if (ret) {
		dev_err(dev, "v4l2 init failed: %d\n", ret);
		goto err_init;
	}

	return 0;

err_init:
	if (fd_dev->smem_alloc_dev)
		device_unregister(fd_dev->smem_alloc_dev);

	return ret;
}

static int mtk_fd_remove(struct platform_device *pdev)
{
	struct mtk_fd_dev *fd_dev = dev_get_drvdata(&pdev->dev);

	mtk_fd_dev_v4l2_release(fd_dev);
	pm_runtime_disable(&pdev->dev);
	mutex_destroy(&fd_dev->fd_hw.fd_hw_lock);

	return 0;
}

static int mtk_fd_suspend(struct device *dev)
{
	struct mtk_fd_dev *fd_dev;

	if (pm_runtime_suspended(dev))
		return 0;

	fd_dev = dev_get_drvdata(dev);
	/* Todo: suspend FD HW */

	clk_disable_unprepare(fd_dev->fd_hw.fd_clk);

	return 0;
}

static int mtk_fd_resume(struct device *dev)
{
	struct mtk_fd_dev *fd_dev;
	int ret;

	if (pm_runtime_suspended(dev))
		return 0;

	fd_dev = dev_get_drvdata(dev);
	dev_dbg(dev, "%s: cnt=%d\n", __func__,
		atomic_read(&fd_dev->fd_hw.fd_user_cnt));

	ret = clk_prepare_enable(fd_dev->fd_hw.fd_clk);
	if (ret) {
		dev_dbg(dev, "open fd clk failed\n");
		clk_disable_unprepare(fd_dev->fd_hw.fd_clk);
	}

	/* Todo: resume FD HW */


	return 0;
}

static const struct dev_pm_ops mtk_fd_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_fd_suspend, mtk_fd_resume)
	SET_RUNTIME_PM_OPS(mtk_fd_suspend, mtk_fd_resume, NULL)
};

static const struct of_device_id mtk_fd_of_ids[] = {
	{ .compatible = "mediatek,mt8183-fd", },
	{}
};
MODULE_DEVICE_TABLE(of, mtk_fd_of_ids);

static struct platform_driver mtk_fd_driver = {
	.probe   = mtk_fd_probe,
	.remove  = mtk_fd_remove,
	.driver  = {
		.name  = "mtk-fd-4.0",
		.of_match_table = of_match_ptr(mtk_fd_of_ids),
		.pm = &mtk_fd_pm_ops,
	}
};
module_platform_driver(mtk_fd_driver);

MODULE_DESCRIPTION("Mediatek FD driver");
MODULE_LICENSE("GPL");
