// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright 2023 Google LLC.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/delay.h>

#include <linux/dma-mapping.h>
#include <linux/interrupt.h>

#include <linux/videodev2.h>
#include <media/v4l2-device.h>
#include <media/v4l2-ioctl.h>
#include <media/videobuf2-dma-contig.h>

#include "chv3-fb.h"
#include "chv3-hdmi-rx.h"
#include "intel-dprx.h"

struct chv3_video {
	struct device *dev;
	struct v4l2_device v4l2_dev;

	struct chv3_fb fb0;
	struct chv3_fb fb_mst[4];
	struct chv3_fb fb_sst;

	struct intel_dprx dprx_mst;
	struct intel_dprx dprx_sst;
};

static struct chv3_fb_config fb0_config = {
	.reg_core_name = "fb0",
	.reg_irq_name = "fb0_irq",
	.irq_name = "fb0",
	.legacy = 1,
};

static struct chv3_fb_config fb_mst_config[4] = {
{
	.reg_core_name = "fb_mst1",
	.reg_irq_name = "fb_mst1_irq",
	.irq_name = "fb_mst1",
},
{
	.reg_core_name = "fb_mst2",
	.reg_irq_name = "fb_mst2_irq",
	.irq_name = "fb_mst2",
},
{
	.reg_core_name = "fb_mst3",
	.reg_irq_name = "fb_mst3_irq",
	.irq_name = "fb_mst3",
},
{
	.reg_core_name = "fb_mst4",
	.reg_irq_name = "fb_mst4_irq",
	.irq_name = "fb_mst4",
},
};

static struct chv3_fb_config fb_sst_config = {
	.reg_core_name = "fb_sst",
	.reg_irq_name = "fb_sst_irq",
	.irq_name = "fb_sst",
};

static struct intel_dprx_config dprx_mst_config = {
	.reg_core_name = "dprx_mst",
	.reg_irq_name = "dprx_mst_irq",
	.irq_name = "dprx_mst",
	.mst_count = 4,
};

static struct intel_dprx_config dprx_sst_config = {
	.reg_core_name = "dprx_sst",
	.reg_irq_name = "dprx_sst_irq",
	.irq_name = "dprx_sst",
	.mst_count = 0,
};

struct chv3_fb_receiver_ops intel_dprx_receiver_ops = {
	.g_edid = intel_dprx_g_edid,
	.s_edid = intel_dprx_s_edid,
	.query_dv_timings = intel_dprx_query_dv_timings,
	.enum_dv_timings = intel_dprx_enum_dv_timings,
	.dv_timings_cap = intel_dprx_dv_timings_cap,
};

struct chv3_fb_receiver_ops chv3_hdmi_rx_receiver_ops = {
	.enum_dv_timings = chv3_hdmi_rx_enum_dv_timings,
	.dv_timings_cap = chv3_hdmi_rx_dv_timings_cap,
};

static int chv3_video_register_dprxs(struct chv3_video *video,
				     struct platform_device *pdev)
{
	int res;

	video->dprx_mst.chv3_video = video;
	res = intel_dprx_register(&video->dprx_mst, &dprx_mst_config, pdev);
	if (res)
		return res;

	video->dprx_sst.chv3_video = video;
	res = intel_dprx_register(&video->dprx_sst, &dprx_sst_config, pdev);
	if (res)
		return res;

	return 0;
}

static int chv3_video_register_fbs(struct chv3_video *video,
				   struct platform_device *pdev)
{
	struct chv3_fb_receiver receiver;
	int res;
	int i;

	receiver.priv = NULL;
	receiver.index = 0;
	receiver.ops = &chv3_hdmi_rx_receiver_ops;
	res = chv3_fb_register(&video->fb0, &receiver, &fb0_config, pdev, &video->v4l2_dev);
	if (res)
		return res;

	receiver.priv = &video->dprx_mst;
	receiver.ops = &intel_dprx_receiver_ops;
	for (i = 0; i < 4; i++) {
		receiver.index = i;
		res = chv3_fb_register(&video->fb_mst[i], &receiver, &fb_mst_config[i], pdev,
				       &video->v4l2_dev);
		if (res)
			return res;
	}

	receiver.priv = &video->dprx_sst;
	receiver.index = 0;
	receiver.ops = &intel_dprx_receiver_ops;
	res = chv3_fb_register(&video->fb_sst, &receiver, &fb_sst_config, pdev, &video->v4l2_dev);
	if (res)
		return res;

	return 0;
}

static int chv3_video_probe(struct platform_device *pdev)
{
	struct chv3_video *video;
	int res;

	video = devm_kzalloc(&pdev->dev, sizeof(*video), GFP_KERNEL);
	if (!video)
		return -ENOMEM;

	video->dev = &pdev->dev;
	platform_set_drvdata(pdev, video);

	res = v4l2_device_register(video->dev, &video->v4l2_dev);
	if (res)
		return res;

	res = chv3_video_register_dprxs(video, pdev);
	if (res)
		return res;

	res = chv3_video_register_fbs(video, pdev);
	if (res)
		return res;

	return 0;
}

void chv3_video_reset_fbs(struct chv3_video *video, struct intel_dprx *dprx)
{
	int i;

	if (dprx == &video->dprx_mst) {
		for (i = 0; i < 4; i++)
			chv3_fb_runtime_reset(&video->fb_mst[i]);
	} else {
		chv3_fb_runtime_reset(&video->fb_sst);
	}
}

static int chv3_video_remove(struct platform_device *pdev)
{
	struct chv3_video *video = platform_get_drvdata(pdev);

	v4l2_device_unregister(&video->v4l2_dev);

	return 0;
}

static const struct of_device_id chv3_video_match_table[] = {
	{ .compatible = "google,chv3-video" },
	{ },
};

static struct platform_driver chv3_video_platform_driver = {
	.probe = chv3_video_probe,
	.remove = chv3_video_remove,
	.driver = {
		.name = "chv3-video",
		.of_match_table = chv3_video_match_table,
	},
};

module_platform_driver(chv3_video_platform_driver);

MODULE_AUTHOR("Paweł Anikiel <panikiel@google.com>");
MODULE_DESCRIPTION("Google Chameleon v3 video driver");
MODULE_LICENSE("GPL");
