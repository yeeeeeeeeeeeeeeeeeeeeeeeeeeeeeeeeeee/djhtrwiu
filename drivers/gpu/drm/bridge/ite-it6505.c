// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018, The Linux Foundation. All rights reserved.
 */
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/i2c.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_gpio.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include <linux/regmap.h>
#include <linux/types.h>
#include <linux/gpio/consumer.h>
#include <linux/regulator/consumer.h>
#include <linux/mfd/cros_ec.h>
#include <linux/mfd/cros_ec_commands.h>
#include <linux/spi/spi.h>
#include <drm/drmP.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_crtc.h>
#include <drm/drm_crtc_helper.h>
#include <drm/drm_dp_helper.h>
#include <drm/drm_edid.h>

#define ENAUD 1
#define AUDSEL I2S
#define AUDTYPE LPCM
#define AUDFS AUD48K
#define AUDCH 2

#define I2SINPUTFMT 1 // 0: Standard I2S;   1: 32bit I2S
#define I2SJUSTIFIED 0 // 0: Left-justified; 1: Right-justified
#define I2SDATADELAY 0 //0: Data delay 1T correspond to WS,  1: No data delay correspond to WS
#define I2SWSCHANNEL 0 //  0:  is left channel  1: is right channel
#define I2SDATASEQ 0 //0: MSB shift first, 1: LSB shift first
#define AUDWORDLENGTH AUD24BIT	//Audio Sample Word Length:AUD16BIT,AUD18BIT,AUD20BIT,AUD24BIT

#define LANESWAP 0
#define LANE 4
#define _HBR 1
#define ENHFRAME 1
#define ENSSC 1

#define FLAGTRAINDOWN 100
#define TRAINFAILCNT 5
#define AUX_WAIT_TIMEOUT_MS	15
#define PCLK_DELAY 0
#define PCLK_INV 0

enum sys_status {
	SYS_UNPLUG = 0, 
	SYS_HPD, 
	SYS_AUTOTRAIN, 
	SYS_WAIT, 
	SYS_TRAINFAIL, 
	SYS_ReHDCP, 
	SYS_PWRDN, 
	SYS_NOROP, 
	SYS_Unknown, 
};

enum aud_sel{
   I2S = 0, 
   SPDIF, 
};

enum aud_fs{
	AUD24K = 0x6, 
	AUD32K = 0x3, 
	AUD48K =0x2, 
	AUD96K =0xA, 
	AUD192K =0xE, 
	AUD44P1K =0x0, 
	AUD88P2K =0x8, 
	AUD176P4K =0xC, 
};

enum aud_type{
	LPCM = 0, 
	NLPCM, 
	DSS, 
	HBR, 
};

enum aud_word_length{
	AUD16BIT = 0, 
	AUD18BIT, 
	AUD20BIT, 
	AUD24BIT, 
};


struct it6505_platform_data {
	struct regulator *pwr18;
	struct regulator *ovdd;
	struct gpio_desc *gpiod_hpd;
	struct gpio_desc *gpiod_pd;
	struct gpio_desc *gpiod_reset;

	int hpd_irq;
	int intp_irq;
};

struct it6505 {
	struct cros_ec_device *cros_ec;
	struct drm_dp_aux aux;
	struct drm_bridge bridge;
	struct i2c_client *client;
	struct edid *edid;
	struct drm_connector connector;
	struct drm_dp_link link;
	struct it6505_platform_data pdata;
	struct mutex lock;

	struct regmap *regmap;

	u16 chipid;
	u8 dpcd[DP_RECEIVER_CAP_SIZE];
	enum sys_status states;
	u8 dumpDPCD[30];
	u8 DPCD_REV;
	bool hbr;
	u8 lane;
	u8 EnSSC;
	bool EnhFrame;
	bool laneswap;
	u8 hpd_status;

	u8 EnAud;
	enum aud_sel AudSel;
	enum aud_fs AudFs;
	enum aud_type AudType;
	u8 AudCh;
	u8 I2SInputFmt;
	u8 I2SJustified;
	u8 I2SDataDelay;
	u8 I2SWSChannel;
	u8 I2SDataSeq;
	u8 vidstable_done;
	enum aud_word_length audwordlength;
	u8 cntfsm;
	bool CP_Ready;
	unsigned int bstatus;
	bool CP_Done;
	bool CP_Fail;

	bool powered;
};

static const struct regmap_range it6505_bridge_volatile_ranges[] = {
	{ .range_min = 0, .range_max = 0xFF }, 
};

static const struct regmap_access_table it6505_bridge_volatile_table = {
	.yes_ranges = it6505_bridge_volatile_ranges, 
	.n_yes_ranges = ARRAY_SIZE(it6505_bridge_volatile_ranges), 
};

static const struct regmap_config it6505_bridge_regmap_config = {
	.reg_bits = 8, 
	.val_bits = 8, 
	.volatile_table = &it6505_bridge_volatile_table, 
	.cache_type = REGCACHE_NONE, 
};

static int dptxrd(struct it6505 *it6505, unsigned int reg_addr, unsigned int *value)
{
	int err;

	err = regmap_read(it6505->regmap, reg_addr, value);
	if (err < 0) {
		DRM_ERROR("dptxrd read fail err reg_addr[0x%x] err:%d\n", reg_addr, err);
		return err;
	}

	return 0;
}

static void it6505_dump(struct it6505 *it6505)
{
	unsigned int value, i;

	printk("\n----------it6505_dump start----------\n");
	for (i = 0; i <= 0xff; i++) {
		dptxrd(it6505, i, &value);
		printk("it6505_dump[0x%x] = 0x%x\n", i, value);
	}
	printk("\n----------it6505_dump end----------\n\n");
}

static int cros_ec_mux_info_get(struct cros_ec_device *cros_ec, int command,
	uint8_t *outdata, int outsize, uint8_t *indata,	int insize)
{
	int ret;
	struct cros_ec_command *msg;

	msg = kzalloc(sizeof(*msg) + 1, GFP_KERNEL);
	if (!msg)
		return -EC_RES_ERROR;

	msg->command = command;
	msg->outsize = outsize;
	msg->insize = insize;

	if (outsize)
		memcpy(msg->data, outdata, outsize);

	ret = cros_ec_cmd_xfer_status(cros_ec, msg);
	if (ret < 0)
		goto error;

	if (insize)
		memcpy(indata, msg->data, insize);
	ret = EC_RES_SUCCESS;
error:
	kfree(msg);
	return ret;
}

static int dptxwr(struct it6505 *it6505, unsigned int reg_addr, unsigned int reg_val)
{
	int err;
	err = regmap_write(it6505->regmap, reg_addr, reg_val);

	if (err < 0) {
		DRM_ERROR("dptxwr write fail err reg_addr[0x%x] = 0x%x err = %d\n", reg_addr, reg_val, err);
		return err;
	}

	return 0;
}

static int dptxset(struct it6505 *it6505, unsigned int reg, unsigned int mask, unsigned int setvalue)
{
	int err;

	err = regmap_update_bits(it6505->regmap, reg, mask, setvalue);
	if (err < 0) {
		DRM_ERROR("dptxset write fail err %d\n", err);
		return err;
	}

	return 0;
}

static inline struct it6505 *connector_to_it6505(struct drm_connector *c)
{
	return container_of(c, struct it6505, connector);
}

static inline struct it6505 *bridge_to_it6505(struct drm_bridge *bridge)
{
	return container_of(bridge, struct it6505, bridge);
}


void it6505_initfsm(struct it6505 *it6505)
{
	it6505->AudSel=AUDSEL;
	it6505->AudFs=AUDFS;
	it6505->AudCh=AUDCH;
	it6505->AudType=AUDTYPE;
	it6505->I2SInputFmt=I2SINPUTFMT;
	it6505->I2SJustified=I2SJUSTIFIED;
	it6505->I2SDataDelay=I2SDATADELAY;
	it6505->I2SWSChannel=I2SWSCHANNEL;
	it6505->I2SDataSeq=I2SDATASEQ;
	it6505->audwordlength=AUDWORDLENGTH;

	it6505->states=SYS_Unknown;
	it6505->hbr=_HBR;
	it6505->lane=LANE;
	it6505->EnSSC=ENSSC;
	it6505->EnhFrame=ENHFRAME;
	it6505->laneswap=LANESWAP;
	it6505->vidstable_done=0;
}

static bool dptx_getsinkhpd(struct it6505 *it6505)
{
	unsigned int value;
	int ret;

	ret = dptxrd(it6505, 0x0D, &value);

	if (ret < 0)
		return false;

	return (value & 2) == 2;
}

