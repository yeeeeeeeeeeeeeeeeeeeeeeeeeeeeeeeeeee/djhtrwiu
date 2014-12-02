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

/* vp8 dec vpu params */
#define VPU_PARAM_DEC_SEGMENT_BASE        (0x00a / 4)
#define VPU_PARAM_DEC_OUT_BASE            (0x00d / 4)
#define VPU_PARAM_DEC_REFER0_BASE         (0x00e / 4)
#define VPU_PARAM_DEC_REFER4_BASE         (0x012 / 4)
#define VPU_PARAM_DEC_REFER5_BASE         (0x013 / 4)
/* same as REFER13 */
#define VPU_PARAM_DEC_VP6HWPART1_BASE     (0x01b / 4)

#define VPU_PARAM_DEC_PIC_MB_WIDTH        (0x04 / 4)
#define VPU_PIC_MB_WIDTH_MASK             0x000001FF
#define VPU_PIC_MB_WIDTH_SHIFT            23

#define VPU_PARAM_DEC_PIC_MB_HEIGHT       (0x04 / 4)
#define VPU_PIC_MB_HEIGHT_MASK            0x000000FF
#define VPU_PIC_MB_HEIGHT_SHIFT           11

#define VPU_PARAM_DEC_PIC_MB_W_EXT        (0x04 / 4)
#define VPU_PIC_MB_W_EXT_MASK             0x00000007
#define VPU_PIC_MB_W_EXT_SHIFT            3

#define VPU_PARAM_DEC_PIC_MB_H_EXT        (0x04 / 4)
#define VPU_PIC_MB_H_EXT_MASK             0x00000007
#define VPU_PIC_MB_H_EXT_SHIFT            0

#define VPU_PARAM_DEC_OUT_DIS             (0x03 / 4)
#define VPU_OUT_DIS_MASK                  0x00000001
#define VPU_OUT_DIS_SHIFT                 15

#define VPU_PARAM_DEC_GREF_SIGN_BIAS      (0x012 / 4)
#define VPU_GREF_SIGN_BIAS_MASK           0x00000001
#define VPU_GREF_SIGN_BIAS_SHIFT          0

#define VPU_PARAM_DEC_PIC_INTER_E         (0x03 / 4)
#define VPU_PIC_INTER_E_MASK              0x00000001
#define VPU_PIC_INTER_E_SHIFT             20

#define VPU_PARAM_DEC_SKIP_MODE           (0x03 / 4)
#define VPU_SKIP_MODE_MASK                0x00000001
#define VPU_SKIP_MODE_SHIFT               26

#define VPU_PARAM_DEC_FILT_TYPE           (0x01e / 4)
#define VPU_FILT_TYPE_MASK                0x00000001
#define VPU_FILT_TYPE_SHIFT               31

#define VPU_PARAM_DEC_FILT_SHARPNESS      (0x01e / 4)
#define VPU_FILT_SHARPNESS_MASK           0x00000007
#define VPU_FILT_SHARPNESS_SHIFT          28

#define VPU_PARAM_DEC_FILT_LEVEL_0        (0x020 / 4)
#define VPU_FILT_LEVEL_0_MASK             0x0000003F
#define VPU_FILT_LEVEL_0_SHIFT            18

#define VPU_PARAM_DEC_FILT_LEVEL_1        (0x020 / 4)
#define VPU_FILT_LEVEL_1_MASK             0x0000003F
#define VPU_FILT_LEVEL_1_SHIFT            12

#define VPU_PARAM_DEC_FILT_LEVEL_2        (0x020 / 4)
#define VPU_FILT_LEVEL_2_MASK             0x0000003F
#define VPU_FILT_LEVEL_2_SHIFT            6

#define VPU_PARAM_DEC_FILT_LEVEL_3        (0x020 / 4)
#define VPU_FILT_LEVEL_3_MASK             0x0000003F
#define VPU_FILT_LEVEL_3_SHIFT            0

