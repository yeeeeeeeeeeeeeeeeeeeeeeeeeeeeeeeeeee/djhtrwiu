/*
 * Copyright (c) 2020 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/vmalloc.h>
#include "mtk_dramc.h"

#define ZQCS_CHECK_PERIOD	280
#define LOW_FREQ_CNT_MAX	10
#define dramc_write(reg, val)	writel(val, reg)

static DEFINE_SPINLOCK(dramc_lock);
static DEFINE_SPINLOCK(sw_zq_tx_lock);
static int acquire_dram_ctrl(struct mtk_dramc *dramc)
{
	unsigned int cnt = 2;
	unsigned long save_flags;
	void __iomem * semaphore_addr = dramc->scp_reg_base + 0x428;

	/* acquire HW SEMAPHORE to avoid race condition */
	spin_lock_irqsave(&dramc_lock, save_flags);

	do {
		if ((readl(semaphore_addr) & 0x1) != 0x1) {
			dramc_write(semaphore_addr, 0x1);
			if ((readl(semaphore_addr) & 0x1) == 0x1)
				break;
		}

		cnt--;
		udelay(1);
	} while (cnt > 0);

	if (cnt == 0) {
		spin_unlock_irqrestore(&dramc_lock, save_flags);
		dev_err(dramc->dev, "Can NOT get HW SEMAPHORE\n");
		return -1;
	}

	spin_unlock_irqrestore(&dramc_lock, save_flags);
	return 0;
}

static int release_dram_ctrl(struct mtk_dramc *dramc)
{
	void __iomem * semaphore_addr =  dramc->scp_reg_base + 0x428;

	if ((readl(semaphore_addr) & 0x1) == 0x0) {
		dev_err(dramc->dev, "Can't acquired HW SEMAPHORE\n");
	}

	dramc_write(semaphore_addr, 0x1);
	if ((readl(semaphore_addr) & 0x1) == 0x1) {
		dev_err(dramc->dev, "Release HW SEMAPHORE fail\n");
	}
	return 0;
}

static unsigned int get_shuffle_status(struct mtk_dramc *dramc)
{
	void __iomem *dramc_ao = dramc->dramc_ao_reg_base[CHANNEL_A];
	return (readl(dramc_ao + DRAMC_AO_SHUSTATUS) & 0x6) >> 1;
}

static int dramc_get_opp_freq(bool is_emcp, unsigned int opp)
{
	int freq = -1;

	switch (opp) {
	case 0:
		freq = is_emcp ? LP4X_DDR3600 : LP4X_DDR3200;
		break;
	case 1:
		freq = LP4X_DDR3200;
		break;
	case 2:
		freq = is_emcp ? LP4X_DDR3200 : LP4X_DDR2400;
		break;
	case 3:
		freq = LP4X_DDR1600;
		break;
	default:
		return -1;
	}
	return freq;
}

static unsigned int read_dram_mode_reg(struct mtk_dramc *dramc, unsigned int chn,
		unsigned int mr_idx, unsigned int *mr_value)
{
	unsigned int response, time_cnt, temp;
	void __iomem *dramc_ao = dramc->dramc_ao_reg_base[chn];
	void __iomem *dramc_nao = dramc->dramc_nao_reg_base[chn];

	temp = readl(dramc_ao + DRAMC_AO_MRS) & ~ (0x1fff << 8);
	dramc_write(dramc_ao + DRAMC_AO_MRS, temp | (mr_idx << 8));
	temp = readl(dramc_ao + DRAMC_AO_SPCMD);
	dramc_write(dramc_ao + DRAMC_AO_SPCMD, temp | 0x2);

	/* wait MRR finish response or timeout handling */
	time_cnt = 100;
	do {
		udelay(1);
		response = readl(dramc_nao + DRAMC_NAO_SPCMDRESP) & 0x2;
		time_cnt--;
	} while ((response == 0) && (time_cnt > 0));
	if (time_cnt == 0)
		return TX_TIMEOUT_MRR_ENABLE;

	/* Read out MR value or timeout handling */
	time_cnt = 10;
	do {
		udelay(1);
		*mr_value = readl(dramc_nao + DRAMC_NAO_MRR_STATUS) & 0xffff;
		time_cnt--;
	} while ((*mr_value == 0) && (time_cnt > 0));

	/* set MRR fire bit MRREN to 0 for next MRR */
	temp = readl(dramc_ao + DRAMC_AO_SPCMD);
	dramc_write(dramc_ao + DRAMC_AO_SPCMD, temp & ~0x2);

	/* wait for the ready response */
	time_cnt = 100;
	do {
		udelay(1);
		response = readl(dramc_nao + DRAMC_NAO_SPCMDRESP) & 0x2;
		time_cnt--;
	} while ((response == 2) && (time_cnt > 0));
	if (time_cnt == 0)
		return TX_TIMEOUT_MRR_DISABLE;

	return TRACKING_DONE;
}