void show_vid_info(struct it6505 *it6505)
{
int HSyncPol, VSyncPol, InterLaced;
int HTotal, HDES, HDEW, HFPH, HSYNCW;
int VTotal, VDES, VDEW, VFPH, VSYNCW;
int rddata, rddata1, i;
int PCLK, sum;

	 usleep_range(10000, 15000);
	 dptxwr(it6505, 0x0F, 0x00);
	 dptxrd(it6505, 0xa0, &rddata);
	 HSyncPol = rddata&0x01;
	 VSyncPol = (rddata&0x04)>>2;
	 InterLaced = (rddata&0x10)>>4;

	 dptxrd(it6505, 0xa1, &rddata);
	 dptxrd(it6505, 0xa2, &rddata1);
	 HTotal = ((rddata1&0x1F)<<8) + rddata;

	 dptxrd(it6505, 0xa3, &rddata);
	 dptxrd(it6505, 0xa4, &rddata1);

	 HDES = ((rddata1&0x1F)<<8) + rddata;

	 dptxrd(it6505, 0xa5, &rddata);
	 dptxrd(it6505, 0xa6, &rddata1);

	 HDEW = ((rddata1&0x1F)<<8) + rddata;

	 dptxrd(it6505, 0xa7, &rddata);
	 dptxrd(it6505, 0xa8, &rddata1);

	 HFPH = ((rddata1&0x1F)<<8) + rddata;

	 dptxrd(it6505, 0xa9, &rddata);
	 dptxrd(it6505, 0xaa, &rddata1);
	 
	 HSYNCW = ((rddata1&0x1F)<<8) + rddata;

	 dptxrd(it6505, 0xab, &rddata);
	 dptxrd(it6505, 0xac, &rddata1);
	 VTotal = ((rddata1&0x0F)<<8) + rddata;

	 dptxrd(it6505, 0xad, &rddata);
	 dptxrd(it6505, 0xae, &rddata1);
	 VDES = ((rddata1&0x0F)<<8) + rddata;

	 dptxrd(it6505, 0xaf, &rddata);
	 dptxrd(it6505, 0xb0, &rddata1);
	 VDEW = ((rddata1&0x0F)<<8) + rddata;

	 dptxrd(it6505, 0xb1, &rddata);
	 dptxrd(it6505, 0xb2, &rddata1);
	 VFPH = ((rddata1&0x0F)<<8) + rddata;

	 dptxrd(it6505, 0xb3, &rddata);
	 dptxrd(it6505, 0xb4, &rddata1);
	 VSYNCW = ((rddata1&0x0F)<<8) + rddata;

	 sum = 0;
	 for(i=0; i<100; i++) {
		 dptxset(it6505, 0x12, 0x80, 0x80);
		 usleep_range(10000, 15000);
		 dptxset(it6505, 0x12, 0x80, 0x00);

		 dptxrd(it6505, 0x13, &rddata);
		 dptxrd(it6505, 0x14, &rddata1);
		 rddata = ((rddata1&0x0F)<<8)+rddata;

		 sum += rddata;
	 }

	 sum /= 100;

	 
	 PCLK = 13500*2048/sum;

	 printk("\n----------Video Input Timing----------\n");
	 printk("PCLK = %d3.3fMHz\n", PCLK/1000);
	 printk("HTotal = %d\n", HTotal);
	 printk("HActive = %d\n", HDEW);
	 printk("HFrontPorch = %d\n", HFPH);
	 printk("HSyncWidth = %d\n", HSYNCW);
	 printk("HBackPorch = %d\n", HTotal - HDEW - HFPH - HSYNCW);
	 printk("VTotal = %d\n", VTotal);
	 printk("VActive = %d\n", VDEW);
	 printk("VFrontPorch = %d\n", VFPH);
	 printk("VSyncWidth = %d\n", VSYNCW);
	 printk("VBackPorch = %d\n", VTotal - VDEW - VFPH - VSYNCW);
}

void dptx_sys_chg(struct it6505 *it6505, enum sys_status newstate)
{
	unsigned int i=0;
	unsigned int reg06, reg07, reg08, reg0d, reg0e;

	dptxrd(it6505, 0x06, &reg06);
	dptxrd(it6505, 0x07, &reg07);
	dptxrd(it6505, 0x08, &reg08);
	dptxrd(it6505, 0x0d, &reg0d);
	dptxrd(it6505, 0x0e, &reg0e);

	printk("dptx_sys_chg  reg06 = 0x%x\n", reg06);
	printk("dptx_sys_chg  reg07 = 0x%x\n", reg07);
	printk("dptx_sys_chg  reg08 = 0x%x\n", reg08);
	printk("dptx_sys_chg  reg0d = 0x%x\n", reg0d);
	printk("dptx_sys_chg  reg0e = 0x%x\n", reg0e);

	if(newstate != SYS_UNPLUG) {
		if(!dptx_getsinkhpd(it6505))
		newstate = SYS_UNPLUG;
	}

	it6505->states = newstate;

	switch(it6505->states){
		case SYS_UNPLUG:
			DRM_INFO("sys_state is changing to SYS_UNPLUG!!\n");
		break;
		case SYS_HPD:
			DRM_INFO("sys_state is changing to SYS_HPD!!\n");
		break;
		case SYS_AUTOTRAIN:
			DRM_INFO("sys_state is changing to SYS_AUTOTRAIN!!\n");
		break;
		case SYS_WAIT:
			DRM_INFO("sys_state is changing to SYS_WAIT!!\n");
		break;
		case SYS_ReHDCP:
			DRM_INFO("sys_state is changing to SYS_ReHDCP!!\n");
		break;
		case SYS_NOROP:
			DRM_INFO("sys_state is changing to SYS_NOROP!!\n");
			for(i = 0; i < 5; i++)
				show_vid_info(it6505);
		break;
		case SYS_PWRDN:
			DRM_INFO("sys_state is changing to SYS_PWRDN!!\n");
			// Reset and PwrDn AFE
		break;
		default:
			DRM_INFO("sys_state is changing to unknow_state!!\n");
		break;
	}
}
/*
static int it6505_get_downstream_info(struct it6505 *it6505)
{
	u8 value;
	int err;

	err = drm_dp_dpcd_readb(&it6505->aux, DP_SINK_COUNT, &value);
	if (err < 0) {
		DRM_ERROR("Get sink count failed %d\n", err);
		return err;
	}

	if (!DP_GET_SINK_COUNT(value)) {
		DRM_ERROR("Downstream disconnected\n");
		return -EIO;
	}

	return 0;
}
*/
static bool it6505_aux_op_finished(struct it6505 *it6505)
{
	unsigned int value;
	int err;

	err = regmap_read(it6505->regmap, 0x2b, &value);
	if (err < 0)
		return false;

	return (value & 0x20) == 0;
}


static int dptx_auxwait(struct it6505 *it6505)
{
	unsigned int status;
	unsigned long timeout;
	int err;

	timeout = jiffies + msecs_to_jiffies(AUX_WAIT_TIMEOUT_MS) + 1;

	while (!it6505_aux_op_finished(it6505)) {
		if (time_after(jiffies, timeout)) {
			if (!it6505_aux_op_finished(it6505)) {
				DRM_ERROR("Timed out waiting AUX to finish\n");
				return -ETIMEDOUT;
			}

			break;
		}

		usleep_range(1000, 2000);
	}

	err = dptxrd(it6505, 0x9f, &status);
	if (err < 0) {
		DRM_ERROR("Failed to read from AUX channel: %d\n", err);
		return err;
	}

	if (status & 0x03) {
		DRM_ERROR("Failed to wait for AUX channel (status: 0x%x)\n", 
			  status);
		return -ETIMEDOUT;
	}

	return 0;
}

static int dptx_aux_r_edid(struct it6505 *it6505, unsigned int nosegw, unsigned int block, unsigned int offset)
{
	unsigned int value, status;
	int ret;

	dptxwr(it6505, 0x23, (nosegw << 6) + 0x03);//enable pc aux access
	dptxwr(it6505, 0x23, (nosegw << 6) + 0x82);//edid fifo clr
	dptxwr(it6505, 0x24, (block % 2) * 128 + offset);//start address[7:0]
	dptxwr(it6505, 0x25, block / 256);//start address[15:8]
	dptxwr(it6505, 0x26, 0xf0);//writenum[3:0]+startadr[19:16]
	dptxwr(it6505, 0x2b, 0x0b);//aux edid read fire
	dptx_auxwait(it6505);

	ret = dptxrd(it6505, 0x07, &value);
	if (ret) {
		DRM_INFO("Failed to read from AUX channel: %d !!!\n", ret);
		return ret;
	}
		
	
	if (value & 0x01)
	{
		DRM_INFO("aux channel pc request fail interrupt)...\n");

		ret = dptxrd(it6505, 0x9f, &status);
		if (ret) {
			DRM_INFO("Failed to read from AUX channel: %d !!!\n", ret);
			return ret;
		}

		switch((status & 0xc0) >> 6) {
			case 0 :
				DRM_INFO("no error !!!\n");
				return 0;
				break;
			case 1 :
				DRM_INFO("defer > 7 times) status: 0x%x!!!\n", status);
				return -ETIMEDOUT;
				break;

			case 2 :
				DRM_INFO("receive nack response)status: 0x%x!!!\n", status);
				return -ETIMEDOUT;
				break;

			default:
				DRM_INFO("timeout status: 0x%x!!!\n", status);
				return -ETIMEDOUT;
				break;
		}

	}
	return 0;
}

unsigned int dptx_getedidblock(struct it6505 *it6505, u8 *pedidbuff, unsigned int blockno)
{
	ushort i;
	unsigned int offset, checksum, value;

	if (pedidbuff == NULL)
		return 0xff;

	dptxset(it6505, 0x05, 0x08, 0x08);
	dptxset(it6505, 0x05, 0x08, 0x00);

	//dptxset(it6505, 0x07, 0x01, 0x01);//clear pcrqnack interrupt
	//dptxset(it6505, 0x0a, 0x01, 0x01);//enable pcrqnack interrupt

	for (offset = 0; offset < 0x80; offset += 8) {
		dptx_aux_r_edid(it6505, 1, blockno, offset);

		for (i = 0; i < 8; i++) {
			dptxrd(it6505, 0x2f, &value);
			*(pedidbuff + offset + i) = (u8)value;
			printk("dptx_getedidblock[0x%d][%d]: 0x%x !!\n", blockno, i, value);
		}
	}

	dptxwr(it6505, 0x23, 1 << 6);// disable pc aux access
	checksum = 0;
	for (i = 0; i < 0x7f; i++)
		checksum += *(pedidbuff+i);

	checksum &= 0xff;

	return checksum;
}    

