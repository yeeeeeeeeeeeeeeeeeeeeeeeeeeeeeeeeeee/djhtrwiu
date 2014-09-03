#include <linux/delay.h>
#include "rockchip_hdmi_hw.h"

static const struct phy_mpll_config_tab PHY_MPLL_TABLE[] = {
	{27000000, 0, HDMI_COLOR_DEPTH_8BIT, 0, 0, 0, 2, 3, 0, 3, 7, 0, 3},
	{27000000, 0, HDMI_COLOR_DEPTH_10BIT, 1, 0, 0, 5, 1, 0, 3, 3, 0, 0},
	{27000000, 0, HDMI_COLOR_DEPTH_12BIT, 2, 0, 0, 3, 3, 0, 3, 3, 0, 0},
	{27000000, 0, HDMI_COLOR_DEPTH_16BIT, 3, 0, 0, 2, 3, 0, 2, 5, 0, 1},
	{74250000, 0, HDMI_COLOR_DEPTH_8BIT, 0, 0, 0, 4, 3, 3, 2, 7, 0, 3},
	{74250000, 0, HDMI_COLOR_DEPTH_10BIT, 1, 0, 0, 5, 3, 3, 2, 7, 0, 2},
	{74250000, 0, HDMI_COLOR_DEPTH_12BIT, 2, 0, 0, 1, 2, 0, 1, 7, 0, 2},
	{74250000, 0, HDMI_COLOR_DEPTH_16BIT, 3, 0, 0, 1, 3, 0, 1, 7, 0, 2},
	{148500000, 0, HDMI_COLOR_DEPTH_8BIT, 0, 0, 0, 1, 1, 0, 1, 0, 0, 3},
	{148500000, 0, HDMI_COLOR_DEPTH_10BIT, 1, 0, 0, 5, 1, 3, 1, 7, 0, 3},
	{148500000, 0, HDMI_COLOR_DEPTH_12BIT, 2, 0, 0, 1, 2, 1, 0, 7, 0, 3},
	{148500000, 0, HDMI_COLOR_DEPTH_16BIT, 3, 0, 0, 1, 1, 0, 0, 7, 0, 3},
	{297000000, 0, HDMI_COLOR_DEPTH_8BIT, 0, 0, 0, 1, 0, 0, 0, 0, 0, 3},
	{297000000, 0, HDMI_COLOR_DEPTH_10BIT, 1, 3, 1, 5, 0, 3, 0, 7, 0, 3},
	{297000000, 0, HDMI_COLOR_DEPTH_12BIT, 2, 3, 1, 1, 2, 2, 0, 7, 0, 3},
	{297000000, 0, HDMI_COLOR_DEPTH_16BIT, 3, 3, 1, 1, 1, 0, 0, 5, 0, 3},
	{594000000, 0, HDMI_COLOR_DEPTH_8BIT, 0, 3, 1, 1, 0, 0, 0, 3, 0, 3},
};

const struct phy_mpll_config_tab *get_phy_mpll_tab(int pclk, char pix_repet,
						   char color_depth)
{
	int i;

	if (pclk == 0)
		return NULL;

	for (i = 0; i < ARRAY_SIZE(PHY_MPLL_TABLE); i++) {
		if ((PHY_MPLL_TABLE[i].pix_clock == pclk) &&
		    (PHY_MPLL_TABLE[i].pix_repet == pix_repet) &&
		    (PHY_MPLL_TABLE[i].color_depth == color_depth))
			return &PHY_MPLL_TABLE[i];
	}

	return NULL;
}

static void rk3288_hdmi_av_mute(struct rockchip_hdmi *hdmi, int enable)
{
	hdmi_msk_reg(hdmi, FC_GCP, m_FC_SET_AVMUTE, v_FC_SET_AVMUTE(enable));
}

static void rk3288_hdmi_set_pwr_mode(struct rockchip_hdmi *hdmi, int mode)
{
	if (hdmi->drv.pwr_mode == mode)
		return;

	dev_info(hdmi->dev, "%s change pwr_mode %d --> %d\n",
		 __func__, hdmi->drv.pwr_mode, mode);

	switch (mode) {
	case NORMAL:
		hdmi_writel(hdmi, MC_CLKDIS, HDMI_TX_REG_CLR);
		break;
	case LOWER_PWR:
		hdmi_writel(hdmi, MC_CLKDIS, HDMI_TX_REG_MSK);
		hdmi_msk_reg(hdmi, PHY_CONF0,
			     m_TMDS_EN | m_TXPWRON_SIG | m_ENHPD_RXSENSE_SIG,
			     v_TMDS_EN(0) | v_TXPWRON_SIG(0) |
			     v_ENHPD_RXSENSE_SIG(1));
		break;
	default:
		dev_info(hdmi->dev, "unkown hdmi pwr mode %d\n", mode);
	}

	hdmi->drv.pwr_mode = mode;
}

/* i2c master reset */
static void rk3288_hdmi_i2cm_reset(struct rockchip_hdmi *hdmi)
{
	hdmi_msk_reg(hdmi, I2CM_SOFTRSTZ, m_I2CM_SOFTRST, v_I2CM_SOFTRST(0));
	usleep_range(50, 100);
}

void rockchip_hdmi_hw_reset(struct rockchip_hdmi *hdmi)
{
	hdmi_writel(hdmi, MC_SWRSTZREQ, HDMI_TX_REG_CLR);
	usleep_range(50, 100);
	hdmi_writel(hdmi, MC_SWRSTZREQ, HDMI_TX_REG_MSK);
	hdmi_writel(hdmi, MC_SWRSTZREQ_2, HDMI_TX_REG_CLR);
	usleep_range(50, 100);
	hdmi_writel(hdmi, MC_SWRSTZREQ_2, v_AHB_AUD_DMA_RST(1));

	rk3288_hdmi_i2cm_reset(hdmi);

	/* reset PHY */
	hdmi_writel(hdmi, MC_PHYRSTZ, v_PHY_RSTZ(1));
	usleep_range(50, 100);
	hdmi_writel(hdmi, MC_PHYRSTZ, v_PHY_RSTZ(0));

	rk3288_hdmi_set_pwr_mode(hdmi, LOWER_PWR);
}

int rockchip_hdmi_hw_detect_hotplug(struct rockchip_hdmi *hdmi)
{
	u32 hotplug_status;
	u32 aud_dma_int;
	u32 phy_int, i2cm_int, phy_i2cm_int, cec_int;

	/* read interrupt */
	phy_int = hdmi_readl(hdmi, IH_PHY_STAT0);
	i2cm_int = hdmi_readl(hdmi, IH_I2CM_STAT0);
	phy_i2cm_int = hdmi_readl(hdmi, IH_I2CMPHY_STAT0);
	cec_int = hdmi_readl(hdmi, IH_CEC_STAT0);
	aud_dma_int = hdmi_readl(hdmi, IH_AHBDMAAUD_STAT0);

	/* clear interrupt */
	hdmi_writel(hdmi, IH_PHY_STAT0, phy_int);
	hdmi_writel(hdmi, IH_I2CM_STAT0, i2cm_int);
	hdmi_writel(hdmi, IH_I2CMPHY_STAT0, phy_i2cm_int);
	hdmi_writel(hdmi, IH_CEC_STAT0, cec_int);
	hdmi_writel(hdmi, IH_AHBDMAAUD_STAT0, aud_dma_int);

	hotplug_status = hdmi_readl(hdmi, PHY_STAT0);

	if ((hotplug_status & m_PHY_HPD) ||
	   ((hotplug_status & m_PHY_RX_SENSE_MSK) == m_PHY_RX_SENSE_MSK))
		return HDMI_HPD_ACTIVED;
	else
		return HDMI_HPD_REMOVED;
}

