// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (C) 2020 MediaTek Inc.
 */
#include <linux/fs.h>           /* needed by file_operations* */
#include <linux/firmware.h>
#include <linux/device.h>       /* needed by device_* */
#include <linux/slab.h>         /* needed by kmalloc */
#include <linux/poll.h>         /* needed by poll */
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/workqueue.h>
#include <linux/sched/clock.h>

#include "mtk_vcp_reg.h"
#include "mtk_vcp_rproc.h"

#define VCM_IMAGE_MAGIC             (0x58881688)
#define VCM_IMAGE_NAME_MAXSZ        (32)
#define VCP_IMAGE_HEADER_SIZE       (0x200)

#define VCP_SRAM_SIZE               (VCP_TCM_SIZE)

#define VCP_LOADER_OFFSET           (0x0)
#define VCP_LOADER_SIZE             (0x2000)
#define VCP_FW_OFFSET               (0x2000)
#define VCP_DRAM_OFFSET             (0x200000)
#define VCP_DRAM_IMG_OFFSET         (VCP_DRAM_OFFSET)
#define MMUP_DRAM_IMG_OFFSET        (0x1200000)    /* 22.0MB dram image offset */
#define MMUP_SRAM_OFFSET            (0x31000)

#define REGION_OFFSET               (0x4)
#define ALIGN_1024                  (1024)
#define VCP_HFRP_SECTION_NAME       "tinysys-vcp-RV55_A"
#define VCP_MMUP_SECTION_NAME       "tinysys-mmup-RV33_A"
#define VCP_HFRP_DRAM_SECTION_NAME  "tinysys-vcp-RV55_A_dram"
#define VCP_MMUP_DRAM_SECTION_NAME  "tinysys-mmup-RV33_A_dram"

#define ALIGN_TO(x, n)  \
	(((x) + ((n) - 1)) & ~((n) - 1))

static unsigned int core_nums = 1;
static unsigned int g_mmup_fw_size;

struct mkimg_hdr {
	unsigned int magic;
	unsigned int dsz;
	char name[VCM_IMAGE_NAME_MAXSZ];
};

unsigned int loader_partition(void *fw_src,
							  const char *section_name,
							  void *image_buf,
							  size_t size)
{
	const u8 *fw_ptr = fw_src;
	unsigned int offset = 0;
	unsigned int align_size = 0;
	struct mkimg_hdr *img_hdr_info;

	if (fw_src == NULL || image_buf == NULL || size < VCP_IMAGE_HEADER_SIZE) {
		pr_info("[VCP] %s illegal parameter\n", __func__);
		return 0;
	}

	while (offset < size) {
		img_hdr_info = (struct mkimg_hdr *)(fw_ptr + offset);
		img_hdr_info->name[31] = '\0';
		align_size = ALIGN_TO(img_hdr_info->dsz, 16);
		offset += VCP_IMAGE_HEADER_SIZE;
		if (img_hdr_info->magic != VCM_IMAGE_MAGIC ||
			strcmp((img_hdr_info->name), section_name) != 0)
			offset += align_size;
		else {
			memcpy_toio(image_buf, (void *)(fw_ptr + offset), img_hdr_info->dsz);
			offset += align_size;
			return img_hdr_info->dsz;
		}
	}

	return 0;
}

