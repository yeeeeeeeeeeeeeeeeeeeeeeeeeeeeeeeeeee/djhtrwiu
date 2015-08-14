/*
 * Copyright (c) 2015, NVIDIA CORPORATION.  All rights reserved.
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
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/clk.h>
#include <linux/host1x.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/reset.h>
#include <soc/tegra/pmc.h>
#include <soc/tegra/iomap.h>
#include <linux/iommu.h>

#include "drm.h"
#include "falcon.h"

#define NVDEC_MAX_CLK_RATE  716800000
#define MC_SECURITY_CAREVEOUT1              0x70019c0c
#define MC_SECURITY_CARVEOUT1_BOM_HI_0_OFFSET       0x04
#define MC_SECURITY_CARVEOUT1_SIZE_128KB_0_OFFSET   0x08
#define IOREMAP_COUNT                   0x0c


struct nvdec_bl_shared_data {
    u32 ls_fw_start_addr;
    u32 ls_fw_size;
    u32 wpr_addr;
    u32 wpr_size;
    u32 bl_fw_debug_data;
};

struct nvdec_config {
    const char *ucode_name;
    u32 class_id;
    int powergate_id;
};

struct nvdec {
    struct falcon falcon_bl;
    struct falcon falcon_ls;

    struct tegra_drm_client client;

    struct host1x_channel *channel;
    struct device *dev;
    struct clk *clk;
    struct clk *cbus_clk;
    struct clk *nvjpg_clk;
    struct clk *emc_clk;
    struct reset_control *rst;
    struct reset_control *nvjpg_rst;

    struct iommu_domain *domain;

    /* Platform configuration */
    struct nvdec_config *config;
};

static inline struct nvdec *to_nvdec(struct tegra_drm_client *client)
{
    return container_of(client, struct nvdec, client);
}

static int nvdec_power_off(struct device *dev)
{
    struct nvdec *nvdec = dev_get_drvdata(dev);
    int err;

    err = falcon_power_off(&nvdec->falcon_bl);
    if (err)
        return err;

    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        err = falcon_power_off(&nvdec->falcon_ls);
        if (err)
            return err;
    }

    err = reset_control_assert(nvdec->rst);
    if (err)
        return err;

    clk_disable_unprepare(nvdec->clk);
    clk_disable_unprepare(nvdec->cbus_clk);
    err = tegra_powergate_power_off(nvdec->config->powergate_id);
    if (err)
        return err;

    clk_disable_unprepare(nvdec->emc_clk);

    err = reset_control_assert(nvdec->nvjpg_rst);
    if (err)
        return err;

    clk_disable_unprepare(nvdec->nvjpg_clk);
    err = tegra_powergate_power_off(TEGRA_POWERGATE_NVJPG);
    return err;
}

static int nvdec_power_on(struct device *dev)
{
    struct nvdec *nvdec = dev_get_drvdata(dev);
    int err;

    printk("VVP : %s[%d]", __func__, __LINE__);
    err = falcon_power_on(&nvdec->falcon_bl);
    if (err)
        return err;

    err = clk_prepare_enable(nvdec->emc_clk);
    if (err) {
        printk("VVP : %s[%d]", __func__, __LINE__);
        goto err_emc_clk;
    }
    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        err = falcon_power_on(&nvdec->falcon_ls);
        if (err) {
            falcon_power_off(&nvdec->falcon_bl);
            return err;
        }
    }

    /* NVDEC needs NVJPG to be powered up first */
    err = tegra_powergate_sequence_power_up(TEGRA_POWERGATE_NVJPG,
                     nvdec->nvjpg_clk, nvdec->nvjpg_rst);
    if (err)
        goto err_powergate_nvjpg;

    err = tegra_powergate_sequence_power_up(nvdec->config->powergate_id,
                         nvdec->clk, nvdec->rst);
    if (err)
        goto err_powergate_nvdec;

    printk("VVP : %s[%d]", __func__, __LINE__);
    err = clk_prepare_enable(nvdec->cbus_clk);
    if (err) {
        printk("VVP : %s[%d]", __func__, __LINE__);
        goto err_nvdec_cbus_clk;
    }
    return 0;

