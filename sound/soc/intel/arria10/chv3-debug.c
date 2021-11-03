// SPDX-License-Identifier: GPL-2.0
#include <linux/debugfs.h>
#include "chv3.h"

static int chv3_utils_dump_buff(struct seq_file *s, const void *b, u32 l)
{
	const u8 *c = b;
	u32 o = 0;

	while (l > 0) {
		u32 i;

		seq_printf(s, "%08x: ", o);

		for (i = 0; i < 16; ++i) {
			if (i < l)
				if (c[i] == 0x00)
					seq_puts(s, "-- ");
				else
					seq_printf(s, "%02x ", c[i]);
			else
				seq_puts(s, "   ");

			if (i == 7)
				seq_puts(s, " ");
		}

		seq_puts(s, "\n");

		c += 16;

		if (l <= 16)
			break;

		l -= 16;
		o += 16;
	}

	return 0;
}

/*
 * RX Buffer
 */
static int chv3_debugfs_rx_buf_show(struct seq_file *s, void *data)
{
	struct snd_chameleonv3 *chv3 = s->private;

	return chv3_utils_dump_buff(s, (const void *)chv3->it_rx_buff.buf,
			CHV3_MAX_BUFFER_SIZE);
}

static int chv3_debugfs_rx_buf_open(struct inode *inode, struct file *file)
{
	return single_open(file, chv3_debugfs_rx_buf_show, inode->i_private);
}

