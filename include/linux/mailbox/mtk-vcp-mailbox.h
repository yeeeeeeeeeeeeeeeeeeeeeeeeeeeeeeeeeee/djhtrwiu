/* SPDX-License-Identifier: (GPL-2.0 OR MIT) */
/*
 * Copyright (c) 2024 MediaTek Inc.
 */

#ifndef __MTK_VCP_MAILBOX_H__
#define __MTK_VCP_MAILBOX_H__

#include <linux/completion.h>
#include <linux/mailbox_client.h>
#include <linux/platform_device.h>

/* mbox slot size definition: 1 slot for 4 bytes */
#define MBOX_SLOT_MAX_SIZE	0x40
#define MBOX_SLOT_SIZE	0x4
#define MAX_SLOT_NUM	64
#define VCP_MBOX_NUM	5
#define MBOX_SLOT_ALIGN	2

/* IPI result definition */
#define IPI_ACTION_DONE	  0
#define IPI_DEV_ILLEGAL	 -1 /* ipi device is not initial */
#define IPI_DUPLEX		 -2 /* the ipi has be registered */
#define IPI_UNAVAILABLE	 -3 /* can't find this ipi pin define */
#define IPI_NO_MSGBUF		 -4 /* receiver doesn't has message buffer */
#define IPI_NO_MEMORY		 -5 /* message length is large than defined */
#define IPI_PIN_BUSY		 -6 /* send message timeout */
#define IPI_COMPL_TIMEOUT	 -7 /* polling or wait for ack ipi timeout */
#define IPI_PRE_CB_FAIL	 -8 /* pre-callback fail */
#define IPI_POST_CB_FAIL	 -9 /* post-callback fail */
#define IPI_MBOX_ERR		-99 /* some error from rpmsg layer */

/* mbox recv action definition */
enum MBOX_RECV_OPT {
	MBOX_RECV_MESSAGE  = 0,
	MBOX_RECV_ACK      = 1,
};

/* mbox send action definition */
enum MBOX_RETURN {
	MBOX_POST_CB_ERR  = -8,
	MBOX_PRE_CB_ERR   = -7,
	MBOX_READ_SZ_ERR  = -6,
	MBOX_WRITE_SZ_ERR = -5,
	MBOX_PARA_ERR     = -4,
	MBOX_CONFIG_ERR   = -3,
	MBOX_IRQ_ERR      = -2,
	MBOX_PLT_ERR      = -1,
	MBOX_DONE         =  0,
	MBOX_PIN_BUSY     =  1,
};

struct mtk_ipi_info {
	void *msg;
	u32 len;
	u32 id;
	u32 recv_opt;
	u32 index;
	u32 slot_ofs;
	void __iomem *base;
	u32 irq_status;
};

#endif