static unsigned int start_dram_dqs_osc(struct mtk_dramc *dramc, unsigned int chn)
{
	unsigned int response, time_cnt, temp, res;
	void __iomem *dramc_ao = dramc->dramc_ao_reg_base[chn];
	void __iomem *dramc_nao = dramc->dramc_nao_reg_base[chn];

	temp = readl(dramc_ao + DRAMC_AO_SPCMD) | (0x1 << 10);
	dramc_write(dramc_ao + DRAMC_AO_SPCMD, temp);

	time_cnt = 100;
	do {
		udelay(1);
		response = readl(dramc_nao + DRAMC_NAO_SPCMDRESP) & (0x1 << 10);
		time_cnt--;
	} while ((response == 0) && (time_cnt > 0));

	if (time_cnt == 0)
		res = TX_TIMEOUT_DQSOSC;
	else
		res = TRACKING_DONE;

	temp = readl(dramc_ao + DRAMC_AO_SPCMD) & ~(0x1<<10);
	dramc_write(dramc_ao + DRAMC_AO_SPCMD, temp);

	return res;
}

static unsigned int auto_dram_dqs_osc(struct mtk_dramc *dramc, unsigned int chn,
	unsigned int rank, unsigned int *mr18_cur, unsigned int *mr19_cur)
{
	unsigned int temp, res;
	unsigned int backup_mrs, backup_pd_ctrl, backup_ckectrl;
	void __iomem *dramc_ao = dramc->dramc_ao_reg_base[chn];

	backup_mrs = readl(dramc_ao + DRAMC_AO_MRS);
	backup_pd_ctrl = readl(dramc_ao + DRAMC_AO_PD_CTRL);
	backup_ckectrl = readl(dramc_ao + DRAMC_AO_CKECTRL);

	temp = readl(dramc_ao + DRAMC_AO_RKCFG) & ~(0x1<<11);
	dramc_write(dramc_ao + DRAMC_AO_RKCFG, temp);
	temp = readl(dramc_ao + DRAMC_AO_MRS) & ~(0x3 << 24);
	dramc_write(dramc_ao + DRAMC_AO_MRS, temp | (rank << 24));

	/* set DRAMC clock free run and CKE always on */
	temp = readl(dramc_ao + DRAMC_AO_PD_CTRL) & 0xfffffffd;
	dramc_write(dramc_ao + DRAMC_AO_PD_CTRL, temp);
	temp &= 0xbfffffff;
	dramc_write(dramc_ao + DRAMC_AO_PD_CTRL, temp);
	temp |= 0x1 << 26;
	dramc_write(dramc_ao + DRAMC_AO_PD_CTRL, temp);
	if (rank == 0) {
		temp = readl(dramc_ao + DRAMC_AO_CKECTRL) & ~(0x1<<7);
		dramc_write(dramc_ao + DRAMC_AO_CKECTRL, temp | (0x1<<6));
	} else {
		temp = readl(dramc_ao + DRAMC_AO_CKECTRL) & ~(0x1<<5);
		dramc_write(dramc_ao + DRAMC_AO_CKECTRL, temp | (0x1<<4));
	}

	res = start_dram_dqs_osc(dramc, chn);
	if (res != TRACKING_DONE)
		goto dqs_osc_err_handle;
	udelay(1);
	temp = readl(dramc_ao + DRAMC_AO_MRS) & ~(0x3<<26);
	dramc_write(dramc_ao + DRAMC_AO_MRS, temp | (rank<<26));
	res = read_dram_mode_reg(dramc, chn, 18, mr18_cur);
	if (res != TRACKING_DONE)
		goto dqs_osc_err_handle;
	res = read_dram_mode_reg(dramc, chn, 19, mr19_cur);
	if (res != TRACKING_DONE)
		goto dqs_osc_err_handle;

	res = TRACKING_DONE;

dqs_osc_err_handle:
	dramc_write(dramc_ao + DRAMC_AO_MRS, backup_mrs);
	dramc_write(dramc_ao + DRAMC_AO_CKECTRL, backup_ckectrl);
	dramc_write(dramc_ao + DRAMC_AO_PD_CTRL, backup_pd_ctrl);

	return res;
}

