/*
 * Rockchip RK3288 VPU codec driver
 *
 * Copyright (c) 2014 Rockchip Electronics Co., Ltd.
 * 	Alpha Lin <Alpha.Lin@rock-chips.com>
 *
 * Copyright (C) 2014 Google, Inc.
 * 	Tomasz Figa <tfiga@chromium.org>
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

#include <linux/bug.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/stddef.h>
#include <linux/vmalloc.h>

#include "rk3288_vpu_hw.h"

/* TODO:fix these */
#if 1
/* TODO: correct this value */
#define VP8_SEGMENT_MAP_SIZE 1024

/* TODO: define these structs */
struct rk3288_keyframe_hdr {
};
struct rk3288_pframe_hdr {
};
#endif

#define ASSERT(x) WARN_ON(!(x))

struct rk3288_vpu_hw_work {
	struct work_struct work;
	struct rk3288_vpu_hw_context *ctx;
	struct rk3288_vpu_run_data *data;
};

/**
 * struct rk3288_vpu_reg - Information about a rk3288 vpu reg config entry
 *
 * @name:		Name of this reg entry
 * @base:		Offset(Byte) in whole regs buf
 * @mask:		Value mask
 * @lsb:		Offset(Bit) in this reg(u32) value
 */
struct rk3288_vpu_reg {
	const char* name;
	const u32 base;
	const u32 mask;
	const u32 lsb;
};