#define VPU_PARAM_DEC_SEGMENT_E           (0x00a / 4)
#define VPU_SEGMENT_E_MASK                0x00000001
#define VPU_SEGMENT_E_SHIFT               0

#define VPU_PARAM_DEC_SEGMENT_UPD_E       (0x00a / 4)
#define VPU_SEGMENT_UPD_E_MASK            0x00000001
#define VPU_SEGMENT_UPD_E_SHIFT           1

#define VPU_PARAM_DEC_FILTERING_DIS       (0x003 / 4)
#define VPU_FILTERING_DIS_MASK            0x00000001
#define VPU_FILTERING_DIS_SHIFT           14

#define VPU_PARAM_DEC_CH_MV_RES           (0x007 / 4)
#define VPU_CH_MV_RES_MASK                0x00000001
#define VPU_CH_MV_RES_SHIFT               13

#define VPU_PARAM_DEC_BILIN_MC_E          (0x007 / 4)
#define VPU_BILIN_MC_E_MASK               0x00000001
#define VPU_BILIN_MC_E_SHIFT              12

#define VPU_PARAM_DEC_BOOLEAN_VALUE       (0x005 / 4)
#define VPU_BOOLEAN_VALUE_MASK            0x000000ff
#define VPU_BOOLEAN_VALUE_SHIFT           8

#define VPU_PARAM_DEC_BOOLEAN_RANGE       (0x005 / 4)
#define VPU_BOOLEAN_RANGE_MASK            0x000000ff
#define VPU_BOOLEAN_RANGE_SHIFT           0

#define VPU_PARAM_DEC_QUANT_0             (0x021 / 4)
#define VPU_QUANT_0_MASK                  0x000007ff
#define VPU_QUANT_0_SHIFT                 11

#define VPU_PARAM_DEC_QUANT_1             (0x021 / 4)
#define VPU_QUANT_1_MASK                  0x000007ff
#define VPU_QUANT_1_SHIFT                 0

#define VPU_PARAM_DEC_QUANT_2             (0x02e / 4)
#define VPU_QUANT_2_MASK                  0x000007ff
#define VPU_QUANT_2_SHIFT                 11

#define VPU_PARAM_DEC_QUANT_3             (0x02e / 4)
#define VPU_QUANT_3_MASK                  0x000007ff
#define VPU_QUANT_3_SHIFT                 0

#define VPU_PARAM_DEC_QUANT_DELTA_0       (0x021 / 4)
#define VPU_QUANT_DELTA_0_MASK            0x0000001f
#define VPU_QUANT_DELTA_0_SHIFT           27

#define VPU_PARAM_DEC_QUANT_DELTA_1       (0x021 / 4)
#define VPU_QUANT_DELTA_1_MASK            0x0000001f
#define VPU_QUANT_DELTA_1_SHIFT           22

#define VPU_PARAM_DEC_QUANT_DELTA_2       (0x02e / 4)
#define VPU_QUANT_DELTA_2_MASK            0x0000001f
#define VPU_QUANT_DELTA_2_SHIFT           27

#define VPU_PARAM_DEC_QUANT_DELTA_3       (0x02e / 4)
#define VPU_QUANT_DELTA_3_MASK            0x0000001f
#define VPU_QUANT_DELTA_3_SHIFT           22

#define VPU_PARAM_DEC_QUANT_DELTA_4       (0x02f / 4)
#define VPU_QUANT_DELTA_4_MASK            0x0000001f
#define VPU_QUANT_DELTA_4_SHIFT           27

#define VPU_PARAM_DEC_FILT_REF_ADJ_0      (0x01f / 4)
#define VPU_FILT_REF_ADJ_0_MASK           0x0000007f
#define VPU_FILT_REF_ADJ_0_SHIFT          21