static u8 * it6505_get_edid(struct it6505 *it6505)
{
	unsigned int checksum = 0;
	unsigned int i, block;
	unsigned int total_size;
	u8 *pedidbuff = kmalloc(EDID_LENGTH, GFP_KERNEL);

	if(!pedidbuff)
	{
		printk("ite6505_getedid(null)!!\nexit!!\n");
		return NULL;
	}

	it6505_dump(it6505);

	checksum = dptx_getedidblock(it6505, pedidbuff, 0);

	it6505_dump(it6505);
	if(pedidbuff[0x7f]!=(0x100-checksum))
	{
		printk("this edid is fake!!!!\n read edid again!!\n");
		dptx_sys_chg(it6505, SYS_HPD);
		return NULL;
	}

	block = (int)pedidbuff[0x7e];

	/* dp does not have the hdmi tx four block test requirement */
	if (block > 2)
		block = 2;

	total_size = (block + 1) * EDID_LENGTH;
	if (total_size > EDID_LENGTH) {
		kfree(pedidbuff);
		pedidbuff = kmalloc(total_size, GFP_KERNEL);
	}

	for(i=0;i<=block;i++)
	{
		checksum=dptx_getedidblock(it6505, pedidbuff+i*0x80, i);
		if((pedidbuff+i*0x80)[0x7f]!=(0x100-checksum))
		{
			printk("this edid is fake !!!!\n read edid again!!\n");
			dptx_sys_chg(it6505, SYS_HPD);
			return NULL;
		}
	}

	return pedidbuff;
}

static int it6505_get_modes(struct drm_connector *connector)
{

	struct it6505 *it6505 = connector_to_it6505(connector);
	int err, num_modes = 0;

//	if (WARN_ON(!it6505->powered))
//		return 0;
	DRM_INFO("it6505_get_modes start\n");

	if (it6505->edid) {
		DRM_INFO("it6505->edid is exist\n");
		return drm_add_edid_modes(connector, it6505->edid);
	}
	mutex_lock(&it6505->lock);

	it6505->edid = (struct edid *)it6505_get_edid(it6505);
	if (!it6505->edid) {
		DRM_ERROR("Failed to read EDID\n");
		goto unlock;
	}

	err = drm_mode_connector_update_edid_property(connector, 
						      it6505->edid);
	if (err) {
		DRM_ERROR("Failed to update EDID property: %d\n", err);
		goto unlock;
	}

	num_modes = drm_add_edid_modes(connector, it6505->edid);

unlock:
	mutex_unlock(&it6505->lock);

	return num_modes;
}

static const struct drm_connector_helper_funcs it6505_connector_helper_funcs = {
	.get_modes = it6505_get_modes, 
};

static enum drm_connector_status it6505_detect(struct drm_connector *connector, 
						bool force)
{
	struct it6505 *it6505 = connector_to_it6505(connector);

	if (gpiod_get_value(it6505->pdata.gpiod_hpd))
		return connector_status_disconnected;

	return connector_status_connected;
}

static const struct drm_connector_funcs it6505_connector_funcs = {
	.fill_modes = drm_helper_probe_single_connector_modes, 
	.detect = it6505_detect, 
	.destroy = drm_connector_cleanup, 
	.reset = drm_atomic_helper_connector_reset, 
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state, 
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state, 
};

#if 0
BYTE iTE6505_dptx_aux(char *RORW,char *addr,int offset,BYTE *array,BYTE size)
{
	BYTE i=0;
	if(!strcmp(RORW,"w") || !strcmp(RORW,"W")){
		while(i<size){
			if(!dptx_dpcdwr(offset++,array[i++])){
				printk(("DPCD write fail!!\n"));
				return 3;
			}
			else{
				printk(("DPCD write success!!\n"));
				return 0;
			}
		}
	}
	else if(!strcmp(RORW,"r") || !strcmp(RORW,"R")){
		if(!strcmp(addr,"EDID")){
			BYTE blocknum=offset/0x80;
			offset=offset%0x80;
			dptx_AUX_R_EDID(1,blocknum,offset);
			while(i<size){
				array[i]=dptxrd(0x2F);
				i++;
			}
			return 0;
		}
		else if(!strcmp(addr,"DPCD")){
			while(i<size){
				array[i++]=dptx_dpcdrd(offset++);
			}
			return 0;
		}
		else{
			printk(("iTE6505_dptx_aux function second parameter error!!\n"));
			return 2;
		}
	}
	else{
		printk(("iTE6505_dptx_aux function first parameter error!!\n"));
		return 1;
	}
}
#endif

static ssize_t it6505_aux_transfer(struct drm_dp_aux *aux, 
				    struct drm_dp_aux_msg *msg)
{
#if 0 //for debug
	struct it6505 *it6505 = container_of(aux, struct it6505, aux);
	u8 ctrl1 = msg->request;
	u8 ctrl2 = SP_AUX_EN;
	u8 *buffer = msg->buffer;
	int err;

	/* The DP AUX transmit and receive buffer has 16 bytes. */
	if (WARN_ON(msg->size > AUX_CH_BUFFER_SIZE))
		return -E2BIG;

	/* Zero-sized messages specify address-only transactions. */
	if (msg->size < 1)
		ctrl2 |= SP_ADDR_ONLY;
	else	/* For non-zero-sized set the length field. */
		ctrl1 |= (msg->size - 1) << SP_AUX_LENGTH_SHIFT;

	if ((msg->request & DP_AUX_I2C_READ) == 0) {
		/* When WRITE | MOT write values to data buffer */
		err = regmap_bulk_write(it6505->map[I2C_IDX_TX_P0], 
					SP_DP_BUF_DATA0_REG, buffer, 
					msg->size);
		if (err)
			return err;
	}

	/* Write address and request */
	err = it6505_aux_address(it6505, msg->address);
	if (err)
		return err;

	err = regmap_write(it6505->map[I2C_IDX_TX_P0], SP_DP_AUX_CH_CTRL1_REG, 
			   ctrl1);
	if (err)
		return err;

	/* Start transaction */
	err = regmap_update_bits(it6505->map[I2C_IDX_TX_P0], 
				 SP_DP_AUX_CH_CTRL2_REG, SP_ADDR_ONLY |
				 SP_AUX_EN, ctrl2);
	if (err)
		return err;

	err = it6505_aux_wait(it6505);
	if (err)
		return err;

	msg->reply = DP_AUX_I2C_REPLY_ACK;

	if ((msg->size > 0) && (msg->request & DP_AUX_I2C_READ)) {
		/* Read values from data buffer */
		err = regmap_bulk_read(it6505->map[I2C_IDX_TX_P0], 
				       SP_DP_BUF_DATA0_REG, buffer, 
				       msg->size);
		if (err)
			return err;
	}

	err = it6505_clear_bits(it6505->map[I2C_IDX_TX_P0], 
				 SP_DP_AUX_CH_CTRL2_REG, SP_ADDR_ONLY);
	if (err)
		return err;

	return msg->size;
#endif
	return 0;
}

static int it6505_bridge_attach(struct drm_bridge *bridge)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);
	int err;

	if (!bridge->encoder) {
		DRM_ERROR("Parent encoder object not found");
		return -ENODEV;
	}

	/* Register aux channel */
	it6505->aux.name = "DP-AUX";
	it6505->aux.dev = &it6505->client->dev;
	it6505->aux.transfer = it6505_aux_transfer;

	err = drm_dp_aux_register(&it6505->aux);
	if (err < 0) {
		DRM_ERROR("Failed to register aux channel: %d\n", err);
		return err;
	}

	err = drm_connector_init(bridge->dev, &it6505->connector, 
				 &it6505_connector_funcs, 
				 DRM_MODE_CONNECTOR_DisplayPort);
	if (err) {
		DRM_ERROR("Failed to initialize connector: %d\n", err);
		return err;
	}

	drm_connector_helper_add(&it6505->connector, 
				 &it6505_connector_helper_funcs);

	err = drm_connector_register(&it6505->connector);
	if (err) {
		DRM_ERROR("Failed to register connector: %d\n", err);
		return err;
	}

	it6505->connector.polled = DRM_CONNECTOR_POLL_HPD;

	err = drm_mode_connector_attach_encoder(&it6505->connector, 
						bridge->encoder);
	if (err) {
		DRM_ERROR("Failed to link up connector to encoder: %d\n", err);
		return err;
	}

	return 0;
}

static enum drm_mode_status
it6505_bridge_mode_valid(struct drm_bridge *bridge, 
			  const struct drm_display_mode *mode)
{
	if (mode->flags & DRM_MODE_FLAG_INTERLACE)
		return MODE_NO_INTERLACE;

	/* Max 1200p at 5.4 Ghz, one lane */
	if (mode->clock > 80000)
		return MODE_CLOCK_HIGH;

	return MODE_OK;
}

static int it6505_send_video_infoframe(struct it6505 *it6505, 
					struct hdmi_avi_infoframe *frame)
{
	u8 buffer[HDMI_INFOFRAME_HEADER_SIZE + HDMI_AVI_INFOFRAME_SIZE];
	int err;

	err = hdmi_avi_infoframe_pack(frame, buffer, sizeof(buffer));
	if (err < 0) {
		DRM_ERROR("Failed to pack AVI infoframe: %d\n", err);
		return err;
	}

	err = dptxset(it6505, 0xe8, 1, 0);
	if (err)
		return err;

	err = regmap_bulk_write(it6505->regmap, 0xe9, buffer, frame->length);
	if (err)
		return err;