static int load_vcp_bin(void *fw_src,
						void __iomem *img_buf_va,
						phys_addr_t img_buf_pa,
						phys_addr_t img_buf_iova,
						size_t size)
{
	void *ld_ptr;
	void *dram_img_ptr;
	phys_addr_t ld_ptr_phy;
	phys_addr_t dram_img_ptr_phy;
	void *dram_img_backup_ptr;
	unsigned int fw_size;
	unsigned int ld_size;
	unsigned int dram_img_size;
	unsigned int dram_img_offset = 0;
	unsigned int dram_backup_img_offset = 0;
	struct vcp_region_info_st *vcp_region_info;
	struct arm_smccc_res res;

	/*
	 * Layout of VCP reserved DRAM memory.
	 ************************
	 * +------------------+ *
	 * |  VCP Loader	  | *
	 * +------------------+ *
	 * |  VCP Firmware	  | *
	 * +------------------+ *
	 ************************
	 *	  VCP DRAM			*
	 ************************
	 *	  VCP DRAM backup	*
	 ************************
	 */

	/* step 2: load/verify firmware */
	ld_ptr = img_buf_va;
	ld_ptr_phy = img_buf_pa;
	ld_size = VCP_LOADER_SIZE;
	fw_size = loader_partition((void *)fw_src, VCP_HFRP_SECTION_NAME, img_buf_va, size);
	if (!fw_size) {
		pr_info("[VCP] load vcp hfrp bin failed\n");
		return -1;
	}

	/* step 3: load/verify vcp dram section binary */
	dram_img_size = loader_partition((void *)fw_src, VCP_HFRP_DRAM_SECTION_NAME,
					img_buf_va + VCP_DRAM_OFFSET, size);
	if (!dram_img_size)
		pr_info("[VCP] no support hfrp dram bin\n");

	dram_img_ptr = img_buf_va + VCP_DRAM_OFFSET;
	dram_img_ptr_phy = img_buf_pa + VCP_DRAM_OFFSET;
	dram_img_backup_ptr = dram_img_ptr + ALIGN_TO(dram_img_size, ALIGN_1024);

	/* copy loader and fw to sram */
	memcpy_toio(VCP_TCM, (void *)img_buf_va, fw_size);
	/* save firmware/cache info to sram */
	vcp_region_info = (struct vcp_region_info_st *)(VCP_TCM + REGION_OFFSET);
	/* Let vcp check if the struct matches the one in tinysys */
	vcp_region_info->struct_size = sizeof(struct vcp_region_info_st);

	/* keep *_addr[35:4] in region info for region info accommodate 32 bits data only*/
	vcp_region_info->ap_loader_start_pa = (uint32_t)img_buf_pa;
	vcp_region_info->ap_loader_start   = VCP_PACK_IOVA(img_buf_iova);
	vcp_region_info->ap_loader_size    = (uint32_t)ld_size;
	vcp_region_info->ap_firmware_start = VCP_PACK_IOVA(img_buf_iova + ld_size);
	vcp_region_info->ap_firmware_size = (uint32_t)fw_size;

	if ((dram_img_ptr != 0) && (dram_img_size != 0)) {
		dram_img_offset = dram_img_ptr - img_buf_va;
		dram_backup_img_offset =
			dram_img_offset + ALIGN_TO(dram_img_size, 1024) * core_nums;
		if ((void *)img_buf_va > dram_img_ptr) {
			pr_info("[VCP]: %s dram img addr is not valid %p > 0x%llx\n",
					__func__, img_buf_va, (phys_addr_t)dram_img_ptr);
		}
		vcp_region_info->ap_dram_start = VCP_PACK_IOVA(img_buf_iova + dram_img_offset);
		vcp_region_info->ap_dram_backup_start = VCP_PACK_IOVA(img_buf_iova + dram_backup_img_offset);
		vcp_region_info->ap_dram_size  = (uint32_t)dram_img_size;
	} else {
		vcp_region_info->ap_dram_start = 0;
		vcp_region_info->ap_dram_size  = 0;
		vcp_region_info->ap_dram_backup_start = 0;
	}

	vcp_region_info->l2tcm_offset = (uint32_t)MMUP_SRAM_OFFSET;

	/* set size to 0 to prevent vcp loader load fw */
	vcp_region_info->ap_loader_size = 0;
	vcp_region_info->ap_firmware_size = 0;

	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		MTK_TINYSYS_MMUP_KERNEL_OP_SET_L2TCM_OFFSET,
		MMUP_SRAM_OFFSET, 0, 0, 0, 0, 0, &res);

	return 0;
}