static const struct file_operations chv3_debugfs_rx_buf_ops = {
	.owner = THIS_MODULE,
	.open = chv3_debugfs_rx_buf_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

/*
 * Memory IO
 */
static int chv3_debugfs_mem_show(struct seq_file *s, void *data)
{
	struct snd_chameleonv3 *chv3 = s->private;

	seq_printf(s, "0x%08x = 0x%08x (IT_TX_ENABLE_REG)\n",
		   IT_TX_ENABLE_REG, snd_chv3_ioread(chv3, IT_TX_ENABLE_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_TX_BASE_ADDR_REG)\n",
		   IT_TX_BASE_ADDR_REG, snd_chv3_ioread(chv3, IT_TX_BASE_ADDR_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_TX_BUFFER_SIZE_REG)\n",
		   IT_TX_BUFFER_SIZE_REG,
		   snd_chv3_ioread(chv3, IT_TX_BUFFER_SIZE_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_TX_PRODUCER_IDX_REG)\n",
		   IT_TX_PRODUCER_IDX_REG,
		   snd_chv3_ioread(chv3, IT_TX_PRODUCER_IDX_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_TX_CONSUMER_IDX_REG)\n",
		   IT_TX_CONSUMER_IDX_REG,
		   snd_chv3_ioread(chv3, IT_TX_CONSUMER_IDX_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_RX_ENABLE_REG)\n",
		   IT_RX_ENABLE_REG, snd_chv3_ioread(chv3, IT_RX_ENABLE_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_RX_BASE_ADDR_REG)\n",
		   IT_RX_BASE_ADDR_REG, snd_chv3_ioread(chv3, IT_RX_BASE_ADDR_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_RX_BUFFER_SIZE_REG)\n",
		   IT_RX_BUFFER_SIZE_REG,
		   snd_chv3_ioread(chv3, IT_RX_BUFFER_SIZE_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_RX_PRODUCER_IDX_REG)\n",
		   IT_RX_PRODUCER_IDX_REG,
		   snd_chv3_ioread(chv3, IT_RX_PRODUCER_IDX_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_RX_CONSUMER_IDX_REG)\n",
		   IT_RX_CONSUMER_IDX_REG,
		   snd_chv3_ioread(chv3, IT_RX_CONSUMER_IDX_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_ERROR_REG)\n",
		   IT_ERROR_REG, snd_chv3_ioread(chv3, IT_ERROR_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_SOFT_RESET_REG)\n",
		   IT_SOFT_RESET_REG, snd_chv3_ioread(chv3, IT_SOFT_RESET_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_CONFIG_CONST_REG)\n",
		   IT_CONFIG_CONST_REG, snd_chv3_ioread(chv3, IT_CONFIG_CONST_REG));
	seq_printf(s, "0x%08x = 0x%08x (IT_TX_CLK_COUNTER)\n",
		   IT_TX_CLK_COUNTER, snd_chv3_ioread(chv3, IT_TX_CLK_COUNTER));
	seq_printf(s, "0x%08x = 0x%08x (IT_TX_WS_COUNTER)\n",
		   IT_TX_WS_COUNTER, snd_chv3_ioread(chv3, IT_TX_WS_COUNTER));
	seq_printf(s, "0x%08x = 0x%08x (IT_RX_CLK_COUNTER)\n",
		   IT_RX_CLK_COUNTER, snd_chv3_ioread(chv3, IT_RX_CLK_COUNTER));
	seq_printf(s, "0x%08x = 0x%08x (IT_RX_WS_COUNTER)\n",
		   IT_RX_WS_COUNTER, snd_chv3_ioread(chv3, IT_RX_WS_COUNTER));
	seq_printf(s, "0x%08x = 0x%08x (IT_COUNTER_WIDTH)\n",
		   IT_COUNTER_WIDTH, snd_chv3_ioread(chv3, IT_COUNTER_WIDTH));
	seq_printf(s, "0x%08x = 0x%08x (IT_CLK_FREQUENCY_MHZ)\n",
		   IT_CLK_FREQUENCY_MHZ,
		   snd_chv3_ioread(chv3, IT_CLK_FREQUENCY_MHZ));

	return 0;
}

static int chv3_debugfs_mem_open(struct inode *inode, struct file *file)
{
	return single_open(file, chv3_debugfs_mem_show, inode->i_private);
}

static const struct file_operations chv3_debugfs_mem_ops = {
	.owner = THIS_MODULE,
	.open = chv3_debugfs_mem_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};

#define chv3_debugfs_reg_ops(name, offset) \
	static ssize_t chv3_debugfs_##name##_write( \
		struct file *file, const char __user *buf, \
		size_t len, loff_t *pos) \
	{ \
		struct snd_chameleonv3 *chv3 = file->f_inode->i_private; \
		unsigned char str[16] = { 0 }; \
		u32 val; \
		if (copy_from_user(str, buf, len)) \
			return -EFAULT; \
		if (!strncmp("0x", str, 2)) { \
			if (sscanf(str, "0x%x", &val) != 1) \
				return -EFAULT; \
		} else { \
			if (kstrtou32(str, 10, &val)) \
				return -EFAULT; \
		} \
		writel(val, chv3->iobase + (offset)); \
		return len; \
	} \
	static int chv3_debugfs_##name##_show(struct seq_file *s, void *data) \
	{ \
		struct snd_chameleonv3 *chv3 = s->private; \
		seq_printf(s, "0x%08x\n", readl(chv3->iobase + (offset))); \
		return 0; \
	} \
	static int chv3_debugfs_##name##_open( \
		struct inode *inode, struct file *file) \
	{ \
		return single_open(file, chv3_debugfs_##name##_show, \
			inode->i_private); \
	} \
	static const struct file_operations chv3_debugfs_##name##_ops = { \
		.owner = THIS_MODULE, \
		.open = chv3_debugfs_##name##_open, \
		.read = seq_read, \
		.write = chv3_debugfs_##name##_write, \
		.llseek = seq_lseek, \
		.release = single_release, \
	}

