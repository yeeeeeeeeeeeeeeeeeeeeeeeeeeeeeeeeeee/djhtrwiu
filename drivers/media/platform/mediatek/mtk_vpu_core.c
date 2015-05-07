/*
* Copyright (c) 2015 MediaTek Inc.
* Author: Andrew-CT Chen <andrew-ct.chen@mediatek.com>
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
#include <linux/clk.h>
#include <linux/firmware.h>
#include <linux/interrupt.h>
#include <linux/iommu.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>

#include "mtk_vpu_core.h"

#define MTK_VPU_DRV_NAME	"mtk_vpu"

#define INIT_TIMEOUT		(2000U) /* in ms */
#define FW_VERSION(a, b, c)	(((a) << 16) + ((b) << 8) + (c))
#define VPU_FW_VERSION		FW_VERSION(0, 1, 0)

/* vpu bank0 extended virtural address */
#define VPU_PMEM0_VIRT(vpu)	(vpu->mem.bank0.p_va)
#define VPU_DMEM0_VIRT(vpu)	(vpu->mem.bank0.d_va)
/* vpu bank0 extended phsyial address */
#define VPU_PMEM0_PHY(vpu)	(vpu->mem.bank0.p_pa)
#define VPU_DMEM0_PHY(vpu)	(vpu->mem.bank0.d_pa)
/* vpu bank0 extended iova address*/
#define VPU_PMEM0_IOVA(vpu)	(vpu->mem.bank0.p_iova)
#define VPU_DMEM0_IOVA(vpu)	(vpu->mem.bank0.d_iova)

#define VPU_CFG_WRITEL(dev, val, offset) writel(val,\
						dev->vpureg.cfg + offset)
#define VPU_CFG_READL(dev, offset)         readl(dev->vpureg.cfg + offset)
#define VPU_PTCM(dev)		(dev->vpureg.sram)
#define VPU_DTCM(dev)		(dev->vpureg.sram + VPU_DTCM_OFFSET)

#define VPU_PTCM_SIZE		(0x10000UL)	/* 64KB */
#define VPU_DTCM_SIZE		(0x10000UL)	/* 64KB */
#define VPU_DTCM_OFFSET		(0x18000UL)
#define VPU_EXT_P_SIZE		(0x100000UL)	/* 1MB */
#define VPU_EXT_D_SIZE		(0x200000UL)	/* 2MB */
#define VPU_P_FW_SIZE		(VPU_PTCM_SIZE + VPU_EXT_P_SIZE)
#define VPU_D_FW_SIZE		(VPU_DTCM_SIZE + VPU_EXT_D_SIZE)
#define SHARE_BUF_SIZE		48

#define VPU_P_FW		"vpu_p.bin"
#define VPU_D_FW		"vpu_d.bin"

#define VPU_BASE		(0x0)
#define VPU_PMEM_EXT0_ADDR	(0x000C)
#define VPU_PMEM_EXT1_ADDR	(0x0010)
#define VPU_TO_HOST		(0x001C)
#define VPU_DMEM_EXT0_ADDR	(0x0014)
#define VPU_DMEM_EXT1_ADDR	(0x0018)
#define HOST_TO_VPU		(0x0024)
#define VPU_WDT_REG		(0x0084)

#define VPU_IPC_INT		(1U<<8)

/* vpu firmware type */
enum vpu_fw {
	VPU_P_IND,
	VPU_D_IND,
};

/**
 * struct bank - VPU extended memory information
 *
 * @p_va:	the kernel virtual memory address of
 *		VPU extended program memory
 * @d_va:	the kernel virtual memory address of VPU extended data memory
 * @p_pa:	the physical memory address of VPU extended program memory
 * @d_pa:	the physical memory address of VPU extended data memory
 * @p_iova:	the iova memory address of VPU extended program memory
 * @d_iova:	the iova memory address of VPU extended data memory
 */
struct bank {
	void *p_va;
	void *d_va;
	dma_addr_t p_pa;
	dma_addr_t d_pa;
	dma_addr_t p_iova;
	dma_addr_t d_iova;
};

