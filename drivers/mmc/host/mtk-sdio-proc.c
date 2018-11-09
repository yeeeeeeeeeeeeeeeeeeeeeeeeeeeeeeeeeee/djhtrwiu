/*
 * Copyright (c) 2014-2015 MediaTek Inc.
 * Author: Chaotian.Jing <chaotian.jing@mediatek.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "mtk-sdio-proc.h"

static struct mmc_host *host;

/**
 * sdio_proc_show dispaly the common cccr and cis.
 */
static int sdio_proc_show(struct seq_file *m, void *v)
{
	struct mmc_card *card;
	struct sdio_cccr cccr;

	WARN_ON(!host);
	card = host->card;
	cccr = card->cccr;

	seq_puts(m, "\n=========================================\n");
	seq_puts(m, "common cccr:\n");
	seq_printf(m, "sdio_vsn:%x, sd_vsn:%x, multi_block%x.\n"
			"low_speed:%x, wide_bus:%x, hight_power:%x.\n"
			"high_speed:%x, disable_cd:%x.\n",
			cccr.sdio_vsn, cccr.sd_vsn, cccr.multi_block,
			cccr.low_speed, cccr.wide_bus, cccr.high_power,
			cccr.high_speed, cccr.disable_cd);

	seq_puts(m, "common cis:\n");
	seq_printf(m, "vendor: %x, device:%x, blksize:%x, max_dtr:%x\n",
			card->cis.vendor, card->cis.device,
			card->cis.blksize, card->cis.max_dtr);

	seq_puts(m, "read cmd format:\n");
	seq_puts(m, "echo 0 0xReg 0xfunction> /proc/sdio\n");
	seq_puts(m, "write cmd format:\n");
	seq_puts(m, "echo 1 0xReg 0xfunction 0xValue> /proc/sdio\n");
	seq_puts(m, "setspeed cmd format:\n");
	seq_puts(m, "echo 2 0xclkfrequency > /proc/sdio\n");
	seq_puts(m, "tune cmd format:\n");
	seq_puts(m, "echo 3 0xloop_cycles > /proc/sdio\n");
	seq_puts(m, "multi read cmd format:\n");
	seq_puts(m, "echo 4 0x13 0x0 > /proc/sdio\n");
	seq_puts(m, "multi write cmd format:\n");
	seq_puts(m, "echo 5 0x13 0x0 0xvalue > /proc/sdio\n");
	seq_puts(m, "Notice:value is the read result!\n");
	seq_puts(m, "=========================================\n");

	return 0;
}

static int sdio_tuning(void)
{
	int err = 0;

	err = mmc_send_tuning(host, MMC_SEND_TUNING_BLOCK, NULL);
	if (err)
		pr_err("tuning result is %d.\n", err);
	return err;
}

/**
 * sdio_proc_write - read/write sdio function register.
 */