err_nvdec_cbus_clk:
    tegra_powergate_power_off(nvdec->config->powergate_id);
err_powergate_nvdec:
    tegra_powergate_power_off(TEGRA_POWERGATE_NVJPG);
err_powergate_nvjpg:
    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        falcon_power_off(&nvdec->falcon_ls);
    }
    clk_disable_unprepare(nvdec->emc_clk);
err_emc_clk:
    falcon_power_off(&nvdec->falcon_bl);
    printk("VVP : %s[%d]", __func__, __LINE__);
    return err;
}

static void nvdec_reset(struct device *dev)
{
    struct nvdec *nvdec = dev_get_drvdata(dev);

    nvdec_power_off(dev);
    nvdec_power_on(dev);
    falcon_boot(&nvdec->falcon_bl, nvdec->config->ucode_name);
}

static int nvdec_init(struct host1x_client *client)
{
    struct tegra_drm_client *drm = host1x_to_drm_client(client);
    struct drm_device *dev = dev_get_drvdata(client->parent);
    struct tegra_drm *tegra = dev->dev_private;
    struct nvdec *nvdec = to_nvdec(drm);
    int err;

    if (tegra->domain) {
        err = iommu_attach_device(tegra->domain, client->dev);
        if (err < 0) {
            dev_err(client->dev, "failed to attach to domain: %d\n",
                err);
            return err;
        }

        nvdec->domain = tegra->domain;
    }

    nvdec->channel = host1x_channel_request(client->dev);
    if (!nvdec->channel) {
        err = -ENOMEM;
        goto error_iommu_detach_device;
    }

    client->syncpts[0] = host1x_syncpt_request(client->dev, 0);
    if (!client->syncpts[0]) {
        err = -ENOMEM;
        goto error_host1x_channel_free;
    }

    err = tegra_drm_register_client(dev->dev_private, drm);
    if (err)
        goto error_host1x_syncpt_free;

    return 0;

error_host1x_syncpt_free:
    host1x_syncpt_free(client->syncpts[0]);
error_host1x_channel_free:
    host1x_channel_free(nvdec->channel);
error_iommu_detach_device:
    if (nvdec->domain) {
        iommu_detach_device(nvdec->domain, nvdec->dev);
        nvdec->domain = NULL;
    }
    return err;
}

static int nvdec_exit(struct host1x_client *client)
{
    struct tegra_drm_client *drm = host1x_to_drm_client(client);
    struct drm_device *dev = dev_get_drvdata(client->parent);
    struct nvdec *nvdec = to_nvdec(drm);
    int err;

    err = tegra_drm_unregister_client(dev->dev_private, drm);

    host1x_syncpt_free(client->syncpts[0]);
    host1x_channel_free(nvdec->channel);

    if (nvdec->domain) {
        iommu_detach_device(nvdec->domain, nvdec->dev);
        nvdec->domain = NULL;
    }

    return err;
}

static int nvdec_get_clk_rate(struct host1x_client *client, u64 *data,
                    u32 type)
{
    struct tegra_drm_client *drm = host1x_to_drm_client(client);
    struct nvdec *nvdec = to_nvdec(drm);

    switch (type) {
        case DRM_TEGRA_REQ_TYPE_CLK_KHZ:
            *data = clk_get_rate(nvdec->cbus_clk);
            break;
        case DRM_TEGRA_REQ_TYPE_BW_KBPS:
            *data = clk_get_rate(nvdec->emc_clk);
            break;
        default:
            dev_err(nvdec->dev, "Unknown Clock request type\n");
            return -EINVAL;
    }
    return 0;
}

