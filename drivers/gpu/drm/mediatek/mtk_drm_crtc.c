/*
 * Copyright (c) 2015 MediaTek Inc.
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

#include <drm/drmP.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_plane_helper.h>
#include <linux/clk.h>
#include <linux/component.h>
#include <linux/dma-buf.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/reservation.h>

#include "mtk_drm_drv.h"
#include "mtk_drm_crtc.h"
#include "mtk_drm_ddp.h"
#include "mtk_drm_ddp_comp.h"
#include "mtk_drm_gem.h"
#include "mtk_drm_plane.h"

struct mtk_crtc_ddp_context;

/*
 * MediaTek specific crtc structure.
 *
 * @base: crtc object.
 * @pipe: a crtc index created at load() with a new crtc object creation
 *	and the crtc object would be set to private->crtc array
 *	to get a crtc object corresponding to this pipe from private->crtc
 *	array when irq interrupt occurred. the reason of using this pipe is that
 *	drm framework doesn't support multiple irq yet.
 *	we can refer to the crtc to current hardware interrupt occurred through
 *	this pipe value.
 * @enabled: crtc enabled
 * @ctx: mtk crtc context object
 */
struct mtk_drm_crtc {
	struct drm_crtc				base;
	unsigned int				pipe;
	bool					enabled;
	struct mtk_crtc_ddp_context		*ctx;

	bool					do_flush;
};

struct mtk_crtc_ddp_context {
	struct device			*dev;
	struct drm_device		*drm_dev;
	struct mtk_drm_crtc		*crtc;
	struct mtk_drm_plane		planes[OVL_LAYER_NR];
	int				pipe;

	void __iomem			*config_regs;
	struct device			*mutex_dev;
	u32				ddp_comp_nr;
	struct mtk_ddp_comp		*ddp_comp;
};

static inline struct mtk_drm_crtc *to_mtk_crtc(struct drm_crtc *c)
{
	return container_of(c, struct mtk_drm_crtc, base);
}

static void mtk_drm_crtc_finish_page_flip(struct mtk_drm_crtc *mtk_crtc)
{
	struct drm_crtc *crtc = &mtk_crtc->base;
	struct mtk_crtc_state *state = to_mtk_crtc_state(crtc->state);
	struct drm_device *drm = crtc->dev;
	unsigned long flags;

	spin_lock_irqsave(&drm->event_lock, flags);
	drm_send_vblank_event(drm, state->event->pipe, state->event);
	drm_crtc_vblank_put(crtc);
	state->event = NULL;
	spin_unlock_irqrestore(&drm->event_lock, flags);
}

static void mtk_drm_finish_page_flip(struct mtk_drm_crtc *mtk_crtc)
{
	struct mtk_crtc_ddp_context *ctx = mtk_crtc->ctx;
	struct mtk_crtc_state *state = to_mtk_crtc_state(mtk_crtc->base.state);

	drm_handle_vblank(ctx->drm_dev, ctx->pipe);
	if (state->pending_needs_vblank) {

		mtk_drm_crtc_finish_page_flip(mtk_crtc);
		state->pending_needs_vblank = false;
	}
}

static void mtk_drm_crtc_destroy(struct drm_crtc *crtc)
{
	drm_crtc_cleanup(crtc);
}

struct drm_crtc_state *mtk_drm_crtc_duplicate_state(struct drm_crtc *crtc)
{
	struct mtk_crtc_state *crtc_state;

	crtc_state = kzalloc(sizeof(*crtc_state), GFP_KERNEL);
	if (!crtc_state)
		return NULL;

	__drm_atomic_helper_crtc_duplicate_state(crtc, &crtc_state->base);

	crtc_state->base.crtc = crtc;

	return &crtc_state->base;
}

static bool mtk_drm_crtc_mode_fixup(struct drm_crtc *crtc,
		const struct drm_display_mode *mode,
		struct drm_display_mode *adjusted_mode)
{
	/* drm framework doesn't check NULL */
	return true;
}

static void mtk_drm_crtc_mode_set_nofb(struct drm_crtc *crtc)
{
	struct mtk_crtc_state *state = to_mtk_crtc_state(crtc->state);

	state->pending_width = crtc->mode.hdisplay;
	state->pending_height = crtc->mode.vdisplay;
	state->pending_vrefresh = crtc->mode.vrefresh;
	state->pending_config = true;
}

