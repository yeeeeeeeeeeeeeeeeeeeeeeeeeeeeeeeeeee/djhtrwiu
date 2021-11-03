// SPDX-License-Identifier: GPL-2.0
#include <linux/debugfs.h>
#include <linux/dma-mapping.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <sound/core.h>
#include "chv3.h"

/*
 * hrtimer interface
 */

struct chv3_hrtimer_pcm {
	ktime_t base_time;
	ktime_t period_time;
	atomic_t running;
	struct hrtimer timer;
	struct snd_pcm_substream *substream;
};

static enum hrtimer_restart chv3_hrtimer_callback(struct hrtimer *timer)
{
	struct chv3_hrtimer_pcm *hrpcm;

	hrpcm = container_of(timer, struct chv3_hrtimer_pcm, timer);
	if (!atomic_read(&hrpcm->running))
		return HRTIMER_NORESTART;
	/*
	 * In cases of XRUN and draining, this calls .trigger to stop PCM
	 * substream.
	 */
	snd_pcm_period_elapsed(hrpcm->substream);
	if (!atomic_read(&hrpcm->running))
		return HRTIMER_NORESTART;

	hrtimer_forward_now(timer, hrpcm->period_time);
	return HRTIMER_RESTART;
}

static int chv3_hrtimer_start(struct snd_pcm_substream *substream)
{
	struct chv3_hrtimer_pcm *hrpcm = substream->runtime->private_data;

	hrpcm->base_time = hrtimer_cb_get_time(&hrpcm->timer);
	hrtimer_start(&hrpcm->timer, hrpcm->period_time, HRTIMER_MODE_REL_HARD);
	atomic_set(&hrpcm->running, 1);
	return 0;
}

static int chv3_hrtimer_stop(struct snd_pcm_substream *substream)
{
	struct chv3_hrtimer_pcm *hrpcm = substream->runtime->private_data;

	atomic_set(&hrpcm->running, 0);
	if (!hrtimer_callback_running(&hrpcm->timer))
		hrtimer_cancel(&hrpcm->timer);
	return 0;
}

static inline void chv3_hrtimer_sync(struct chv3_hrtimer_pcm *hrpcm)
{
	hrtimer_cancel(&hrpcm->timer);
}

static int chv3_hrtimer_create(struct snd_pcm_substream *substream)
{
	struct chv3_hrtimer_pcm *hrpcm;

	hrpcm = kzalloc(sizeof(*hrpcm), GFP_KERNEL);
	if (!hrpcm)
		return -ENOMEM;
	substream->runtime->private_data = hrpcm;
	hrtimer_init(&hrpcm->timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL_HARD);
	hrpcm->timer.function = chv3_hrtimer_callback;
	hrpcm->substream = substream;
	atomic_set(&hrpcm->running, 0);
	return 0;
}

static void chv3_hrtimer_free(struct snd_pcm_substream *substream)
{
	struct chv3_hrtimer_pcm *hrpcm = substream->runtime->private_data;

	chv3_hrtimer_sync(hrpcm);
	kfree(hrpcm);
}

static struct snd_pcm_hardware chv3_snd_pcm_hardware = {
	.info =			(SNDRV_PCM_INFO_MMAP |
				 SNDRV_PCM_INFO_INTERLEAVED |
				 SNDRV_PCM_INFO_MMAP_VALID),
	.formats =		CHV3_USE_FORMATS,
	.rates =		CHV3_USE_RATE,
	.rate_min =		CHV3_USE_RATE_MIN,
	.rate_max =		CHV3_USE_RATE_MAX,
	.channels_min =		CHV3_USE_CHANNELS_MIN,
	.channels_max =		CHV3_USE_CHANNELS_MAX,
	.buffer_bytes_max =	CHV3_MAX_BUFFER_SIZE,
	.period_bytes_min =	CHV3_MIN_PERIOD_SIZE,
	.period_bytes_max =	CHV3_MAX_PERIOD_SIZE,
	.periods_min =		CHV3_USE_PERIODS_MIN,
	.periods_max =		CHV3_USE_PERIODS_MAX,
	.fifo_size =		0,
};

