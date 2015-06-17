/*
* Copyright (c) 2015 MediaTek Inc.
* Author: Jungchang Tsao <jungchang.tsao@mediatek.com>
*
* This program is free software; you can redistribute it and/or
* modify
* it under the terms of the GNU General Public License version 2 as
* published by the Free Software Foundation.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
* GNU General Public License for more details.
*/

#ifndef _VDEC_DRV_VP8_H_
#define _VDEC_DRV_VP8_H_

#include "mtk_vcodec_drv.h"
#include "mtk_vcodec_intr.h"
#include "mtk_vcodec_util.h"
#include "vdec_drv_base.h"
#include "vdec_drv_vp8_cfg.h"
#include "vdec_drv_vp8_vpu.h"

enum vdec_vp8_wait_isr_status {
	VP8_WAIT_ISR_STATUS_DONE = 0,
	VP8_WAIT_ISR_STATUS_FAIL,
	VP8_WAIT_ISR_STATUS_TIMEOUT,
	VP8_WAIT_ISR_STATUS_MAX
};

enum vdec_vp8_dec_mode {
	VP8_DEC_VIDEO_MODE,
	VP8_DEC_WEBP_PICTURE_MODE,
	VP8_DEC_WEBP_MB_ROW_MODE,
	VP8_DEC_MODE_MAX
};

enum vdec_vp8_mb_row_size {
	VP8_DEC_MB_ROW_SIZE_2,
	VP8_DEC_MB_ROW_SIZE_4,
	VP8_DEC_MB_ROW_SIZE_8,
	VP8_DEC_MB_ROW_SIZE_16,
	VP8_DEC_MB_ROW_SIZE_MAX
};

enum vdec_vp8_dec_status {
	VP8_DEC_PROCESSING,
	VP8_DEC_MB_ROW_DONE,
	VP8_DEC_FRAME_DONE,
	VP8_DEC_STATUS_MAX
};

struct vdec_vp8_work_buf {
	unsigned int frmbuf_width;
	unsigned int frmbuf_height;
	struct mtk_vcodec_mem work_y_buf; /* 1K byte alignment */
	struct mtk_vcodec_mem dump_arf_y_buf; /* 1K byte alignment */
	struct mtk_vcodec_mem dump_gld_y_buf; /* 1K byte alignment */
	struct mtk_vcodec_mem dump_lst_y_buf; /* 1K byte alignment */
	struct mtk_vcodec_mem vld_wrapper_work; /* 1K byte alignment */
	struct mtk_vcodec_mem pp_wrapper_work; /* 1K byte alignment */
	unsigned int segid_wrapper_work[VP8_CFG_STA_011][4];
};

struct vdec_vp8_frm_hdr {
	unsigned char frame_type;
	unsigned char show_frame;
	unsigned char h_scale;
	unsigned char v_scale;
	unsigned int width;
	unsigned int height;
	unsigned char version;
	unsigned long read_ptr;
	unsigned long vld_start_va;
	unsigned long vld_start_pa;
	unsigned long fifo_start_va;
	unsigned long fifo_end_va;
	unsigned long fifo_start_pa;
	unsigned long fifo_end_pa;
	unsigned int first_part_len;
	unsigned int frm_size;
	unsigned long write_pos_va;
	unsigned long write_pos_pa;
	unsigned long gld_y_addr_va;
	unsigned long gld_y_addr_pa;
	unsigned long alf_y_addr_va;
	unsigned long alf_y_addr_pa;
	unsigned long lst_y_addr_va;
	unsigned long lst_y_addr_pa;
	unsigned long cur_y_addr_va;
	unsigned long cur_y_addr_pa;
	unsigned long cur_c_addr_va;
	unsigned long cur_c_addr_pa;
	unsigned long prev_y_addr_va;
	unsigned long prev_y_addr_pa;
	unsigned long cur_fb_addr_va;
	unsigned long cur_fb_addr_pa;
	unsigned long vld_wrapper_work_va;
	unsigned long vld_wrapper_work_pa;
	unsigned long pp_wrapper_work_va;
	unsigned long pp_wrapper_work_pa;
	/* Driver Flow Control */
	unsigned char pic_struct;
	unsigned char color_primaries;
	unsigned short frm_rat_cod;
	unsigned char aspect_ratio;
	bool resolution_changed;
};

struct vdec_vp8_hw_reg_base {
	void __iomem *sys;
	void __iomem *misc;
	void __iomem *ld;
	void __iomem *top;
	void __iomem *cm;
	void __iomem *ad;
	void __iomem *av;
	void __iomem *hwp;
	void __iomem *hwd;
	void __iomem *hwb;
};

struct vdec_vp8_drv_prm {
	unsigned int frm_size;
	unsigned int byte_cnt;
	unsigned int cur_buf_idx;
	unsigned int lst_buf_idx;
	unsigned int gld_buf_idx;
	unsigned int alt_buf_idx;
};

