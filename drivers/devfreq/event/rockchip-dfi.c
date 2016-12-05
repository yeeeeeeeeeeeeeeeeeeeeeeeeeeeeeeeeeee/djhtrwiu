/*
 * Copyright (c) 2016, Fuzhou Rockchip Electronics Co., Ltd
 * Author: Lin Huang <hl@rock-chips.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/devfreq.h>
#include <linux/devfreq-event.h>
#include <linux/kernel.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/slab.h>
#include <linux/list.h>
#include <linux/of.h>
#include <soc/rockchip/rk3399_dmc.h>

#include "../governor.h"

#define RK3399_DMC_NUM_CH	2

/* DDRMON_CTRL */
#define DDRMON_CTRL	0x04
#define CLR_DDRMON_CTRL	(0x1f0000 << 0)
#define LPDDR4_EN	(0x10001 << 4)
#define HARDWARE_EN	(0x10001 << 3)
#define HARDWARE_DIS	(0x10000 << 3)
#define LPDDR3_EN	(0x10001 << 2)
#define SOFTWARE_EN	(0x10001 << 1)
#define SOFTWARE_DIS	(0x10000 << 1)
#define TIME_CNT_EN	(0x10001 << 0)
#define TIME_CNT_DIS	(0x10000 << 0)

/* DDRMON_INT_STATUS */
#define CH0_BELOW_INT	BIT(0)
#define CH0_OVER_INT	BIT(1)
#define CH1_BELOW_INT	BIT(2)
#define CH1_OVER_INT	BIT(3)
#define CH_THREATHOHLD_MASK	0x0f

#define DDRMON_INT_STATUS		0x08
#define DDRMON_INT_MASK			0x0c
#define DDRMON_TIMER_COUNT		0x10
#define DDRMON_FLOOR_NUM		0x14
#define DDRMON_TOP_NUM			0x18
#define DDRMON_CH0_COUNT_NUM		0x28
#define DDRMON_CH0_DFI_ACCESS_NUM	0x2c
#define DDRMON_CH1_COUNT_NUM		0x3c
#define DDRMON_CH1_DFI_ACCESS_NUM	0x40

/* pmu grf */
#define PMUGRF_OS_REG2	0x308
#define DDRTYPE_SHIFT	13
#define DDRTYPE_MASK	7

/* DDRMON_TIMER_COUNT count base on 24M, 119047 * (1 / 24000000) = 50ms */
#define TIMER_MS		50

#define CLK1M_CYCLE_TO_1MS	1000

#define DFI_TARGET_LOAD		15
#define DFI_DOWNDIFFERENTIAL	5

enum {
	DDR3 = 3,
	LPDDR3 = 6,
	LPDDR4 = 7,
	UNUSED = 0xFF
};

struct dmc_usage {
	u32 access;
	u32 total;
};

/*
 * The dfi controller can monitor DDR load. It has an upper and lower threshold
 * for the operating points. Whenever the usage leaves these bounds an event is
 * generated to indicate the DDR frequency should be changed.
 */
struct rockchip_dfi {
	struct devfreq_event_dev *edev;
	struct devfreq_event_desc *desc;
	struct dmc_usage ch_usage[RK3399_DMC_NUM_CH];
	struct device *dev;
	void __iomem *regs;
	struct regmap *regmap_pmu;
	struct clk *clk;
	int irq;
	u32 top;
	u32 floor;
};

static int rockchip_dfi_calc_threshold(struct devfreq_event_dev *edev)
{
	struct rockchip_dfi *info = devfreq_event_get_drvdata(edev);
	struct rk3399_dmcfreq *dmcfreq = dev_get_drvdata(&edev->dev);
	int floor_num, top_num, top_percentage, floor_percentage;
	u64 total_num;

	if (!dmcfreq)
		return 0;

	top_percentage = DFI_TARGET_LOAD;
	floor_percentage = DFI_DOWNDIFFERENTIAL;
	total_num = TIMER_MS * (dmcfreq->rate / 1000 / 1000) *
		    CLK1M_CYCLE_TO_1MS;

	top_num = div_u64((u64) (total_num * (top_percentage + 1)), 100);

	/* Cycle is burst4, so divide by 4 */
	do_div(top_num, 4);
	if (dmcfreq->rate == dmcfreq->max_freq)
		info->top = 0;
	else
		info->top = top_num;

	floor_num = div_u64((u64) ((top_percentage - floor_percentage - 1) *
				    total_num), 100);
	do_div(floor_num, 4);

	if (dmcfreq->rate == dmcfreq->min_freq)
		info->floor = 0;
	else
		info->floor = floor_num;

	return 0;
}