static unsigned int get_new_pi_dqm(struct mtk_dramc *dramc, int channel,
	unsigned int mr1819_base[RANK_CNT][BYTE_CNT],
	unsigned int mr18_cur, unsigned int mr19_cur,
	unsigned int dqsosc_inc[RANK_CNT], unsigned int dqsosc_dec[RANK_CNT],
	const unsigned int pi_orig[DFS_SHUFFLE_CNT][RANK_CNT][BYTE_CNT],
	const unsigned int dqm_orig[DFS_SHUFFLE_CNT][RANK_CNT][BYTE_CNT],
	unsigned int pi_new[DFS_SHUFFLE_CNT][RANK_CNT][BYTE_CNT],
	unsigned int dqm_new[DFS_SHUFFLE_CNT][RANK_CNT][BYTE_CNT])
{
	unsigned int rank, byte, shu_idx;
	unsigned int mr1819_cur[BYTE_CNT];
	unsigned int mr1819_delta;
	unsigned int pi_adjust, pi_adj;
	unsigned int tx_freq_ratio[DFS_SHUFFLE_CNT], max_pi_adj[DFS_SHUFFLE_CNT];
	unsigned int res = TRACKING_DONE;

	bool is_emcp = dramc->is_emcp;
	void __iomem *dramc_ao = dramc->dramc_ao_reg_base[channel];
	unsigned int shu_level = (readl(dramc_ao + DRAMC_AO_SHUSTATUS) >> 1) & 0x3;
	unsigned int opp_level = shu_level + 1;

	if (is_emcp) {
		tx_freq_ratio[0] = dramc_get_opp_freq(is_emcp, 0) * 8 /
			dramc_get_opp_freq(is_emcp, opp_level);
		tx_freq_ratio[1] = dramc_get_opp_freq(is_emcp, 2) * 8 /
			dramc_get_opp_freq(is_emcp, opp_level);
		tx_freq_ratio[2] = dramc_get_opp_freq(is_emcp, 3) * 8 /
			dramc_get_opp_freq(is_emcp, opp_level);
		max_pi_adj[0] = 11;
		max_pi_adj[1] = 10;
		max_pi_adj[2] = 4;
	} else {
		tx_freq_ratio[0] = dramc_get_opp_freq(is_emcp, 1) * 8 /
			dramc_get_opp_freq(is_emcp, opp_level);
		tx_freq_ratio[1] = dramc_get_opp_freq(is_emcp, 2) * 8 /
			dramc_get_opp_freq(is_emcp, opp_level);
		tx_freq_ratio[2] = dramc_get_opp_freq(is_emcp, 3) * 8 /
			dramc_get_opp_freq(is_emcp, opp_level);
		max_pi_adj[0] = 10;
		max_pi_adj[1] = 7;
		max_pi_adj[2] = 4;
	}

	mr1819_cur[0] = (mr18_cur & 0xff) | ((mr19_cur & 0xff) << 8);
	mr1819_cur[1] = mr1819_cur[0];

	/* inc: mr1819_cur > mr1819_base, PI- */
	/* dec: mr1819_cur < mr1819_base, PI+ */
	for (byte = 0; byte < BYTE_CNT; byte++) {
		if (mr1819_cur[byte] >= mr1819_base[rank][byte]) {
			mr1819_delta = mr1819_cur[byte] - mr1819_base[rank][byte];
			pi_adjust = mr1819_delta / dqsosc_inc[rank];
			for (shu_idx = 0; shu_idx < DFS_SHUFFLE_CNT; shu_idx++) {
				pi_adj = pi_adjust * tx_freq_ratio[shu_idx] /
					tx_freq_ratio[shu_level];
				if (pi_adj > max_pi_adj[shu_idx]) {
#if 1 /* print message for debugging */
pr_info("[DRAMC] TX_FAIL_VARIATION CH%d RK%d B%d, shu=%d base=0x%X cur=0x%X delta=%d INC=%d PI=0x%x Adj=%d newPI=0x%x\n",
	channel, rank, byte, shu_idx, mr1819_base[rank][byte], mr1819_cur[byte], mr1819_delta, dqsosc_inc[rank], pi_orig[shu_idx][rank][byte], pi_adj, pi_new[shu_idx][rank][byte]);
#endif
					res = TX_FAIL_VARIATION;
					return res;
				}
				pi_new[shu_idx][rank][byte] =
					(pi_orig[shu_idx][rank][byte] - pi_adj) & 0x3f;
				dqm_new[shu_idx][rank][byte] =
					(dqm_orig[shu_idx][rank][byte] - pi_adj) & 0x3f;
#if 1 /* print message for debugging */
pr_info("[DRAMC] CH%d RK%d B%d, shu=%d base=0x%X cur=0x%X delta=%d INC=%d PI=0x%x Adj=%d newPI=0x%x\n",
	channel, rank, byte, shu_idx, mr1819_base[rank][byte], mr1819_cur[byte], mr1819_delta, dqsosc_inc[rank], pi_orig[shu_idx][rank][byte], pi_adj, pi_new[shu_idx][rank][byte]);
#endif
			}
		} else {
			mr1819_delta = mr1819_base[rank][byte] - mr1819_cur[byte];
			pi_adjust = mr1819_delta / dqsosc_dec[rank];
			for (shu_idx = 0; shu_idx < DFS_SHUFFLE_CNT; shu_idx++) {
				pi_adj = pi_adjust * tx_freq_ratio[shu_idx] /
					tx_freq_ratio[shu_level];
				if (pi_adj > max_pi_adj[shu_idx]) {
#if 1 /* print message for debugging */
pr_info("[DRAMC]TX_FAIL_VARIATION CH%d RK%d B%d, shu=%d base=0x%X cur=0x%X delta=%d DEC=%d PI=0x%x Adj=%d newPI=0x%x\n",
	channel, rank, byte, shu_idx, mr1819_base[rank][byte], mr1819_cur[byte], mr1819_delta, dqsosc_dec[rank], pi_orig[shu_idx][rank][byte], pi_adj, pi_new[shu_idx][rank][byte]);
#endif
					res = TX_FAIL_VARIATION;
					return res;
				}
				pi_new[shu_idx][rank][byte] =
					(pi_orig[shu_idx][rank][byte] + pi_adj) & 0x3f;
				dqm_new[shu_idx][rank][byte] =
					(dqm_orig[shu_idx][rank][byte] + pi_adj) & 0x3f;
#if 1 /* print message for debugging */
pr_info("[DRAMC] CH%d RK%d B%d, shu=%d base=0x%X cur=0x%X delta=%d DEC=%d PI=0x%x Adj=%d newPI=0x%x\n",
	channel, rank, byte, shu_idx, mr1819_base[rank][byte], mr1819_cur[byte],mr1819_delta, dqsosc_dec[rank], pi_orig[shu_idx][rank][byte], pi_adj, pi_new[shu_idx][rank][byte]);
#endif
			}
		}
	}

	return res;
}

