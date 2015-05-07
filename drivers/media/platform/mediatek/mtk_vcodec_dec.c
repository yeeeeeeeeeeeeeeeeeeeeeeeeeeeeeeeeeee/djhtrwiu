/*
* Copyright (c) 2014 MediaTek Inc.
* Author: PC Chen <pc.chen@mediatek.com>
*         Tiffany Lin <tiffany.lin@mediatek.com>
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

#include <media/v4l2-event.h>
#include <media/v4l2-mem2mem.h>
#include <media/videobuf2-dma-contig.h>

#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_dec.h"
#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_util.h"
#include "vdec_drv_if.h"

const struct vb2_ops *mtk_vdec_get_vb2ops(void);

static struct mtk_video_fmt mtk_video_formats[] = {
	{
		.name		= "4:2:0 1 Planes Y/CbCr",
		.fourcc		= V4L2_PIX_FMT_MT21,
		.video_fmt.dec	= VIDEO_FMT_UNKNOWN_VIDEO_FORMAT,
		.type		= MTK_FMT_FRAME,
		.num_planes	= 2,
	},
	{
		.name		= "H264 Encoded Stream",
		.fourcc		= V4L2_PIX_FMT_H264,
		.video_fmt.dec	= VIDEO_FMT_H264,
		.type		= MTK_FMT_DEC,
		.num_planes	= 1,
	},
	{
		.name		= "VP8 Encoded Stream",
		.fourcc		= V4L2_PIX_FMT_VP8,
		.video_fmt.dec	= VIDEO_FMT_VP8,
		.type		= MTK_FMT_DEC,
		.num_planes	= 1,
	},
	{
		.name		= "VP9 Encoded Stream",
		.fourcc		= V4L2_PIX_FMT_VP9,
		.video_fmt.dec	= VIDEO_FMT_VP9,
		.type		= MTK_FMT_DEC,
		.num_planes = 1,
	},
};

#define NUM_FORMATS ARRAY_SIZE(mtk_video_formats)

static inline void fmt2str(u32 fmt, char *str)
{
	char a = fmt & 0xFF;
	char b = (fmt >> 8) & 0xFF;
	char c = (fmt >> 16) & 0xFF;
	char d = (fmt >> 24) & 0xFF;

	sprintf(str, "%c%c%c%c\n", a, b, c, d);
}

static struct mtk_video_fmt *mtk_vdec_find_format(struct v4l2_format *f,
							unsigned int t)
{
	struct mtk_video_fmt *fmt;
	unsigned int k;

	for (k = 0; k < NUM_FORMATS; k++) {
		fmt = &mtk_video_formats[k];
		if (fmt->fourcc == f->fmt.pix_mp.pixelformat &&
		    mtk_video_formats[k].type == t)
			return fmt;
	}

	return NULL;
}

static struct mtk_vcodec_ctrl controls[] = {
	{
		.id = V4L2_CID_MIN_BUFFERS_FOR_CAPTURE,
		.type = V4L2_CTRL_TYPE_INTEGER,
		.name = "Minimum number of cap bufs",
		.minimum = 1,
		.maximum = 32,
		.step = 1,
		.default_value = 1,
		.is_volatile = 1,
	},
};

#define NUM_FORMATS ARRAY_SIZE(mtk_video_formats)
#define NUM_CTRLS ARRAY_SIZE(controls)

static int calc_plane_size(int width, int height)
{
	return width * height * 3 / 2;
}

static struct mtk_q_data *mtk_vdec_get_q_data(struct mtk_vcodec_ctx *ctx,
					      enum v4l2_buf_type type)
{
	switch (type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		return &ctx->q_data[MTK_Q_DATA_SRC];
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		return &ctx->q_data[MTK_Q_DATA_DST];
	default:
		BUG();
	}
	return NULL;
}

static void insert_pts(struct mtk_vcodec_ctx *ctx,
		       struct vb2_buffer *src_buf)
{
	int i;
	struct mtk_vcodec_display_time *timeinfo;

	timeinfo = &ctx->display_time_info[ctx->in_time_idx];
	mtk_vcodec_debug(2,
					 "<=== in_time_idx=%d insert src_buf[%d]->v4l2_buf.timestamp=%d, bytesused=%d ===>\n\n",
					 ctx->in_time_idx,
					 src_buf->v4l2_buf.index,
					 src_buf->v4l2_buf.timestamp.tv_sec,
					 src_buf->v4l2_planes[0].bytesused);

	if (ctx->in_time_idx &&
	    (ctx->display_time_info[ctx->in_time_idx-1].timestamp.tv_sec ==
		src_buf->v4l2_buf.timestamp.tv_sec) &&
	    (ctx->display_time_info[ctx->in_time_idx-1].timestamp.tv_usec ==
		src_buf->v4l2_buf.timestamp.tv_usec)) {
		mtk_vcodec_debug(3, "<===%d duplicate timestamp=%d %d , %d, %d ===>\n\n",
			       ctx->in_time_idx-1,
			       src_buf->v4l2_buf.timestamp.tv_sec,
			       src_buf->v4l2_buf.timestamp.tv_usec,
			       src_buf->v4l2_buf.index,
			       src_buf->v4l2_planes[0].bytesused);
		return;
	}

	if (timeinfo->timestamp.tv_sec == 0 &&
	    timeinfo->timestamp.tv_usec == 0) {
		timeinfo->timestamp =
			src_buf->v4l2_buf.timestamp;
		timeinfo->timecode =
			src_buf->v4l2_buf.timecode;
		ctx->in_time_idx++;
		if (ctx->in_time_idx >= MTK_VCODEC_MAX_BUFFERS)
			ctx->in_time_idx = 0;
	} else {
		mtk_vcodec_err("<===in_time_idx=%d timestamp=%d %d ===>\n\n",
			       ctx->in_time_idx,
			       timeinfo->timestamp.tv_sec,
			       timeinfo->timestamp.tv_usec);
	}
}

static void remove_pts(struct mtk_vcodec_ctx *ctx,
		       struct vb2_buffer *dst_buf)
{
	struct mtk_vcodec_display_time *timeinfo;

	timeinfo = &ctx->display_time_info[ctx->out_time_idx];
	dst_buf->v4l2_buf.timestamp = timeinfo->timestamp;
	dst_buf->v4l2_buf.timecode = timeinfo->timecode;
	timeinfo->timestamp.tv_sec = 0;
	timeinfo->timestamp.tv_usec = 0;
	ctx->out_time_idx++;
	if (ctx->out_time_idx >= MTK_VCODEC_MAX_BUFFERS)
		ctx->out_time_idx = 0;

	mtk_vcodec_debug(3,
			 "<=== out_time_idx=%d dst_buf[%d]->v4l2_buf.timestamp=%d ===>\n\n",
			 ctx->out_time_idx,
			 dst_buf->v4l2_buf.index,
			 dst_buf->v4l2_buf.timestamp.tv_sec);
}

static void clear_pts(struct mtk_vcodec_ctx *ctx,
		       struct vb2_buffer *dst_buf)
{
	memset(ctx->display_time_info, 0x00,
	       sizeof(struct mtk_vcodec_display_time) * MTK_VCODEC_MAX_BUFFERS);
	ctx->out_time_idx = 0;
	ctx->in_time_idx = 0;
}

static struct vb2_buffer *get_display_buffer(struct mtk_vcodec_ctx *ctx)
{
	struct vdec_fb *disp_frame_buffer;
	int i;

	mtk_vcodec_debug(8, "-> [%d]\n", ctx->idx);
	if (0 != vdec_if_get_param(ctx->h_dec,
				   GET_TYPE_DISP_FRAME_BUFFER, NULL,
				   &disp_frame_buffer)) {
		mtk_vcodec_err("->[%d]Cannot get param : GET_TYPE_DISP_FRAME_BUFFER\n",
			       ctx->idx);
		return NULL;
	}

	if (NULL == disp_frame_buffer) {
		mtk_vcodec_debug(8, "No display frame buffer\n");
		return NULL;
	}

	for (i = 0; i < ctx->dst_bufs_cnt; i++) {
		struct mtk_vcodec_buf *dstbuf = &ctx->dst_bufs[i];

		mutex_lock(&ctx->dst_buf_mutexes[i]);
		if (ctx->dst_bufs[i].bused) {
			if (disp_frame_buffer == &dstbuf->frame_buffer) {
				int decsize;
				int pts = dstbuf->b->v4l2_buf.timestamp.tv_sec;

				dstbuf->bdisplay = true;
				remove_pts(ctx, dstbuf->b);

				mtk_vcodec_debug(3,
						 "GET_DISP, i:%d, frm_buf:%p, vb2_buf:%p, pts=%d\n",
						 i, &dstbuf->frame_buffer,
						 dstbuf->b, pts);

				ctx->dst_bufs[i].bnonrealdisplay = false;
				if (((dstbuf->frame_buffer.fb_status &
				      FB_ST_NOT_DISPLAY) != 0) ||
				    ((dstbuf->frame_buffer.fb_status &
				      FB_ST_REPEAT_LAST) != 0) ||
				    ((dstbuf->frame_buffer.fb_status &
				      FB_ST_NOT_USED) != 0)) {
					dstbuf->bnonrealdisplay = true;
				}

				if ((dstbuf->frame_buffer.fb_status &
				     FB_ST_REPEAT_LAST) != 0)
					mtk_vcodec_debug(2, "RL set");
				else if ((dstbuf->frame_buffer.fb_status
					  & FB_ST_NOT_USED) != 0)
					mtk_vcodec_debug(2, "NU set %d\n", i);
				else
					mtk_vcodec_debug(2, "ND set %d\n", i);
				decsize =
					calc_plane_size(ctx->seq.w, ctx->seq.h);
				vb2_set_plane_payload(dstbuf->b, 0, decsize);

				v4l2_m2m_buf_done(dstbuf->b,
						  VB2_BUF_STATE_DONE);

				mutex_unlock(&ctx->dst_buf_mutexes[i]);
				return ctx->dst_bufs[i].b;
			}
		}
		mutex_unlock(&ctx->dst_buf_mutexes[i]);
	}
	mtk_vcodec_err("Something wrong, cannot find display frame in current buffer array %p\n",
		       disp_frame_buffer);
	return NULL;
}

static struct vb2_buffer *get_free_buffer(struct mtk_vcodec_ctx *ctx)
{
	void *tmp_frame_addr;
	int i;

	if (0 != vdec_if_get_param(ctx->h_dec,
				   GET_TYPE_FREE_FRAME_BUFFER, NULL,
				   &tmp_frame_addr)) {
		mtk_vcodec_err("->[%d] Error!! Cannot get param\n", ctx->idx);
		return NULL;
	}
	if (NULL == tmp_frame_addr) {
		mtk_vcodec_debug(8, " No free frame buffer\n");
		return NULL;
	}

	mtk_vcodec_debug(3, "->[%d] tmp_frame_addr = 0x%p\n",
			 ctx->idx, tmp_frame_addr);

	for (i = 0; i < ctx->dst_bufs_cnt; i++) {
		struct mtk_vcodec_buf *dstbuf = &ctx->dst_bufs[i];

		mutex_lock(&ctx->dst_buf_mutexes[i]);

		if (dstbuf->bused) {
			if (tmp_frame_addr == &dstbuf->frame_buffer) {
				mtk_vcodec_debug(2,
						 "->[%d] idx=%d tmp_frame_addr = 0x%p\n",
						 ctx->idx, i, tmp_frame_addr);

				if ((dstbuf->bqueued) &&
				    (dstbuf->bqinv4l2) &&
				    !(dstbuf->bdisplay)) {
					mtk_vcodec_debug(2,
							 "->[%d] queue idx=%d to done_list %d\n",
							 ctx->idx, i,
							 dstbuf->bqueued);
					vb2_set_plane_payload(dstbuf->b, 0, 0);
					v4l2_m2m_buf_done(dstbuf->b,
							  VB2_BUF_STATE_DONE);
				} else if ((dstbuf->bqueued ==
					    false) &&
					   (dstbuf->bqinv4l2 ==
					    true)) {
					mtk_vcodec_debug(2,
							 "->[%d] queue idx=%d to rdy_queue\n",
							 ctx->idx, i);
					v4l2_m2m_buf_queue(ctx->m2m_ctx,
							   dstbuf->b);
					ctx->dst_bufs[i].bqueued = true;
				} else {
					mtk_vcodec_debug(3,
							 "->[%d] err queue idx=%d %d %d\n",
							 ctx->idx, i,
							 dstbuf->bqueued,
							 dstbuf->bqinv4l2);
				}
				ctx->dst_bufs[i].bused = false;
				mutex_unlock(&ctx->dst_buf_mutexes[i]);
				return ctx->dst_bufs[i].b;
			}
		}
		mutex_unlock(&ctx->dst_buf_mutexes[i]);
	}

	mtk_vcodec_debug(1,
			 "Something wrong, cannot find free frame in current buffer array %p\n",
			 tmp_frame_addr);
	return tmp_frame_addr;
}

static void clean_display_buffer(struct mtk_vcodec_ctx *ctx)
{
	struct vb2_buffer *framptr;

	do {
		framptr = get_display_buffer(ctx);
	} while (framptr);
}

static void clean_free_buffer(struct mtk_vcodec_ctx *ctx)
{
	struct vb2_buffer *framptr;

	do {
		framptr = get_free_buffer(ctx);
	} while (framptr);
}

static int mtk_vdec_queue_res_chg_event(struct mtk_vcodec_ctx *ctx)
{
	static const struct v4l2_event ev_src_ch = {
		.type = V4L2_EVENT_SOURCE_CHANGE,
		.u.src_change.changes =
		V4L2_EVENT_SRC_CH_RESOLUTION,
	};

	mtk_vcodec_debug(1, "->[%d]\n", ctx->idx);

	v4l2_event_queue_fh(&ctx->fh, &ev_src_ch);

	return 0;
}

static void mtk_vdec_flush_decoder(struct mtk_vcodec_ctx *ctx)
{
	int i;
	int ret = 0;
	unsigned int dec_status;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	ret = vdec_if_decode(ctx->h_dec, NULL, NULL, &dec_status);
	if (ret)
		mtk_vcodec_debug(2, "Warning!! DecodeFinal failed");

	clean_display_buffer(ctx);
	clean_free_buffer(ctx);

	for (i = 0 ; i < ctx->dst_bufs_cnt ; i++) {
		if (ctx->dst_bufs[i].bqinv4l2) {
			mtk_vcodec_debug(2,
					 "->[%d] dst_buf, idx=%d bused=%d bqueued=%d\n",
					 ctx->idx,
					 ctx->dst_bufs[i].b->v4l2_buf.index,
					 ctx->dst_bufs[i].bused,
					 ctx->dst_bufs[i].bqueued);
		}
	}
	ctx->state |= MTK_STATE_FLUSH;
	ctx->state &= ~MTK_STATE_RUNNING;
}

static bool mtk_vdec_check_res_change(struct mtk_vcodec_ctx *ctx)
{
	struct vdec_pic_info pic_info;

	if (0 != vdec_if_get_param(ctx->h_dec,
				   GET_TYPE_GET_PICTURE_INFO, NULL,
				   &pic_info)) {
		mtk_vcodec_debug(3,
				 "->[%d] Error!! Cannot get param : GET_TYPE_GET_PICTURE_INFO ERR\n",
				 ctx->idx);
		return false;
	}

	mtk_vcodec_debug(2,
			 "[%d]->new(%d,%d), old(%d,%d), real(%d,%d)\n",
			 ctx->idx, pic_info.pic_w, pic_info.pic_h,
			 ctx->seq.pic_w, ctx->seq.pic_h, pic_info.buf_w,
			 pic_info.buf_h);

	if ((pic_info.pic_w != ctx->seq.pic_w) ||
	    (pic_info.pic_h != ctx->seq.pic_h)) {
		ctx->state |= MTK_STATE_RES_CHANGE;

		mtk_vcodec_debug(0,
				 "[%d]-> new(%d,%d), old(%d,%d), real(%d,%d)\n",
				 ctx->idx, pic_info.pic_w, pic_info.pic_h,
				 ctx->seq.pic_w, ctx->seq.pic_h, pic_info.buf_w,
				 pic_info.buf_h);

		mtk_vdec_flush_decoder(ctx);

		ctx->seq.pic_w = pic_info.pic_w;
		ctx->seq.pic_h = pic_info.pic_h;
		ctx->seq.w = pic_info.buf_w;
		ctx->seq.h = pic_info.buf_h;

		ctx->q_data[MTK_Q_DATA_DST].width = pic_info.buf_w;
		ctx->q_data[MTK_Q_DATA_DST].height = pic_info.buf_h;
		ctx->q_data[MTK_Q_DATA_DST].sizeimage[0] =
				calc_plane_size(ctx->seq.w, ctx->seq.h);
		ctx->q_data[MTK_Q_DATA_DST].sizeimage[1] = 0;
		ctx->q_data[MTK_Q_DATA_DST].bytesperline[0] = pic_info.buf_w;
		ctx->q_data[MTK_Q_DATA_DST].bytesperline[1] = 0;

		return true;
	}

	return false;
}

void mtk_vdec_worker(struct work_struct *work)
{
	struct mtk_vcodec_ctx *ctx = container_of(work, struct mtk_vcodec_ctx,
				    decode_work);
	struct mtk_vcodec_dev *dev = ctx->dev;
	struct vb2_buffer *src_buf, *dst_buf;
	unsigned long src_addr, dst_addr;
	struct vdec_ringbuf rb;
	struct vdec_fb *pfb;
	unsigned int dec_status;
	int ret;
	struct mtk_vcodec_buf *dst_buf_info, *src_buf_info;

	v4l2_m2m_job_finish(dev->m2m_dev_dec, ctx->m2m_ctx);
	if (ctx->state & MTK_STATE_RES_CHANGE) {
		mtk_vcodec_debug(0, "[%d] [MTK_INST_RES_CHANGE]\n", ctx->idx);
		ctx->state &= ~MTK_STATE_RUNNING;
		return;
	}

	if (ctx->state & MTK_STATE_ABORT) {
		mtk_vcodec_debug(1, "[%d] [MTK_INST_ABORT]\n", ctx->idx);
		ctx->int_cond = 1;
		ctx->int_type = MTK_INST_WORK_THREAD_ABORT_DONE;
		wake_up_interruptible(&ctx->queue);
		ctx->state &= ~MTK_STATE_RUNNING;
		return;
	}

	src_buf = v4l2_m2m_next_src_buf(ctx->m2m_ctx);
	if (src_buf == NULL) {
		mtk_vcodec_debug(1, "[%d]-> src_buf empty!!\n", ctx->idx);
		ctx->state &= ~MTK_STATE_RUNNING;
		return;
	}

	dst_buf = v4l2_m2m_next_dst_buf(ctx->m2m_ctx);
	if (dst_buf == NULL) {
		mtk_vcodec_debug(1, "[%d]-> dst_buf empty!!\n", ctx->idx);
		ctx->state &= ~MTK_STATE_RUNNING;
		return;
	}

	mtk_vcodec_debug(0, "[%d] src_buf[%d] dst_buf[%d]\n",
					 ctx->idx,
					 src_buf->v4l2_buf.index,
					 dst_buf->v4l2_buf.index);

	src_addr = (unsigned long)vb2_plane_vaddr(src_buf, 0);
	if (src_addr == 0) {
		mtk_vcodec_err("->[%d] idx=%d src_addr is NULL!!\n",
			       ctx->idx, src_buf->v4l2_buf.index);
		ctx->state &= ~MTK_STATE_RUNNING;
		return;
	}

	dst_addr = (unsigned long)vb2_plane_vaddr(dst_buf, 0);
	if (dst_addr == 0) {
		mtk_vcodec_err("->[%d] idx=%d dst_addr is NULL!!\n",
			       ctx->idx, dst_buf->v4l2_buf.index);
		ctx->state &= ~MTK_STATE_RUNNING;
		return;
	}

	src_buf_info = &ctx->src_bufs[src_buf->v4l2_buf.index];
	dst_buf_info = &ctx->dst_bufs[dst_buf->v4l2_buf.index];

	rb.base.va = src_addr;
	rb.base.pa = (unsigned long)vb2_dma_contig_plane_dma_addr(src_buf, 0);
	rb.base.size = (unsigned int)src_buf->v4l2_planes[0].bytesused;
	rb.r_addr = src_addr;
	rb.w_addr = src_addr + rb.base.size;

	pfb = &dst_buf_info->frame_buffer;
	pfb->base.va = dst_addr;
	pfb->base.pa = (unsigned long)vb2_dma_contig_plane_dma_addr(dst_buf, 0);
	pfb->base.size = (unsigned int)MTK_VCODEC_MAX_FRAME_SIZE;

	mtk_vcodec_debug(3, "===>[%d] vdec_if_decode() ===>\n\n", ctx->idx);
	mtk_vcodec_debug(8,
			 "[%d] Bitstream VA=0x%lx PA=0x%lx Size=0x%lx\n",
			 ctx->idx,
			 rb.base.va, rb.base.pa, rb.base.size);

	mtk_vcodec_debug(8,
			 "idx=%d Framebuf  pfb=0x%p VA=0x%lx PA=0x%lx Size=0x%lx\n",
			 dst_buf->v4l2_buf.index, pfb,
			 pfb->base.va, pfb->base.pa, pfb->base.size);

	mutex_lock(&ctx->dst_buf_mutexes[dst_buf->v4l2_buf.index]);
	dst_buf_info->bused = true;
	mutex_unlock(&ctx->dst_buf_mutexes[dst_buf->v4l2_buf.index]);
	src_buf_info->bused = true;

	if (src_buf_info->blastframe) {
		ret = vdec_if_decode(ctx->h_dec, NULL, NULL, &dec_status);
		mtk_vcodec_debug(1,
				 "<=== [%d] last frame vdec_if_decode() ret=%d ===>\n\n",
				 ctx->idx,
				 ret);

		clean_display_buffer(ctx);
		clean_free_buffer(ctx);

		/* update src buf status */
		src_buf = v4l2_m2m_src_buf_remove(ctx->m2m_ctx);
		src_buf_info->blastframe = false;
		v4l2_m2m_buf_done(src_buf_info->b, VB2_BUF_STATE_DONE);

		/* update dst buf status */
		dst_buf = v4l2_m2m_dst_buf_remove(ctx->m2m_ctx);
		dst_buf_info->bused = false;
		vb2_set_plane_payload(dst_buf_info->b, 0, 0);
		v4l2_m2m_buf_done(dst_buf_info->b, VB2_BUF_STATE_DONE);

		ctx->state |= MTK_STATE_FLUSH;
		ctx->state &= ~MTK_STATE_RUNNING;
	} else {
		bool res_change;

		ctx->state |= MTK_STATE_RUNNING;
		ctx->state &= ~MTK_STATE_FLUSH;

		ret = vdec_if_decode(ctx->h_dec, &rb, pfb, &dec_status);
		mtk_vcodec_debug(3,
				 " <===[%d] vdec_if_decode() ret=%d ===>\n\n",
				 ctx->idx,
				 ret);
		if (!(dec_status & VDEC_ST_RESOULTION_CHANGED)) {
			src_buf = v4l2_m2m_src_buf_remove(ctx->m2m_ctx);
			/* store timestamp */
			insert_pts(ctx, src_buf);
			v4l2_m2m_buf_done(src_buf_info->b, VB2_BUF_STATE_DONE);
		}
		dst_buf = v4l2_m2m_dst_buf_remove(ctx->m2m_ctx);
		if (ret == 0) {
			mtk_vcodec_debug(2,
					 "<=== [%d] src_buf[%d]->v4l2_buf.timestamp=%d dst_buf[%d]===>\n\n",
					 ctx->idx,
					 src_buf->v4l2_buf.index,
					 src_buf->v4l2_buf.timestamp.tv_sec,
					 dst_buf->v4l2_buf.index);
			clean_display_buffer(ctx);
			clean_free_buffer(ctx);
		}
		res_change = mtk_vdec_check_res_change(ctx);
		if (res_change)
			mtk_vdec_queue_res_chg_event(ctx);
	}

	mtk_vcodec_debug(1, "<=== [%d] v4l2_m2m_job_finish ===>\n\n", ctx->idx);
}