static void rk3288_hdmi_ddc_int_en(struct rockchip_hdmi *hdmi)
{
	hdmi_writel(hdmi, IH_MUTE_I2CM_STAT0, v_SCDC_READREQ_MUTE(0) |
		    v_I2CM_DONE_MUTE(0) | v_I2CM_ERR_MUTE(0));
	hdmi_msk_reg(hdmi, I2CM_INT, m_I2CM_DONE_MASK, v_I2CM_DONE_MASK(0));
	hdmi_msk_reg(hdmi, I2CM_CTLINT, m_I2CM_NACK_MASK | m_I2CM_ARB_MASK,
		     v_I2CM_NACK_MASK(0) | v_I2CM_ARB_MASK(0));
}

static void rk3288_hdmi_ddc_int_disable(struct rockchip_hdmi *hdmi)
{
	hdmi_msk_reg(hdmi, IH_MUTE_I2CM_STAT0, m_I2CM_DONE_MUTE |
		     m_I2CM_ERR_MUTE, v_I2CM_DONE_MUTE(1) | v_I2CM_ERR_MUTE(1));
	hdmi_msk_reg(hdmi, I2CM_INT, m_I2CM_DONE_MASK, v_I2CM_DONE_MASK(1));
	hdmi_msk_reg(hdmi, I2CM_CTLINT, m_I2CM_NACK_MASK | m_I2CM_ARB_MASK,
		     v_I2CM_NACK_MASK(1) | v_I2CM_ARB_MASK(1));
}

#define MAX_CNT 5
int rockchip_hdmi_hw_read_edid(struct rockchip_hdmi *hdmi,
			       int block, unsigned char *buff)
{
	int i = 0, n = 0, j = 0, ret = -1, trytime = MAX_CNT;
	int offset = (block % 2) * 0x80;
	int val = 0;
	bool edid_read_err = false;

	/* Set DDC I2C CLK which devided from DDC_CLK to 100KHz */
	hdmi_writel(hdmi, I2CM_SS_SCL_HCNT_0_ADDR, 0x7a);
	hdmi_writel(hdmi, I2CM_SS_SCL_LCNT_0_ADDR, 0x8d);
	hdmi_msk_reg(hdmi, I2CM_DIV, m_I2CM_FAST_STD_MODE,
		     v_I2CM_FAST_STD_MODE(STANDARD_MODE));

	/* Enable I2C interrupt for reading edid */
	rk3288_hdmi_ddc_int_en(hdmi);

	hdmi_writel(hdmi, I2CM_SLAVE, DDC_ADDR);
	hdmi_writel(hdmi, I2CM_SEGADDR, DDC_SEGMENT_ADDR);
	hdmi_writel(hdmi, I2CM_SEGPTR, block >> 1);
	while (trytime--) {
		for (n = 0; n < HDMI_EDID_BLOCK_SIZE / 8; n++) {
			hdmi_writel(hdmi, I2CM_ADDRESS, offset + 8 * n);
			/* enable extend sequential read operation */
			if (block == 0)
				hdmi_msk_reg(hdmi, I2CM_OPERATION,
					     m_I2CM_RD8, v_I2CM_RD8(1));
			else
				hdmi_msk_reg(hdmi, I2CM_OPERATION,
					     m_I2CM_RD8_EXT, v_I2CM_RD8_EXT(1));

			i = 20;
			while (i--) {
				val = hdmi_readl(hdmi, IH_I2CM_STAT0);
				if (val) {
					hdmi_writel(hdmi, IH_I2CM_STAT0, val);
					break;
				}
				mdelay(1);
			}

			if (val & m_I2CM_DONE) {
				for (j = 0; j < 8; j++) {
					val = hdmi_readl(hdmi, I2CM_BUF0 + j);
					buff[8 * n + j] = val;
				}
			} else {
				rk3288_hdmi_i2cm_reset(hdmi);
				edid_read_err = true;
				break;
			}
		}

		if (edid_read_err) {
			ret = -1;
			dev_err(hdmi->dev, "rk32 hdmi edid read err, trytimes : %d\n",
				MAX_CNT - trytime);
		} else {
			ret = 0;
			break;
		}
	}

	/* Disable I2C interrupt */
	rk3288_hdmi_ddc_int_disable(hdmi);

	return ret;
}

int rockchip_hdmi_hw_ddc_read_byte(struct rockchip_hdmi *hdmi,
				   int block, char addr, char *buf)
{
	int try = 20;
	int val;
	int ret;

	rk3288_hdmi_i2cm_reset(hdmi);

	hdmi_writel(hdmi, I2CM_SS_SCL_HCNT_0_ADDR, 0x7a);
	hdmi_writel(hdmi, I2CM_SS_SCL_LCNT_0_ADDR, 0x8d);
	hdmi_msk_reg(hdmi, I2CM_DIV, m_I2CM_FAST_STD_MODE,
		     v_I2CM_FAST_STD_MODE(STANDARD_MODE));

	rk3288_hdmi_ddc_int_en(hdmi);

	hdmi_writel(hdmi, I2CM_SLAVE, DDC_ADDR);
	hdmi_writel(hdmi, I2CM_ADDRESS, addr);

	if (block) { /*extended read*/
		hdmi_writel(hdmi, I2CM_SEGADDR, DDC_SEGMENT_ADDR);
		hdmi_writel(hdmi, I2CM_SEGPTR, block >> 1);
		hdmi_msk_reg(hdmi, I2CM_OPERATION,
			     m_I2CM_RD_EXT, v_I2CM_RD_EXT(1));
	} else {
		hdmi_msk_reg(hdmi, I2CM_OPERATION,
			     m_I2CM_RD, v_I2CM_RD(1));
	}

	while (try--) {
		val = hdmi_readl(hdmi, IH_I2CM_STAT0);
		if (val) {
			hdmi_writel(hdmi, IH_I2CM_STAT0, val);
			break;
		}
		mdelay(1);
	}

	if (val & m_I2CM_DONE) {
		buf[0] = hdmi_readl(hdmi, I2CM_BUF0);
		ret = 0;
	} else {
		dev_err(hdmi->dev, "%s err:0x%08x", __func__, val);
		ret = -EINVAL;
	}

	rk3288_hdmi_ddc_int_disable(hdmi);

	return ret;
}

static int rk3288_hdmi_video_force_output(struct rockchip_hdmi *hdmi,
					  char enable)
{
	hdmi_msk_reg(hdmi, FC_DBGFORCE, m_FC_FORCEAUDIO, v_FC_FORCEAUDIO(0));

	if (enable) {		/* Force output Blue */
		hdmi_writel(hdmi, FC_DBGTMDS2, HDMI_TX_REG_CLR);
		hdmi_writel(hdmi, FC_DBGTMDS1, HDMI_TX_REG_CLR);
		hdmi_writel(hdmi, FC_DBGTMDS0, HDMI_TX_REG_MSK);
		hdmi_msk_reg(hdmi, FC_DBGFORCE, m_FC_FORCEVIDEO,
			     v_FC_FORCEVIDEO(1));
	} else {
		hdmi_msk_reg(hdmi, FC_DBGFORCE, m_FC_FORCEVIDEO,
			     v_FC_FORCEVIDEO(0));
		hdmi_writel(hdmi, FC_DBGTMDS2, HDMI_TX_REG_CLR);
		hdmi_writel(hdmi, FC_DBGTMDS1, HDMI_TX_REG_CLR);
		hdmi_writel(hdmi, FC_DBGTMDS0, HDMI_TX_REG_CLR);
	}

	return 0;
}

static void drm_mode_to_videomode(struct drm_display_mode *drm_mode,
				  struct fb_videomode *mode)
{
	mode->pixclock = drm_mode->clock * 1000;
	mode->xres = drm_mode->hdisplay;
	mode->yres = drm_mode->vdisplay;
	mode->left_margin = drm_mode->htotal - drm_mode->hsync_end;
	mode->right_margin = drm_mode->hsync_start - drm_mode->hdisplay;
	mode->lower_margin = drm_mode->vsync_start - drm_mode->vdisplay;
	mode->upper_margin = drm_mode->vtotal - drm_mode->vsync_end;
	mode->hsync_len = drm_mode->hsync_end - drm_mode->hsync_start;
	mode->vsync_len = drm_mode->vsync_end - drm_mode->vsync_start;
	mode->flag = drm_mode->flags;
}