int mtk_drm_crtc_enable_vblank(struct drm_device *drm, int pipe)
{
	struct mtk_drm_private *priv = drm->dev_private;
	struct mtk_drm_crtc *mtk_crtc = to_mtk_crtc(priv->crtc[pipe]);
	struct mtk_crtc_ddp_context *ctx = mtk_crtc->ctx;
	struct mtk_ddp_comp *ovl = &ctx->ddp_comp[0];

	if (ovl->funcs->comp_enable_vblank)
		ovl->funcs->comp_enable_vblank(ovl->regs);

	return 0;
}

void mtk_drm_crtc_disable_vblank(struct drm_device *drm, int pipe)
{
	struct mtk_drm_private *priv = drm->dev_private;
	struct mtk_drm_crtc *mtk_crtc = to_mtk_crtc(priv->crtc[pipe]);
	struct mtk_crtc_ddp_context *ctx = mtk_crtc->ctx;
	struct mtk_ddp_comp *ovl = &ctx->ddp_comp[0];

	if (ovl->funcs->comp_disable_vblank)
		ovl->funcs->comp_disable_vblank(ovl->regs);
}

static void mtk_crtc_ddp_power_on(struct mtk_crtc_ddp_context *ctx)
{
	int ret;
	int i;

	DRM_INFO("mtk_crtc_ddp_power_on\n");
	for (i = 0; i < ctx->ddp_comp_nr; i++) {
		ret = clk_enable(ctx->ddp_comp[i].clk);
		if (ret)
			DRM_ERROR("clk_enable(ctx->ddp_comp_clk[%d])\n", i);
	}
}

static void mtk_crtc_ddp_power_off(struct mtk_crtc_ddp_context *ctx)
{
	int i;

	DRM_INFO("mtk_crtc_ddp_power_off\n");
	for (i = 0; i < ctx->ddp_comp_nr; i++)
		clk_disable(ctx->ddp_comp[i].clk);
}

static void mtk_crtc_ddp_hw_init(struct mtk_drm_crtc *crtc)
{
	struct mtk_crtc_ddp_context *ctx = crtc->ctx;
	struct drm_device *drm = crtc->base.dev;
	unsigned int width, height, vrefresh;
	int ret;
	int i;

	if (ctx->crtc->base.state) {
		width = crtc->base.state->adjusted_mode.hdisplay;
		height = crtc->base.state->adjusted_mode.vdisplay;
		vrefresh = crtc->base.state->adjusted_mode.vrefresh;
	} else {
		width = 1920;
		height = 1080;
		vrefresh = 60;
	}

	DRM_INFO("mtk_crtc_ddp_hw_init\n");

	/* disp_mtcmos */
	ret = pm_runtime_get_sync(drm->dev);
	if (ret < 0)
		DRM_ERROR("Failed to enable power domain: %d\n", ret);

	mtk_ddp_clock_on(ctx->mutex_dev);
	mtk_crtc_ddp_power_on(ctx);

	DRM_INFO("mediatek_ddp_ddp_path_setup\n");
	for (i = 0; i < (ctx->ddp_comp_nr - 1); i++) {
		mtk_ddp_add_comp_to_path(ctx->config_regs, ctx->pipe,
					 ctx->ddp_comp[i].funcs->comp_id,
					 ctx->ddp_comp[i+1].funcs->comp_id);
		mtk_ddp_add_comp_to_mutex(ctx->mutex_dev, ctx->pipe,
					  ctx->ddp_comp[i].funcs->comp_id,
					  ctx->ddp_comp[i+1].funcs->comp_id);
	}

	DRM_INFO("ddp_disp_path_power_on %dx%d\n", width, height);
	for (i = 0; i < ctx->ddp_comp_nr; i++) {
		struct mtk_ddp_comp *comp = &ctx->ddp_comp[i];

		if (comp->funcs->comp_config)
			comp->funcs->comp_config(comp->regs, width, height,
						 vrefresh);

		if (comp->funcs->comp_power_on)
			comp->funcs->comp_power_on(comp->regs);
	}
}

static void mtk_crtc_ddp_hw_fini(struct mtk_drm_crtc *crtc)
{
	struct mtk_crtc_ddp_context *ctx = crtc->ctx;
	struct drm_device *drm = crtc->base.dev;
	struct mtk_ddp_comp *ovl = &ctx->ddp_comp[0];
	struct mtk_crtc_state *state = to_mtk_crtc_state(crtc->base.state);
	int i;

	DRM_INFO("mtk_crtc_ddp_hw_fini\n");
	for (i = 0; i < OVL_LAYER_NR; i++) {
		state->pending_ovl_enable[i] = false;
		ovl->funcs->comp_layer_off(ovl->regs, i);
	}
	mtk_crtc_ddp_power_off(ctx);
	mtk_ddp_clock_off(ctx->mutex_dev);

	/* disp_mtcmos */
	pm_runtime_put_sync(drm->dev);
}

