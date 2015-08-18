/*
 * Copyright (c) 2015 MediaTek Inc.
 * Author: Houlong Wei <houlong.wei@mediatek.com>
 *         Ming Hsiu Tsai <minghsiu.tsai@mediatek.com>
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


#include "mtk_vpu_core.h"
#include "mtk_mdp_vpu.h"
#include "mtk_mdp_ipi.h"


static void mdp_vpu_ipi_handler(void *data, unsigned int len, void *priv)
{
	unsigned int msg_id = *(unsigned int *)data;
	struct mdp_ipi_comm_ack *msg = (struct mdp_ipi_comm_ack *)data;
	struct mtk_mdp_vpu *vpu = (struct mtk_mdp_vpu *)priv;

	vpu->failure = msg->status;
	if (msg->status == MDP_IPI_MSG_STATUS_OK) {
		unsigned long vpu_addr;

		switch (msg_id) {
		case VPU_MDP_INIT_ACK:
			/* mapping VPU address to kernel virtual address */
			vpu_addr = msg->shmem_addr;
			vpu->shmem_va = vpu_mapping_dm_addr(vpu->pdev,
							    (void *)vpu_addr);
			vpu->param = (struct mdp_process_param *)vpu->shmem_va;
			break;
		case VPU_MDP_DEINIT_ACK:
		case VPU_MDP_PROCESS_ACK:
		break;

		default:
			dev_err(&vpu->pdev->dev, "handle unknown ipi msg %x\n",
				msg_id);
			break;
		}
	}

	atomic_set(&vpu->event, 1);
	wake_up_interruptible(&vpu->wq);
}

static int mdp_vpu_wait_ack(struct mtk_mdp_vpu *vpu, unsigned int ms)
{
	int ret;

	ret = wait_event_interruptible_timeout(vpu->wq,
					       atomic_read(&vpu->event),
					       msecs_to_jiffies(ms));
	if (ret == 0) {
		dev_err(&vpu->pdev->dev, "wait vpu ack time out %dms\n", ms);
		return 1;
	} else if (-ERESTARTSYS == ret) {
		dev_err(&vpu->pdev->dev,
			"wait vpu ack interrupted by a signal\n");
		return 1;
	}

	atomic_set(&vpu->event, 0);

	return MDP_IPI_MSG_STATUS_OK;
}

static int mdp_vpu_send_msg(void *msg, int len, struct mtk_mdp_vpu *vpu)
{
	int err;
	unsigned int wait = 1;

	err = vpu_enable_clock(vpu->pdev);
	if (err) {
		dev_err(&vpu->pdev->dev, "Enable VPU clock failed %d\n", err);
		return err;
	}

	err = vpu_ipi_send(vpu->pdev, IPI_MDP, msg, len, wait);
	if (err != 0) {
		vpu_disable_clock(vpu->pdev);
		dev_err(&vpu->pdev->dev, "vpu_ipi_send fail status %d\n", err);
		return -EBUSY;
	}

	if (mdp_vpu_wait_ack(vpu, 2000)) {
		vpu_disable_clock(vpu->pdev);
		return -EBUSY;
	}
	vpu_disable_clock(vpu->pdev);

	return MDP_IPI_MSG_STATUS_OK;
}

int mtk_mdp_vpu_init(struct mtk_mdp_vpu *vpu, struct platform_device *pdev)
{
	int err;
	struct mdp_ipi_init *msg;

	memset(vpu, 0, sizeof(*vpu));
	atomic_set(&vpu->event, 0);
	init_waitqueue_head(&vpu->wq);
	vpu->pdev = vpu_get_plat_device(pdev);
	err = vpu_ipi_register(vpu->pdev, IPI_MDP, mdp_vpu_ipi_handler,
				   "mdp_vpu", (void *)vpu);
	if (err != 0) {
		dev_err(&vpu->pdev->dev,
			"vpu_ipi_registration fail status=%d\n",
			err);
		return -EBUSY;
	}

	msg = &vpu->init;
	msg->msg_id = AP_MDP_INIT;
	err = mdp_vpu_send_msg((void *)msg, sizeof(*msg), vpu);
	if (!err && vpu->failure != MDP_IPI_MSG_STATUS_OK)
		err = vpu->failure;

	return err;
}

int mtk_mdp_vpu_deinit(struct mtk_mdp_vpu *vpu)
{
	int err;
	struct mdp_ipi_deinit *msg;

	msg = &vpu->deinit;
	msg->msg_id = AP_MDP_DEINIT;
	err = mdp_vpu_send_msg((void *)msg, sizeof(*msg), vpu);
	if (!err && vpu->failure != MDP_IPI_MSG_STATUS_OK)
		err = vpu->failure;

	return err;
}

int mtk_mdp_vpu_process(struct mtk_mdp_vpu *vpu)
{
	int err;
	struct mdp_ipi_process *msg;

	msg = &vpu->proc;
	msg->msg_id = AP_MDP_PROCESS;
	err = mdp_vpu_send_msg((void *)msg, sizeof(*msg), vpu);
	if (!err && vpu->failure != MDP_IPI_MSG_STATUS_OK)
		err = vpu->failure;

	return err;
}

