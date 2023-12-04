/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright 2023 Google LLC.
 */

#ifndef __CHV3_FB_H__
#define __CHV3_FB_H__

struct chv3_fb_receiver_ops {
	int (*g_edid)(void *priv, int index, struct v4l2_edid *edid);
	int (*s_edid)(void *priv, int index, struct v4l2_edid *edid);
	int (*query_dv_timings)(void *priv, int index, struct v4l2_dv_timings *timings);
	int (*enum_dv_timings)(void *priv, struct v4l2_enum_dv_timings *timings);
	int (*dv_timings_cap)(void *priv, struct v4l2_dv_timings_cap *cap);
};

struct chv3_fb_receiver {
	void *priv;
	int index;
	struct chv3_fb_receiver_ops *ops;
};

struct chv3_fb {
	struct device *dev;
	void __iomem *iobase;
	void __iomem *iobase_irq;

	struct chv3_fb_receiver receiver;

	struct vb2_queue queue;
	struct video_device vdev;
	struct v4l2_pix_format fmt;
	struct v4l2_dv_timings timings;

	u32 sequence;
	bool writing_to_a;

	struct list_head bufs;
	spinlock_t bufs_lock;

	struct mutex fb_lock;
};

struct chv3_fb_config {
	const char *reg_core_name;
	const char *reg_irq_name;
	const char *irq_name;
	int legacy;
};

int chv3_fb_register(struct chv3_fb *fb,
		     struct chv3_fb_receiver *receiver,
		     struct chv3_fb_config *config,
		     struct platform_device *pdev,
		     struct v4l2_device *v4l2_dev);

void chv3_fb_unregister(struct chv3_fb *fb);

void chv3_fb_runtime_reset(struct chv3_fb *fb);

#endif
