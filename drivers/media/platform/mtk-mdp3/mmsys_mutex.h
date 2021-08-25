/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#ifndef __MMSYS_MUTEX_H__
#define __MMSYS_MUTEX_H__

#include "mmsys_reg_base.h"
#include "mdp-platform.h"

#define MM_MUTEX_INTEN              0x00
#define MM_MUTEX_INTSTA             0x04
#define MM_MUTEX_CFG                0x08

#define MM_MUTEX_EN                 (0x20 + mutex_id * 0x20)
#define MM_MUTEX_GET                (0x24 + mutex_id * 0x20)
#define MM_MUTEX_RST                (0x28 + mutex_id * 0x20)
#define MM_MUTEX_MOD                (MM_MUTEX_MOD_OFFSET + mutex_id * 0x20)
#define MM_MUTEX_MOD1               (MM_MUTEX_MOD + 0x4)
#define MM_MUTEX_SOF                (MM_MUTEX_SOF_OFFSET + mutex_id * 0x20)

#define MM_MUTEX_CTL_SOF_SHIFT 		(0)
#define MM_MUTEX_CTL_EOF_SHIFT 		(7)

// MASK
#define MM_MUTEX_INTEN_MASK         0x0fff
#define MM_MUTEX_INTSTA_MASK        0x0fff
#define MM_MUTEX_DEBUG_OUT_SEL_MASK 0x03
#define MM_MUTEX_CFG_MASK           0x01

#define MM_MUTEX_EN_MASK            0x01
#define MM_MUTEX_GET_MASK           0x03
#define MM_MUTEX_RST_MASK           0x01
#define MM_MUTEX_MOD_MASK           0x0fffffff
#define MM_MUTEX_MOD1_MASK          0x0fffffff
#define MM_MUTEX_SOF_MASK           0x0f


#define VPP_MUTEX_INTEN_OFFSET  (0x00)
#define VPP_MUTEX_INTSTA_OFFSET (0x04)
#define VPP_MUTEX_CFG_OFFSET    (0x08)
#define VPP_MUTEX_EN_OFFSET     (0x20)
#define VPP_MUTEX_RST_OFFSET    (0x28)
#define VPP_MUTEX_CTL_OFFSET    (0x2C)
#define VPP_MUTEX_MOD0_OFFSET   (0x30)
#define VPP_MUTEX_MOD1_OFFSET   (0x34)
#define VPP_MUTEX_CTL_SOF_SHIFT (0)
#define VPP_MUTEX_CTL_EOF_SHIFT (7)

#define VPP_MUTEX_INTEN              (VPP_MUTEX_INTEN_OFFSET)
#define VPP_MUTEX_INTSTA             (VPP_MUTEX_INTSTA_OFFSET)
#define VPP_MUTEX_CFG                (VPP_MUTEX_CFG_OFFSET)
#define VPP_MUTEX_EN                 (VPP_MUTEX_EN_OFFSET + mutex2_id * 0x20)
#define VPP_MUTEX_RST                (VPP_MUTEX_RST_OFFSET + mutex2_id * 0x20)
#define VPP_MUTEX_SOF                (VPP_MUTEX_CTL_OFFSET + mutex2_id * 0x20)
#define VPP_MUTEX_MOD                (VPP_MUTEX_MOD0_OFFSET + mutex2_id * 0x20)
#define VPP_MUTEX_MOD1               (VPP_MUTEX_MOD1_OFFSET + mutex2_id * 0x20)

#define VPP_MUTEX_INTEN_MASK         (0x0FFF)
#define VPP_MUTEX_INTSTA_MASK        (0x0FFF)
#define VPP_MUTEX_CFG_MASK           (0x01)
#define VPP_MUTEX_EN_MASK            (0x01)
#define VPP_MUTEX_GET_MASK           (0x03)
#define VPP_MUTEX_RST_MASK           (0x01)
#define VPP_MUTEX_SOF_MASK           (0x78F)
#define VPP_MUTEX_MOD_MASK           (0x0FFFFFFF)
#define VPP_MUTEX_MOD1_MASK          (0x0FFFFFFF)

#endif  // __MMSYS_MUTEX_H__
