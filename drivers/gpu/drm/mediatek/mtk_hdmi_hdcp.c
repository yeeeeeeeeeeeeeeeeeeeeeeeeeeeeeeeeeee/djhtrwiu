/*
 * Copyright (c) 2014 MediaTek Inc.
 * Author: Jie Qiu <jie.qiu@mediatek.com>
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
#include <linux/slab.h>
#include <linux/kernel.h>
#include <linux/delay.h>
#include <linux/mutex.h>
#include <linux/device.h>
#include <linux/atomic.h>
#include <linux/hdmi-not.h>
#include <linux/arm-smccc.h>
#include <linux/io.h>
#include <linux/kthread.h>
#include <drm/drmP.h>
#include <drm/drm_crtc.h>
#include <drm/drm_mode.h>
#include "mtk_hdmi_regs.h"
#include <mtk_hdmi_hdcp.h>

enum hdcp_state {
	HDCP_STA_INIT_AUTH,
	HDCP_STA_CMP_R0,
	HDCP_STA_CMP_RI,
	HDCP_STA_READ_KSV_LIST,
	HDCP_STA_CMP_V,
};

#define HDCP_KEY_SIZE	664
#define HDCP_AN_SIZE	8
#define HDCP_KEY_KSV_SIZE 5
#define HDCP_RI_SIZE 2

#define HDCP_PORT	0x74

#define BKSV_REG 0x00
#define RI_REG	0x08
#define AKSV_REG 0x10
#define AN_REG	0x18
#define REPEATER_V_REG 0x20

#define BCAPS	0x40
#define BCAPS_ADDR_RDY BIT(5)
#define BCAPS_RPTR BIT(6)

#define DEV_CNT 0x41
#define MAX_DEV_EXCEEDE BIT(7)

#define BSTATUS 0x42
#define MAX_CASCADE_EXCEEDED BIT(3)

#define KSV_FIFO_REG 0x43

#define MAX_RI_CMP_CNT 3
#define MAX_KSV_LIST_CHECK_CNT 56

struct mtk_hdcp {
	atomic_t enable;
	struct mutex lock;
	enum hdcp_state stat;
	u8 ri_cmp_cnt;
	u8 k_list_check_cnt;
	bool rx_repeater;
	wait_queue_head_t wq;
	struct task_struct *thread;
	u8 key[HDCP_KEY_SIZE];
	struct mtk_hdmi *hdmi;
};

static inline struct mtk_hdcp *hdmi_to_hdcp(struct mtk_hdmi *hdmi)
{
	return (struct mtk_hdcp *)hdmi->hdcp;
}

static u32 hdmi_read(struct mtk_hdmi *hdmi, u32 offset)
{
	return readl(hdmi->regs + offset);
}

static void hdmi_read_data(struct mtk_hdmi *hdmi, u32 offset, u8 *buf, u8 size)
{
	int i = 0;

	for (i = 0; i < size; i++)
		*(buf + i) = hdmi_read(hdmi, offset + i * 4);
}

static void hdmi_write(struct mtk_hdmi *hdmi, u32 offset, u32 val)
{
	writel(val, hdmi->regs + offset);
}

static void hdmi_write_data(struct mtk_hdmi *hdmi, u32 offset, u8 *buf, u8 size)
{
	int i = 0;

	for (i = 0; i < size; i++)
		hdmi_write(hdmi, offset + i * 4, *(buf + i));
}

static void hdmi_mask(struct mtk_hdmi *hdmi, u32 offset, u32 val, u32 mask)
{
	u32 tmp = hdmi_read(hdmi, offset) & ~mask;

	tmp |= (val & mask);
	hdmi_write(hdmi, offset, tmp);
}

static bool ri_ready(struct mtk_hdmi *hdmi)
{
	u32 hdcp_sta;

	hdcp_sta = hdmi_read(hdmi, GRL_HDCP_STA);
	return (hdcp_sta & HDCP_STA_RI_RDY) == HDCP_STA_RI_RDY;
}

static int ddc_read(struct mtk_hdmi *hdmi, u16 addr,
		    u8 offset, u8 *data, u16 len)
{
	int ret;
	int retry = 5;

	struct i2c_msg msgs[] = {
		{
		 .addr = addr >> 1,
		 .flags = 0,
		 .len = 1,
		 .buf = &offset,
		 }, {
		     .addr = addr >> 1,
		     .flags = I2C_M_RD,
		     .len = len,
		     .buf = data,
		     }
	};

retry:
	ret = i2c_transfer(hdmi->ddc_adpt, msgs, 2);

	retry--;
	if (ret == 2)
		ret = 0;
	else if (retry > 0)
		goto retry;
	else
		ret = -EIO;
	return ret;
}

#define HDCP_DDC_WRITE_MAX_BYTE_NUM 32

static int ddc_write(struct mtk_hdmi *hdmi, u16 addr,
		     u8 offset, u8 *data, u16 data_len)
{
	int rc;
	int retry = 10;
	u8 buf[HDCP_DDC_WRITE_MAX_BYTE_NUM];
	struct i2c_msg msgs[] = {
		{
		 .addr = addr >> 1,
		 .flags = 0,
		 .len = 1,
		 }
	};

	if (data_len > (HDCP_DDC_WRITE_MAX_BYTE_NUM - 1)) {
		dev_err(hdmi->dev, "%s: write size too big\n", __func__);
		return -ERANGE;
	}

	buf[0] = offset;
	memcpy(&buf[1], data, data_len);
	msgs[0].buf = buf;
	msgs[0].len = data_len + 1;

retry:
	rc = i2c_transfer(hdmi->ddc_adpt, msgs, 1);

	retry--;
	if (rc == 1)
		rc = 0;
	else if (retry > 0)
		goto retry;
	else
		rc = -EIO;

	return rc;
}

static bool ri_equal(struct mtk_hdmi *hdmi)
{
	u8 ri_a[HDCP_RI_SIZE];
	u8 ri_b[HDCP_RI_SIZE];

	hdmi_read_data(hdmi, GRL_HDCP_RI_0, ri_a, sizeof(ri_a));
	ddc_read(hdmi, HDCP_PORT, RI_REG, ri_b, sizeof(ri_b));

	return memcmp(ri_a, ri_b, sizeof(ri_a)) ? false : true;
}

static void hdcp_modify_stat(struct mtk_hdcp *hdcp, enum hdcp_state new_stat)
{
	mutex_lock(&hdcp->lock);
	hdcp->stat = new_stat;
	mutex_unlock(&hdcp->lock);
}

static int hdmi_set_hdcp_drm_property(struct mtk_hdmi *hdmi, uint64_t val)
{
	struct drm_connector *connector = &hdmi->conn;
	struct drm_mode_config *mc = &connector->dev->mode_config;
	uint64_t old_val;
	int ret;

	WARN_ON(!mutex_is_locked(&mc->mutex));

	ret = drm_object_property_get_value(&connector->base,
						 mc->content_protection_property, &old_val);
	if (ret) {
		dev_err(hdmi->dev, "get content property value error!\n");
		return ret;
	}

	if (old_val == val)
		return 0;

	return drm_object_property_set_value(&connector->base,
					     mc->content_protection_property,
					     val);
}

static int hdcp_work(void *arg)
{
	struct mtk_hdcp *hdcp = (struct mtk_hdcp *)arg;
	struct mtk_hdmi *hdmi = (struct mtk_hdmi *)hdcp->hdmi;

	while (!kthread_should_stop()) {
		wait_event_interruptible(hdcp->wq, atomic_read(&hdcp->enable));
		switch (hdcp->stat) {
		case HDCP_STA_INIT_AUTH:
			{
				u8 bcaps;
				int i;
				u8 an[HDCP_AN_SIZE];
				u8 bksv[HDCP_KEY_KSV_SIZE];
				struct arm_smccc_res res;

				hdmi_write(hdmi, GRL_HDCP_CTL, HDCP_CTL_CP_RSTB);
				mdelay(2);
				hdmi_write(hdmi, GRL_HDCP_CTL, 0);
				hdmi_mask(hdmi, GRL_CFG1, 0, CFG1_HDCP_CTL0_ZERO);
				hdmi_mask(hdmi, GRL_CFG1, CFG1_HDCP_DBG, CFG1_HDCP_DBG);
				hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_HK, HDCP_CTL_HK);
				hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_EN, HDCP_CTL_EN);

				ddc_read(hdmi, HDCP_PORT, BCAPS, &bcaps, 1);
				hdcp->rx_repeater = bcaps & BCAPS_RPTR ? true : false;
				hdmi_mask(hdmi, GRL_HDCP_CTL,
					  hdcp->rx_repeater ? HDCP_CTL_RX_RPTR : 0,
					  HDCP_CTL_RX_RPTR);

				hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_AN, HDCP_CTL_AN);
				hdmi_read_data(hdmi, GRL_WR_ANO, an, sizeof(an));
				ddc_write(hdmi, HDCP_PORT, AN_REG, an, sizeof(an));

				ddc_write(hdmi, HDCP_PORT, AKSV_REG,
					  &hdcp->key[16], HDCP_KEY_KSV_SIZE);
				ddc_read(hdmi, HDCP_PORT, BKSV_REG, bksv, sizeof(bksv));
				hdmi_write_data(hdmi, GRL_WR_BKSV0, bksv, sizeof(bksv));
				arm_smccc_smc(MTK_SIP_SET_HDCP_KEY, virt_to_phys(hdcp->key), 0,
					      0, 0, 0, 0, 0, &res);
				for (i = 0; i < 40; i++) {
					arm_smccc_smc(MTK_SIP_SET_HDCP_KEY_NUM, i, 0,
						      0, 0, 0, 0, 0, &res);
					hdmi_mask(hdmi, GRL_CFG4, 0, CFG4_AES_KEY_LOAD);
					udelay(255);
					hdmi_mask(hdmi, GRL_CFG3, i,
						  CFG3_AES_KEY_INDEX_MASK |
						  CFG3_KSV_LOAD_START);
					hdmi_mask(hdmi, GRL_CFG4, CFG4_AES_KEY_LOAD,
						  CFG4_AES_KEY_LOAD);
					udelay(255);
					hdmi_mask(hdmi, GRL_CFG4, 0, CFG4_AES_KEY_LOAD);
				}
				hdcp_modify_stat(hdcp, HDCP_STA_CMP_R0);
			}
			break;
		case HDCP_STA_CMP_R0:
			{
				bool equal;

				if (!ri_ready(hdmi)) {
					dev_dbg(hdmi->dev, "r0 not ready\n");
					hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
					break;
				}

				equal = ri_equal(hdmi);
				if (!equal && hdcp->ri_cmp_cnt >= MAX_RI_CMP_CNT) {
					dev_err(hdmi->dev, "r0 not equal\n");
					hdcp->ri_cmp_cnt = 0;
					hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
					break;
				}

				if (!equal) {
					dev_dbg(hdmi->dev, "r0 not equal\n");
					hdcp->ri_cmp_cnt++;
					break;
				}

				hdmi_mask(hdmi, GRL_CFG1, 0, CFG1_HDCP_DBG);
				hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_ENC_EN,
					  HDCP_CTL_ENC_EN);
				hdmi_mask(hdmi, GRL_CFG1, CFG1_HDCP_CTL0_ZERO,
					  CFG1_HDCP_CTL0_ZERO);
				hdcp->ri_cmp_cnt = 0;
				if (hdcp->rx_repeater)
					hdcp_modify_stat(hdcp, HDCP_STA_READ_KSV_LIST);
				else
					hdcp_modify_stat(hdcp, HDCP_STA_CMP_RI);
			}
			break;

		case HDCP_STA_CMP_RI:
			{
				bool equal;

				if (!ri_ready(hdmi)) {
					dev_dbg(hdmi->dev, "ri not ready\n");
					break;
				}

				equal = ri_equal(hdmi);
				if (!equal && hdcp->ri_cmp_cnt >= MAX_RI_CMP_CNT) {
					dev_err(hdmi->dev, "ri not equal\n");
					hdcp->ri_cmp_cnt = 0;
					hdmi_set_hdcp_drm_property(hdmi, DRM_MODE_CONTENT_PROTECTION_UNDESIRED);
					hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
				}

				if (!equal) {
					dev_dbg(hdmi->dev, "ri not equal\n");
					hdcp->ri_cmp_cnt++;
					break;
				}

				hdcp->ri_cmp_cnt = 0;
				hdmi_set_hdcp_drm_property(hdmi, DRM_MODE_CONTENT_PROTECTION_ENABLED);
			}
			break;

		case HDCP_STA_READ_KSV_LIST:
			{
				u8 bcaps;
				u8 bstat;
				u8 dev_cnt;
				u8 sha_buf[20];
				u8 *ksv_list = NULL;
				int i;

				ddc_read(hdmi, HDCP_PORT, BCAPS,
					 &bcaps, sizeof(bcaps));

				if (!(bcaps & BCAPS_ADDR_RDY) &&
				    hdcp->k_list_check_cnt >= MAX_KSV_LIST_CHECK_CNT) {
					dev_err(hdmi->dev, "ksv list not ready\n");
					hdcp->k_list_check_cnt = 0;
					hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
					break;
				}

				if (!(bcaps & BCAPS_ADDR_RDY)) {
					dev_dbg(hdmi->dev, "ksv list not ready\n");
					hdcp->k_list_check_cnt++;
					break;
				}

				dev_dbg(hdmi->dev, "ksv list ready\n");
				hdcp->k_list_check_cnt = 0;

				ddc_read(hdmi, HDCP_PORT, BSTATUS,
					 &bstat, sizeof(bstat));
				if (bstat & MAX_CASCADE_EXCEEDED) {
					dev_err(hdmi->dev, "MAX_CASCADE_EXCEEDED\n");
					hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
					break;
				}

				ddc_read(hdmi, HDCP_PORT, DEV_CNT,
					 &dev_cnt, sizeof(dev_cnt));
				if (dev_cnt & MAX_DEV_EXCEEDE) {
					dev_err(hdmi->dev, "MAX_DEV_EXCEEDE\n");
					hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
					break;
				}

				if (dev_cnt != 0) {
					ksv_list = kzalloc(dev_cnt * HDCP_KEY_KSV_SIZE,
							   GFP_KERNEL);
					if (!ksv_list)
						break;

					ddc_read(hdmi, HDCP_PORT, KSV_FIFO_REG,
					 ksv_list, dev_cnt * HDCP_KEY_KSV_SIZE);
				}

				memset(sha_buf, 0, sizeof(sha_buf));
				ddc_read(hdmi, HDCP_PORT,
					 REPEATER_V_REG, sha_buf,
					      sizeof(sha_buf));

				for (i = 0; i < dev_cnt * HDCP_KEY_KSV_SIZE; i++)
					hdmi_write(hdmi, GRL_KSVLIST,
						   *(ksv_list + i));
				hdmi_write(hdmi, GRL_KSVLIST, dev_cnt);
				hdmi_write(hdmi, GRL_KSVLIST, bstat);
				for (i = 0; i < sizeof(sha_buf); i++)
					hdmi_write(hdmi, GRL_REPEATER_HASH + i * 4,
						   *(sha_buf + i));
				hdmi_mask(hdmi, GRL_HDCP_CTL, HDCP_CTL_SHA_EN,
					  HDCP_CTL_SHA_EN);

				if (!ksv_list)
					kfree(ksv_list);

				hdcp_modify_stat(hdcp, HDCP_STA_CMP_V);
			}
			break;

		case HDCP_STA_CMP_V:
			{
				u32 hdcp_sta;

				hdcp_sta = hdmi_read(hdmi, GRL_HDCP_STA);
				if ((hdcp_sta & HDCP_STA_V_RDY) &&
				    (hdcp_sta & HDCP_STA_V_MATCH))
					hdcp_modify_stat(hdcp, HDCP_STA_CMP_RI);
				else
					hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
			}
			break;

		default:
			break;
		}

		if (hdcp->stat == HDCP_STA_CMP_V)
			msleep(500);
		else
			msleep(200);
	}

	return 0;
}

static int hdmi_hpd_event(struct notifier_block *nb,
			  unsigned long action, void *data)
{
	/*
	struct hdmi_event_base *base = (struct hdmi_event_base *)data;
	struct device *hdmi_dev = base->source;
	struct mtk_hdcp *hdcp;
	struct mtk_hdmi *hdmi;

	hdmi = dev_get_drvdata(hdmi_dev);
	hdcp = (struct mtk_hdcp *)hdmi->hdcp;

	if (action == HDMI_CONNECTED)
		hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
	*/

	return 0;
}