/* TODO Daisen wait to add support 3D */
static int rk3288_hdmi_video_frame_composer(struct rockchip_hdmi *hdmi,
					    struct hdmi_video_para *vpara)
{
	int h_act = 0, v_act = 0;
	int h_syncdelay = 0, v_syncdelay = 0;
	int h_sync = 0, v_sync = 0;
	int h_blank = 0, v_blank = 0;
	int vsync_pol = 0;
	int hsync_pol = 0;
	int de_pol = 1;
	struct fb_videomode *mode = NULL;
	struct drm_display_mode *drm_mode;

	mode = kzalloc(sizeof(*mode), GFP_KERNEL);
	if (!mode)
		return -1;

	drm_mode = (struct drm_display_mode *)vpara->private;
	drm_mode_to_videomode(drm_mode, mode);

	hsync_pol = (mode->flag & DRM_MODE_FLAG_PHSYNC) ? 1 : 0;
	vsync_pol = (mode->flag & DRM_MODE_FLAG_PVSYNC) ? 1 : 0;
	mode->vmode = (mode->flag & DRM_MODE_FLAG_INTERLACE) ? 1 : 0;

	de_pol = 1;
	hdmi->drv.pixclock = mode->pixclock;

	switch (vpara->color_depth) {
	case HDMI_COLOR_DEPTH_8BIT:
		hdmi->drv.tmdsclk = mode->pixclock;
		break;
	case HDMI_COLOR_DEPTH_10BIT:
		hdmi->drv.tmdsclk = mode->pixclock * 10 / 8;
		break;
	case HDMI_COLOR_DEPTH_12BIT:
		hdmi->drv.tmdsclk = mode->pixclock * 12 / 8;
		break;
	case HDMI_COLOR_DEPTH_16BIT:
		hdmi->drv.tmdsclk = mode->pixclock * 2;
		break;
	default:
		hdmi->drv.tmdsclk = mode->pixclock;
		break;
	}

	/* cfg to bypass hdcp data encrypt */
	hdmi_msk_reg(hdmi, A_HDCPCFG0, m_ENCRYPT_BYPASS | m_HDMI_DVI,
		     v_ENCRYPT_BYPASS(1) | v_HDMI_DVI(vpara->output_mode));
	hdmi_msk_reg(hdmi, FC_INVIDCONF,
		     m_FC_VSYNC_POL | m_FC_HSYNC_POL | m_FC_DE_POL |
		     m_FC_HDMI_DVI | m_FC_INTERLACE_MODE,
		     v_FC_VSYNC_POL(vsync_pol) | v_FC_HSYNC_POL(hsync_pol) |
		     v_FC_DE_POL(de_pol) | v_FC_HDMI_DVI(vpara->output_mode) |
		     v_FC_INTERLACE_MODE(mode->vmode));
	hdmi_msk_reg(hdmi, FC_INVIDCONF, m_FC_VBLANK, v_FC_VBLANK(mode->vmode));

	h_act = mode->xres;
	hdmi_writel(hdmi, FC_INHACTIV1, v_FC_HACTIVE1(h_act >> 8));
	hdmi_writel(hdmi, FC_INHACTIV0, (h_act & 0xff));

	v_act = mode->yres;
	hdmi_writel(hdmi, FC_INVACTIV1, v_FC_VACTIVE1(v_act >> 8));
	hdmi_writel(hdmi, FC_INVACTIV0, (v_act & 0xff));

	h_blank = mode->hsync_len + mode->left_margin + mode->right_margin;
	hdmi_writel(hdmi, FC_INHBLANK1, v_FC_HBLANK1(h_blank >> 8));
	hdmi_writel(hdmi, FC_INHBLANK0, (h_blank & 0xff));

	v_blank = mode->vsync_len + mode->upper_margin + mode->lower_margin;
	hdmi_writel(hdmi, FC_INVBLANK, (v_blank & 0xff));

	h_syncdelay = mode->right_margin;
	hdmi_writel(hdmi, FC_HSYNCINDELAY1,
		    v_FC_HSYNCINDEAY1(h_syncdelay >> 8));
	hdmi_writel(hdmi, FC_HSYNCINDELAY0, (h_syncdelay & 0xff));

	v_syncdelay = mode->lower_margin;
	hdmi_writel(hdmi, FC_VSYNCINDELAY, (v_syncdelay & 0xff));

	h_sync = mode->hsync_len;
	hdmi_writel(hdmi, FC_HSYNCINWIDTH1, v_FC_HSYNCWIDTH1(h_sync >> 8));
	hdmi_writel(hdmi, FC_HSYNCINWIDTH0, (h_sync & 0xff));

	v_sync = mode->vsync_len;
	hdmi_writel(hdmi, FC_VSYNCINWIDTH, (v_sync & 0xff));

	/* Set the control period minimum duration
	 * (min. of 12 pixel clock cycles, refer to HDMI 1.4b specification)
	 */
	hdmi_writel(hdmi, FC_CTRLDUR, 12);
	hdmi_writel(hdmi, FC_EXCTRLDUR, 32);
	/* Set PixelRepetition:No pixel repetition */
	hdmi_writel(hdmi, FC_PRCONF, v_FC_PR_FACTOR(vpara->pixel_repet + 1));

	return 0;
}

static int rk3288_hdmi_video_packetizer(struct rockchip_hdmi *hdmi,
					struct hdmi_video_para *vpara)
{
	unsigned char color_depth = 0;
	unsigned char output_select = 0;
	unsigned char remap_size = 0;

	if (vpara->output_color == VIDEO_OUTPUT_RGB444 ||
	    vpara->output_color == VIDEO_OUTPUT_YCBCR444 ||
	    vpara->output_color == VIDEO_OUTPUT_YCBCR420) {
		switch (vpara->color_depth) {
		case HDMI_COLOR_DEPTH_8BIT:
			color_depth = COLOR_DEPTH_24BIT;
			output_select = OUT_FROM_8BIT_BYPASS;
			break;
		case HDMI_COLOR_DEPTH_10BIT:
			color_depth = COLOR_DEPTH_30BIT;
			output_select = OUT_FROM_PIXEL_PACKING;
			break;
		case HDMI_COLOR_DEPTH_12BIT:
			color_depth = COLOR_DEPTH_36BIT;
			output_select = OUT_FROM_PIXEL_PACKING;
			break;
		case HDMI_COLOR_DEPTH_16BIT:
			color_depth = COLOR_DEPTH_48BIT;
			output_select = OUT_FROM_PIXEL_PACKING;
			break;
		default:
			color_depth = COLOR_DEPTH_24BIT;
			output_select = OUT_FROM_8BIT_BYPASS;
			break;
		}

		/* Config Color Depth */
		hdmi_msk_reg(hdmi, VP_PR_CD, m_COLOR_DEPTH,
			     v_COLOR_DEPTH(color_depth));
	} else if (vpara->output_color == VIDEO_OUTPUT_YCBCR422) {
		switch (vpara->color_depth) {
		case HDMI_COLOR_DEPTH_8BIT:
			remap_size = YCC422_16BIT;
			break;
		case HDMI_COLOR_DEPTH_10BIT:
			remap_size = YCC422_20BIT;
			break;
		case HDMI_COLOR_DEPTH_12BIT:
			remap_size = YCC422_24BIT;
			break;
		default:
			remap_size = YCC422_16BIT;
			break;
		}

		output_select = OUT_FROM_YCC422_REMAP;
		/* Config remap size for the different color Depth */
		hdmi_msk_reg(hdmi, VP_REMAP, m_YCC422_SIZE,
			     v_YCC422_SIZE(remap_size));
	} else {
		dev_err(hdmi->dev, "invalid output color type: %d",
			vpara->output_color);
		return -1;
	}

