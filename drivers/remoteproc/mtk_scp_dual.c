// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2019 MediaTek Inc.

#include <asm/barrier.h>
#include <linux/clk.h>
#include <linux/dma-mapping.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/of_platform.h>
#include <linux/of_reserved_mem.h>
#include <linux/platform_device.h>
#include <linux/remoteproc.h>
#include <linux/remoteproc/mtk_scp.h>
#include <linux/rpmsg/mtk_rpmsg.h>

#include <linux/debugfs.h>

#include "mtk_common.h"
#include "remoteproc_internal.h"

#define MAX_CODE_SIZE 0x500000
#define SECTION_NAME_IPI_BUFFER ".ipi_buffer"

#if 0
/**
 * scp_get() - get a reference to SCP.
 *
 * @pdev:	the platform device of the module requesting SCP platform
 *		device for using SCP API.
 *
 * Return: Return NULL if failed.  otherwise reference to SCP.
 **/
struct mtk_scp *scp_get(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *scp_node;
	struct platform_device *scp_pdev;

	scp_node = of_parse_phandle(dev->of_node, "mediatek,scp", 0);
	if (!scp_node) {
		dev_err(dev, "can't get SCP node\n");
		return NULL;
	}

	scp_pdev = of_find_device_by_node(scp_node);
	of_node_put(scp_node);

	if (WARN_ON(!scp_pdev)) {
		dev_err(dev, "SCP pdev failed\n");
		return NULL;
	}

	return platform_get_drvdata(scp_pdev);
}
EXPORT_SYMBOL_GPL(scp_get);

/**
 * scp_put() - "free" the SCP
 *
 * @scp:	mtk_scp structure from scp_get().
 **/
void scp_put(struct mtk_scp *scp)
{
	put_device(scp->dev);
}
EXPORT_SYMBOL_GPL(scp_put);
#endif

static void scp_wdt_handler(struct mtk_scp *scp)
{
	dev_err(scp->dev, "SCP watchdog timeout!");
	rproc_report_crash(scp->rproc, RPROC_WATCHDOG);
}

static void scp_init_ipi_handler(void *data, unsigned int len, void *priv)
{
	struct mtk_scp *scp = (struct mtk_scp *)priv;
	struct scp_run *run = (struct scp_run *)data;

	scp->run.signaled = run->signaled;
	strscpy(scp->run.fw_ver, run->fw_ver, SCP_FW_VER_LEN);
	wake_up_interruptible(&scp->run.wq);
}

static void scp_ipi_handler(struct mtk_scp *scp)
{
	struct mtk_share_obj __iomem *rcv_obj = scp->recv_buf;
	struct scp_ipi_desc *ipi_desc = scp->ipi_desc;
	u8 tmp_data[SCP_SHARE_BUFFER_SIZE];
	scp_ipi_handler_t handler;
	u32 id = readl(&rcv_obj->id);
	u32 len = readl(&rcv_obj->len);

	if (len > SCP_SHARE_BUFFER_SIZE) {
		dev_err(scp->dev, "ipi message too long (len %d, max %d)", len,
			SCP_SHARE_BUFFER_SIZE);
		return;
	}
	if (id >= SCP_IPI_MAX) {
		dev_err(scp->dev, "No such ipi id = %d\n", id);
		return;
	}

	scp_ipi_lock(scp, id);
	handler = ipi_desc[id].handler;
	if (!handler) {
		dev_err(scp->dev, "No such ipi id = %d\n", id);
		scp_ipi_unlock(scp, id);
		return;
	}

	memcpy_fromio(tmp_data, &rcv_obj->share_buf, len);
	handler(tmp_data, len, ipi_desc[id].priv);
	scp_ipi_unlock(scp, id);

	scp->ipi_id_ack[id] = true;
	wake_up(&scp->ack_wq);
}

static int scp_elf_read_ipi_buf_addr(struct mtk_scp *scp,
				     const struct firmware *fw,
				     size_t *offset);