static unsigned int dramc_tx_tracking(struct mtk_dramc *dramc, int channel)
{
	void __iomem *dramc_ao, *dramc_nao, *ddrphy;
	unsigned int rank, shu_idx, shu_level, shu_offset;
	unsigned int dqsosc_inc[RANK_CNT], dqsosc_dec[RANK_CNT];
	unsigned int pi_orig[DFS_SHUFFLE_CNT][RANK_CNT][BYTE_CNT];
	unsigned int pi_new[DFS_SHUFFLE_CNT][RANK_CNT][BYTE_CNT];
	unsigned int dqm_orig[DFS_SHUFFLE_CNT][RANK_CNT][BYTE_CNT];
	unsigned int dqm_new[DFS_SHUFFLE_CNT][RANK_CNT][BYTE_CNT];
	unsigned int mr1819_base[RANK_CNT][BYTE_CNT];
	unsigned int mr4_on_off;
	unsigned int temp, res, response, time_cnt;
	unsigned int mr18_cur, mr19_cur;
	bool is_emcp;

	is_emcp = dramc->is_emcp;
	dramc_ao = dramc->dramc_ao_reg_base[channel];
	dramc_nao = dramc->dramc_nao_reg_base[channel];
	ddrphy = dramc->ddrphy_ao_reg_base[channel];

	shu_level = (readl(dramc_ao + DRAMC_AO_SHUSTATUS) >> 1) & 0x3;
	shu_offset = 0x600 * shu_level;

	dqsosc_inc[0] = (readl(dramc_ao + DRAMC_AO_DQSOSCTHRD + shu_offset) >>  0) & 0xfff;
	dqsosc_dec[0] = (readl(dramc_ao + DRAMC_AO_DQSOSCTHRD + shu_offset) >> 12) & 0xfff;
	dqsosc_inc[1] = (readl(dramc_ao + DRAMC_AO_DQSOSC_PRD + shu_offset) >>  8) & 0xF00;
	dqsosc_inc[1] |= (readl(dramc_ao + DRAMC_AO_DQSOSCTHRD + shu_offset) >> 24) & 0xff;
	dqsosc_dec[1] = (readl(dramc_ao + DRAMC_AO_DQSOSC_PRD + shu_offset) >> 20) & 0xfff;

	mr1819_base[0][0] = (readl(dramc_ao + DRAMC_AO_SHU1RK0_DQSOSC + shu_offset) >>  0) & 0xffff;
	mr1819_base[1][0] = (readl(dramc_ao + DRAMC_AO_SHU1RK1_DQSOSC + shu_offset) >>  0) & 0xffff;
	mr1819_base[0][1] = mr1819_base[0][0];
	mr1819_base[1][1] = mr1819_base[1][0];

	for (shu_idx = 0; shu_idx < DFS_SHUFFLE_CNT; shu_idx++) {
		shu_offset = 0x600 * shu_idx;
		temp = readl(dramc_ao + DRAMC_AO_SHU1RK0_PI + shu_offset);
		pi_orig[shu_idx][0][0] = (temp >> 8) & 0x3f;
		pi_orig[shu_idx][0][1] = (temp >> 0) & 0x3f;
		dqm_orig[shu_idx][0][0] = (temp >> 24) & 0x3f;
		dqm_orig[shu_idx][0][1] = (temp >> 16) & 0x3f;

		temp = readl(dramc_ao + DRAMC_AO_SHU1RK1_PI + shu_offset);
		pi_orig[shu_idx][1][0] = (temp >> 8) & 0x3f;
		pi_orig[shu_idx][1][1] = (temp >> 0) & 0x3f;
		dqm_orig[shu_idx][1][0] = (temp >> 24) & 0x3f;
		dqm_orig[shu_idx][1][1] = (temp >> 16) & 0x3f;
	}

	temp = readl(dramc_ao + DRAMC_AO_SPCMDCTRL);
	mr4_on_off = (temp >> 29) & 0x1;
	dramc_write(dramc_ao + DRAMC_AO_SPCMDCTRL, temp | (1 << 29));

	for (rank = 0; rank < RANK_CNT; rank++) {
		res = auto_dram_dqs_osc(dramc, channel, rank, &mr18_cur, &mr19_cur);
		if (res != TRACKING_DONE)
			goto tx_tracking_handle;

		res = get_new_pi_dqm(dramc, channel, mr1819_base,
			mr18_cur, mr19_cur, dqsosc_inc, dqsosc_dec,
			pi_orig, dqm_orig, pi_new, dqm_new);

		if (res != TRACKING_DONE)
			goto tx_tracking_handle;
	}

	temp = readl(dramc_ao + DRAMC_AO_DQSOSCR);
	dramc_write(dramc_ao + DRAMC_AO_DQSOSCR, temp | (0x1<<5));
	dramc_write(dramc_ao + DRAMC_AO_DQSOSCR, temp | (0x3<<5));

	for (shu_idx = 0; shu_idx < DFS_SHUFFLE_CNT; shu_idx++) {
		shu_offset = 0x500 * shu_idx;
		temp = readl(ddrphy + DDRPHY_SHU1_R0_B0_DQ7 + shu_offset) &
			~((0x3f << 8) | (0x3f << 16));
		dramc_write(ddrphy + DDRPHY_SHU1_R0_B0_DQ7 + shu_offset,
			temp | (dqm_new[shu_idx][0][0] << 16) |
			(pi_new[shu_idx][0][0] << 8));
		temp = readl(ddrphy + DDRPHY_SHU1_R0_B1_DQ7 + shu_offset) &
			~((0x3f << 8) | (0x3f << 16));
		dramc_write(ddrphy + DDRPHY_SHU1_R0_B1_DQ7 + shu_offset,
			temp | (dqm_new[shu_idx][0][1] << 16) |
			(pi_new[shu_idx][0][1] << 8));
		temp = readl(ddrphy + DDRPHY_SHU1_R1_B0_DQ7 + shu_offset)
			& ~((0x3f << 8) | (0x3f << 16));
		dramc_write(ddrphy + DDRPHY_SHU1_R1_B0_DQ7 + shu_offset,
			temp | (dqm_new[shu_idx][1][0] << 16)
			| (pi_new[shu_idx][1][0] << 8));
		temp = readl(ddrphy + DDRPHY_SHU1_R1_B1_DQ7 + shu_offset)
			& ~((0x3f << 8) | (0x3f << 16));
		dramc_write(ddrphy + DDRPHY_SHU1_R1_B1_DQ7 + shu_offset,
			temp | (dqm_new[shu_idx][1][1] << 16)
			| (pi_new[shu_idx][1][1] << 8));
	}

	time_cnt = 100;
	do {
		udelay(1);
		response = readl(dramc_nao + DRAMC_NAO_MISC_STATUSA) & (1 << 29);
		time_cnt--;
	} while ((response == 0) && (time_cnt > 0));
	if (time_cnt == 0) {
		dev_err(dramc->dev, "Write DDRPHY time out\n");
		res = TX_TIMEOUT_DDRPHY;
	} else
		res = TRACKING_DONE;

tx_tracking_handle:
	temp = readl(dramc_ao + DRAMC_AO_DQSOSCR);
	dramc_write(dramc_ao + DRAMC_AO_DQSOSCR, temp & ~(0x1<<5));
	dramc_write(dramc_ao + DRAMC_AO_DQSOSCR, temp & ~(0x3<<5));

	temp = readl(dramc_ao + DRAMC_AO_SPCMDCTRL) & ~(1<<29);
	dramc_write(dramc_ao + DRAMC_AO_SPCMDCTRL, temp | (mr4_on_off<<29));

	return res;
}

