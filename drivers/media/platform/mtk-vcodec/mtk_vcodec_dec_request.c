/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Yunfei Dong <yunfei.dong@mediatek.com>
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

#include <media/videobuf2-dma-contig.h>
#include <media/v4l2-event.h>
#include <media/v4l2-mem2mem.h>

#include <linux/semaphore.h>

#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_dec.h"
#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_util.h"
#include "vdec_drv_if.h"
#include "mtk_vcodec_dec_pm.h"
#include "mtk_vcodec_dec_request.h"

#define OUT_FMT_IDX	0
#define CAP_FMT_IDX	1

static const struct mtk_slice_control mtk_slice_controls[] = {
	[MTK_SLICE_CTRL_DEC_H264_SPS] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_SPS,
		.type = V4L2_CTRL_TYPE_H264_SPS,
		.name = "H264 SPS Parameters",
		.codec_type = MTK_VDEC_H264,
	},
	[MTK_SLICE_CTRL_DEC_H264_PPS] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_PPS,
		.type = V4L2_CTRL_TYPE_H264_PPS,
		.name = "H264 PPS Parameters",
		.codec_type = MTK_VDEC_H264,
	},
	[MTK_SLICE_CTRL_DEC_H264_SCALING_MATRIX] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_SCALING_MATRIX,
		.type = V4L2_CTRL_TYPE_H264_SCALING_MATRIX,
		.name = "H264 Scaling Matrix",
		.codec_type = MTK_VDEC_H264,
	},
	[MTK_SLICE_CTRL_DEC_H264_SLICE_PARAM] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_SLICE_PARAM,
		.type = V4L2_CTRL_TYPE_H264_SLICE_PARAM,
		.name = "H264 Slice Parameters",
		.codec_type = MTK_VDEC_H264,
	},
	[MTK_SLICE_CTRL_DEC_H264_DECODE_PARAM] = {
		.id = V4L2_CID_MPEG_VIDEO_H264_DECODE_PARAM,
		.type = V4L2_CTRL_TYPE_H264_DECODE_PARAM,
		.name = "H264 Decode Parameters",
		.codec_type = MTK_VDEC_H264,
	},
	[MTK_MIN_BUFFERS_FOR_CAPTURE] = {
		.id = V4L2_CID_MIN_BUFFERS_FOR_CAPTURE,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.name = "MIN Buffers For Capture",
	},
};

static struct mtk_video_fmt mtk_video_formats[] = {
	{
		.fourcc = V4L2_PIX_FMT_H264_SLICE,
		.type = MTK_FMT_DEC,
		.num_planes = 1,
	},
	{
		.fourcc = V4L2_PIX_FMT_NV12,//.fourcc = V4L2_PIX_FMT_MT21C,
		.type = MTK_FMT_FRAME,
		.num_planes = 1,
	},
};

static struct mtk_codec_framesizes mtk_vdec_framesizes[] = {
	{
		.fourcc	= V4L2_PIX_FMT_H264_SLICE,
		.stepwise = {  MTK_VDEC_MIN_W, MTK_VDEC_MAX_W, 16,
				MTK_VDEC_MIN_H, MTK_VDEC_MAX_H, 16 },
	},
};

#define NUM_SUPPORTED_FRAMESIZE ARRAY_SIZE(mtk_vdec_framesizes)
#define NUM_FORMATS ARRAY_SIZE(mtk_video_formats)

static struct vdec_fb *vdec_get_cap_buffer(struct mtk_vcodec_ctx *ctx)
{
	struct mtk_video_dec_buf *framebuf;
	struct vb2_v4l2_buffer *vb2_v4l2;
	struct vb2_buffer *dst_buf;
	unsigned long timeout;
	struct vdec_fb *pfb;