/**
 * struct vpu_mem - VPU extended bank memory
 *
 * @bank0:	extended bank0 memory
 * @bank1:	extended bank1 memory
 */
struct vpu_mem {
	struct bank bank0;
	struct bank bank1;
};

/**
 * struct vpu_regs - VPU SRAM and configuration registers
 *
 * @sram:	the register for VPU sram
 * @cfg:	the register for VPU configuration
 */
struct vpu_regs {
	void __iomem *sram;
	void __iomem *cfg;
	int irq;
};

/**
 * struct vpu_run - VPU initializated status
 *
 * @wq:	workqueue for VPU initializated status
 * @state:	VPU initializated status
 * @fw_ver:	VPU firmware version
 */
struct vpu_run {
	wait_queue_head_t wq;
	u32 state;
	u32 fw_ver;
};

/**
 * struct vpu_ipi_desc - VPU IPI descriptor
 *
 * @handler:	IPI handler
 * @name:	the name of IPI handler
 * @priv:	the private data of IPI handler
 */
struct vpu_ipi_desc {
	ipi_handler_t handler;
	const char *name;
	void *priv;
};

/**
 * struct share_obj - The DTCM(Data Tightly-Coupled Memory) buffer shared with
		      AP and VPU
 *
 * @id:		IPI id
 * @len:	share buffer length
 * @share_buf:	share buffer data
 */
struct share_obj {
	int32_t id;
	uint32_t len;
	unsigned char reserve[8];
	unsigned char share_buf[SHARE_BUF_SIZE];
};

/**
 * struct mtk_vpu_dev - vpu driver data
 * @mem:		VPU extended memory information
 * @vpureg:		VPU SRAM and configuration registers
 * @run:		VPU initializated status
 * @ipi_desc:		VPU IPI descriptor
 * @recv_buf:		VPU DTCM share buffer for receiving
 * @send_buf:		VPU DTCM share buffer for sending
 * @plat_dev:		VPU platform device
 * @syspll1:		VPU clock
 * @fw_mutex:		VPU firmware download mutex
 * @vpu_mutex:		VPU ipi mutex
 *
 */
struct mtk_vpu_dev {
	struct vpu_mem mem;
	struct vpu_regs vpureg;
	struct vpu_run run;
	struct vpu_ipi_desc ipi_desc[IPI_MAX];
	struct share_obj *recv_buf;
	struct share_obj *send_buf;
	struct platform_device	*plat_dev;
	struct clk	*syspll1_d2;
	struct mutex fw_mutex; /* loading fw mutex for vpu */
	struct mutex vpu_mutex; /* ipi mutex for vpu */
};

static void load_requested_vpu(struct mtk_vpu_dev *vpu_dev,
			       size_t fw_size,
			       const u8 *fw_data,
			       u8 fw_type);
static int vpu_alloc_p_ext_mem(struct mtk_vpu_dev *vpu_dev);
static int vpu_alloc_d_ext_mem(struct mtk_vpu_dev *vpu_dev);
static void vpu_free_ext_mem(struct mtk_vpu_dev *vpu_dev);
static void vpu_init_ipi_handler(void *data, unsigned int len, void *priv);
static int vpu_iommu_init(struct device *dev);
static void vpu_ipi_handler(struct mtk_vpu_dev *vpu_dev);
static int vpu_ipi_init(struct mtk_vpu_dev *vpu_dev);
static irqreturn_t vpu_irq_handler(int irq, void *priv);

int vpu_ipi_registration(struct platform_device *pdev,
			 enum ipi_id id, ipi_handler_t handler,
			 const char *name, void *priv)
{
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);
	struct vpu_ipi_desc *ipi_desc = vpu_dev->ipi_desc;

	if (id < IPI_MAX && handler != NULL) {
		ipi_desc[id].name = name;
		ipi_desc[id].handler = handler;
		ipi_desc[id].priv = priv;
		return 0;
	} else {
		return -EINVAL;
	}
}

