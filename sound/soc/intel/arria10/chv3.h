// SPDX-License-Identifier: GPL-2.0
#include <linux/circ_buf.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <sound/pcm.h>

#define SND_CHAMELEONV3_DRIVER "chameleonv3"

/* PCM Parameters */
#define CHV3_MAX_BUFFER_SIZE 0x200000
#define CHV3_MIN_PERIOD_SIZE 64
#define CHV3_MAX_PERIOD_SIZE CHV3_MAX_BUFFER_SIZE
#define CHV3_USE_FORMATS SNDRV_PCM_FMTBIT_S32_LE
#define CHV3_USE_RATE SNDRV_PCM_RATE_48000
#define CHV3_USE_RATE_MIN 48000
#define CHV3_USE_RATE_MAX 48000
#define CHV3_USE_CHANNELS_MIN 12
#define CHV3_USE_CHANNELS_MAX 12
#define CHV3_USE_PERIODS_MIN 1
#define CHV3_USE_PERIODS_MAX 1024

/* Registers IT */
#define IT_TX_ENABLE_REG 0x00
#define IT_TX_BASE_ADDR_REG 0x04
#define IT_TX_BUFFER_SIZE_REG 0x08
#define IT_TX_PRODUCER_IDX_REG 0x0c
#define IT_TX_CONSUMER_IDX_REG 0x10
#define IT_RX_ENABLE_REG 0x14
#define IT_RX_BASE_ADDR_REG 0x18
#define IT_RX_BUFFER_SIZE_REG 0x1c
#define IT_RX_PRODUCER_IDX_REG 0x20
#define IT_RX_CONSUMER_IDX_REG 0x24
#define IT_ERROR_REG 0x28
#define IT_SOFT_RESET_REG 0x2c
#define IT_CONFIG_CONST_REG 0x30
#define IT_TX_CLK_COUNTER 0x34
#define IT_TX_WS_COUNTER 0x38
#define IT_RX_CLK_COUNTER 0x3c
#define IT_RX_WS_COUNTER 0x40
#define IT_COUNTER_WIDTH 0x44
#define IT_CLK_FREQUENCY_MHZ 0x48

struct snd_chameleonv3 {
	struct snd_card *card;
	struct snd_pcm *pcm;
	struct snd_pcm_hardware pcm_hw;
	struct resource *mem_res;
	void __iomem *iobase;
	struct circ_buf it_rx_buff;
	dma_addr_t it_rx_buff_pa;

	/* Statistics */
	size_t debug_fr_cntr;
	size_t debug_fp_cntr;
	size_t debug_per_cntr;
	size_t debug_cb_drop_cntr;
	size_t debug_empty_cb;
	size_t debug_buffer_underrun;
};

#ifdef CONFIG_SND_SOC_INTEL_ARRIA10_CHV3_DEBUG
int chv3_debugfs_init(struct snd_chameleonv3 *chv3);
void chv3_debugfs_remove(void);
#endif

void snd_chv3_iowrite(struct snd_chameleonv3 *chv3, u32 offset, u32 val);
u32 snd_chv3_ioread(struct snd_chameleonv3 *chv3, u32 offset);