static void dump_tx_tracking_result(struct mtk_dramc *dramc, unsigned int ret)
{
	switch (ret) {
	case TRACKING_DONE:
		dev_dbg(dramc->dev, "Tx_tracking success\n");
		break;
	case TX_TIMEOUT_MRR_ENABLE:
		dev_err(dramc->dev, "TX MRR enable timeout\n");
		break;
	case TX_TIMEOUT_MRR_DISABLE:
		dev_err(dramc->dev, "TX MRR disable timeout\n");
		break;
	case TX_TIMEOUT_DQSOSC:
		dev_err(dramc->dev, "TX DQS OSC timeout\n");
		break;
	case TX_TIMEOUT_DDRPHY:
		dev_err(dramc->dev, "TX DDRPHY update timeout\n");
		break;
	case TX_FAIL_VARIATION:
		dev_err(dramc->dev, "TX variation is too large\n");
		break;
	default:
		dev_err(dramc->dev, "TX unknown error\n");
		break;
	}
}

static unsigned int get_dram_data_rate(struct mtk_dramc *dramc)
{
	unsigned int u4SDM_PCW, u4PREDIV, u4POSDIV, u4CKDIV4, u4VCOFreq, u4DataRate = 0;
	unsigned int shu_offset = 0x500 * get_shuffle_status(dramc);
	void __iomem *ddrphy = dramc->ddrphy_ao_reg_base[CHANNEL_A];

	u4SDM_PCW = readl(ddrphy + 0xd94 + shu_offset) >> 16;
	u4PREDIV = (readl(ddrphy + 0xda0 + shu_offset) & 0x000c0000) >> 18;
	u4POSDIV = readl(ddrphy + 0xda0 + shu_offset) & 0x00000007;
	u4CKDIV4 = (readl(ddrphy + 0xd18 + shu_offset) & 0x08000000) >> 27;

	u4VCOFreq = ((52 >> u4PREDIV) * (u4SDM_PCW >> 8)) >> u4POSDIV;
	u4DataRate = u4VCOFreq>>u4CKDIV4;

#if 1 //just for debug
	 pr_debug("[DRAMC Driver] PCW=0x%X, u4PREDIV=%d, u4POSDIV=%d, CKDIV4=%d, DataRate=%d\n",
	 	u4SDM_PCW, u4PREDIV, u4POSDIV, u4CKDIV4, u4DataRate);
#endif

	if (u4DataRate == 3588)
		u4DataRate = LP4X_DDR3600;
	else if (u4DataRate == 3198)
		u4DataRate = LP4X_DDR3200;
	else if (u4DataRate == 2392)
		u4DataRate = LP4X_DDR2400;
	else if (u4DataRate == 1599)
		u4DataRate = LP4X_DDR1600;
	else
		u4DataRate = 0;

	dev_dbg(dramc->dev, "Current u4DataRate:%d\n",  u4DataRate);

#if 1 //just for debug
	pr_info("[DRAMC] current u4DataRate:%d\n",  u4DataRate);
#endif

	return u4DataRate;
}