int vpu_ipi_send(struct platform_device *pdev,
		 enum ipi_id id, void *buf,
		 unsigned int len, unsigned int wait)
{
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);
	struct share_obj *send_obj = vpu_dev->send_buf;
	unsigned int vpu_running;

	if (id >= IPI_MAX || len > sizeof(send_obj->share_buf) || buf == NULL) {
		pr_err("[VPU] failed to send ipi message\n");
		return -EINVAL;
	}

	vpu_running = VPU_CFG_READL(vpu_dev, VPU_BASE);
	if (vpu_running == 0x0) {
		pr_err("[VPU] vpu_ipi_send: VPU is not running\n");
		return -ENXIO;
	}

	mutex_lock(&vpu_dev->vpu_mutex);
	if (VPU_CFG_READL(vpu_dev, HOST_TO_VPU) && !wait) {
		mutex_unlock(&vpu_dev->vpu_mutex);
		return -EBUSY;
	}

	if (wait)
		while (VPU_CFG_READL(vpu_dev, HOST_TO_VPU))
			;

	memcpy((void *)send_obj->share_buf, buf, len);
	send_obj->len = len;
	send_obj->id = id;
	VPU_CFG_WRITEL(vpu_dev, 0x1, HOST_TO_VPU);

	if (wait)
		while (VPU_CFG_READL(vpu_dev, HOST_TO_VPU))
			;

	mutex_unlock(&vpu_dev->vpu_mutex);

	return 0;
}

void *vpu_mapping_dm_addr(struct platform_device *pdev,
			  void *dtcm_dmem_addr)
{
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);
	unsigned long p_vpu_dtcm = (unsigned long)VPU_DTCM(vpu_dev);
	unsigned long ul_dtcm_dmem_addr = (unsigned long)(dtcm_dmem_addr);

	if (dtcm_dmem_addr == NULL ||
	    (ul_dtcm_dmem_addr > (VPU_DTCM_SIZE + VPU_EXT_D_SIZE)))
		return ERR_PTR(-EINVAL);

	if (ul_dtcm_dmem_addr < VPU_DTCM_SIZE)
		return (void *)(ul_dtcm_dmem_addr + p_vpu_dtcm);

	return (void *)((ul_dtcm_dmem_addr - VPU_DTCM_SIZE) +
		VPU_DMEM0_VIRT(vpu_dev));
}

void *vpu_mapping_ext_mem_addr(struct platform_device *pdev,
			       void *virt_ext_mem_addr)
{
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);
	unsigned long ul_virt_ext_mem_addr = (unsigned long)virt_ext_mem_addr;
	unsigned long d_virt = (unsigned long)VPU_DMEM0_VIRT(vpu_dev);
	unsigned long p_virt = (unsigned long)VPU_PMEM0_VIRT(vpu_dev);
	unsigned long d_phy = (unsigned long)VPU_DMEM0_PHY(vpu_dev);
	unsigned long p_phy = (unsigned long)VPU_PMEM0_PHY(vpu_dev);
	bool use_dmem;

	if (virt_ext_mem_addr == NULL)
		return ERR_PTR(-EINVAL);

	if (d_virt > p_virt)
		use_dmem = (ul_virt_ext_mem_addr > d_virt);
	else
		use_dmem = !(ul_virt_ext_mem_addr > p_virt);
	if (use_dmem)
		return (void *)(d_phy + ul_virt_ext_mem_addr - d_virt);
	else
		return (void *)(p_phy + ul_virt_ext_mem_addr - p_virt);
}

dma_addr_t *vpu_mapping_iommu_dm_addr(struct platform_device *pdev,
				      void *dmem_addr)
{
	unsigned long ul_dmem_addr = (unsigned long)(dmem_addr);
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);

	if (dmem_addr == NULL ||
	    (ul_dmem_addr < VPU_DTCM_SIZE) ||
	    (ul_dmem_addr > (VPU_DTCM_SIZE + VPU_EXT_D_SIZE)))
		return ERR_PTR(-EINVAL);

	return (dma_addr_t *)((ul_dmem_addr - VPU_DTCM_SIZE) +
			       VPU_DMEM0_IOVA(vpu_dev));
}