static int chv3_pcm_open(struct snd_pcm_substream *substream)
{
	struct snd_chameleonv3 *chv3 = snd_pcm_chip(substream->pcm);
	int err;

	snd_printd("__snd_pcm_open__");

	snd_printd("open: chv3 is at %p, substream->pcm=%p, substream->pcm->private_data=%p",
		   chv3, substream->pcm, substream->pcm->private_data);

	substream->runtime->hw = chv3_snd_pcm_hardware;

	snd_printd("open: substream is at %p, substream->runtime: %p",
		   substream, substream->runtime);

	chv3->debug_fr_cntr = 0;
	chv3->debug_fp_cntr = 0;
	chv3->debug_per_cntr = 0;
	chv3->debug_cb_drop_cntr = 0;
	chv3->debug_empty_cb = 0;
	chv3->debug_buffer_underrun = 0;

	/* Point CB as empty and trigger I2S module to read data from HDMI */
	snd_chv3_iowrite(chv3, IT_SOFT_RESET_REG, 1);
	snd_chv3_iowrite(chv3, IT_RX_BASE_ADDR_REG, chv3->it_rx_buff_pa);
	snd_chv3_iowrite(chv3, IT_RX_BUFFER_SIZE_REG, CHV3_MAX_BUFFER_SIZE);
	snd_chv3_iowrite(chv3, IT_RX_ENABLE_REG, 1);

	err = chv3_hrtimer_create(substream);
	if (err < 0) {
		snd_chv3_iowrite(chv3, IT_RX_ENABLE_REG, 0);
		return err;
	}

	return 0;
}

static int chv3_pcm_close(struct snd_pcm_substream *substream)
{
	struct snd_chameleonv3 *chv3 = snd_pcm_chip(substream->pcm);

	snd_printd("__snd_pcm_close__");

	chv3_hrtimer_free(substream);
	snd_chv3_iowrite(chv3, IT_RX_ENABLE_REG, 0);

	/* Print statistics */
	snd_printd("debug_fr_cntr = %zu frames\n", chv3->debug_fr_cntr);
	snd_printd("debug_fp_cntr = %zu frames\n", chv3->debug_fp_cntr);
	snd_printd("debug_per_cntr = %zu calls\n", chv3->debug_per_cntr);
	snd_printd("debug_cb_drop_cntr = %zu\n", chv3->debug_cb_drop_cntr);
	snd_printd("debug_empty_cb = %zu\n", chv3->debug_empty_cb);
	snd_printd("debug_buffer_underrun = %zu\n", chv3->debug_buffer_underrun);

	return 0;
}

static int chv3_pcm_ioctl(struct snd_pcm_substream *substream,
			  unsigned int cmd, void *arg)
{
	snd_printd("__snd_pcm_ioctl__ (ss=%p, cmd=%d)", substream, cmd);
	return snd_pcm_lib_ioctl(substream, cmd, arg);
}

static int chv3_pcm_hw_params(struct snd_pcm_substream *substream,
			      struct snd_pcm_hw_params *hw_params)
{
	struct snd_pcm_runtime *runtime = substream->runtime;

	runtime->dma_bytes = params_buffer_bytes(hw_params);

	snd_printd("__snd_pcm_hw_params__ dma_bytes=%zu", runtime->dma_bytes);
	return 0;
}

static int chv3_pcm_hw_free(struct snd_pcm_substream *substream)
{
	snd_printd("__snd_pcm_hw_free__");
	return 0;
}

static int chv3_pcm_trigger(struct snd_pcm_substream *substream, int cmd)
{
	int ret = 0;

	snd_printd("__snd_pcm_trigger__");

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
	case SNDRV_PCM_TRIGGER_RESUME:
		ret = chv3_hrtimer_start(substream);
		break;
	case SNDRV_PCM_TRIGGER_STOP:
	case SNDRV_PCM_TRIGGER_SUSPEND:
		ret = chv3_hrtimer_stop(substream);
		break;
	default:
		ret = -EINVAL;
	}

	return ret;
}

static int chv3_pcm_prepare(struct snd_pcm_substream *substream)
{
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct chv3_hrtimer_pcm *hrpcm = runtime->private_data;
	unsigned int period, rate;
	long sec;
	unsigned long nsecs;

	snd_printd("__snd_pcm_prepare__");

	chv3_hrtimer_sync(hrpcm);
	period = runtime->period_size;
	rate = runtime->rate;
	sec = period / rate;
	period %= rate;
	nsecs = div_u64((u64)period * 1000000000UL + rate - 1, rate);
	hrpcm->period_time = ktime_set(sec, nsecs);

	return 0;
}