int mtk_vdec_unlock(struct mtk_vcodec_ctx *ctx)
{
	struct mtk_vcodec_dev *dev = NULL;

	if (!ctx)
		return -1;
	dev = ctx->dev;
	if (!dev)
		return -1;
	mtk_vcodec_debug(8, "->[%d]", ctx->idx);
	mutex_unlock(&dev->dec_mutex);
	return 0;
}

int mtk_vdec_lock(struct mtk_vcodec_ctx *ctx)
{
	struct mtk_vcodec_dev *dev = NULL;

	if (!ctx)
		return -1;

	dev = ctx->dev;
	if (!dev)
		return -1;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);
	mutex_lock(&dev->dec_mutex);
	dev->curr_dec_ctx = ctx->idx;
	return 0;
}

int m2mctx_vdec_queue_init(void *priv, struct vb2_queue *src_vq,
			   struct vb2_queue *dst_vq)
{
	struct mtk_vcodec_ctx *ctx = priv;
	int ret = 0;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	src_vq->type		= V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE;
	src_vq->io_modes	= VB2_DMABUF | VB2_MMAP | VB2_USERPTR;
	src_vq->drv_priv	= ctx;
	src_vq->buf_struct_size = sizeof(struct v4l2_m2m_buffer);
	src_vq->ops		= mtk_vdec_get_vb2ops();
	src_vq->mem_ops		= &vb2_dma_contig_memops;
	src_vq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;