static int nvdec_set_clk_rate(struct host1x_client *client, u64 data,
                    u32 type)
{
    struct tegra_drm_client *drm = host1x_to_drm_client(client);
    struct nvdec *nvdec = to_nvdec(drm);

    switch (type) {
        case DRM_TEGRA_REQ_TYPE_CLK_KHZ:
            if (data > NVDEC_MAX_CLK_RATE)
                data = NVDEC_MAX_CLK_RATE;
            return clk_set_rate(nvdec->cbus_clk, data);
        case DRM_TEGRA_REQ_TYPE_BW_KBPS:
            return clk_set_rate(nvdec->emc_clk, data);
        default:
            dev_err(nvdec->dev, "Unknown Clock request type\n");
            return -EINVAL;
    }
}

static const struct host1x_client_ops nvdec_client_ops = {
    .init = nvdec_init,
    .exit = nvdec_exit,
    .get_clk_rate = nvdec_get_clk_rate,
    .set_clk_rate = nvdec_set_clk_rate,
};

static int nvdec_open_channel(struct tegra_drm_client *client,
                  struct tegra_drm_context *context)
{
    struct nvdec *nvdec = to_nvdec(client);
    int err;
    void __iomem *wpr;

    pm_runtime_get_sync(nvdec->dev);

    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        //err = falcon_read_ucode(&nvdec->falcon_bl, "nvidia/tegra210/nvdec_bl_prod.bin");
        printk("VVP : loading nvhost_nvdec_bl_no_wpr020.fw\n");
        err = falcon_read_ucode(&nvdec->falcon_bl, "nvidia/tegra210/nvhost_nvdec_bl_no_wpr020.fw");
        if (err)
            return err;

        //err = falcon_read_ucode(&nvdec->falcon_ls, "nvidia/tegra210/nvdec_prod.bin");
        err = falcon_read_ucode(&nvdec->falcon_ls, "nvidia/tegra210/nvhost_nvdec020.fw");
        if (err)
            goto error_nvdec_free_ucode_bl;
    } else {
        //err = falcon_read_ucode(&nvdec->falcon_bl, "nvidia/tegra210/nvdec_ns.bin");
        err = falcon_read_ucode(&nvdec->falcon_bl, "nvidia/tegra210/nvhost_nvdec020_ns.fw");
        if (err)
            return err;
    }

    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        size_t fb_data_offset = 0;
        u32 wpr_addr_lo, wpr_addr_hi;
        struct nvdec_bl_shared_data shared_data;

        fb_data_offset = (nvdec->falcon_bl.os.bin_data_offset +
                    nvdec->falcon_bl.os.data_offset)/(sizeof(u32));

        shared_data.ls_fw_start_addr = nvdec->falcon_ls.ucode_paddr >> 8;
        shared_data.ls_fw_size = nvdec->falcon_ls.ucode_size;

#if 0
        wpr = ioremap(MC_SECURITY_CAREVEOUT1, IOREMAP_COUNT);
        if(!wpr)
            goto error_nvdec_channel_exit;

        wpr_addr_lo = readl(wpr);
        printk("VVP : wpr_addr_lo = %x\n", wpr_addr_lo);
        wpr_addr_hi = readl(wpr + MC_SECURITY_CARVEOUT1_BOM_HI_0_OFFSET);
        printk("VVP : wpr_addr_hi = %x\n", wpr_addr_hi);

        shared_data.wpr_addr = ((wpr_addr_hi << 24) & 0xFF000000)
                    | ((wpr_addr_lo  >> 8) & 0xFFFFFF);
        shared_data.wpr_size = readl(wpr + MC_SECURITY_CARVEOUT1_SIZE_128KB_0_OFFSET);
        printk("VVP : wpr_addr = %x wpr_size = %x\n", shared_data.wpr_addr, shared_data.wpr_size);
        shared_data.wpr_size *= 128*1024;
        iounmap(wpr);
