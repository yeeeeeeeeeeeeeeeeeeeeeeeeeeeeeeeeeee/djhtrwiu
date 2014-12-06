/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 *	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 *	Tomasz Figa <tfiga@chromium.org>
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/pm.h>
#include <linux/pm_runtime.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/of.h>
#include <linux/of_platform.h>

#include <asm/dma-iommu.h>

#include "rk3288_vpu_common.h"
#include "rk3288_vpu_hw_vp8d.h"

#define REG_NUM_9190_DEC		60
#define REG_NUM_9190_PP			41
#define REG_NUM_9190_DEC_PP		(REG_NUM_9190_DEC + REG_NUM_9190_PP)
#define REG_NUM_ENC_8270		96
#define REG_SIZE_ENC_8270		0x200
#define REG_NUM_ENC_4831		164
#define REG_SIZE_ENC_4831		0x400

#define VPU_REG_ENC_INTERRUPT		0x4
#define VPU_REG_ENC_GATE		0x8
#define VPU_REG_EN_ENC			0x38

#define VPU_PARAM_ENC_GATE			2
#define VPU_PARAM_EN_ENC			14
#define VPU_PARAM_ENC_BASE_STREAM		(0x014 / 4)
#define VPU_PARAM_ENC_BASE_CONTROL		(0x018 / 4)
#define VPU_PARAM_ENC_BASE_REF_LUM		(0x01c / 4)
#define VPU_PARAM_ENC_BASE_REF_CHR		(0x020 / 4)
#define VPU_PARAM_ENC_BASE_REC_LUM		(0x024 / 4)
#define VPU_PARAM_ENC_BASE_REC_CHR		(0x028 / 4)
#define VPU_PARAM_ENC_BASE_IN_LUM		(0x02c / 4)
#define VPU_PARAM_ENC_BASE_IN_CB		(0x030 / 4)
#define VPU_PARAM_ENC_BASE_IN_CR		(0x034 / 4)
#define VPU_PARAM_ENC_PICTURE_TYPE		(0x038 / 4)
#define VPU_PARAM_ENC_STREAM_BUF_LIMIT		(0x060 / 4)
#define VPU_PARAM_ENC_BASE_VP8_PROBCOUNT	(0x068 / 4)
#define VPU_PARAM_ENC_STARET_OFFSET		(0x094 / 4)
#define VPU_PARAM_ENC_BASE_CABAC_CTX		(0x0cc / 4)
#define VPU_PARAM_ENC_BASE_MV_WRITE		(0x0d0 / 4)
#define VPU_PARAM_ENC_BASE_PARTITION_1		(0x0e8 / 4)
#define VPU_PARAM_ENC_BASE_VP8_SEGMENT_MAP	(0x11c / 4)

#define VPU_REG_ENC_GATE_BIT		BIT(4)
#define VPU_REG_ENC_INTERRUPT_BIT	BIT(0)

#define VPU_STARTET_OFFSET_MASK		(0x3f << 23)
#define VPU_STARTET_OFFSET_SHIFT	23

#define VPU_REG_EN_DEC			1
#define VPU_REG_DEC_GATE		2
#define VPU_REG_DEC_GATE_BIT		BIT(10)

#define VPU_REG_DEC_INTERRUPT		0x4

#define VPU_REG_DEC_INTERRUPT_BIT	BIT(8)

#define VP8_CABAC_CTX_OFFSET		192
#define VP8_CABAC_CTX_SIZE		((55 + 96) << 3)

#define FIX_SIZE(w, h)			(round_up(w, 16) * round_up(h, 16))

#define CTRL_BUF_SIZE			1024

#define VP8_KEY_FRAME_HDR_SIZE		10
#define VP8_INTER_FRAME_HDR_SIZE	3

/* FIXME: Do not use bitfields. */
struct vp8_frame_tag {
	u32 frame_type:1;
	u32 level:3;
	u32 show_frame:1;
	u32 length:19;
};

