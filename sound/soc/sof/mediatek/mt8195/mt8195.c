// SPDX-License-Identifier: (GPL-2.0-only OR BSD-3-Clause)
//
// Copyright(c) 2021 Mediatek Inc. All rights reserved.
//
// Author: YC Hung <yc.hung@mediatek.com>
//

/*
 * Hardware interface for audio DSP on mt8195
 */

#include <linux/firmware.h>
#include <linux/of_platform.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/pm_domain.h>
#include <linux/delay.h>

#include <linux/module.h>
#include <sound/sof.h>
#include <sound/sof/xtensa.h>
#include "../adsp_pm.h"
#include "../adsp_ipc.h"
#include "../adsp_helper.h"
#include "mt8195.h"
#include "mt8195-clk.h"
#include "../../ops.h"
#include "../../sof-audio.h"

int trace_boot_event;
static struct adsp_chip_info *adsp_info;

static struct snd_soc_acpi_mach sof_mt8195_mach = {
	.id = "819501",
	.drv_name = "mt8195_mt6359_rt1019_rt5682",
	.sof_tplg_filename = "sof-mt8195-mt6359-rt1019-rt5682.tplg",
};

static void *get_adsp_chip_data(void)
{
	return (void *)adsp_info;
}

void __iomem *get_adsp_reg_base(void)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return NULL;

	return adsp->va_cfgreg;
}
EXPORT_SYMBOL(get_adsp_reg_base);

void __iomem *get_mbox_reg_base(u32 id)
{
	struct adsp_chip_info *adsp;

	adsp = get_adsp_chip_data();
	if (!adsp)
		return NULL;

	if (id >= DSP_MBOX_NUM)
		return NULL;

	return adsp->va_mboxreg[id];
}
EXPORT_SYMBOL(get_mbox_reg_base);

static int mt8195_get_mailbox_offset(struct snd_sof_dev *sdev)
{
	return MBOX_OFFSET;
}

static int mt8195_get_window_offset(struct snd_sof_dev *sdev, u32 id)
{
	return MBOX_OFFSET;
}

static void mt8195_get_reply(struct snd_sof_dev *sdev)
{
	struct snd_sof_ipc_msg *msg = sdev->msg;
	struct sof_ipc_reply reply;
	int ret = 0;

	if (!msg) {
		dev_warn(sdev->dev, "unexpected ipc interrupt\n");
		return;
	}

	/* get reply */
	sof_mailbox_read(sdev, sdev->host_box.offset, &reply, sizeof(reply));

	if (reply.error < 0) {
		memcpy(msg->reply_data, &reply, sizeof(reply));
		ret = reply.error;
	} else {
		/* reply has correct size? */
		if (reply.hdr.size != msg->reply_size) {
			dev_err(sdev->dev, "error: reply expected %zu got %u bytes\n",
				msg->reply_size, reply.hdr.size);
			ret = -EINVAL;
		}

		/* read the message */
		if (msg->reply_size > 0)
			sof_mailbox_read(sdev, sdev->host_box.offset,
					 msg->reply_data, msg->reply_size);
	}

	msg->reply_error = ret;
}

static void mt8195_dsp_handle_reply(struct mtk_adsp_ipi *ipi)
{
	struct adsp_priv *priv = adsp_ipi_get_data(ipi);
	unsigned long flags;

	spin_lock_irqsave(&priv->sdev->ipc_lock, flags);
	mt8195_get_reply(priv->sdev);
	snd_sof_ipc_reply(priv->sdev, 0);
	spin_unlock_irqrestore(&priv->sdev->ipc_lock, flags);
}