static void rockchip_dfi_set_threshold(struct devfreq_event_dev *edev)
{
	struct rockchip_dfi *info = devfreq_event_get_drvdata(edev);
	void __iomem *dfi_regs = info->regs;

	writel_relaxed(info->top, dfi_regs + DDRMON_TOP_NUM);
	writel_relaxed(info->floor, dfi_regs + DDRMON_FLOOR_NUM);
}

static void rockchip_dfi_start_hardware_counter(struct devfreq_event_dev *edev)
{
	struct rockchip_dfi *info = devfreq_event_get_drvdata(edev);
	void __iomem *dfi_regs = info->regs;
	u32 val;
	u32 ddr_type;

	/* get ddr type */
	regmap_read(info->regmap_pmu, PMUGRF_OS_REG2, &val);
	ddr_type = (val >> DDRTYPE_SHIFT) & DDRTYPE_MASK;

	/* clear DDRMON_CTRL setting */
	writel_relaxed(CLR_DDRMON_CTRL, dfi_regs + DDRMON_CTRL);

	/* set ddr type to dfi */
	if (ddr_type == LPDDR3)
		writel_relaxed(LPDDR3_EN, dfi_regs + DDRMON_CTRL);
	else if (ddr_type == LPDDR4)
		writel_relaxed(LPDDR4_EN, dfi_regs + DDRMON_CTRL);

	/* enable count, use hardware mode */
	writel_relaxed(HARDWARE_EN, dfi_regs + DDRMON_CTRL);

	/* DDRMON_TIMER_COUNT count base on 24M */
	val = TIMER_MS * 24 * CLK1M_CYCLE_TO_1MS;
	writel_relaxed(val, dfi_regs + DDRMON_TIMER_COUNT);

	/* enable chx_over_init and chx_below_init */
	writel_relaxed(0xfffffff0, dfi_regs + DDRMON_INT_MASK);

	/* clear irq status */
	writel_relaxed(0x0000ffff, dfi_regs + DDRMON_INT_STATUS);

	/* enable time count */
	writel_relaxed(TIME_CNT_EN, dfi_regs + DDRMON_CTRL);
}

static void rockchip_dfi_stop_hardware_counter(struct devfreq_event_dev *edev)
{
	struct rockchip_dfi *info = devfreq_event_get_drvdata(edev);
	void __iomem *dfi_regs = info->regs;

	/* disable all irq */
	writel_relaxed(0xffffffff, dfi_regs + DDRMON_INT_MASK);

	/* clear irq status */
	writel_relaxed(0x0000ffff, dfi_regs + DDRMON_INT_STATUS);

	writel_relaxed(HARDWARE_DIS, dfi_regs + DDRMON_CTRL);
	writel_relaxed(TIME_CNT_DIS, dfi_regs + DDRMON_CTRL);
}

static int rockchip_dfi_get_busier_ch(struct devfreq_event_dev *edev)
{
	struct rockchip_dfi *info = devfreq_event_get_drvdata(edev);
	u32 tmp, max = 0;
	u32 i, busier_ch = 0;
	void __iomem *dfi_regs = info->regs;

	/* Find out which channel is busier */
	for (i = 0; i < RK3399_DMC_NUM_CH; i++) {
		info->ch_usage[i].access = readl_relaxed(dfi_regs +
				DDRMON_CH0_DFI_ACCESS_NUM + i * 20) * 4;
		info->ch_usage[i].total = readl_relaxed(dfi_regs +
				DDRMON_CH0_COUNT_NUM + i * 20);
		tmp = info->ch_usage[i].access;
		if (tmp > max) {
			busier_ch = i;
			max = tmp;
		}
	}

	return busier_ch;
}

static int rockchip_dfi_disable(struct devfreq_event_dev *edev)
{
	struct rockchip_dfi *info = devfreq_event_get_drvdata(edev);

	rockchip_dfi_stop_hardware_counter(edev);
	clk_disable_unprepare(info->clk);

	return 0;
}

static int rockchip_dfi_enable(struct devfreq_event_dev *edev)
{
	struct rockchip_dfi *info = devfreq_event_get_drvdata(edev);
	int ret;

	ret = clk_prepare_enable(info->clk);
	if (ret) {
		dev_err(&edev->dev, "failed to enable dfi clk: %d\n", ret);
		return ret;
	}
	rockchip_dfi_start_hardware_counter(edev);

	return 0;
}

