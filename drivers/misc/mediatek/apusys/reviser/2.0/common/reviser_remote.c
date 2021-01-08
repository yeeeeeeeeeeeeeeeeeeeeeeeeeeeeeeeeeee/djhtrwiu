// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2020 MediaTek Inc.
 */


#include "reviser_cmn.h"
#include "reviser_drv.h"
#include "reviser_remote.h"
#include <apu_ctrl_rpmsg.h>
#include "reviser_msg.h"
#include <apusys_core.h>


extern struct reviser_dev_info *g_rdv;

struct reviser_msg *g_reply;
static struct reviser_msg g_reviser_msg_reply;

bool reviser_is_remote(void *drvinfo)
{
	bool is_remote = false;
	struct reviser_dev_info *rdv = NULL;

	DEBUG_TAG;

	if (drvinfo == NULL) {
		LOG_ERR("invalid argument\n");
		return is_remote;
	}
	rdv = (struct reviser_dev_info *)drvinfo;

	mutex_lock(&rdv->lock.mutex_remote);
	if (rdv->remote.init) {
		//LOG_ERR("Can Not Read when rv disable\n");
		is_remote = true;
	}
	mutex_unlock(&rdv->lock.mutex_remote);

	return is_remote;
}
int reviser_remote_init(struct apusys_core_info *info)
{
	DEBUG_TAG;

	apu_ctrl_register_channel(REVISER_SEND_CMD_COMPL_ID, NULL, NULL,
				  &g_reviser_msg_reply, sizeof(struct reviser_msg));

	g_reply = &g_reviser_msg_reply;
	g_rdv->remote.init = true;

	LOG_INFO("init done\n");

	return 0;
}
void reviser_remote_exit(void)
{
	DEBUG_TAG;

	g_rdv->remote.init = false;

}
