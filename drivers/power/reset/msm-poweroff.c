// SPDX-License-Identifier: GPL-2.0-only
/* Copyright (c) 2013, The Linux Foundation. All rights reserved.
 */

#include <linux/delay.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/module.h>
#include <linux/reboot.h>
#include <linux/pm.h>

#define SC7180_SDI_DISABLE	0x1ffa000
#define QFPROM_OEM_CONFIG_ADDR  0x00786040

static void __iomem *msm_ps_hold;

void __iomem *msm_sdi_disable;
EXPORT_SYMBOL_GPL(msm_sdi_disable);

#ifdef CONFIG_RANDOMIZE_BASE
#define KASLR_OFFSET_PROP "qcom,msm-imem-kaslr_offset"
static void __iomem *kaslr_imem_addr;
#endif

void __iomem *qfprom_oem_config;
EXPORT_SYMBOL_GPL(qfprom_oem_config);

#ifdef CONFIG_POWER_RESET_MSM_DOWNLOAD_MODE
void __iomem *dload_imem_addr;
EXPORT_SYMBOL_GPL(dload_imem_addr);
#endif

static int deassert_pshold(struct notifier_block *nb, unsigned long action,
			   void *data)
{
	pr_err("QC-dump: deassert_pshold \n");
	writel(0, msm_ps_hold);
	mdelay(10000);

	return NOTIFY_DONE;
}

static struct notifier_block restart_nb = {
	.notifier_call = deassert_pshold,
	.priority = 128,
};

static void do_msm_poweroff(void)
{
	
   pr_err("QC-dump: do_msm_poweroff \n");
#if IS_ENABLED(CONFIG_POWER_RESET_MSM_DOWNLOAD_MODE)
	writel(0, dload_imem_addr);
	iounmap(dload_imem_addr);
#endif
	writel(1, msm_sdi_disable);
	deassert_pshold(&restart_nb, 0, NULL);
}

static int msm_restart_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct resource *mem;
#if defined(CONFIG_RANDOMIZE_BASE) || defined(CONFIG_POWER_RESET_MSM_DOWNLOAD_MODE)
	struct device_node *np;
#endif
    pr_err("QC-dump: msm_restart_probe \n");
	
#ifdef CONFIG_RANDOMIZE_BASE
#define KASLR_OFFSET_BIT_MASK	0x00000000FFFFFFFF
	np = of_find_compatible_node(NULL, NULL, KASLR_OFFSET_PROP);
	if (!np) {
		pr_err("unable to find DT imem KASLR_OFFSET node\n");
	} else {
		kaslr_imem_addr = of_iomap(np, 0);
		if (!kaslr_imem_addr)
			pr_err("unable to map imem KASLR offset\n");
	}

	if (kaslr_imem_addr) {
		__raw_writel(0xdead4ead, kaslr_imem_addr);
		__raw_writel(KASLR_OFFSET_BIT_MASK &
		(kimage_vaddr - KIMAGE_VADDR), kaslr_imem_addr + 4);
		__raw_writel(KASLR_OFFSET_BIT_MASK &
			((kimage_vaddr - KIMAGE_VADDR) >> 32),
			kaslr_imem_addr + 8);
		iounmap(kaslr_imem_addr);
	}
#endif
#ifdef CONFIG_POWER_RESET_MSM_DOWNLOAD_MODE
	np = of_find_compatible_node(NULL, NULL, "qcom,msm-imem-dload_mode");
	if (!np) {
		dev_err(dev, "unable to find qcom,msm-imem-dload_mode node\n");
	} else {
		dload_imem_addr = of_iomap(np, 0);
		if (!dload_imem_addr)
			dev_err(dev, "unable to map imem dload addr\n");
	}
	
	
	//dload_imem_addr=0x146aa000 + 0x1c00=0x146abc00;
	pr_err("QC-dump: dload_imem_addr=%x \n", dload_imem_addr);

	if (dload_imem_addr){
		writel(0xE47B337D, dload_imem_addr);
		pr_err("QC-dump writel(0xE47B337D, dload_imem_addr); ........\n");
		pr_err("QC-dump msm_restart_probe dload_imem=%#x \n", readl(dload_imem_addr));
	}
#endif
	mem = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	msm_ps_hold = devm_ioremap_resource(dev, mem);
	if (IS_ERR(msm_ps_hold))
		return PTR_ERR(msm_ps_hold);

	qfprom_oem_config = ioremap(QFPROM_OEM_CONFIG_ADDR, 0x4);
	pr_err("QC-dump: qfprom_oem_config=%x \n", qfprom_oem_config);
	pr_err("QC-dump msm_restart_probe readl(qfprom_oem_config)=%#x \n", readl(qfprom_oem_config));
	if (!qfprom_oem_config)
		return -ENXIO;
	//msm_sdi_disable = ioremap(SC7180_SDI_DISABLE, 0x4);
	pr_err("QC-dump: msm_sdi_disable=%x \n", msm_sdi_disable);
	if (!msm_sdi_disable)
		return -ENXIO;

	pr_err("QC-dump msm_restart_probe 111 dload_imem=%#x sdi=%#x \n", readl(dload_imem_addr), readl(msm_sdi_disable));
	register_restart_handler(&restart_nb);

	pr_err("QC-dump msm_restart_probe 222 dload_imem=%#x sdi=%#x \n", readl(dload_imem_addr), readl(msm_sdi_disable));
	
	pm_power_off = do_msm_poweroff;
	
	pr_err("QC-dump msm_restart_probe 333 dload_imem=%#x sdi=%#x \n", readl(dload_imem_addr), readl(msm_sdi_disable));


    //enable SDI by default
	//writel(0, msm_sdi_disable);
	//pr_err("QC-dump msm_restart_probe---2 dload_imem=%#x sdi=%#x \n", readl(dload_imem_addr), readl(msm_sdi_disable));

	return 0;
}

static const struct of_device_id of_msm_restart_match[] = {
	{ .compatible = "qcom,pshold", },
	{},
};
MODULE_DEVICE_TABLE(of, of_msm_restart_match);

static struct platform_driver msm_restart_driver = {
	.probe = msm_restart_probe,
	.driver = {
		.name = "msm-restart",
		.of_match_table = of_match_ptr(of_msm_restart_match),
	},
};

static int __init msm_restart_init(void)
{
	return platform_driver_register(&msm_restart_driver);
}
pure_initcall(msm_restart_init);
