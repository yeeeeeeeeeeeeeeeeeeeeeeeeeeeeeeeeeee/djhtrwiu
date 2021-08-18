/*
 * Copyright 2021 Semihalf
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along with
 * this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/device.h>
#include <linux/reset.h>
#include <linux/delay.h>

#include "../vfio_platform_private.h"

#define DRIVER_VERSION  "0.1"
#define DRIVER_AUTHOR   "Tomasz Nowicki <tn@semihalf.com>"
#define DRIVER_DESC     "Reset support for Qualcomm Trogdor VFIO platform devices"

int vfio_platform_qcom_wcn3990_wifi_reset(struct vfio_platform_device *vdev)
{
	return 0;
}

module_vfio_reset_handler("qcom,wcn3990-wifi",
			  vfio_platform_qcom_wcn3990_wifi_reset);

int vfio_platform_qcom_sdhci_reset(struct vfio_platform_device *vdev)
{
	return 0;
}

module_vfio_reset_handler("qcom,sc7180-sdhci", vfio_platform_qcom_sdhci_reset);

int vfio_platform_dwc3_xhci_reset(struct vfio_platform_device *vdev)
{
	struct device *dev = vdev->device;
	struct device_node *np = dev->of_node, *dwc3_np;
	struct reset_control *resets;
	int ret;

	resets = devm_reset_control_array_get_optional_exclusive(dev);
	if (IS_ERR(resets)) {
		ret = PTR_ERR(resets);
		dev_err(dev, "failed to get resets, err=%d\n", ret);
		goto reset_out;
	}

	ret = reset_control_assert(resets);
	if (ret) {
		dev_err(dev, "failed to assert resets, err=%d\n", ret);
		goto reset_out;
	}

	usleep_range(10, 1000);

	ret = reset_control_deassert(resets);
	if (ret) {
		dev_err(dev, "failed to deassert resets, err=%d\n", ret);
	}

reset_out:

	dwc3_np = of_get_child_by_name(np, "dwc3");
	if (!dwc3_np) {
		dev_err(dev, "failed to find dwc3 core child\n");
		return -ENODEV;
	}

	ret = of_platform_populate(np, NULL, NULL, dev);
	if (ret) {
		dev_err(dev, "failed to register dwc3 core - %d\n", ret);
		return ret;
	}

	return 0;
}

module_vfio_reset_handler("qcom,sc7180-dwc3", vfio_platform_dwc3_xhci_reset);

int vfio_platform_qcom_xhci_reset(struct vfio_platform_device *vdev)
{
	return 0;
}

module_vfio_reset_handler("snps,dwc3", vfio_platform_qcom_xhci_reset);

/****************************************************************/
/* GENIQUP */