#endif

#if 1
    void __iomem *clock;
    void __iomem *fuse_write;
    void __iomem *fuse_bypass;
    void __iomem *fuse_debug;
    int val;

    printk("VVP : doing ioremap fuse\n");
    clock = ioremap(0x60006014, 4);
    fuse_write = ioremap(0x7000f830, 4);
    fuse_bypass = ioremap(0x7000f824, 4);
    fuse_debug = ioremap(0x7000fa7c, 4);

    if(!clock | !fuse_write | !fuse_bypass )
        printk("VVP : ioremap failed\n");
    else
        printk("VVP : ioremap succeded\n");

    printk("VVP : writing clock\n");
    val = readl(clock);
    printk("VVP : reading clock 0x%08x\n", val);
    val |= 0x80;
    writel(val,clock);
    val = readl(clock);
    printk("VVP : reading clock 0x%08x\n", val);
    printk("VVP : writing fuse write\n");
    writel(0,fuse_write);
    printk("VVP : writing bypass\n");
    writel(1,fuse_bypass);
    printk("VVP : writing debug\n");
    writel(0,fuse_debug);
    writel(1,fuse_write);
    printk("VVP : writing clock\n");

    printk("VVP : reading fuse\n");
    printk("VVP : fuse_debug reg = %x\n", readl(fuse_debug));
    val = readl(clock);
    printk("VVP : reading clock 0x%08x\n", val);
    iounmap(clock);
    iounmap(fuse_write);
    iounmap(fuse_bypass);
    iounmap(fuse_debug);
#endif
        memcpy(nvdec->falcon_bl.ucode_vaddr + fb_data_offset,
                &shared_data, sizeof(shared_data));
    }

    err = falcon_boot(&nvdec->falcon_bl, nvdec->config->ucode_name);
    if (err) {
        dev_err(nvdec->dev, "Failed to boot falcon");
        goto error_nvdec_channel_exit;
    }

    context->channel = host1x_channel_get(nvdec->channel);

    if (!context->channel) {
        dev_err(nvdec->dev, "Failed to get host1x channel");
        err = -ENOMEM;
        goto error_nvdec_channel_exit;
    }

    return 0;

error_nvdec_channel_exit:
    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        iounmap(wpr);
        falcon_free_ucode(&nvdec->falcon_ls);
    }

error_nvdec_free_ucode_bl:
    falcon_free_ucode(&nvdec->falcon_bl);
    return err;
}

static void nvdec_close_channel(struct tegra_drm_context *context)
{
    struct nvdec *nvdec = to_nvdec(context->client);

    if (!context->channel)
        return;

    host1x_channel_put(context->channel);
    context->channel = NULL;

    pm_runtime_mark_last_busy(nvdec->dev);
    pm_runtime_put_autosuspend(nvdec->dev);
}

static int nvdec_is_addr_reg(struct device *dev, u32 class, u32 offset)
{
    /**
     * Falcon communicates addresses and commands through the same
     * method/data registers
     */

    return 0;
}

static const struct tegra_drm_client_ops nvdec_ops = {
    .open_channel = nvdec_open_channel,
    .close_channel = nvdec_close_channel,
    .is_addr_reg = nvdec_is_addr_reg,
    .reset = nvdec_reset,
    .submit = tegra_drm_submit,
};

static void *nvdec_falcon_bl_alloc(struct falcon *falcon, size_t size,
                dma_addr_t *paddr)
{
    struct nvdec *nvdec = (struct nvdec *)falcon;
    struct tegra_drm_client *drm = &nvdec->client;
    struct drm_device *dev = dev_get_drvdata(drm->base.parent);
    struct tegra_bo *bo;

    bo = tegra_bo_create(dev, size, 0);
    bo->vaddr = vmap(bo->pages, bo->num_pages, VM_MAP,
             pgprot_writecombine(PAGE_KERNEL));
    if (!bo->vaddr) {
        dev_err(nvdec->dev, "dma memory allocation failed");
        return NULL;
    }

    *paddr = bo->paddr;

    printk("VVP : Allocated memory for BL firmware vaddr = %x paddr = %x\n", bo->vaddr, bo->paddr);
    return bo->vaddr;
}