static int scp_ipi_init(struct mtk_scp *scp, const struct firmware *fw)
{
	int ret;
	size_t offset;

	/* read the ipi buf addr from FW itself first */
	ret = scp_elf_read_ipi_buf_addr(scp, fw, &offset);
	if (ret) {
		/* use default ipi buf addr if the FW doesn't have it */
		offset = scp->data->ipi_buf_offset;
		if (!offset)
			return ret;
	}
	dev_info(scp->dev, "IPI buf addr %#010zx\n", offset);

	scp->recv_buf = (struct mtk_share_obj __iomem *)
			(scp->sram_base + offset);
	scp->send_buf = (struct mtk_share_obj __iomem *)
			(scp->sram_base + offset + sizeof(*scp->recv_buf));
	memset_io(scp->recv_buf, 0, sizeof(*scp->recv_buf));
	memset_io(scp->send_buf, 0, sizeof(*scp->send_buf));

	return 0;
}


static irqreturn_t scp_irq_handler(int irq, void *priv)
{
	struct mtk_scp *scp = priv;
	int ret;

	ret = clk_prepare_enable(scp->clk);
	if (ret) {
		dev_err(scp->dev, "failed to enable clocks\n");
		return IRQ_NONE;
	}

	scp->data->scp_irq_handler(scp);

	clk_disable_unprepare(scp->clk);

	return IRQ_HANDLED;
}

static int scp_elf_load_segments(struct rproc *rproc, const struct firmware *fw)
{
	struct device *dev = &rproc->dev;
	struct elf32_hdr *ehdr;
	struct elf32_phdr *phdr;
	int i, ret = 0;
	const u8 *elf_data = fw->data;

	ehdr = (struct elf32_hdr *)elf_data;
	phdr = (struct elf32_phdr *)(elf_data + ehdr->e_phoff);

	/* go through the available ELF segments */
	for (i = 0; i < ehdr->e_phnum; i++, phdr++) {
		u32 da = phdr->p_paddr;
		u32 memsz = phdr->p_memsz;
		u32 filesz = phdr->p_filesz;
		u32 offset = phdr->p_offset;
		void __iomem *ptr;

		dev_dbg(dev, "phdr: type %d da 0x%x memsz 0x%x filesz 0x%x\n",
			phdr->p_type, da, memsz, filesz);

		if (phdr->p_type != PT_LOAD)
			continue;
		if (!filesz)
			continue;

		if (filesz > memsz) {
			dev_err(dev, "bad phdr filesz 0x%x memsz 0x%x\n",
				filesz, memsz);
			ret = -EINVAL;
			break;
		}

		if (offset + filesz > fw->size) {
			dev_err(dev, "truncated fw: need 0x%x avail 0x%zx\n",
				offset + filesz, fw->size);
			ret = -EINVAL;
			break;
		}

		/* grab the kernel address for this device address */
		ptr = (void __iomem *)rproc_da_to_va(rproc, da, memsz, NULL);
		if (!ptr) {
			dev_err(dev, "bad phdr da 0x%x mem 0x%x\n", da, memsz);
			ret = -EINVAL;
			break;
		}

		/* put the segment where the remote processor expects it */
		scp_memcpy_aligned(ptr, elf_data + phdr->p_offset, filesz);
	}

	return ret;
}

static int scp_elf_read_ipi_buf_addr(struct mtk_scp *scp,
				     const struct firmware *fw,
				     size_t *offset)
{
	struct elf32_hdr *ehdr;
	struct elf32_shdr *shdr, *shdr_strtab;
	int i;
	const u8 *elf_data = fw->data;
	const char *strtab;

	ehdr = (struct elf32_hdr *)elf_data;
	shdr = (struct elf32_shdr *)(elf_data + ehdr->e_shoff);
	shdr_strtab = shdr + ehdr->e_shstrndx;
	strtab = (const char *)(elf_data + shdr_strtab->sh_offset);

	for (i = 0; i < ehdr->e_shnum; i++, shdr++) {
		if (strcmp(strtab + shdr->sh_name,
			   SECTION_NAME_IPI_BUFFER) == 0) {
			*offset = shdr->sh_addr;
			return 0;
		}
	}

	return -ENOENT;
}