	err = dptxset(it6505, 0xe8, 1, 1);
	if (err)
		return err;

	return 0;
}

static void it6505_bridge_mode_set(struct drm_bridge *bridge, 
				    struct drm_display_mode *mode, 
				    struct drm_display_mode *adjusted_mode)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);
	struct hdmi_avi_infoframe frame;
	int err;

//	if (WARN_ON(!it6505->powered))
//		return;

	mutex_lock(&it6505->lock);

	DRM_INFO("it6505_bridge_mode_set\n");

	err = drm_hdmi_avi_infoframe_from_display_mode(&frame, adjusted_mode, 
						       false);
	if (err) {
		DRM_ERROR("Failed to setup AVI infoframe: %d\n", err);
		goto unlock;
	}

	err = it6505_send_video_infoframe(it6505, &frame);
	if (err)
		DRM_ERROR("Failed to send AVI infoframe: %d\n", err);

unlock:
	mutex_unlock(&it6505->lock);
}

void dptx_init(struct it6505 *it6505)
{

	DRM_INFO("this is dptx_init start !!\n");

	dptxwr(it6505, 0x05, 0x3B);
	usleep_range(1000, 2000);
	dptxwr(it6505, 0x05, 0x1F);
	//delay1ms(1);
	usleep_range(1000, 1500);

	DRM_INFO("this is dptx_init end !!\n");
}

void iTE6505_INT_mask(struct it6505 *it6505){
	dptxwr(it6505, 0x09, 0x1F);
	dptxwr(it6505, 0x0A, 0x07);
	dptxwr(it6505, 0x0B, 0x90);
}

void dptx_set_aud_fmt(struct it6505 *it6505, enum aud_sel audsel, unsigned int audch)
{
	unsigned int audsrc;

	dptxwr(it6505, 0xB9, (it6505->audwordlength<<5)+(it6505->I2SDataSeq<<4)+(it6505->I2SWSChannel<<3)+(it6505->I2SDataDelay<<2)+(it6505->I2SJustified<<1)+it6505->I2SInputFmt);//I2S MODE
	if(audsel==SPDIF){
		dptxwr(it6505, 0xBA, 0x00);
		dptxset(it6505, 0x11, 0xF0, 0x30);//0x30=128*FS
		//dptxset(0x12, 0x0f, 0x0e);
	} else {
		dptxwr(it6505, 0xBA, 0xe4);
	}

	dptxwr(it6505, 0xBB, 0x00);//)Not)Audio)Full)Packet
	dptxwr(it6505, 0xBC, 0x00);
	audsrc = 1;

	if(audch>2)
		audsrc +=2;

	if(audch>4)
		audsrc += 4;

	if(audch==8)
		audsrc += 8;

	audsrc += audsel<<4;

	dptxwr(it6505, 0xB8, audsrc);
}
    
void dptx_set_aud_chsts(struct it6505 *it6505, enum aud_type audtype, enum aud_fs audfs)
{
	// Channel Status
	dptxwr(it6505, 0xBF, audtype<<1);
	dptxwr(it6505, 0xC0, 0x00);
	dptxwr(it6505, 0xC1, 0x00);
	dptxwr(it6505, 0xC2, audfs);
	switch(it6505->audwordlength){
		case AUD16BIT:
			dptxwr(it6505, 0xC3, ((~audfs)<<4)+0x02);
		break;

		case AUD18BIT:
			dptxwr(it6505, 0xC3, ((~audfs)<<4)+0x04);
		break;

		case AUD20BIT:
			dptxwr(it6505, 0xC3, ((~audfs)<<4)+0x03);
		break;

		case AUD24BIT:
			dptxwr(it6505, 0xC3, ((~audfs)<<4)+0x0B);
		break;
	}
}

void dptx_set_audio_infoframe(struct it6505 *it6505, unsigned int audch)
{
	dptxwr(it6505, 0xf7, audch-1);

	switch(audch){
		case 2 : dptxwr(it6505, 0xF9, 0x00); break;
		case 3 : dptxwr(it6505, 0xF9, 0x01); break;
		case 4 : dptxwr(it6505, 0xF9, 0x03); break;
		case 5 : dptxwr(it6505, 0xF9, 0x07); break;
		case 6 : dptxwr(it6505, 0xF9, 0x0B); break;
		case 7 : dptxwr(it6505, 0xF9, 0x0F); break;
		case 8 : dptxwr(it6505, 0xF9, 0x1F); break;
		default : printk("Error: Audio Channel Number Error !!!\n");
	}

	dptxset(it6505, 0xE8, 0x22, 0x22);//)Enable)Audio)InfoFrame
}


void iTE6505_SetAudio(struct it6505 *it6505, enum aud_sel audsel, enum aud_type audtype, enum aud_fs audfs, unsigned int audch)
{
	dptxset(it6505, 0x05, 0x02, 0x02);//)Audio)Clock)Domain)Reset
	dptxset(it6505, 0xD3, 0x20, 0x20);//audio)mute
	dptxset(it6505, 0x05, 0x02, 0x00);//)Release)Audio)Clock)Domain)Reset

	dptx_set_aud_chsts(it6505, audtype, audfs);
	dptx_set_audio_infoframe(it6505, audch);
	dptx_set_aud_fmt(it6505, audsel, audch);

	dptxset(it6505, 0xD4, 0x04, 0x04);//)Enable)Enhanced)Audio)TimeStmp)Mode
	dptxset(it6505, 0xBB, 0x10, 0x00);//)Disable)Full)Audio)Packet

	dptxwr(it6505, 0xDE, 0x00);
	dptxwr(it6505, 0xDF, 0x80);
	dptxwr(it6505, 0xE0, 0x00);//set)audio)N)value)to)fix)DELL)24
	dptxset(it6505, 0xD3, 0x20, 0x00);


	dptxset(it6505, 0x08, 0x08, 0x08);//)Clear)Video)M)Error)Interrupt
	//dptxset(it6505, 0x0B, 0x08, 0x08);//)Enable)Video)M)Error)Interrupt
	dptxset(it6505, 0x07, 0x04, 0x04);//)Clear)Audio)FIFO)OverFlow)Interrupt
	//dptxset(it6505, 0x0A, 0x04, 0x04);//)Enable)Audio)FIFO)OverFlow)Interrupt
}

////////////////////////////////////////////////////////////////////////////////////////////
// DPCD Read and EDID
////////////////////////////////////////////////////////////////////////////////////////////

static unsigned int dptx_dpcdrd(struct it6505 *it6505, unsigned long offset)
{
	unsigned int startadr0, startadr1, startadr2;

	startadr0 = (unsigned int)((offset>>0)&0xFF);
	startadr1 = (unsigned int)((offset>>8)&0xFF);
	startadr2 = (unsigned int)((offset>>16)&0x0F);

	dptxwr(it6505, 0x23, (0<<6)+0x02);// Enable PC Aux Access

	dptxwr(it6505, 0x24, startadr0);// Start Address[7:0]
	dptxwr(it6505, 0x25, startadr1);// Start Address[15:8]
	dptxwr(it6505, 0x26, startadr2);// WriteNum[3:0]+StartAdr[19:16]
	dptxwr(it6505, 0x2B, 0x00);// Aux Read Fire
	dptx_auxwait(it6505);

	dptxwr(it6505, 0x23, (0<<6)+0x00);// Disable PC Aux Access

	dptxrd(it6505, 0x2C, &startadr0);

	return startadr0;
}

static int dptx_dpcdwr(struct it6505 *it6505, unsigned long offset, unsigned long datain)
{
	unsigned int startadr0, startadr1, startadr2;

	startadr0 =(unsigned int)(offset>>0)&0xFF;
	startadr1 =(unsigned int)(offset>>8)&0xFF;
	startadr2 =(unsigned int)(offset>>16)&0x0F;

	dptxwr(it6505, 0x23, (1<<6)+0x02);// Enable PC Aux Access

	dptxwr(it6505, 0x24, startadr0);//Start Address[7:0]
	dptxwr(it6505, 0x25, startadr1);//Start Address[15:8]
	dptxwr(it6505, 0x26, startadr2);//WriteNum[3:0]+StartAdr[19:16]
	dptxwr(it6505, 0x27, datain);//WriteData Byte 1
	dptxwr(it6505, 0x2B, 0x05);//Aux Write Fire
	dptx_auxwait(it6505);

	dptxwr(it6505, 0x2B, 0x00);//Aux Read Fire
	dptx_auxwait(it6505);

	dptxwr(it6505, 0x23, (1<<6)+0x00);//Disable PC Aux Access

	dptxrd(it6505, 0x2C, &startadr0);

	if(startadr0 != datain)
	{
		return -1;
	}

	return 0;
}

static void iTE6505_GetDPCD(struct it6505 *it6505)
{
	unsigned int offset = 0;

	printk("\n===============[DPCD]================\n");
	for(offset=0;offset<0x10;offset++)
	{
		it6505->dumpDPCD[offset] = dptx_dpcdrd(it6505, offset);
		printk("0X0x%x ", it6505->dumpDPCD[offset]);
		if(offset==0x07)
			printk("\n");
	}
	printk("\n=======================================\n");
}