static void mt8195_dsp_handle_request(struct mtk_adsp_ipi *ipi)
{
	struct adsp_priv *priv = adsp_ipi_get_data(ipi);
	u32 p; /* panic code */

	/* Read the message from the debug box. */
	sof_mailbox_read(priv->sdev, priv->sdev->debug_box.offset + 4,
			 &p, sizeof(p));

	/* Check to see if the message is a panic code 0x0dead*** */
	if ((p & SOF_IPC_PANIC_MAGIC_MASK) == SOF_IPC_PANIC_MAGIC) {
		snd_sof_dsp_panic(priv->sdev, p);
	} else {
		snd_sof_ipc_msgs_rx(priv->sdev);

		/* tell DSP cmd is done */
		adsp_ipi_send(priv->sdev, ADSP_IPI_MBOX_RSP, ADSP_IPI_OP_RSP);
	}
}

static void mt8195_dsp_handle_debug_message(struct mtk_adsp_ipi *ipi)
{
	trace_boot_event = *(u32 *)DSP_MBOX_OUT_MSG0(2);
}

static struct mtk_adsp_ipi_ops mt8195_ipi_dsp_reply = {
	.handle_recv		= mt8195_dsp_handle_reply,
};

static struct mtk_adsp_ipi_ops mt8195_ipi_dsp_request = {
	.handle_recv		= mt8195_dsp_handle_request,
};

static struct mtk_adsp_ipi_ops mt8195_debug_dsp_message = {
	.handle_recv		= mt8195_dsp_handle_debug_message,
};

static int mt8195_ipi_init(struct snd_sof_dev *sdev)
{
	int ret;

	ret = adsp_mbox_init(sdev);
	if (ret < 0) {
		dev_err(sdev->dev, "error: failed to init adsp ipi device:%d\n",
			ret);
		return ret;
	}

	adsp_ipi_request(sdev, 0, &mt8195_ipi_dsp_reply);
	adsp_ipi_request(sdev, 1, &mt8195_ipi_dsp_request);
    adsp_ipi_request(sdev, 2, &mt8195_debug_dsp_message);
	return ret;
}

static int mt8195_send_msg(struct snd_sof_dev *sdev,
			   struct snd_sof_ipc_msg *msg)
{
	sof_mailbox_write(sdev, sdev->host_box.offset, msg->msg_data,
			  msg->msg_size);

	adsp_ipi_send(sdev, ADSP_IPI_MBOX_REQ, ADSP_IPI_OP_REQ);

	return 0;
}

static int platform_parse_resource(struct platform_device *pdev, void *data)
{
	int ret = 0;
	struct resource *res;
	struct resource resource;
	struct device_node *mem_region;
	struct device *dev = &pdev->dev;
	struct adsp_chip_info *adsp = data;
	int i = 0;

	res = &resource;
	mem_region = of_parse_phandle(dev->of_node, "memory-region", 0);
	if (!mem_region) {
		dev_info(dev, "no 'memory-region' phandle\n");
		return -ENODEV;
	}
	ret = of_address_to_resource(mem_region, 0, res);
	if (ret) {
		dev_info(dev, "of_address_to_resource failed\n");
		return ret;
	}

	adsp->pa_dram = (phys_addr_t)res->start;
	adsp->dramsize = (u32)resource_size(res);

	if (((u32)adsp->pa_dram) & 0x1000) {
		dev_info(dev, "adsp memory(0x%x) is not 4K-aligned\n",
			 (u32)adsp->pa_dram);
		return -EINVAL;
	}

	if (adsp->dramsize < TOTAL_SIZE_SHARED_DRAM_FROM_TAIL) {
		dev_info(dev, "adsp memroy(0x%x) is not enough for share\n",
			 (u32)adsp->dramsize);
		return -EINVAL;
	}

	dev_info(dev, "[ADSP] dram pbase=%pa, dramsize=0x%x\n",
		 &adsp->pa_dram,
		 adsp->dramsize);

	/* Parse CFG base */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res) {
		dev_info(dev, "no ADSP-CFG register resource\n");
		return -ENXIO;
	}
	/* remap for DSP register accessing */
	adsp->va_cfgreg = devm_ioremap_resource(dev, res);
	if (IS_ERR(adsp->va_cfgreg))
		return PTR_ERR(adsp->va_cfgreg);

	adsp->pa_cfgreg = (phys_addr_t)res->start;
	adsp->cfgregsize = (u32)resource_size(res);

	dev_info(dev, "[ADSP] cfgreg-vbase=%p, cfgregsize=0x%x\n",
		 adsp->va_cfgreg, adsp->cfgregsize);

	/* Parse SRAM */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	if (!res) {
		dev_info(dev, "no SRAM resource\n");
		return -ENXIO;
	}
	adsp->pa_sram = (phys_addr_t)res->start;
	adsp->srammsize = (u32)resource_size(res);
	if (adsp->srammsize < TOTAL_SIZE_SHARED_SRAM_FROM_TAIL) {
		dev_info(dev, "adsp SRAM(0x%x) is not enough for share\n",
			 (u32)adsp->srammsize);
		return -EINVAL;
	}

	dev_info(dev, "[ADSP] sram pbase=%pa,0x%x\n", &adsp->pa_sram,
		 adsp->srammsize);

	/* Parse MBOX base */
	for (i = 0; i < DSP_MBOX_NUM; i++) {
		res = platform_get_resource(pdev, IORESOURCE_MEM, 2 + i);
		if (!res) {
			dev_err(dev, "no MBOX resource %d\n", i);
			return -ENXIO;
		}

		adsp->pa_mboxreg[i] = (phys_addr_t)res->start;
		adsp->va_mboxreg[i] = devm_ioremap_resource(dev, res);
		if (IS_ERR(adsp->va_mboxreg[i]))
			return PTR_ERR(adsp->va_mboxreg[i]);

		dev_info(dev, "[ADSP]MBOX%d pa_mboxreg:%pa, va_mboxreg:%p\n",
			 i, &adsp->pa_mboxreg[i], adsp->va_mboxreg[i]);
	}

	return ret;
}