	/* Config pixel repettion */
	hdmi_msk_reg(hdmi, VP_PR_CD, m_DESIRED_PR_FACTOR,
		     v_DESIRED_PR_FACTOR(vpara->pixel_repet));
	if (vpara->pixel_repet > 0)
		hdmi_msk_reg(hdmi, VP_CONF, m_PIXEL_REPET_EN | m_BYPASS_SEL,
			     v_PIXEL_REPET_EN(1) | v_BYPASS_SEL(0));
	else
		hdmi_msk_reg(hdmi, VP_CONF, m_PIXEL_REPET_EN | m_BYPASS_SEL,
			     v_PIXEL_REPET_EN(0) | v_BYPASS_SEL(1));

	/* config output select */
	if (output_select == OUT_FROM_PIXEL_PACKING) {	/* pixel packing */
		hdmi_msk_reg(hdmi, VP_CONF, m_BYPASS_EN | m_PIXEL_PACK_EN |
			     m_YCC422_EN | m_OUTPUT_SEL, v_BYPASS_EN(0) |
			     v_PIXEL_PACK_EN(1) | v_YCC422_EN(0) |
			     v_OUTPUT_SEL(output_select));
	} else if (output_select == OUT_FROM_YCC422_REMAP) {	/* YCC422 */
		hdmi_msk_reg(hdmi, VP_CONF, m_BYPASS_EN | m_PIXEL_PACK_EN |
			     m_YCC422_EN | m_OUTPUT_SEL, v_BYPASS_EN(0) |
			     v_PIXEL_PACK_EN(0) | v_YCC422_EN(1) |
			     v_OUTPUT_SEL(output_select));
	} else if (output_select == OUT_FROM_8BIT_BYPASS ||
		   output_select == 3) {
		/* bypass */
		hdmi_msk_reg(hdmi, VP_CONF, m_BYPASS_EN | m_PIXEL_PACK_EN |
			     m_YCC422_EN | m_OUTPUT_SEL, v_BYPASS_EN(1) |
			     v_PIXEL_PACK_EN(0) | v_YCC422_EN(0) |
			     v_OUTPUT_SEL(output_select));
	}
#if defined(HDMI_VIDEO_STUFFING)
	/* YCC422 and pixel packing stuffing */
	hdmi_msk_reg(hdmi, VP_STUFF, m_PR_STUFFING, v_PR_STUFFING(1));
	hdmi_msk_reg(hdmi, VP_STUFF, m_YCC422_STUFFING | m_PP_STUFFING,
		     v_YCC422_STUFFING(1) | v_PP_STUFFING(1));
#endif

	return 0;
}

static int rk3288_hdmi_video_sampler(struct rockchip_hdmi *hdmi,
				     struct hdmi_video_para *vpara)
{
	int map_code = 0;

	if (vpara->input_color == VIDEO_INPUT_COLOR_RGB ||
	    vpara->input_color == VIDEO_INPUT_COLOR_YCBCR444 ||
	    vpara->input_color == VIDEO_INPUT_COLOR_YCBCR420) {
		switch (vpara->color_depth) {
		case HDMI_COLOR_DEPTH_8BIT:
			map_code = VIDEO_RGB444_8BIT;
			break;
		case HDMI_COLOR_DEPTH_10BIT:
			map_code = VIDEO_RGB444_10BIT;
			break;
		case HDMI_COLOR_DEPTH_12BIT:
			map_code = VIDEO_RGB444_12BIT;
			break;
		case HDMI_COLOR_DEPTH_16BIT:
			map_code = VIDEO_RGB444_16BIT;
			break;
		default:
			map_code = VIDEO_RGB444_8BIT;
			break;
		}
		map_code +=
		    (vpara->input_color == VIDEO_INPUT_COLOR_YCBCR444) ? 8 : 0;
	} else if (vpara->input_color == VIDEO_INPUT_COLOR_YCBCR422) {
		/* YCC422 mapping is discontinued - only map 1 is supported */
		switch (vpara->color_depth) {
		case HDMI_COLOR_DEPTH_8BIT:
			map_code = VIDEO_YCBCR422_8BIT;
			break;
		case HDMI_COLOR_DEPTH_10BIT:
			map_code = VIDEO_YCBCR422_10BIT;
			break;
		case HDMI_COLOR_DEPTH_12BIT:
			map_code = VIDEO_YCBCR422_12BIT;
			break;
		default:
			map_code = VIDEO_YCBCR422_8BIT;
			break;
		}
	} else {
		dev_err(hdmi->dev, "invalid input color type: %d",
			vpara->input_color);
		return -1;
	}

	/* Set Data enable signal from external
	 * and set video sample input mapping
	 */
	hdmi_msk_reg(hdmi, TX_INVID0, m_INTERNAL_DE_GEN | m_VIDEO_MAPPING,
		     v_INTERNAL_DE_GEN(0) | v_VIDEO_MAPPING(map_code));

#if defined(HDMI_VIDEO_STUFFING)
	hdmi_writel(hdmi, TX_GYDATA0, HDMI_TX_REG_CLR);
	hdmi_writel(hdmi, TX_GYDATA1, HDMI_TX_REG_CLR);
	hdmi_msk_reg(hdmi, TX_INSTUFFING, m_GYDATA_STUFF, v_GYDATA_STUFF(1));
	hdmi_writel(hdmi, TX_RCRDATA0, HDMI_TX_REG_CLR);
	hdmi_writel(hdmi, TX_RCRDATA1, HDMI_TX_REG_CLR);
	hdmi_msk_reg(hdmi, TX_INSTUFFING, m_RCRDATA_STUFF, v_RCRDATA_STUFF(1));
	hdmi_writel(hdmi, TX_BCBDATA0, HDMI_TX_REG_CLR);
	hdmi_writel(hdmi, TX_BCBDATA1, HDMI_TX_REG_CLR);
	hdmi_msk_reg(hdmi, TX_INSTUFFING, m_BCBDATA_STUFF, v_BCBDATA_STUFF(1));
#endif

	return 0;
}

static int rk3288_hdmi_write_phy(struct rockchip_hdmi *hdmi,
				 int reg_addr, int val)
{
	int trytime = 2, i = 0, op_status = 0;

	while (trytime--) {
		hdmi_writel(hdmi, PHY_I2CM_ADDRESS, reg_addr);
		hdmi_writel(hdmi, PHY_I2CM_DATAO_1, (val >> 8) & 0xff);
		hdmi_writel(hdmi, PHY_I2CM_DATAO_0, val & 0xff);
		hdmi_writel(hdmi, PHY_I2CM_OPERATION, m_PHY_I2CM_WRITE);

		i = 20;
		while (i--) {
			mdelay(1);
			op_status = hdmi_readl(hdmi, IH_I2CMPHY_STAT0);
			if (op_status)
				hdmi_writel(hdmi, IH_I2CMPHY_STAT0, op_status);

			if (op_status & (m_I2CMPHY_DONE | m_I2CMPHY_ERR))
				break;
			mdelay(4);
		}

		if (op_status & m_I2CMPHY_DONE)
			return 0;
		dev_err(hdmi->dev, "[%s] operation error,trytime=%d\n",
			__func__, trytime);
		msleep(100);
	}

	return -1;
}