struct vdec_vp8_err_info {
	unsigned int y_out_range_err;
	unsigned int x_out_range_err;
	unsigned int blk_coef_err;
	unsigned int bit_cnt_1stpart_err;
	unsigned int bit_cnt_2ndpart_err;
	unsigned int mc_busy_overflow_err;
	unsigned int dec_timeout_int;
	unsigned int vp8_err_cnt;
};

struct vdec_vp8_crc {
	unsigned int crc_y0;
	unsigned int crc_y1;
	unsigned int crc_y2;
	unsigned int crc_y3;
	unsigned int crc_c0;
	unsigned int crc_c1;
	unsigned int crc_c2;
	unsigned int crc_c3;
};

struct vdec_vp8_fb_node {
	struct list_head list;
	void *fb;
};

/*
 * struct vdec_vp8_vpu_drv - shared buffer between host and VPU driver
 */
struct vdec_vp8_vpu_drv {
	struct vdec_vp8_frm_hdr frm_hdr;
	struct vdec_vp8_drv_prm drv_info;
	struct vdec_vp8_work_buf work_buf;
	struct vdec_vp8_err_info err_info;
};

struct vdec_vp8_vpu_inst {
	wait_queue_head_t wq_hd;
	int signaled;
	int failure;
	unsigned int drv_id;
	struct vdec_vp8_vpu_drv *drv;
};

#define VDEC_VP8_BENCHMARK 0
enum vdec_vp8_time {
	VDEC_VP8_DEC_TIME,
	VDEC_VP8_WAIT_TIME,
	VDEC_VP8_MAX_TIME,
};

/* VP8 VDEC handle
 * decode frame buffer are initialized to 0 and populated into dec_fb_list
 * fb is set after decode and is moved to dec_use_list.
 * frame not needed for reference is moved from dec_use_list to dec_free_list
 * once user remove fb from dec_free_list it is circulated back to dec_fb_list
 * display frame buffer are initialized to 0 and populated into disp_fb_list
 * fb is set after decode and is moved to disp_rdy_list.
 * once user remove fb from disp_rdy_list it is circulated back to disp_fb_list
 */
struct vdec_vp8_handle {
	struct vdec_vp8_hw_reg_base hw_reg_base;
	enum vdec_vp8_dec_status dec_status;
	struct vdec_vp8_crc crc_result;
	enum vdec_vp8_dec_mode dec_mode;
	enum vdec_vp8_mb_row_size mb_row_size;
	bool dec_err;
	bool wrapper_off;
	struct vdec_fb *cur_fb;
	struct vdec_vp8_fb_node dec_fb[VP8_CFG_STA_004];
	struct vdec_vp8_fb_node disp_fb[VP8_CFG_STA_004];
	struct list_head dec_fb_list;
	struct list_head dec_use_list;
	struct list_head dec_free_list;
	struct list_head disp_fb_list;
	struct list_head disp_rdy_list;
	unsigned int frm_cnt;
	void *ctx;
	struct platform_device *dev;
	struct file *log;
	struct vdec_vp8_vpu_inst vpu;
#if VDEC_VP8_BENCHMARK
	struct timeval begin, end;
	unsigned int total_time[VDEC_VP8_MAX_TIME];
	unsigned int total_count;
#endif
};

int vp8_get_hw_reg_base(struct vdec_vp8_handle *handle);
int vp8_alloc_work_buf(struct vdec_vp8_handle *handle);
int vp8_free_work_buf(struct vdec_vp8_handle *handle);
int vp8_init_proc(struct vdec_vp8_handle *handle,
		  struct vdec_pic_info *pic_info);
int vp8_dec_proc(struct vdec_vp8_handle *handle);
int vp8_check_proc(struct vdec_vp8_handle *handle);
int vp8_reset(struct vdec_vp8_handle *handle);
int vp8_add_to_fb_free_list(struct vdec_vp8_handle *handle, void *fb);

#if VDEC_VP8_BENCHMARK
#define VP8_BENCHMARK_START(handle) \
	do_gettimeofday(&handle->begin)

#define VP8_BENCHMARK_END(handle, idx) \
{ \
	do_gettimeofday(&handle->end); \
	handle->total_time[idx] += \
		((handle->end.tv_sec - handle->begin.tv_sec) * 1000000 + \
		handle->end.tv_usec - handle->begin.tv_usec); \
	handle->total_count++; \
}

#define VP8_BENCHMARK_DUMP(handle) \
	VP8_DEC_LOGE(handle->log, "time: dec %d wait %d us, cnt %d\n", \
		handle->total_time[VDEC_VP8_DEC_TIME], \
		handle->total_time[VDEC_VP8_WAIT_TIME], \
		handle->total_count / VDEC_VP8_MAX_TIME)
#else
#define VP8_BENCHMARK_START(handle)
#define VP8_BENCHMARK_END(handle, time)
#define VP8_BENCHMARK_DUMP(handle)
#endif

#endif