static ssize_t sdio_proc_write(struct file *file, const char *buf,
		size_t count, loff_t *f_pos)
{
	struct mmc_card *card;
	struct sdio_func *func;
	struct mmc_ios *ios;
	char *cmd_buf;
	unsigned int cmd, addr, fn, value, hqa_result;
	unsigned char result;
	int i = 0, ret;
	unsigned long long count_r = 0, count_w = 0, total = 0;

	WARN_ON(!host);
	card = host->card;
	ios = &host->ios;

	cmd_buf = kzalloc((count + 1), GFP_KERNEL);
	if (!cmd_buf)
		return -ENOMEM;

	func = kzalloc(sizeof(struct sdio_func), GFP_KERNEL);
	if (!func)
		return -ENOMEM;

	ret = copy_from_user(cmd_buf, buf, count);
	if (ret < 0) {
		kfree(cmd_buf);
		kfree(func);
		return -EFAULT;
	}

	*(cmd_buf + count) = '\0';
	ret = sscanf(cmd_buf, "%x %x %x %x",
			&cmd, &addr, &fn, &value);
	if (ret == 0) {
		pr_err("please enter cmd.\n");
		return ret;
	}

	if ((cmd == tune) || (cmd == speed))
		fn = 0;

	/* Judge whether request fn is over the max functions. */
	if (fn > card->sdio_funcs) {
		pr_err("the fn is over the max sdio funcs.\n");
		return -EFAULT;
	}

	if (fn) {
		/**
		 * The test read/write api don't need more func
		 * information. So we just use the card & func->num
		 * to the new struct func.
		 */
		if (card->sdio_func[fn - 1]) {
			func->card = card;
			func->num = card->sdio_func[fn - 1]->num;
			func->tuples = card->sdio_func[fn - 1]->tuples;
			func->tmpbuf = card->sdio_func[fn - 1]->tmpbuf;
			func->max_blksize = card->sdio_func[fn - 1]->max_blksize;
			if ((cmd == hqa_read) || (cmd == hqa_write) || (cmd == burn))
				func->cur_blksize = 8;
			else
				func->cur_blksize = 1;
			func = card->sdio_func[fn - 1];
		} else
			pr_err("func %d is null,.\n", fn);
	} else {
		/**
		  * function 0 should not need struct func.
		  * but the api need the parameter, so we create
		  * the a new func for function 0.
		  */
		func->card = card;
		func->tuples = card->tuples;
		func->num = 0;
		func->max_blksize = 16;
		if ((cmd == hqa_read) || (cmd == hqa_write) || (cmd == burn))
			func->cur_blksize = 16;
		else
			func->cur_blksize = 1;

		func->tmpbuf = kmalloc(func->cur_blksize, GFP_KERNEL);
		if (!func->tmpbuf) {
			kfree(func);
			return -ENOMEM;
		}
		memset(func->tmpbuf, 0, func->cur_blksize);
	}

	sdio_claim_host(func);
	pr_err("===========================================\n");

	switch (cmd) {
	case read:
		pr_err("read addr:%x, fn:%d.\n", addr, fn);
		ret = 0;
		if (fn == 0)
			result = sdio_f0_readb(func, addr, &ret);
		else
			result = sdio_readb(func, addr, &ret);

		if (ret)
			pr_err("Read f%d reg(%x) fail(%d).\n",
					func->num, addr, ret);
		else
			pr_err("f%d reg(%x) is 0x%02x.\n",
					func->num, addr, result);
		break;
	case write:
		pr_err("write addr:%x, value:%x, fn %d.\n",
				addr, (u8)value, fn);
		ret = 0;
		if (fn == 0)
			/* (0xF0 - 0xFF) are permiited for func0 */
			sdio_f0_writeb(func, (u8)value, addr, &ret);
		else
			sdio_writeb(func, (u8)value, addr, &ret);

		if (ret)
			pr_err("write f%d reg(%x) fail(%d).\n",
					func->num, addr, ret);
		else
			pr_err("write f%d reg(%x) success(%d).\n",
					func->num, addr, ret);

		break;
	case speed:
		pr_err("set frequence:%x.\n", addr);

		if (addr > 200000000)
			addr = 200000000;
		ios->clock = addr;
		pr_err("%s: clock %uHz busmode %u powermode %u cs %u Vdd %u width %u timing %u\n",
				mmc_hostname(host), ios->clock, ios->bus_mode,
				ios->power_mode, ios->chip_select, ios->vdd,
				ios->bus_width, ios->timing);

		host->ops->set_ios(host, ios);
		break;
	case tune:
		value = 0;
		pr_err("read loop / 0x200:%x.\n", addr);

		do {
			result = sdio_tuning();
			if (result)
				value = value + 1;

			i = i + 1;
		} while (i < addr);

		pr_err("send tuning cmd is result (%d).\n", value);
		break;
	case hqa_read:
		pr_err("hqa_r addr:%x, fn %d\n", addr, fn);
		i = 0;
		hqa_result = 0;
		do {
			ret = 0;
			hqa_result = sdio_readl(func, addr, &ret);
			if (ret)
				pr_err("Read f%d reg(%x) fail(%d).\n",
						func->num, addr, ret);

			i = i + 1;
		} while (i < 0x10000);
		pr_err("Read %d cycles success:f%d reg(%x) is 0x%02x.\n",
				i, func->num, addr, hqa_result);
		break;
	case hqa_write:
		pr_err("hqa_w addr:%x, value:%x, fn %d\n",
				addr, value, fn);
		i = 0;
		hqa_result = 0;
		do {
			ret = 0;
			sdio_writel(func, value, addr, &ret);
			if (ret)
				pr_err("write f%d reg(%x) fail(%d).\n",
						func->num, addr, ret);

			i = i + 1;
		} while (i < 0x10000);
		pr_err("write f%d reg(%x) success(%d).\n",
				func->num, addr, ret);
		break;
	case burn:
		do {
			ret = 0;
			addr = 0x13;
			value = sdio_readl(func, addr, &ret);
			if (ret)
				pr_err("Read f%d reg(%x) fail(%d).\n",
						func->num, addr, ret);
			else {
				pr_err("********read success********\n");
				count_r = count_r + 1;
			}
			msleep(20);

			ret = 0;
			addr = 0x13;
			func->cur_blksize = 4;
			sdio_writel(func, value, addr, &ret);
			if (ret)
				pr_err("write f%d reg(%x) fail(%d).\n",
						func->num, addr, ret);
			else {
				pr_err("********write success*******\n");
				count_w = count_w + 1;
			}
			total = total + 1;
			msleep(20);
			pr_err("success read:%llx, write:%llx, total:%llx.\n",
					count_r, count_w, total);
		} while (1);
		break;
	default:
		pr_err("cmd is not valid.\n");
		break;
	}

	pr_err("\n===========================================\n");
	sdio_release_host(func);

	kfree(cmd_buf);
	kfree(func);

	return count;
}

/**
 * open function show some stable information.
 */
static int sdio_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, sdio_proc_show, inode->i_private);
}

/**
  * sdio pre is our own function.
  * seq or single pre is the kernel function.
  */
static const struct file_operations sdio_proc_fops = {
	.owner = THIS_MODULE,
	.open = sdio_proc_open,
	.release = single_release,
	.write = sdio_proc_write,
	.read = seq_read,
	.llseek = seq_lseek,
};

int sdio_proc_init(struct mmc_host *host_init)
{
	struct proc_dir_entry *prEntry;

	host = host_init;

	prEntry = proc_create("sdio", 0660, NULL, &sdio_proc_fops);
	if (prEntry)
		pr_err("[%s]/proc/sdio_proc is created.\n", __func__);
	else
		pr_err("[%s]Create /proc/sdio_proc failed.\n", __func__);

	return 0;
}