static int rk3288_hdmi_config_phy(struct rockchip_hdmi *hdmi,
				  unsigned char pixel_repet,
				  unsigned char color_depth)
{
	int stat = 0, i = 0;
	const struct phy_mpll_config_tab *phy_mpll;

	hdmi_msk_reg(hdmi, PHY_I2CM_DIV, m_PHY_I2CM_FAST_STD,
		     v_PHY_I2CM_FAST_STD(0));

	/* power on PHY */
	hdmi_writel(hdmi, PHY_CONF0, 0x3a);
	/*
	hdmi_msk_reg(hdmi, PHY_CONF0, m_PDDQ_SIG | m_TXPWRON_SIG,
		     v_PDDQ_SIG(1) | v_TXPWRON_SIG(0));
	*/

	/* reset PHY */
	hdmi_writel(hdmi, MC_PHYRSTZ, v_PHY_RSTZ(1));
	mdelay(5);
	hdmi_writel(hdmi, MC_PHYRSTZ, v_PHY_RSTZ(0));

	/* Set slave address as PHY GEN2 address */
	hdmi_writel(hdmi, PHY_I2CM_SLAVE, PHY_GEN2_ADDR);

	/* config the required PHY I2C register */
	phy_mpll = get_phy_mpll_tab(hdmi->drv.pixclock,
				    pixel_repet, color_depth);
	if (phy_mpll) {
		rk3288_hdmi_write_phy(hdmi, PHYTX_OPMODE_PLLCFG,
				    v_PREP_DIV(phy_mpll->prep_div) |
				    v_TMDS_CNTRL(phy_mpll->tmdsmhl_cntrl) |
				    v_OPMODE(phy_mpll->opmode) |
				    v_FBDIV2_CNTRL(phy_mpll->fbdiv2_cntrl) |
				    v_FBDIV1_CNTRL(phy_mpll->fbdiv1_cntrl) |
				    v_REF_CNTRL(phy_mpll->ref_cntrl) |
				    v_MPLL_N_CNTRL(phy_mpll->n_cntrl));
		rk3288_hdmi_write_phy(hdmi, PHYTX_PLLCURRCTRL,
				    v_MPLL_PROP_CNTRL(phy_mpll->prop_cntrl) |
				    v_MPLL_INT_CNTRL(phy_mpll->int_cntrl));
		rk3288_hdmi_write_phy(hdmi, PHYTX_PLLGMPCTRL,
				    v_MPLL_GMP_CNTRL(phy_mpll->gmp_cntrl));
	}
	if (hdmi->drv.pixclock <= 74250000) {
		rk3288_hdmi_write_phy(hdmi, PHYTX_CLKSYMCTRL,
				    v_OVERRIDE(1) | v_SLOPEBOOST(0) |
				    v_TX_SYMON(1) | v_TX_TRAON(0) |
				    v_TX_TRBON(0) | v_CLK_SYMON(1));
		rk3288_hdmi_write_phy(hdmi, PHYTX_TERM_RESIS,
				    v_TX_TERM(R100_OHMS));
	} else if (hdmi->drv.pixclock == 148500000) {
		rk3288_hdmi_write_phy(hdmi, PHYTX_CLKSYMCTRL,
				    v_OVERRIDE(1) | v_SLOPEBOOST(3) |
				    v_TX_SYMON(1) | v_TX_TRAON(0) |
				    v_TX_TRBON(0) | v_CLK_SYMON(1));
		rk3288_hdmi_write_phy(hdmi, PHYTX_TERM_RESIS,
				    v_TX_TERM(R100_OHMS));
	} else if (hdmi->drv.pixclock == 297000000) {
		rk3288_hdmi_write_phy(hdmi, PHYTX_CLKSYMCTRL,
				    v_OVERRIDE(1) | v_SLOPEBOOST(2) |
				    v_TX_SYMON(1) | v_TX_TRAON(0) |
				    v_TX_TRBON(0) | v_CLK_SYMON(1));
		rk3288_hdmi_write_phy(hdmi, PHYTX_TERM_RESIS,
				    v_TX_TERM(R100_OHMS));
	} else if (hdmi->drv.pixclock > 297000000) {
		/* TODO Daisen wait to add and modify */
		rk3288_hdmi_write_phy(hdmi, PHYTX_TERM_RESIS,
				    v_TX_TERM(R13333_OHMS));
	}

	if (hdmi->drv.pixclock < 297000000)
		rk3288_hdmi_write_phy(hdmi, PHYTX_VLEVCTRL,
				    v_SUP_TXLVL(20) | v_SUP_CLKLVL(19));
	else
		rk3288_hdmi_write_phy(hdmi, PHYTX_VLEVCTRL,
				    v_SUP_TXLVL(17) | v_SUP_CLKLVL(16));

	/* power on PHY */
	hdmi_writel(hdmi, PHY_CONF0, 0x6e);
	/*
	hdmi_msk_reg(hdmi, PHY_CONF0,
		     m_PDDQ_SIG | m_TXPWRON_SIG | m_ENHPD_RXSENSE_SIG,
		     v_PDDQ_SIG(0) | v_TXPWRON_SIG(1) | v_ENHPD_RXSENSE_SIG(1));
	 */

	/* check if the PHY PLL is locked */
#define PHY_TIMEOUT	10000
	while (i++ < PHY_TIMEOUT) {
		if ((i % 100) == 0) {
			stat = hdmi_readl(hdmi, PHY_STAT0);
			if (stat & m_PHY_LOCK)
				break;
		}
	}
	if ((stat & m_PHY_LOCK) == 0) {
		stat = hdmi_readl(hdmi, MC_LOCKONCLOCK);
		dev_err(hdmi->dev, "PHY PLL not locked: PCLK_ON=%d,TMDSCLK_ON=%d\n",
			(stat & m_PCLK_ON) >> 6, (stat & m_TMDSCLK_ON) >> 5);
		return -1;
	}

	return 0;
}

static int rk3288_hdmi_config_vsi(struct rockchip_hdmi *hdmi,
				  unsigned char vic_3d,
				  unsigned char format,
				  int auto_send)
{
	int i = 0;
	unsigned char data[3] = { 0 };
	int id = 0x000c03;

	dev_dbg(hdmi->dev, "[%s] vic %d format %d.\n", __func__,
		vic_3d, format);
	hdmi_msk_reg(hdmi, FC_DATAUTO0, m_VSD_AUTO, v_VSD_AUTO(0));
	hdmi_writel(hdmi, FC_VSDIEEEID0, id & 0xff);
	hdmi_writel(hdmi, FC_VSDIEEEID1, (id >> 8) & 0xff);
	hdmi_writel(hdmi, FC_VSDIEEEID2, (id >> 16) & 0xff);

	data[0] = format << 5;	/* PB4 --HDMI_Video_Format */
	switch (format) {
	case HDMI_VIDEO_FORMAT_4K_2K:
		data[1] = vic_3d;	/* PB5--HDMI_VIC */
		data[2] = 0;
		break;
	case HDMI_VIDEO_FORMAT_3D:
		data[1] = vic_3d << 4;	/* PB5--3D_Structure field */
		data[2] = 0;	/* PB6--3D_Ext_Data field */
		break;
	default:
		data[1] = 0;
		data[2] = 0;
		break;
	}

	for (i = 0; i < 3; i++)
		hdmi_writel(hdmi, FC_VSDPAYLOAD0 + i, data[i]);

	if (auto_send) {
		hdmi_msk_reg(hdmi, FC_DATAUTO0, m_VSD_AUTO,
			     v_VSD_AUTO(auto_send));
	} else {
		hdmi_msk_reg(hdmi, FC_DATMAN, m_VSD_MAN, v_VSD_MAN(1));
	}

	return 0;
}

static void rk3288_hdmi_config_avi(struct rockchip_hdmi *hdmi,
				   unsigned char vic,
				   struct hdmi_video_para *vpara)
{
	unsigned char colorimetry, ext_colorimetry, aspect_ratio, y1y0;
	unsigned char rgb_quan_range = AVI_QUANTIZATION_RANGE_DEFAULT;

	/* Set AVI infoFrame Data byte1 */
	if (vpara->output_color == VIDEO_OUTPUT_YCBCR444)
		y1y0 = AVI_COLOR_MODE_YCBCR444;
	else if (vpara->output_color == VIDEO_OUTPUT_YCBCR422)
		y1y0 = AVI_COLOR_MODE_YCBCR422;
	else if (vpara->output_color == VIDEO_OUTPUT_YCBCR420)
		y1y0 = AVI_COLOR_MODE_YCBCR420;
	else
		y1y0 = AVI_COLOR_MODE_RGB;