/*  Init the basic DSP DRAM address */
static int adsp_memory_remap_init(struct device *dev)
{
	int err = 0;
	void __iomem *vaddr_emi_map;
	struct adsp_chip_info *adsp;
	int offset;

	adsp = get_adsp_chip_data();
	dev_info(dev, "%s: 0x%llx\n", __func__, adsp->pa_dram);

	if (!adsp)
		return -EBUSY;

	vaddr_emi_map = devm_ioremap(dev, DSP_EMI_MAP_ADDR, 0x4);
	if (!vaddr_emi_map) {
		dev_err(dev, "error: failed to ioremap emi map base 0x%x\n",
			DSP_EMI_MAP_ADDR);
		return -ENOMEM;
	}

	offset = adsp->pa_dram - DRAM_PHYS_BASE_FROM_DSP_VIEW;
	adsp->dram_offset  =  offset;
	offset >>= 12;
	dev_info(dev, "adsp->pa_dram %llx, offset 0x%x\n", adsp->pa_dram,
		 offset);
	WARN_ON(offset < 0);
	writel(offset, vaddr_emi_map);
	dev_info(dev, "After vaddr_emi_map 0x%x\n", readl(vaddr_emi_map));

	return err;
}

static int adsp_shared_base_ioremap(struct platform_device *pdev, void *data)
{
	int ret = 0;
	u32 shared_size;
	struct device *dev = &pdev->dev;
	struct adsp_chip_info *adsp = data;

	/* remap shared-dram base to be non-cachable */
	shared_size = TOTAL_SIZE_SHARED_DRAM_FROM_TAIL;
	//adsp->pa_shared_dram = adsp->pa_dram + DSP_DRAM_SIZE ;
	adsp->pa_shared_dram = adsp->pa_dram + adsp->dramsize - shared_size;
	if (adsp->va_dram) {
		adsp->shared_dram = adsp->va_dram + DSP_DRAM_SIZE - shared_size;
	} else {
		adsp->shared_dram = devm_ioremap(dev, adsp->pa_shared_dram,
						 shared_size);
		if (!adsp->shared_dram) {
			dev_info(dev, "ioremap failed at line %d\n", __LINE__);
			ret = -ENOMEM;
			goto tail;
		}
	}
	dev_info(dev, "[ADSP] shared-dram vbase=%p, phy addr :%llx,  size=0x%x\n",
		 adsp->shared_dram, adsp->pa_shared_dram, shared_size);
tail:
	return ret;
}