enum rk3288_vpu_hw_id {
	VPU_DEC_ID_9190 = 0x6731,
	VPU_ID_8270 = 0x8270,
	VPU_ID_4831 = 0x4831,
};

struct rk3288_vpu_variant {
	enum rk3288_vpu_hw_id hw_id;
	unsigned long enc_offset;
	unsigned long enc_reg_num;
	unsigned long enc_io_size;
	unsigned long dec_offset;
	unsigned long dec_reg_num;
	unsigned long dec_io_size;
};

/**
 * struct rk3288_vpu_codec_ops - codec mode specific operations
 *
 * @init: Prepare for streaming. Called from VB2 .start_streaming()
 *        when streaming from both queues is being enabled.
 * @exit: Clean-up after streaming. Called from VB2 .stop_streaming()
 *        when streaming from first of both enabled queues is being disabled.
 * @run:  Start single {en,de)coding run. Called from non-atomic context
 *        to indicate that a pair of buffers is ready and the hardware should
 *        be programmed and started.
 */
struct rk3288_vpu_codec_ops {
	int (*init)(struct rk3288_vpu_ctx *);
	void (*exit)(struct rk3288_vpu_ctx *);

	void (*run)(struct rk3288_vpu_ctx *);
};

static const struct rk3288_vpu_variant rk3288_vpu_variants[] = {
	{
		.hw_id = VPU_ID_8270,
		.enc_offset = 0x0,
		.enc_reg_num = REG_NUM_ENC_8270,
		.enc_io_size = REG_NUM_ENC_8270 * 4,
		.dec_offset = REG_SIZE_ENC_8270,
		.dec_reg_num = REG_NUM_9190_DEC_PP,
		.dec_io_size = REG_NUM_9190_DEC_PP * 4,
	}, {
		.hw_id = VPU_ID_4831,
		.enc_offset = 0x0,
		.enc_reg_num = REG_NUM_ENC_4831,
		.enc_io_size = REG_NUM_ENC_4831 * 4,
		.dec_offset = REG_SIZE_ENC_4831,
		.dec_reg_num = REG_NUM_9190_DEC_PP,
		.dec_io_size = REG_NUM_9190_DEC_PP * 4,
	},
};

/*
 * Hardware control routines.
 */

static int rk3288_vpu_identify(struct rk3288_vpu_dev *vpu)
{
	u32 hw_id;
	int i;

	hw_id = readl(vpu->base) >> 16;

	dev_info(vpu->dev, "Read hardware ID: %x\n", hw_id);

	for (i = 0; i < ARRAY_SIZE(rk3288_vpu_variants); ++i) {
		if (hw_id == rk3288_vpu_variants[i].hw_id) {
			vpu->variant = &rk3288_vpu_variants[i];
			return 0;
		}
	}

	return -ENOENT;
}

static void rk3288_vpu_power_on(struct rk3288_vpu_dev *vpu)
{
	vpu_debug(1, "power on\n");

	/* TODO: Clock gating. */

	pm_runtime_get_sync(vpu->dev);

	vpu_debug(1, "done\n");
}

static void rk3288_vpu_power_off(struct rk3288_vpu_dev *vpu)
{
	vpu_debug(1, "power off\n");

	pm_runtime_mark_last_busy(vpu->dev);
	pm_runtime_put_autosuspend(vpu->dev);

	/* TODO: Clock gating. */

	vpu_debug(1, "done\n");
}

/*
 * Interrupt handlers.
 */

static irqreturn_t vepu_irq(int irq, void *dev_id)
{
	struct rk3288_vpu_dev *vpu = dev_id;
	struct rk3288_vpu_ctx *ctx = vpu->current_ctx;
	u32 status = readl(vpu->enc_base + VPU_REG_ENC_INTERRUPT);

	writel(0, vpu->enc_base + VPU_REG_ENC_INTERRUPT);

	if (status & VPU_REG_ENC_INTERRUPT_BIT) {
		rk3288_vpu_power_off(vpu);
		cancel_delayed_work(&vpu->watchdog_work);
		rk3288_vpu_run_done(ctx, 0);
	}

	return IRQ_HANDLED;
}