	ret = vb2_queue_init(src_vq);
	if (ret) {
		mtk_vcodec_err("Failed to initialize videobuf2 queue(output)\n");
		return ret;
	}
	dst_vq->type		= V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
	dst_vq->io_modes	= VB2_DMABUF | VB2_MMAP | VB2_USERPTR;
	dst_vq->drv_priv	= ctx;
	dst_vq->buf_struct_size = sizeof(struct v4l2_m2m_buffer);
	dst_vq->ops		= mtk_vdec_get_vb2ops();
	dst_vq->mem_ops		= &vb2_dma_contig_memops;
	dst_vq->timestamp_flags = V4L2_BUF_FLAG_TIMESTAMP_COPY;

	ret = vb2_queue_init(dst_vq);
	if (ret) {
		vb2_queue_release(src_vq);
		mtk_vcodec_err("Failed to initialize videobuf2 queue(capture)\n");
	}

	memset(ctx->dst_bufs, 0x00, sizeof(ctx->dst_bufs));
	memset(ctx->src_bufs, 0x00, sizeof(ctx->src_bufs));
	ctx->dst_bufs_cnt = 0;
	ctx->src_bufs_cnt = 0;

	return ret;
}

void mtk_vcodec_vdec_release(struct mtk_vcodec_ctx *ctx)
{
	mtk_vcodec_debug(2, "++ [%d]\n", ctx->idx);
	if (ctx->h_dec) {
		vdec_if_deinit(ctx->h_dec);
		vdec_if_release(ctx->h_dec);
	}
	mtk_vcodec_debug(2, "-- [%d]\n", ctx->idx);

}