static int scp_load(struct rproc *rproc, const struct firmware *fw)
{
	struct mtk_scp *scp = rproc->priv;
	struct device *dev = scp->dev;
	int ret;

	ret = clk_prepare_enable(scp->clk);
	if (ret) {
		dev_err(dev, "failed to enable clocks\n");
		return ret;
	}

	/* Hold SCP in reset while loading FW. */
	scp->data->scp_reset_assert(scp);

	ret = scp->data->scp_before_load(scp);
	if (ret < 0)
		goto leave;

	ret = scp_elf_load_segments(rproc, fw);
leave:
	clk_disable_unprepare(scp->clk);

	return ret;
}

static int scp_parse_fw(struct rproc *rproc, const struct firmware *fw)
{
	struct mtk_scp *scp = rproc->priv;
	struct device *dev = scp->dev;
	int ret;

	ret = clk_prepare_enable(scp->clk);
	if (ret) {
		dev_err(dev, "failed to enable clocks\n");
		return ret;
	}

	ret = scp_ipi_init(scp, fw);
	clk_disable_unprepare(scp->clk);
	return ret;
}

static void scp_dump(struct mtk_scp *scp, u32 *addr, u32 len)
{
	struct device *dev = scp->dev;
	u32 i;
	u32 size = len >> 2;

	dev_err(dev, "dump %px %x\n", addr, len);
	for (i = 0; i < size; i++) {
		dev_err(dev, "%x\n", addr[i]);
	}
}

static int scp_start(struct rproc *rproc)
{
	struct mtk_scp *scp = (struct mtk_scp *)rproc->priv;
	struct device *dev = scp->dev;
	struct scp_run *run = &scp->run;
	int ret;

	ret = clk_prepare_enable(scp->clk);
	if (ret) {
		dev_err(dev, "failed to enable clocks\n");
		return ret;
	}

	run->signaled = false;

	scp->data->scp_reset_deassert(scp);

	ret = wait_event_interruptible_timeout(
					run->wq,
					run->signaled,
					msecs_to_jiffies(2000));

	if (ret == 0) {
		dev_err(dev, "wait SCP initialization timeout!\n");
		ret = -ETIME;
		scp_dump(scp, (u32 *)scp->recv_buf, 64);
		goto stop;
	}
	if (ret == -ERESTARTSYS) {
		dev_err(dev, "wait SCP interrupted by a signal!\n");
		goto stop;
	}

	clk_disable_unprepare(scp->clk);
	dev_info(dev, "SCP is ready. FW version %s\n", run->fw_ver);

	return 0;

stop:
	scp->data->scp_reset_assert(scp);
	clk_disable_unprepare(scp->clk);
	return ret;
}

static void *scp_da_to_va(struct rproc *rproc, u64 da, size_t len, bool *is_iomem)
{
	struct mtk_scp *scp = (struct mtk_scp *)rproc->priv;

	return scp->data->scp_da_to_va(scp, da, len);
}

static int scp_stop(struct rproc *rproc)
{
	struct mtk_scp *scp = (struct mtk_scp *)rproc->priv;
	int ret;

	ret = clk_prepare_enable(scp->clk);
	if (ret) {
		dev_err(scp->dev, "failed to enable clocks\n");
		return ret;
	}

	scp->data->scp_reset_assert(scp);
	scp->data->scp_stop(scp);
	clk_disable_unprepare(scp->clk);

	return 0;
}

static const struct rproc_ops scp_ops = {
	.start		= scp_start,
	.stop		= scp_stop,
	.load		= scp_load,
	.da_to_va	= scp_da_to_va,
	.parse_fw	= scp_parse_fw,
};

#if 0
/**
 * scp_get_device() - get device struct of SCP
 *
 * @scp:	mtk_scp structure
 **/
struct device *scp_get_device(struct mtk_scp *scp)
{
	return scp->dev;
}
EXPORT_SYMBOL_GPL(scp_get_device);

/**
 * scp_get_rproc() - get rproc struct of SCP
 *
 * @scp:	mtk_scp structure
 **/
struct rproc *scp_get_rproc(struct mtk_scp *scp)
{
	return scp->rproc;
}
EXPORT_SYMBOL_GPL(scp_get_rproc);