static irqreturn_t vdpu_irq(int irq, void *dev_id)
{
	struct rk3288_vpu_dev *vpu = dev_id;
	struct rk3288_vpu_ctx *ctx = vpu->current_ctx;
	u32 status = readl(vpu->dec_base + VPU_REG_DEC_INTERRUPT);

	vpu_debug(1, "vdpu_irq, res=0x%x\n", status);

	writel(0, vpu->dec_base + VPU_REG_DEC_INTERRUPT);

	if (status & VPU_REG_DEC_INTERRUPT_BIT) {
		rk3288_vpu_power_off(vpu);
		cancel_delayed_work(&vpu->watchdog_work);
		rk3288_vpu_run_done(ctx, 0);
	}

	return IRQ_HANDLED;
}

static void rk3288_vpu_watchdog(struct work_struct *work)
{
	struct rk3288_vpu_dev *vpu = container_of(to_delayed_work(work),
					struct rk3288_vpu_dev, watchdog_work);
	struct rk3288_vpu_ctx *ctx = vpu->current_ctx;
	unsigned long flags;

	spin_lock_irqsave(&vpu->irqlock, flags);

	memset(vpu->enc_base, 0, vpu->variant->enc_io_size);
	memset(vpu->dec_base, 0, vpu->variant->dec_io_size);

	spin_unlock_irqrestore(&vpu->irqlock, flags);

	rk3288_vpu_run_done(ctx, -EFAULT);
}

/*
 * Hardware programming.
 */

void rk3288_vpu_encode(struct rk3288_vpu_dev *vpu, const u32 *regs)
{
	unsigned p, r;

	rk3288_vpu_power_on(vpu);

	writel_relaxed(regs[VPU_PARAM_EN_ENC] & 0x6,
			vpu->enc_base + VPU_REG_EN_ENC);

	for (p = 0, r = 0; p < VPU_PARAM_EN_ENC; ++p, r += 0x4)
		writel_relaxed(regs[p], vpu->enc_base + r);

	for (p = VPU_PARAM_EN_ENC + 1, r = VPU_REG_EN_ENC + 0x4;
	     p < vpu->variant->enc_reg_num; ++p, r += 0x4)
		writel_relaxed(regs[p], vpu->enc_base + r);

	wmb();

	schedule_delayed_work(&vpu->watchdog_work, msecs_to_jiffies(2000));

	writel_relaxed(regs[VPU_PARAM_ENC_GATE] | VPU_REG_ENC_GATE_BIT,
			vpu->enc_base + VPU_REG_ENC_GATE);
	writel(regs[VPU_PARAM_EN_ENC], vpu->enc_base + VPU_REG_EN_ENC);
}

void rk3288_vpu_decode(struct rk3288_vpu_dev *vpu, const u32 *regs)
{
	unsigned p, r;

	rk3288_vpu_power_on(vpu);

	/* dump decode regs */
	vpu_debug(1, "rk3288_vpu_decode, these regs will be set to hw:\n");
	for (p = 0; p < REG_NUM_9190_DEC; p++) {
		vpu_debug(1, "reg[%03d]: %08x\n", p, regs[p]);
	}
	vpu_debug(1, "\n");

	/* sizeof(u32) = 0x4 */
	for (p = REG_NUM_9190_DEC - 1, r = (REG_NUM_9190_DEC - 1)*0x4;
	     p > VPU_REG_DEC_GATE; --p, r -= 0x4)
		writel_relaxed(regs[p], vpu->dec_base + r);

	wmb();

	schedule_delayed_work(&vpu->watchdog_work, msecs_to_jiffies(2000));

	writel_relaxed(regs[VPU_REG_DEC_GATE] | VPU_REG_DEC_GATE_BIT,
			vpu->dec_base + VPU_REG_DEC_GATE*0x4);
	writel(regs[VPU_REG_EN_DEC] | 0x1, vpu->dec_base + VPU_REG_EN_DEC*0x4);
}

