/* SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (c) 2018 MediaTek Inc.
 */
#ifndef __SOC_MTK_SIP_H
#define __SOC_MTK_SIP_H

#ifdef CONFIG_ARM64
#define MTK_SIP_SMC_AARCH_BIT		0x40000000
#else
#define MTK_SIP_SMC_AARCH_BIT		0x00000000
#endif

#define MTK_SIP_SPM			(0x82000220 | MTK_SIP_SMC_AARCH_BIT)
#define MTK_SIP_SPM_DVFSRC_INIT		0x00

#endif