/**
 * scp_get_vdec_hw_capa() - get video decoder hardware capability
 *
 * @scp:	mtk_scp structure
 *
 * Return: video decoder hardware capability
 **/
unsigned int scp_get_vdec_hw_capa(struct mtk_scp *scp)
{
	return scp->run.dec_capability;
}
EXPORT_SYMBOL_GPL(scp_get_vdec_hw_capa);

/**
 * scp_get_venc_hw_capa() - get video encoder hardware capability
 *
 * @scp:	mtk_scp structure
 *
 * Return: video encoder hardware capability
 **/
unsigned int scp_get_venc_hw_capa(struct mtk_scp *scp)
{
	return scp->run.enc_capability;
}
EXPORT_SYMBOL_GPL(scp_get_venc_hw_capa);

/**
 * scp_mapping_dm_addr() - Mapping SRAM/DRAM to kernel virtual address
 *
 * @scp:	mtk_scp structure
 * @mem_addr:	SCP views memory address
 *
 * Mapping the SCP's SRAM address /
 * DMEM (Data Extended Memory) memory address /
 * Working buffer memory address to
 * kernel virtual address.
 *
 * Return: Return ERR_PTR(-EINVAL) if mapping failed,
 * otherwise the mapped kernel virtual address
 **/
void *scp_mapping_dm_addr(struct mtk_scp *scp, u32 mem_addr)
{
	void *ptr;

	ptr = scp_da_to_va(scp->rproc, mem_addr, 0, NULL);
	if (!ptr)
		return ERR_PTR(-EINVAL);

	return ptr;
}
EXPORT_SYMBOL_GPL(scp_mapping_dm_addr);

void scp_cfg_set(struct mtk_scp *scp, u32 offset, u32 val)
{
	writel(val, scp->reg_base + offset);
}
EXPORT_SYMBOL_GPL(scp_cfg_set);

u32 scp_cfg_get(struct mtk_scp *scp, u32 offset)
{
	return readl(scp->reg_base + offset);
}
EXPORT_SYMBOL_GPL(scp_cfg_get);

void *scp_rproc_da_to_va(struct mtk_scp *scp, u64 da, size_t len, bool *is_iomem)
{
	return (void __iomem *)rproc_da_to_va(scp->rproc, da, len, is_iomem);
}
EXPORT_SYMBOL_GPL(scp_rproc_da_to_va);
#endif

static int scp_map_memory_region(struct mtk_scp *scp)
{
	int ret;

	ret = of_reserved_mem_device_init(scp->dev);

	/* reserved memory is optional. */
	if (ret == -ENODEV) {
		dev_info(scp->dev, "skipping reserved memory initialization.");
		return 0;
	}

	if (ret) {
		dev_err(scp->dev, "failed to assign memory-region: %d\n", ret);
		return -ENOMEM;
	}

	/* Reserved SCP code size */
	scp->dram_size = MAX_CODE_SIZE;
	scp->cpu_addr = dma_alloc_coherent(scp->dev, scp->dram_size,
					   &scp->dma_addr, GFP_KERNEL);
	if (!scp->cpu_addr)
		return -ENOMEM;

	return 0;
}

static void scp_unmap_memory_region(struct mtk_scp *scp)
{
	if (scp->dram_size == 0)
		return;

	dma_free_coherent(scp->dev, scp->dram_size, scp->cpu_addr,
			  scp->dma_addr);
	of_reserved_mem_device_release(scp->dev);
}

#if 0
static int scp_register_ipi(struct platform_device *pdev, u32 id,
			    ipi_handler_t handler, void *priv)
{
	struct mtk_scp *scp = platform_get_drvdata(pdev);

	return scp_ipi_register(scp, id, handler, priv);
}

static void scp_unregister_ipi(struct platform_device *pdev, u32 id)
{
	struct mtk_scp *scp = platform_get_drvdata(pdev);

	scp_ipi_unregister(scp, id);
}

static int scp_send_ipi(struct platform_device *pdev, u32 id, void *buf,
			unsigned int len, unsigned int wait)
{
	struct mtk_scp *scp = platform_get_drvdata(pdev);

	return scp_ipi_send(scp, id, buf, len, wait);
}

