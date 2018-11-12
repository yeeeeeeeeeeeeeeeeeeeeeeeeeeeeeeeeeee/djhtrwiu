// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018, Linaro Ltd
 */
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/soc/qcom/aoss-qmp.h>

#include <dt-bindings/power/qcom-aoss-qmp.h>

struct qmp_pd {
	struct qmp *qmp;

	struct generic_pm_domain pd;

	const char *name;
};

#define to_qmp_pd_resource(res) container_of(res, struct qmp_pd, pd)

struct qmp_pd_resource {
	const char *name;
	int (*on)(struct generic_pm_domain *domain);
	int (*off)(struct generic_pm_domain *domain);
};

static int qmp_pd_clock_toggle(struct qmp_pd *res, bool enable)
{
	char buf[96];
	size_t n;

	n = snprintf(buf, sizeof(buf), "{class: clock, res: %s, val: %d}",
		     res->name, !!enable);
	return qmp_send(res->qmp, buf, n);
}

static int qmp_pd_clock_on(struct generic_pm_domain *domain)
{
	return qmp_pd_clock_toggle(to_qmp_pd_resource(domain), true);
}

static int qmp_pd_clock_off(struct generic_pm_domain *domain)
{
	return qmp_pd_clock_toggle(to_qmp_pd_resource(domain), false);
}

static int qmp_pd_image_toggle(struct qmp_pd *res, bool enable)
{
	char buf[96];
	size_t n;

	n = snprintf(buf, sizeof(buf),
		     "{class: image, res: load_state, name: %s, val: %s}",
		     res->name, enable ? "on" : "off");
	return qmp_send(res->qmp, buf, sizeof(buf));
}

static int qmp_pd_image_on(struct generic_pm_domain *domain)
{
	return qmp_pd_image_toggle(to_qmp_pd_resource(domain), true);
}

static int qmp_pd_image_off(struct generic_pm_domain *domain)
{
	return qmp_pd_image_toggle(to_qmp_pd_resource(domain), false);
}

static const struct qmp_pd_resource sdm845_resources[] = {
	[AOSS_QMP_QDSS_CLK] = { "qdss", qmp_pd_clock_on, qmp_pd_clock_off },
	[AOSS_QMP_LS_CDSP] = { "cdsp", qmp_pd_image_on, qmp_pd_image_off },
	[AOSS_QMP_LS_LPASS] = { "adsp", qmp_pd_image_on, qmp_pd_image_off },
	[AOSS_QMP_LS_MODEM] = { "modem", qmp_pd_image_on, qmp_pd_image_off },
	[AOSS_QMP_LS_SLPI] = { "slpi", qmp_pd_image_on, qmp_pd_image_off },
	[AOSS_QMP_LS_SPSS] = { "spss", qmp_pd_image_on, qmp_pd_image_off },
	[AOSS_QMP_LS_VENUS] = { "venus", qmp_pd_image_on, qmp_pd_image_off },
};

static int qmp_pd_probe(struct platform_device *pdev)
{
	struct genpd_onecell_data *data;
	struct qmp_pd *res;
	struct qmp *qmp;
	size_t num = ARRAY_SIZE(sdm845_resources);
	int i;

	qmp = dev_get_drvdata(pdev->dev.parent);
	if (!qmp)
		return -EINVAL;

	res = devm_kcalloc(&pdev->dev, num, sizeof(*res), GFP_KERNEL);
	if (!res)
		return -ENOMEM;

	data = devm_kzalloc(&pdev->dev, sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	data->domains = devm_kcalloc(&pdev->dev, num, sizeof(*data->domains),
				     GFP_KERNEL);

	for (i = 0; i < num; i++) {
		pm_genpd_init(&res[i].pd, NULL, true);
		res[i].qmp = qmp;
		res[i].name = sdm845_resources[i].name;

		res[i].pd.name = sdm845_resources[i].name;
		res[i].pd.power_on = sdm845_resources[i].on;
		res[i].pd.power_off = sdm845_resources[i].off;

		data->domains[data->num_domains++] = &res[i].pd;
	}

	return of_genpd_add_provider_onecell(pdev->dev.of_node, data);
}

static const struct of_device_id qmp_pd_dt_match[] = {
	{ .compatible = "qcom,sdm845-aoss-qmp-pd", },
	{}
};
MODULE_DEVICE_TABLE(of, qmp_pd_dt_match);

static struct platform_driver qmp_pd_driver = {
	.driver = {
		.name		= "aoss_qmp_pd",
		.of_match_table	= qmp_pd_dt_match,
	},
	.probe = qmp_pd_probe,
};
module_platform_driver(qmp_pd_driver);

MODULE_DESCRIPTION("Qualcomm AOSS QMP load-state driver");
MODULE_LICENSE("GPL v2");