static int rockchip_dfi_set_event(struct devfreq_event_dev *edev)
{
	/*
	 * after ddr dvfs, need to reconfig floor/top
	 * number base on new ddr frequency
	 */
	rockchip_dfi_calc_threshold(edev);
	rockchip_dfi_set_threshold(edev);

	return 0;
}

static int rockchip_dfi_get_event(struct devfreq_event_dev *edev,
				  struct devfreq_event_data *edata)
{
	struct rockchip_dfi *info = devfreq_event_get_drvdata(edev);
	int busier_ch;

	busier_ch = rockchip_dfi_get_busier_ch(edev);

	edata->load_count = info->ch_usage[busier_ch].access;
	edata->total_count = info->ch_usage[busier_ch].total;

	return 0;
}

static irqreturn_t ddrmon_thread_isr(int irq, void *data)
{
	struct rockchip_dfi *info = data;
	struct rk3399_dmcfreq *dmcfreq = dev_get_drvdata(&info->edev->dev);

	if (!dmcfreq)
		return IRQ_HANDLED;

	mutex_lock(&dmcfreq->devfreq->lock);
	update_devfreq(dmcfreq->devfreq);
	mutex_unlock(&dmcfreq->devfreq->lock);

	return IRQ_HANDLED;
}

static irqreturn_t ddrmon_isr(int irq, void *dev_id)
{
	struct rockchip_dfi *info = dev_id;
	void __iomem *dfi_regs = info->regs;
	bool handled = false;
	u32 val;

	val = readl_relaxed(dfi_regs + DDRMON_INT_STATUS);

	/* if threshold irq, call wake thread */
	if (val & CH_THREATHOHLD_MASK) {
		handled = true;
		rockchip_dfi_get_busier_ch(info->edev);
	}

	/* clear irq status */
	writel_relaxed(0x0000ffff, dfi_regs + DDRMON_INT_STATUS);

	return handled ? IRQ_WAKE_THREAD : IRQ_NONE;
}

static const struct devfreq_event_ops rockchip_dfi_ops = {
	.disable = rockchip_dfi_disable,
	.enable = rockchip_dfi_enable,
	.get_event = rockchip_dfi_get_event,
	.set_event = rockchip_dfi_set_event,
};

static const struct of_device_id rockchip_dfi_id_match[] = {
	{ .compatible = "rockchip,rk3399-dfi" },
	{ },
};

static int rockchip_dfi_get_target(struct devfreq *devfreq, unsigned long *freq)
{
	int err;
	struct devfreq_dev_status *stat;
	unsigned long long a;
	unsigned long max = (devfreq->max_freq) ? devfreq->max_freq : UINT_MAX;

	if (devfreq->stop_polling) {
		*freq = devfreq->suspend_freq;
		return 0;
	}

	err = devfreq_update_stats(devfreq);
	if (err)
		return err;

	stat = &devfreq->last_status;

	if (stat->total_time == 0) {
		*freq = max;
		return 0;
	}

	if (stat->busy_time >= (1 << 24) || stat->total_time >= (1 << 24)) {
		stat->busy_time >>= 7;
		stat->total_time >>= 7;
	}

	if (stat->busy_time * 100 < DFI_TARGET_LOAD * stat->total_time &&
	    stat->busy_time * 100 >= (DFI_TARGET_LOAD - DFI_DOWNDIFFERENTIAL) *
				     stat->total_time) {
		*freq = stat->current_frequency;
		return 0;
	}

	a = stat->busy_time * stat->current_frequency;
	a = div_u64(a, stat->total_time);
	a *= 100;
	a = div_u64(a, DFI_TARGET_LOAD);
	*freq = (unsigned long)a;

	if (devfreq->min_freq && *freq < devfreq->min_freq)
		*freq = devfreq->min_freq;
	if (devfreq->max_freq && *freq > devfreq->max_freq)
		*freq = devfreq->max_freq;

	return 0;
}

static int rockchip_dfi_event_handler(struct devfreq *devfreq,
				      unsigned int event, void *data)
{
	switch (event) {
	case DEVFREQ_GOV_START:
		devfreq_monitor_start(devfreq);
		break;
	case DEVFREQ_GOV_STOP:
		devfreq_monitor_stop(devfreq);
		break;
	case DEVFREQ_GOV_INTERVAL:
		devfreq_interval_update(devfreq, (unsigned int *)data);
		break;
	case DEVFREQ_GOV_SUSPEND:
		devfreq_monitor_suspend(devfreq);
		break;
	case DEVFREQ_GOV_RESUME:
		devfreq_monitor_resume(devfreq);
		break;
	default:
		break;
	}

	return 0;
}

