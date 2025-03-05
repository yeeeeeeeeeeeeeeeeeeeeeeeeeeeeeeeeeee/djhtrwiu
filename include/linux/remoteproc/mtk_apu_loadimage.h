/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2025 MediaTek Inc.
 */

#ifndef MTK_APU_LOADIMAGE_H
#define MTK_APU_LOADIMAGE_H

#include <linux/firmware.h>
#include <linux/remoteproc.h>

#define APUSYS_FW_ALIGN			(16)
#define MTK_APUSYS_SEC_MEM_ALIGN	(0x200000)
#define PT_MAGIC			(0x58901690)

struct ptimg_hdr_t {
	uint32_t magic;		/* magic number*/
	uint32_t hdr_size;	/* header size */
	uint32_t img_size;	/* img size */
	uint32_t align;		/* alignment */
	uint32_t id;		/* image id */
	uint32_t addr;		/* memory addr */
};

enum PT_ID_APUSYS {
	PT_ID_APUSYS_FW,
	PT_ID_APUSYS_XFILE,
	PT_ID_MDLA_FW_BOOT,
	PT_ID_MDLA_FW_MAIN,
	PT_ID_MDLA_XFILE,
	PT_ID_MVPU_FW,
	PT_ID_MVPU_XFILE,
	PT_ID_MVPU_SEC_FW,
	PT_ID_MVPU_SEC_XFILE,
	PT_ID_CE_BIN,
	PT_ID_CE_BIN_DUMMY
};

int mtk_apu_load(struct rproc *rproc, const struct firmware *fw);

#endif /* MTK_APU_LOADIMAGE_H */