static int mt8195_run(struct snd_sof_dev *sdev)
{
	u32 adsp_bootup_addr;
	int ret = 0;

	adsp_bootup_addr = SRAM_PHYS_BASE_FROM_DSP_VIEW;
	dev_info(sdev->dev, "[ADSP] HIFIxDSP boot from base : 0x%08X\n",
		adsp_bootup_addr);
	hifixdsp_boot_sequence(adsp_bootup_addr);

	return ret;
}

/* TODO temp use, we hope a formal api can convert all the address */
static u32 dram_remap_to_dsp(u32 dram_addr)
{
	struct adsp_chip_info *adsp = get_adsp_chip_data();
	u32 dsp_dram_addr;

	dsp_dram_addr = dram_addr - adsp->dram_offset;

	return dsp_dram_addr;
}

static u32 dram_remap_to_ap(u32 dram_addr)
{
	struct adsp_chip_info *adsp = get_adsp_chip_data();
	u32 dsp_dram_addr;

	dsp_dram_addr = dram_addr + adsp->dram_offset;

	return dsp_dram_addr;
}

static int mt8195_dsp_probe(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);
	struct adsp_priv *priv;
	struct adsp_mem share_dram;
	int ret = 0, mailbox_type;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	sdev->pdata->hw_pdata = priv;
	priv->dev = sdev->dev;
	priv->sdev = sdev;
	dev_info(sdev->dev, "%s\n", __func__);

	priv->adsp = devm_kzalloc(&pdev->dev, sizeof(struct adsp_chip_info),
				  GFP_KERNEL);

	if (!priv->adsp)
		return -ENOMEM;

	adsp_info = priv->adsp;

	ret = platform_parse_resource(pdev, adsp_info);
	if (ret) {
		dev_err(sdev->dev, "platform_parse_resource failed\n");
		return ret;
	}

	ret = platform_parse_clock(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "platform_parse_clock failed\n");
		return -EINVAL;
	}

	pm_runtime_enable(&pdev->dev);
	pm_runtime_get_sync(&pdev->dev);

	ret = adsp_clock_on(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_clock_on fail!\n");
		goto err_pm_disable;

	}

	ret = adsp_sram_power_on(sdev->dev, true);
	if (ret) {
		dev_err(sdev->dev, "adsp_sram_power_on fail!\n");
		ret = -EINVAL;
		goto err_pm_disable;
	}

	ret =  adsp_memory_remap_init(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_memory_remap_init fail!\n");
		ret = -EINVAL;
		goto err_pm_disable;
	}

	ret = mt8195_ipi_init(sdev);
	if (ret < 0) {
		dev_err(sdev->dev, "error: failed to init adsp ipi:%d\n", ret);
		goto err_pm_disable;

	}

	sdev->bar[SOF_FW_BLK_TYPE_IRAM] = devm_ioremap(sdev->dev,
						       priv->adsp->pa_sram,
						       priv->adsp->srammsize);
	if (!sdev->bar[SOF_FW_BLK_TYPE_IRAM]) {
		dev_err(sdev->dev, "failed to ioremap base %pa size 0x%x\n",
			&priv->adsp->pa_sram, priv->adsp->srammsize);
		ret = -EINVAL;
		goto err_pm_disable;
	}

#ifdef ADSP_USE_DRAM
	sdev->bar[SOF_FW_BLK_TYPE_SRAM] = devm_ioremap_wc(sdev->dev,
							  priv->adsp->pa_dram,
							  priv->adsp->dramsize);
	if (!sdev->bar[SOF_FW_BLK_TYPE_SRAM]) {
		dev_err(sdev->dev, "failed to ioremap base %pa size 0x%x\n",
			&priv->adsp->pa_dram, priv->adsp->dramsize);
		ret = -EINVAL;
		goto err_pm_disable;
	}
	adsp_info->va_dram = sdev->bar[SOF_FW_BLK_TYPE_SRAM];
	mailbox_type = SOF_FW_BLK_TYPE_SRAM;
