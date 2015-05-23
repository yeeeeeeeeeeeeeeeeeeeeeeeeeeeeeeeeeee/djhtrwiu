
#ifndef _MEDIATEK_HDMI_CTRL_H
#define _MEDIATEK_HDMI_CTRL_H

#include <linux/types.h>
#include <linux/bug.h>
#include <linux/kernel.h>
#include <linux/hdmi.h>
#include <linux/clk.h>
#include <drm/drm_crtc.h>
#include <linux/regmap.h>
#include "mediatek_hdmi_display_core.h"
#include <drm/mediatek/mediatek_hdmi_audio.h>

struct mediatek_hdmi_context {
	struct drm_device *drm_dev;
	struct drm_encoder encoder;
	struct drm_connector conn;
	struct i2c_adapter *ddc_adpt;
	struct task_struct *kthread;
	struct clk *clk_cec;
	struct clk *clk_tvdpll;
	struct clk *clk_dpi_sel;
	struct clk *clk_dpi_div2;
	struct clk *clk_dpi_div4;
	struct clk *clk_dpi_div8;
	struct clk *clk_hdmi_sel;
	struct clk *clk_hdmi_div1;
	struct clk *clk_hdmi_div2;
	struct clk *clk_hdmi_div3;
	struct clk *clk_hdmi_pixel;
	struct clk *clk_hdmi_pll;
	struct clk *clk_dpi_pixel;
	struct clk *clk_dpi_enging;
	struct clk *clk_aud_bclk;
	struct clk *clk_aud_spdif;
	#if defined(CONFIG_DEBUG_FS)
	struct dentry *debugfs;
	#endif
	struct platform_device_info *audio_pdev_info;
	struct platform_device *audio_pdev;
	struct meidatek_hdmi_display_node *display_node;
	bool dvi_mode;
	int en_5v_gpio;
	int flt_n_5v_gpio;
	int flt_n_5v_irq;
	bool hpd;
	int irq;
	void __iomem *sys_regs;
	void __iomem *grl_regs;
	void __iomem *pll_regs;
	void __iomem *cec_regs;
	bool init;
	enum HDMI_DISPLAY_COLOR_DEPTH depth;
	enum hdmi_colorspace csp;
	bool aud_mute;
	bool audio_enable;
	bool vid_black;
	bool output;
	enum hdmi_audio_coding_type aud_codec;
	enum hdmi_audio_sample_frequency aud_hdmi_fs;
	enum hdmi_audio_sample_size aud_sampe_size;
	enum hdmi_aud_input_type aud_input_type;
	enum hdmi_aud_i2s_fmt aud_i2s_fmt;
	enum hdmi_aud_mclk aud_mclk;
	enum hdmi_aud_iec_frame_rate iec_frame_fs;
	enum hdmi_aud_channel_type aud_input_chan_type;
	u8 hdmi_l_channel_state[6];
	u8 hdmi_r_channel_state[6];
	struct mutex hdmi_mutex;/*to do */
};