	timeout = msecs_to_jiffies(1000);
	down_timeout(&ctx->dec_params.cap_count_sem, timeout);
	vb2_v4l2 = v4l2_m2m_next_dst_buf(ctx->m2m_ctx);
	if (vb2_v4l2 == NULL) {
		mtk_v4l2_debug(1, "[%d] dst_buf empty!!", ctx->id);
		return NULL;
	}

	dst_buf = &vb2_v4l2->vb2_buf;
	framebuf = container_of(vb2_v4l2, struct mtk_video_dec_buf, vb);

	pfb = &framebuf->frame_buffer;
	pfb->base_y.va = vb2_plane_vaddr(dst_buf, 0);
	pfb->base_y.dma_addr = vb2_dma_contig_plane_dma_addr(dst_buf, 0);
	//pfb->base_y.size = ctx->picinfo.y_bs_sz + ctx->picinfo.y_len_sz;
	pfb->base_y.size = ctx->q_data[MTK_Q_DATA_DST].sizeimage[0];

	if (ctx->q_data[MTK_Q_DATA_DST].fmt->num_planes == 2) {
		pfb->base_c.va = vb2_plane_vaddr(dst_buf, 1);
		pfb->base_c.dma_addr =
			vb2_dma_contig_plane_dma_addr(dst_buf, 1);
		//pfb->base_c.size = ctx->picinfo.c_bs_sz + ctx->picinfo.c_len_sz;
		pfb->base_c.size = ctx->q_data[MTK_Q_DATA_DST].sizeimage[1];
	}
	mtk_v4l2_debug(1,
		"id=%d Framebuf  pfb=%p VA=%p Y_DMA=%pad C_DMA=%pad Size=%zx frame_count = %d",
		dst_buf->index, pfb,
		pfb->base_y.va, &pfb->base_y.dma_addr,
		&pfb->base_c.dma_addr, pfb->base_y.size,
		ctx->decoded_frame_cnt);

	return pfb;
}

static void vdec_free_out_buffer(struct mtk_vcodec_ctx *ctx,
				struct mtk_vcodec_mem *bs_buffer, int flags)
{
	struct mtk_video_dec_bs *out_buf;

	if (bs_buffer == NULL) {
		mtk_v4l2_err("Free bitstream buffer fail.");
		return;
	}
	out_buf = container_of(bs_buffer, struct mtk_video_dec_bs,
					bs_buffer);

	if (out_buf->used) {
		mtk_v4l2_debug(2,
			"Free bitsteam buffer id = %d to done_list",
			out_buf->vb.vb2_buf.index);

		v4l2_m2m_src_buf_remove(ctx->m2m_ctx);
		if (flags) {
			v4l2_m2m_buf_done(&out_buf->vb, VB2_BUF_STATE_ERROR);
			if (flags == -EIO)
				out_buf->error = true;
		} else
			v4l2_m2m_buf_done(&out_buf->vb, VB2_BUF_STATE_DONE);
		out_buf->used = false;
	} else
		mtk_v4l2_err("Free bitsteam buffer id = %d not used",
				out_buf->vb.vb2_buf.index);
}

static void vdec_free_cap_buffer(struct mtk_vcodec_ctx *ctx,
				struct vdec_fb *frame_buffer, int flags)
{
	struct mtk_video_dec_buf *vdec_frame_buf;
	unsigned int cap_y_size = 0, cap_c_size = 0;

	if (frame_buffer == NULL) {
		mtk_v4l2_err("Free frame buffer fail.");
		return;
	}
	vdec_frame_buf = container_of(frame_buffer, struct mtk_video_dec_buf,
					frame_buffer);
	if (flags == 1) {
		cap_y_size = 0;
		cap_c_size = 0;
	} else {
		cap_y_size = ctx->q_data[MTK_Q_DATA_DST].sizeimage[0];
		cap_c_size = ctx->q_data[MTK_Q_DATA_DST].sizeimage[1];
	}