struct platform_device *vpu_get_plat_device(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *ofnode;
	struct device_node *vpu_node;
	struct platform_device *vpu_pdev;

	ofnode = dev->of_node;
	vpu_node = of_parse_phandle(ofnode, "vpu", 0);
	if (!vpu_node) {
		pr_err("[VPU] can't get vpu node\n");
		return NULL;
	}

	vpu_pdev = of_find_device_by_node(vpu_node);
	if (WARN_ON(!vpu_pdev)) {
		pr_err("[VPU] vpu pdev failed\n");
		of_node_put(vpu_node);
		return NULL;
	}

	return vpu_pdev;
}

int vpu_load_firmware(struct platform_device *pdev)
{
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);
	struct device *this_dev = &pdev->dev;
	struct vpu_run *run = &vpu_dev->run;
	const struct firmware *vpu_firmware;
	int ret;

	if (!pdev) {
		pr_err("[VPU] VPU platform device is invalid\n");
		return -EINVAL;
	}

	mutex_lock(&vpu_dev->fw_mutex);

	pr_debug("firmware request\n");
	ret = request_firmware(&vpu_firmware, VPU_P_FW, this_dev);
	if (ret < 0) {
		mutex_unlock(&vpu_dev->fw_mutex);
		pr_err("Failed to load %s, %d.\n", VPU_P_FW, ret);
		return ret;
	}
	if (vpu_firmware->size > VPU_P_FW_SIZE) {
		mutex_unlock(&vpu_dev->fw_mutex);
		pr_err("VPU: firmware size %zu is abnormal\n",
		       vpu_firmware->size);
		return -EFBIG;
	}
	pr_debug("Downloaded program fw size: %zu.\n", vpu_firmware->size);
	/* Downloading program firmware to device*/
	load_requested_vpu(vpu_dev, vpu_firmware->size, vpu_firmware->data,
			   VPU_P_IND);
	release_firmware(vpu_firmware);

	ret = request_firmware(&vpu_firmware, VPU_D_FW, this_dev);
	if (ret < 0) {
		mutex_unlock(&vpu_dev->fw_mutex);
		pr_err("Failed to load %s, %d.\n", VPU_D_FW, ret);
		return ret;
	}
	if (vpu_firmware->size > VPU_D_FW_SIZE) {
		mutex_unlock(&vpu_dev->fw_mutex);
		pr_err("VPU: firmware size %zu is abnormal\n",
		       vpu_firmware->size);
		return -EFBIG;
	}
	pr_debug("Downloaded data fw size: %zu.\n", vpu_firmware->size);
	/* Downloading data firmware to device */
	load_requested_vpu(vpu_dev, vpu_firmware->size, vpu_firmware->data,
			   VPU_D_IND);
	release_firmware(vpu_firmware);
	/* boot up vpu */
	VPU_CFG_WRITEL(vpu_dev, 0x1, VPU_BASE);

	ret = wait_event_interruptible_timeout(run->wq,
					       ((run->state == IPI_VPU_INIT) &&
					       (run->fw_ver == VPU_FW_VERSION)),
					       msecs_to_jiffies(INIT_TIMEOUT));
	if (0 == ret) {
		mutex_unlock(&vpu_dev->fw_mutex);
		pr_err("[VPU] wait vpu initialization timout!\n");
		if (run->state != IPI_VPU_INIT)
			pr_err("[VPU] VPU is not initializated completely\n");
		if (run->fw_ver != VPU_FW_VERSION)
			pr_err("[VPU] It should use fw version %06x, not %06x\n",
			       VPU_FW_VERSION, run->fw_ver);
		return -ETIME;
	} else if (-ERESTARTSYS == ret) {
		mutex_unlock(&vpu_dev->fw_mutex);
		pr_err("[VPU] wait vpu interrupted by a signal\n");
		return ret;
	}

	run->state = 0;
	run->fw_ver = 0;
	mutex_unlock(&vpu_dev->fw_mutex);
	pr_info("vpu is ready\n");

	return 0;
}