/*
 * Initialization/clean-up.
 */

#if defined(CONFIG_ROCKCHIP_IOMMU)
static int rk3288_vpu_iommu_init(struct rk3288_vpu_dev *vpu)
{
	int ret;

	vpu->mapping = arm_iommu_create_mapping(&platform_bus_type,
						0x10000000, SZ_1G);
	if (IS_ERR(vpu->mapping)) {
		ret = PTR_ERR(vpu->mapping);
		return ret;
	}

	vpu->dev->dma_parms = devm_kzalloc(vpu->dev,
						sizeof(*vpu->dev->dma_parms),
						GFP_KERNEL);
	dma_set_max_seg_size(vpu->dev, 0xffffffffu);

	ret = arm_iommu_attach_device(vpu->dev, vpu->mapping);
	if (ret)
		goto err_release_mapping;

	return 0;

err_release_mapping:
	arm_iommu_release_mapping(vpu->mapping);

	return ret;
}

static void rk3288_vpu_iommu_cleanup(struct rk3288_vpu_dev *vpu)
{
	arm_iommu_detach_device(vpu->dev);
	arm_iommu_release_mapping(vpu->mapping);
}
#else
static inline int rk3288_vpu_iommu_init(struct rk3288_vpu_dev *vpu)
{
	return 0;
}

static inline void rk3288_vpu_iommu_cleanup(struct rk3288_vpu_dev *vpu) { }
#endif

int rk3288_vpu_hw_probe(struct rk3288_vpu_dev *vpu)
{
	struct resource *res;
	int irq_enc, irq_dec;
	int ret;

	pr_info("probe device %s\n", dev_name(vpu->dev));

	INIT_DELAYED_WORK(&vpu->watchdog_work, rk3288_vpu_watchdog);

	vpu->aclk_vcodec = devm_clk_get(vpu->dev, "aclk_vcodec");
	if (IS_ERR(vpu->aclk_vcodec)) {
		dev_err(vpu->dev, "failed to get aclk_vcodec\n");
		return PTR_ERR(vpu->aclk_vcodec);
	}

	vpu->hclk_vcodec = devm_clk_get(vpu->dev, "hclk_vcodec");
	if (IS_ERR(vpu->hclk_vcodec)) {
		dev_err(vpu->dev, "failed to get hclk_vcodec\n");
		return PTR_ERR(vpu->hclk_vcodec);
	}

	res = platform_get_resource(vpu->pdev, IORESOURCE_MEM, 0);
	vpu->base = devm_ioremap_resource(vpu->dev, res);
	if (IS_ERR(vpu->base))
		return PTR_ERR(vpu->base);

	clk_prepare_enable(vpu->aclk_vcodec);
	clk_prepare_enable(vpu->hclk_vcodec);

	pm_runtime_set_autosuspend_delay(vpu->dev, 100);
	pm_runtime_use_autosuspend(vpu->dev);
	pm_runtime_enable(vpu->dev);

	rk3288_vpu_power_on(vpu);

	ret = rk3288_vpu_identify(vpu);
	if (ret < 0) {
		dev_err(vpu->dev, "failed to identify hardware variant\n");
		goto err_power;
	}

	vpu->enc_base = vpu->base + vpu->variant->enc_offset;
	vpu->dec_base = vpu->base + vpu->variant->dec_offset;

	ret = dma_set_coherent_mask(vpu->dev, DMA_BIT_MASK(32));
	if (ret) {
		dev_err(vpu->dev, "could not set DMA coherent mask\n");
		goto err_power;
	}

	ret = rk3288_vpu_iommu_init(vpu);
	if (ret)
		goto err_power;

	irq_enc = platform_get_irq_byname(vpu->pdev, "vepu");
	if (irq_enc <= 0) {
		dev_err(vpu->dev, "could not get vepu IRQ\n");
		ret = -ENXIO;
		goto err_iommu;
	}

	ret = devm_request_threaded_irq(vpu->dev, irq_enc, NULL, vepu_irq,
					IRQF_ONESHOT, dev_name(vpu->dev), vpu);
	if (ret) {
		dev_err(vpu->dev, "could not request vepu IRQ\n");
		goto err_iommu;
	}

	irq_dec = platform_get_irq_byname(vpu->pdev, "vdpu");
	if (irq_dec <= 0) {
		dev_err(vpu->dev, "could not get vdpu IRQ\n");
		ret = -ENXIO;
		goto err_iommu;
	}

	ret = devm_request_threaded_irq(vpu->dev, irq_dec, NULL, vdpu_irq,
					IRQF_ONESHOT, dev_name(vpu->dev), vpu);
	if (ret) {
		dev_err(vpu->dev, "could not request vdpu IRQ\n");
		goto err_iommu;
	}

	rk3288_vpu_power_off(vpu);

	return 0;

err_iommu:
	rk3288_vpu_iommu_cleanup(vpu);
err_power:
	rk3288_vpu_power_off(vpu);
	pm_runtime_disable(vpu->dev);
	clk_disable_unprepare(vpu->hclk_vcodec);
	clk_disable_unprepare(vpu->aclk_vcodec);

	return ret;
}