	hdmi_msk_reg(hdmi, FC_AVICONF0, m_FC_ACTIV_FORMAT | m_FC_RGC_YCC,
		     v_FC_RGC_YCC(y1y0) | v_FC_ACTIV_FORMAT(1));

	/* Set AVI infoFrame Data byte2 */
	switch (vic) {
	case HDMI_720x480I_60HZ_4_3:
	case HDMI_720x576I_50HZ_4_3:
	case HDMI_720x480P_60HZ_4_3:
	case HDMI_720x576p_50HZ_4_3:
		aspect_ratio = AVI_CODED_FRAME_ASPECT_4_3;
		colorimetry = AVI_COLORIMETRY_SMPTE_170M;
		break;
	case HDMI_720x480I_60HZ_16_9:
	case HDMI_720x576I_50HZ_16_9:
	case HDMI_720x480P_60HZ_16_9:
	case HDMI_720x576p_50HZ_16_9:
		aspect_ratio = AVI_CODED_FRAME_ASPECT_16_9;
		colorimetry = AVI_COLORIMETRY_SMPTE_170M;
		break;
	default:
		aspect_ratio = AVI_CODED_FRAME_ASPECT_16_9;
		colorimetry = AVI_COLORIMETRY_ITU709;
	}

	if (vpara->color_depth > HDMI_COLOR_DEPTH_8BIT) {
		colorimetry = AVI_COLORIMETRY_EXTENDED;
		ext_colorimetry = 6;
	} else if (vpara->output_color == VIDEO_OUTPUT_RGB444) {
		colorimetry = AVI_COLORIMETRY_NO_DATA;
		ext_colorimetry = 0;
	}

	hdmi_writel(hdmi, FC_AVICONF1, v_FC_COLORIMETRY(colorimetry) |
		    v_FC_PIC_ASPEC_RATIO(aspect_ratio) |
		    v_FC_ACT_ASPEC_RATIO
		    (ACTIVE_ASPECT_RATE_SAME_AS_CODED_FRAME));

	/* Set AVI infoFrame Data byte3 */
	hdmi_msk_reg(hdmi, FC_AVICONF2, m_FC_EXT_COLORIMETRY |
		     m_FC_QUAN_RANGE, v_FC_EXT_COLORIMETRY(ext_colorimetry) |
		     v_FC_QUAN_RANGE(rgb_quan_range));

	/* Set AVI infoFrame Data byte4 */
	hdmi_writel(hdmi, FC_AVIVID, (vic & 0xff));

	/* Set AVI infoFrame Data byte5 */
	hdmi_msk_reg(hdmi, FC_AVICONF3, m_FC_YQ | m_FC_CN,
		     v_FC_YQ(YQ_LIMITED_RANGE) | v_FC_CN(CN_GRAPHICS));
}

static const char coeff_csc[][24] = {
	/*   G          R           B           Bias    */
	/*   A1    |    A2     |    A3     |    A4    | */
	/*   B1    |    B2     |    B3     |    B4    | */
	/*   C1    |    C2     |    C3     |    C4    | */
	{			/* CSC_RGB_0_255_TO_RGB_16_235_8BIT */
	 0x1b, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20,	/* G */
	 0x00, 0x00, 0x1b, 0x80, 0x00, 0x00, 0x00, 0x20,	/* R */
	 0x00, 0x00, 0x00, 0x00, 0x1b, 0x80, 0x00, 0x20,	/* B */
	 },
	{			/* CSC_RGB_0_255_TO_RGB_16_235_10BIT */
	 0x1b, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,	/* G */
	 0x00, 0x00, 0x1b, 0x80, 0x00, 0x00, 0x00, 0x80,	/* R */
	 0x00, 0x00, 0x00, 0x00, 0x1b, 0x80, 0x00, 0x80,	/* B */
	 },
	{			/* CSC_RGB_0_255_TO_ITU601_16_235_8BIT */
	 0x20, 0x40, 0x10, 0x80, 0x06, 0x40, 0x00, 0x40,	/* Y */
	 0xe8, 0x80, 0x1c, 0x00, 0xfb, 0x80, 0x02, 0x00,	/* Cr */
	 0xed, 0x80, 0xf6, 0x80, 0x1c, 0x00, 0x02, 0x00,	/* Cb */
	 },
	{			/* CSC_RGB_0_255_TO_ITU601_16_235_10BIT */
	 0x20, 0x40, 0x10, 0x80, 0x06, 0x40, 0x01, 0x00,	/* Y */
	 0xe8, 0x80, 0x1c, 0x00, 0xfb, 0x80, 0x08, 0x00,	/* Cr */
	 0xed, 0x80, 0xf6, 0x80, 0x1c, 0x00, 0x08, 0x00,	/* Cb */
	 },
	{			/* CSC_RGB_0_255_TO_ITU709_16_235_8BIT */
	 0x27, 0x40, 0x0b, 0xc0, 0x04, 0x00, 0x00, 0x40,	/* Y */
	 0xe6, 0x80, 0x1c, 0x00, 0xfd, 0x80, 0x02, 0x00,	/* Cr */
	 0xea, 0x40, 0xf9, 0x80, 0x1c, 0x00, 0x02, 0x00,	/* Cb */
	 },
	{			/* CSC_RGB_0_255_TO_ITU709_16_235_10BIT */
	 0x27, 0x40, 0x0b, 0xc0, 0x04, 0x00, 0x01, 0x00,	/* Y */
	 0xe6, 0x80, 0x1c, 0x00, 0xfd, 0x80, 0x08, 0x00,	/* Cr */
	 0xea, 0x40, 0xf9, 0x80, 0x1c, 0x00, 0x08, 0x00,	/* Cb */
	 },
	/* Y             Cr          Cb          Bias */
	{			/* CSC_ITU601_16_235_TO_RGB_0_255_8BIT */
	 0x20, 0x00, 0x69, 0x26, 0x74, 0xfd, 0x01, 0x0e,	/* G */
	 0x20, 0x00, 0x2c, 0xdd, 0x00, 0x00, 0x7e, 0x9a,	/* R */
	 0x20, 0x00, 0x00, 0x00, 0x38, 0xb4, 0x7e, 0x3b,	/* B */
	 },
	{			/* CSC_ITU709_16_235_TO_RGB_0_255_8BIT */
	 0x20, 0x00, 0x71, 0x06, 0x7a, 0x02, 0x00, 0xa7,	/* G */
	 0x20, 0x00, 0x32, 0x64, 0x00, 0x00, 0x7e, 0x6d,	/* R */
	 0x20, 0x00, 0x00, 0x00, 0x3b, 0x61, 0x7e, 0x25,	/* B */
	 },
};

static int rk3288_hdmi_video_csc(struct rockchip_hdmi *hdmi,
				 struct hdmi_video_para *vpara)
{
	int i, mode, interpolation, decimation, csc_scale;
	const char *coeff = NULL;
	unsigned char color_depth = 0;

	if ((vpara->input_color == vpara->output_color) &&
	    (vpara->color_limit_range == 0)) {
		hdmi_msk_reg(hdmi, MC_FLOWCTRL, m_FEED_THROUGH_OFF,
			     v_FEED_THROUGH_OFF(0));
		return 0;
	}

	if (vpara->input_color == VIDEO_INPUT_COLOR_YCBCR422 &&
	    (vpara->output_color == VIDEO_OUTPUT_RGB444 ||
	    vpara->output_color == VIDEO_OUTPUT_YCBCR444)) {
		interpolation = 1;
		hdmi_msk_reg(hdmi, CSC_CFG, m_CSC_INTPMODE,
			     v_CSC_INTPMODE(interpolation));
	}

	if ((vpara->input_color == VIDEO_INPUT_COLOR_RGB ||
	     vpara->input_color == VIDEO_INPUT_COLOR_YCBCR444) &&
	     vpara->output_color == VIDEO_OUTPUT_YCBCR422) {
		decimation = 1;
		hdmi_msk_reg(hdmi, CSC_CFG, m_CSC_DECIMODE,
			     v_CSC_DECIMODE(decimation));
	}