chv3_debugfs_reg_ops(it_error, IT_ERROR_REG);
chv3_debugfs_reg_ops(soft_reset, IT_SOFT_RESET_REG);
chv3_debugfs_reg_ops(config_const, IT_CONFIG_CONST_REG);
chv3_debugfs_reg_ops(it_tx_enable, IT_TX_ENABLE_REG);
chv3_debugfs_reg_ops(it_tx_base_addr, IT_TX_BASE_ADDR_REG);
chv3_debugfs_reg_ops(it_tx_buffer_size, IT_TX_BUFFER_SIZE_REG);
chv3_debugfs_reg_ops(it_tx_producer_idx, IT_TX_PRODUCER_IDX_REG);
chv3_debugfs_reg_ops(it_tx_consumer_idx, IT_TX_CONSUMER_IDX_REG);
chv3_debugfs_reg_ops(it_rx_enable, IT_RX_ENABLE_REG);
chv3_debugfs_reg_ops(it_rx_base_addr, IT_RX_BASE_ADDR_REG);
chv3_debugfs_reg_ops(it_rx_buffer_size, IT_RX_BUFFER_SIZE_REG);
chv3_debugfs_reg_ops(it_rx_producer_idx, IT_RX_PRODUCER_IDX_REG);
chv3_debugfs_reg_ops(it_rx_consumer_idx, IT_RX_CONSUMER_IDX_REG);
chv3_debugfs_reg_ops(it_tx_clk_counter, IT_TX_CLK_COUNTER);
chv3_debugfs_reg_ops(it_tx_ws_counter, IT_TX_WS_COUNTER);
chv3_debugfs_reg_ops(it_rx_clk_counter, IT_RX_CLK_COUNTER);
chv3_debugfs_reg_ops(it_rx_ws_counter, IT_RX_WS_COUNTER);
chv3_debugfs_reg_ops(it_counter_width, IT_COUNTER_WIDTH);
chv3_debugfs_reg_ops(it_clk_frequency_mhz, IT_CLK_FREQUENCY_MHZ);

static struct dentry *chv3_debugfs_root;
static struct dentry *chv3_debugfs_it;
static struct dentry *chv3_debugfs_it_tx;
static struct dentry *chv3_debugfs_it_rx;
static struct dentry *chv3_debugfs_ssm;