void rk3288_vpu_hw_remove(struct rk3288_vpu_dev *vpu)
{
	rk3288_vpu_iommu_cleanup(vpu);

	pm_runtime_disable(vpu->dev);

	clk_disable_unprepare(vpu->hclk_vcodec);
	clk_disable_unprepare(vpu->aclk_vcodec);
}

/*
 * From:
 * |<--hdr-->|<--ext hdr-->|<-gap->|<---dct part---
 * |<-------dct part offset------->|
 *
 * To:
 * |<--hdr-->|<--ext hdr-->|<---dct part---
 */
size_t rk3288_vpu_process_destination(struct rk3288_vpu_ctx *ctx,
				      void *dst, size_t dst_size)
{
	size_t tag_size = ctx->keyframe ? VP8_KEY_FRAME_HDR_SIZE :
						VP8_INTER_FRAME_HDR_SIZE;
	size_t ext_hdr_size = ctx->hw.vp8e.ctrl_buf[0];
	size_t data_size = ctx->hw.vp8e.ctrl_buf[1];
	struct vp8_frame_tag *tag = dst;

	if (WARN_ON(ctx->hw.vp8e.hdr_size + ext_hdr_size + data_size > dst_size))
		return 0;
	if (WARN_ON(ctx->hw.vp8e.dct_partition_offset + data_size > dst_size))
		return 0;

	vpu_debug(6, "%s: hdr_size = %u, ext_hdr_size = %u, data_size = %u\n",
		__func__, ctx->hw.vp8e.hdr_size, ext_hdr_size, data_size);

	memmove(dst + ctx->hw.vp8e.hdr_size + ext_hdr_size,
		dst + ctx->hw.vp8e.dct_partition_offset, data_size);

	memcpy(dst, ctx->header, ctx->hw.vp8e.hdr_size);

	tag->length = ctx->hw.vp8e.hdr_size + ext_hdr_size - tag_size;
	tag->frame_type = !ctx->keyframe;

	return ctx->hw.vp8e.hdr_size + ext_hdr_size + data_size;
}