	switch (vpara->vic) {
	case HDMI_720x480I_60HZ_4_3:
	case HDMI_720x576I_50HZ_4_3:
	case HDMI_720x480P_60HZ_4_3:
	case HDMI_720x576p_50HZ_4_3:
	case HDMI_720x480I_60HZ_16_9:
	case HDMI_720x576I_50HZ_16_9:
	case HDMI_720x480P_60HZ_16_9:
	case HDMI_720x576p_50HZ_16_9:
		if (vpara->input_color == VIDEO_INPUT_COLOR_RGB &&
		    vpara->output_color >= VIDEO_OUTPUT_YCBCR444) {
			mode = CSC_RGB_0_255_TO_ITU601_16_235_8BIT;
			csc_scale = 0;
		} else if (vpara->input_color >= VIDEO_OUTPUT_YCBCR444 &&
			   vpara->output_color == VIDEO_OUTPUT_RGB444) {
			mode = CSC_ITU601_16_235_TO_RGB_0_255_8BIT;
			csc_scale = 1;
		}
		break;
	default:
		if (vpara->input_color == VIDEO_INPUT_COLOR_RGB &&
		    vpara->output_color >= VIDEO_OUTPUT_YCBCR444) {
			mode = CSC_RGB_0_255_TO_ITU709_16_235_8BIT;
			csc_scale = 0;
		} else if (vpara->input_color >= VIDEO_OUTPUT_YCBCR444 &&
			   vpara->output_color == VIDEO_OUTPUT_RGB444) {
			mode = CSC_ITU709_16_235_TO_RGB_0_255_8BIT;
			csc_scale = 1;
		}
		break;
	}

	if ((vpara->input_color == VIDEO_INPUT_COLOR_RGB) &&
	    (vpara->output_color == VIDEO_OUTPUT_RGB444) &&
	    (vpara->color_limit_range == 1)) {
		mode = CSC_RGB_0_255_TO_RGB_16_235_8BIT;
		csc_scale = 1;
	}

	switch (vpara->color_depth) {
	case HDMI_COLOR_DEPTH_8BIT:
		color_depth = COLOR_DEPTH_24BIT;
		break;
	case HDMI_COLOR_DEPTH_10BIT:
		color_depth = COLOR_DEPTH_30BIT;
		mode += 1;
		break;
	case HDMI_COLOR_DEPTH_12BIT:
		color_depth = COLOR_DEPTH_36BIT;
		mode += 2;
		break;
	case HDMI_COLOR_DEPTH_16BIT:
		color_depth = COLOR_DEPTH_48BIT;
		mode += 3;
		break;
	default:
		color_depth = COLOR_DEPTH_24BIT;
		break;
	}

	coeff = coeff_csc[mode];
	for (i = 0; i < 24; i++)
		hdmi_writel(hdmi, CSC_COEF_A1_MSB + i, coeff[i]);
	hdmi_msk_reg(hdmi, CSC_SCALE, m_CSC_SCALE, v_CSC_SCALE(csc_scale));
	/* config CSC_COLOR_DEPTH */
	hdmi_msk_reg(hdmi, CSC_SCALE, m_CSC_COLOR_DEPTH,
		     v_CSC_COLOR_DEPTH(color_depth));

	/* enable CSC */
	hdmi_msk_reg(hdmi, MC_FLOWCTRL, m_FEED_THROUGH_OFF,
		     v_FEED_THROUGH_OFF(1));

	return 0;
}

int rockchip_hdmi_hw_config_video(struct rockchip_hdmi *hdmi,
				  struct hdmi_video_para *vpara)
{
	if (rk3288_hdmi_video_force_output(hdmi, 1) < 0)
		return -1;
	if (rk3288_hdmi_video_frame_composer(hdmi, vpara) < 0)
		return -1;
	if (rk3288_hdmi_video_packetizer(hdmi, vpara) < 0)
		return -1;
	if (rk3288_hdmi_video_csc(hdmi, vpara) < 0)
		return -1;
	if (rk3288_hdmi_video_sampler(hdmi, vpara) < 0)
		return -1;

	if (vpara->output_mode == OUTPUT_HDMI) {
		rk3288_hdmi_config_avi(hdmi, vpara->vic, vpara);
		dev_dbg(hdmi->dev, "[%s] sucess output HDMI.\n", __func__);

		if (vpara->format_3d != 0)
			rk3288_hdmi_config_vsi(hdmi, vpara->format_3d,
					     HDMI_VIDEO_FORMAT_3D, 1);
#ifndef HDMI_VERSION_2
		else if ((vpara->vic > 92 && vpara->vic < 96) ||
			 (vpara->vic == 98)) {
			vpara->vic = (vpara->vic == 98) ? 4 : (96 - vpara->vic);
			rk3288_hdmi_config_vsi(hdmi, vpara->vic,
					     HDMI_VIDEO_FORMAT_4K_2K, 1);
		}
#endif
		else
			rk3288_hdmi_config_vsi(hdmi, vpara->vic,
					     HDMI_VIDEO_FORMAT_NORMAL, 1);
	} else {
		dev_dbg(hdmi->dev, "[%s] sucess output DVI.\n", __func__);
	}

	rk3288_hdmi_set_pwr_mode(hdmi, NORMAL);
	rk3288_hdmi_config_phy(hdmi, vpara->pixel_repet, vpara->color_depth);

	return 0;
}

static void rk3288_hdmi_config_aai(struct rockchip_hdmi *hdmi,
				   struct hdmi_audio *audio)
{
	/* Refer to CEA861-E Audio infoFrame */
	/* Set both Audio Channel Count and
	 * Audio Coding Type Refer to Stream Head for HDMI
	 */
	hdmi_msk_reg(hdmi, FC_AUDICONF0, m_FC_CHN_CNT | m_FC_CODING_TYEP,
		     v_FC_CHN_CNT(0) | v_FC_CODING_TYEP(0));

	/* Set both Audio Sample Size and
	 * Sample Frequency Refer to Stream Head for HDMI
	 */
	hdmi_msk_reg(hdmi, FC_AUDICONF1,
		     m_FC_SAMPLE_SIZE | m_FC_SAMPLE_FREQ,
		     v_FC_SAMPLE_SIZE(0) | v_FC_SAMPLE_FREQ(0));

	/* Set Channel Allocation */
	hdmi_writel(hdmi, FC_AUDICONF2, 0x00);

	/* Set LFEPBL DOWN-MIX INH and LSV */
	hdmi_writel(hdmi, FC_AUDICONF3, 0x00);
}

int rockchip_hdmi_hw_config_audio(struct rockchip_hdmi *hdmi,
				  struct hdmi_audio *audio)
{
	int word_length = 0, channel = 0, mclk_fs;
	unsigned int N = 0, CTS = 0;
	unsigned char layout_value = 0;

	if (audio->channel < 3)
		channel = I2S_CHANNEL_1_2;
	else if (audio->channel < 5)
		channel = I2S_CHANNEL_3_4;
	else if (audio->channel < 7)
		channel = I2S_CHANNEL_5_6;
	else
		channel = I2S_CHANNEL_7_8;

