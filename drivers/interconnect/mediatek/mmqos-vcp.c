// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2025 MediaTek Inc.
 * Author: Echo.Zhang <echo.zhang@mediatek.com>
 */

#include <linux/delay.h>
#include <linux/io.h>
#include <linux/iommu.h>
#if IS_ENABLED(CONFIG_MTK_VCP_RPROC)
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_vcp_public.h>
#endif
#include <linux/rpmsg.h>
#include <linux/rpmsg/mtk_rpmsg.h>

#include "mmqos-vcp.h"

static DEFINE_MUTEX(mmqos_vcp_pwr_mutex);
static DEFINE_MUTEX(mmqos_vcp_ipi_mutex);

#define MAX_RETRY_COUNT            (100)

static int vcp_mmqos_log;
static int vcp_smi_log;

void *mmqos_get_vcp_base(phys_addr_t *pa)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	if (pa)
		*pa = mmqos->mmqos_memory_pa;

	return mmqos->mmqos_memory_va;
}
EXPORT_SYMBOL_GPL(mmqos_get_vcp_base);

bool mmqos_is_init_done(void)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;

	return (mmqos_state != MMQOS_DISABLE) ? mmqos->mmqos_vcp_init_done : false;
}
EXPORT_SYMBOL_GPL(mmqos_is_init_done);

int mmqos_vcp_ipi_send(const u8 func, const u8 idx, u32 *data)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	struct mmqos_ipi_data slot = {
		func, idx, (mmqos->mmqos_memory_iova) >> 32, (u32)(mmqos->mmqos_memory_iova)};
	u32 mmqos_state = mmqos->mmqos_state;
	struct mtk_ipi_device *vcp_ipi_dev;
	struct mtk_vcp_device  *vcp_device;
	int ret = 0, retry = 0;
	u32 val;

	if (!mmqos_is_init_done())
		return -ENODEV;

	vcp_device = mmqos->vcp_device;

	mutex_lock(&mmqos_vcp_ipi_mutex);
	writel(vcp_mmqos_log, MEM_LOG_FLAG);
	writel(vcp_smi_log, MEM_SMI_LOG_FLAG);
	writel(mmqos_state, MEM_MMQOS_STATE);

	switch (func) {
	case FUNC_MMQOS_INIT:
		/* trigger mmqos in vcp to create topology */
		break;
	case FUNC_TEST:
		writel(idx, MEM_TEST);
		break;
	case FUNC_SYNC_STATE:
		/* change mmqos_state by adb command, should trigger sync state */
		break;
	}

	val = readl(MEM_IPI_SYNC_FUNC);
	mutex_unlock(&mmqos_vcp_ipi_mutex);

	while (!vcp_device->data->vcp_is_ready(MMQOS_FEATURE_ID) ||
	       (!(mmqos->mmqos_vcp_cb_ready) && func != FUNC_MMQOS_INIT)) {
		if (++retry > VCP_SYNC_TIMEOUT_MS) {
			ret = -ETIMEDOUT;
			mmqos_err(mmqos->dev, "ret:%d retry:%d ready:%d cb_ready:%d",
				  ret, retry,
				  vcp_device->data->vcp_is_ready(MMQOS_FEATURE_ID),
				  mmqos->mmqos_vcp_cb_ready);
			goto ipi_send_end;
		}

		mdelay(1);
	}

	vcp_ipi_dev = vcp_device->ipi_dev;
	if (!vcp_ipi_dev)
		goto ipi_lock_end;

	mutex_lock(&mmqos_vcp_ipi_mutex);
	writel(0, MEM_IPI_SYNC_DATA);
	writel(val | (1 << func), MEM_IPI_SYNC_FUNC);

	ret = vcp_device->ipi_ops->ipi_send(vcp_ipi_dev, IPI_OUT_MMQOS, &slot,
					    PIN_OUT_SIZE_MMQOS, IPI_TIMEOUT_MS);
	if (ret != IPI_ACTION_DONE)
		goto ipi_lock_end;

	retry = 0;
	while (!(readl(MEM_IPI_SYNC_DATA) & (1 << func))) {
		if (++retry > VCP_SYNC_TIMEOUT_MS) {
			ret = IPI_COMPL_TIMEOUT;
			mmqos_err(mmqos->dev,
				  "ret:%d rty:%d cb_rdy:%d slot:%#llx power:%d func:%#x",
				  ret, retry, mmqos->mmqos_vcp_cb_ready, *(u64 *)&slot,
				  mmqos->vcp_power, val);
			break;
		}

		if (!vcp_device->data->vcp_is_ready(MMQOS_FEATURE_ID)) {
			ret = -ETIMEDOUT;
			mmqos_err(mmqos->dev,
				  "ret:%d rty:%d cb_rdy:%d slot:%#llx power:%d func:%#x",
				  ret, retry, mmqos->mmqos_vcp_cb_ready, *(u64 *)&slot,
				  mmqos->vcp_power, val);
			break;
		}

		mdelay(1);
	}

	if (!ret)
		writel(val & ~readl(MEM_IPI_SYNC_DATA), MEM_IPI_SYNC_FUNC);