static int rk3288_vpu_vp8e_init(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;
	size_t width = ctx->src_fmt.width;
	size_t height = ctx->src_fmt.height;
	size_t ref_buf_size = FIX_SIZE(width, height) * 3 / 2;
	size_t mv_size = MB_WIDTH(width) * MB_HEIGHT(height) / 4;
	int ret;

	ctx->hw.vp8e.ctrl_buf = dma_alloc_coherent(vpu->dev, CTRL_BUF_SIZE,
					&ctx->hw.vp8e.ctrl_buf_dma, GFP_KERNEL);
	if (!ctx->hw.vp8e.ctrl_buf) {
		vpu_err("failed to allocate ctrl buffer\n");
		return -ENOMEM;
	}

	ctx->hw.vp8e.mv_buf = dma_alloc_coherent(vpu->dev, mv_size,
					&ctx->hw.vp8e.mv_buf_dma, GFP_KERNEL);
	if (!ctx->hw.vp8e.mv_buf) {
		vpu_err("failed to allocate MV buffer\n");
		ret = -ENOMEM;
		goto err_ctrl_buf;
	}

	ctx->hw.vp8e.ext_buf = dma_alloc_coherent(vpu->dev, 2 * ref_buf_size,
					&ctx->hw.vp8e.ext_buf_dma, GFP_KERNEL);
	if (!ctx->hw.vp8e.ext_buf) {
		vpu_err("failed to allocate ext buffer\n");
		ret = -ENOMEM;
		goto err_mv_buf;
	}
	ctx->hw.vp8e.ref_buf_dma = ctx->hw.vp8e.ext_buf_dma;

	return 0;

err_mv_buf:
	dma_free_coherent(vpu->dev, mv_size, ctx->hw.vp8e.mv_buf,
				ctx->hw.vp8e.mv_buf_dma);
err_ctrl_buf:
	dma_free_coherent(vpu->dev, CTRL_BUF_SIZE, ctx->hw.vp8e.ctrl_buf,
				ctx->hw.vp8e.ctrl_buf_dma);

	return ret;
}

static void rk3288_vpu_vp8e_exit(struct rk3288_vpu_ctx *ctx)
{
	struct rk3288_vpu_dev *vpu = ctx->dev;
	size_t width = ctx->src_fmt.width;
	size_t height = ctx->src_fmt.height;
	size_t ref_buf_size = FIX_SIZE(width, height) * 3 / 2;
	size_t mv_size = DIV_ROUND_UP(width, 16) *
				DIV_ROUND_UP(height, 16) << 2;

	dma_free_coherent(vpu->dev, CTRL_BUF_SIZE, ctx->hw.vp8e.ctrl_buf,
				ctx->hw.vp8e.ctrl_buf_dma);

	dma_free_coherent(vpu->dev, mv_size, ctx->hw.vp8e.mv_buf,
				ctx->hw.vp8e.mv_buf_dma);

	dma_free_coherent(vpu->dev, 2 * ref_buf_size, ctx->hw.vp8e.ext_buf,
				ctx->hw.vp8e.ext_buf_dma);
}