static struct notifier_block hdmi_notifier = {
	.notifier_call = hdmi_hpd_event,
};

static ssize_t hdcp_key_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct mtk_hdmi *hdmi = dev_get_drvdata(dev);
	struct mtk_hdcp *hdcp;

	hdcp = hdmi_to_hdcp(hdmi);

	mutex_lock(&hdcp->lock);
	if(hex2bin(hdcp->key, buf, sizeof(hdcp->key))) {
		dev_err(hdmi->dev, "set hdcp key error!\n");
		mutex_unlock(&hdcp->lock);
		return -EINVAL;
	}
	mutex_unlock(&hdcp->lock);
	return count;
}

static DEVICE_ATTR(hdcp_key, S_IWUSR, NULL, hdcp_key_store);

int mtk_hdmi_hdcp_enable(struct mtk_hdmi *hdmi)
{
	struct mtk_hdcp *hdcp;

	hdcp = hdmi_to_hdcp(hdmi);
	hdcp_modify_stat(hdcp, HDCP_STA_INIT_AUTH);
	atomic_set(&hdcp->enable, true);
	wake_up_interruptible(&hdcp->wq);
	return 0;
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_enable);

int mtk_hdmi_hdcp_enable_conn(struct drm_connector *conn)
{
	struct mtk_hdmi *hdmi = hdmi_ctx_from_conn(conn);

	return mtk_hdmi_hdcp_enable(hdmi);
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_enable_conn);