ipi_lock_end:
	val = readl(MEM_IPI_SYNC_FUNC);
	mutex_unlock(&mmqos_vcp_ipi_mutex);

ipi_send_end:
	if (ret)
		mmqos_err(mmqos->dev, "ret:%d rty:%d cb_rdy:%d slot:%#llx power:%d func:%#x",
			  ret, retry, mmqos->mmqos_vcp_cb_ready, *(u64 *)&slot,
			  mmqos->vcp_power, val);
	else
		mmqos_dbg(mmqos->dev, log_ipi,
			  "ret:%d rty:%d cb_rdy:%d slot:%#llx power:%d func:%#x",
			  ret, retry, mmqos->mmqos_vcp_cb_ready,
			  *(u64 *)&slot, mmqos->vcp_power, val);

	mmqos->mmqos_ipi_status = ret;

	return ret;
}
EXPORT_SYMBOL_GPL(mmqos_vcp_ipi_send);

int mtk_mmqos_enable_vcp(const bool enable)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	struct mtk_vcp_device  *vcp_device;
	int ret = 0;

	vcp_device = mmqos->vcp_device;
	if (vcp_device->data->vcp_is_suspending(vcp_device))
		return -EBUSY;

	mutex_lock(&mmqos_vcp_pwr_mutex);
	if (enable) {
		if (!mmqos->vcp_power) {
			ret = vcp_device->data->vcp_register_feature(vcp_device, MMQOS_FEATURE_ID);
			if (ret)
				goto enable_vcp_end;
		}
		mmqos->vcp_power += 1;
	} else {
		if (!mmqos->vcp_power) {
			ret = -EINVAL;
			goto enable_vcp_end;
		}

		if (mmqos->vcp_power == 1) {
			ret = vcp_device->data->vcp_deregister_feature(vcp_device,
								       MMQOS_FEATURE_ID);
			if (ret)
				goto enable_vcp_end;
		}
		mmqos->vcp_power -= 1;
	}

enable_vcp_end:
	if (ret)
		mmqos_err(mmqos->dev, "ret:%d enable:%d vcp_power:%d",
			  ret, enable, mmqos->vcp_power);
	else
		mmqos_dbg(mmqos->dev, log_vcp_pwr, "ret:%d enable:%d vcp_power:%d",
			  ret, enable, mmqos->vcp_power);

	mutex_unlock(&mmqos_vcp_pwr_mutex);

	return ret;
}
EXPORT_SYMBOL_GPL(mtk_mmqos_enable_vcp);

static int mmqos_vcp_notifier_callback(struct notifier_block *nb, unsigned long action, void *data)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();

	switch (action) {
	case VCP_EVENT_READY:
		mmqos_dbg(mmqos->dev, log_bw,
			  "receive VCP_EVENT_READY IPI_SYNC_FUNC=%#x IPI_SYNC_DATA=%#x",
			  readl(MEM_IPI_SYNC_FUNC), readl(MEM_IPI_SYNC_DATA));
		mmqos_vcp_ipi_send(FUNC_MMQOS_INIT, 0, NULL);
		mmqos->mmqos_vcp_cb_ready = true;
		break;
	case VCP_EVENT_STOP:
	case VCP_EVENT_SUSPEND:
		mmqos->mmqos_vcp_cb_ready = false;
		break;
	}

	return NOTIFY_DONE;
}

