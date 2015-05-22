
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
	struct clk *cec_clk;
	struct clk *tvd_clk;
	struct clk *dpi_clk_mux;
	struct clk *dpi_clk_div2;
	struct clk *dpi_clk_div4;
	struct clk *dpi_clk_div8;
	struct clk *hdmitx_clk_mux;
	struct clk *hdmitx_clk_div1;
	struct clk *hdmitx_clk_div2;
	struct clk *hdmitx_clk_div3;
	struct clk *hdmi_id_clk_gate;
	struct clk *hdmi_pll_clk_gate;
	struct clk *hdmi_dpi_clk_gate;
	struct clk *hdmi_dpi_eng_clk_gate;
	struct clk *hdmi_aud_bclk_gate;
	struct clk *hdmi_aud_spdif_gate;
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