	if (vdec_frame_buf->used) {
		v4l2_m2m_dst_buf_remove(ctx->m2m_ctx);

		vb2_set_plane_payload(&vdec_frame_buf->vb.vb2_buf, 0,
			cap_y_size);
		if (ctx->q_data[MTK_Q_DATA_DST].fmt->num_planes == 2)
			vb2_set_plane_payload(&vdec_frame_buf->vb.vb2_buf, 1,
				cap_c_size);

		mtk_v4l2_debug(2,
			"Free frame buffer id = %d to done_list",
			vdec_frame_buf->vb.vb2_buf.index);
		if (flags == 1)
			vdec_frame_buf->vb.flags |= V4L2_BUF_FLAG_LAST;
		vdec_frame_buf->vb.vb2_buf.timestamp
			= vdec_frame_buf->timestamp;
		v4l2_m2m_buf_done(&vdec_frame_buf->vb, VB2_BUF_STATE_DONE);
		vdec_frame_buf->used = false;
	} else
		mtk_v4l2_err("Free frame buffer id = %d not used",
				vdec_frame_buf->vb.vb2_buf.index);
}

static void vb2ops_vdec_buf_request_complete(struct vb2_buffer *vb)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);

	v4l2_ctrl_request_complete(vb->req_obj.req, &ctx->ctrl_hdl);
}

static int fops_media_request_validate(struct media_request *mreq)
{
	struct mtk_vcodec_ctx *ctx = NULL;
	struct media_request_object *req_obj;
	struct v4l2_ctrl_handler *parent_hdl, *hdl;
	struct v4l2_ctrl *ctrl_test;
	unsigned int buffer_cnt;
	unsigned int i;

	buffer_cnt = vb2_request_buffer_cnt(mreq);
	if (!buffer_cnt) {
		mtk_v4l2_err("Request count is zero");
		return -ENOENT;
	} else if (buffer_cnt > 1) {
		mtk_v4l2_err("Request count is too much %d", buffer_cnt);
		return -EINVAL;
	}

	list_for_each_entry(req_obj, &mreq->objects, list) {
		struct vb2_buffer *vb;

		if (vb2_request_object_is_buffer(req_obj)) {
			vb = container_of(req_obj, struct vb2_buffer, req_obj);
			ctx = vb2_get_drv_priv(vb->vb2_queue);
			break;
		}
	}

	if (!ctx)
		return -ENOENT;

	parent_hdl = &ctx->ctrl_hdl;

	hdl = v4l2_ctrl_request_hdl_find(mreq, parent_hdl);
	if (!hdl) {
		mtk_v4l2_err("Missing codec control(s)\n");
		return -ENOENT;
	}

	for (i = 0; i < ctx->dev->vdec_pdata->num_ctrls; i++) {
		if (mtk_slice_controls[i].codec_type !=
			ctx->dec_params.current_codec)
			continue;

		ctrl_test = v4l2_ctrl_request_hdl_ctrl_find(hdl,
					  mtk_slice_controls[i].id);
		if (!ctrl_test) {
			mtk_v4l2_err("Missing required codec control\n");
			return -ENOENT;
		}
	}

	v4l2_ctrl_request_hdl_put(hdl);

	return vb2_request_validate(mreq);
}