static snd_pcm_uframes_t chv3_pcm_pointer(struct snd_pcm_substream *substream)
{
	struct snd_chameleonv3 *chv3 = snd_pcm_chip(substream->pcm);
	struct snd_pcm_runtime *runtime = substream->runtime;
	snd_pcm_uframes_t frames;
	u32 bytes;

	bytes = snd_chv3_ioread(chv3, IT_RX_PRODUCER_IDX_REG);
	frames = bytes_to_frames(runtime, bytes);
	if (frames >= runtime->buffer_size)
		frames -= runtime->buffer_size;

	snd_printd("__snd_pcm_pointer__ => %lu", frames);
	return frames;
}

static int chv3_pcm_copy_user(struct snd_pcm_substream *substream, int channel,
			      unsigned long pos, void __user *dst, unsigned long bytes)
{
	size_t frames_pending = 0;
	size_t frames_to_copy = 0;
	size_t frames_requested = 0;
	size_t data_size = 0;
	u32 pidx, cidx;
	u32 hwerr;
	struct snd_chameleonv3 *chv3 = snd_pcm_chip(substream->pcm);
	struct snd_pcm_runtime *runtime = substream->runtime;
	struct circ_buf *cb = &chv3->it_rx_buff;
	char *ffbuf;
	const size_t frame_size = runtime->frame_bits / 8u;

	snd_printd("__snd_pcm_copy_user__ ss=%p ch=%d pos=%lu dst=%p bytes=%lu",
		   substream, channel, pos, dst, bytes);

	/*
	 * For debug purposes, set the initial value of the user buffer to 0x80.
	 * This will cause negative PCM values in capture, which clearly
	 * indicates a problem during the copy buffer to the user.
	 */
	ffbuf = kmalloc(bytes, GFP_KERNEL);
	if (!ffbuf)
		return -ENOMEM;

	memset(ffbuf, 0x80, bytes);
	if (copy_to_user(dst, ffbuf, bytes)) {
		kfree(ffbuf);
		return -EFAULT;
	}

	kfree(ffbuf);
	ffbuf = NULL;

	pidx = snd_chv3_ioread(chv3, IT_RX_PRODUCER_IDX_REG);
	chv3->it_rx_buff.head = pidx;
	cidx = snd_chv3_ioread(chv3, IT_RX_CONSUMER_IDX_REG);
	chv3->it_rx_buff.tail = cidx;

	/* If hardware report error, restart everything */
	hwerr = snd_chv3_ioread(chv3, IT_ERROR_REG);
	if (hwerr) {
		dev_warn(chv3->card->dev, "%s: Discovered HW error 0x%08x. Dropping CB buffer.\n",
			 SND_CHAMELEONV3_DRIVER, hwerr);

		snd_chv3_iowrite(chv3, IT_SOFT_RESET_REG, 1);
		snd_chv3_iowrite(chv3, IT_RX_BASE_ADDR_REG, chv3->it_rx_buff_pa);
		snd_chv3_iowrite(chv3, IT_RX_BUFFER_SIZE_REG, CHV3_MAX_BUFFER_SIZE);
		snd_chv3_iowrite(chv3, IT_RX_ENABLE_REG, 1);

		chv3->debug_cb_drop_cntr++;
		return 0;
	}

	snd_printd("BEGIN pidx=0x%04x cidx=0x%04x", pidx, cidx);

	/* Calculate how many frames are in CB */
	frames_pending = CIRC_CNT(pidx, cidx, CHV3_MAX_BUFFER_SIZE) / frame_size;

	if (frames_pending == 0) {
		dev_err(chv3->card->dev, "Error: There is no frames pending in CB!\n");
		chv3->debug_empty_cb++;
		return 0;
	}

	/* ALSA expect 32 bit data for 24/32 bits sample */
	frames_requested = bytes_to_frames(runtime, bytes);

	if (frames_pending < frames_requested) {
		dev_err(chv3->card->dev,
			"Error: There is less data available then requested! (%zu/%zu)\n",
			frames_requested, frames_pending);
		chv3->debug_buffer_underrun++;
		frames_to_copy = frames_pending;
	} else {
		frames_to_copy = frames_requested;
	}

	snd_printd("fr_req=%zu, fr_pen=%zu, fr_2cpy=%zu", frames_requested,
		   frames_pending, frames_to_copy);

	data_size = frames_to_bytes(runtime, frames_to_copy);

	if ((pidx > cidx) || ((cidx + data_size) < CHV3_MAX_BUFFER_SIZE)) {
		if (copy_to_user(dst, &cb->buf[cidx], data_size))
			return -EFAULT;
	} else {
		size_t space_to_end = CHV3_MAX_BUFFER_SIZE - cidx;

		if (copy_to_user(dst, &cb->buf[cidx], space_to_end))
			return -EFAULT;
		if (copy_to_user(dst + space_to_end, cb->buf,
				 (data_size - space_to_end)))
			return -EFAULT;
	}

	if (frames_to_copy > 0) {
		cidx = ((cidx + frames_to_copy * frame_size) & (CHV3_MAX_BUFFER_SIZE - 1));
		snd_chv3_iowrite(chv3, IT_RX_CONSUMER_IDX_REG, cidx);
	}

	snd_printd("END pidx=0x%04x cidx=0x%04x", pidx, cidx);

	/* Update statistics */
	chv3->debug_fr_cntr += frames_requested;
	chv3->debug_fp_cntr += frames_to_copy;
	chv3->debug_per_cntr++;

	return 0;
}