int chv3_debugfs_init(struct snd_chameleonv3 *chv3)
{
	struct dentry *d;

	/*
	 * Structure of ChameleonV3 DebugFS (/sys/kernel/debug):
	 *
	 * chameleonv3
	 * |-- iomem
	 * `-- it
	 *     |-- error
	 *     |-- soft_reset
	 *     |-- config_const
	 *     |-- counter_width
	 *     |-- clk_frequency_mhz
	 *     |-- tx
	 *     |   |-- enable
	 *     |   |-- base_addr
	 *     |   |-- buffer_size
	 *     |   |-- producer_idx
	 *     |   |-- consumer_idx
	 *     |   |-- clk_counter
	 *     |   `-- ws_counter
	 *     `-- rx
	 *         |-- enable
	 *         |-- base_addr
	 *         |-- buffer_size
	 *         |-- producer_idx
	 *         |-- consumer_idx
	 *         |-- clk_counter
	 *         `-- ws_counter
	 */

	d = debugfs_create_dir("chameleonv3", NULL);
	if (!d)
		return -ENOMEM;
	chv3_debugfs_root = d;

	if (!debugfs_create_file("iomem", 0400, chv3_debugfs_root,
				 chv3, &chv3_debugfs_mem_ops))
		return -ENOMEM;

	d = debugfs_create_dir("it", chv3_debugfs_root);
	if (!d)
		return -ENOMEM;
	chv3_debugfs_it = d;

	if (!debugfs_create_file("error", 0400, chv3_debugfs_it,
				 chv3, &chv3_debugfs_it_error_ops))
		return -ENOMEM;

	if (!debugfs_create_file("soft_reset", 0600, chv3_debugfs_it,
				 chv3, &chv3_debugfs_soft_reset_ops))
		return -ENOMEM;

	if (!debugfs_create_file("config_const", 0400, chv3_debugfs_it,
				 chv3, &chv3_debugfs_config_const_ops))
		return -ENOMEM;

	if (!debugfs_create_file("counter_width", 0400, chv3_debugfs_it,
				 chv3, &chv3_debugfs_it_counter_width_ops))
		return -ENOMEM;

	if (!debugfs_create_file("clk_frequency_mhz", 0400, chv3_debugfs_it,
				 chv3, &chv3_debugfs_it_clk_frequency_mhz_ops))
		return -ENOMEM;

	d = debugfs_create_dir("tx", chv3_debugfs_it);
	if (!d)
		return -ENOMEM;
	chv3_debugfs_it_tx = d;

	if (!debugfs_create_file("enable", 0600, chv3_debugfs_it_tx,
				 chv3, &chv3_debugfs_it_tx_enable_ops))
		return -ENOMEM;

	if (!debugfs_create_file("base_addr", 0400, chv3_debugfs_it_tx,
				 chv3, &chv3_debugfs_it_tx_base_addr_ops))
		return -ENOMEM;

	if (!debugfs_create_file("buffer_size", 0600, chv3_debugfs_it_tx,
				 chv3, &chv3_debugfs_it_tx_buffer_size_ops))
		return -ENOMEM;

	if (!debugfs_create_file("producer_idx", 0600, chv3_debugfs_it_tx,
				 chv3, &chv3_debugfs_it_tx_producer_idx_ops))
		return -ENOMEM;

	if (!debugfs_create_file("consumer_idx", 0600, chv3_debugfs_it_tx,
				 chv3, &chv3_debugfs_it_tx_consumer_idx_ops))
		return -ENOMEM;

	if (!debugfs_create_file("clk_counter", 0400, chv3_debugfs_it_tx,
				 chv3, &chv3_debugfs_it_tx_clk_counter_ops))
		return -ENOMEM;

	if (!debugfs_create_file("ws_counter", 0400, chv3_debugfs_it_tx,
				 chv3, &chv3_debugfs_it_tx_ws_counter_ops))
		return -ENOMEM;

	d = debugfs_create_dir("rx", chv3_debugfs_it);
	if (!d)
		return -ENOMEM;
	chv3_debugfs_it_rx = d;

	if (!debugfs_create_file("enable", 0600, chv3_debugfs_it_rx,
				 chv3, &chv3_debugfs_it_rx_enable_ops))
		return -ENOMEM;

	if (!debugfs_create_file("base_addr", 0400, chv3_debugfs_it_rx,
				 chv3, &chv3_debugfs_it_rx_base_addr_ops))
		return -ENOMEM;

	if (!debugfs_create_file("buffer_size", 0600, chv3_debugfs_it_rx,
				 chv3, &chv3_debugfs_it_rx_buffer_size_ops))
		return -ENOMEM;

	if (!debugfs_create_file("producer_idx", 0600, chv3_debugfs_it_rx,
				 chv3, &chv3_debugfs_it_rx_producer_idx_ops))
		return -ENOMEM;

	if (!debugfs_create_file("consumer_idx", 0600, chv3_debugfs_it_rx,
				 chv3, &chv3_debugfs_it_rx_consumer_idx_ops))
		return -ENOMEM;

	if (!debugfs_create_file("clk_counter", 0400, chv3_debugfs_it_rx,
				 chv3, &chv3_debugfs_it_rx_clk_counter_ops))
		return -ENOMEM;

	if (!debugfs_create_file("ws_counter", 0400, chv3_debugfs_it_rx,
				 chv3, &chv3_debugfs_it_rx_ws_counter_ops))
		return -ENOMEM;

	/* RX Buffer */
	if (!debugfs_create_file("buffer", 0400, chv3_debugfs_it_rx,
				 chv3, &chv3_debugfs_rx_buf_ops))
		return -ENOMEM;

	d = debugfs_create_dir("ssm", chv3_debugfs_root);
	if (!d)
		return -ENOMEM;
	chv3_debugfs_ssm = d;

	return 0;
}

void chv3_debugfs_remove(void)
{
	debugfs_remove_recursive(chv3_debugfs_root);
}