static void mtk_vdec_worker(struct work_struct *work)
{
	struct mtk_vcodec_ctx *ctx = container_of(work, struct mtk_vcodec_ctx,
				decode_work);
	struct mtk_vcodec_dev *dev = ctx->dev;
	struct vb2_buffer *src_buf;
	struct mtk_vcodec_mem *buf;
	struct mtk_video_dec_bs *src_buf_info;
	struct vb2_v4l2_buffer *src_vb2_v4l2;
	bool res_chg = false;
	int ret;

	src_vb2_v4l2 = v4l2_m2m_next_src_buf(ctx->m2m_ctx);
	if (src_vb2_v4l2 == NULL) {
		v4l2_m2m_job_finish(dev->m2m_dev_dec, ctx->m2m_ctx);
		mtk_v4l2_debug(1, "[%d] src_buf empty!!", ctx->id);
		return;
	}

	src_buf = &src_vb2_v4l2->vb2_buf;
	src_buf_info = container_of(src_vb2_v4l2, struct mtk_video_dec_bs, vb);

	mtk_v4l2_debug(3, "[%d] (%d) id=%d, vb=%p buf_info = %p",
			ctx->id, src_buf->vb2_queue->type,
			src_buf->index, src_buf, src_buf_info);

	if (src_buf_info->lastframe) {
		mtk_v4l2_debug(1, "Got empty flush input buffer.");

		vdec_if_req_decode(ctx, NULL, &res_chg);
		v4l2_m2m_job_finish(dev->m2m_dev_dec, ctx->m2m_ctx);
		return;
	}
	src_buf_info->timestamp = src_buf_info->vb.vb2_buf.timestamp;
	buf = &src_buf_info->bs_buffer;
	buf->va = vb2_plane_vaddr(src_buf, 0);
	buf->dma_addr = vb2_dma_contig_plane_dma_addr(src_buf, 0);
	buf->size = (size_t)src_buf->planes[0].bytesused;
	if (!buf->va) {
		v4l2_m2m_job_finish(dev->m2m_dev_dec, ctx->m2m_ctx);
		mtk_v4l2_err("[%d] id=%d src_addr is NULL!!",
				ctx->id, src_buf->index);
		return;
	}

	mtk_v4l2_debug(3, "[%d] Bitstream VA=%p DMA=%pad Size=%zx vb=%p",
			ctx->id, buf->va, &buf->dma_addr, buf->size, src_buf);
	ret = vdec_if_req_decode(ctx, buf, &res_chg);
	if (ret) {
		mtk_v4l2_err(
			" <===[%d], src_buf[%d] sz=0x%zx pts=%llu vdec_if_req_decode() ret=%d res_chg=%d===>",
			ctx->id,
			src_buf->index,
			buf->size,
			src_buf_info->vb.vb2_buf.timestamp,
			ret, res_chg);
		if (ret == -EIO) {
			mutex_lock(&ctx->lock);
			src_buf_info->error = true;
			mutex_unlock(&ctx->lock);
		}
	}

	v4l2_m2m_job_finish(dev->m2m_dev_dec, ctx->m2m_ctx);
}

static void vb2ops_vdec_buf_queue(struct vb2_buffer *vb)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	struct vb2_v4l2_buffer *vb2_v4l2 = NULL;
	struct mtk_video_dec_buf *dst_buf = NULL;
	struct mtk_video_dec_bs *src_buf = NULL;

	mtk_v4l2_debug(3, "[%d] (%d) id=%d, vb=%p",
			ctx->id, vb->vb2_queue->type,
			vb->index, vb);

	/*
	 * check if this buffer is ready to be used after decode
	 */
	vb2_v4l2 = to_vb2_v4l2_buffer(vb);
	if (vb->vb2_queue->type != V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		dst_buf = container_of(vb2_v4l2, struct mtk_video_dec_buf, vb);
		mutex_lock(&ctx->dec_params.cap_buf_lock);
		if (dst_buf->used)
			mtk_v4l2_err("Capture buffer in used (%d).", vb->index);
		else {
			dst_buf->used = true;
			v4l2_m2m_buf_queue(ctx->m2m_ctx, vb2_v4l2);
			up(&ctx->dec_params.cap_count_sem);
		}
		mutex_unlock(&ctx->dec_params.cap_buf_lock);
		return;
	}

	src_buf = container_of(vb2_v4l2, struct mtk_video_dec_bs, vb);
	mutex_lock(&ctx->dec_params.out_buf_lock);
	if (src_buf->used)
		mtk_v4l2_err("Output buffer still in used (%d).", vb->index);
	else {
		src_buf->used = true;
		v4l2_m2m_buf_queue(ctx->m2m_ctx, vb2_v4l2);
	}
	mutex_unlock(&ctx->dec_params.out_buf_lock);

	mtk_v4l2_debug(3, "(%d) id=%d, bs=%p used = %d last_frame = %d",
		vb->vb2_queue->type,
		vb->index, src_buf, src_buf->used, src_buf->lastframe);

	if (ctx->state == MTK_STATE_INIT) {
		ctx->state = MTK_STATE_HEADER;
		mtk_v4l2_debug(1, "Init driver from init to header.");
	} else
		mtk_v4l2_debug(3, "[%d] already init driver %d",
				ctx->id, ctx->state);

}