void mtk_vcodec_dec_set_default_params(struct mtk_vcodec_ctx *ctx)
{
	struct v4l2_format f;

	ctx->aborting = 0;
	ctx->q_data[MTK_Q_DATA_SRC].width = MTK_VCODEC_MAX_WIDTH;
	ctx->q_data[MTK_Q_DATA_SRC].height = MTK_VCODEC_MAX_HEIGHT;
	ctx->q_data[MTK_Q_DATA_SRC].sizeimage[0] = MTK_VCODEC_MAX_FRAME_SIZE;
	ctx->q_data[MTK_Q_DATA_DST].width = MTK_VCODEC_MAX_WIDTH;
	ctx->q_data[MTK_Q_DATA_DST].height = MTK_VCODEC_MAX_HEIGHT;
	ctx->q_data[MTK_Q_DATA_DST].sizeimage[0] =
		calc_plane_size(MTK_VCODEC_MAX_WIDTH, MTK_VCODEC_MAX_HEIGHT);
	ctx->q_data[MTK_Q_DATA_DST].sizeimage[1] = 0;

	f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_H264;
	ctx->q_data[MTK_Q_DATA_SRC].fmt =
		mtk_vdec_find_format(&f, MTK_FMT_DEC);
	f.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_MT21;
	ctx->q_data[MTK_Q_DATA_DST].fmt =
		mtk_vdec_find_format(&f, MTK_FMT_FRAME);

	INIT_WORK(&ctx->decode_work, mtk_vdec_worker);
}

static int vidioc_vdec_streamon(struct file *file, void *priv,
				enum v4l2_buf_type type)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);

	mtk_vcodec_debug(8, "->[%d] (%d)\n", ctx->idx, type);

	return v4l2_m2m_streamon(file, ctx->m2m_ctx, type);
}

static int vidioc_vdec_streamoff(struct file *file, void *priv,
				 enum v4l2_buf_type type)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	int ret;

	mtk_vcodec_debug(8, "->[%d] (%d)\n", ctx->idx, type);

	ret = v4l2_m2m_streamoff(file, ctx->m2m_ctx, type);

	return ret;
}

static int vidioc_vdec_reqbufs(struct file *file, void *priv,
			       struct v4l2_requestbuffers *reqbufs)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	int ret;

	mtk_vcodec_debug(8, "->[%d] (%d) count=%d\n", ctx->idx,
			 reqbufs->type, reqbufs->count);

	ret = v4l2_m2m_reqbufs(file, ctx->m2m_ctx, reqbufs);

	mtk_vcodec_debug(1, "->[%d] (%d) count=%d ret=%d\n",
			 ctx->idx, reqbufs->type, reqbufs->count, ret);

	return ret;
}

static int vidioc_vdec_querybuf(struct file *file, void *priv,
				struct v4l2_buffer *buf)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	int ret;

	mtk_vcodec_debug(8, "-> ++ [%d] (%d) id=%d\n", ctx->idx,
			 buf->type, buf->index);

	ret = v4l2_m2m_querybuf(file, ctx->m2m_ctx, buf);

	mtk_vcodec_debug(8, "-> -- [%d] (%d) id=%d\n", ctx->idx,
			 buf->type, buf->index);
	return ret;
}

static int vidioc_vdec_qbuf(struct file *file, void *priv,
			    struct v4l2_buffer *buf)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	int ret;

	mtk_vcodec_debug(2, "->[%d] (%d) id=%d (%d,%d, %d)\n",
			 ctx->idx, buf->type, buf->index, buf->bytesused,
			 buf->m.planes[0].bytesused, buf->m.planes[0].length);

	if ((buf->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) &&
	    (buf->m.planes[0].bytesused == 0)) {
		ctx->src_bufs[buf->index].blastframe = true;
		mtk_vcodec_debug(0, "->[%d] (%d) id=%d (%d,%d, %d)\n",
			 ctx->idx, buf->type, buf->index, buf->bytesused,
			 buf->m.planes[0].bytesused, buf->m.planes[0].length);		
	}

	ret = v4l2_m2m_qbuf(file, ctx->m2m_ctx, buf);

	if (ret) {
		if (buf->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
			unsigned int i;

			for (i = 0;
			     i < ctx->q_data[MTK_Q_DATA_DST].fmt->num_planes;
			     i++) {
				mtk_vcodec_debug(1,
						 "->[%d] (%d) id=%d, plane=%d, %d, %d, %d\n",
						 ctx->idx,
						 buf->type, buf->index, i,
						 buf->m.planes[i].bytesused,
						 buf->m.planes[i].length,
						 buf->m.planes[i].data_offset);
			}
		}
	}

	return ret;
}

static int vidioc_vdec_dqbuf(struct file *file, void *priv,
			     struct v4l2_buffer *buf)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	int ret;

	ret = v4l2_m2m_dqbuf(file, ctx->m2m_ctx, buf);
	return ret;
}

static int vidioc_vdec_expbuf(struct file *file, void *priv,
			      struct v4l2_exportbuffer *eb)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	struct mtk_q_data *q_data;
	int ret;

	mtk_vcodec_debug(1, "[%d]->(%d) id=%d\n",
			 ctx->idx, eb->type, eb->index);

	q_data = mtk_vdec_get_q_data(ctx, eb->type);
	if ((eb->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) &&
	    (q_data->fmt->fourcc == V4L2_PIX_FMT_MT21)) {
		if (eb->plane == 0) {
			ret = v4l2_m2m_expbuf(file, ctx->m2m_ctx, eb);
			q_data->exportfd[0] = eb->fd;
		} else {
			eb->fd = q_data->exportfd[0];
			ret = 0;
		}
	} else {
		ret = v4l2_m2m_expbuf(file, ctx->m2m_ctx, eb);
	}

	return ret;
}

static int vidioc_vdec_querycap(struct file *file, void *priv,
				struct v4l2_capability *cap)
{
	strlcpy(cap->driver, MTK_VCODEC_DEC_NAME, sizeof(cap->driver));
	cap->bus_info[0] = 0;
	/*
	 * This is only a mem-to-mem video device. The capture and output
	 * device capability flags are left only for backward compatibility
	 * and are scheduled for removal.
	 */
	cap->capabilities = V4L2_CAP_VIDEO_M2M_MPLANE | V4L2_CAP_STREAMING |
			    V4L2_CAP_VIDEO_CAPTURE_MPLANE |
			    V4L2_CAP_VIDEO_OUTPUT_MPLANE;
	return 0;
}

static int vidioc_vdec_subscribe_evt(struct v4l2_fh *fh,
				     const struct v4l2_event_subscription *sub)
{
	switch (sub->type) {
	case V4L2_EVENT_EOS:
		return v4l2_event_subscribe(fh, sub, 2, NULL);
	case V4L2_EVENT_SOURCE_CHANGE:
		return v4l2_src_change_event_subscribe(fh, sub);
	default:
		return -EINVAL;
	}
}

static int vidioc_try_fmt(struct file *file, void *priv, struct v4l2_format *f)
{
	struct mtk_video_fmt *fmt;
	struct v4l2_pix_format_mplane *pix_fmt_mp = &f->fmt.pix_mp;
	char str[10];

	mtk_vcodec_debug(8, "Type is %d\n", f->type);

	if (f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		fmt = mtk_vdec_find_format(f, MTK_FMT_DEC);
		if (!fmt) {
			fmt2str(f->fmt.pix_mp.pixelformat, str);
			mtk_vcodec_err("Unsupported format for source fmt=%s.\n",
				       str);
			return -EINVAL;
		}

		if (fmt->video_fmt.dec == VIDEO_FMT_UNKNOWN_VIDEO_FORMAT) {
			mtk_vcodec_err("Unknown codec\n");
			return -EINVAL;
		}

		if (pix_fmt_mp->plane_fmt[0].sizeimage == 0) {
			mtk_vcodec_err("sizeimage of output format must be given\n");
			return -EINVAL;
		}
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		fmt = mtk_vdec_find_format(f, MTK_FMT_FRAME);
		if (!fmt) {
			fmt2str(f->fmt.pix_mp.pixelformat, str);
			mtk_vcodec_err("Unsupported format for destination fmt=%s.\n",
				       str);
			return -EINVAL;
		}
	}

	return 0;
}