static void iTE6505_ParseDPCD(struct it6505 *it6505)
{
	it6505->DPCD_REV= it6505->dumpDPCD[0];
	printk("================Start Parse DPCD!!================\n");
	printk("##############DPCD Rev.: %d.%d################\n", it6505->DPCD_REV>>4, it6505->DPCD_REV & 0x0F);
	switch(it6505->dumpDPCD[1])
	{
		case 0x06:
		printk("Maximum Link Rate: 1.62Gbps per lane\n");
		if(it6505->hbr)
		{
			printk("Can not support HBR Mode, will training LBR \n");
			it6505->hbr = false;
		}
		else
			printk("Training LBR \n");
		break;
		
		case 0x0A:
		printk("Maximum Link Rate: 2.7Gbps per lane\n");
		if(!it6505->hbr)
		{
			printk("Can support HBR Mode, will training LBR \n");
			it6505->hbr = false;
		}
		else
			printk("Training HBR \n");
		break;
		
		case 0x14:
		printk("Maximum Link Rate: 2.7Gbps per lane\n");
		break;
		
		default:
		printk("Unknow Maximum Link Rate!!\n");
		break;
	}
	
	switch(it6505->dumpDPCD[2]&0x1F) {
	case 1 :
		printk("Maximum Lane Count : 1 lane\n");
		if(it6505->lane >1){
			printk("Can not support %d lane training , will training 1 lane \n");
			it6505->lane=1;
		}
		else
			printk("Training %d lane!!\n", it6505->lane);
		break;
	case 2 :
		printk("Maximum Lane Count : 2 lanes\n");
		if(it6505->lane >2){
			printk("Can not support %d lane training , will training 2 lane \n");
			it6505->lane=2;
		}
		else
			printk("Training %d lane!!\n", it6505->lane);
		break;
	case 4 :
		printk("Maximum Lane Count : 4 lanes\n");
		if(it6505->lane >4){
			printk("Can not support %d lane training , will training 4 lane \n");
			it6505->lane=4;
		}
		else
			printk("Training %d lane!!\n", it6505->lane);
		break;
	default :
		printk("Maximum Lane Count : Error !!!\n");
	}
	
	if(it6505->DPCD_REV==0x11 && it6505->dumpDPCD[2]&0x80)
	{
		printk("Support Enhanced Framing Mode \n");
	}
	else 
	{
		printk("Can not support Enhanced Framing Mode \n");
		if(it6505->EnhFrame)
		{
			printk("Can not support Enhanced Framing! \n");
			it6505->EnhFrame=0;
		}
	}
	
	if(it6505->dumpDPCD[3] & 0x01)
	{
		printk("Maximum Down-Spread: 0.5, support SSC!!\n");
	}
	else
	{
		printk("Maximum Down-Spread: 0, can not support SSC!!\n");
		if(it6505->EnSSC)
		{
			printk("Can not support SSC!!\n");
			it6505->EnSSC=0;
		}
	}
	
	if(it6505->DPCD_REV==0x11 && it6505->dumpDPCD[3] & 0x40)
		printk("Support No AUX Training\n");
	else 
	{
		printk("Can not support No AUX Training\n");
	}
	
	if(dptx_dpcdrd(it6505, 0x200) & 0x40)
	{
		printk("Sink support HDCP!!\n");
		it6505->CP_Ready = true;
		printk("Config ENHDCP will output with HDCP!!\n");
	}
	else
	{
		printk("Sink not support HDCP !!\n");
		it6505->CP_Ready=false;
		printk("Config ENHDCP will output without HDCP!!\n");
	}
	printk("================Parse DPCD END!!================\n");
}

void iTE6505_EnableHDCP(struct it6505 *it6505)
{
	int i;
	u8 BKSV[5];
	u8 c;

	printk("iTE6505_EnableHDCP start!!");
	dptxset(it6505, 0x38, 0x0B, 0x00);//Disable CP_Desired
	dptxset(it6505, 0x05, 0x10, 0x10);

	//delay1ms(1);
	usleep_range(1000, 1500);
	c=dptx_dpcdrd(it6505, 0x68028);
	printk("DPCD[0x68028]:0x%x!!\n", c);
	if(!c)
		return;

	dptxset(it6505, 0x05, 0x10, 0x00);
	dptxset(it6505, 0x38, 0x01, 0x00);// Disable CP_Desired
	dptxset(it6505, 0x38, 0x08, 0x00);// Use R0')100ms waiting
	dptxset(it6505, 0x39, 0x30, 0x00);// clear the repeater List Chk Done and fail bit.

	dptxset(it6505, 0x07, 0x02, 0x02);// Clear KSV List Check Interrupt
	//dptxset(it6505, 0x0A, 0x02, 0x02);// Enable KSV List Check Interrupt


	for (i = 0; i < 5; i++)
		BKSV[i] = dptx_dpcdrd(it6505, 0x68000+i);

	printk("Sink BKSV = ");
	for (i = 0; i < 5; i++)
		printk(" 0x%x", BKSV[i]);

	printk("\n");
	dptxset(it6505, 0x3A, 0x01, 0x01);// Select An Generator
	dptxset(it6505, 0x3A, 0x02, 0x02);// Enable An Generator
	//delay1ms(10);
	usleep_range(10000, 15000);
	dptxset(it6505, 0x3A, 0x02, 0x00);// Stop An Generator

	dptxset(it6505, 0x38, 0x01, 0x01);
	dptxset(it6505, 0x39, 0x01, 0x01);

	printk("iTE6505_EnableHDCP end !!\n");
}

void iTE6505_lanespeed_setup(struct it6505 *it6505)
{
	 if(!it6505->hbr)
	{
		dptxset(it6505, 0x16, 0x01, 1); 
		dptxset(it6505, 0x5C, 0x02, 0x00) ;
	}
	else
	{		
		dptxset(it6505, 0x16, 0x01, 0); 
		dptxset(it6505, 0x5C, 0x02, 0x02) ;
	}
}

void iTE6505_lane_swap(struct it6505 *it6505)
{
	int err;
	u8 ec_mux_info;
	
		if (it6505->hpd_status == 0) {
		err = cros_ec_mux_info_get(it6505->cros_ec, EC_CMD_USB_PD_MUX_INFO, NULL, 0, &ec_mux_info,	1);
		it6505->laneswap = !!(ec_mux_info & USB_PD_MUX_POLARITY_INVERTED);
		printk("[it6505_hpd_threaded_handler]  ec_mux_info = 0x%x\n", ec_mux_info);
		if (err)
			dev_err(it6505->cros_ec->dev, "error getting time: %d\n", err);
		}

		dptxset(it6505, 0x16, 0x08, (it6505->laneswap)?8:0);
		dptxset(it6505, 0x16, 0x06, (it6505->lane-1)<<1); 
		printk("[iTE6505_lane_swap]  it6505->laneswap = 0x%x\n", it6505->laneswap);
		if (it6505->laneswap) {
			 switch(it6505->lane) {
				 case 1 : dptxset(it6505, 0x5C, 0xF1, 0x81); break;
				 case 2 : dptxset(it6505, 0x5C, 0xF1, 0xC1); break;
				 default: dptxset(it6505, 0x5C, 0xF1, 0xF1); break;
			 }
		} else {
			switch(it6505->lane) {
				 case 1 : dptxset(it6505, 0x5C, 0xF1, 0x11); break;
				 case 2 : dptxset(it6505, 0x5C, 0xF1, 0x31); break;
				 default: dptxset(it6505, 0x5C, 0xF1, 0xF1); break;
			}
		}
}

void iTE6505_lane_config(struct it6505 *it6505)
{
	iTE6505_lanespeed_setup(it6505);
	iTE6505_lane_swap(it6505);
}

void dptx_chgbank(struct it6505 *it6505, unsigned int bank_id)
{
	dptxset(it6505, 0x0F, 0x01, bank_id&0x01);
}

void iTE6505_set_ssc(struct it6505 *it6505)
{
	dptxset(it6505, 0x16, 0x10, it6505->EnSSC<<4);
	if (it6505->EnSSC) {
		 dptx_chgbank(it6505, 1);
		 dptxwr(it6505, 0x88, 0x9e);
		dptxwr(it6505, 0x89, 0x1c);
		dptxwr(it6505, 0x8A, 0x42);
		dptx_chgbank(it6505, 0);
		dptxwr(it6505, 0x58, 0x07);
		dptxwr(it6505, 0x59, 0x29);
		dptxwr(it6505, 0x5A, 0x03);
		printk("\nEnable 27M 4463 PPM SSC \n\n");
			 dptxset(it6505, 0xD4, 0x30, 0x10);//)Stamp)Interrupt)Step
			 dptx_dpcdwr(it6505, 0x107, 0x10);
	} else {
		dptx_dpcdwr(it6505, 0x107, 0x00);
		dptxset(it6505, 0xD4, 0x30, 0x00);
	}
}

void PCLK_phase(struct it6505 *it6505)
{
	dptxset(it6505, 0x10, 0x03, PCLK_DELAY);
	dptxset(it6505, 0x12, 0x10, PCLK_INV<<4);
}

void AFE_driving_setting(struct it6505 *it6505)
{
	dptxset(it6505, 0x0F, 0x01, 0x01);
	dptxwr(it6505, 0x7E, 0x93);
	dptxwr(it6505, 0x7F, 0x2A);
	dptxwr(it6505, 0x81, 0x85);
	dptxset(it6505, 0x0F, 0x01, 0x00);
}

