// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */


#include "reviser_cmn.h"
#include "reviser_drv.h"
#include "reviser_remote.h"
#include <apu_ctrl_rpmsg.h>
#include "reviser_msg.h"
#include "reviser_remote_cmd.h"

extern struct reviser_msg *g_reply;

int reviser_remote_print_hw_boundary(void *drvinfo)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_HW_BOUNDARY;
	msg.option = REVISER_OPTION_PRINT;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}
int reviser_remote_print_hw_ctx(void *drvinfo)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_HW_CTX;
	msg.option = REVISER_OPTION_PRINT;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}

int reviser_remote_print_hw_rmp_table(void *drvinfo)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_HW_RMP_TABLE;
	msg.option = REVISER_OPTION_PRINT;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}

int reviser_remote_print_hw_default_iova(void *drvinfo)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_HW_DEFAULT_IOVA;
	msg.option = REVISER_OPTION_PRINT;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}
int reviser_remote_print_hw_exception(void *drvinfo)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_HW_EXCEPTION;
	msg.option = REVISER_OPTION_PRINT;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}

int reviser_remote_print_table_tcm(void *drvinfo)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_TABLE_TCM;
	msg.option = REVISER_OPTION_PRINT;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}

int reviser_remote_print_table_ctx(void *drvinfo)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_TABLE_CTX;
	msg.option = REVISER_OPTION_PRINT;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}


int reviser_remote_print_table_vlm(void *drvinfo, uint32_t ctx)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_TABLE_VLM;
	msg.option = REVISER_OPTION_PRINT;
	msg.data[0] = ctx;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}


int reviser_remote_set_dbg_loglevel(void *drvinfo, uint32_t level)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_DBG_LOGLEVEL;
	msg.option = REVISER_OPTION_SET;

	msg.data[0] = level;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);
	mutex_unlock(&rdv->lock.mutex_ipi);

	return 0;
}

int reviser_remote_get_dbg_loglevel(void *drvinfo, uint32_t *level)
{
	struct reviser_dev_info *rdv = NULL;
	struct reviser_msg msg;
	uint32_t value = 0;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return -EINVAL;
	}

	rdv = (struct reviser_dev_info *)drvinfo;

	msg.cmd = REVISER_CMD_DBG_LOGLEVEL;
	msg.option = REVISER_OPTION_GET;

	mutex_lock(&rdv->lock.mutex_ipi);
	apu_ctrl_send_msg(REVISER_SEND_CMD_COMPL_ID, &msg,
				sizeof(struct reviser_msg), 1000);

	value = g_reply->data[0];

	mutex_unlock(&rdv->lock.mutex_ipi);

	*level = value;

	return 0;
}