static void mtk_drm_crtc_enable(struct drm_crtc *crtc)
{
	struct mtk_drm_crtc *mtk_crtc = to_mtk_crtc(crtc);

	if (WARN_ON(mtk_crtc->enabled))
		return;

	mtk_crtc_ddp_hw_init(mtk_crtc);

	drm_crtc_vblank_on(crtc);
	WARN_ON(drm_crtc_vblank_get(crtc) != 0);

	mtk_crtc->enabled = true;
}

static void mtk_drm_crtc_disable(struct drm_crtc *crtc)
{
	struct mtk_drm_crtc *mtk_crtc = to_mtk_crtc(crtc);
	struct mtk_crtc_state *state = to_mtk_crtc_state(crtc->state);

	DRM_INFO("mtk_drm_crtc_disable %d\n", crtc->base.id);
	if (WARN_ON(!mtk_crtc->enabled))
		return;

	mtk_crtc_ddp_hw_fini(mtk_crtc);
	mtk_drm_finish_page_flip(mtk_crtc);
	mtk_crtc->do_flush = false;
	if (state->event)
		mtk_drm_crtc_finish_page_flip(mtk_crtc);
	drm_crtc_vblank_put(crtc);
	drm_crtc_vblank_off(crtc);
	mtk_crtc->enabled = false;
}

static void mtk_drm_crtc_atomic_begin(struct drm_crtc *crtc,
				      struct drm_crtc_state *old_crtc_state)
{
	struct mtk_crtc_state *state = to_mtk_crtc_state(crtc->state);

	if (state->base.event) {
		state->base.event->pipe = drm_crtc_index(crtc);
		WARN_ON(drm_crtc_vblank_get(crtc) != 0);
		state->event = state->base.event;
		state->base.event = NULL;
	}
}

void mtk_drm_crtc_commit(struct drm_crtc *crtc)
{
	struct mtk_crtc_state *state = to_mtk_crtc_state(crtc->state);
	unsigned int i;

	for (i = 0; i < OVL_LAYER_NR; i++)
		if (state->pending_ovl_dirty[i]) {
			state->pending_ovl_config[i] = true;
			state->pending_ovl_dirty[i] = false;
		}
}

void mtk_drm_crtc_check_flush(struct drm_crtc *crtc)
{
	struct mtk_crtc_state *state = to_mtk_crtc_state(crtc->state);
	struct mtk_drm_crtc *mtk_crtc = to_mtk_crtc(crtc);

	if (mtk_crtc->do_flush) {
		if (state->event)
			state->pending_needs_vblank = true;
		mtk_drm_crtc_commit(crtc);
		mtk_crtc->do_flush = false;
	}
}

static void mtk_drm_crtc_atomic_flush(struct drm_crtc *crtc,
				      struct drm_crtc_state *old_crtc_state)
{
	struct mtk_drm_crtc *mtk_crtc = to_mtk_crtc(crtc);

	mtk_crtc->do_flush = true;
	mtk_drm_crtc_check_flush(crtc);
}

static const struct drm_crtc_funcs mtk_crtc_funcs = {
	.set_config		= drm_atomic_helper_set_config,
	.page_flip		= drm_atomic_helper_page_flip,
	.destroy		= mtk_drm_crtc_destroy,
	.reset			= drm_atomic_helper_crtc_reset,
	.atomic_duplicate_state	= mtk_drm_crtc_duplicate_state,
	.atomic_destroy_state	= drm_atomic_helper_crtc_destroy_state,
};

static const struct drm_crtc_helper_funcs mtk_crtc_helper_funcs = {
	.mode_fixup	= mtk_drm_crtc_mode_fixup,
	.mode_set_nofb	= mtk_drm_crtc_mode_set_nofb,
	.enable		= mtk_drm_crtc_enable,
	.disable	= mtk_drm_crtc_disable,
	.atomic_begin	= mtk_drm_crtc_atomic_begin,
	.atomic_flush	= mtk_drm_crtc_atomic_flush,
};

