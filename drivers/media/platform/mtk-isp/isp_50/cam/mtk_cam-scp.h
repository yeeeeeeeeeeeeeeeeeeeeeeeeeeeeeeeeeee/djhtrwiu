/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 */

#ifndef _MTK_ISP_SCP_H
#define _MTK_ISP_SCP_H

#include <linux/types.h>

#include "mtk_cam-v4l2-util.h"

/*
 * struct img_size - image size information.
 *
 * @w: image width, the unit is pixel
 * @h: image height, the unit is pixel
 * @xsize: bytes per line based on width.
 * @stride: bytes per line when changing line.
 *          Normally, calculate new STRIDE based on
 *          xsize + HW constrain(page or align).
 *
 */
struct img_size {
	__u32 w;
	__u32 h;
	__u32 xsize;
	__u32 stride;
} __packed;

/*
 * struct img_buffer - buffer address information.
 *
 * @iova: DMA address for external devices.
 * @scp_addr: SCP address for external co-process unit.
 *
 */
struct img_buffer {
	__u32 iova;
	__u32 scp_addr;
} __packed;

struct p1_img_crop {
	__u32 left;
	__u32 top;
	__u32 width;
	__u32 height;
} __packed;

struct p1_img_output {
	struct img_buffer buffer;
	struct img_size size;
	struct p1_img_crop crop;
	__u8 pixel_byte;
	__u32 img_fmt;
} __packed;

/*
 * struct cfg_in_param - image input parameters structure.
 *                       Normally, it comes from sensor information.
 *
 * @continuous: indicate the sensor mode.
 *              1: continuous
 *              0: single
 * @subsample: indicate to enables SOF subsample or not.
 * @pixel_mode: describe 1/2/4 pixels per clock cycle.
 * @data_pattern: describe input data pattern.
 * @raw_pixel_id: bayer sequence.
 * @tg_fps: the fps rate of TG (time generator).
 * @img_fmt: the image format of input source.
 * @p1_img_crop: the crop configuration of input source.
 *
 */
struct cfg_in_param {
	__u8 continuous;
	__u8 subsample;
	__u8 pixel_mode;
	__u8 data_pattern;
	__u8 raw_pixel_id;
	__u16 tg_fps;
	__u32 img_fmt;
	struct p1_img_crop crop;
} __packed;

/*
 * struct cfg_main_out_param - the image output parameters of main stream.
 *
 * @bypass: indicate this device is enabled or disabled or not .
 * @pure_raw: indicate the image path control.
 *            1: pure raw
 *            0: processing raw
 * @pure_raw_pack: indicate the image is packed or not.
 *                 1: packed mode
 *                 0: unpacked mode
 * @p1_img_output: the output image information.
 *
 */
struct cfg_main_out_param {
	/* Bypass main out parameters */
	__u8 bypass;
	/* Control HW image raw path */
	__u8 pure_raw;
	/* Control HW image pack function */
	__u8 pure_raw_pack;
	struct p1_img_output output;
} __packed;

/*
 * struct cfg_resize_out_param - the image output parameters of
 *                               packed out stream.
 *
 * @bypass: indicate this device is enabled or disabled or not .
 * @p1_img_output: the output image information.
 *
 */
struct cfg_resize_out_param {
	/* Bypass resize parameters */
	__u8 bypass;
	struct p1_img_output output;
} __packed;

/*
 * struct cfg_meta_out_param - output meta information.
 *
 * @enabled_meta_dmas: indicate which meta DMAs are enabled.
 *
 */
struct cfg_meta_out_param {
	__u32 enabled_meta_dmas;
} __packed;

struct p1_config_param {
	/* Sensor/TG info */
	struct cfg_in_param cfg_in_param;
	/* IMGO DMA */
	struct cfg_main_out_param cfg_main_param;
	/* RRZO DMA */
	struct cfg_resize_out_param cfg_resize_param;
	/* 3A DMAs and other. */
	struct cfg_meta_out_param cfg_meta_param;
} __packed;

struct p1_frame_param {
	/* frame sequence number */
	__u32 frame_seq_no;
	/* SOF index */
	__u32 sof_idx;
	/* The memory address of tuning buffer from user space */
	struct img_buffer dma_buffers[MTK_CAM_P1_TOTAL_NODES];
} __packed;

struct P1_meta_frame {
	__u32 enabled_dma;
	__u32 vb_index;
	struct img_buffer meta_addr;
} __packed;

struct isp_init_info {
	__u8 hw_module;
	struct img_buffer cq_addr;
} __packed;

struct isp_ack_info {
	__u8 cmd_id;
	__u32 frame_seq_no;
} __packed;

enum mtk_isp_scp_cmds {
	ISP_CMD_INIT,
	ISP_CMD_CONFIG,
	ISP_CMD_STREAM,
	ISP_CMD_DEINIT,
	ISP_CMD_ACK,
	ISP_CMD_FRAME_ACK,
	ISP_CMD_CONFIG_META,
	ISP_CMD_ENQUEUE_META,
	ISP_CMD_RESERVED,
};

struct mtk_isp_scp_p1_cmd {
	__u8 cmd_id;
	union {
		struct isp_init_info frameparam;
		struct p1_config_param config_param;
		struct cfg_meta_out_param cfg_meta_out_param;
		struct P1_meta_frame meta_frame;
		__u8 is_stream_on;
		struct isp_ack_info ack_info;
	};
} __packed;

enum mtk_isp_scp_type {
	SCP_ISP_CMD = 0,
	SCP_ISP_FRAME,
};

int isp_composer_init(struct device *dev);
void isp_composer_enqueue(struct device *dev, void *data,
			  enum mtk_isp_scp_type type);
void isp_composer_hw_init(struct device *dev);
void isp_composer_hw_config(struct device *dev,
			    struct p1_config_param *config_param);
void isp_composer_hw_deinit(struct device *dev);
void isp_composer_meta_config(struct device *dev, unsigned int dma);
void isp_composer_stream(struct device *dev, int on);

#endif /* _MTK_ISP_SCP_H */