static struct devfreq_governor rk_dfi_governor = {
	.name = "rockchip-dfi",
	.get_target_freq = rockchip_dfi_get_target,
	.event_handler = rockchip_dfi_event_handler,
};

static ssize_t show_target_load(struct device *dev,
				struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t store_target_load(struct device *dev,
				 struct device_attribute *attr, const char *buf,
				 size_t count)
{
	return 0;
}

static ssize_t show_down_throttle_ms(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t store_down_throttle_ms(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	return 0;
}

static ssize_t show_hysteresis(struct device *dev,
			       struct device_attribute *attr, char *buf)
{
	return 0;
}

static ssize_t store_hysteresis(struct device *dev,
				struct device_attribute *attr, const char *buf,
				size_t count)
{
	return 0;
}

/* TODO: Add attribute for setting sample time? */
static DEVICE_ATTR(target_load, 0644, show_target_load, store_target_load);
static DEVICE_ATTR(down_throttle_ms, 0644, show_down_throttle_ms,
		   store_down_throttle_ms);
static DEVICE_ATTR(hysteresis, 0644, show_hysteresis, store_hysteresis);
static struct attribute *dev_entries[] = {
	&dev_attr_target_load.attr,
	&dev_attr_down_throttle_ms.attr,
	&dev_attr_hysteresis.attr,
	NULL,
};

static int rockchip_dfi_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct rockchip_dfi *data;
	struct resource *res;
	struct devfreq_event_desc *desc;
	struct device_node *np = pdev->dev.of_node, *node;
	int irq, err;

	data = devm_kzalloc(dev, sizeof(struct rockchip_dfi), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	data->regs = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(data->regs))
		return PTR_ERR(data->regs);

	data->clk = devm_clk_get(dev, "pclk_ddr_mon");
	if (IS_ERR(data->clk)) {
		dev_err(dev, "Cannot get the clk dmc_clk\n");
		return PTR_ERR(data->clk);
	};

	/* try to find the optional reference to the pmu syscon */
	node = of_parse_phandle(np, "rockchip,pmu", 0);
	if (node) {
		data->regmap_pmu = syscon_node_to_regmap(node);
		if (IS_ERR(data->regmap_pmu))
			return PTR_ERR(data->regmap_pmu);
	}
	data->dev = dev;

	desc = devm_kzalloc(dev, sizeof(*desc), GFP_KERNEL);
	if (!desc)
		return -ENOMEM;

	desc->ops = &rockchip_dfi_ops;
	desc->driver_data = data;
	desc->name = np->name;
	data->desc = desc;

	data->edev = devm_devfreq_event_add_edev(&pdev->dev, desc);
	if (IS_ERR(data->edev)) {
		dev_err(&pdev->dev,
			"failed to add devfreq-event device\n");
		return PTR_ERR(data->edev);
	}

	irq = platform_get_irq(pdev, 0);
	if (irq <= 0) {
		dev_err(&pdev->dev, "Failed to get IRQ\n");
		return -ENODEV;
	}
	data->irq = irq;

	platform_set_drvdata(pdev, data);

	err = devm_request_threaded_irq(&pdev->dev, irq, ddrmon_isr,
					ddrmon_thread_isr, 0,
					dev_name(dev), data);
	if (err) {
		dev_err(&pdev->dev, "Interrupt request failed\n");
		return err;
	}

	err = devfreq_add_governor(&rk_dfi_governor);
	if (err)
		dev_err(&pdev->dev, "Failed to add dfi governor\n");

	return err;
}

static int rockchip_dfi_remove(struct platform_device *pdev)
{
	int ret = devfreq_remove_governor(&rk_dfi_governor);

	if (ret)
		dev_err(&pdev->dev, "Failed to remove dfi governor\n");

	return ret;
}

static struct platform_driver rockchip_dfi_driver = {
	.probe	= rockchip_dfi_probe,
	.remove = rockchip_dfi_remove,
	.driver = {
		.name	= "rockchip-dfi",
		.of_match_table = rockchip_dfi_id_match,
	},
};
module_platform_driver(rockchip_dfi_driver);

MODULE_LICENSE("GPL v2");
MODULE_AUTHOR("Lin Huang <hl@rock-chips.com>");
MODULE_DESCRIPTION("Rockchip DFI driver");