struct mtk_drm_crtc *mtk_drm_crtc_create(struct drm_device *drm,
		struct drm_plane *primary, struct drm_plane *cursor, int pipe,
		void *ctx)
{
	struct mtk_drm_private *priv = drm->dev_private;
	struct mtk_drm_crtc *mtk_crtc;
	int ret;

	mtk_crtc = devm_kzalloc(drm->dev, sizeof(*mtk_crtc), GFP_KERNEL);
	if (!mtk_crtc)
		return ERR_PTR(-ENOMEM);

	mtk_crtc->pipe = pipe;
	mtk_crtc->ctx = ctx;
	mtk_crtc->enabled = false;

	priv->crtc[pipe] = &mtk_crtc->base;

	ret = drm_crtc_init_with_planes(drm, &mtk_crtc->base, primary, cursor,
			&mtk_crtc_funcs);
	if (ret)
		goto err_cleanup_crtc;

	drm_crtc_helper_add(&mtk_crtc->base, &mtk_crtc_helper_funcs);

	return mtk_crtc;

err_cleanup_crtc:
	drm_crtc_cleanup(&mtk_crtc->base);
	return ERR_PTR(ret);
}

void mtk_drm_crtc_plane_config(struct drm_crtc *crtc, unsigned int idx,
			       bool enable, dma_addr_t addr)
{
	struct mtk_drm_crtc *mtk_crtc = to_mtk_crtc(crtc);
	struct mtk_crtc_ddp_context *ctx = mtk_crtc->ctx;
	struct drm_plane *plane = &ctx->planes[idx].base;
	struct mtk_crtc_state *state = to_mtk_crtc_state(crtc->state);
	unsigned int pitch, format;
	int x, y;

	if (!plane->fb || !plane->state)
		return;

	pitch = plane->fb->pitches[0];
	format = plane->fb->pixel_format;

	x = plane->state->crtc_x;
	y = plane->state->crtc_y;

	if (x < 0) {
		addr -= x * 4;
		x = 0;
	}

	if (y < 0) {
		addr -= y * pitch;
		y = 0;
	}

	state->pending_ovl_enable[idx] = enable;
	state->pending_ovl_addr[idx] = addr;
	state->pending_ovl_pitch[idx] = pitch;
	state->pending_ovl_format[idx] = format;
	state->pending_ovl_x[idx] = x;
	state->pending_ovl_y[idx] = y;
	state->pending_ovl_size[idx] = ctx->planes[idx].disp_size;
	state->pending_ovl_dirty[idx] = true;
}

static void mtk_crtc_ddp_irq(struct mtk_crtc_ddp_context *ctx)
{
	struct mtk_drm_crtc *mtk_crtc = ctx->crtc;
	struct mtk_ddp_comp *ovl = &ctx->ddp_comp[0];
	struct mtk_crtc_state *state = to_mtk_crtc_state(mtk_crtc->base.state);
	unsigned int i;

	if (state->pending_config) {
		state->pending_config = false;

		for (i = 0; i < OVL_LAYER_NR; i++)
			ovl->funcs->comp_layer_off(ovl->regs, i);
		ovl->funcs->comp_config(ovl->regs, state->pending_width,
						   state->pending_height,
						   state->pending_vrefresh);
	}

	for (i = 0; i < OVL_LAYER_NR; i++) {
		if (state->pending_ovl_config[i]) {
			if (!state->pending_ovl_enable[i])
				ovl->funcs->comp_layer_off(ovl->regs, i);

			ovl->funcs->comp_layer_config(ovl->regs, i,
					state->pending_ovl_addr[i],
					state->pending_ovl_pitch[i],
					state->pending_ovl_format[i],
					state->pending_ovl_x[i],
					state->pending_ovl_y[i],
					state->pending_ovl_size[i]);

			if (state->pending_ovl_enable[i])
				ovl->funcs->comp_layer_on(ovl->regs, i);
		}

		state->pending_ovl_config[i] = false;
	}

	mtk_drm_finish_page_flip(mtk_crtc);
}

static irqreturn_t mtk_crtc_ddp_irq_handler(int irq, void *dev_id)
{
	struct mtk_crtc_ddp_context *ctx = dev_id;
	struct mtk_ddp_comp *ovl = &ctx->ddp_comp[0];

	if (ovl->funcs->comp_clear_vblank)
		ovl->funcs->comp_clear_vblank(ovl->regs);

	if (ctx->pipe >= 0 && ctx->drm_dev)
		mtk_crtc_ddp_irq(ctx);

	return IRQ_HANDLED;
}