static struct mtk_rpmsg_info mtk_scp_rpmsg_info = {
	.send_ipi = scp_send_ipi,
	.register_ipi = scp_register_ipi,
	.unregister_ipi = scp_unregister_ipi,
	.ns_ipi_id = SCP_IPI_NS_SERVICE,
};
#endif

static void scp_add_rpmsg_subdev(struct mtk_scp *scp)
{
	/* scp->rpmsg_subdev = */
		/* mtk_rpmsg_create_rproc_subdev(to_platform_device(scp->dev), */
					      /* &mtk_scp_rpmsg_info); */
	/* if (scp->rpmsg_subdev) */
		/* rproc_add_subdev(scp->rproc, scp->rpmsg_subdev); */
}

static void scp_remove_rpmsg_subdev(struct mtk_scp *scp)
{
	/* if (scp->rpmsg_subdev) { */
		/* rproc_remove_subdev(scp->rproc, scp->rpmsg_subdev); */
		/* mtk_rpmsg_destroy_rproc_subdev(scp->rpmsg_subdev); */
		/* scp->rpmsg_subdev = NULL; */
	/* } */
}

#ifdef CONFIG_DEBUG_FS
static struct dentry *d;
static struct dentry *f;

struct echo_test {
	uint32_t v;
	uint32_t p;
};
static void ipi_echo_test (void *data, unsigned int len, void *priv)
{
	struct echo_test *rx;

	pr_info("%s rx data %px len %x(%d) priv %px\n", __func__, data, len, len, priv);

	rx = (struct echo_test *)data;

	pr_info("%s rx v %u p %px\n", __func__, rx->v, rx->p);
}

struct platform_device *debugfs_pdev;

static int debugfs_set(void *data, u64 val)
{
	struct mtk_scp *scp_dual;
	static struct echo_test tx = {0, 0x20000000};
	int ret;

	pr_info("%s val:%llu\n", __func__, val);

	if (val == 0) {
		pr_info("%s register ipi\n", __func__);
		scp_dual = scp_get(debugfs_pdev);
		if (!scp_dual) {
			pr_err("cannot find scp_dual\n");
		} else {
			ret = scp_ipi_register(scp_dual, SCP_IPI_DEBUG, ipi_echo_test, NULL);
			pr_info("scp_ipi_register ret %d\n", ret);
		}
		scp_put(scp_dual);
	} else if (val == 1) {
		pr_info("%s unregister ipi\n", __func__);
		scp_dual = scp_get(debugfs_pdev);
		scp_ipi_unregister(scp_dual, SCP_IPI_DEBUG);
		scp_put(scp_dual);
	} else if (val == 2) {
		scp_dual = scp_get(debugfs_pdev);

		pr_info("scp dual %px reg_base %px reg %x bit %x\n",
			scp_dual, scp_dual->reg_base,
			scp_dual->data->host_to_scp_reg, scp_dual->data->host_to_scp_int_bit);

		pr_info("tx v %d %px size %x %x %x\n", tx.v, tx.p, sizeof(tx), sizeof(tx.v), sizeof(tx.p));

		ret = scp_ipi_send(scp_dual, SCP_IPI_DEBUG, &tx, sizeof(tx), 1000);
		pr_info("scp_ipi_send ret %d\n", ret);

		tx.v += 1;
		tx.p += 0x100;
		scp_put(scp_dual);
	}

	return 0;
}

static int debugfs_get(void *data, u64 *val)
{
	static u64 cnt = 0;

	printk("%s\n", __func__);

	*val = cnt++;

	return 0;
}

DEFINE_SIMPLE_ATTRIBUTE(fops, debugfs_get, debugfs_set, "%llu\n");

#endif

struct scp_dual_as_subdev {
	struct rproc_subdev subdev;
	struct mtk_scp *scp;
	struct mtk_scp *main_scp;
};

#define to_as_subdev(d) container_of(d, struct scp_dual_as_subdev, subdev)

static int scp_dual_rproc_start(struct rproc_subdev *subdev)
{
	struct scp_dual_as_subdev *as_subdev = to_as_subdev(subdev);

	rproc_boot(as_subdev->scp->rproc);

	return 0;
}

