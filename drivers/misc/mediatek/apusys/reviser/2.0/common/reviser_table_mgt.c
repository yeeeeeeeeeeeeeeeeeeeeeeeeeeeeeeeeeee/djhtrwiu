// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */

#include <linux/errno.h>
#include <linux/slab.h>
#include <linux/errno.h>

#include <linux/kernel.h>
#include <linux/io.h>
#include <linux/sched.h>
#include <linux/types.h>


#include "reviser_cmn.h"
#include "reviser_drv.h"
#include "reviser_table_mgt.h"
#include "reviser_remote_cmd.h"

void reviser_table_print_ctx(void *drvinfo, void *s_file)
{
	struct reviser_dev_info *rdv = NULL;
	struct seq_file *s = (struct seq_file *)s_file;

	DEBUG_TAG;
	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return;
	}


	rdv = (struct reviser_dev_info *)drvinfo;

	mutex_lock(&rdv->lock.mutex_ctx);

	reviser_remote_print_table_ctx(drvinfo);

	LOG_CON(s, "=============================\n");
	LOG_CON(s, " Contex Table\n");
	LOG_CON(s, "-----------------------------\n");
	LOG_CON(s, "=============================\n");

	mutex_unlock(&rdv->lock.mutex_ctx);
}

void reviser_table_print_tcm(void *drvinfo, void *s_file)
{
	struct reviser_dev_info *rdv = NULL;
	struct seq_file *s = (struct seq_file *)s_file;


	DEBUG_TAG;
	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return;
	}


	rdv = (struct reviser_dev_info *)drvinfo;

	mutex_lock(&rdv->lock.mutex_tcm);

	reviser_remote_print_table_tcm(drvinfo);

	LOG_CON(s, "=============================\n");
	LOG_CON(s, " TCM Table\n");
	LOG_CON(s, "-----------------------------\n");
	LOG_CON(s, "=============================\n");

	mutex_unlock(&rdv->lock.mutex_tcm);
}

void reviser_table_print_vlm(void *drvinfo, uint32_t ctx, void *s_file)
{
	struct reviser_dev_info *rdv = NULL;
	struct seq_file *s = (struct seq_file *)s_file;
	//char strtype[8];

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return;
	}
	rdv = (struct reviser_dev_info *)drvinfo;

	if (ctx >= rdv->plat.ctx_max) {
		LOG_ERR("invalid argument\n");
		return;
	}


	mutex_lock(&rdv->lock.mutex_ctx_pgt);

	reviser_remote_print_table_vlm(drvinfo, ctx);

	LOG_CON(s, "=============================\n");
	LOG_CON(s, "=============================\n");

	mutex_unlock(&rdv->lock.mutex_ctx_pgt);
}