static int mtk_crtc_ddp_bind(struct device *dev, struct device *master,
		void *data)
{
	struct mtk_crtc_ddp_context *ctx = dev_get_drvdata(dev);
	struct drm_device *drm_dev = data;
	struct mtk_drm_private *priv = drm_dev->dev_private;
	struct device_node *node;
	enum drm_plane_type type;
	unsigned int zpos;
	int ret;
	int i;

	ctx->drm_dev = drm_dev;
	ctx->pipe = priv->pipe++;
	ctx->config_regs = priv->config_regs;
	ctx->mutex_dev = priv->mutex_dev;
	ctx->ddp_comp_nr = priv->path_len[ctx->pipe];
	ctx->ddp_comp =	devm_kmalloc_array(dev, ctx->ddp_comp_nr,
					   sizeof(*ctx->ddp_comp), GFP_KERNEL);

	/* priv->path[ctx->pipe] starts with this OVL node */
	priv->comp_node[priv->path[ctx->pipe][0]] = dev->of_node;

	for (i = 0; i < ctx->ddp_comp_nr; i++) {
		struct mtk_ddp_comp *comp = &ctx->ddp_comp[i];
		enum mtk_ddp_comp_id comp_id = priv->path[ctx->pipe][i];

		ret = mtk_ddp_comp_init(priv->comp_node[comp_id], comp,
					comp_id);
		if (ret) {
			dev_err(dev, "Failed to initialize component %i\n", i);
			goto unprepare;
		}

		if (comp->clk) {
			ret = clk_prepare(comp->clk);
			if (ret) {
				dev_err(dev, "Failed to prepare clock %d\n", i);
				ret = -EINVAL;
				goto unprepare;
			}
		}
	}

	for (zpos = 0; zpos < OVL_LAYER_NR; zpos++) {
		type = (zpos == 0) ? DRM_PLANE_TYPE_PRIMARY :
				(zpos == 1) ? DRM_PLANE_TYPE_CURSOR :
						DRM_PLANE_TYPE_OVERLAY;
		ret = mtk_plane_init(drm_dev, &ctx->planes[zpos],
				1 << ctx->pipe, type, zpos, OVL_LAYER_NR);
		if (ret)
			goto unprepare;
	}

	ctx->crtc = mtk_drm_crtc_create(drm_dev, &ctx->planes[0].base,
			&ctx->planes[1].base, ctx->pipe, ctx);

	if (IS_ERR(ctx->crtc)) {
		ret = PTR_ERR(ctx->crtc);
		goto unprepare;
	}

	return 0;

unprepare:
	while (--i >= 0)
		clk_unprepare(ctx->ddp_comp[i].clk);
	of_node_put(node);

	return ret;
}

static void mtk_crtc_ddp_unbind(struct device *dev, struct device *master,
		void *data)
{
	struct mtk_crtc_ddp_context *ctx = dev_get_drvdata(dev);
	int i;

	for (i = 0; i < ctx->ddp_comp_nr; i++)
		clk_unprepare(ctx->ddp_comp[i].clk);
}

static const struct component_ops mtk_crtc_ddp_component_ops = {
	.bind	= mtk_crtc_ddp_bind,
	.unbind = mtk_crtc_ddp_unbind,
};

static int mtk_crtc_ddp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_crtc_ddp_context *ctx;
	int irq;
	int ret;

	ctx = devm_kzalloc(dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	irq = platform_get_irq(pdev, 0);
	if (irq < 0)
		return irq;

	ret = devm_request_irq(dev, irq, mtk_crtc_ddp_irq_handler,
			       IRQF_TRIGGER_NONE, dev_name(dev), ctx);
	if (ret < 0) {
		dev_err(dev, "Failed to request irq %d: %d\n", irq, ret);
		return -ENXIO;
	}

	platform_set_drvdata(pdev, ctx);

	ret = component_add(dev, &mtk_crtc_ddp_component_ops);
	if (ret)
		dev_err(dev, "Failed to add component: %d\n", ret);

	return ret;
}

static int mtk_crtc_ddp_remove(struct platform_device *pdev)
{
	component_del(&pdev->dev, &mtk_crtc_ddp_component_ops);

	return 0;
}

static const struct of_device_id mtk_disp_ovl_driver_dt_match[] = {
	{ .compatible = "mediatek,mt8173-disp-ovl", },
	{},
};
MODULE_DEVICE_TABLE(of, mtk_disp_ovl_driver_dt_match);

struct platform_driver mtk_disp_ovl_driver = {
	.probe		= mtk_crtc_ddp_probe,
	.remove		= mtk_crtc_ddp_remove,
	.driver		= {
		.name	= "mediatek-disp-ovl",
		.owner	= THIS_MODULE,
		.of_match_table = mtk_disp_ovl_driver_dt_match,
	},
};
