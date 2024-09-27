// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2024 MediaTek Inc.
 */

#include <linux/sched/clock.h>

#include <linux/remoteproc/mtk_apu.h>

static void mtk_apu_timesync_work_func(struct work_struct *work)
{
	struct mtk_apu *apu = container_of(work, struct mtk_apu, timesync_work);
	u64 timesync_stamp;
	int ret;

	timesync_stamp = sched_clock();
	ret = mtk_apu_ipi_send(apu, MTK_APU_IPI_TIMESYNC, &timesync_stamp, sizeof(u64), 0);

	if (ret)
		dev_err(apu->dev, "%s: mtk_apu_ipi_send fail(%d)\n", __func__, ret);
}

static void mtk_apu_timesync_handler(void *data, u32 len, void *priv)
{
	struct mtk_apu *apu = (struct mtk_apu *)priv;
	u64 timesync_stamp;
	int ret=0;

	dev_dbg(apu->dev, "%s: timesync request received\n", __func__);
	if (!apu->platdata->flags.fast_on_off)
		queue_work(apu->timesync_workq, &apu->timesync_work);
	else {
		timesync_stamp = sched_clock();
		ret = mtk_apu_ipi_send(apu, MTK_APU_IPI_TIMESYNC, &timesync_stamp, sizeof(u64), 0);
		if (ret)
			dev_err(apu->dev, "%s: mtk_apu_ipi_send fail(%d)\n", __func__, ret);
	}
}

int mtk_apu_timesync_init(struct mtk_apu *apu)
{
	int ret;

	apu->timesync_workq = alloc_workqueue("apu_timesync", WQ_UNBOUND | WQ_HIGHPRI, 0);
	if (!apu->timesync_workq) {
		dev_err(apu->dev, "%s: failed to allocate wq for timesync\n", __func__);
		return -ENOMEM;
	}

	INIT_WORK(&apu->timesync_work, mtk_apu_timesync_work_func);

	ret = mtk_apu_ipi_register(apu, MTK_APU_IPI_TIMESYNC, NULL, mtk_apu_timesync_handler, apu);
	if (ret) {
		dev_err(apu->dev, "%s: failed to register IPI\n", __func__);
		destroy_workqueue(apu->timesync_workq);
		apu->timesync_workq = NULL;
		return ret;
	}

	return 0;
}

void mtk_apu_timesync_remove(struct mtk_apu *apu)
{
	mtk_apu_ipi_unregister(apu, MTK_APU_IPI_TIMESYNC);

	if (apu->timesync_workq)
		destroy_workqueue(apu->timesync_workq);
}