static void nvdec_falcon_bl_free(struct falcon *falcon, size_t size,
                  dma_addr_t paddr, void *vaddr)
{
    struct nvdec *nvdec = (struct nvdec *)falcon;
    DEFINE_DMA_ATTRS(attrs);

    printk("VVP : Freeing memory for BL firmware vaddr = %x paddr = %x\n", vaddr, paddr);
    //dma_free_attrs(nvdec->dev, size, vaddr, paddr, &attrs);
}

static void *nvdec_falcon_ls_alloc(struct falcon *falcon, size_t size,
                dma_addr_t *paddr)
{
    struct nvdec *nvdec = container_of(falcon, struct nvdec, falcon_ls);
    struct tegra_drm_client *drm = &nvdec->client;
    struct drm_device *dev = dev_get_drvdata(drm->base.parent);
    struct tegra_bo *bo;

    bo = tegra_bo_create(dev, size, 0);
    bo->vaddr = vmap(bo->pages, bo->num_pages, VM_MAP,
             pgprot_writecombine(PAGE_KERNEL));
    if (!bo->vaddr) {
        dev_err(nvdec->dev, "dma memory allocation failed");
        return NULL;
    }

    *paddr = bo->paddr;

    printk("VVP : Allocated memory for LS firmware vaddr = %x paddr = %x\n", bo->vaddr, bo->paddr);
    return bo->vaddr;
}

static void nvdec_falcon_ls_free(struct falcon *falcon, size_t size,
                  dma_addr_t paddr, void *vaddr)
{
    struct nvdec *nvdec = (struct nvdec *)falcon;
    DEFINE_DMA_ATTRS(attrs);

    printk("VVP : Freeing memory for LS firmware vaddr = %x paddr = %x\n", vaddr, paddr);
    //dma_free_attrs(nvdec->dev, size, vaddr, paddr, &attrs);
}

static const struct falcon_ops nvdec_falcon_bl_ops = {
    .alloc = nvdec_falcon_bl_alloc,
    .free = nvdec_falcon_bl_free,
};

static const struct falcon_ops nvdec_falcon_ls_ops = {
    .alloc = nvdec_falcon_ls_alloc,
    .free = nvdec_falcon_ls_free,
};

static const struct nvdec_config nvdec_t210_config = {
    .ucode_name = "nvidia/tegra210/nvdec_ns.bin",
    .class_id = HOST1X_CLASS_NVDEC,
    .powergate_id = TEGRA_POWERGATE_NVDEC,
};

static struct of_device_id nvdec_match[] = {
    { .compatible = "nvidia,tegra210-nvdec",
        .data = &nvdec_t210_config },
    { },
};

