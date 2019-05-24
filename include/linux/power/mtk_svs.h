/* SPDX-License-Identifier: GPL-2.0
 *
 * Copyright (C) 2018 MediaTek Inc.
 */

#ifndef __MTK_SVS_H__
#define __MTK_SVS_H__

extern unsigned long claim_mtk_svs_lock(void);
extern void release_mtk_svs_lock(unsigned long flags);

#endif /* __MTK_SVS_H__ */
