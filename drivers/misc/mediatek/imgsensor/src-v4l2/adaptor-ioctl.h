/* SPDX-License-Identifier: GPL-2.0 */
/* Copyright (c) 2019 MediaTek Inc. */

#ifndef __ADAPTOR_IOCTL_H__
#define __ADAPTOR_IOCTL_H__

#define GAIN_TBL_SIZE 4096
#define sd_to_ctx(__sd) container_of(__sd, struct adaptor_ctx, sd)

#define F_READ 1
#define F_ZERO 2
#define F_WRITE 4

struct workbuf {
	void *kbuf;
	void __user *ubuf;
	int size;
	int flags;
};

struct ioctl_entry {
	unsigned int cmd;
	int (*func)(struct adaptor_ctx *ctx, void *arg);
};

inline struct sensor_mode *
find_sensor_mode_by_scenario(struct adaptor_ctx *ctx, int scenario_id);

int workbuf_get(struct workbuf *workbuf, void *ubuf, int size, int flags);
int workbuf_put(struct workbuf *workbuf);

void frame_desc_to_vcinfo2(
		struct v4l2_mbus_frame_desc *fd,
		struct SENSOR_VC_INFO2_STRUCT *vcinfo2);

void vcinfo2_fill_output_format(
		struct SENSOR_VC_INFO2_STRUCT *vcinfo2,
		enum ACDK_SENSOR_OUTPUT_DATA_FORMAT_ENUM fmt);

long adaptor_ioctl(struct v4l2_subdev *sd, unsigned int cmd, void *arg);
#ifdef CONFIG_COMPAT
long adaptor_compat_ioctl(struct v4l2_subdev *sd, unsigned int cmd, unsigned long ularg);
#endif
#endif