static int vidioc_g_crop(struct file *file, void *priv,
			 struct v4l2_crop *cr)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	struct vdec_crop_info cropinfo;

	memset(&cropinfo, 0, sizeof(struct vdec_crop_info));

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	if (!(ctx->state &
	    (MTK_STATE_HEADER | MTK_STATE_RUNNING))) {
		mtk_vcodec_err("Cannont set crop\n");
		return -EINVAL;
	}

	if ((ctx->q_data[MTK_Q_DATA_SRC].fmt->fourcc == V4L2_PIX_FMT_H264) ||
	    (ctx->q_data[MTK_Q_DATA_SRC].fmt->fourcc == V4L2_PIX_FMT_VP8) ||
	    (ctx->q_data[MTK_Q_DATA_SRC].fmt->fourcc == V4L2_PIX_FMT_VP9)) {
		char str[10];

		if (0 != vdec_if_get_param(ctx->h_dec,
					   GET_TYPE_GET_FRAME_CROP_INFO, NULL,
					   &cropinfo)) {
			mtk_vcodec_debug(2,
					 "->[%d]Error!! Cannot get param : GET_TYPE_GET_PICTURE_INFO ERR\n",
					 ctx->idx);
			cr->c.left = 0;
			cr->c.top = 0;
			cr->c.width = ctx->seq.w;
			cr->c.height = ctx->seq.h;
		} else {
			cr->c.left = cropinfo.left;
			cr->c.top = cropinfo.top;
			cr->c.width = ctx->seq.pic_w - cropinfo.left -
					cropinfo.right;
			cr->c.height = ctx->seq.pic_h - cropinfo.top -
					cropinfo.bot;
		}
		memset(str, 0, 10);
		fmt2str(ctx->q_data[MTK_Q_DATA_SRC].fmt->fourcc, str);
		mtk_vcodec_debug(2, "->[%d] src fmt=%s\n", ctx->idx, str);

		mtk_vcodec_debug(2,
				 "Cropping info [h264]: l=%d t=%d w=%d h=%d (r=%d b=%d fw=%d fh=%d\n",
				 cropinfo.left, cropinfo.top,
				 cr->c.width, cr->c.height,
				 cropinfo.right, cropinfo.bot,
				 ctx->seq.w , ctx->seq.h);
	} else {
		cr->c.left = 0;
		cr->c.top = 0;
		cr->c.width = ctx->seq.pic_w;
		cr->c.height = ctx->seq.pic_h;
		mtk_vcodec_debug(2, "Cropping info: w=%d h=%d fw=%d fh=%d\n",
				 cr->c.width, cr->c.height, ctx->seq.w,
				 ctx->seq.h);
	}
	return 0;
}

static int vidioc_vdec_s_fmt(struct file *file, void *priv,
			     struct v4l2_format *f)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	struct v4l2_pix_format_mplane *pix_mp;
	struct vb2_queue *vq;
	struct mtk_q_data *q_data;
	int ret = 0;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	ret = vidioc_try_fmt(file, priv, f);
	if (ret) {
		mtk_vcodec_err("vidioc_try_fmt fail\n");
		return ret;
	}

	pix_mp = &f->fmt.pix_mp;

	if ((f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) &&
	    vb2_is_busy(&ctx->m2m_ctx->out_q_ctx.q)) {
		mtk_vcodec_err("out_q_ctx buffers already requested\n");
		ret = -EBUSY;
	}

	if ((f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) &&
	    vb2_is_busy(&ctx->m2m_ctx->cap_q_ctx.q)) {
		mtk_vcodec_err("cap_q_ctx buffers already requested\n");
		ret = -EBUSY;
	}

	vq = v4l2_m2m_get_vq(ctx->m2m_ctx, f->type);
	if (!vq)
		return -EINVAL;

	q_data = mtk_vdec_get_q_data(ctx, f->type);
	if (!q_data)
		return -EINVAL;

	if (f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		char str[10];
		/*
		 * src_fmt is validated by call to vidioc_try_fmt
		 */
		q_data->fmt = mtk_vdec_find_format(f, MTK_FMT_DEC);
		mtk_vcodec_debug(2, "The codec number is: %d\n",
				 q_data->fmt->video_fmt);
		q_data->sizeimage[0] = pix_mp->plane_fmt[0].sizeimage;

		fmt2str(f->fmt.pix_mp.pixelformat, str);
		mtk_vcodec_debug(2,
				 "->[%d] type=%d wxh=%dx%d fmt=%s sz[0]=0x%x\n",
				 ctx->idx, f->type, pix_mp->width,
				 pix_mp->height, str, q_data->sizeimage[0]);

		pix_mp->plane_fmt[0].bytesperline = 0;
		pix_mp->width = 0;
		pix_mp->height = 0;

		ret = vdec_if_create(ctx,
				     &ctx->h_dec, q_data->fmt->video_fmt.dec);
		if (ret) {
			mtk_vcodec_err("[%d]: vdec_if_create() fail ret=%d\n",
				       ret);
			return -EINVAL;
		}
		mtk_vcodec_debug(1,
				 "vdec_if_create() success  ctx->h_dec =%08x!\n",
				 ctx->h_dec);
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		char str[10];

		q_data->fmt = mtk_vdec_find_format(f, MTK_FMT_FRAME);
		fmt2str(f->fmt.pix_mp.pixelformat, str);
		mtk_vcodec_debug(2, "->[%d] type=%d wxh=%dx%d fmt=%s\n",
				 ctx->idx, f->type,
				 pix_mp->width, pix_mp->height, str);
	}

	ctx->state |= MTK_STATE_CREATE;
	return 0;
}

static int vidioc_enum_fmt(struct file *file, struct v4l2_fmtdesc *f,
			   bool out)
{
	struct mtk_video_fmt *fmt;
	int i, j = 0;

	for (i = 0; i < NUM_FORMATS; ++i) {
		if (out && mtk_video_formats[i].type != MTK_FMT_DEC)
			continue;
		else if (!out && mtk_video_formats[i].type != MTK_FMT_FRAME)
			continue;

		if (j == f->index)
			break;
		++j;
	}

	if (i == NUM_FORMATS) {
		mtk_vcodec_err("NUM_FORMATS =%d, f->index=%d, out=%d\n",
			       NUM_FORMATS, f->index, out);
		return -EINVAL;
	}

	fmt = &mtk_video_formats[i];

	strlcpy(f->description, fmt->name, sizeof(f->description));
	f->pixelformat = fmt->fourcc;
	f->flags = 0;
	if (mtk_video_formats[i].type != MTK_FMT_DEC)
		f->flags |= V4L2_FMT_FLAG_COMPRESSED;
	return 0;
}

static int vidioc_vdec_enum_fmt_vid_cap_mplane(struct file *file, void *pirv,
					       struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(file, f, false);
}

static int vidioc_vdec_enum_fmt_vid_out_mplane(struct file *file, void *priv,
					       struct v4l2_fmtdesc *f)
{
	return vidioc_enum_fmt(file, f, true);
}

static int vidioc_vdec_g_fmt(struct file *file, void *priv,
			     struct v4l2_format *f)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(priv);
	struct v4l2_pix_format_mplane *pix_mp = &f->fmt.pix_mp;
	struct vb2_queue *vq;
	struct mtk_q_data *q_data;
	char str[10];

	mtk_vcodec_debug(8, "->[%d] state=%d type=%d\n",
			 ctx->idx, ctx->state, f->type);

	vq = v4l2_m2m_get_vq(ctx->m2m_ctx, f->type);
	if (!vq)
		return -EINVAL;

	q_data = mtk_vdec_get_q_data(ctx, f->type);

	if (f->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE &&
	    ctx->state & MTK_STATE_HEADER &&
	    ctx->state < MTK_STATE_ABORT) {
		/*
		 * This is run on CAPTURE (decode output)
		 * Width and height are set to the dimensions
		 * of the movie, the buffer is bigger and
		 * further processing stages should crop to this
		 * rectangle.
		 */
		pix_mp->width = ctx->seq.w;
		pix_mp->height = ctx->seq.h;
		pix_mp->field = V4L2_FIELD_NONE;
		pix_mp->num_planes = 2;
		/*
		 * Set pixelformat to the format in which mt vcodec
		 * outputs the decoded frame
		 */
		pix_mp->pixelformat = q_data->fmt->fourcc;
		pix_mp->plane_fmt[0].bytesperline = q_data->bytesperline[0];
		pix_mp->plane_fmt[0].sizeimage = q_data->sizeimage[0];
		pix_mp->plane_fmt[1].bytesperline = q_data->bytesperline[1];
		pix_mp->plane_fmt[1].sizeimage = q_data->sizeimage[1];
	} else if (f->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		/*
		 * This is run on OUTPUT
		 * The buffer contains compressed image
		 * so width and height have no meaning
		 */
		pix_mp->width = 0;
		pix_mp->height = 0;
		pix_mp->field = V4L2_FIELD_NONE;
		pix_mp->plane_fmt[0].bytesperline = q_data->bytesperline[0];
		pix_mp->plane_fmt[0].sizeimage = q_data->sizeimage[0];
		pix_mp->pixelformat = q_data->fmt->fourcc;
		pix_mp->num_planes = q_data->fmt->num_planes;
	} else {
		mtk_vcodec_err("Format could not be read --with error\n");
		return -EINVAL;
	}

	fmt2str(f->fmt.pix_mp.pixelformat, str);
	mtk_vcodec_debug(2,
			 "->[%d] type=%d wxh=%dx%d fmt=%s pix->num_planes=%d, sz[0]=0x%x sz[1]=0x%x\n",
			 ctx->idx, f->type, pix_mp->width, pix_mp->height, str);

	return 0;
}