static void rk3288_vpu_vp8e_run(struct rk3288_vpu_ctx *ctx)
{
	dma_addr_t rec_buf_addr = ctx->hw.vp8e.ext_buf_dma;
	struct rk3288_vpu_dev *vpu = ctx->dev;
	u32 regs[RK3288_REG_PARAMS_SIZE / 4];
	size_t height = ctx->src_fmt.height;
	size_t width = ctx->src_fmt.width;
	dma_addr_t dst_addr;
	size_t aligned_size;
	u32 start_offset;

	memcpy(regs, ctx->reg_params, sizeof(regs));

	if (ctx->hw.vp8e.ref_buf_dma == ctx->hw.vp8e.ext_buf_dma)
		rec_buf_addr += FIX_SIZE(width, height) * 3 / 2;

	/***
	 * stream addr-->|
	 * align 64bits->|<-start offset->|
	 * |<---------header size-------->|<---dst buf---
	 ***/
	aligned_size = regs[VPU_PARAM_ENC_BASE_STREAM];
	start_offset = (regs[VPU_PARAM_ENC_STARET_OFFSET]
			& VPU_STARTET_OFFSET_MASK) >> VPU_STARTET_OFFSET_SHIFT;
	dst_addr = ctx->dst_buf + aligned_size;

	/**
	 * Userspace will pass 8 bytes aligned size(round_down) to us,
	 * so we need to plus start offset to get real header size.
	 *
	 * |<-aligned size->|<-start offset->|
	 * |<----------header size---------->|
	 */
	ctx->hw.vp8e.hdr_size = aligned_size + (start_offset >> 3);
	ctx->keyframe = !!(regs[VPU_PARAM_ENC_PICTURE_TYPE] & 0x08);

	/* 1 / 10 for header, rest for dct partion */
	ctx->hw.vp8e.dct_partition_offset = round_up(ctx->dst_size / 10, 8);

	regs[VPU_PARAM_ENC_BASE_STREAM] = dst_addr;
	regs[VPU_PARAM_ENC_BASE_CONTROL] = ctx->hw.vp8e.ctrl_buf_dma;
	regs[VPU_PARAM_ENC_BASE_MV_WRITE] = ctx->hw.vp8e.mv_buf_dma;
	regs[VPU_PARAM_ENC_BASE_PARTITION_1] = ctx->dst_buf
					+ ctx->hw.vp8e.dct_partition_offset;
	regs[VPU_PARAM_ENC_STREAM_BUF_LIMIT] = ctx->dst_size
					- ctx->hw.vp8e.dct_partition_offset;
	regs[VPU_PARAM_ENC_BASE_VP8_PROBCOUNT] = ctx->priv_dst_buf;

	/* these two tables are stored in contiguous space */
	regs[VPU_PARAM_ENC_BASE_CABAC_CTX] = ctx->priv_src_buf
						+ VP8_CABAC_CTX_OFFSET;
	regs[VPU_PARAM_ENC_BASE_VP8_SEGMENT_MAP] = ctx->priv_src_buf
						+ VP8_CABAC_CTX_OFFSET
						+ VP8_CABAC_CTX_SIZE;

	/* set ref buf */
	regs[VPU_PARAM_ENC_BASE_REF_LUM] = ctx->hw.vp8e.ref_buf_dma;
	regs[VPU_PARAM_ENC_BASE_REF_CHR] = ctx->hw.vp8e.ref_buf_dma
						+ FIX_SIZE(width, height);

	/* set rec buf */
	regs[VPU_PARAM_ENC_BASE_REC_LUM] = rec_buf_addr;
	regs[VPU_PARAM_ENC_BASE_REC_CHR] = rec_buf_addr
						+ FIX_SIZE(width, height);
	ctx->hw.vp8e.ref_buf_dma = rec_buf_addr;

	/* set src bufs */
	regs[VPU_PARAM_ENC_BASE_IN_LUM] = ctx->src_buf[0];
	regs[VPU_PARAM_ENC_BASE_IN_CB] = ctx->src_buf[1];
	regs[VPU_PARAM_ENC_BASE_IN_CR] = ctx->src_buf[2];

	/* Clear the control buffer. */
	memset(ctx->hw.vp8e.ctrl_buf, 0, CTRL_BUF_SIZE);

	/* Start the hardware. */
	rk3288_vpu_encode(vpu, regs);
}

static const struct rk3288_vpu_codec_ops mode_ops[] = {
	[RK_VPU_CODEC_VP8E] = {
		.init = rk3288_vpu_vp8e_init,
		.exit = rk3288_vpu_vp8e_exit,
		.run = rk3288_vpu_vp8e_run,
	},

	[RK_VPU_CODEC_VP8D] = {
		.init = rk3288_vpu_vp8d_init,
		.exit = rk3288_vpu_vp8d_exit,
		.run = rk3288_vpu_vp8d_run,
	}
};

void rk3288_vpu_run(struct rk3288_vpu_ctx *ctx)
{
	ctx->dev->current_ctx = ctx;
	ctx->codec_ops->run(ctx);
}

int rk3288_vpu_init(struct rk3288_vpu_ctx *ctx)
{
	enum vpu_codec_mode codec_mode;

	if (ctx->vpu_dst_fmt->codec_mode != RK_VPU_CODEC_NONE)
		codec_mode = ctx->vpu_dst_fmt->codec_mode; /* Encoder */
	else
		codec_mode = ctx->vpu_src_fmt->codec_mode; /* Decoder */

	ctx->codec_ops = &mode_ops[codec_mode];

	return ctx->codec_ops->init(ctx);
}

void rk3288_vpu_deinit(struct rk3288_vpu_ctx *ctx)
{
	ctx->codec_ops->exit(ctx);
}