static const struct snd_pcm_ops chv3_snd_pcm_ops = {
	.open = chv3_pcm_open,
	.close = chv3_pcm_close,
	.ioctl = chv3_pcm_ioctl,
	.hw_params = chv3_pcm_hw_params,
	.hw_free = chv3_pcm_hw_free,
	.prepare = chv3_pcm_prepare,
	.trigger = chv3_pcm_trigger,
	.pointer = chv3_pcm_pointer,
	.copy_user = chv3_pcm_copy_user,
};

static int snd_chameleonv3_remove_all(struct platform_device *devptr)
{
	struct snd_card *card = platform_get_drvdata(devptr);
	struct snd_chameleonv3 *chv3 = card->private_data;

#ifdef CONFIG_SND_SOC_INTEL_ARRIA10_CHV3_DEBUG
	chv3_debugfs_remove();
#endif

	if (chv3->it_rx_buff.buf)
		dma_free_coherent(&devptr->dev, CHV3_MAX_BUFFER_SIZE,
				  chv3->it_rx_buff.buf, chv3->it_rx_buff_pa);
	chv3->it_rx_buff.buf = NULL;

	if (card)
		snd_card_free(card);

	dev_info(&devptr->dev, "Sound card removed");

	return 0;
}

static int snd_chameleonv3_probe(struct platform_device *devptr)
{
	int err;
	struct snd_card *card;
	struct snd_pcm *pcm;
	struct snd_chameleonv3 *chv3;

	snd_printd("__probe__");

	/*
	 * Create new Card
	 */
	err = snd_card_new(&devptr->dev, -1, SND_CHAMELEONV3_DRIVER,
			   THIS_MODULE, sizeof(struct snd_chameleonv3), &card);
	if (err < 0) {
		dev_err(&devptr->dev, "Failed to create sound card, error=%d\n", err);
		return err;
	}


	chv3 = card->private_data;
	chv3->card = card;

	snd_printd("Sound card created %p, private_data at %p", card,
		   card->private_data);

	strscpy(card->driver, SND_CHAMELEONV3_DRIVER, sizeof(card->driver));
	strscpy(card->shortname, "ALSA Chameleonv3 Sound Card", sizeof(card->shortname));
	strscpy(card->longname, "ALSA Chameleonv3 Sound Card", sizeof(card->longname));

	platform_set_drvdata(devptr, card);

	/*
	 * PCM
	 */
	err = snd_pcm_new(chv3->card, SND_CHAMELEONV3_DRIVER, 0, 0, 1, &pcm);
	if (err < 0) {
		dev_err(&devptr->dev, "Failed to create PCM card err=%d\n", err);
		goto _error;
	}

	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_CAPTURE, &chv3_snd_pcm_ops);
	pcm->private_data = chv3;
	pcm->info_flags = 0;
	strscpy(pcm->name, "Chameleonv3 PCM", sizeof(pcm->name));

	chv3->pcm = pcm;
	chv3->pcm_hw = chv3_snd_pcm_hardware;

	snd_printd("Sound PCM created %p, PCM private_data at %p", pcm,
		   pcm->private_data);

	/*
	 * Mem region
	 */
	chv3->mem_res = platform_get_resource(devptr, IORESOURCE_MEM, 0);
	if (!chv3->mem_res) {
		dev_err(&devptr->dev, "Unable to get register resource.\n");
		err = -ENODEV;
		goto _error;
	}

	chv3->iobase = devm_ioremap_resource(&devptr->dev, chv3->mem_res);
	if (IS_ERR(chv3->iobase)) {
		err = PTR_ERR(chv3->iobase);
		goto _error;
	}

	/*
	 * Buffer tail and head initialization
	 */
	chv3->it_rx_buff.tail = 0;
	chv3->it_rx_buff.head = 0;

	err = dma_set_mask_and_coherent(&devptr->dev, DMA_BIT_MASK(32));
	if (err < 0) {
		dev_err(&devptr->dev, "Arch not suitable for DMA with mask 0x%llx (%d)\n",
		       DMA_BIT_MASK(32), err);
		goto _error;
	}

	/*
	 * DMA buffer allocation
	 */
	chv3->it_rx_buff.buf = dma_alloc_coherent(&devptr->dev,
						  CHV3_MAX_BUFFER_SIZE,
						  &chv3->it_rx_buff_pa,
						  GFP_KERNEL);

	if (!chv3->it_rx_buff.buf) {
		dev_err(&devptr->dev, "Failed to allocate RX buff for %d bytes\n",
		       CHV3_MAX_BUFFER_SIZE);
		err = -ENOMEM;
		goto _error;
	}

	snd_chv3_iowrite(chv3, IT_SOFT_RESET_REG, 1);
	snd_chv3_iowrite(chv3, IT_RX_BASE_ADDR_REG, chv3->it_rx_buff_pa);
	snd_chv3_iowrite(chv3, IT_RX_BUFFER_SIZE_REG, CHV3_MAX_BUFFER_SIZE);
	snd_chv3_iowrite(chv3, IT_RX_ENABLE_REG, 0);

	/*
	 * Sound Card Register
	 */
	err = snd_card_register(card);
	if (err < 0) {
		dev_err(&devptr->dev, "Failed to register sound card, error=%d\n", err);
		goto _error;
	}

	snd_printd("Sound card registered");

	/*
	 * Debug FS
	 */