static int vidioc_vdec_g_ctrl(struct file *file, void *fh,
			      struct v4l2_control *ctrl)
{
	struct mtk_vcodec_ctx *ctx = fh_to_ctx(fh);
	int ret = 0;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	switch (ctrl->id) {
	case V4L2_CID_MIN_BUFFERS_FOR_CAPTURE:
		if (ctx->state & MTK_STATE_HEADER &&
		    !(ctx->state & MTK_STATE_ABORT)) {
			ctrl->value = ctx->pb_count;
			break;
		} else if (!(ctx->state & MTK_STATE_INIT)) {
			mtk_vcodec_err("Decoding not initialised\n");
			return -EINVAL;
		}
		break;
	default:
		ret = -EINVAL;
		break;
	}
	return ret;
}

static int vb2ops_vdec_queue_setup(struct vb2_queue *vq,
				   const struct v4l2_format *fmt,
				   unsigned int *nbuffers,
				   unsigned int *nplanes,
				   unsigned int sizes[], void *alloc_ctxs[])
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vq);
	struct mtk_q_data *q_data;

	q_data = mtk_vdec_get_q_data(ctx, vq->type);

	switch (vq->type) {
	case V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE:
		if (!(ctx->state & MTK_STATE_CREATE))
			return -EINVAL;
		*nplanes = 1;
		if (*nbuffers < 1)
			*nbuffers = 1;
		if (*nbuffers > MTK_VCODEC_MAX_BUFFERS)
			*nbuffers = MTK_VCODEC_MAX_BUFFERS;

		sizes[0] = q_data->sizeimage[0];
		alloc_ctxs[0] = ctx->dev->alloc_ctx[0];

		break;
	case V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE:
		if (!(ctx->state & MTK_STATE_HEADER))
			return -EINVAL;
		/*
		 * Output plane count is 2 - one for Y and one for CbCr
		 */
		*nplanes = 1;
		if (*nbuffers < ctx->pb_count)
			*nbuffers = ctx->pb_count;
		if (*nbuffers > ctx->pb_count + MTK_VCODEC_MAX_EXTRA_DPB)
			*nbuffers = ctx->pb_count + MTK_VCODEC_MAX_EXTRA_DPB;
		if (*nbuffers > MTK_VCODEC_MAX_BUFFERS)
			*nbuffers = MTK_VCODEC_MAX_BUFFERS;

		mtk_vcodec_debug(1,
				 "->[%d]\t get %d plane(s), ctx->pb_count = %d, %d buffer(s)\n",
				 ctx->idx, *nplanes, ctx->pb_count, *nbuffers);

		sizes[0] = q_data->sizeimage[0];
		sizes[1] = q_data->sizeimage[1];
		alloc_ctxs[0] = ctx->dev->alloc_ctx[0];
		alloc_ctxs[1] = ctx->dev->alloc_ctx[1];

		break;
	}

	mtk_vcodec_debug(1,
			 "->[%d]\t type = %d, get %d plane(s), %d buffer(s) of size 0x%x each\n",
			 ctx->idx, vq->type, *nplanes, *nbuffers, sizes[0]);

	return 0;
}

static int vb2ops_vdec_buf_prepare(struct vb2_buffer *vb)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	struct mtk_q_data *q_data;
	int i;

	mtk_vcodec_debug(8, "->[%d] (%d) id=%d\n",
			 ctx->idx, vb->vb2_queue->type, vb->v4l2_buf.index);

	q_data = mtk_vdec_get_q_data(ctx, vb->vb2_queue->type);

	for (i = 0; i < q_data->fmt->num_planes; i++) {
		if (vb2_plane_size(vb, i) > q_data->sizeimage[i]) {
			mtk_vcodec_err("data will not fit into plane %d (%lu < %d)\n",
				       i, vb2_plane_size(vb, i),
				       q_data->sizeimage[i]);
		}
	}

	return 0;
}

static void vb2ops_vdec_buf_queue(struct vb2_buffer *vb)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);

	mtk_vcodec_debug(8, "->[%d] (%d) id=%d\n",
			 ctx->idx, vb->vb2_queue->type, vb->v4l2_buf.index);

	/*
	 * check if this buffer is ready to be used after decode
	 */
	if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		v4l2_m2m_buf_queue(ctx->m2m_ctx, vb);
	} else if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		if ((vb->v4l2_buf.index < ctx->dst_bufs_cnt) &&
		    !(ctx->dst_bufs[vb->v4l2_buf.index].bused)) {
			v4l2_m2m_buf_queue(ctx->m2m_ctx, vb);
			mutex_lock(&ctx->dst_buf_mutexes[vb->v4l2_buf.index]);
			ctx->dst_bufs[vb->v4l2_buf.index].bqueued = true;
			ctx->dst_bufs[vb->v4l2_buf.index].bqinv4l2 = true;
			ctx->dst_bufs[vb->v4l2_buf.index].bdisplay = false;
			mutex_unlock(&ctx->dst_buf_mutexes[vb->v4l2_buf.index]);
		} else {
			mutex_lock(&ctx->dst_buf_mutexes[vb->v4l2_buf.index]);
			ctx->dst_bufs[vb->v4l2_buf.index].bqueued = false;
			ctx->dst_bufs[vb->v4l2_buf.index].bqinv4l2 = true;
			ctx->dst_bufs[vb->v4l2_buf.index].bdisplay = false;
			mutex_unlock(&ctx->dst_buf_mutexes[vb->v4l2_buf.index]);
		}
	} else {
		mtk_vcodec_err("->[%d] (%d) id=%d\n", ctx->idx,
			       vb->vb2_queue->type, vb->v4l2_buf.index);
	}
}

static void vb2ops_vdec_wait_prepare(struct vb2_queue *q)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(q);
	struct mtk_vcodec_dev *dev = ctx->dev;

	mtk_vcodec_debug(2, "->[%d] (%d)\n", ctx->idx, q->type);

	mutex_unlock(&dev->dev_mutex);
}

static void vb2ops_vdec_wait_finish(struct vb2_queue *q)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(q);
	struct mtk_vcodec_dev *dev = ctx->dev;

	mtk_vcodec_debug(2, "->[%d] (%d)\n", ctx->idx, q->type);

	mutex_lock(&dev->dev_mutex);
}

static void vb2ops_vdec_buf_finish(struct vb2_buffer *vb)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	struct v4l2_device *v4l2_dev = &ctx->dev->v4l2_dev;

	if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		mtk_vcodec_debug(1,
						 "->[%d] (%d) bqueued=%d, bqinv4l2=%d, byteused=%d, timestamp=%d!!\n",
						 ctx->idx, vb->v4l2_buf.index,
						 ctx->dst_bufs[vb->v4l2_buf.index].bqueued,
						 ctx->dst_bufs[vb->v4l2_buf.index].bqinv4l2,
						 vb->v4l2_planes[0].bytesused,
						 vb->v4l2_buf.timestamp.tv_sec);
		mutex_lock(&ctx->dst_buf_mutexes[vb->v4l2_buf.index]);
		ctx->dst_bufs[vb->v4l2_buf.index].bqinv4l2 = false;
		ctx->dst_bufs[vb->v4l2_buf.index].bqueued = false;
		mutex_unlock(&ctx->dst_buf_mutexes[vb->v4l2_buf.index]);
	}
}