struct mtk_dramc *mtk_dramc_debug;

static ssize_t mtk_mt8183_dram_type_show(struct device_driver *ddp, char *buf)
{
        return get_dram_data_rate(mtk_dramc_debug);
}
static DRIVER_ATTR_RO(mtk_mt8183_dram_type);

static int update_zqcs_callback_timer(struct timer_list *timer, u32 timeout)
{
	return mod_timer(timer, jiffies + msecs_to_jiffies(timeout));
}

static int zqcs_tracking(struct mtk_dramc *dramc)
{
	unsigned int res = TRACKING_DONE;
	unsigned int response, time_cnt, chn, rank;
	void __iomem *cke_ctrl_addr, *pd_ctrl_addr, *mrs_addr;
	void __iomem *spcmd_addr, *spcmd_resp_addr;
	void __iomem *dramc_ao, *dramc_nao;

	for (chn = 0; chn < CHANNEL_CNT; chn++) {
		dramc_ao = dramc->dramc_ao_reg_base[chn];
		dramc_nao = dramc->dramc_nao_reg_base[chn];
		cke_ctrl_addr = dramc_ao + 0x24;
		pd_ctrl_addr = dramc_ao + 0x38;
		mrs_addr = dramc_ao + 0x5c;
		spcmd_addr = dramc_ao + 0x60;
		spcmd_resp_addr = dramc_nao + 0x88;
		for (rank = 0; rank < RANK_CNT; rank++) {
			writel(readl(pd_ctrl_addr) & 0xfffffffd, pd_ctrl_addr);
			writel(readl(pd_ctrl_addr) & 0xbfffffff, pd_ctrl_addr);
			writel(readl(pd_ctrl_addr) | 0x04000000, pd_ctrl_addr);
			writel(readl(cke_ctrl_addr) | 0x40, cke_ctrl_addr);
			writel(readl(cke_ctrl_addr) | 0x10, cke_ctrl_addr);

			if (rank == 0)
				writel(readl(mrs_addr) & 0xfcffffff, mrs_addr);
			else if (rank == 1) {
				writel((readl(mrs_addr) & 0xfcffffff) | 0x01000000, mrs_addr);
			}

			/* ZQCal Start */
			time_cnt = 100;
			writel(readl(spcmd_addr) | 0x10, spcmd_addr);
			do {
				response = readl(spcmd_resp_addr) & 0x10;
				time_cnt--;
				udelay(1);
			} while ((response == 0) && (time_cnt > 0));

			/* ZQCal Stop */
			writel(readl(spcmd_addr) & 0xffffffef, spcmd_addr);
			if (time_cnt == 0) {
				writel(readl(cke_ctrl_addr) & 0xffffffef, cke_ctrl_addr);
				writel(readl(cke_ctrl_addr) & 0xffffffbf, cke_ctrl_addr);
				writel(readl(pd_ctrl_addr) & 0xfbffffff, pd_ctrl_addr);
				writel(readl(pd_ctrl_addr) | 0x40000000, pd_ctrl_addr);
				writel(readl(pd_ctrl_addr) | 0x00000002, pd_ctrl_addr);

				res = ZQCS_START_TIMEOUT;
				dev_err(dramc->dev, "CA%x Rank%x ZQCal Start time out\n", chn, rank);
				return res;
			}

			udelay(1);

			/* ZQCal latch */
			time_cnt = 100;
			writel(readl(spcmd_addr) | 0x40, spcmd_addr);
			do {
				response = readl(spcmd_resp_addr) & 0x40;
				time_cnt--;
				udelay(1);
			} while ((response == 0) && (time_cnt > 0));

			writel(readl(spcmd_addr) & 0xffffffbf, spcmd_addr);
			writel(readl(cke_ctrl_addr) & 0xffffffef, cke_ctrl_addr);
			writel(readl(cke_ctrl_addr) & 0xffffffbf, cke_ctrl_addr);
			writel(readl(pd_ctrl_addr) & 0xfbffffff, pd_ctrl_addr);
			writel(readl(pd_ctrl_addr) | 0x40000000, pd_ctrl_addr);
			writel(readl(pd_ctrl_addr) | 0x00000002, pd_ctrl_addr);
			if (time_cnt == 0) {
				res = ZQCS_LATCH_TIMEOUT;
				dev_err(dramc->dev, "CA%x Rank%x ZQCal latch time out\n", chn, rank);
				return res;
			}
#if 1 //just for debug
			pr_info("CA%x Rank%x ZQCal latch success!\n", chn, rank);
#endif
			udelay(1);
		}
	}

	return res;
}