#define VPU_PARAM_DEC_FILT_REF_ADJ_1      (0x01f / 4)
#define VPU_FILT_REF_ADJ_1_MASK           0x0000007f
#define VPU_FILT_REF_ADJ_1_SHIFT          14

#define VPU_PARAM_DEC_FILT_REF_ADJ_2      (0x01f / 4)
#define VPU_FILT_REF_ADJ_2_MASK           0x0000007f
#define VPU_FILT_REF_ADJ_2_SHIFT          7

#define VPU_PARAM_DEC_FILT_REF_ADJ_3      (0x01f / 4)
#define VPU_FILT_REF_ADJ_3_MASK           0x0000007f
#define VPU_FILT_REF_ADJ_3_SHIFT          0

#define VPU_PARAM_DEC_FILT_MB_ADJ_0       (0x01e / 4)
#define VPU_FILT_MB_ADJ_0_MASK            0x0000007f
#define VPU_FILT_MB_ADJ_0_SHIFT           21

#define VPU_PARAM_DEC_FILT_MB_ADJ_1       (0x01e / 4)
#define VPU_FILT_MB_ADJ_1_MASK            0x0000007f
#define VPU_FILT_MB_ADJ_1_SHIFT           14

#define VPU_PARAM_DEC_FILT_MB_ADJ_2       (0x01e / 4)
#define VPU_FILT_MB_ADJ_2_MASK            0x0000007f
#define VPU_FILT_MB_ADJ_2_SHIFT           7

#define VPU_PARAM_DEC_FILT_MB_ADJ_3       (0x01e / 4)
#define VPU_FILT_MB_ADJ_3_MASK            0x0000007f
#define VPU_FILT_MB_ADJ_3_SHIFT           0

#define VPU_PARAM_DEC_STRM1_START_BIT     (0x005 / 4)
#define VPU_STRM1_START_BIT_MASK          0x0000003f
#define VPU_STRM1_START_BIT_SHIFT         18

#define VPU_PARAM_DEC_STREAM_LEN          (0x006 / 4)
#define VPU_STREAM_LEN_MASK               0x00ffffff
#define VPU_STREAM_LEN_SHIFT              0

#define VPU_PARAM_DEC_STREAM1_LEN         (0x009 / 4)
#define VPU_STREAM1_LEN_MASK              0x00ffffff
#define VPU_STREAM1_LEN_SHIFT             0

#define VPU_PARAM_DEC_COEFFS_PART_AM      (0x009 / 4)
#define VPU_COEFFS_PART_AM_MASK           0x0000000f
#define VPU_COEFFS_PART_AM_SHIFT          24

#define VPU_REG_ENC_GATE_BIT		BIT(4)
#define VPU_REG_ENC_INTERRUPT_BIT	BIT(0)

#define VPU_STARTET_OFFSET_MASK		(0x3f << 23)
#define VPU_STARTET_OFFSET_SHIFT	23

#define VPU_REG_DEC_INTERRUPT		0x4

#define VPU_REG_DEC_INTERRUPT_BIT	BIT(8)

#define VP8_CABAC_CTX_OFFSET		192
#define VP8_CABAC_CTX_SIZE		((55 + 96) << 3)

#define FIX_SIZE(w, h)			(round_up(w, 16) * round_up(h, 16))

#define CTRL_BUF_SIZE			1024

#define VP8_KEY_FRAME_HDR_SIZE		10
#define VP8_INTER_FRAME_HDR_SIZE	3

#define DEC_8190_ALIGN_MASK         0x07U
#define CLIP3(l, h, v)		((v) < (l) ? (l) : ((v) > (h) ? (h) : (v)))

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
	dev_info(vpu->dev, "power on\n");

	/* TODO: Clock gating. */

	pm_runtime_get_sync(vpu->dev);

	dev_info(vpu->dev, "done\n");
}