int mmqos_vcp_init_thread(void *data)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;
	struct platform_device *pdev = data;
	int retry_cnt = 10000;
	phandle  vcp_phandle;
	int retry = 0;

	while (request_module("mtk-vcp")) {
		if (++retry > retry_cnt) {
			mmqos_err(mmqos->dev, "failed to load mtk-vcp module");
			return -ENODEV;
		}

		ssleep(1);
	}

	if (of_property_read_u32(pdev->dev.of_node, "mediatek,vcp", &vcp_phandle)) {
		mmqos_err(mmqos->dev, "can't get vcp handle.\n");
		return -ENODEV;
	}

	mmqos->vcp_device = mtk_vcp_get_by_phandle(vcp_phandle);
	if (!mmqos->vcp_device) {
		mmqos_err(mmqos->dev, "get vcp device failed\n");
		return -ENODEV;
	}

	retry = 0;
	while (!mmqos->vcp_device->data->vcp_is_ready(MMQOS_FEATURE_ID)) {
		if (++retry > VCP_SYNC_TIMEOUT_MS) {
			mmqos_err(mmqos->dev, "VCP not ready");
			return -ETIMEDOUT;
		}
		mdelay(1);
	}

	retry = 0;
	while (mtk_mmqos_enable_vcp(true)) {
		if (++retry > MAX_RETRY_COUNT) {
			mmqos_err(mmqos->dev, "vcp is not power on yet");
			return -ETIMEDOUT;
		}
		ssleep(1);
	}

	mmqos->mmqos_memory_iova = mmqos->vcp_device->data->vcp_get_mem_iova(MMQOS_MEM_ID);
	mmqos->mmqos_memory_va = (void *)mmqos->vcp_device->data->vcp_get_mem_virt(MMQOS_MEM_ID);

	writel_relaxed(mmqos_state, MEM_MMQOS_STATE);

	mmqos->mmqos_vcp_init_done = true;

	mmqos_dbg(mmqos->dev, log_bw, "shared memory iova:%pa pa:%pa va:%#lx init_done:%d",
		  &mmqos->mmqos_memory_iova, &mmqos->mmqos_memory_pa,
		  (unsigned long)mmqos->mmqos_memory_va, mmqos->mmqos_vcp_init_done);

	mmqos->vcp_ready_notifier.notifier_call = mmqos_vcp_notifier_callback;
	mmqos->vcp_device->data->vcp_register_notify(MMQOS_FEATURE_ID, &mmqos->vcp_ready_notifier);

	mtk_mmqos_enable_vcp(false);

	return 0;
}
EXPORT_SYMBOL_GPL(mmqos_vcp_init_thread);

int mmqos_get_vcp_mmqos_log(char *buf, const struct kernel_param *kp)
{
	int len = 0, ret;

	if (!mmqos_is_init_done())
		return 0;

	ret = readl(MEM_LOG_FLAG);
	len += snprintf(buf + len, PAGE_SIZE - len, "MEM_LOG_FLAG:%#x", ret);

	return len;
}

int mmqos_set_vcp_mmqos_log(const char *val, const struct kernel_param *kp)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;
	u32 log = 0;
	int ret;

	if (!mmqos_is_init_done())
		return 0;

	ret = kstrtou32(val, 0, &log);
	if (ret) {
		mmqos_err(mmqos->dev, "failed:%d log:%#x", ret, log);
		return ret;
	}

	vcp_mmqos_log = log;
	mtk_mmqos_enable_vcp(true);
	ret = mmqos_vcp_ipi_send(FUNC_SYNC_STATE, mmqos_state, NULL);
	mtk_mmqos_enable_vcp(false);

	return 0;
}

static const struct kernel_param_ops mmqos_set_vcp_mmqos_log_ops = {
	.get = mmqos_get_vcp_mmqos_log,
	.set = mmqos_set_vcp_mmqos_log,
};

module_param_cb(vcp_mmqos_log, &mmqos_set_vcp_mmqos_log_ops, NULL, 0644);
MODULE_PARM_DESC(vcp_mmqos_log, "mmqos vcp log");

int mmqos_get_vcp_smi_log(char *buf, const struct kernel_param *kp)
{
	int len = 0, ret;

	if (!mmqos_is_init_done())
		return 0;

	ret = readl(MEM_SMI_LOG_FLAG);
	len += snprintf(buf + len, PAGE_SIZE - len, "MEM_SMI_LOG_FLAG:%#x", ret);

	return len;
}

int mmqos_set_vcp_smi_log(const char *val, const struct kernel_param *kp)
{
	struct mtk_mmqos *mmqos = mtk_mmqos_get_drv_data();
	u32 mmqos_state = mmqos->mmqos_state;
	u32 log = 0;
	int ret;

	if (!mmqos_is_init_done())
		return 0;

	ret = kstrtou32(val, 0, &log);
	if (ret) {
		mmqos_err(mmqos->dev, "failed:%d log:%#x", ret, log);
		return ret;
	}

	vcp_smi_log = log;
	mtk_mmqos_enable_vcp(true);
	ret = mmqos_vcp_ipi_send(FUNC_SYNC_STATE, mmqos_state, NULL);
	mtk_mmqos_enable_vcp(false);

	return 0;
}

static const struct kernel_param_ops mmqos_set_vcp_smi_log_ops = {
	.get = mmqos_get_vcp_smi_log,
	.set = mmqos_set_vcp_smi_log,
};
module_param_cb(vcp_smi_log, &mmqos_set_vcp_smi_log_ops, NULL, 0644);
MODULE_PARM_DESC(vcp_smi_log, "smi vcp log");

MODULE_LICENSE("GPL");