static void vpu_init_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_vpu_dev *vpu_dev = (struct mtk_vpu_dev *)priv;

	vpu_dev->run.state = *((u32 *)data);
	vpu_dev->run.fw_ver = *(((u32 *)data) + 1);
	wake_up_interruptible(&vpu_dev->run.wq);
}

static ssize_t vpu_boot_show(struct device *dev,
			     struct device_attribute *attr, char *buf)
{
	unsigned int vpu_running;
	struct platform_device *pdev = to_platform_device(dev);
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);

	vpu_running = VPU_CFG_READL(vpu_dev, VPU_BASE);

	if (vpu_running == 0x0)
		return sprintf(buf, "VPU not running\n");
	else
		return sprintf(buf, "VPU is running...\n");
}

DEVICE_ATTR(vpu_boot, 0444, vpu_boot_show, NULL);

/* load vpu program/data memory */
static void load_requested_vpu(struct mtk_vpu_dev *vpu_dev,
			       size_t fw_size,
			       const u8 *fw_data,
			       u8 fw_type)
{
	size_t target_size = fw_type ? VPU_DTCM_SIZE : VPU_PTCM_SIZE;
	size_t extra_fw_size = 0;
	void *dest;

	/* reset VPU */
	VPU_CFG_WRITEL(vpu_dev, 0x0, VPU_BASE);

	/* handle extended firmware size */
	if (fw_size > target_size) {
		pr_debug("fw size %lx > limited fw size %lx\n", fw_size,
			 target_size);
		extra_fw_size = fw_size - target_size;
		pr_debug("extra_fw_size %lx\n", extra_fw_size);
		fw_size = target_size;
	}
	dest = fw_type ? VPU_DTCM(vpu_dev) : VPU_PTCM(vpu_dev);
	memcpy(dest, fw_data, fw_size);
	/* download to extended memory if need */
	if (extra_fw_size > 0) {
		dest = fw_type ?
			VPU_DMEM0_VIRT(vpu_dev) : VPU_PMEM0_VIRT(vpu_dev);

		pr_debug("download extended memory type %x\n", fw_type);
		memcpy(dest, fw_data + target_size, extra_fw_size);
	}
}

static void vpu_free_ext_mem(struct mtk_vpu_dev *vpu_dev)
{
	struct device *plat_dev = &vpu_dev->plat_dev->dev;

	if (VPU_PMEM0_VIRT(vpu_dev) != NULL) {
		dma_free_coherent(plat_dev, VPU_EXT_P_SIZE,
				  VPU_PMEM0_VIRT(vpu_dev),
				  VPU_PMEM0_PHY(vpu_dev));
	}
	if (VPU_DMEM0_VIRT(vpu_dev) != NULL) {
		dma_free_coherent(plat_dev, VPU_EXT_D_SIZE,
				  VPU_DMEM0_VIRT(vpu_dev),
				  VPU_DMEM0_PHY(vpu_dev));
	}
}