static void vb2ops_vdec_buf_finish(struct vb2_buffer *vb)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	struct vb2_v4l2_buffer *vb2_v4l2;
	struct mtk_video_dec_buf *frame_buf;
	struct mtk_video_dec_bs *bs_buf;
	bool buf_error;

	vb2_v4l2 = container_of(vb, struct vb2_v4l2_buffer, vb2_buf);
	if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		frame_buf = container_of(vb2_v4l2,
					struct mtk_video_dec_buf, vb);
		buf_error = frame_buf->error;
	} else {
		bs_buf = container_of(vb2_v4l2,
					struct mtk_video_dec_bs, vb);
		buf_error = bs_buf->error;
	}

	if (buf_error) {
		mtk_v4l2_err("Unrecoverable error on buffer.");
		ctx->state = MTK_STATE_ABORT;
	}
}

static int vb2ops_vdec_buf_init(struct vb2_buffer *vb)
{
	struct vb2_v4l2_buffer *vb2_v4l2 = container_of(vb,
					struct vb2_v4l2_buffer, vb2_buf);
	struct mtk_video_dec_buf *frame_buf;
	struct mtk_video_dec_bs *bs_buf;

	if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		frame_buf = container_of(vb2_v4l2,
					struct mtk_video_dec_buf, vb);
		frame_buf->used = false;
	} else {
		bs_buf = container_of(vb2_v4l2,
					struct mtk_video_dec_bs, vb);
		bs_buf->lastframe = false;
		bs_buf->used = false;
	}

	return 0;
}

static void vb2ops_vdec_stop_streaming(struct vb2_queue *q)
{
	struct vb2_v4l2_buffer *src_vb2_v4l2 = NULL, *dst_vb2_v4l2 = NULL;
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(q);
	bool res_chg;
	int ret = 0;

	mtk_v4l2_debug(3, "[%d] (%d) state=(%x) ctx->decoded_frame_cnt=%d",
			ctx->id, q->type, ctx->state, ctx->decoded_frame_cnt);

	if (q->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		while ((src_vb2_v4l2 = v4l2_m2m_src_buf_remove(ctx->m2m_ctx))) {
			struct mtk_video_dec_bs *buf_info = container_of(
				src_vb2_v4l2, struct mtk_video_dec_bs, vb);
			if (!buf_info->lastframe)
				v4l2_m2m_buf_done(src_vb2_v4l2,
					VB2_BUF_STATE_ERROR);
		}
		return;
	}

	if (ctx->state >= MTK_STATE_HEADER) {

		/* Until STREAMOFF is called on the CAPTURE queue
		 * (acknowledging the event), the driver operates
		 * as if the resolution hasn't changed yet, i.e.
		 * VIDIOC_G_FMT< etc. return previous resolution.
		 * So we update picinfo here
		 */
		ctx->picinfo = ctx->last_decoded_picinfo;

		mtk_v4l2_debug(2,
				"[%d]-> new(%d,%d), old(%d,%d), real(%d,%d)",
				ctx->id, ctx->last_decoded_picinfo.pic_w,
				ctx->last_decoded_picinfo.pic_h,
				ctx->picinfo.pic_w, ctx->picinfo.pic_h,
				ctx->last_decoded_picinfo.buf_w,
				ctx->last_decoded_picinfo.buf_h);

		ret = vdec_if_req_decode(ctx, NULL, &res_chg);
		if (ret)
			mtk_v4l2_err("DecodeFinal failed, ret=%d", ret);
	}
	ctx->state = MTK_STATE_FLUSH;

	while ((dst_vb2_v4l2 = v4l2_m2m_dst_buf_remove(ctx->m2m_ctx))) {
		vb2_set_plane_payload(&dst_vb2_v4l2->vb2_buf, 0, 0);
		if (ctx->q_data[MTK_Q_DATA_DST].fmt->num_planes == 2)
			vb2_set_plane_payload(&dst_vb2_v4l2->vb2_buf, 1, 0);
		v4l2_m2m_buf_done(dst_vb2_v4l2, VB2_BUF_STATE_ERROR);
	}
}