static int nvdec_probe(struct platform_device *pdev)
{
    const struct of_device_id *match;
    struct nvdec_config *nvdec_config;
    struct device *dev = &pdev->dev;
    struct host1x_syncpt **syncpts;
    struct resource *regs;
    struct nvdec *nvdec;
    int err;

#if 1
    void __iomem *clock;
    void __iomem *fuse_write;
    void __iomem *fuse_bypass;
    void __iomem *fuse_debug;
    int val;

    printk("VVP : doing ioremap fuse\n");
    clock = ioremap(0x60006014, 4);
    fuse_write = ioremap(0x7000f830, 4);
    fuse_bypass = ioremap(0x7000f824, 4);
    fuse_debug = ioremap(0x7000fa7c, 4);

    if(!clock | !fuse_write | !fuse_bypass )
        printk("VVP : ioremap failed\n");
    else
        printk("VVP : ioremap succeded\n");

    printk("VVP : writing clock\n");
    val = readl(clock);
    printk("VVP : reading clock 0x%08x\n", val);
    val |= 0x80;
    writel(val,clock);
    val = readl(clock);
    printk("VVP : reading clock 0x%08x\n", val);
    printk("VVP : writing fuse write\n");
    writel(0,fuse_write);
    printk("VVP : writing bypass\n");
    writel(1,fuse_bypass);
    printk("VVP : writing debug\n");
    writel(0,fuse_debug);
    writel(1,fuse_write);
    printk("VVP : writing clock\n");

    printk("VVP : reading fuse\n");
    printk("VVP : fuse_debug reg = %x\n", readl(fuse_debug));
    iounmap(clock);
    iounmap(fuse_write);
    iounmap(fuse_bypass);
    iounmap(fuse_debug);
#endif
    if (!dev->of_node) {
        dev_err(&pdev->dev, "no dt node\n");
        return -EINVAL;
    }


    match = of_match_device(nvdec_match, dev);
    if (match)
        nvdec_config = (struct nvdec_config *)match->data;
    else
        return -ENXIO;

    nvdec = devm_kzalloc(dev, sizeof(*nvdec), GFP_KERNEL);
    if (!nvdec)
        return -ENOMEM;

    syncpts = devm_kzalloc(dev, sizeof(*syncpts), GFP_KERNEL);
    if (!syncpts)
        return -ENOMEM;

    regs = platform_get_resource(pdev, IORESOURCE_MEM, 0);
    nvdec->falcon_bl.regs = devm_ioremap_resource(&pdev->dev, regs);
    if (IS_ERR(nvdec->falcon_bl.regs))
        return PTR_ERR(nvdec->falcon_bl.regs);

    nvdec->clk = devm_clk_get(dev, NULL);
    if (IS_ERR(nvdec->clk)) {
        dev_err(dev, "cannot get nvdec clock\n");
        return PTR_ERR(nvdec->clk);
    }
    nvdec->cbus_clk = devm_clk_get(dev, "nvdec_cbus");
    if (IS_ERR(nvdec->cbus_clk)) {
        dev_err(dev, "cannot get nvdec cbus clock\n");
        return PTR_ERR(nvdec->cbus_clk);
    }
    nvdec->nvjpg_clk = devm_clk_get(dev, "nvjpg");
    if (IS_ERR(nvdec->nvjpg_clk)) {
        dev_err(dev, "cannot get nvjpg clock\n");
        return PTR_ERR(nvdec->nvjpg_clk);
    }
    nvdec->emc_clk = devm_clk_get(dev, "emc");
    if (IS_ERR(nvdec->emc_clk)) {
        dev_err(dev, "cannot get emc clock\n");
        return PTR_ERR(nvdec->emc_clk);
    }
    nvdec->rst = devm_reset_control_get(&pdev->dev, "nvdec");
    if (IS_ERR(nvdec->rst)) {
        dev_err(dev, "cannot get reset\n");
        return PTR_ERR(nvdec->rst);
    }
    nvdec->nvjpg_rst = devm_reset_control_get(&pdev->dev, "nvjpg");
    if (IS_ERR(nvdec->nvjpg_rst)) {
        dev_err(dev, "cannot get nvjpg reset\n");
        return PTR_ERR(nvdec->nvjpg_rst);
    }

    nvdec->falcon_bl.dev = dev;
    nvdec->falcon_bl.ops = &nvdec_falcon_bl_ops;

    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        nvdec->falcon_ls.dev = dev;
        nvdec->falcon_ls.ops = &nvdec_falcon_ls_ops;
    }

    INIT_LIST_HEAD(&nvdec->client.base.list);
    nvdec->client.base.ops = &nvdec_client_ops;
    nvdec->client.base.dev = dev;
    nvdec->client.base.class = nvdec_config->class_id;
    nvdec->client.base.syncpts = syncpts;
    nvdec->client.base.num_syncpts = 1;
    nvdec->dev = dev;
    nvdec->config = nvdec_config;

    INIT_LIST_HEAD(&nvdec->client.list);
    nvdec->client.ops = &nvdec_ops;

    err = falcon_init(&nvdec->falcon_bl);
    if (err) {
        dev_err(dev, "failed initializing falcon bl helper\n");
        return err;
    }

    platform_set_drvdata(pdev, nvdec);

    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        err = falcon_init(&nvdec->falcon_ls);
        if (err) {
            dev_err(dev, "failed initializing falcon ls helper\n");
            goto error_falcon_exit_bl;
        }
    }

    err = nvdec_power_on(&pdev->dev);
    if (err) {
        dev_err(dev, "cannot turn on the device\n");
        goto error_falcon_exit;
    }

    err = host1x_client_register(&nvdec->client.base);
    if (err < 0) {
        dev_err(dev, "failed to register host1x client: %d\n", err);
        goto error_nvdec_power_off;
    }

    pm_runtime_set_active(dev);
    pm_runtime_enable(dev);
    pm_runtime_use_autosuspend(dev);
    pm_runtime_set_autosuspend_delay(dev, 5000);

    dev_info(&pdev->dev, "initialized");

    return 0;