static void scp_dual_rproc_stop(struct rproc_subdev *subdev, bool crashed)
{
	struct scp_dual_as_subdev *as_subdev = to_as_subdev(subdev);

	rproc_shutdown(as_subdev->scp->rproc);
}

static int scp_dual_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct mtk_scp *scp, *main_scp;
	struct rproc *rproc;
	char *fw_name = "scp-dual.img";
	int ret, i;
	struct platform_device *main_pdev;
	struct resource *res;
	struct scp_dual_as_subdev *as_subdev;

	dev_err(dev, "scp_dual_probe\n");

	rproc = devm_rproc_alloc(dev,
			    np->name,
			    &scp_ops,
			    fw_name,
			    sizeof(*scp));
	if (!rproc) {
		dev_err(dev, "unable to allocate remoteproc\n");
		return -ENOMEM;
	}

	dev_err(dev, "scp_dual_probe rproc\n");

	scp = (struct mtk_scp *)rproc->priv;
	scp->rproc = rproc;
	scp->dev = dev;
	scp->data = of_device_get_match_data(dev);
	platform_set_drvdata(pdev, scp);

	main_pdev = of_find_device_by_node(np->parent);
	if (WARN_ON(!main_pdev)) {
		dev_err(dev, "invalid main scp pdev\n");
		ret = -EINVAL;
		goto free_rproc;
	}
	main_scp = platform_get_drvdata(main_pdev);
	put_device(&main_pdev->dev);

	as_subdev = devm_kzalloc(dev, sizeof(*as_subdev), GFP_KERNEL);
	if (!as_subdev) {
		dev_err(dev, "unable to allocate remoteproc subdev\n");
		ret = -ENOMEM;
		goto free_rproc;
	}

	scp->dual_subdev = &as_subdev->subdev;
	as_subdev->scp = scp;
	as_subdev->main_scp = main_scp;
	as_subdev->subdev.start = scp_dual_rproc_start;
	as_subdev->subdev.stop = scp_dual_rproc_stop;
	scp_add_subdev(main_scp, &as_subdev->subdev);

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "sram");
	scp->sram_base = devm_ioremap(dev, res->start, resource_size(res));
	if (IS_ERR((__force void *)scp->sram_base)) {
		dev_err(dev, "Failed to parse and map sram memory\n");
		ret = PTR_ERR((__force void *)scp->sram_base);
		goto free_rproc;
	} else {
		scp->sram_size = resource_size(res);
		scp->sram_phys = res->start;
	}
	dev_info(dev, "sram phys %x size %x\n", scp->sram_phys, scp->sram_size);
	scp->sram_remap[SCP_SRAM_REMAP_LOW] = 0;
	scp->sram_remap[SCP_SRAM_REMAP_HIGH] = scp->sram_size;
	scp->sram_remap[SCP_SRAM_REMAP_OFFSET] = scp->sram_phys - main_scp->sram_phys;

	dev_info(scp->dev, "%s %d calc sram_remap %x %x %x\n", __func__, __LINE__,
			scp->sram_remap[0], scp->sram_remap[1], scp->sram_remap[2]);

	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "cfg");
	scp->reg_base = devm_ioremap(dev, res->start, resource_size(res));
	if (IS_ERR((__force void *)scp->reg_base)) {
		dev_err(dev, "Failed to parse and map cfg memory\n");
		ret = PTR_ERR((__force void *)scp->reg_base);
		goto free_rproc;
	}
	dev_info(dev, "cfg phys %x size %x\n", res->start, resource_size(res));

	mutex_init(&scp->send_lock);
	for (i = 0; i < SCP_IPI_MAX; i++)
		mutex_init(&scp->ipi_desc[i].lock);

	ret = scp_map_memory_region(scp);
	if (ret)
		goto destroy_mutex;

	ret = scp->data->scp_clk_get(scp);
	if (ret)
		goto release_dev_mem;

	/* register SCP initialization IPI */
	ret = scp_ipi_register(scp, SCP_IPI_INIT, scp_init_ipi_handler, scp);
	if (ret) {
		dev_err(dev, "Failed to register IPI_SCP_INIT\n");
		goto release_dev_mem;
	}

	init_waitqueue_head(&scp->run.wq);
	init_waitqueue_head(&scp->ack_wq);

	scp_add_rpmsg_subdev(scp);

	ret = devm_request_threaded_irq(dev, platform_get_irq(pdev, 0), NULL,
					scp_irq_handler, IRQF_ONESHOT,
					pdev->name, scp);

	if (ret) {
		dev_err(dev, "failed to request irq\n");
		goto remove_subdev;
	}

	ret = scp_register_dual_wdt_handler(main_scp, scp, scp_wdt_handler);
	if (ret) {
		dev_err(dev, "failed to register wdt handler\n");
		goto remove_subdev;
	}

	/* disable aut boot to register this rproc only.
	 * boot it as a subdevice of main_scp.
	 */
	rproc->auto_boot = false;
	ret = devm_rproc_add(dev, rproc);
	if (ret)
		goto remove_subdev;