/* EC + SPI */
int vfio_platform_geni_ec_reset(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("google,cros-ec-spi", vfio_platform_geni_ec_reset);

/* CR50 + SPI */
int vfio_platform_geni_cr50_reset(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("xxxgoogle,cr50", vfio_platform_geni_cr50_reset);

/* GENIQUP SPI */

int vfio_platform_geni_spi_reset(struct vfio_platform_device *vdev)
{
	return devm_of_platform_populate(vdev->device);
}
module_vfio_reset_handler("xxxqcom,geni-spi", vfio_platform_geni_spi_reset);

/* MDSS DSI bridge + I2C */
int vfio_platform_geni_dsi_bridge_reset(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("ti,sn65dsi86", vfio_platform_geni_dsi_bridge_reset);

/* touchscreen + I2C */
int vfio_platform_geni_touchscreen_reset(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("xxxhid-over-i2c", vfio_platform_geni_touchscreen_reset);

/* proximity + I2C */
int vfio_platform_geni_proximity_reset(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("semtech,sx9310", vfio_platform_geni_proximity_reset);

/* trackpad + I2C */
int vfio_platform_geni_trackpad_reset(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("elan,ekth3000", vfio_platform_geni_trackpad_reset);

/* GENIQUP I2C */

int vfio_platform_geni_i2c_reset(struct vfio_platform_device *vdev)
{
	return devm_of_platform_populate(vdev->device);
}
module_vfio_reset_handler("xxxqcom,geni-i2c", vfio_platform_geni_i2c_reset);

/* bluetooth + UART */
int vfio_platform_geni_bluetooth_reset(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("xxxqcom,wcn3991-bt", vfio_platform_geni_bluetooth_reset);

/* GENIQUP UART */

int vfio_platform_geni_uart_reset(struct vfio_platform_device *vdev)
{
	return devm_of_platform_populate(vdev->device);
}
module_vfio_reset_handler("xxxqcom,geni-uart", vfio_platform_geni_uart_reset);

int vfio_platform_geni_debug_uart_reset(struct vfio_platform_device *vdev)
{
	return devm_of_platform_populate(vdev->device);
}
module_vfio_reset_handler("qcom,geni-debug-uart", vfio_platform_geni_debug_uart_reset);

/* GENIQUP BUS */

int vfio_platform_qcom_geniqup_reset(struct vfio_platform_device *vdev)
{
	struct device *dev = vdev->device;
	int ret;

	ret = of_platform_populate(dev->of_node, NULL, NULL, dev);
	if (ret)
		dev_err(dev, "failed to populate - %d\n", ret);
	return 0;
}

module_vfio_reset_handler("xxxqcom,geni-se-qup", vfio_platform_qcom_geniqup_reset);

/****************************************************************/
/* GPU PANEL + BACKLIGHT */

int vfio_platform_qcom_backlight(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("pwm-backlight", vfio_platform_qcom_backlight);

int vfio_platform_qcom_panel(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("boe,nv133fhm-n62", vfio_platform_qcom_panel);

/****************************************************************/
/* AUDIO CODEC */

int vfio_platform_qcom_audio_codec(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("maxim,max98357a", vfio_platform_qcom_audio_codec);

/* MDSS children */

int vfio_platform_qcom_dpu(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("qcom,sc7180-dpu", vfio_platform_qcom_dpu);

int vfio_platform_qcom_dsi(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("qcom,mdss-dsi-ctrl", vfio_platform_qcom_dsi);

int vfio_platform_qcom_dsi_phy(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("qcom,dsi-phy-10nm", vfio_platform_qcom_dsi_phy);

int vfio_platform_qcom_dp(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("qcom,sc7180-dp", vfio_platform_qcom_dp);

/* MDSS parent */

int vfio_platform_qcom_mdss(struct vfio_platform_device *vdev)
{
	struct device *dev = vdev->device;
	int ret;

	ret = of_platform_populate(dev->of_node, NULL, NULL, dev);
	if (ret)
		dev_err(dev, "failed to populate - %d\n", ret);

	return 0;
}

module_vfio_reset_handler("qcom,sc7180-mdss", vfio_platform_qcom_mdss);

/* DISPLAY clocks */

int vfio_platform_qcom_disp_clk(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("qcom,sc7180-dispcc", vfio_platform_qcom_disp_clk);

/* GPU and GMU */

int vfio_platform_qcom_gmu(struct vfio_platform_device *vdev)
{

	return 0;
}
module_vfio_reset_handler("qcom,adreno-gmu-618.0", vfio_platform_qcom_gmu);

int vfio_platform_qcom_gpu(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("qcom,adreno-618.0", vfio_platform_qcom_gpu);

/* QFPROM */
int vfio_platform_qcom_qfprom(struct vfio_platform_device *vdev)
{
	struct device *dev = vdev->device;
	int ret;

	ret = of_platform_populate_fake_dev(dev->of_node, NULL, NULL, dev);
	if (ret)
		dev_err(dev, "failed to populate - %d\n", ret);

	return 0;
}
module_vfio_reset_handler("qcom,sc7180-qfprom", vfio_platform_qcom_qfprom);

int vfio_platform_qcom_qfprom_child(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("hstx-trim-primary", vfio_platform_qcom_qfprom_child);

/* USB and DP phys */
int vfio_platform_qcom_usb2_phy(struct vfio_platform_device *vdev)
{
	struct device *dev = vdev->device;
	struct reset_control *phy_reset;
	int ret;

	phy_reset = devm_reset_control_get_by_index(dev, 0);
	if (IS_ERR(phy_reset)) {
		dev_err(dev, "failed to get phy core reset\n");
		return 0;
	}

	/* Perform phy reset */
	ret = reset_control_assert(phy_reset);
	if (ret) {
		dev_err(dev, "failed to assert phy_reset, %d\n", ret);
		return 0;
	}

	/* 100 us delay to keep PHY in reset mode */
	usleep_range(100, 150);

	ret = reset_control_deassert(phy_reset);
	if (ret) {
		dev_err(dev, "failed to de-assert phy_reset, %d\n", ret);
		return 0;
	}

	return 0;
}
module_vfio_reset_handler("qcom,sc7180-qusb2-phy", vfio_platform_qcom_usb2_phy);

int vfio_platform_qcom_usb3_phy(struct vfio_platform_device *vdev)
{
	struct device *dev = vdev->device;
	struct reset_control *phy_reset[2];
	int i, ret;

	phy_reset[0] = devm_reset_control_get_by_index(dev, 0);
	if (IS_ERR(phy_reset)) {
		dev_err(dev, "failed to get phy[0] core reset\n");
	}
	phy_reset[1] = devm_reset_control_get_by_index(dev, 1);
	if (IS_ERR(phy_reset)) {
		dev_err(dev, "failed to get phy[1] core reset\n");
	}

	for (i = 0; i < 2; i++) {
		ret = reset_control_assert(phy_reset[i]);
		if (ret) {
			dev_err(dev, "%s phy[%d] assert failed\n", i);
		}
	}

	for (i = 2 - 1; i >= 0; i--) {
		ret = reset_control_deassert(phy_reset[i]);
		if (ret) {
			dev_err(dev, "%s phy[%d] deassert failed\n", i);
		}
	}

	ret = of_platform_populate_fake_dev(dev->of_node, NULL, NULL, dev);
	if (ret)
		dev_err(dev, "failed to populate - %d\n", ret);

	return 0;
}
module_vfio_reset_handler("qcom,sc7180-qmp-usb3-dp-phy", vfio_platform_qcom_usb3_phy);

int vfio_platform_qcom_usb3_usb3(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("usb3-phy", vfio_platform_qcom_usb3_usb3);

int vfio_platform_qcom_usb3_dp(struct vfio_platform_device *vdev)
{
	return 0;
}
module_vfio_reset_handler("dp-phy", vfio_platform_qcom_usb3_dp);

MODULE_VERSION(DRIVER_VERSION);
MODULE_LICENSE("GPL v2");
MODULE_AUTHOR(DRIVER_AUTHOR);
MODULE_DESCRIPTION(DRIVER_DESC);