#define RK3288_VPU_REG(reg, mask, base, lsb)	\
	((struct rk3288_vpu_reg){ #reg, base, mask, lsb	})

#define RK3288_VPU_REG_DECLARE(reg, mask, base, lsb)	\
	static const struct rk3288_vpu_reg reg =	\
		RK3288_VPU_REG(reg, mask, base, lsb)

RK3288_VPU_REG_DECLARE(ENC_BASE_STREAM, 0x014, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_STARET_OFFSET, 0x094, 0x1f800000, 23);
RK3288_VPU_REG_DECLARE(ENC_BASE_CONTROL, 0x018, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_BASE_CABAC_CTX, 0x0cc, 0xffffffff, 0);
RK3288_VPU_REG_DECLARE(ENC_BASE_VP8_SEGMENT_MAP, 0x11c, 0xffffffff, 0);

/* each of these regs needs a buf (size: w * h * 3 / 2) */
static const struct rk3288_vpu_reg ENC_EXT_CTRL_REGS[] = {
	RK3288_VPU_REG(ENC_BASE_REF_LUM, 0x01c, 0xffffffff, 0),
	RK3288_VPU_REG(ENC_BASE_REF_CHR, 0x020, 0xffffffff, 0),
	RK3288_VPU_REG(ENC_BASE_REC_LUM, 0x024, 0xffffffff, 0),
	RK3288_VPU_REG(ENC_BASE_REC_CHR, 0x028, 0xffffffff, 0),
	RK3288_VPU_REG(ENC_BASE_IN_LUM, 0x02c, 0xffffffff, 0),
	RK3288_VPU_REG(ENC_BASE_IN_CB, 0x030, 0xffffffff, 0),
	RK3288_VPU_REG(ENC_BASE_IN_CR, 0x034, 0xffffffff, 0),
};

#define U32_ELEM(array, offset) (((u32 *)array)[(offset) >> 2])

static void rk3288_vpu_update_reg(struct memory_area *regs,
				  const struct rk3288_vpu_reg *reg, u32 value)
{
	u32 val = 0;
	u32 new_val = 0;

	ASSERT(((u32)regs->data % 4) == 0);
	ASSERT((reg->mask >> reg->lsb) >= value);
	ASSERT(regs->size > reg->base);

	val = U32_ELEM(regs->data, reg->base);
	new_val = ((value << reg->lsb) & reg->mask) | (val & ~(reg->mask));

	U32_ELEM(regs->data, reg->base) = new_val;
}

static int dma_alloc(struct rk3288_vpu_dev *dev, size_t size,
		     struct dma_addr *addr)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	DEFINE_DMA_ATTRS(attrs);
#endif
	memset((void *)addr, 0, sizeof(struct dma_addr));
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	dma_set_attr(DMA_ATTR_WRITE_COMBINE, &attrs);
	addr->vir_addr = dma_alloc_attrs(&dev->plat_dev->dev, size,
					 &addr->dma_addr, GFP_KERNEL, &attrs);
#else
	addr->vir_addr = dma_alloc_writecombine(&dev->plat_dev->dev, size,
						&addr->dma_addr, GFP_KERNEL);
#endif
	return addr->vir_addr == NULL ? -1 : 0;
}

static void dma_free(struct rk3288_vpu_dev *dev, size_t size,
		     struct dma_addr *addr)
{
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	DEFINE_DMA_ATTRS(attrs);
#endif
	if (addr->vir_addr == NULL)
		return;
#if (LINUX_VERSION_CODE >= KERNEL_VERSION(3, 5, 0))
	dma_set_attr(DMA_ATTR_WRITE_COMBINE, &attrs);
	dma_free_attrs(&dev->plat_dev->dev, size, addr->vir_addr,
		       addr->dma_addr, &attrs);
#else
	dma_free_writecombine(&dev->plat_dev->dev, size, addr->vir_addr,
			      addr->dma_addr);
#endif
}

void rk3288_vpu_prepare_destination(struct rk3288_vpu_hw_context *ctx,
				    void *dst, size_t dst_size,
				    struct v4l2_priv_ctrl_rk3288_dst_hdr *header)
{
	enum rk3288_dst_header_type type =
		(enum rk3288_dst_header_type)header->type;
	size_t fix_size = 0;
	size_t hdr_size = 0;

	switch (type) {
	case RK3288_KEYFRAME_HDR:
		hdr_size = sizeof(struct rk3288_keyframe_hdr);
		break;
	case RK3288_PFRAME_HDR:
		hdr_size = sizeof(struct rk3288_pframe_hdr);
		break;
	}

	fix_size = round_up(hdr_size, 8);
	ASSERT(dst_size >= fix_size);

	memset(dst, 0, fix_size);
	memcpy(dst, (void *)header->data, hdr_size);

	ctx->hdr_size = hdr_size;
}

int rk3288_vpu_init(struct rk3288_vpu_dev *dev,
		    struct rk3288_vpu_hw_context *ctx,
		    enum vpu_codec_mode type,
		    size_t width, size_t height)
{
	enum VPU_CLIENT_TYPE client_type = VPU_TYPE_BUTT;
	int i = 0;
	int ret = 0;
	int ext_ctrl_buf_size = 0;
	int ext_ctrl_buf_num = ARRAY_SIZE(ENC_EXT_CTRL_REGS);

	memset(ctx, 0, sizeof(struct rk3288_vpu_hw_context));
	ctx->dev = dev;
	ctx->type = type;
	ctx->width = width;
	ctx->height = height;

	if (dma_alloc(dev, CTRL_BUF_SIZE, &ctx->ctrl_buf) != 0) {
		vpu_err("allocate failed\n");
		ret = -ENOMEM;
		goto failed;
	}

	ctx->ext_ctrl_bufs = kzalloc(ext_ctrl_buf_num * sizeof(struct dma_addr),
				     GFP_KERNEL);
	if (ctx->ext_ctrl_bufs == NULL) {
		vpu_err("allocate failed\n");
		ret = -ENOMEM;
		goto failed;
	}

	ext_ctrl_buf_size = round_up(ctx->width, 16) * ctx->height * 3 / 2;
	for (i = 0; i < ext_ctrl_buf_num; i++) {
		if (dma_alloc(dev, ext_ctrl_buf_size,
			      &ctx->ext_ctrl_bufs[i]) != 0) {
			vpu_err("allocate failed\n");
			ret = -ENOMEM;
			goto failed;
		}
	}

	/* create work queue for hw enc/dec work */
	ctx->work_queue = create_singlethread_workqueue("vpu work queue");
	if (ctx->work_queue == NULL) {
		vpu_err("create vpu work queue failed\n");
		ret = -EINVAL;
		goto failed;
	}

	ctx->session_id = vcodec_create_session();
	if (!ctx->session_id) {
		vpu_err("failed to create session!\n");
		ret = -EINVAL;
		goto failed;
	}

	switch (type) {
	case RK_VPU_CODEC_H264E:
	case RK_VPU_CODEC_VP8E:
		client_type = VPU_ENC;
		break;
	case RK_VPU_CODEC_H264D:
	case RK_VPU_CODEC_VP8D:
		client_type = VPU_DEC;
		break;
	default:
		client_type = VPU_TYPE_BUTT;
	}
	vcodec_set_client_type(client_type, ctx->session_id);

	return ret;

failed:

	rk3288_vpu_deinit(ctx);
	return ret;
}

void rk3288_vpu_deinit(struct rk3288_vpu_hw_context *ctx)
{
	int i = 0;
	int ext_ctrl_buf_size = 0;
	int ext_ctrl_buf_num = ARRAY_SIZE(ENC_EXT_CTRL_REGS);
	struct rk3288_vpu_dev *dev = ctx->dev;

	if (ctx->session_id) {
		vcodec_reclaim_session(ctx->session_id);
		ctx->session_id = 0;
	}

	if (ctx->work_queue != NULL) {
		destroy_workqueue(ctx->work_queue);
		ctx->work_queue = NULL;
	}

	if (ctx->ctrl_buf.vir_addr != NULL) {
		dma_free(dev, CTRL_BUF_SIZE, &ctx->ctrl_buf);
		ctx->ctrl_buf.vir_addr = NULL;
	}

	ext_ctrl_buf_size = round_up(ctx->width, 16) * ctx->height * 3 / 2;
	if (ctx->ext_ctrl_bufs != NULL) {
		for (i = 0; i < ext_ctrl_buf_num; i++) {
			if (ctx->ext_ctrl_bufs[i].vir_addr == NULL)
				continue;
			dma_free(dev, ext_ctrl_buf_size,
				 &ctx->ext_ctrl_bufs[i]);
			ctx->ext_ctrl_bufs[i].vir_addr = NULL;
		}
		kfree(ctx->ext_ctrl_bufs);
		ctx->ext_ctrl_bufs = NULL;
	}
}

static void rockchip_vpu_task_func(struct work_struct *work)
{
	int ret = 0;
	struct rk3288_vpu_hw_work *hw_work = container_of(work,
					     struct rk3288_vpu_hw_work,
					     work);
	struct rk3288_vpu_hw_context *ctx = hw_work->ctx;
	struct rk3288_vpu_run_data *data = hw_work->data;

	switch (ctx->type) {
	case RK_VPU_CODEC_H264D:
	case RK_VPU_CODEC_VP8D:
	case RK_VPU_CODEC_H264E: {
		vpu_err("skip for now\n");
		break;
	}
	case RK_VPU_CODEC_VP8E: {
		int i = 0;
		int ext_ctrl_buf_num = ARRAY_SIZE(ENC_EXT_CTRL_REGS);
		struct memory_area *regs = data->cpu_parameters;

		dma_addr_t dst_buf = data->dst_buf + ctx->hdr_size;
		dma_addr_t stream_addr = round_up(dst_buf, 8);
		u32 bit_offset = (stream_addr - dst_buf) << 3;

		rk3288_vpu_update_reg(regs, &ENC_BASE_STREAM, stream_addr);
		rk3288_vpu_update_reg(regs, &ENC_STARET_OFFSET, bit_offset);
		rk3288_vpu_update_reg(regs, &ENC_BASE_CONTROL,
				      ctx->ctrl_buf.dma_addr);

		for (i = 0; i < ext_ctrl_buf_num; i++) {
			rk3288_vpu_update_reg(regs, &ENC_EXT_CTRL_REGS[i],
					      ctx->ext_ctrl_bufs[i].dma_addr);
		}

		/* these two tables are stored in contiguous space */
		rk3288_vpu_update_reg(regs, &ENC_BASE_CABAC_CTX,
				      data->priv_src_buf);
		rk3288_vpu_update_reg(regs, &ENC_BASE_VP8_SEGMENT_MAP,
				      data->priv_src_buf + VP8_SEGMENT_MAP_SIZE);

		/* write regs buf to hw */
		vcodec_set_reg(regs, ctx->session_id);

		/* TODO:remove workqueue, handle this in irq handler */
		/* trigger encode and wait for result */
		ret = vcodec_get_reg(regs, ctx->session_id);

		/* TODO:process priv buf & output buf somewhere before post */
		break;
	}
	default: {
		vpu_err("unknown vpu work type %d\n", ctx->type);
		break;
	}
	}

	/* TODO:call this in irq handler */
	rk3288_vpu_run_done(ctx, data, ret);
	kfree(hw_work);
}

void rk3288_vpu_run(struct rk3288_vpu_hw_context *ctx,
		    struct rk3288_vpu_run_data *data)
{
	struct rk3288_vpu_hw_work *hw_work = NULL;

	hw_work = kzalloc(sizeof(struct rk3288_vpu_hw_work), GFP_KERNEL);
	if (hw_work == NULL) {
		vpu_err("allocate failed\n");
		rk3288_vpu_run_done(ctx, data, -ENOMEM);
		return;
	}

	hw_work->ctx = ctx;
	hw_work->data = data;

	INIT_WORK(&hw_work->work, rockchip_vpu_task_func);
	queue_work(ctx->work_queue, &hw_work->work);
}