#else
	mailbox_type = SOF_FW_BLK_TYPE_IRAM;
#endif

	ret = adsp_shared_base_ioremap(pdev, adsp_info);
	if (ret) {
		dev_err(sdev->dev, "adsp_shared_base_ioremap fail!\n");
		ret = -EINVAL;
		goto err_pm_disable;
	}

	sdev->mmio_bar = mailbox_type;
	sdev->mailbox_bar = mailbox_type;

	/* set default mailbox offset for FW ready message */
	sdev->dsp_box.offset = mt8195_get_mailbox_offset(sdev);

	/* TODO temp use */
	priv->adsp2ap_addr = dram_remap_to_ap;
	priv->ap2adsp_addr = dram_remap_to_dsp;
	share_dram.phy_addr = priv->adsp->pa_shared_dram;
	share_dram.va_addr = (unsigned long long)priv->adsp->shared_dram;
	share_dram.vir_addr = (unsigned char *)priv->adsp->shared_dram;
	share_dram.size = SIZE_SHARED_DRAM_UL + SIZE_SHARED_DRAM_DL;

	ret = adsp_genpool_create(&priv->mem_pool, &share_dram);
	if (ret) {
		dev_err(sdev->dev, "adsp_genpool_create fail!\n");
		ret = -ENOMEM;
		goto err_pm_disable;
	}

err_pm_disable:
	pm_runtime_disable(&pdev->dev);

	return ret;
}

static int mt8195_dsp_remove(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);
	struct adsp_priv *priv = sdev->pdata->hw_pdata;

	dev_info(sdev->dev, "%s\n", __func__);

	adsp_clock_off(&pdev->dev);
	adsp_sram_power_on(&pdev->dev, false);
	pm_runtime_put_sync(&pdev->dev);
	adsp_genpool_destroy(&priv->mem_pool);
	return 0;
}

static int mt8195_dsp_suspend(struct snd_sof_dev *sdev, u32 target_state)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);

	dev_info(sdev->dev, "%s\n", __func__);

	/*stall and reset dsp*/
	hifixdsp_shutdown();

	/*turn off adsp clock*/
	adsp_clock_off(&pdev->dev);

	/*power down adsp sram*/
	adsp_sram_power_on(&pdev->dev, false);

	/* power down DSP */
	pm_runtime_put_sync(&pdev->dev);

	return 0;
}

static int mt8195_dsp_resume(struct snd_sof_dev *sdev)
{
	struct platform_device *pdev =
		container_of(sdev->dev, struct platform_device, dev);
	int ret = 0;

	dev_info(sdev->dev, "%s pm_runtime_enable\n", __func__);

	/* power on DSP */
	pm_runtime_get_sync(&pdev->dev);

	/*turn on adsp clock*/
	ret = adsp_clock_on(&pdev->dev);
	if (ret) {
		dev_err(sdev->dev, "adsp_clock_on fail!\n");
		return -EINVAL;
	}

	/*power on adsp sram*/
	ret = adsp_sram_power_on(sdev->dev, true);
	if (ret) {
		dev_err(sdev->dev, "[ADSP] adsp_sram_power_on fail!\n");
		return -EINVAL;
	}

	return ret;
}

/* mt8195 mapping between type and BAR idx */
static int mt8195_get_bar_index(struct snd_sof_dev *sdev, u32 type)
{
#ifndef ADSP_USE_DRAM
	if (type == SOF_FW_BLK_TYPE_SRAM)
		type = SOF_FW_BLK_TYPE_IRAM;
#endif
	return type;
}

static void mt8195_ipc_msg_data(struct snd_sof_dev *sdev,
				struct snd_pcm_substream *substream,
				void *p, size_t sz)
{
	sof_mailbox_read(sdev, sdev->dsp_box.offset, p, sz);
}