void dptx_output(struct it6505 *it6505, unsigned int HBR, unsigned int lane, 
		 unsigned int laneswap, unsigned int EnSSC, 
		 unsigned int EnhFraming)
{
	dptxwr(it6505, 0x05, 0x13);
	dptxset(it6505, 0x0F, 0x01, 0x00); // change bank 0
	dptxset(it6505, 0x61, 0x02, 0x02); // RegTxFFRst
	dptxset(it6505, 0x61, 0x02, 0x00); // RegTxFFRst
	dptxwr(it6505, 0x64, 0x10);
	dptxwr(it6505, 0x65, 0x80);
	dptxwr(it6505, 0x66, 0x10);
	dptxwr(it6505, 0x67, 0x4F);
	dptxwr(it6505, 0x68, 0x09);
	dptxwr(it6505, 0x69, 0xBA);
	dptxwr(it6505, 0x6A, 0x3B);
	dptxwr(it6505, 0x6B, 0x4B);
	dptxwr(it6505, 0x6C, 0x3E);
	dptxwr(it6505, 0x6D, 0x4F);
	dptxwr(it6505, 0x6E, 0x09);
	dptxwr(it6505, 0x6F, 0x56);
	dptxwr(it6505, 0x70, 0x0E);
	dptxwr(it6505, 0x71, 0x00);
	dptxwr(it6505, 0x72, 0x00);
	dptxwr(it6505, 0x73, 0x4F);
	dptxwr(it6505, 0x74, 0x09);
	dptxwr(it6505, 0x75, 0x00);
	dptxwr(it6505, 0x76, 0x00);
	dptxwr(it6505, 0x77, 0xE7);
	dptxwr(it6505, 0x78, 0x10);
	dptxwr(it6505, 0xE8, 0x00);
	dptxset(it6505, 0xCE, 0x70, 0x60);
	dptxset(it6505, 0xD0, 0xC0, 0x80);
	dptxwr(it6505, 0xCA, 0x4D);
	dptxwr(it6505, 0xC9, 0xF5);
	dptxwr(it6505, 0x5C, 0x02);

	dptx_dpcdwr(it6505, 0x600, 0x01);
	dptxset(it6505, 0x59, 0x01, 0x01);
	dptxset(it6505, 0x5A, 0x05, 0x01);
	dptxwr(it6505, 0x12, 0x01);
	dptxwr(it6505, 0xCB, 0x17);
	dptxwr(it6505, 0x11, 0x09);
	dptxwr(it6505, 0x20, 0x28);
	dptxset(it6505, 0x23, 0x30, 00);
	dptxset(it6505, 0x3A, 0x04, 0x04);
	dptxset(it6505, 0x15, 0x01, 0x01);
	dptxwr(it6505, 0x0C, 0x08);

	dptxset(it6505, 0x5F, 0x20, 0x00);
	iTE6505_lane_config(it6505);

	iTE6505_set_ssc(it6505);

	if(EnhFraming)
		dptxwr(it6505, 0xD3, 0x33);
	else
		dptxwr(it6505, 0xD3, 0x32);

	dptxset(it6505, 0x15, 0x02, 0x02);
	dptxset(it6505, 0x15, 0x02, 0x00);
	dptxset(it6505, 0x05, 0x03, 0x02);
	dptxset(it6505, 0x05, 0x03, 0x00);



	// dptxwr(it6505, 0x60, 0x08); // reg60[3] = InDDR // incorrect
	dptxwr(it6505, 0x60, 0x44) ; // reg60[2] = InDDR
	dptxwr(it6505, 0x62, 1); // M444B24 foramt
	dptxwr(it6505, 0x63, 0); // select RGB Bypass CSC

	PCLK_phase(it6505);
	dptxset(it6505, 0x61, 0x01, 0x01);
	dptxwr(it6505, 0x06, 0xFF);
	dptxwr(it6505, 0x07, 0xFF);
	dptxwr(it6505, 0x08, 0xFF);

	dptxset(it6505, 0xd3, 0x30, 0x00);
	dptxset(it6505, 0xd4, 0x41, 0x41);
	dptxset(it6505, 0xe8, 0x11, 0x11);

	AFE_driving_setting(it6505);
	dptxwr(it6505, 0x17, 0x04);
	dptxwr(it6505, 0x17, 0x01);
	printk("=======end main flow!!========\n");
}


void dptx_sys_fsm(struct it6505 *it6505)
{
	unsigned int value, temp1, temp2, temp3, count;
	int ret,reg0D;

	printk("dptx_sys_fsm start state: %d\n",it6505->states);

	dptxrd(it6505,0x0D,&reg0D);

	if(it6505->states != SYS_UNPLUG && !(reg0D&0x02))
	{
		dptx_sys_chg(it6505,SYS_UNPLUG);
	}

	switch(it6505->states)
	{
	case SYS_PWRDN:
		break;
	case SYS_UNPLUG:
		// printk("sys_state is in SYS_UNPLUG!!\n");
		break;

	case SYS_HPD:
		#if 1//GETDPCD
		iTE6505_GetDPCD(it6505);
		iTE6505_ParseDPCD(it6505);
		#endif
		
		it6505->cntfsm=TRAINFAILCNT;// training fail TRAINFAILCNT times,then change to HPD to restart.
		printk("will Train %s %d lanes\n", it6505->hbr?"HBR":"LBR", it6505->lane);
		dptx_sys_chg(it6505, SYS_AUTOTRAIN);
		break;

	case SYS_AUTOTRAIN:
		dptx_output(it6505, it6505->hbr, it6505->lane, it6505->laneswap, it6505->EnSSC, it6505->EnhFrame);
		
		for(count=0;count<FLAGTRAINDOWN;count++)
		{
			msleep(1);
			dptxrd(it6505, 0x0E, &temp3);
			if(temp3&0x10)
				break;
		}//wait for train down flag
		
		dptx_sys_chg(it6505, SYS_WAIT);
		break;

	case SYS_WAIT:

		ret = dptxrd(it6505, 0x0E, &value);

		if(value & 0x10)
		{
			printk("Auto Link Training Success ...\n");
			printk("Link State : 0x%X\n", value & 0x1F);
#if ENAUD
		iTE6505_SetAudio(it6505, it6505->AudSel, it6505->AudType, it6505->AudFs, it6505->AudCh);
#endif
		printk("[IT6505]FSM dptx[CurrChip].VidStable_Done=%02x ...\n",it6505->vidstable_done);
		printk("[IT6505]Config ENHDCP ...\n");
		if(it6505->CP_Ready)
		{
			printk("[IT6505]Sink CP_Ready:%02x sink support HDCP ...\n",it6505->CP_Ready);
			dptx_sys_chg(it6505, SYS_ReHDCP);
		}
		else
		{
			printk("[IT6505]Sink CP_Ready:%02x sink not support HDCP ...\n",it6505->CP_Ready);
			dptx_sys_chg(it6505, SYS_NOROP);
		}
		}
		else
		{
			dptxrd(it6505, 0x0D, &temp2);
			dptxrd(it6505, 0x0E, &temp1);
			printk("Auto Link Training fail step %d, reg0E:0x%x, reg0D:0x%x !!!\n\n", it6505->cntfsm, value, temp2);
			if(it6505->cntfsm > 0)
			{
				it6505->cntfsm--;
				dptx_sys_chg(it6505, SYS_AUTOTRAIN);
			}
			else
			{
				printk("Auto Link Training Fail 0x%x times sys will change to SYS_HPD!!! REG0E:0x%x\n\n",TRAINFAILCNT,value);
				dptx_dpcdwr(it6505, 0x102, 0x00);
				dptx_sys_chg(it6505, SYS_HPD);
			}
		}
		break;

	case SYS_ReHDCP:
		msleep(600);
		iTE6505_EnableHDCP(it6505);
		//delay1ms(200);
		msleep(200);
		printk("SYS_ReHDCP end !!\n");
		break;

	case SYS_NOROP:
		// printk("sys_state is changing to SYS_NOROP!!\n");
		break;

	default:
		printk("sys_state is changing to unknow_state!!\n");
		break;
	}

	printk("dptx_sys_fsm end!!\n");

}

/*
static void it6505_poweron(struct it6505 *it6505)
{
	struct it6505_platform_data *pdata = &it6505->pdata;

	printk("[it6505_poweron00]\n");

	if (WARN_ON(it6505->powered))
		return;

	printk("[it6505_poweron11]\n");

	usleep_range(10000, 20000);
	gpiod_set_value_cansleep(pdata->gpiod_reset, 0);
	usleep_range(1000, 2000);
	gpiod_set_value_cansleep(pdata->gpiod_reset, 1);
	usleep_range(10000, 20000);

	dptx_init(it6505);

	it6505->powered = true;
}

static void it6505_poweroff(struct it6505 *it6505)
{
	struct it6505_platform_data *pdata = &it6505->pdata;

	printk("[it6505_poweroff]\n");

	gpiod_set_value_cansleep(pdata->gpiod_reset, 0);

	kfree(it6505->edid);

	it6505->powered = false;
}
*/
static irqreturn_t it6505_hpd_threaded_handler(int irq, void *data)
{
	struct it6505 *it6505 = data;

	printk("[it6505_hpd_threaded_handler]  start\n");

	mutex_lock(&it6505->lock);

#if 0
	if (!gpiod_get_value(it6505->pdata.gpiod_hpd)) {
		/* Cable is pulled, power on the chip */
		if (!it6505->powered)
			it6505_poweron(it6505);
	} else {
		if (it6505->powered)
			it6505_poweroff(it6505);
	}
#endif
	/*
	err = it6505_enable_interrupts(it6505);
	if (err)
		DRM_ERROR("Failed to enable interrupts: %d\n", err);
	*/

	printk("[it6505_hpd_threaded_handler]  hpd status = %d\n", gpiod_get_value(it6505->pdata.gpiod_hpd));

	if (it6505->hpd_status != gpiod_get_value(it6505->pdata.gpiod_hpd)) {
		drm_helper_hpd_irq_event(it6505->connector.dev);
		it6505->hpd_status = gpiod_get_value(it6505->pdata.gpiod_hpd);
	}

	mutex_unlock(&it6505->lock);

	printk("[it6505_hpd_threaded_handler]  end\n");

	return IRQ_HANDLED;
}