static int vb2ops_vdec_buf_init(struct vb2_buffer *vb)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	unsigned int i;

	if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		unsigned long dst_addr;

		i = vb->v4l2_buf.index;
		if (i >= MTK_VCODEC_MAX_BUFFERS) {
			mtk_vcodec_err("dst_bufs buffer index %d >= MTK_VCODEC_MAX_BUFFERS %d !!\n",
				       i, MTK_VCODEC_MAX_BUFFERS);
			return -EINVAL;
		}
		memset(&ctx->dst_bufs[i], 0x0, sizeof(struct mtk_vcodec_buf));
		ctx->dst_bufs[i].b = vb;
		ctx->dst_bufs[i].bused = false;
		ctx->dst_bufs[i].bdisplay = false;
		ctx->dst_bufs[i].bnonrealdisplay = false;
		ctx->dst_bufs[i].bqinv4l2 = false;
		mutex_init(&ctx->dst_buf_mutexes[i]);
		ctx->dst_bufs_cnt++;
		if (ctx->dst_bufs_cnt >= MTK_VCODEC_MAX_BUFFERS)
			return -EINVAL;

		/* initialize frame buffer to black */
		dst_addr = (unsigned long)vb2_plane_vaddr(vb, 0);
		if (dst_addr == 0) {
			mtk_vcodec_err("->[%d] idx = %d dst_addr is NULL!!\n",
				       ctx->idx, vb->v4l2_buf.index);
			return;
		}

		memset(dst_addr, 0x10, ctx->seq.w * ctx->seq.h);
		memset(dst_addr + ctx->seq.w * ctx->seq.h, 0x80,
		       (ctx->seq.w * ctx->seq.h/2));
	} else if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		i = vb->v4l2_buf.index;
		memset(&ctx->src_bufs[i], 0x0, sizeof(struct mtk_vcodec_buf));
		ctx->src_bufs[i].b = vb;
		ctx->src_bufs[i].blastframe = false;
		ctx->src_bufs_cnt++;
	} else {
		mtk_vcodec_err("vb2ops_vdec_buf_init: unknown queue type\n");
		return -EINVAL;
	}

	mtk_vcodec_debug(2,
			 "[%d]-> vb->v4l2_buf.index = %d, ctx->dst_bufs_cnt = %d, ctx->src_bufs_cnt =%d\n",
			 ctx->idx, vb->v4l2_buf.index, ctx->dst_bufs_cnt,
			 ctx->src_bufs_cnt);

	return 0;
}

static void vb2ops_vdec_buf_cleanup(struct vb2_buffer *vb)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(vb->vb2_queue);
	int idx = vb->v4l2_buf.index;

	mtk_vcodec_debug(2, "type=%d buf idx=%d\n", vb->vb2_queue->type, idx);

	if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		if (idx >= MTK_VCODEC_MAX_BUFFERS) {
			mtk_vcodec_debug(2,
					 "dst_bufs buffer index %d >= MTK_VCODEC_MAX_BUFFERS %d !!\n",
					 idx, MTK_VCODEC_MAX_BUFFERS);
			return;
		}
		memset(&ctx->dst_bufs[idx], 0x0, sizeof(struct mtk_vcodec_buf));
		ctx->dst_bufs_cnt--;
	} else if (vb->vb2_queue->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		memset(&ctx->src_bufs[idx], 0x0, sizeof(struct mtk_vcodec_buf));
		ctx->src_bufs_cnt--;
	} else {
		mtk_vcodec_debug(1, "vb2ops_vdec_buf_cleanup: unknown queue type\n");
	}
}

static int vb2ops_vdec_start_streaming(struct vb2_queue *q, unsigned int count)
{
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(q);
	struct vb2_buffer *src_buf;
	unsigned long src_addr;
	struct vdec_ringbuf ringbuf;
	struct vdec_seq_info seqinfo;
	int ret = 0;
	int dpbsize = 1;

	mtk_vcodec_debug(1, "->[%d] (%d) state=%d\n",
			 ctx->idx, q->type, ctx->state);

	ctx->aborting = 0;
	if (((ctx->state & MTK_STATE_HEADER) == 0) &&
	    q->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		struct vdec_set_dec_mode decodemode;

		src_buf = v4l2_m2m_next_src_buf(ctx->m2m_ctx);
		if (!src_buf) {
			mtk_vcodec_err("No src buffer\n");
			return -EINVAL;
		}
		src_addr = (unsigned long)vb2_plane_vaddr(src_buf, 0);

		ringbuf.base.va	= src_addr;
		ringbuf.base.pa	=
			(unsigned long)vb2_dma_contig_plane_dma_addr(src_buf,
								     0);
		ringbuf.base.size =
			(unsigned int)src_buf->v4l2_planes[0].bytesused;
		ringbuf.r_addr = src_addr;
		ringbuf.w_addr = src_addr + ringbuf.base.size;

		mtk_vcodec_debug(2,
				 "[%d] buf idx=%d va=0x%lu pa=0x%lu size=0x%lu\n",
				 ctx->idx, src_buf->v4l2_buf.index,
				 ringbuf.base.va, ringbuf.base.pa,
				 ringbuf.base.size);

		ret = vdec_if_init(ctx->h_dec, &ringbuf, &seqinfo);

		if (0 != ret) {
			mtk_vcodec_err("[%d] vdec_if_init() fail=%d\n",
				       ctx->idx, ret);
			ctx->state |= MTK_STATE_ABORT;
			return ret;
		}
		mtk_vcodec_debug(2, "[%d] vdec_if_init() OK wxh=%dx%d pic wxh=%dx%d\n",
				 ctx->idx,
				 seqinfo.width, seqinfo.height,
				 seqinfo.pic_w, seqinfo.pic_h);
		ctx->seq.w	= seqinfo.width;
		ctx->seq.h	= seqinfo.height;
		ctx->seq.pic_w	= seqinfo.pic_w;
		ctx->seq.pic_h	= seqinfo.pic_h;
		ctx->seq.ref_f_num = seqinfo.ref_f_num;
		ctx->q_data[MTK_Q_DATA_DST].width = seqinfo.width;
		ctx->q_data[MTK_Q_DATA_DST].height = seqinfo.height;
		ctx->q_data[MTK_Q_DATA_DST].sizeimage[0] =
					calc_plane_size(ctx->seq.w, ctx->seq.h);
		ctx->q_data[MTK_Q_DATA_DST].sizeimage[1] = 0;
		ctx->q_data[MTK_Q_DATA_DST].bytesperline[0] = ctx->seq.w;
		ctx->q_data[MTK_Q_DATA_DST].bytesperline[1] = 0;

		decodemode.mode = MODE_NORMAL;
		decodemode.disp_frm_num = 0;
		decodemode.drop_frm_num = 0;
		vdec_if_set_param(ctx->h_dec, SET_TYPE_SET_DECODE_MODE,
				  &decodemode);
		ctx->state |= MTK_STATE_INIT;

		vdec_if_get_param(ctx->h_dec, GET_TYPE_QUERY_VIDEO_DPB_SIZE,
				  NULL, &dpbsize);

		if (dpbsize == 0) {
			mtk_vcodec_debug(2,
					 "[%d] vdec_if_get_param()  GET_TYPE_QUERY_VIDEO_DPB_SIZE fail=%d\n",
					 ctx->idx, ret);
			dpbsize = 1;
		}
		ctx->pb_count = dpbsize;
		ctx->state |= MTK_STATE_HEADER;
	} else {
		mtk_vcodec_debug(1, "->[%d] already init driver %d\n",
				 ctx->idx, ctx->state);
	}

	ctx->state &= ~(MTK_STATE_ABORT | MTK_STATE_FLUSH | MTK_STATE_RES_CHANGE);

	mtk_vcodec_debug(1, "->[%d] (%d) state=%d dpbsize=%d\n", ctx->idx,
			 q->type, ctx->state, dpbsize);

	return ret;
}

static void vb2ops_vdec_stop_streaming(struct vb2_queue *q)
{
	struct vb2_buffer *src_buf, *dst_buf;
	int aborted = 0;
	int ret;
	struct mtk_vcodec_ctx *ctx = vb2_get_drv_priv(q);
	int retry;
	src_buf = NULL;
	dst_buf = NULL;
	mtk_vcodec_debug(1, "->[%d] (%d) state=(%x)\n",
			 ctx->idx, q->type, ctx->state);
	retry = 0;
	while ((ctx->state & MTK_STATE_RUNNING) && (retry < 10)) {
		mtk_vcodec_clean_ctx_int_flags(ctx);
		ctx->state |= MTK_STATE_ABORT;
		ret = mtk_vcodec_wait_for_done_ctx(ctx,
					     MTK_INST_WORK_THREAD_ABORT_DONE,
					     5000, true);
		mtk_vcodec_debug(1, "->[%d] (%d) state=%d, retry=%d\n",
				 ctx->idx, q->type, ctx->state, retry);
		retry++;
	}

	retry = 0;
	while (!(ctx->state & MTK_STATE_FLUSH) && !(ctx->state & MTK_STATE_DEINIT) &&
		   (retry < 10)) {
		mtk_vcodec_clean_ctx_int_flags(ctx);
		ctx->state |= MTK_STATE_ABORT;
		ret = mtk_vcodec_wait_for_done_ctx(ctx,
					     MTK_INST_WORK_THREAD_ABORT_DONE,
					     1000, true);
		aborted = 1;
		mtk_vcodec_debug(1, "[%d]-> (%d) state=%d, retry=%d\n",
				 ctx->idx, q->type, ctx->state, retry);

		mtk_vdec_flush_decoder(ctx);
		retry++;
	}

	mtk_vcodec_debug(1, "->[%d] (%d) state=(%x)\n",
					 ctx->idx, q->type, ctx->state);

	if (q->type == V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE) {
		dst_buf = v4l2_m2m_dst_buf_remove(ctx->m2m_ctx);
		while (dst_buf) {
			vb2_set_plane_payload(dst_buf, 0, 0);
			v4l2_m2m_buf_done(dst_buf, VB2_BUF_STATE_ERROR);
			dst_buf = v4l2_m2m_dst_buf_remove(ctx->m2m_ctx);
		}
	} else if (q->type == V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE) {
		src_buf = v4l2_m2m_src_buf_remove(ctx->m2m_ctx);
		while (src_buf) {
			v4l2_m2m_buf_done(src_buf, VB2_BUF_STATE_ERROR);
			src_buf = v4l2_m2m_src_buf_remove(ctx->m2m_ctx);
		}
	}

	if (aborted)
		ctx->state &= ~MTK_STATE_ABORT;
}