int mtk_hdmi_hdcp_disable(struct mtk_hdmi *hdmi)
{
	struct mtk_hdcp *hdcp;

	hdcp = hdmi_to_hdcp(hdmi);
	atomic_set(&hdcp->enable, false);
	return 0;
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_disable);

int mtk_hdmi_hdcp_init(struct mtk_hdmi *hdmi)
{
	struct mtk_hdcp *hdcp;
	int ret;

	hdcp = devm_kzalloc(hdmi->dev, sizeof(*hdcp), GFP_KERNEL);
	if (!hdcp)
		return -ENOMEM;

	hdcp->hdmi = hdmi;
	hdmi->hdcp = (unsigned long)hdcp;
	init_waitqueue_head(&hdcp->wq);
	mutex_init(&hdcp->lock);
	atomic_set(&hdcp->enable, false);

	ret = device_create_file(hdmi->dev, &dev_attr_hdcp_key);
	if (ret) {
		dev_err(hdmi->dev, "create hdcp key attribute failed\n");
		goto attr_err;
	}

	ret = hdmi_register_notifier(&hdmi_notifier);
	if (ret) {
		dev_err(hdmi->dev, "register hdcp notifier failed\n");
		goto notifier_err;
	}

	hdcp->thread = kthread_run(hdcp_work, hdcp, "hdcp");
	if (IS_ERR(hdcp->thread)) {
		dev_err(hdmi->dev, "create hdcp thread failed!\n");
		ret = PTR_ERR(hdcp->thread);
		goto thread_err;
	}

	return 0;

thread_err:
	hdmi_unregister_notifier(&hdmi_notifier);
notifier_err:
	device_remove_file(hdmi->dev, &dev_attr_hdcp_key);
attr_err:
	return ret;
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_init);

void mtk_hdmi_hdcp_exit(struct mtk_hdmi *hdmi)
{
	struct mtk_hdcp *hdcp = hdmi_to_hdcp(hdmi);

	kthread_stop(hdcp->thread);
	hdmi_unregister_notifier(&hdmi_notifier);
	device_remove_file(hdmi->dev, &dev_attr_hdcp_key);
}
EXPORT_SYMBOL(mtk_hdmi_hdcp_exit);