#define mediatek_hdmi_get_clk_from_dt(hdmi_ctx, np, name, errcode) \
		do {\
			hdmi_ctx->clk_##name = of_clk_get_by_name(np, #name);\
			if (IS_ERR(hdmi_ctx->clk_##name)) {\
				mtk_hdmi_err(\
				"get clk %s failed! errno = %ld\n",\
				#name, PTR_ERR(hdmi_ctx->clk_##name));\
				goto errcode;\
			} \
		} while (0)

#define mediatek_hdmi_get_all_clk_from_dt(hdmi_ctx, np, errcode) \
	do {\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, cec, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, tvdpll, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, dpi_sel, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, dpi_div2, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, dpi_div4, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, dpi_div8, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, hdmi_sel, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, hdmi_div1, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, hdmi_div2, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, hdmi_div3, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, hdmi_pixel, errcode);\
		mediatek_hdmi_get_clk_from_dt(hdmi_ctx, np, hdmi_pll, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, dpi_pixel, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, dpi_enging, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, aud_bclk, errcode);\
		mediatek_hdmi_get_clk_from_dt(\
		hdmi_ctx, np, aud_spdif, errcode);\
	} while (0)

#define mediatek_hdmi_enable_clk(hdmi_ctx, name, errcode) \
	do {\
		int ret;\
		ret = clk_prepare_enable(hdmi_ctx->clk_##name);\
		if (ret) {\
			mtk_hdmi_err("enable clk %s failed!, errno = %d\n",\
			#name, ret);\
			goto errcode;\
		} \
	} while (0)

#define mediatek_hdmi_enable_all_clk(hdmi_ctx, errcode) \
	do {\
		mediatek_hdmi_enable_clk(hdmi_ctx, cec, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, tvdpll, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, dpi_sel, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, dpi_div2, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, dpi_div4, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, dpi_div8, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, hdmi_sel, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, hdmi_div1, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, hdmi_div2, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, hdmi_div3, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, hdmi_pixel, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, hdmi_pll, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, dpi_pixel, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, dpi_enging, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, aud_bclk, errcode);\
		mediatek_hdmi_enable_clk(hdmi_ctx, aud_spdif, errcode);\
	} while (0)

#define mediatek_hdmi_disable_clk(hdmi_ctx, name) \
	clk_disable_unprepare(hdmi_ctx->clk_##name)

#define mediatek_hdmi_disable_all_clk(hdmi_ctx) \
	do {\
		mediatek_hdmi_disable_clk(hdmi_ctx, cec);\
		mediatek_hdmi_disable_clk(hdmi_ctx, tvdpll);\
		mediatek_hdmi_disable_clk(hdmi_ctx, dpi_sel);\
		mediatek_hdmi_disable_clk(hdmi_ctx, dpi_div2);\
		mediatek_hdmi_disable_clk(hdmi_ctx, dpi_div4);\
		mediatek_hdmi_disable_clk(hdmi_ctx, dpi_div8);\
		mediatek_hdmi_disable_clk(hdmi_ctx, hdmi_sel);\
		mediatek_hdmi_disable_clk(hdmi_ctx, hdmi_div1);\
		mediatek_hdmi_disable_clk(hdmi_ctx, hdmi_div2);\
		mediatek_hdmi_disable_clk(hdmi_ctx, hdmi_div3);\
		mediatek_hdmi_disable_clk(hdmi_ctx, hdmi_pixel);\
		mediatek_hdmi_disable_clk(hdmi_ctx, hdmi_pll);\
		mediatek_hdmi_disable_clk(hdmi_ctx, dpi_pixel);\
		mediatek_hdmi_disable_clk(hdmi_ctx, dpi_enging);\
		mediatek_hdmi_disable_clk(hdmi_ctx, aud_bclk);\
		mediatek_hdmi_disable_clk(hdmi_ctx, aud_spdif);\
	} while (0)

#define mediatek_hdmi_clk_set_rate(hdmi_ctx, name, rate, errcode) \
	do {\
		int ret;\
		ret = clk_set_rate(hdmi_ctx->clk_##name, rate);\
		if (ret) {\
			mtk_hdmi_err(\
			"set clock %s failed!, rate = %d, errno = %d\n",\
			#name, rate, ret);\
			goto errcode;\
		} \
	} while (0)

#define mediatek_hdmi_clk_sel_div(hdmi_ctx, name, div, errcode) \
	do {\
		int ret;\
		ret = clk_set_parent(\
		hdmi_ctx->clk_##name, hdmi_ctx->clk_##div);\
		if (ret) {\
			mtk_hdmi_err(\
			"clk sel failed! sel:%s, div:%s, errno = %d\n",\
			#name, #div, ret);\
			goto errcode;\
		} \
	} while (0)

#define hdmi_ctx_from_encoder(e)	\
	container_of(e, struct mediatek_hdmi_context, encoder)
#define hdmi_ctx_from_conn(e)	\
	container_of(e, struct mediatek_hdmi_context, conn)
bool mtk_hdmi_output_init(void *private_data);
bool mtk_hdmi_hpd_high(struct mediatek_hdmi_context *hdmi_context);
void mtk_hdmi_htplg_irq_clr(struct mediatek_hdmi_context *hdmi_context);
bool mtk_hdmi_signal_on(struct mediatek_hdmi_context *hdmi_context);
bool mtk_hdmi_signal_off(struct mediatek_hdmi_context *hdmi_context);
bool mtk_hdmi_output_set_display_mode(struct drm_display_mode *display_mode,
				      void *private_data);
void mtk_hdmi_audio_enable(struct mediatek_hdmi_context *hctx);
void mtk_hdmi_audio_disabe(struct mediatek_hdmi_context *hctx);
bool mtk_hdmi_audio_set_param(struct mediatek_hdmi_context *hctx,
			      struct hdmi_audio_param *param);
bool mtk_hdmi_detect_dvi_monitor(struct mediatek_hdmi_context *hctx);
int mtk_drm_hdmi_debugfs_init(struct mediatek_hdmi_context *hdmi_context);
void mtk_drm_hdmi_debugfs_exit(struct mediatek_hdmi_context *hdmi_context);
#endif /*  */