static void rk3288_vpu_power_off(struct rk3288_vpu_dev *vpu)
{
	dev_info(vpu->dev, "power off\n");

	pm_runtime_mark_last_busy(vpu->dev);
	pm_runtime_put_autosuspend(vpu->dev);

	/* TODO: Clock gating. */

	dev_info(vpu->dev, "done\n");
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

	pr_info("%s: hdr_size = %u, ext_hdr_size = %u, data_size = %u\n",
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

static int rk3288_vpu_vp8d_init(struct rk3288_vpu_ctx *ctx)
{
	return 0;
}

static void rk3288_vpu_vp8d_exit(struct rk3288_vpu_ctx *ctx)
{

}

static inline void rk3288_vpu_set_reg(u32 *reg, u32 idx, u32 mask, u32 lsb, u32 value)
{
	u32 new_val;

	new_val = ((value << lsb) & mask) | (reg[idx] & ~mask);
	reg[idx] = new_val;
}

static void rk3288_vpu_vp8d_run(struct rk3288_vpu_ctx *ctx)
{
	u32 regs[RK3288_REG_PARAMS_SIZE / 4];
	size_t width = ctx->src_fmt.width;
	size_t height = ctx->src_fmt.height;
	struct rk3288_vpu_dev *vpu = ctx->dev;
	u32 mb_width, mb_height;

	/* init register file */
	memcpy(regs, ctx->reg_params, sizeof(regs));

	/* set segment map address */
	regs[VPU_PARAM_DEC_SEGMENT_BASE] = ctx->hw.vp8d.segment_map_dma;

	/* set frame dimensions */
	mb_width = (width + 15) >> 4;
	mb_height = (height + 15) >> 4;
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_PIC_MB_WIDTH, VPU_PIC_MB_WIDTH_MASK,
		VPU_PIC_MB_WIDTH_SHIFT, mb_width & 0x1FF);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_PIC_MB_HEIGHT, VPU_PIC_MB_HEIGHT_MASK,
		VPU_PIC_MB_HEIGHT_SHIFT, mb_height & 0xFF);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_PIC_MB_W_EXT, VPU_PIC_MB_W_EXT_MASK,
		VPU_PIC_MB_W_EXT_SHIFT, mb_width >> 9);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_PIC_MB_H_EXT, VPU_PIC_MB_H_EXT_MASK,
		VPU_PIC_MB_H_EXT_SHIFT, mb_height >> 8);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_OUT_DIS, VPU_OUT_DIS_MASK,
		VPU_OUT_DIS_SHIFT, 0);

	/* set output frame buffer address */
	regs[VPU_PARAM_DEC_OUT_BASE] = ctx->dst_buf;

	/* set reference frame address */
	if (ctx->keyframe) {
		u32 uv_base = ctx->dst_buf + ((mb_width * mb_height) << 8);
		regs[VPU_PARAM_DEC_REFER0_BASE] = uv_base;
	} else if (ctx->hw.vp8d.ref_buf_dma){
		/* TODO: use (ctx->hw.vp8d.ref_buf_dma != null)
		   to judge ref buf is enough? */
		regs[VPU_PARAM_DEC_REFER0_BASE] = ctx->hw.vp8d.ref_buf_dma;
	} else {
		regs[VPU_PARAM_DEC_REFER0_BASE] = ctx->dst_buf;
	}

	/*
	 * set golden reference frame buffer address
	 * TODO: use (data->golden_buf != null) to judge golden buf is enough?
	 */
	if (ctx->hw.vp8d.golden_buf_dma) {
		regs[VPU_PARAM_DEC_REFER4_BASE] = ctx->hw.vp8d.golden_buf_dma;
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_GREF_SIGN_BIAS, VPU_GREF_SIGN_BIAS_MASK,
			VPU_GREF_SIGN_BIAS_SHIFT, ctx->hw.vp8d.ref_sign_bias[0]);
	} else {
		regs[VPU_PARAM_DEC_REFER4_BASE] = ctx->dst_buf;
	}

	/*
	 * set alternate reference frame buffer address
	 * TODO: use (data->alternate_buf != null) to judge alternate buf is enough?
	 */
	if (ctx->hw.vp8d.alternate_buf_dma) {
		regs[VPU_PARAM_DEC_REFER5_BASE] = ctx->hw.vp8d.alternate_buf_dma;
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_GREF_SIGN_BIAS, VPU_GREF_SIGN_BIAS_MASK,
			VPU_GREF_SIGN_BIAS_SHIFT, ctx->hw.vp8d.ref_sign_bias[1]);
	} else {
		regs[VPU_PARAM_DEC_REFER5_BASE] = ctx->dst_buf;
	}

	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_PIC_INTER_E, VPU_PIC_INTER_E_MASK,
		VPU_PIC_INTER_E_SHIFT, !ctx->keyframe);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_SKIP_MODE, VPU_SKIP_MODE_MASK,
		VPU_SKIP_MODE_SHIFT, !ctx->hw.vp8d.coeff_skip_mode);

	/* set loop filter */
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_TYPE, VPU_FILT_TYPE_MASK,
		VPU_FILT_TYPE_SHIFT, ctx->hw.vp8d.loop_filter_type);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_SHARPNESS, VPU_FILT_SHARPNESS_MASK,
		VPU_FILT_SHARPNESS_SHIFT, ctx->hw.vp8d.loop_filter_sharpness);
	if (!ctx->hw.vp8d.segmentation_enabled) {
		regs[VPU_PARAM_DEC_FILT_LEVEL_0] = ctx->hw.vp8d.loop_filter_level;
	} else if (ctx->hw.vp8d.segment_filter_mode) {
		/* absolute mode */
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_LEVEL_0, VPU_FILT_LEVEL_0_MASK,
			VPU_FILT_LEVEL_0_SHIFT, ctx->hw.vp8d.segment_filter[0]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_LEVEL_1, VPU_FILT_LEVEL_1_MASK,
			VPU_FILT_LEVEL_1_SHIFT, ctx->hw.vp8d.segment_filter[1]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_LEVEL_2, VPU_FILT_LEVEL_2_MASK,
			VPU_FILT_LEVEL_2_SHIFT, ctx->hw.vp8d.segment_filter[2]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_LEVEL_3, VPU_FILT_LEVEL_3_MASK,
			VPU_FILT_LEVEL_3_SHIFT, ctx->hw.vp8d.segment_filter[3]);
	} else {
		/* delta mode */
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_LEVEL_0, VPU_FILT_LEVEL_0_MASK,
			VPU_FILT_LEVEL_0_SHIFT, CLIP3(0, 63,
			ctx->hw.vp8d.loop_filter_level + ctx->hw.vp8d.segment_filter[0]));
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_LEVEL_1, VPU_FILT_LEVEL_1_MASK,
			VPU_FILT_LEVEL_1_SHIFT, CLIP3(0, 63,
			ctx->hw.vp8d.loop_filter_level + ctx->hw.vp8d.segment_filter[1]));
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_LEVEL_2, VPU_FILT_LEVEL_2_MASK,
			VPU_FILT_LEVEL_2_SHIFT, CLIP3(0, 63,
			ctx->hw.vp8d.loop_filter_level + ctx->hw.vp8d.segment_filter[2]));
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_LEVEL_3, VPU_FILT_LEVEL_3_MASK,
			VPU_FILT_LEVEL_3_SHIFT, CLIP3(0, 63,
			ctx->hw.vp8d.loop_filter_level + ctx->hw.vp8d.segment_filter[3]));
	}

	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_SEGMENT_E, VPU_SEGMENT_E_MASK,
		VPU_SEGMENT_E_SHIFT, ctx->hw.vp8d.segmentation_enabled);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_SEGMENT_UPD_E, VPU_SEGMENT_UPD_E_MASK,
		VPU_SEGMENT_UPD_E_SHIFT, ctx->hw.vp8d.segmentation_map_update);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILTERING_DIS, VPU_FILTERING_DIS_MASK,
		VPU_FILTERING_DIS_SHIFT, ctx->hw.vp8d.segmentation_map_update);

	/* full pell chroma mvs for VP8 version 3 */
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_CH_MV_RES, VPU_CH_MV_RES_MASK,
		VPU_CH_MV_RES_SHIFT, (ctx->hw.vp8d.vp_version != 3));
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_BILIN_MC_E, VPU_BILIN_MC_E_MASK,
		VPU_BILIN_MC_E_SHIFT, (ctx->hw.vp8d.decode_mode == VP8HWD_VP8 &&
		(ctx->hw.vp8d.vp_version & 0x3)));

	/* first bool decoder status */
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_BOOLEAN_VALUE, VPU_BOOLEAN_VALUE_MASK,
		VPU_BOOLEAN_VALUE_SHIFT, (ctx->hw.vp8d.bool_value >> 24) & (0xFFU));
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_BOOLEAN_RANGE, VPU_BOOLEAN_RANGE_MASK,
		VPU_BOOLEAN_RANGE_SHIFT, (ctx->hw.vp8d.bool_range & (0xFFU)));

	/* set quantization parameters */
	if (!ctx->hw.vp8d.segmentation_enabled) {
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_0, VPU_QUANT_0_MASK,
			VPU_QUANT_0_SHIFT, ctx->hw.vp8d.qp_y_ac);
	} else if (ctx->hw.vp8d.segment_filter_mode){
		/* absolute mode */
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_0, VPU_QUANT_0_MASK,
			VPU_QUANT_0_SHIFT, ctx->hw.vp8d.segment_qp[0]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_1, VPU_QUANT_1_MASK,
			VPU_QUANT_1_SHIFT, ctx->hw.vp8d.segment_qp[1]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_2, VPU_QUANT_2_MASK,
			VPU_QUANT_2_SHIFT, ctx->hw.vp8d.segment_qp[2]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_3, VPU_QUANT_3_MASK,
			VPU_QUANT_3_SHIFT, ctx->hw.vp8d.segment_qp[3]);
	} else {
		/* delta mode */
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_0, VPU_QUANT_0_MASK,
			VPU_QUANT_0_SHIFT, CLIP3(0, 127,
			ctx->hw.vp8d.qp_y_ac + ctx->hw.vp8d.segment_qp[0]));
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_1, VPU_QUANT_1_MASK,
			VPU_QUANT_1_SHIFT, CLIP3(0, 127,
			ctx->hw.vp8d.qp_y_ac + ctx->hw.vp8d.segment_qp[1]));
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_2, VPU_QUANT_2_MASK,
			VPU_QUANT_2_SHIFT, CLIP3(0, 127,
			ctx->hw.vp8d.qp_y_ac + ctx->hw.vp8d.segment_qp[2]));
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_3, VPU_QUANT_0_MASK,
			VPU_QUANT_3_SHIFT, CLIP3(0, 127,
			ctx->hw.vp8d.qp_y_ac + ctx->hw.vp8d.segment_qp[3]));
	}
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_DELTA_0, VPU_QUANT_DELTA_0_MASK,
			VPU_QUANT_DELTA_0_SHIFT, ctx->hw.vp8d.qp_y_dc);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_DELTA_1, VPU_QUANT_DELTA_1_MASK,
			VPU_QUANT_DELTA_1_SHIFT, ctx->hw.vp8d.qp_y2_dc);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_DELTA_2, VPU_QUANT_DELTA_2_MASK,
			VPU_QUANT_DELTA_2_SHIFT, ctx->hw.vp8d.qp_y2_ac);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_DELTA_3, VPU_QUANT_DELTA_3_MASK,
			VPU_QUANT_DELTA_3_SHIFT, ctx->hw.vp8d.qp_ch_dc);
	rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_QUANT_DELTA_4, VPU_QUANT_DELTA_4_MASK,
			VPU_QUANT_DELTA_4_SHIFT, ctx->hw.vp8d.qp_ch_ac);

	if (ctx->hw.vp8d.mode_ref_lf_enabled) {
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_REF_ADJ_0, VPU_FILT_REF_ADJ_0_MASK,
			VPU_FILT_REF_ADJ_0_SHIFT, ctx->hw.vp8d.mb_ref_lf_delta[0]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_REF_ADJ_1, VPU_FILT_REF_ADJ_1_MASK,
			VPU_FILT_REF_ADJ_1_SHIFT, ctx->hw.vp8d.mb_ref_lf_delta[1]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_REF_ADJ_2, VPU_FILT_REF_ADJ_2_MASK,
			VPU_FILT_REF_ADJ_2_SHIFT, ctx->hw.vp8d.mb_ref_lf_delta[2]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_REF_ADJ_3, VPU_FILT_REF_ADJ_3_MASK,
			VPU_FILT_REF_ADJ_3_SHIFT, ctx->hw.vp8d.mb_ref_lf_delta[3]);

		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_MB_ADJ_0, VPU_FILT_MB_ADJ_0_MASK,
			VPU_FILT_MB_ADJ_0_SHIFT, ctx->hw.vp8d.mb_mode_lf_delta[0]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_MB_ADJ_1, VPU_FILT_MB_ADJ_1_MASK,
			VPU_FILT_MB_ADJ_1_SHIFT, ctx->hw.vp8d.mb_mode_lf_delta[1]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_MB_ADJ_2, VPU_FILT_MB_ADJ_2_MASK,
			VPU_FILT_MB_ADJ_2_SHIFT, ctx->hw.vp8d.mb_mode_lf_delta[2]);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_MB_ADJ_3, VPU_FILT_MB_ADJ_3_MASK,
			VPU_FILT_MB_ADJ_3_SHIFT, ctx->hw.vp8d.mb_mode_lf_delta[3]);
	} else {
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_REF_ADJ_0, VPU_FILT_REF_ADJ_0_MASK,
			VPU_FILT_REF_ADJ_0_SHIFT, 0);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_REF_ADJ_1, VPU_FILT_REF_ADJ_1_MASK,
			VPU_FILT_REF_ADJ_1_SHIFT, 0);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_REF_ADJ_2, VPU_FILT_REF_ADJ_2_MASK,
			VPU_FILT_REF_ADJ_2_SHIFT, 0);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_REF_ADJ_3, VPU_FILT_REF_ADJ_3_MASK,
			VPU_FILT_REF_ADJ_3_SHIFT, 0);

		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_MB_ADJ_0, VPU_FILT_MB_ADJ_0_MASK,
			VPU_FILT_MB_ADJ_0_SHIFT, 0);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_MB_ADJ_1, VPU_FILT_MB_ADJ_1_MASK,
			VPU_FILT_MB_ADJ_1_SHIFT, 0);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_MB_ADJ_2, VPU_FILT_MB_ADJ_2_MASK,
			VPU_FILT_MB_ADJ_2_SHIFT, 0);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_FILT_MB_ADJ_3, VPU_FILT_MB_ADJ_3_MASK,
			VPU_FILT_MB_ADJ_3_SHIFT, 0);

	}

	/*
	 * TODO: prediction filter taps
	 * normal 6-tap filters
	 */
	if ((ctx->hw.vp8d.vp_version & 0x03) == 0) {
		int i, j;

		for (i = 0; i < 8; i++) {
			for (j = 0; i < 4; j++)
				//rk3288_vpu_set_reg(regs, _tap_reg_id[i][j], mc_filter[i][j + 1]);
			if (i == 2) {
				//rk3288_vpu_set_reg(regs, HWIF_PRED_TAP_2_M1, mc_filter[i][0]);
				//rk3288_vpu_set_reg(regs, HWIF_PRED_TAP_2_4, mc_filter[i][5]);
			} else if (i == 4) {
				//rk3288_vpu_set_reg(regs, HWIF_PRED_TAP_4_M1, mc_filter[i][0]);
				//rk3288_vpu_set_reg(regs, HWIF_PRED_TAP_4_4, mc_filter[i][5]);
			} else if (i == 6) {
				//rk3288_vpu_set_reg(regs, HWIF_PRED_TAP_6_M1, mc_filter[i][0]);
				//rk3288_vpu_set_reg(regs, HWIF_PRED_TAP_6_4, mc_filter[i][5]);
			}
		}
	}

	/* set control partition */
	{
		u32 i, tmp;
		u32 hw_bit_pos;
		u32 tmp_addr;
		u32 tmp2;
		u32 byte_offset;
		u32 extra_bytes_packed = 0;
		u32 strm_bus_address = ctx->hw.vp8d.stream_buf_dma;
		u32 frame_tag_size = ctx->hw.vp8d.vp_version >= 1 ? 3 : 4;

		tmp = (ctx->hw.vp8d.stream_start_bit_pos) * 8 + (8 - ctx->hw.vp8d.stream_count);

		if (frame_tag_size == 4)
			tmp += 8;

		if (ctx->hw.vp8d.decode_mode == VP8HWD_VP8 && ctx->keyframe)
			extra_bytes_packed += 7;

		tmp += extra_bytes_packed * 8;
		tmp_addr = tmp / 8;
		hw_bit_pos = (tmp_addr & DEC_8190_ALIGN_MASK) * 8;
		tmp_addr &= (~DEC_8190_ALIGN_MASK);    /* align the base */

		hw_bit_pos += tmp & 0x7;

		byte_offset = tmp_addr;
		tmp_addr += strm_bus_address;

		/* control partition */
		regs[VPU_PARAM_DEC_VP6HWPART1_BASE] = tmp_addr;
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_STRM1_START_BIT, VPU_STRM1_START_BIT_MASK,
			VPU_STRM1_START_BIT_SHIFT, hw_bit_pos);

		/* calculate dct partition length here instead */
		tmp = ctx->hw.vp8d.stream_end_pos + frame_tag_size - ctx->hw.vp8d.dct_partition_offsets[0];
		tmp += (ctx->hw.vp8d.nbr_dct_partitions - 1) * 3;
		tmp2 = extra_bytes_packed + ctx->hw.vp8d.dct_partition_offsets[0];
		tmp += (tmp2 & 0x7);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_STREAM_LEN, VPU_STREAM_LEN_MASK,
			VPU_STREAM_LEN_SHIFT, tmp);

		/* control partition length */
		tmp = ctx->hw.vp8d.offset_to_dct_parts + frame_tag_size - (byte_offset - extra_bytes_packed);
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_STREAM1_LEN, VPU_STREAM1_LEN_MASK,
			VPU_STREAM1_LEN_SHIFT, tmp);

		/* number of dct partitions */
		rk3288_vpu_set_reg(regs, VPU_PARAM_DEC_COEFFS_PART_AM, VPU_COEFFS_PART_AM_MASK,
			VPU_COEFFS_PART_AM_SHIFT, (ctx->hw.vp8d.nbr_dct_partitions - 1));

		/* base addresses and bit offsets of dct partitions */
		for (i = 0; i < ctx->hw.vp8d.nbr_dct_partitions; i++) {
			tmp_addr = strm_bus_address + extra_bytes_packed + ctx->hw.vp8d.dct_partition_offsets[i];
			byte_offset = tmp_addr & 0x7;
			/* TODO: set dct base and dct start bit */
			//rk_vdpu_regs_write(regs, _dct_base_id[i], tmp_addr & 0xFFFFFFF8);
			//rk_vdpu_regs_write(regs, _dct_start_bit[i], byte_offset * 8);
		}
	}

	/* start the hardware */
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