static int load_mmup_bin(void *fw_src,
						 void __iomem *img_buf_va,
						 phys_addr_t img_buf_pa,
						 phys_addr_t img_buf_iova,
						 size_t size)
{
	void *ld_ptr;
	void *dram_img_ptr;
	phys_addr_t ld_ptr_phy;
	phys_addr_t dram_img_ptr_phy;
	void *dram_img_backup_ptr;
	unsigned int fw_size;
	unsigned int ld_size;
	unsigned int dram_img_size;
	unsigned int dram_img_offset = 0;
	unsigned int dram_backup_img_offset = 0;
	struct vcp_region_info_st *vcp_region_info;
	struct arm_smccc_res res;

	/*
	 * Layout of VCP reserved DRAM memory.
	 ************************
	 * +------------------+ *
	 * |  MMUP Loader	  | *
	 * +------------------+ *
	 * |  MMUP Firmware   | *
	 * +------------------+ *
	 ************************
	 *	  MMUP DRAM			*
	 ************************
	 *	  MMUP DRAM backup	*
	 ************************
	 */

	/* step 2: load/verify firmware */
	ld_ptr = img_buf_va;
	ld_ptr_phy = img_buf_pa + MMUP_SRAM_OFFSET;
	ld_size = VCP_LOADER_SIZE;
	fw_size = loader_partition((void *)fw_src, VCP_MMUP_SECTION_NAME, img_buf_va + MMUP_SRAM_OFFSET, size);
	if (!fw_size) {
		pr_info("[VCP] load vcp partition failed\n");
		return -1;
	}

	/* step 3: load/verify vcp dram section binary */
	dram_img_size = loader_partition((void *)fw_src, VCP_MMUP_DRAM_SECTION_NAME,
		img_buf_va + MMUP_DRAM_IMG_OFFSET, size);
	if (!dram_img_size)
		pr_info("[VCP] load vcp partition failed\n");

	dram_img_ptr = img_buf_va + MMUP_DRAM_IMG_OFFSET;
	dram_img_ptr_phy = img_buf_pa + MMUP_DRAM_IMG_OFFSET;
	dram_img_backup_ptr = dram_img_ptr + ALIGN_TO(dram_img_size, ALIGN_1024);

	/* copy loader and fw to sram */
	memcpy_toio((void *)(VCP_TCM + MMUP_SRAM_OFFSET), (void *)(img_buf_va + MMUP_SRAM_OFFSET), fw_size);
	/* save firmware/cache info to sram */
	vcp_region_info = (struct vcp_region_info_st *)(VCP_TCM + MMUP_SRAM_OFFSET + REGION_OFFSET);
	/* Let vcp check if the struct matches the one in tinysys */
	vcp_region_info->struct_size = sizeof(struct vcp_region_info_st);
	/* keep *_addr[35:4] in region info for region info accommodate 32 bits data only*/
	vcp_region_info->ap_loader_start_pa = (uint32_t)(img_buf_pa + MMUP_SRAM_OFFSET);
	vcp_region_info->ap_loader_start   = VCP_PACK_IOVA(img_buf_iova + MMUP_SRAM_OFFSET);
	vcp_region_info->ap_loader_size    = (uint32_t)ld_size;
	vcp_region_info->ap_firmware_start = VCP_PACK_IOVA(img_buf_iova + MMUP_SRAM_OFFSET + ld_size);
	vcp_region_info->ap_firmware_size = (uint32_t)fw_size;
	g_mmup_fw_size = fw_size;

	if ((dram_img_ptr != 0) && (dram_img_size != 0)) {
		dram_img_offset = dram_img_ptr - img_buf_va;
		dram_backup_img_offset =
			dram_img_offset + ALIGN_TO(dram_img_size, ALIGN_1024) * core_nums;
		if ((void *)img_buf_va > dram_img_ptr) {
			pr_info("[VCP]: %s dram img addr is not valid  %p > 0x%llx\n",
					__func__, img_buf_va, (phys_addr_t)dram_img_ptr);
		}
		vcp_region_info->ap_dram_start = VCP_PACK_IOVA(img_buf_iova + dram_img_offset);
		vcp_region_info->ap_dram_backup_start = VCP_PACK_IOVA(img_buf_iova + dram_backup_img_offset);
		vcp_region_info->ap_dram_size  = (uint32_t)dram_img_size;
	} else {
		vcp_region_info->ap_dram_start = 0;
		vcp_region_info->ap_dram_size  = 0;
		vcp_region_info->ap_dram_backup_start = 0;
	}

	/* set size to 0 to prevent vcp loader load fw */
	vcp_region_info->ap_loader_size = 0;
	vcp_region_info->ap_firmware_size = 0;

	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		MTK_TINYSYS_MMUP_KERNEL_OP_SET_FW_SIZE,
		g_mmup_fw_size, 0, 0, 0, 0, 0, &res);

	return 0;
}

int mtk_vcp_load(struct rproc *rproc, const struct firmware *fw)
{
	struct arm_smccc_res res;
	struct mtk_vcp_device *vcp = (struct mtk_vcp_device *)rproc->priv;
	int ret = 0;

	phys_addr_t img_buf_iova;
	phys_addr_t img_buf_phys;
	void __iomem *img_buf_va;
	uint32_t img_buf_size;

	if(!vcp) {
		pr_err("[VCP] vcp device is no exist!\n");
		return -EINVAL;
	}

	if (fw->size < VCP_IMAGE_HEADER_SIZE || \
		fw->size > vcp->data->vcp_get_mem_size(VCP_RTOS_MEM_ID)) {
		pr_info("[VCP] firmware is oversize/undersize\n");
	}

	/* step 0: set core0/1 RSTN */
	writel(0x1, VCP_R_CORE0_SW_RSTN_SET);
	writel(0x1, VCP_R_CORE1_SW_RSTN_SET);

	/* step 1: enable sram, enable 1 block per time */
	/* No sram PD register in MMup, power on with mtcmos */
	/* Clean SRAM. */
	memset_io(VCP_TCM, 0, VCP_TCM_SIZE);

	img_buf_iova = vcp->data->vcp_get_mem_iova(VCP_RTOS_MEM_ID);
	img_buf_phys = vcp->data->vcp_get_mem_phys(VCP_RTOS_MEM_ID);
	img_buf_va = vcp->data->vcp_get_mem_virt(VCP_RTOS_MEM_ID);
	img_buf_size = vcp->data->vcp_get_mem_size(VCP_RTOS_MEM_ID);

	arm_smccc_smc(MTK_SIP_TINYSYS_VCP_CONTROL,
		MTK_TINYSYS_VCP_KERNEL_OP_COLD_BOOT_VCP,
		0, 0, 0, 0, 0, 0, &res);
	ret = load_vcp_bin((void *)fw->data, img_buf_va, img_buf_phys,
		img_buf_iova, fw->size);
	if (ret)
		pr_info("[VCP] load hfrp bin failed\n");

	ret = load_mmup_bin((void *)fw->data, img_buf_va, img_buf_phys,
		img_buf_iova, fw->size);
	if (ret)
		pr_info("[VCP] load mmup bin failed\n");

	return 0;
}
