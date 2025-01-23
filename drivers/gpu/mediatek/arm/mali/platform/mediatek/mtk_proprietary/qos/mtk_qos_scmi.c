// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 */

#include "linux/module.h"
#include "linux/mutex.h"
#include "linux/of.h"
#include "linux/scmi_protocol.h"
#include "mtk_qos_common.h"
#include "mtk_qos_ipi.h"
#include "tinysys-scmi.h"

#define TO_STRING(CMD) #CMD
#define CHECK_COMMAND(CMD) \
	if (cmd == CMD)    \
	return TO_STRING(CMD)

static int scmi_qos_id;
static struct scmi_tinysys_info_st *_tinfo;
static DEFINE_MUTEX(qos_ipi_mutex);
static int qos_sspm_ready;

static const char *to_string(unsigned int cmd)
{
	CHECK_COMMAND(QOS_IPI_QOS_ENABLE);
	CHECK_COMMAND(QOS_IPI_SETUP_GPU_INFO);

	return "UNDEFINED";
}

static void qos_sspm_enable(void)
{
	struct qos_ipi_data qos_ipi_d;

	qos_ipi_d.cmd = QOS_IPI_QOS_ENABLE;
	qos_ipi_to_sspm_scmi_command(qos_ipi_d.cmd, 0, 0, 0, 0);
}

int qos_ipi_to_sspm_scmi_command(unsigned int cmd, unsigned int p1,
				 unsigned int p2, unsigned int p3,
				 unsigned int p4)
{
	int ret, ackdata = 0;
	struct scmi_tinysys_status rvalue = { 0 };

	mutex_lock(&qos_ipi_mutex);

	if (cmd >= NR_QOS_IPI) {
		dev_err(qos_get_device(), "qos ipi cmd get error %d\n", cmd);
		goto error;
	}

	if (qos_sspm_ready != 1) {
		dev_err(qos_get_device(), "qos ipi not ready, skip cmd=%d\n",
			cmd);
		goto error;
	}

	switch (p4) {
	case QOS_IPI_SCMI_SET:
		ret = scmi_tinysys_common_set(_tinfo->ph, scmi_qos_id, cmd, p1,
					      p2, p3, p4);
		if (ret) {
			dev_err(qos_get_device(),
				"qos ipi cmd %d send fail ret %d\n", cmd, ret);
			goto error;
		}
		dev_info(qos_get_device(),
			 "qos send ipi to sspm cmd %d (%s) success\n", cmd,
			 to_string(cmd));
		ackdata = rvalue.r1;
		break;
	case QOS_IPI_SCMI_GET:
		ret = scmi_tinysys_common_get(_tinfo->ph, scmi_qos_id, cmd,
					      &rvalue);
		if (ret) {
			dev_err(qos_get_device(),
				"qos ipi cmd %d ack fail ret %d return_val %d %d\n",
				cmd, ret, rvalue.r1, rvalue.r2);
			goto error;
		}
		ackdata = rvalue.r1;
		dev_dbg(qos_get_device(),
			"QOS_IPI_SCMI_GET, ackdata %d, %d, %d, ret %d\n",
			rvalue.r1, rvalue.r2, rvalue.r3, ret);

		if (!ackdata) {
			dev_err(qos_get_device(),
				"qos ipi cmd %d ack fail, ackdata=%d\n", cmd,
				ackdata);
			goto error;
		}
		break;
	}
	mutex_unlock(&qos_ipi_mutex);
	return ackdata;
error:
	mutex_unlock(&qos_ipi_mutex);
	return -1;
}
EXPORT_SYMBOL_GPL(qos_ipi_to_sspm_scmi_command);

void qos_ipi_init(struct mtk_qos *qos)
{
	unsigned int ret;

	if (!qos || !qos->dev)
		return;

	_tinfo = get_scmi_tinysys_info();

	ret = of_property_read_u32(_tinfo->sdev->dev.of_node, "scmi-qos",
				   &scmi_qos_id);
	if (ret) {
		dev_err(qos->dev, "get scmi-qos fail, ret %d\n", ret);
		qos_sspm_ready = -2;
		return;
	}

	ret = scmi_tinysys_event_notify(scmi_qos_id, 1);
	if (ret)
		dev_err(qos->dev, "qos event notify fail ...");

	qos_sspm_ready = 1;
	qos_sspm_enable();
	dev_info(qos->dev, "%s ready!\n", __func__);
}
EXPORT_SYMBOL_GPL(qos_ipi_init);