void HPD_IRQ(struct it6505 *it6505)
{
	unsigned int dpcd200, dpcd201, dpcd202, dpcd203, dpcd204, dpcd205, auxbusycnt, AuxBusy, value;
	int ret;
	
	dpcd200=dptx_dpcdrd(it6505, 0x200);
	dpcd201=dptx_dpcdrd(it6505, 0x201);
	dpcd202=dptx_dpcdrd(it6505, 0x202);
	dpcd203=dptx_dpcdrd(it6505, 0x203);
	dpcd204=dptx_dpcdrd(it6505, 0x204);
	dpcd205=dptx_dpcdrd(it6505, 0x205);

	printk("HPD_IRQ  dpcd200 = 0x%x \n", dpcd200);
	printk("HPD_IRQ  dpcd201 = 0x%x \n", dpcd201);
	printk("HPD_IRQ  dpcd202 = 0x%x \n", dpcd202);
	printk("HPD_IRQ  dpcd203 = 0x%x \n", dpcd203);
	printk("HPD_IRQ  dpcd204 = 0x%x \n", dpcd204);
	printk("HPD_IRQ  dpcd205 = 0x%x \n", dpcd205);

	 if(dpcd201&0x04) 
	 {
	 	ret =  dptxrd(it6505, 0x38, &value);
		if(value & 0x01) {

			it6505->bstatus = dptx_dpcdrd(it6505, 0x68029);

			if(it6505->CP_Done)
				printk("Received CP_IRQ when CP_Done = '1', Current bstatus = 0x%X \n\n", it6505->bstatus);
			else
				printk("Received CP_IRQ when CP_Done = '0' \n\n");

			if(!it6505->CP_Done || it6505->bstatus&0x04) {
//              idle(5000);
				printk("Trigger CP_IRQ to HDCP Engine \n");

				dptxset(it6505, 0x39, 0x02, 0x02);

				auxbusycnt = 0;
				do{
					//delay1ms(1);
					usleep_range(1000, 1500);
					
					auxbusycnt++;
					ret =  dptxrd(it6505, 0x2B, &value);
					AuxBusy = (value & 0x20)>>5;
				} while(AuxBusy == 1 && auxbusycnt < 20);


				if(AuxBusy) {
					printk("HDCP AUX Busy TimeOut !!!");
				}
				else {
					//delay1ms(1000);  // add 1 sec delay
					msleep(1000);
					dptxrd(it6505, 0x55, &it6505->bstatus);
					printk("Link Integrity Failure = %d \n", (it6505->bstatus&0x04)>>2);
					printk("R0' Available = %d \n", (it6505->bstatus&0x02)>>1);
					printk("KSV List Ready = %d \n\n", (it6505->bstatus&0x01));
				}
			}
		}
	 }
	
	if((dpcd204&0x80)==0x80) {
		if((it6505->lane==1 && (dpcd202&0x04)!=0x04) ||
			(it6505->lane==2 && (dpcd202&0x44)!=0x44) ||
			(it6505->lane==4 && ((dpcd202&0x44)!=0x44 || (dpcd203&0x44)!=0x44)) ||
			(it6505->lane==1 && (dpcd203&0x40)!=0x40) ||
			(it6505->lane==2 && (dpcd203&0x44)!=0x44) ||
			(it6505->lane==4 && ((dpcd203&0x44)!=0x44 || (dpcd202&0x44)!=0x44)) ||
			(dpcd204&0x01)!=0x01) {

				printk("\n\nLink Re-Training ...\n\n");
				dptxset(it6505, 0xD3, 0x30, 0x30);
				dptxset(it6505, 0xE8, 0x33, 0x00);
				//delay1ms(500);
				msleep(500);
				dptx_sys_chg(it6505, SYS_HPD);
				#if 1//(MODE==MODE_INT)
				if(it6505->CP_Ready){
					DRM_INFO("[IT6505]iTE6505_dptx_irq_INT:Sink CP_Ready:%d sink support HDCP ...\n",it6505->CP_Ready);
					while(it6505->states != SYS_ReHDCP) {
						dptx_sys_fsm(it6505);
						if(it6505->states == SYS_UNPLUG)
							break;
					}
					dptx_sys_fsm(it6505);
				}
				else{
					DRM_INFO("[IT6505]iTE6505_dptx_irq_INT:Sink CP_Ready:%d sink not support HDCP ...\n",it6505->CP_Ready);
					while(it6505->states != SYS_NOROP) {
						dptx_sys_fsm(it6505);
						if(it6505->states == SYS_UNPLUG)
							break;
					}
				}
				#endif
				return;
		}
	}	
}

void it6505_dptx_irq(struct it6505 *it6505)
{
	unsigned int reg06, reg07, reg08, reg0d;
	int ret;
	unsigned int rddata;

	ret = dptxrd(it6505, 0x06, &reg06);
	ret = dptxrd(it6505, 0x07, &reg07);
	ret = dptxrd(it6505, 0x08, &reg08);
	ret = dptxrd(it6505, 0x0d, &reg0d);

	ret = dptxwr(it6505, 0x06, reg06);
	ret = dptxwr(it6505, 0x07, reg07);
	ret = dptxwr(it6505, 0x08, reg08);

	printk("[it6505_dptx_irq]  reg06 = 0x%x\n", reg06);
	printk("[it6505_dptx_irq]  reg07 = 0x%x\n", reg07);
	printk("[it6505_dptx_irq]  reg08 = 0x%x\n", reg08);
	printk("[it6505_dptx_irq]  reg0d = 0x%x\n", reg0d);

	if(reg06!=0) {
		if(reg06&0x01) {   //hpd pin status change
			DRM_INFO("HPD Change Interrupt ...\n");
			ret = dptxrd(it6505, 0x0D, &rddata);
			if(rddata & 0x02) {
				/* if(it6505->states==SYS_UNPLUG) */ {
					u8 ec_mux_info;
                	cros_ec_mux_info_get(it6505->cros_ec, EC_CMD_USB_PD_MUX_INFO, NULL, 0, &ec_mux_info,      1);
                it6505->laneswap = !!(ec_mux_info & USB_PD_MUX_POLARITY_INVERTED);
					dptx_sys_chg(it6505, SYS_HPD);
					dptx_sys_fsm(it6505);
					DRM_INFO("[IT6505]iTE6505_dptx_irq_INT:Config ENHDCP ...\n");
				if(it6505->CP_Ready){
					DRM_INFO("[IT6505]iTE6505_dptx_irq_INT:Sink CP_Ready:%d sink support HDCP ...\n",it6505->CP_Ready);
					while(it6505->states != SYS_ReHDCP){
						dptx_sys_fsm(it6505);
						if(it6505->states == SYS_UNPLUG)
							break;
					}
					dptx_sys_fsm(it6505);
				}
				else{
					DRM_INFO("[IT6505]iTE6505_dptx_irq_INT:Sink CP_Ready:%d sink not support HDCP ...\n",it6505->CP_Ready);
					while(it6505->states != SYS_NOROP){
						dptx_sys_fsm(it6505);
						if(it6505->states == SYS_UNPLUG)
							break;
					}
				}
				}
			} else {
				dptx_sys_chg(it6505, SYS_UNPLUG);
			}
		}
		
		if(reg06&0x02) {
			DRM_INFO("HPD IRQ Interrupt ...\n\n");	 
			HPD_IRQ(it6505);
		}

		if(reg06 & 0x04){
			ret = dptxrd(it6505, 0x0D, &rddata);
		 
			if((rddata & 0x04)>>2){
				DRM_INFO("Video Stable On Interrupt ...\n");
				it6505->vidstable_done=1;
				DRM_INFO("[IT6505]Set it6505->vidstable_done=0x%x ...\n",it6505->vidstable_done);
			}
			else{
				DRM_INFO("Video Stable Off Interrupt ...\n");
				it6505->vidstable_done=0;
				DRM_INFO("[IT6505]Set it6505->vidstable_done=0x%x ...\n",it6505->vidstable_done);
			}
		 }

		 if(reg06&0x08) {
			 DRM_INFO("HDCP Authentication Fail Interrupt ...\n\n");
			 DRM_INFO("HDCP retry!!!! ...\n\n");
			 it6505->CP_Done = 0;
			 DRM_INFO("[IT6505]Set it6505->CP_Done=0x%x ...\n",it6505->CP_Done);
			 dptx_sys_fsm(it6505);
		 }
		
		 if(reg06&0x10) {
			 DRM_INFO("HDCP Authentication Done Interrupt ...\n\n");
			 it6505->CP_Done=1;
			 DRM_INFO("[IT6505]Set it6505->CP_Done=0x%x ...\n",it6505->CP_Done);
			 dptx_sys_chg(it6505, SYS_NOROP);
		 }
	 }

	 if(reg07){
		 if(reg07 & 0x01)
			 DRM_INFO("AUX Channel PC Request Fail Interrupt)...\n");

		 if(reg07 & 0x02)
			 DRM_INFO("HDCP KSV List Check Interrupt ... \n");

		 if(reg07 & 0x04){
			 DRM_INFO("Audio FIFO OverFlow Interrupt ...\n");
			 dptxset(it6505, 0xD3, 0x20, 0x20);
			 dptxset(it6505, 0xE8, 0x22, 0x00);

			 dptxset(it6505, 0xB8, 0x80, 0x80);
			 dptxset(it6505, 0xB8, 0x80, 0x00);
		 #if ENAUD
			 iTE6505_SetAudio(it6505, it6505->AudSel, it6505->AudType, it6505->AudFs, it6505->AudCh);
		 #endif
		}
	}

	if(reg08!=0) {
		if(reg08&0x10) {
			DRM_INFO("Link Training Fail Interrupt ...\n");
			dptx_sys_chg(it6505, SYS_AUTOTRAIN);//)restart)training.
			if(it6505->CP_Ready){
				DRM_INFO("[IT6505]iTE6505_dptx_irq_INT:Sink CP_Ready:%d sink support HDCP ...\n",it6505->CP_Ready);
				while(it6505->states != SYS_ReHDCP) {
					dptx_sys_fsm(it6505);
					if(it6505->states == SYS_UNPLUG)
						break;
				}
				dptx_sys_fsm(it6505);
			}
			else{
				DRM_INFO("[IT6505]iTE6505_dptx_irq_INT:Sink CP_Ready:%d sink not support HDCP ...\n",it6505->CP_Ready);
				while(it6505->states != SYS_NOROP) {
					dptx_sys_fsm(it6505);
					if(it6505->states == SYS_UNPLUG)
						break;
				}
			}
		}

		if(reg08&0x80) {
			DRM_INFO("IO Latch FIFO OverFlow Interrupt ...\n");

			dptxset(it6505, 0x61, 0x02, 0x02);
			dptxset(it6505, 0x61, 0x02, 0x00);
		}
	} 
}