#ifdef CONFIG_DEBUG_FS
	debugfs_pdev = pdev;
	d = debugfs_create_dir("demo", NULL);
	if (!d) {
		printk("create debugfs dir failed\n");
		return -ENOMEM;
	}

	f = debugfs_create_file("op", 0644, d, NULL, &fops);
	if (!f) {
		printk("create debugfs file failed\n");
		return -ENOMEM;
	}
#endif

	return 0;

remove_subdev:
	scp_remove_subdev(main_scp, &as_subdev->subdev);
	scp_remove_rpmsg_subdev(scp);
	/* scp_ipi_unregister(scp, SCP_IPI_INIT); */
release_dev_mem:
	scp_unmap_memory_region(scp);
destroy_mutex:
	for (i = 0; i < SCP_IPI_MAX; i++)
		mutex_destroy(&scp->ipi_desc[i].lock);
	mutex_destroy(&scp->send_lock);
free_rproc:
	return ret;
}

static int scp_dual_remove(struct platform_device *pdev)
{
	struct mtk_scp *scp = platform_get_drvdata(pdev);
	struct scp_dual_as_subdev *as_subdev = to_as_subdev(scp->dual_subdev);
	int i;

	scp_remove_subdev(as_subdev->main_scp, &as_subdev->subdev);
	scp_remove_rpmsg_subdev(scp);
	/* scp_ipi_unregister(scp, SCP_IPI_INIT); */
	scp_unmap_memory_region(scp);
	for (i = 0; i < SCP_IPI_MAX; i++)
		mutex_destroy(&scp->ipi_desc[i].lock);
	mutex_destroy(&scp->send_lock);

	return 0;
}

static void mt8192_power_on_sram(void __iomem *addr)
{
	int i;

	for (i = 31; i >= 0; i--)
		writel(GENMASK(i, 0), addr);
	writel(0, addr);
}

static void mt8192_power_off_sram(void __iomem *addr)
{
	int i;

	writel(0, addr);
	for (i = 0; i < 32; i++)
		writel(GENMASK(i, 0), addr);
}

static int mt8195_scp_dual_before_load(struct mtk_scp *scp)
{
	u32 sec_ctrl;

	mt8192_power_on_sram(scp->reg_base + MT8195_CPU1_SRAM_PD);

	/* Hold SCP in reset while loading FW. */
	scp->data->scp_reset_assert(scp);

	/* enable MPU for all memory regions */
	writel(0xff, scp->reg_base + MT8195_CORE1_MEM_ATT_PREDEF);

	writel(scp->sram_remap[SCP_SRAM_REMAP_LOW], scp->reg_base + MT8195_L2TCM_OFFSET_RANGE_0_LOW);
	writel(scp->sram_remap[SCP_SRAM_REMAP_HIGH], scp->reg_base + MT8195_L2TCM_OFFSET_RANGE_0_HIGH);
	writel(scp->sram_remap[SCP_SRAM_REMAP_OFFSET], scp->reg_base + MT8195_L2TCM_OFFSET);

	/* enable remap for fetching instruction and data */
	sec_ctrl = readl(scp->reg_base + MT8195_SEC_CTRL);
	sec_ctrl |= MT8195_CORE_OFFSET_ENABLE_I | MT8195_CORE_OFFSET_ENABLE_D;
	writel(sec_ctrl, scp->reg_base + MT8195_SEC_CTRL);

	return 0;
}