static void m2mops_vdec_device_run(void *priv)
{
	struct mtk_vcodec_ctx *ctx = priv;
	struct mtk_vcodec_dev *dev = ctx->dev;

	mtk_vcodec_debug(1, "->[%d] state=%x\n", ctx->idx, ctx->state);

	if (ctx->state & MTK_STATE_RES_CHANGE) {
		mtk_vcodec_debug(0, "->[%d] state=MTK_INST_RES_CHANGE %x\n",
				 ctx->idx, ctx->state);
		return;
	}

	queue_work(dev->decode_workqueue, &ctx->decode_work);
}

static int m2mops_vdec_job_ready(void *m2m_priv)
{
	struct mtk_vcodec_ctx *ctx = m2m_priv;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	if (!v4l2_m2m_num_src_bufs_ready(ctx->m2m_ctx)) {
		mtk_vcodec_debug(3,
				 "->[%d] not ready: not enough video src buffers.\n",
				 ctx->idx);
		return 0;
	}

	if (!v4l2_m2m_num_dst_bufs_ready(ctx->m2m_ctx)) {
		mtk_vcodec_debug(3,
				 "->[%d] not ready: not enough video dst buffers.\n",
				 ctx->idx);
		return 0;
	}

	if (ctx->aborting) {
		mtk_vcodec_debug(3, "->[%d] not ready: aborting.\n", ctx->idx);
		return 0;
	}

	mtk_vcodec_debug(8, "->[%d] ready!\n", ctx->idx);

	return 1;
}

static void m2mops_vdec_job_abort(void *priv)
{
	struct mtk_vcodec_ctx *ctx = priv;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	ctx->aborting = 1;
	v4l2_m2m_job_finish(ctx->dev->m2m_dev_dec, ctx->m2m_ctx);

	mtk_vcodec_debug(3, "->[%d] type=%d\n", ctx->idx, ctx->type);
}

static int mtk_vdec_g_v_ctrl(struct v4l2_ctrl *ctrl)
{
	struct mtk_vcodec_ctx *ctx = ctrl_to_ctx(ctrl);

	mtk_vcodec_debug(1, "->[%d]\n", ctx->idx);

	switch (ctrl->id) {
	case V4L2_CID_MIN_BUFFERS_FOR_CAPTURE:
		if (ctx->state & MTK_STATE_HEADER &&
		    ctx->state < MTK_STATE_ABORT) {
			ctrl->val = ctx->pb_count;
			break;
		} else if (ctx->state != MTK_STATE_INIT) {
			mtk_vcodec_err("Decoding not initialised\n");
			return -EINVAL;
		} else if (ctx->state != MTK_STATE_HEADER) {
			mtk_vcodec_err("Seqinfo not ready\n");
			return -EINVAL;
		}
		break;
	}
	return 0;
}

static const struct v4l2_ctrl_ops mtk_vcodec_dec_ctrl_ops = {
	.g_volatile_ctrl = mtk_vdec_g_v_ctrl,
};

int mtk_vdec_ctrls_setup(struct mtk_vcodec_ctx *ctx)
{
	int i;

	v4l2_ctrl_handler_init(&ctx->ctrl_hdl, NUM_CTRLS);
	if (ctx->ctrl_hdl.error) {
		mtk_vcodec_err("Init control handler fail %d\n",
			       ctx->ctrl_hdl.error);
		return ctx->ctrl_hdl.error;
	}

	for (i = 0; i < NUM_CTRLS; i++) {
		if ((controls[i].type == V4L2_CTRL_TYPE_MENU) ||
		    (controls[i].type == V4L2_CTRL_TYPE_INTEGER_MENU)) {
			v4l2_ctrl_new_std_menu(&ctx->ctrl_hdl,
					       &mtk_vcodec_dec_ctrl_ops,
					       controls[i].id,
					       controls[i].maximum,
					       0,
					       controls[i].default_value);
		} else {
			v4l2_ctrl_new_std(&ctx->ctrl_hdl,
					  &mtk_vcodec_dec_ctrl_ops,
					  controls[i].id,
					  controls[i].minimum,
					  controls[i].maximum,
					  controls[i].step,
					  controls[i].default_value);
		}

		if (ctx->ctrl_hdl.error) {
			mtk_vcodec_err("Adding control (%d) failed %d\n",
				       i, ctx->ctrl_hdl.error);
			return ctx->ctrl_hdl.error;
		}
	}

	v4l2_ctrl_handler_setup(&ctx->ctrl_hdl);
	return 0;
}

void mtk_vdec_ctrls_free(struct mtk_vcodec_ctx *ctx)
{
	v4l2_ctrl_handler_free(&ctx->ctrl_hdl);
}

static void m2mops_vdec_lock(void *m2m_priv)
{
	struct mtk_vcodec_ctx *ctx = m2m_priv;
	struct mtk_vcodec_dev *dev = ctx->dev;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	mutex_lock(&dev->dev_mutex);
}

static void m2mops_vdec_unlock(void *m2m_priv)
{
	struct mtk_vcodec_ctx *ctx = m2m_priv;
	struct mtk_vcodec_dev *dev = ctx->dev;

	mtk_vcodec_debug(8, "->[%d]\n", ctx->idx);

	mutex_unlock(&dev->dev_mutex);
}

struct v4l2_m2m_ops mtk_vdec_m2m_ops = {
	.device_run			= m2mops_vdec_device_run,
	.job_ready			= m2mops_vdec_job_ready,
	.job_abort			= m2mops_vdec_job_abort,
	.lock				= m2mops_vdec_lock,
	.unlock				= m2mops_vdec_unlock,
};

static struct vb2_ops mtk_vdec_vb2_ops = {
	.queue_setup			= vb2ops_vdec_queue_setup,
	.buf_prepare			= vb2ops_vdec_buf_prepare,
	.buf_queue			= vb2ops_vdec_buf_queue,
	.wait_prepare			= vb2ops_vdec_wait_prepare,
	.wait_finish			= vb2ops_vdec_wait_finish,
	.buf_init			= vb2ops_vdec_buf_init,
	.buf_finish			= vb2ops_vdec_buf_finish,
	.buf_cleanup			= vb2ops_vdec_buf_cleanup,
	.start_streaming		= vb2ops_vdec_start_streaming,
	.stop_streaming			= vb2ops_vdec_stop_streaming,
};

const struct v4l2_ioctl_ops mtk_vdec_ioctl_ops = {
	.vidioc_streamon		= vidioc_vdec_streamon,
	.vidioc_streamoff		= vidioc_vdec_streamoff,

	.vidioc_reqbufs			= vidioc_vdec_reqbufs,
	.vidioc_querybuf		= vidioc_vdec_querybuf,
	.vidioc_qbuf			= vidioc_vdec_qbuf,
	.vidioc_expbuf			= vidioc_vdec_expbuf,
	.vidioc_dqbuf			= vidioc_vdec_dqbuf,

	.vidioc_s_fmt_vid_cap_mplane	= vidioc_vdec_s_fmt,
	.vidioc_s_fmt_vid_out_mplane	= vidioc_vdec_s_fmt,
	.vidioc_g_fmt_vid_cap_mplane	= vidioc_vdec_g_fmt,
	.vidioc_g_fmt_vid_out_mplane	= vidioc_vdec_g_fmt,

	.vidioc_enum_fmt_vid_cap_mplane = vidioc_vdec_enum_fmt_vid_cap_mplane,
	.vidioc_enum_fmt_vid_out_mplane = vidioc_vdec_enum_fmt_vid_out_mplane,

	.vidioc_g_ctrl			= vidioc_vdec_g_ctrl,
	.vidioc_querycap		= vidioc_vdec_querycap,
	.vidioc_subscribe_event		= vidioc_vdec_subscribe_evt,
	.vidioc_g_crop			= vidioc_g_crop,
};

const struct vb2_ops *mtk_vdec_get_vb2ops(void)
{
	return &mtk_vdec_vb2_ops;
}