#ifdef CONFIG_SND_SOC_INTEL_ARRIA10_CHV3_DEBUG
	err = chv3_debugfs_init(chv3);
	if (err < 0) {
		dev_err(&devptr->dev, "Failed to init debugfs!\n");
		goto _error;
	}
#endif

	dev_info(&devptr->dev, "Sound card probe succeed");
	return 0;

_error:
	dev_err(&devptr->dev, "Sound card probe failed with error %d", err);
	snd_chameleonv3_remove_all(devptr);
	return err;
}

static int snd_chameleonv3_remove(struct platform_device *devptr)
{
	snd_printd("__remove__");
	return snd_chameleonv3_remove_all(devptr);
}

static const struct of_device_id chv3_dt_ids[] = {
	{ .compatible = "google,snd_chameleonv3" },
	{},
};
MODULE_DEVICE_TABLE(of, chv3_dt_ids);

static struct platform_driver snd_chameleonv3_driver = {
	.probe = snd_chameleonv3_probe,
	.remove = snd_chameleonv3_remove,
	.driver = {
		.name = SND_CHAMELEONV3_DRIVER,
		.of_match_table = of_match_ptr(chv3_dt_ids),
	},
};

module_platform_driver(snd_chameleonv3_driver);

MODULE_AUTHOR("Dariusz Iwanoczko <diw@semihalf.com>");
MODULE_DESCRIPTION("Chameleon v3 soundcard");
MODULE_LICENSE("GPL v2");