static int vpu_alloc_p_ext_mem(struct mtk_vpu_dev *vpu_dev)
{
	struct device *dev = &vpu_dev->plat_dev->dev;
	struct iommu_dma_domain *dma_domain = arch_get_dma_domain(dev);
	struct iommu_domain *domain = iommu_dma_raw_domain(dma_domain);

	VPU_PMEM0_VIRT(vpu_dev) = dma_alloc_coherent(dev,
						     VPU_EXT_P_SIZE,
						     VPU_PMEM0_IOVA(&vpu_dev),
						     GFP_KERNEL);
	if (VPU_PMEM0_VIRT(vpu_dev) == NULL) {
		pr_err("[VPU] Failed to allocate memory for extended program memory\n");
		return -1;
	}

	VPU_PMEM0_PHY(vpu_dev) = iommu_iova_to_phys(domain,
						    vpu_dev->mem.bank0.p_iova);
	/* Disable extend0. Enable extend1 */
	VPU_CFG_WRITEL(vpu_dev, 0x1, VPU_PMEM_EXT0_ADDR);
	VPU_CFG_WRITEL(vpu_dev, (VPU_PMEM0_PHY(vpu_dev) & 0xFFFFF000),
		       VPU_PMEM_EXT1_ADDR);

	pr_info("[VPU] Program extend memory phy=0x%llx virt=0x%p iova=0x%llx\n",
		VPU_PMEM0_PHY(vpu_dev),
		VPU_PMEM0_VIRT(vpu_dev),
		VPU_PMEM0_IOVA(vpu_dev));
	return 0;
}

static int vpu_alloc_d_ext_mem(struct mtk_vpu_dev *vpu_dev)
{
	struct device *dev = &vpu_dev->plat_dev->dev;
	struct iommu_dma_domain *dma_domain = arch_get_dma_domain(dev);
	struct iommu_domain *domain = iommu_dma_raw_domain(dma_domain);

	VPU_DMEM0_VIRT(vpu_dev) = dma_alloc_coherent(dev,
						     VPU_EXT_D_SIZE,
						     VPU_DMEM0_IOVA(&vpu_dev),
						     GFP_KERNEL);
	if (VPU_DMEM0_VIRT(vpu_dev) == NULL) {
		pr_err("[VPU] Failed to allocate memory for extended data memory\n");
		return -1;
	}

	VPU_DMEM0_PHY(vpu_dev) = iommu_iova_to_phys(domain,
						    vpu_dev->mem.bank0.d_iova);

	/* Disable extend0. Enable extend1 */
	VPU_CFG_WRITEL(vpu_dev, 0x1, VPU_DMEM_EXT0_ADDR);
	VPU_CFG_WRITEL(vpu_dev, (VPU_DMEM0_PHY(vpu_dev) & 0xFFFFF000),
		       VPU_DMEM_EXT1_ADDR);

	pr_info("[VPU] Data extend memory phy=0x%llx virt=0x%p iova=0x%llx\n",
		VPU_DMEM0_PHY(vpu_dev),
		VPU_DMEM0_VIRT(vpu_dev),
		VPU_DMEM0_IOVA(vpu_dev));
	return 0;
}

static int vpu_iommu_init(struct device *dev)
{
	struct device_node *np;
	struct platform_device *pdev;
	int err;

	np = of_parse_phandle(dev->of_node, "iommus", 0);
	if (!np) {
		pr_debug("can't find iommus node\n");
		return -ENOENT;
	}

	pdev = of_find_device_by_node(np);
	if (WARN_ON(!pdev)) {
		of_node_put(np);
		pr_err("can't find iommu device by node\n");
		return -EINVAL;
	}

	pr_debug("%s()-> %s\n", __func__, dev_name(&pdev->dev));

	err = iommu_dma_attach_device(dev,
				      arch_get_dma_domain(&pdev->dev));

	if (err) {
		pr_err("iommu_dma_attach_device fail %d\n", err);
		return err;
	}

	return 0;
}

static void vpu_ipi_handler(struct mtk_vpu_dev *vpu_dev)
{
	struct share_obj *rcv_obj = vpu_dev->recv_buf;
	struct vpu_ipi_desc *ipi_desc = vpu_dev->ipi_desc;

	if (ipi_desc[rcv_obj->id].handler) {
		ipi_desc[rcv_obj->id].handler(rcv_obj->share_buf,
					      rcv_obj->len,
					      ipi_desc[rcv_obj->id].priv);
	} else {
		pr_err("[VPU] No such ipi id = %d\n", rcv_obj->id);
	}
}