static int mtk_vdec_g_v_ctrl(struct v4l2_ctrl *ctrl)
{
	struct mtk_vcodec_ctx *ctx = ctrl_to_ctx(ctrl);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_MIN_BUFFERS_FOR_CAPTURE:
		if (ctx->state >= MTK_STATE_HEADER) {
			ctrl->val = ctx->dpb_size;
		} else {
			mtk_v4l2_debug(0, "Seqinfo not ready");
			ctrl->val = 0;
		}
		break;
	default:
		ret = -EINVAL;
	}

	return ret;
}

static int mtk_vdec_s_ctrl(struct v4l2_ctrl *ctrl)
{
	struct mtk_vcodec_ctx *ctx = ctrl_to_ctx(ctrl);
	int ret = 0;

	mtk_v4l2_debug(4, "[%d] ctrl_id = 0x%x addr = %p",
		ctx->id, ctrl->id,	ctrl->p_cur.p);
	switch (ctrl->id) {
	case V4L2_CID_MPEG_VIDEO_H264_SPS:
		VALID_CID_CONTROL(ctx, MTK_SLICE_CTRL_DEC_H264_SPS);
		break;
	case V4L2_CID_MPEG_VIDEO_H264_PPS:
		VALID_CID_CONTROL(ctx, MTK_SLICE_CTRL_DEC_H264_PPS);
		break;
	case V4L2_CID_MPEG_VIDEO_H264_SCALING_MATRIX:
		VALID_CID_CONTROL(ctx, MTK_SLICE_CTRL_DEC_H264_SCALING_MATRIX);
		break;
	case V4L2_CID_MPEG_VIDEO_H264_SLICE_PARAM:
		VALID_CID_CONTROL(ctx, MTK_SLICE_CTRL_DEC_H264_SLICE_PARAM);
		break;
	case V4L2_CID_MPEG_VIDEO_H264_DECODE_PARAM:
		VALID_CID_CONTROL(ctx, MTK_SLICE_CTRL_DEC_H264_DECODE_PARAM);
		break;
	default:
		mtk_v4l2_err("ctrl-id=%d not support!", ctrl->id);
		ret = -EINVAL;
		break;
	}

	return ret;
}

static const struct v4l2_ctrl_ops mtk_vcodec_dec_ctrl_ops = {
	.g_volatile_ctrl = mtk_vdec_g_v_ctrl,
	.s_ctrl = mtk_vdec_s_ctrl,
};

