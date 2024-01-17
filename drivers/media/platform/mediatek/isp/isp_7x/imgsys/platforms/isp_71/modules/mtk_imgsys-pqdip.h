/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2020 MediaTek Inc.
 *
 * Author: Daniel Huang <daniel.huang@mediatek.com>
 *
 */

#ifndef _MTK_IMGSYS_PQDIP_H_
#define _MTK_IMGSYS_PQDIP_H_

// Standard C header file

// kernel header file

// mtk imgsys local header file
#include <mtk_imgsys-dev.h>
#include <mtk_imgsys-cmdq.h>

// Local header file
#include "mtk_imgsys-engine.h"
#include "mtk_imgsys-debug.h"

/********************************************************************
 * Global Define
 ********************************************************************/

/********************************************************************
 * Enum Define
 ********************************************************************/


/********************************************************************
 * Structure Define
 ********************************************************************/

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// Public Functions
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void imgsys_pqdip_set_initial_value(struct mtk_imgsys_dev *imgsys_dev);
void imgsys_pqdip_set_hw_initial_value(struct mtk_imgsys_dev *imgsys_dev);
void imgsys_pqdip_debug_dump(struct mtk_imgsys_dev *imgsys_dev, unsigned int engine);
#if defined(IMGSYS_SCP_SUPPORT)
void imgsys_pqdip_ndd_dump(struct mtk_imgsys_dev *imgsys_dev, struct imgsys_ndd_frm_dump_info *frm_dump_info);
#endif
void imgsys_pqdip_uninit(struct mtk_imgsys_dev *imgsys_dev);


#endif /* _MTK_IMGSYS_PQDIP_H_ */