static void zqcs_timer_callback(struct timer_list *t)
{
	unsigned int chn;
	unsigned int res = TRACKING_DONE;
	static unsigned char low_freq_cnt = LOW_FREQ_CNT_MAX;

	unsigned long save_flags, spinlock_save_flags;
	struct mtk_dramc *dramc = from_timer(dramc, t, timer);

	/* high frequency need do tracking each time */
	if ((get_dram_data_rate(dramc) >= 3200) || (low_freq_cnt >= LOW_FREQ_CNT_MAX))
		low_freq_cnt = 0;
	else {
		/* low frequency do not need tracking each time */
		low_freq_cnt++;
		update_zqcs_callback_timer(&dramc->timer, ZQCS_CHECK_PERIOD);
		return;
	}

	spin_lock_irqsave(&sw_zq_tx_lock, spinlock_save_flags);
	local_irq_save(save_flags);
	if (acquire_dram_ctrl(dramc) != 0) {
		goto tx_tracking;
	}

	res = zqcs_tracking(dramc);
	if (res != TRACKING_DONE) {
		release_dram_ctrl(dramc);
		update_zqcs_callback_timer(&dramc->timer, ZQCS_CHECK_PERIOD);
		local_irq_restore(save_flags);
		spin_unlock_irqrestore(&sw_zq_tx_lock, spinlock_save_flags);
	}
	release_dram_ctrl(dramc);

tx_tracking:
	local_irq_restore(save_flags);
	spin_unlock_irqrestore(&sw_zq_tx_lock, spinlock_save_flags);

	for (chn = 0; chn < CHANNEL_CNT; chn++) {
		res = TRACKING_DONE;
		udelay(200);

		spin_lock_irqsave(&sw_zq_tx_lock, spinlock_save_flags);
		local_irq_save(save_flags);
		if (acquire_dram_ctrl(dramc) != 0) {
			local_irq_restore(save_flags);
			spin_unlock_irqrestore(&sw_zq_tx_lock, spinlock_save_flags);
			dev_err(dramc->dev, "TX CH%d can NOT get HW SEMAPHORE\n", chn);
		} else {
			res = dramc_tx_tracking(dramc, chn);
			release_dram_ctrl(dramc);
			local_irq_restore(save_flags);
			spin_unlock_irqrestore(&sw_zq_tx_lock, spinlock_save_flags);
		}
		dump_tx_tracking_result(dramc, res);
	}

	update_zqcs_callback_timer(&dramc->timer, ZQCS_CHECK_PERIOD);
}