	switch (audio->rate) {
	case HDMI_AUDIO_FS_32000:
		mclk_fs = FS_256;
		if (hdmi->drv.pixclock >= 594000000)
			N = N_32K_HIGHCLK;
		else if (hdmi->drv.pixclock == 297000000)
			N = N_32K_MIDCLK;
		else
			N = N_32K_LOWCLK;

		/* div a num to avoid the value is exceed 2^32(int) */
		CTS = CALC_CTS(N, hdmi->drv.tmdsclk / 1000, 32);
		break;
	case HDMI_AUDIO_FS_44100:
		mclk_fs = FS_256;
		if (hdmi->drv.pixclock >= 594000000)
			N = N_441K_HIGHCLK;
		else if (hdmi->drv.pixclock == 297000000)
			N = N_441K_MIDCLK;
		else
			N = N_441K_LOWCLK;

		CTS = CALC_CTS(N, hdmi->drv.tmdsclk / 100, 441);
		break;
	case HDMI_AUDIO_FS_48000:
		mclk_fs = FS_256;
		if (hdmi->drv.pixclock >= 594000000)	/* FS_153.6 */
			N = N_48K_HIGHCLK;
		else if (hdmi->drv.pixclock == 297000000)
			N = N_48K_MIDCLK;
		else
			N = N_48K_LOWCLK;

		CTS = CALC_CTS(N, hdmi->drv.tmdsclk / 1000, 48);
		break;
	case HDMI_AUDIO_FS_88200:
		mclk_fs = FS_256;
		if (hdmi->drv.pixclock >= 594000000)
			N = N_882K_HIGHCLK;
		else if (hdmi->drv.pixclock == 297000000)
			N = N_882K_MIDCLK;
		else
			N = N_882K_LOWCLK;

		CTS = CALC_CTS(N, hdmi->drv.tmdsclk / 100, 882);
		break;
	case HDMI_AUDIO_FS_96000:
		mclk_fs = FS_256;
		if (hdmi->drv.pixclock >= 594000000)	/* FS_153.6 */
			N = N_96K_HIGHCLK;
		else if (hdmi->drv.pixclock == 297000000)
			N = N_96K_MIDCLK;
		else
			N = N_96K_LOWCLK;

		CTS = CALC_CTS(N, hdmi->drv.tmdsclk / 1000, 96);
		break;
	case HDMI_AUDIO_FS_176400:
		mclk_fs = FS_256;
		if (hdmi->drv.pixclock >= 594000000)
			N = N_1764K_HIGHCLK;
		else if (hdmi->drv.pixclock == 297000000)
			N = N_1764K_MIDCLK;
		else
			N = N_1764K_LOWCLK;

		CTS = CALC_CTS(N, hdmi->drv.tmdsclk / 100, 1764);
		break;
	case HDMI_AUDIO_FS_192000:
		mclk_fs = FS_256;
		if (hdmi->drv.pixclock >= 594000000)	/* FS_153.6 */
			N = N_192K_HIGHCLK;
		else if (hdmi->drv.pixclock == 297000000)
			N = N_192K_MIDCLK;
		else
			N = N_192K_LOWCLK;

		CTS = CALC_CTS(N, hdmi->drv.tmdsclk / 1000, 192);
		break;
	default:
		dev_err(hdmi->dev, "[%s] not support such sample rate %d\n",
			__func__, audio->rate);
		return -ENOENT;
	}

	switch (audio->word_length) {
	case HDMI_AUDIO_WORD_LENGTH_16bit:
		word_length = I2S_16BIT_SAMPLE;
		break;
	case HDMI_AUDIO_WORD_LENGTH_20bit:
		word_length = I2S_20BIT_SAMPLE;
		break;
	case HDMI_AUDIO_WORD_LENGTH_24bit:
		word_length = I2S_24BIT_SAMPLE;
		break;
	default:
		word_length = I2S_16BIT_SAMPLE;
	}

	dev_dbg(hdmi->dev, "rate = %d, tmdsclk = %d, N = %d, CTS = %d\n",
		audio->rate, hdmi->drv.tmdsclk, N, CTS);
	/* more than 2 channels => layout 1 else layout 0
	 * TODO Daisen wait to modify
	 */
	layout_value = (audio->channel > 2) ? 1 : 0;
	hdmi_msk_reg(hdmi, FC_AUDSCONF, m_AUD_PACK_LAYOUT,
		     v_AUD_PACK_LAYOUT(layout_value));

	if (hdmi->drv.audio.type == INPUT_SPDIF) {
		hdmi_msk_reg(hdmi, AUD_CONF0, m_I2S_SEL,
			     v_I2S_SEL(AUDIO_SPDIF_GPA));
		hdmi_msk_reg(hdmi, AUD_SPDIF1, m_SET_NLPCM | m_SPDIF_WIDTH,
			     v_SET_NLPCM(PCM_LINEAR) |
			     v_SPDIF_WIDTH(word_length));
		/* Mask fifo empty and full int and reset fifo */
		hdmi_msk_reg(hdmi, AUD_SPDIFINT,
			     m_FIFO_EMPTY_MASK | m_FIFO_FULL_MASK,
			     v_FIFO_EMPTY_MASK(1) | v_FIFO_FULL_MASK(1));
		hdmi_msk_reg(hdmi, AUD_SPDIF0, m_SW_SAUD_FIFO_RST,
			     v_SW_SAUD_FIFO_RST(1));
	} else {
		hdmi_msk_reg(hdmi, AUD_CONF0, m_I2S_SEL | m_I2S_IN_EN,
			     v_I2S_SEL(AUDIO_I2S) | v_I2S_IN_EN(channel));
		hdmi_writel(hdmi, AUD_CONF1,
			    v_I2S_MODE(I2S_STANDARD_MODE) |
			    v_I2S_WIDTH(word_length));
		/* Mask fifo empty and full int and reset fifo */
		hdmi_msk_reg(hdmi, AUD_INT,
			     m_FIFO_EMPTY_MASK | m_FIFO_FULL_MASK,
			     v_FIFO_EMPTY_MASK(1) | v_FIFO_FULL_MASK(1));
		hdmi_msk_reg(hdmi, AUD_CONF0, m_SW_AUD_FIFO_RST,
			     v_SW_AUD_FIFO_RST(1));
	}

	hdmi_msk_reg(hdmi, AUD_INPUTCLKFS, m_LFS_FACTOR, v_LFS_FACTOR(mclk_fs));

	/* Set N value */
	hdmi_msk_reg(hdmi, AUD_N3, m_AUD_N3, v_AUD_N3(N >> 16));
	hdmi_writel(hdmi, AUD_N2, (N >> 8) & 0xff);
	hdmi_writel(hdmi, AUD_N1, N & 0xff);
	/* Set CTS by manual */
	hdmi_msk_reg(hdmi, AUD_CTS3, m_N_SHIFT | m_CTS_MANUAL | m_AUD_CTS3,
		     v_N_SHIFT(N_SHIFT_1) | v_CTS_MANUAL(1) | v_AUD_CTS3(CTS >>
									 16));
	hdmi_writel(hdmi, AUD_CTS2, (CTS >> 8) & 0xff);
	hdmi_writel(hdmi, AUD_CTS1, CTS & 0xff);

	hdmi_msk_reg(hdmi, MC_CLKDIS, m_AUDCLK_DISABLE, v_AUDCLK_DISABLE(0));
	rk3288_hdmi_config_aai(hdmi, audio);

	return 0;
}

void rockchip_hdmi_hw_control_output(struct rockchip_hdmi *hdmi, int enable)
{
	if (enable == 0) {
		rk3288_hdmi_av_mute(hdmi, 1);
		rk3288_hdmi_set_pwr_mode(hdmi, LOWER_PWR);
	} else {
		if (hdmi->drv.pwr_mode == LOWER_PWR)
			rk3288_hdmi_set_pwr_mode(hdmi, NORMAL);

		/* disable blue screen transmission
		 * after turning on all necessary blocks
		 */
		rk3288_hdmi_video_force_output(hdmi, 0);
		rk3288_hdmi_av_mute(hdmi, 0);
	}
}

int rk3288_hdmi_insert(struct rockchip_hdmi *hdmi)
{
	/* report HPD state to HDCP (after configuration) */
	hdmi_msk_reg(hdmi, A_HDCPCFG0, m_RX_DETECT, v_RX_DETECT(1));

	return 0;
}

int rk3288_hdmi_removed(struct rockchip_hdmi *hdmi)
{
	rockchip_hdmi_hw_control_output(hdmi, 0);
	dev_info(hdmi->dev, "Removed.\n");

	return 0;
}