static void it6505_bridge_enable(struct drm_bridge *bridge)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);

	printk("it6505_bridge_enable\n");

	it6505_initfsm(it6505);

	dptx_sys_chg(it6505, SYS_UNPLUG);

	it6505_dptx_irq(it6505);

	iTE6505_INT_mask(it6505);
	printk("it6505_bridge_enable end\n");
}

static void it6505_bridge_disable(struct drm_bridge *bridge)
{
	struct it6505 *it6505 = bridge_to_it6505(bridge);

	printk("it6505_bridge_disable\n");

	dptxwr(it6505, 0x09, 0);
	dptxwr(it6505, 0x0A, 0);
	dptxwr(it6505, 0x0B, 0);
}

static const struct drm_bridge_funcs it6505_bridge_funcs = {
	.attach = it6505_bridge_attach, 
	.mode_valid = it6505_bridge_mode_valid, 
	.disable = it6505_bridge_disable, 
	.mode_set = it6505_bridge_mode_set, 
	.enable = it6505_bridge_enable, 
};

static irqreturn_t it6505_intp_threaded_handler(int unused, void *data)
{
	struct it6505 *it6505 = data;

	printk("[it6505_intp_threaded_handler]  start\n");

	mutex_lock(&it6505->lock);

	it6505_dptx_irq(it6505);

	mutex_unlock(&it6505->lock);

	printk("[it6505_intp_threaded_handler]	end\n");

	return IRQ_HANDLED;
}

static int it6505_init_pdata(struct it6505 *it6505)
{
	struct it6505_platform_data *pdata = &it6505->pdata;
	struct device *dev = &it6505->client->dev;

	/* 1.0V digital core power regulator  */
	pdata->pwr18 = devm_regulator_get(dev, "pwr18");
	if (IS_ERR(pdata->pwr18)) {
		DRM_ERROR("pwr18 regulator not found\n");
		return PTR_ERR(pdata->pwr18);
	}

	pdata->ovdd = devm_regulator_get(dev, "ovdd");
	if (IS_ERR(pdata->ovdd)) {
		DRM_ERROR("ovdd regulator not found\n");
		return PTR_ERR(pdata->ovdd);
	}

	/* GPIO for HPD */
	pdata->gpiod_hpd = devm_gpiod_get(dev, "hpd", GPIOD_IN);
	if (IS_ERR(pdata->gpiod_hpd))
		return PTR_ERR(pdata->gpiod_hpd);

	/* GPIO for chip reset */
	pdata->gpiod_reset = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);

	return PTR_ERR_OR_ZERO(pdata->gpiod_reset);
}

static int __spi_of_device_match(struct device *dev, void *data)
{
	return dev->of_node == data;
}

/* must call put_device() when done with returned spi_device device */
static struct spi_device *of_find_spi_device_by_node(struct device_node *node)
{
	struct device *dev = bus_find_device(&spi_bus_type, NULL, node,
						__spi_of_device_match);
	return dev ? to_spi_device(dev) : NULL;
}

static int it6505_i2c_probe(struct i2c_client *client, 
			const struct i2c_device_id *id)
{
	struct it6505 *it6505;
	struct it6505_platform_data *pdata;
	struct cros_ec_device *cros_ec;
	struct spi_device *cros_pdev;
	struct device_node *cros_ec_node;
	int err = 0; 

	it6505 = devm_kzalloc(&client->dev, sizeof(*it6505), GFP_KERNEL);
	if (!it6505)
		return -ENOMEM;

	mutex_init(&it6505->lock);

	cros_ec_node = of_parse_phandle(client->dev.of_node, "cros-ec", 0);

	printk("xxxxxxxxxxxxxxxxxxx000 cros_ec_node 0x%x\n", cros_ec_node);

	if (cros_ec_node == NULL) {
		dev_warn(&client->dev, "Waiting for cros_ec node\n");
		return -EPROBE_DEFER;
	}

	cros_pdev = of_find_spi_device_by_node(cros_ec_node);
	if (cros_pdev == NULL) {
		dev_warn(&client->dev, "Waiting for cros_ec devide\n");
		of_node_put(cros_ec_node);
		return -EPROBE_DEFER;
	}

	cros_ec = dev_get_drvdata(&cros_pdev->dev);

	pdata = &it6505->pdata;

	it6505->bridge.of_node = client->dev.of_node;
	it6505->client = client;
	it6505->cros_ec = cros_ec;
	i2c_set_clientdata(client, it6505);

	if (it6505->cros_ec == NULL)
		printk("xxxxxxxxxxxxxxxxxxx it6505->cros_ec = NULL\n");
	else
		printk("xxxxxxxxxxxxxxxxxxx it6505->cros_ec != NULL point 0x%x\n", cros_ec);

	err = it6505_init_pdata(it6505);
	if (err) {
		DRM_ERROR("Failed to initialize pdata: %d\n", err);
		goto exit;
	}

	it6505->regmap = devm_regmap_init_i2c(client, 
					     &it6505_bridge_regmap_config);
	if (IS_ERR(it6505->regmap)) {
		DRM_ERROR("regmap i2c init failed\n");
		return PTR_ERR(it6505->regmap);
	}

	pdata->hpd_irq = gpiod_to_irq(pdata->gpiod_hpd);
	DRM_INFO("get HPD IRQ: %d\n", pdata->hpd_irq);
	if (pdata->hpd_irq < 0) {
		DRM_ERROR("Failed to get HPD IRQ: %d\n", pdata->hpd_irq);
		return -ENODEV;
	}

	pdata->intp_irq = client->irq;
	DRM_INFO("get 6505: %d\n", pdata->intp_irq);
	if (!pdata->intp_irq) {
		DRM_ERROR("Failed to get CABLE_DET and INTP IRQ\n");
		return -ENODEV;
	}

	err = devm_request_threaded_irq(&client->dev, pdata->hpd_irq, NULL, 
					it6505_hpd_threaded_handler, 
					IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING | IRQF_ONESHOT, 
					"it6505-hpd", it6505);
	if (err) {
		DRM_ERROR("Failed to request CABLE_DET threaded IRQ: %d\n", 
			  err);
		goto exit;
	}

	err = devm_request_threaded_irq(&client->dev, pdata->intp_irq, NULL, 
					it6505_intp_threaded_handler, 
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT, 
					"it6505-intp", it6505);
	if (err) {
		DRM_ERROR("Failed to request INTP threaded IRQ: %d\n", err);
		goto exit;
	}

	if (pdata->pwr18) {
		err = regulator_enable(pdata->pwr18);
		if (err) {
			DRM_ERROR("Failed to enable pwr18 regulator: %d\n", 
				  err);
			goto exit;
		}
	}

	if (pdata->ovdd) {
		err = regulator_enable(pdata->ovdd);
		if (err) {
			DRM_ERROR("Failed to enable ovdd regulator: %d\n", 
				  err);
			goto exit;
		}
	}

	dptx_init(it6505);

	it6505->powered = true;

	it6505->bridge.funcs = &it6505_bridge_funcs;

	drm_bridge_add(&it6505->bridge);

	printk("[it6505_i2c_probe] Suss \n");
	return 0;

exit:
	return err;

}

static int it6505_remove(struct i2c_client *client)
{
	struct it6505 *it6505 = i2c_get_clientdata(client);

	drm_bridge_remove(&it6505->bridge);

	kfree(it6505->edid);
	printk("it6505_remove\n");
	return 0;
}

static const struct i2c_device_id it6505_id[] = {
	{ "it6505", 0 }, 
	{ /* sentinel */ }
};

MODULE_DEVICE_TABLE(i2c, it6505_id);

static const struct of_device_id it6505_of_match[] = {
	{ .compatible = "ite, it6505"}, 
	{ }, 
};

struct i2c_driver it6505_i2c_driver = {
	.driver = {
		.name = "it6505_dptx", 
		.owner = THIS_MODULE, 
		.of_match_table = it6505_of_match, 
	}, 
	.probe = it6505_i2c_probe, 
	.remove = it6505_remove, 
	.id_table = it6505_id, 
};
module_i2c_driver(it6505_i2c_driver);

MODULE_AUTHOR("Jitao Shi <jitao.shi@mediatek.com>");
MODULE_DESCRIPTION("IT6505 DisplayPort Transmitter driver");
MODULE_LICENSE("GPL v2");