static int vpu_ipi_init(struct mtk_vpu_dev *vpu_dev)
{
	/* Disable VPU to host interrupt */
	VPU_CFG_WRITEL(vpu_dev, 0x0, VPU_TO_HOST);

	/* shared buffer initialization */
	vpu_dev->recv_buf = (struct share_obj *)VPU_DTCM(vpu_dev);
	vpu_dev->send_buf = vpu_dev->recv_buf + 1;
	memset(vpu_dev->send_buf, 0, SHARE_BUF_SIZE);
	memset(vpu_dev->recv_buf, 0, SHARE_BUF_SIZE);
	mutex_init(&vpu_dev->vpu_mutex);
	mutex_init(&vpu_dev->fw_mutex);

	return 0;
}

static irqreturn_t vpu_irq_handler(int irq, void *priv)
{
	struct mtk_vpu_dev *vpu_dev = priv;
	uint32_t vpu_to_host = VPU_CFG_READL(vpu_dev, VPU_TO_HOST);

	if (vpu_to_host & VPU_IPC_INT)
		vpu_ipi_handler(vpu_dev);

	VPU_CFG_WRITEL(vpu_dev, 0x0, VPU_TO_HOST);

	return IRQ_HANDLED;
}

static int mtk_vpu_probe(struct platform_device *pdev)
{
	struct mtk_vpu_dev *vpu_dev;
	struct device *dev;
	struct resource *res;
	int ret = 0;

	pr_debug("[VPU] initialization\n");

	dev = &pdev->dev;
	vpu_dev = devm_kzalloc(dev, sizeof(*vpu_dev), GFP_KERNEL);
	if (!vpu_dev) {
		pr_err("[VPU] failed to allocate vpu driver data\n");
		return -ENOMEM;
	}
	vpu_dev->plat_dev = pdev;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (res == NULL) {
		dev_err(&pdev->dev, "get vpu sram memory resource failed.\n");
		ret = -ENXIO;
		goto err_res;
	}
	vpu_dev->vpureg.sram = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(vpu_dev->vpureg.sram)) {
		dev_err(&pdev->dev, "devm_ioremap_resource vpu sram failed.\n");
		ret = PTR_ERR(vpu_dev->vpureg.sram);
		goto err_res;
	}

	res = platform_get_resource(pdev, IORESOURCE_MEM, 1);
	if (res == NULL) {
		dev_err(&pdev->dev, "get vpu cfg memory resource failed.\n");
		ret = -ENXIO;
		goto err_res;
	}
	vpu_dev->vpureg.cfg = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(vpu_dev->vpureg.cfg)) {
		dev_err(&pdev->dev, "devm_ioremap_resource vpu cfg failed.\n");
		ret = PTR_ERR(vpu_dev->vpureg.cfg);
		goto err_res;
	}

	res = platform_get_resource(pdev, IORESOURCE_IRQ, 0);
	if (res == NULL) {
		dev_err(&pdev->dev, "get memory resource failed.\n");
		ret = -ENXIO;
		goto err_res;
	}
	vpu_dev->vpureg.irq = platform_get_irq(pdev, 0);
	ret = devm_request_irq(dev, vpu_dev->vpureg.irq, vpu_irq_handler, 0,
			       pdev->name, vpu_dev);
	if (ret) {
		dev_err(&pdev->dev, "failed to request irq\n");
		goto err_res;
	}
	disable_irq(vpu_dev->vpureg.irq);

	/* Enable VPU clock */
	vpu_dev->syspll1_d2 = devm_clk_get(dev, "syspll1_d2");
	if (vpu_dev->syspll1_d2 == NULL) {
		pr_err("[VPU] devm_clk_get syspll1_d2 fail\n");
		ret = -EINVAL;
		goto err_clk_get;
	}

	ret = clk_prepare_enable(vpu_dev->syspll1_d2);
	if (ret) {
		pr_err("[VPU] syspll1_d2 fail %d\n", ret);
		ret = -EINVAL;
		goto err_clk_enable;
	}

	pr_debug("[VPU] vpu ipi init\n");
	ret = vpu_ipi_init(vpu_dev);
	if (ret != 0) {
		pr_err("[VPU] Failed to init ipi\n");
		goto err_ipi_init;
	}

	platform_set_drvdata(pdev, vpu_dev);

	/* register vpu initialization IPI */
	ret = vpu_ipi_registration(pdev, IPI_VPU_INIT, vpu_init_ipi_handler,
				   "vpu_init", vpu_dev);
	if (ret != 0) {
		pr_err("[VPU] failed to register IPI_VPU_INIT\n");
		goto err_ipi_reg;
	}

	ret = device_create_file(dev,
				 &dev_attr_vpu_boot);
	if (ret != 0) {
		pr_err("[VPU] create files failed\n");
		goto err_sysfs;
	}

	ret = vpu_iommu_init(dev);
	if (ret != 0) {
		pr_err("[VPU] failed to init vpu iommu\n");
		goto err_iommu;
	}

	ret = vpu_alloc_p_ext_mem(vpu_dev);
	if (ret != 0) {
		pr_err("[VPU] allocate PM failed\n");
		goto err_alloc_mem;
	}

	ret = vpu_alloc_d_ext_mem(vpu_dev);
	if (ret != 0) {
		pr_err("[VPU] allocate DM failed\n");
		goto err_alloc_mem;
	}

	init_waitqueue_head(&vpu_dev->run.wq);
	enable_irq(vpu_dev->vpureg.irq);

	pr_debug("[VPU] initialization completed\n");
	return 0;