static int mt8195_ipc_pcm_params(struct snd_sof_dev *sdev,
				 struct snd_pcm_substream *substream,
				 const struct sof_ipc_pcm_params_reply *reply)
{
	return 0;
}

static void mt8195_machine_select(struct snd_sof_dev *sdev)
{
	struct snd_sof_pdata *sof_pdata = sdev->pdata;
	struct snd_soc_acpi_mach *mach;

	mach = &sof_mt8195_mach;
	if (!mach) {
		dev_warn(sdev->dev, "warning: No matching ASoC machine driver found\n");
		return;
	}

	sof_pdata->tplg_filename = mach->sof_tplg_filename;
	sof_pdata->machine = mach;

	/* get machine node and save it to mach->pdata */
	mach->pdata = of_get_child_by_name(sdev->dev->of_node, "sound");
	if (!mach->pdata)
		dev_warn(sdev->dev, "warning: get child machine node \"sound\" failed\n");
}

static struct snd_soc_dai_driver mt8195_dai[] = {
{
	.name = "SOF_DL2",
	.playback = {
		.channels_min = 1,
		.channels_max = 2,
	},
},
{
	.name = "SOF_DL3",
	.playback = {
		.channels_min = 1,
		.channels_max = 2,
	},
},
{
	.name = "SOF_UL4",
	.capture = {
		.channels_min = 1,
		.channels_max = 2,
	},
},
{
	.name = "SOF_UL5",
	.capture = {
		.channels_min = 1,
		.channels_max = 2,
	},
},
};

/* mt8195 ops */
struct snd_sof_dsp_ops sof_mt8195_ops = {
	/* probe and remove */
	.probe		= mt8195_dsp_probe,
	.remove		= mt8195_dsp_remove,
	/* DSP core boot */
	.run		= mt8195_run,

	/* Block IO */
	.block_read	= sof_block_read,
	.block_write	= sof_block_write,

	/* Module IO */
	.read64	= sof_io_read64,

	/* ipc */
	.send_msg	= mt8195_send_msg,
	.fw_ready	= sof_fw_ready,
	.get_mailbox_offset	= mt8195_get_mailbox_offset,
	.get_window_offset	= mt8195_get_window_offset,

	.ipc_msg_data	= mt8195_ipc_msg_data,
	.ipc_pcm_params	= mt8195_ipc_pcm_params,

	/* machine driver */
	.machine_select = mt8195_machine_select,
	.machine_register = sof_machine_register,

	/* module loading */
	.load_module	= snd_sof_parse_module_memcpy,
	.get_bar_index	= mt8195_get_bar_index,
	/* firmware loading */
	.load_firmware	= snd_sof_load_firmware_memcpy,

	/* dsp core power up/down */
	//.core_power_up = mt8195_dsp_power_up,
	//.core_power_down = mt8195_dsp_power_down,

	/* Debug information */
	//.dbg_dump = mt8195_dump,

	/* stream callbacks */
	.pcm_hw_params	= adsp_pcm_hw_params,
	.pcm_hw_free	= adsp_pcm_hw_free,

	/* Firmware ops */
	.arch_ops = &sof_xtensa_arch_ops,

	/* DAI drivers */
	.drv = mt8195_dai,
	.num_drv = ARRAY_SIZE(mt8195_dai),

	/* PM */
	.suspend		= mt8195_dsp_suspend,
	.resume			= mt8195_dsp_resume,

	/* ALSA HW info flags */
	.hw_info =	SNDRV_PCM_INFO_MMAP |
			SNDRV_PCM_INFO_MMAP_VALID |
			SNDRV_PCM_INFO_INTERLEAVED |
			SNDRV_PCM_INFO_PAUSE |
			SNDRV_PCM_INFO_NO_PERIOD_WAKEUP,
};
EXPORT_SYMBOL(sof_mt8195_ops);

MODULE_IMPORT_NS(SND_SOC_SOF_XTENSA);
MODULE_LICENSE("Dual BSD/GPL");