static int mtk_vcodec_dec_ctrls_setup(struct mtk_vcodec_ctx *ctx)
{
	unsigned int num_ctrls = ARRAY_SIZE(mtk_slice_controls);
	struct v4l2_ctrl *ctrl;
	unsigned int i;

	v4l2_ctrl_handler_init(&ctx->ctrl_hdl, num_ctrls);
	if (ctx->ctrl_hdl.error) {
		mtk_v4l2_err("v4l2_ctrl_handler_init failed\n");
		return ctx->ctrl_hdl.error;
	}

	for (i = 0; i < num_ctrls; i++) {
		if (mtk_slice_controls[i].type >= V4L2_CTRL_TYPE_H264_SPS) {
			struct v4l2_ctrl_config cfg = { 0 };

			cfg.ops = &mtk_vcodec_dec_ctrl_ops;
			cfg.id = mtk_slice_controls[i].id;
			cfg.type = mtk_slice_controls[i].type;

			ctx->ctrls[i] = v4l2_ctrl_new_custom(&ctx->ctrl_hdl,
				&cfg, NULL);
		} else {
			ctrl = v4l2_ctrl_new_std(&ctx->ctrl_hdl,
				&mtk_vcodec_dec_ctrl_ops,
				V4L2_CID_MIN_BUFFERS_FOR_CAPTURE,
				0, 32, 1, 1);
			ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE;
		}

		if (ctx->ctrl_hdl.error) {
			mtk_v4l2_err("Adding control failed %d",
					ctx->ctrl_hdl.error);
			return ctx->ctrl_hdl.error;
		}
	}

	v4l2_ctrl_handler_setup(&ctx->ctrl_hdl);

	return 0;
}

const struct mtk_vdec_handle vdec_buffer_handle = {
	.get_cap = vdec_get_cap_buffer,
	.free_out = vdec_free_out_buffer,
	.free_cap = vdec_free_cap_buffer,
};

const struct media_device_ops mtk_vcodec_media_ops = {
	.req_validate	= fops_media_request_validate,
	.req_queue	= vb2_m2m_request_queue,
};

static void mtk_init_vb2_ops(struct vb2_ops *ops)
{
	ops->buf_queue = vb2ops_vdec_buf_queue;
	ops->buf_init	= vb2ops_vdec_buf_init;
	ops->buf_finish	= vb2ops_vdec_buf_finish;
	ops->stop_streaming	= vb2ops_vdec_stop_streaming;
	ops->buf_request_complete	= vb2ops_vdec_buf_request_complete;
}

static void mtk_init_vdec_params(struct mtk_vcodec_ctx *ctx)
{
	struct mtk_video_dec_bs *mtk_buf = NULL;
	struct vb2_queue *src_vq;

	mtk_buf = (struct mtk_video_dec_bs *)ctx->empty_flush_buf;
	src_vq = v4l2_m2m_get_vq(ctx->m2m_ctx,
				V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE);
	mtk_buf->vb.vb2_buf.vb2_queue = src_vq;
	mtk_buf->lastframe = true;
	ctx->empty_flush_vb = &mtk_buf->vb;

	INIT_WORK(&ctx->decode_work, mtk_vdec_worker);

	sema_init(&ctx->dec_params.cap_count_sem, 0);
	mutex_init(&ctx->dec_params.out_buf_lock);
	mutex_init(&ctx->dec_params.cap_buf_lock);
	v4l2_m2m_set_dst_buffered(ctx->m2m_ctx, 1);
	/* Support request api for output plane */
	//src_vq->supports_requests = true;
}

const struct mtk_vcodec_dec_pdata mtk_req_pdata = {
	.init_vdec_params = mtk_init_vdec_params,
	.ctrls_setup = mtk_vcodec_dec_ctrls_setup,
	.init_vb2_ops = mtk_init_vb2_ops,
	.vdec_vb2_ops = &mtk_vdec_vb2_ops,
	.vdec_formats = mtk_video_formats,
	.vdec_framesizes = mtk_vdec_framesizes,
	.vdec_buf_handle = &vdec_buffer_handle,
	.num_formats = NUM_FORMATS,
	.num_framesizes = NUM_SUPPORTED_FRAMESIZE,
	.num_ctrls = ARRAY_SIZE(mtk_slice_controls),
	.default_out_fmt_index = OUT_FMT_IDX,
	.default_cap_fmt_index = CAP_FMT_IDX,
	.mtk_vdec_arch = VDEC_REQ_BASE | VDEC_SIG_CORE,
};