error_nvdec_power_off:
    nvdec_power_off(&pdev->dev);
error_falcon_exit:
    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        falcon_exit(&nvdec->falcon_ls);
    }
error_falcon_exit_bl:
    falcon_exit(&nvdec->falcon_bl);
    return err;
}

static int nvdec_remove(struct platform_device *pdev)
{
    struct nvdec *nvdec = platform_get_drvdata(pdev);
    int err;

    err = host1x_client_unregister(&nvdec->client.base);
    if (err < 0)
        dev_err(&pdev->dev, "failed to unregister host1x client: %d\n",
            err);

    nvdec_power_off(&pdev->dev);

    if (IS_ENABLED(CONFIG_NVDEC_BOOTLOADER)) {
        falcon_exit(&nvdec->falcon_ls);
    }

    falcon_exit(&nvdec->falcon_bl);

    return err;
}

static int __maybe_unused nvdec_runtime_suspend(struct device *dev)
{
    dev_info(dev, "%s\n", __func__);
    return nvdec_power_off(dev);
}

static int __maybe_unused nvdec_runtime_resume(struct device *dev)
{
    dev_info(dev, "%s\n", __func__);
    return nvdec_power_on(dev);
}

static int __maybe_unused nvdec_suspend(struct device *dev)
{
    dev_info(dev, "%s\n", __func__);

    if (pm_runtime_status_suspended(dev))
        return 0;

    return nvdec_power_off(dev);
}

static int __maybe_unused nvdec_resume(struct device *dev)
{
    struct nvdec *nvdec = dev_get_drvdata(dev);
    int err;

    dev_info(dev, "%s\n", __func__);

    if (pm_runtime_status_suspended(dev))
        return 0;

    err = nvdec_power_on(dev);
    if (err) {
        dev_err(dev, "failed to power on during resume\n");
        return err;
    }

    return falcon_boot(&nvdec->falcon_bl, nvdec->config->ucode_name);
}

static const struct dev_pm_ops nvdec_pm_ops = {
    SET_RUNTIME_PM_OPS(nvdec_runtime_suspend, nvdec_runtime_resume, NULL)
    SET_SYSTEM_SLEEP_PM_OPS(nvdec_suspend, nvdec_resume)
};

struct platform_driver tegra_nvdec_driver = {
    .driver = {
        .name = "tegra-nvdec",
        .of_match_table = nvdec_match,
        .pm = &nvdec_pm_ops,
    },
    .probe = nvdec_probe,
    .remove = nvdec_remove,
};