err_alloc_mem:
	vpu_free_ext_mem(vpu_dev);
	iommu_dma_detach_device(&pdev->dev);
err_iommu:
err_sysfs:
	device_remove_file(dev, &dev_attr_vpu_boot);
err_ipi_reg:
err_ipi_init:
	clk_disable_unprepare(vpu_dev->syspll1_d2);
err_clk_enable:
err_clk_get:
err_res:
	devm_kfree(dev, vpu_dev);

	return ret;
}

static const struct of_device_id mtk_vpu_match[] = {
	{
		.compatible = "mediatek,mt8173-vpu",
	},
	{},
};
MODULE_DEVICE_TABLE(of, mtk_vpu_match);

static int mtk_vpu_remove(struct platform_device *pdev)
{
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);

	iommu_dma_detach_device(&pdev->dev);
	devm_kfree(&pdev->dev, vpu_dev);

	return 0;
}

static int mtk_vpu_suspend(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);

	/* Disable VPU watchdog */
	VPU_CFG_WRITEL(vpu_dev, 0xFFFFF, VPU_WDT_REG);
	VPU_CFG_WRITEL(vpu_dev, 0x0, VPU_BASE);
	clk_disable_unprepare(vpu_dev->syspll1_d2);

	return 0;
}

static int mtk_vpu_resume(struct device *dev)
{
	struct platform_device *pdev = to_platform_device(dev);
	struct mtk_vpu_dev *vpu_dev = platform_get_drvdata(pdev);
	int ret = 0;

	ret = clk_prepare_enable(vpu_dev->syspll1_d2);
	if (ret) {
		pr_err("[VPU] syspll1_d2 fail %d in resume stage\n", ret);
		return ret;
	}

	ret = vpu_load_firmware(pdev);
	if (ret)
		pr_err("[VPU] load fw failed %d in resume stage\n", ret);

	return ret;
}

static const struct dev_pm_ops mtk_vpu_pm_ops = {
	SET_SYSTEM_SLEEP_PM_OPS(mtk_vpu_suspend,
				mtk_vpu_resume)
};

static struct platform_driver mtk_vpu_driver = {
	.probe	= mtk_vpu_probe,
	.remove	= mtk_vpu_remove,
	.driver	= {
		.name	= MTK_VPU_DRV_NAME,
		.owner	= THIS_MODULE,
		.of_match_table = mtk_vpu_match,
		.pm = &mtk_vpu_pm_ops,
	},
};

module_platform_driver(mtk_vpu_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("Mediatek Video Prosessor Unit driver");