static int mtk_dramc_probe(struct platform_device *pdev)
{
	u32 id;
	int ret = 0;
	struct resource *reg;
	struct device *dev = &pdev->dev;
	void __iomem *reg_base[DDR_REG_GROPU_CNT] = {NULL};
	struct device_node *node = NULL;
	struct mtk_dramc *dramc;

	dramc = devm_kzalloc(dev, sizeof(*dramc), GFP_KERNEL);
	if (!dramc)
		return -ENOMEM;
	dramc->dev = dev;
	mtk_dramc_debug = dramc;
	ret = driver_create_file(pdev->dev.driver,
		&driver_attr_mtk_mt8183_dram_type);

	if (ret) {
		pr_warn("fail to create the read dram data rate sysfs files\n");
		return ret;
	}

	for (id = 0; id < DDR_REG_GROPU_CNT; id++) {
		reg = platform_get_resource(pdev, IORESOURCE_MEM, id);
		if (!reg)
			break;
		reg_base[id] = devm_ioremap_resource(dev, reg);
		if (IS_ERR(reg_base[id])) {
			dev_err(dev, "Unable to map %d reg base addr\n", id);
			return -EINVAL;
		}
	}
	if (!reg_base[0])
		return -ENODEV;

	dramc->dramc_ao_reg_base[CHANNEL_A]  = reg_base[DRAMC_AO_CHA];
	dramc->dramc_ao_reg_base[CHANNEL_B] = reg_base[DRAMC_AO_CHB];
	dramc->dramc_nao_reg_base[CHANNEL_A]  = reg_base[DRAMC_NAO_CHA];
	dramc->dramc_nao_reg_base[CHANNEL_B]  = reg_base[DRAMC_NAO_CHB];
	dramc->ddrphy_ao_reg_base[CHANNEL_A]  = reg_base[PHY_AO_CHA];
	dramc->ddrphy_ao_reg_base[CHANNEL_B]  = reg_base[PHY_AO_CHB];
	dramc->ddrphy_nao_reg_base[CHANNEL_A]  = reg_base[PHY_NAO_CHA];
	dramc->ddrphy_nao_reg_base[CHANNEL_B]  = reg_base[PHY_NAO_CHB];

	node = of_find_compatible_node(NULL, NULL, "mediatek,mt8183-scpsys");
	if (node) {
		dramc->scp_reg_base = of_iomap(node, 0);
	} else {
		dev_err(dev, "Can't find scp_reg_base compatible node\n");
		return -1;
	}

	if (get_dram_data_rate(dramc) == LP4X_DDR3600)
		dramc->is_emcp = true;
	else
		dramc->is_emcp = false;

	timer_setup(&dramc->timer, zqcs_timer_callback, TIMER_DEFERRABLE);
	update_zqcs_callback_timer(&dramc->timer, ZQCS_CHECK_PERIOD);

#if 1 /* print message for debugging */
	pr_info("[DRAMC] probe.\n");
	pr_info("[DRAMC Driver] Dram Data Rate = %d\n", get_dram_data_rate(dramc));
	pr_info("[DRAMC Driver] shuffle_status = %d\n", get_shuffle_status(dramc));
	pr_info("[DRAMC]get scp_reg_base 0x%px\n", dramc->scp_reg_base);
	pr_info("[DRAMC]get DRAMC AO_CHA_BASE_ADDR 0x%px\n", dramc->dramc_ao_reg_base[CHANNEL_A]);
	pr_info("[DRAMC]get DRAMC AO_CHB_BASE_ADDR 0x%px\n", dramc->dramc_ao_reg_base[CHANNEL_B]);
	pr_info("[DRAMC]get DDRPHY AO_CHA_BASE_ADDR 0x%px\n", dramc->dramc_nao_reg_base[CHANNEL_A]);
	pr_info("[DRAMC]get DDRPHY AO_CHB_BASE_ADDR 0x%px\n", dramc->dramc_nao_reg_base[CHANNEL_B]);
	pr_info("[DRAMC]get DRAMC NAO_CHA_BASE_ADDR 0x%px\n", dramc->ddrphy_ao_reg_base[CHANNEL_A]);
	pr_info("[DRAMC]get DRAMC NAO_CHB_BASE_ADDR 0x%px\n", dramc->ddrphy_ao_reg_base[CHANNEL_B]);
	pr_info("[DRAMC]get DDRPHY NAO_CHA_BASE_ADDR 0x%px\n", dramc->ddrphy_nao_reg_base[CHANNEL_A]);
	pr_info("[DRAMC]get DDRPHY NAO_CHB_BASE_ADDR 0x%px\n", dramc->ddrphy_nao_reg_base[CHANNEL_B]);
	pr_info("[DRAMC Driver] SW_ZQCS enabled\n");
	pr_info("[DRAMC Driver] SW_TX_TRACKING enabled\n");
#endif
	return 0;
}

static const struct of_device_id of_mtk_dramc_tbl[] = {
	{.compatible = "mediatek,mt8183-dramc",},
	{ /* sentinel */ }
};

static struct platform_driver dramc_drv = {
	.probe = mtk_dramc_probe,
	.driver = {
		.name = "mtk-dramc",
		.of_match_table = of_mtk_dramc_tbl,
	},
};

module_platform_driver(dramc_drv);
MODULE_AUTHOR("Huayang Duan <huayang.duan@mediatek.com>");
MODULE_DESCRIPTION("MediaTek MT8183 DRAMC Driver");