static void mt8195_scp_dual_irq_handler(struct mtk_scp *scp)
{
	u32 scp_to_host;

	scp_to_host = readl(scp->reg_base + MT8195_SSHUB2APMCU_IPC_SET);

	dev_err(scp->dev, "mt8195_scp_dual_irq_handler");

	if (scp_to_host & MT8192_SCP_IPC_INT_BIT) {
		scp_ipi_handler(scp);

		/*
		 * SCP won't send another interrupt until we clear
		 * MT8195_SSHUB2APMCU_IPC_CLR.
		 */
		writel(MT8192_SCP_IPC_INT_BIT,
		       scp->reg_base + MT8195_SSHUB2APMCU_IPC_CLR);
	}
}

static void mt8195_scp_dual_reset_assert(struct mtk_scp *scp)
{
	writel(1, scp->reg_base + MT8195_CORE1_SW_RSTN_SET);
}

static void mt8195_scp_dual_reset_deassert(struct mtk_scp *scp)
{
	writel(1, scp->reg_base + MT8195_CORE1_SW_RSTN_CLR);
}

static void *mt8195_scp_dual_da_to_va(struct mtk_scp *scp, u64 da, size_t len)
{
	int offset;

	if (da >= scp->sram_phys &&
	    (da + len) <= scp->sram_phys + scp->sram_size) {
		offset = da - scp->sram_phys;
		return (void __force *)scp->sram_base + offset;
	}

	/* optional memory region */
	if (scp->l1tcm_size &&
	    da >= scp->l1tcm_phys &&
	    (da + len) <= scp->l1tcm_phys + scp->l1tcm_size) {
		offset = da - scp->l1tcm_phys;
		return (void __force *)scp->l1tcm_base + offset;
	}

	/* optional memory region */
	if (scp->dram_size &&
	    da >= scp->dma_addr &&
	    (da + len) <= scp->dma_addr + scp->dram_size) {
		offset = da - scp->dma_addr;
		return scp->cpu_addr + offset;
	}

	return NULL;
}

static void mt8195_scp_dual_stop(struct mtk_scp *scp)
{
	/* Power off CPU cache */
	mt8192_power_off_sram(scp->reg_base + MT8195_CPU1_SRAM_PD);

	/* Disable SCP watchdog */
	writel(0, scp->reg_base + MT8195_CORE1_WDT_CFG);
}

static int mt8195_scp_dual_clk_get(struct mtk_scp *scp)
{
	pr_info("mt8195_scp_dual_clk_get\n");

	scp->clk = NULL;

	return 0;
}

static const struct mtk_scp_of_data mt8195_scp_dual_of_data = {
	.scp_clk_get = mt8195_scp_dual_clk_get,
	.scp_before_load = mt8195_scp_dual_before_load,
	.scp_irq_handler = mt8195_scp_dual_irq_handler,
	.scp_reset_assert = mt8195_scp_dual_reset_assert,
	.scp_reset_deassert = mt8195_scp_dual_reset_deassert,
	.scp_stop = mt8195_scp_dual_stop,
	.scp_da_to_va = mt8195_scp_dual_da_to_va,
	.host_to_scp_reg = MT8192_GIPC_IN_SET,
	.host_to_scp_int_bit = MT8195_HOST_IPC_INT_BIT,
};

static const struct of_device_id mtk_scp_dual_of_match[] = {
	{ .compatible = "mediatek,mt8195-scp-dual", .data = &mt8195_scp_dual_of_data },
	{},
};
MODULE_DEVICE_TABLE(of, mtk_scp_dual_of_match);

static struct platform_driver mtk_scp_dual_driver = {
	.probe = scp_dual_probe,
	.remove = scp_dual_remove,
	.driver = {
		.name = "mtk-scp-dual",
		.of_match_table = mtk_scp_dual_of_match,
	},
};

module_platform_driver(mtk_scp_dual_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("MediaTek SCP dualcore control driver");
