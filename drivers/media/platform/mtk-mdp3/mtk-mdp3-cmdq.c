// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include "mtk-mdp3-cmdq.h"
#include "mtk-mdp3-comp.h"
#include "mtk-mdp3-core.h"
#include "mtk-mdp3-debug.h"
#include "mtk-mdp3-m2m.h"

#include "mdp-platform.h"
#include "mmsys_mutex.h"

#define DISP_MUTEX_MDP_FIRST	(5)
#define DISP_MUTEX_MDP_COUNT	(5)

#define MDP_PATH_MAX_COMPS	IMG_MAX_COMPONENTS

struct mdp_path {
	struct mdp_dev		*mdp_dev;
	struct mdp_comp_ctx	comps[MDP_PATH_MAX_COMPS];
	u32			num_comps;
	const struct img_config	*config;
	const struct img_ipi_frameparam *param;
	const struct v4l2_rect	*composes[IMG_MAX_HW_OUTPUTS];
	struct v4l2_rect	bounds[IMG_MAX_HW_OUTPUTS];
};

#define has_op(ctx, op) \
	(ctx->comp->ops && ctx->comp->ops->op)
#define call_op(ctx, op, ...) \
	(has_op(ctx, op) ? ctx->comp->ops->op(ctx, ##__VA_ARGS__) : 0)

#define is_dummy_engine(id) \
    (mdp_comp_matches[id].type == MDP_COMP_TYPE_DUMMY)


struct mdp_path_subfrm {
	s32	mutex_id;
	u32	mutex_mod;
	s32	sofs[MDP_PATH_MAX_COMPS];
	u32	num_sofs;
	u32 mutex_mod2;
	u32 mutex2_id;
	u32 mutex2_mod;
	u32	mutex2_mod2;
	s32	sof2s[MDP_PATH_MAX_COMPS];
	u32	num_sof2s;
};

static bool is_output_disable(const struct img_compparam *param, u32 count)
{
	return (count < param->num_subfrms) ?
		(param->frame.output_disable ||
		param->subfrms[count].tile_disable) :
		true;
}

static int mdp_path_subfrm_require(struct mdp_path_subfrm *subfrm,
				   const struct mdp_path *path,
				   struct mdp_cmd *cmd, u32 count)
{
	const struct img_config *config = path->config;
	const struct mdp_comp_ctx *ctx;
	phys_addr_t mm_mutex = path->mdp_dev->mm_mutex.reg_base;
	phys_addr_t vpp_mutex = path->mdp_dev->vpp_mutex.reg_base;
	s32 mutex_id = -1;
	s32 mutex2_id = -1;
	u32 mutex_sof = 0;
	u32 mutex_sof2 = 0;
	int index;
	u16 subsys_id = path->mdp_dev->mm_mutex.subsys_id;
    uint32_t timing_src = SRC_SINGLE_TRIGGER;

	/* Default value */
	memset(subfrm, 0, sizeof(*subfrm));

	for (index = 0; index < config->num_components; index++) {
        if(is_dummy_engine(config->components[index].type))
            continue;

		ctx = &path->comps[index];
		if (is_output_disable(ctx->param, count))
			continue;
		switch (ctx->comp->id) {
        /**********************************************
             * Name            MSB LSB
             * MDP_MUTEX_MOD0   31   0
             * MDP_MUTEX_MOD1    7   0
             *
	         * Bit definition for vppsys0 :
	         * 00 : mdp_rdma
	         * 01 : mdp_fg
	         * 02 : stitch
	         * 03 : mdp_hdr
	         * 04 : mdp_aal
	         * 05 : mdp_rsz
	         * 06 : mdp_tdshp
	         * 07 : disp_color
	         * 08 : disc_ovl_NOAFBC
	         * 09 : vpp_padding_in_padding
	         * 10 : mdp_tcc
	         * 11 : mdp_wrot
	         * 12 : mmsysram_top
	         * 13 : warp0_mmsys_top_relay
	         * 14 : warp1_mmsys_top_relay
	         * 15 : vpp1_mmsys_top_relay
	         * 16 : vpp1_in_mmsys_top_relay
	         *
	         * Bit definition for vppsys1 :
	         * 00 : hdmi_meta
	         * 01 : dgi
	         * 02 : vpp_split
	         * 03 : svpp1_mdp_tcc
	         * 04 : svpp1_mdp_rdma
	         * 05 : svpp2_mdp_rdma
	         * 06 : svpp3_mdp_rdma
	         * 07 : svpp1_mdp_fg
	         * 08 : svpp2_mdp_fg
	         * 09 : svpp2_mdp_fg
	         * 10 : svpp1_mdp_hdr
	         * 11 : svpp2_mdp_hdr
	         * 12 : svpp3_mdp_hdr
	         * 13 : svpp1_mdp_aal
	         * 14 : svpp2_mdp_aal
	         * 15 : svpp3_mdp_aal
	         * 16 : svpp1_mdp_rsz
	         * 17 : svpp2_mdp_rsz
	         * 18 : svpp3_mdp_rsz
	         * 19 : svpp1_tdshp
	         * 20 : svpp2_tdshp
	         * 21 : svpp3_tdshp
	         * 22 : svpp2_vpp_merge
	         * 23 : svpp3_vpp_merge
	         * 24 : svpp1_mdp_color
	         * 25 : svpp2_mdp_color
	         * 26 : svpp3_mdp_color
	         * 27 : svpp1_mdp_ovl
	         * 28 : svpp1_vpp_pad
	         * 29 : svpp2_vpp_pad
	         * 30 : svpp3_vpp_pad
	         * 31 : svpp1_mdp_wrot
	         *
	         * 8195 mutex MOD1
	         * The value of this signal is updated by the design.
	         * The following shows the module index
	         * Bit definition for vppsys0 :
	         * reserved
	         *
	         * Bit definition for vppsys1 :
	         * 00 : svpp2_mdp_wrot
	         * 01 : svpp3_mdp_wrot
	         * 02 : vpp0_dl_irly
	         * 03 : vpp0_dl_orly
	         * 04 : vdo0_dl_orly_0
	         * 05 : vdo0_dl_orly_1
	         * 06 : vdo1_dl_orly_0
	         * 07 : vdo1_dl_orly_1
             **********************************************/
		case MDP_WPEI:
			mutex_id = 0;
			subfrm->mutex_mod |= 1 << 13;
			break;
		case MDP_WPEI2:
			mutex_id = 1;
			subfrm->mutex_mod |= 1 << 14;
			break;
		case MDP_RDMA0:
		    mutex_id = 2;
			subfrm->mutex_mod |= 1 << 0;
			subfrm->sofs[subfrm->num_sofs++] = MDP_RDMA0;
			break;
        case MDP_VPP1_SOUT:
		    mutex_id = 3;
			subfrm->mutex_mod |= 1 << 16;
			subfrm->mutex2_mod2 |= 1 << 3;
            break;
        case MDP_FG0:
            subfrm->mutex_mod |= 1 << 1;
            break;
        case MDP_STITCH:
            subfrm->mutex_mod |= 1 << 2;
            break;
        case MDP_HDR0:
            subfrm->mutex_mod |= 1 << 3;
            break;
        case MDP_AAL0:
            subfrm->mutex_mod |= 1 << 4;
            break;
        case MDP_SCL0:
            subfrm->mutex_mod |= 1 << 5;
            subfrm->sofs[subfrm->num_sofs++] = MDP_SCL0;
            break;
        case MDP_TDSHP0:
            subfrm->mutex_mod |= 1 << 6;
            subfrm->sofs[subfrm->num_sofs++] = MDP_TDSHP0;
            break;
        case MDP_COLOR0:
            subfrm->mutex_mod |= 1 << 7;
            break;
        case MDP_OVL0:
            subfrm->mutex_mod |= 1 << 8;
            break;
        case MDP_PAD0:
            subfrm->mutex_mod |= 1 << 9;
            break;
        case MDP_TCC0:
            subfrm->mutex_mod |= 1 << 10;
            break;
        case MDP_WROT0:
            subfrm->mutex_mod |= 1 << 11;
            subfrm->sofs[subfrm->num_sofs++] = MDP_WROT0;
            break;
        case MDP_SPLIT:
            mutex2_id = 2;
            subfrm->mutex2_mod |= 1 << 2;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_SPLIT;
            timing_src = SRC_HDMI_VSYNC_SPLIT;
            break;
        case MDP_SPLIT2:
            mutex2_id = 3;
            subfrm->mutex2_mod |= 1 << 2;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_SPLIT2;
            timing_src = SRC_HDMI_VSYNC_SPLIT;
            break;
        case MDP_RDMA1:
            mutex2_id = 1;
            subfrm->mutex2_mod |= 1 << 4;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_RDMA1;
            break;
        case MDP_RDMA2:
            mutex2_id = 2;
            subfrm->mutex2_mod |= 1 << 5;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_RDMA2;
            break;
        case MDP_RDMA3:
            mutex2_id = 3;
            subfrm->mutex2_mod |= 1 << 6;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_RDMA3;
            break;
        case MDP_VPP0_SOUT:
            subfrm->mutex_mod |= 1 << 15;
            mutex2_id = 4;
            subfrm->mutex2_mod2 |= 1 << 2;
            break;
        case MDP_TCC1:
            subfrm->mutex2_mod |= 1 << 3;
            break;
        case MDP_FG1:
            subfrm->mutex2_mod |= 1 << 7;
            break;
        case MDP_FG2:
            subfrm->mutex2_mod |= 1 << 8;
            break;
        case MDP_FG3:
            subfrm->mutex2_mod |= 1 << 9;
            break;
        case MDP_HDR1:
            subfrm->mutex2_mod |= 1 << 10;
            break;
        case MDP_HDR2:
            subfrm->mutex2_mod |= 1 << 11;
            break;
        case MDP_HDR3:
            subfrm->mutex2_mod |= 1 << 12;
            break;
        case MDP_AAL1:
            subfrm->mutex2_mod |= 1 << 13;
            break;
        case MDP_AAL2:
            subfrm->mutex2_mod |= 1 << 14;
            break;
        case MDP_AAL3:
            subfrm->mutex2_mod |= 1 << 15;
            break;
        case MDP_SCL1:
            subfrm->mutex2_mod |= 1 << 16;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_SCL1;
            break;
        case MDP_SCL2:
            subfrm->mutex2_mod |= 1 << 17;
            subfrm->mutex2_mod |= 1 << 22; // merge2
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_SCL2;
            break;
        case MDP_SCL3:
            subfrm->mutex2_mod |= 1 << 18;
            subfrm->mutex2_mod |= 1 << 23; // merge3
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_SCL3;
            break;
        case MDP_TDSHP1:
            subfrm->mutex2_mod |= 1 << 19;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_TDSHP1;
            break;
        case MDP_TDSHP2:
            subfrm->mutex2_mod |= 1 << 20;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_TDSHP2;
            break;
        case MDP_TDSHP3:
            subfrm->mutex2_mod |= 1 << 21;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_TDSHP3;
            break;
        case MDP_COLOR1:
            subfrm->mutex2_mod |= 1 << 24;
            break;
        case MDP_COLOR2:
            subfrm->mutex2_mod |= 1 << 25;
            break;
        case MDP_COLOR3:
            subfrm->mutex2_mod |= 1 << 26;
            break;
        case MDP_OVL1:
            subfrm->mutex2_mod |= 1 << 27;
            break;
        case MDP_PAD1:
            subfrm->mutex2_mod |= 1 << 28;
            break;
        case MDP_PAD2:
            subfrm->mutex2_mod |= 1 << 29;
            break;
        case MDP_PAD3:
            subfrm->mutex2_mod |= 1 << 30;
            break;
        case MDP_WROT1:
            subfrm->mutex2_mod |= 1 << 31;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_WROT1;
            break;
        case MDP_WROT2:
            subfrm->mutex2_mod2 |= 1 << 0;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_WROT2;
            break;
        case MDP_WROT3:
            subfrm->mutex2_mod2 |= 1 << 1;
            subfrm->sof2s[subfrm->num_sof2s++] = MDP_WROT3;
            break;
        case MDP_VDO0DL0:
            subfrm->mutex2_mod2 |= 1 << 4;
            break;
        case MDP_VDO1DL0:
            subfrm->mutex2_mod2 |= 1 << 6;
            break;
        case MDP_VDO0DL1:
            subfrm->mutex2_mod2 |= 1 << 5;
            break;
        case MDP_VDO1DL1:
            subfrm->mutex2_mod2 |= 1 << 7;
            break;
		default:
			break;
		}
	}

	subfrm->mutex_id = mutex_id;
	subfrm->mutex2_id = mutex2_id;

	if ((-1 == mutex_id) && (-1 == mutex2_id)) {
		mdp_err("No mutex assigned");
		return -EINVAL;
	}

	if ((subfrm->mutex_mod) || (subfrm->mutex_mod2)) {
		/* Set mutex modules */
		MM_REG_WRITE(cmd, subsys_id, mm_mutex, MM_MUTEX_MOD,
			     subfrm->mutex_mod, 0x0FFFFFFF);
		MM_REG_WRITE(cmd, subsys_id, mm_mutex, MM_MUTEX_MOD1,
			     subfrm->mutex_mod2, 0x0FFFFFFF);
		MM_REG_WRITE(cmd, subsys_id, mm_mutex, MM_MUTEX_SOF,
			     mutex_sof, 0x00000007);
	}

	if ((subfrm->mutex2_mod) || (subfrm->mutex2_mod2)) {
        // Set mutex modules
        mutex_sof2 = timing_src << MM_MUTEX_CTL_EOF_SHIFT | timing_src << MM_MUTEX_CTL_SOF_SHIFT;

		/* Set mutex modules */
		MM_REG_WRITE(cmd, subsys_id, vpp_mutex, MM_MUTEX_MOD,
			     subfrm->mutex2_mod, 0x0FFFFFFF);
		MM_REG_WRITE(cmd, subsys_id, vpp_mutex, MM_MUTEX_MOD1,
			     subfrm->mutex2_mod2, 0x0FFFFFFF);
		MM_REG_WRITE(cmd, subsys_id, vpp_mutex, MM_MUTEX_SOF,
			     mutex_sof2, 0x00000007);
	}
	return 0;
}

static int mdp_path_subfrm_run(const struct mdp_path_subfrm *subfrm,
			       const struct mdp_path *path,
			       struct mdp_cmd *cmd)
{
	phys_addr_t mm_mutex = path->mdp_dev->mm_mutex.reg_base;
	phys_addr_t vpp_mutex = path->mdp_dev->vpp_mutex.reg_base;
	s32 mutex_id = subfrm->mutex_id;
	s32 mutex2_id = subfrm->mutex2_id;
	u16 subsys_id = path->mdp_dev->mm_mutex.subsys_id;

pr_info("ROY mdp_path_subfrm_run\n");

	if ((-1 == mutex_id) &&
        (-1 == mutex2_id)){
		mdp_err("Incorrect mutex id");
		return -EINVAL;
	}

pr_info("ROY mdp_path_subfrm_run %d\n", ((subfrm->mutex_mod) || (subfrm->mutex_mod2)));

	if ((subfrm->mutex_mod) || (subfrm->mutex_mod2)) {
		int index;

		/* Wait WROT SRAM shared to DISP RDMA */
		/* Clear SOF event for each engine */
		for (index = 0; index < subfrm->num_sofs; index++) {
			switch (subfrm->sofs[index]) {
			case MDP_RDMA0:
				MM_REG_CLEAR(cmd, RDMA0_SOF);
				break;
			case MDP_WROT0:
				MM_REG_CLEAR(cmd, WROT0_SOF);
				break;
			default:
				break;
			}
		}

//pr_info("ROY mdp_path_subfrm_run id:%d, base:0x%llx, reg:0x%llx\n",subsys_id,mm_mutex,MM_MUTEX_EN);

		/* Enable the mutex */
		MM_REG_WRITE(cmd, subsys_id, mm_mutex, MM_MUTEX_EN, 0x1,
			     0x00000001);

		/* Wait SOF events and clear mutex modules (optional) */
		for (index = 0; index < subfrm->num_sofs; index++) {
			switch (subfrm->sofs[index]) {
			case MDP_RDMA0:
				MM_REG_WAIT(cmd, RDMA0_SOF);
				break;
			case MDP_WROT0:
				MM_REG_WAIT(cmd, WROT0_SOF);
				break;
			default:
				break;
			}
		}
	}

pr_info("ROY mdp_path_subfrm_run 2 %d\n", ((subfrm->mutex2_mod) || (subfrm->mutex2_mod2)));

	if ((subfrm->mutex2_mod) || (subfrm->mutex2_mod2)) {
		int index;

		/* Clear SOF event for each engine */
		for (index = 0; index < subfrm->num_sof2s; index++) {
			switch (subfrm->sof2s[index]) {
			case MDP_RDMA1:
				MM_REG_CLEAR(cmd, RDMA1_SOF);
				break;
			case MDP_RDMA2:
				MM_REG_CLEAR(cmd, RDMA2_SOF);
				break;
			case MDP_RDMA3:
				MM_REG_CLEAR(cmd, RDMA3_SOF);
				break;
			case MDP_WROT1:
				MM_REG_CLEAR(cmd, WROT1_SOF);
				break;
			case MDP_WROT2:
				MM_REG_CLEAR(cmd, WROT2_SOF);
				break;
			case MDP_WROT3:
				MM_REG_CLEAR(cmd, WROT3_SOF);
				break;
			default:
				break;
			}
		}

		/* Enable the mutex */
		MM_REG_WRITE(cmd, subsys_id, vpp_mutex, MM_MUTEX_EN, 0x1,
			     0x00000001);

		/* Wait SOF events and clear mutex modules (optional) */
		for (index = 0; index < subfrm->num_sofs; index++) {
			switch (subfrm->sof2s[index]) {
			case MDP_RDMA1:
				MM_REG_WAIT(cmd, RDMA1_SOF);
				break;
			case MDP_RDMA2:
				MM_REG_WAIT(cmd, RDMA2_SOF);
				break;
			case MDP_RDMA3:
				MM_REG_WAIT(cmd, RDMA3_SOF);
				break;
			case MDP_WROT1:
				MM_REG_WAIT(cmd, WROT1_SOF);
				break;
			case MDP_WROT2:
				MM_REG_WAIT(cmd, WROT2_SOF);
				break;
			case MDP_WROT3:
				MM_REG_WAIT(cmd, WROT3_SOF);
				break;
			default:
				break;
			}
		}
	}
	return 0;
}

static int mdp_path_config_subfrm(struct mdp_cmd *cmd, struct mdp_path *path,
				  u32 count)
{
	struct mdp_path_subfrm subfrm;
	const struct img_config *config = path->config;
	const struct img_mmsys_ctrl *ctrl = &config->ctrls[count];
	const struct img_mux *set;
	struct mdp_comp_ctx *ctx;
	phys_addr_t mmsys = path->mdp_dev->mmsys.reg_base;
	int index, ret;
	u16 subsys_id = path->mdp_dev->mmsys.subsys_id;

	/* Acquire components */
	ret = mdp_path_subfrm_require(&subfrm, path, cmd, count);
	if (ret)
		return ret;

	/* Enable mux settings */
	for (index = 0; index < ctrl->num_sets; index++) {
		set = &ctrl->sets[index];
        pr_info("ROY id:%d, base:0x%llx, reg:0x%llx, val:0x%llx\n",subsys_id,mmsys,set->reg,set->value);
		MM_REG_WRITE_MASK(cmd, subsys_id, mmsys, set->reg, set->value,
				  0xFFFFFFFF);
	}
	/* Config sub-frame information */
	for (index = (config->num_components - 1); index >= 0; index--) {
        if(is_dummy_engine(config->components[index].type))
            continue;

		ctx = &path->comps[index];
		if (is_output_disable(ctx->param, count))
			continue;
		ret = call_op(ctx, config_subfrm, cmd, count);
		if (ret)
			return ret;
	}
	/* Run components */
	ret = mdp_path_subfrm_run(&subfrm, path, cmd);
	if (ret)
		return ret;
	/* Wait components done */
	for (index = 0; index < config->num_components; index++) {
        if(is_dummy_engine(config->components[index].type))
            continue;

		ctx = &path->comps[index];
		if (is_output_disable(ctx->param, count))
			continue;
		ret = call_op(ctx, wait_comp_event, cmd);
		if (ret)
			return ret;
	}
	/* Advance to the next sub-frame */
	for (index = 0; index < config->num_components; index++) {
        if(is_dummy_engine(config->components[index].type))
            continue;

		ctx = &path->comps[index];
		ret = call_op(ctx, advance_subfrm, cmd, count);
		if (ret)
			return ret;
	}
	/* Disable mux settings */
	for (index = 0; index < ctrl->num_sets; index++) {
		set = &ctrl->sets[index];
		MM_REG_WRITE_MASK(cmd, subsys_id, mmsys, set->reg, 0,
				  0xFFFFFFFF);
	}
	return 0;
}

static int mdp_path_ctx_init(struct mdp_dev *mdp, struct mdp_path *path)
{
	const struct img_config *config = path->config;
	int index, ret;

	for (index = 0; index < config->num_components; index++) {
        if(is_dummy_engine(config->components[index].type))
            continue;

		ret = mdp_comp_ctx_init(mdp, &path->comps[index],
					&config->components[index],
					path->param);
		if (ret)
			return ret;
	}

	return 0;
}

static int mdp_path_config(struct mdp_dev *mdp, struct mdp_cmd *cmd,
			   struct mdp_path *path)
{
	const struct img_config *config = path->config;
	struct mdp_comp_ctx *ctx;
	int index, count, ret;

	/* Config path frame */
	/* Reset components */
	for (index = 0; index < config->num_components; index++) {
        if(is_dummy_engine(config->components[index].type))
            continue;
		ctx = &path->comps[index];
		ret = call_op(ctx, init_comp, cmd);
		if (ret)
			return ret;
	}

	/* Config frame mode */
	for (index = 0; index < config->num_components; index++) {
        const struct v4l2_rect *compose = NULL;

        if(is_dummy_engine(config->components[index].type))
            continue;

		compose = path->composes[ctx->param->outputs[0]];

		ctx = &path->comps[index];
		ret = call_op(ctx, config_frame, cmd, compose);
		if (ret)
			return ret;
	}

	/* Config path sub-frames */
	for (count = 0; count < config->num_subfrms; count++) {
		ret = mdp_path_config_subfrm(cmd, path, count);
		if (ret)
			return ret;
	}

	/* Post processing information */
	for (index = 0; index < config->num_components; index++) {
        if(is_dummy_engine(config->components[index].type))
            continue;

		ctx = &path->comps[index];
		ret = call_op(ctx, post_process, cmd);
		if (ret)
			return ret;
	}

	return 0;
}

static void mdp_auto_release_work(struct work_struct *work)
{
	struct mdp_cmdq_cb_param *cb_param;
	struct mdp_dev *mdp;

	cb_param = container_of(work, struct mdp_cmdq_cb_param,
				auto_release_work);
	mdp = cb_param->mdp;

	if (cb_param->comps && cb_param->num_comps) {
/*
		int i;

		for (i = 0; i < cb_param->num_comps; i++)
			mdp_comp_clock_off(&mdp->pdev->dev,
					   &cb_param->comps[i]);
*/
	}

	kfree(cb_param->comps);
	kfree(cb_param);

	atomic_dec(&mdp->job_count);
	wake_up(&mdp->callback_wq);
}

static void mdp_handle_cmdq_callback(struct cmdq_cb_data data)
{
	struct mdp_cmdq_cb_param *cb_param;
	struct mdp_dev *mdp;

	if (!data.data) {
		mdp_err("%s:no callback data\n", __func__);
		return;
	}

	cb_param = (struct mdp_cmdq_cb_param *)data.data;
	mdp = cb_param->mdp;

	if (cb_param->mdp_ctx)
		mdp_m2m_job_finish(cb_param->mdp_ctx);
#ifdef MDP_DEBUG
	if (data.sta == CMDQ_CB_ERROR) {
		struct mdp_func_struct *p_func = mdp_get_func();

		p_func->mdp_dump_mmsys_config();
		mdp_dump_info(~0, 1);
	}
#endif

	if (cb_param->user_cmdq_cb) {
		struct cmdq_cb_data user_cb_data;

		user_cb_data.sta = data.sta;
		user_cb_data.data = cb_param->user_cb_data;
		cb_param->user_cmdq_cb(user_cb_data);
	}

	cmdq_pkt_destroy(cb_param->pkt);
	INIT_WORK(&cb_param->auto_release_work, mdp_auto_release_work);
	queue_work(mdp->clock_wq, &cb_param->auto_release_work);
}

int mdp_cmdq_send(struct mdp_dev *mdp, struct mdp_cmdq_param *param)
{
	struct mdp_cmd cmd;
	struct mdp_path path;
	int i, ret;

	if (atomic_read(&mdp->suspended))
		return -ECANCELED;

	atomic_inc(&mdp->job_count);
pr_info("ROY mdp_cmdq_send: mbox_flush\n");
    mbox_flush(mdp->cmdq_clt->chan, 2000);
	cmd.pkt = cmdq_pkt_create(mdp->cmdq_clt, SZ_16K);
	if (IS_ERR(cmd.pkt)) {
		atomic_dec(&mdp->job_count);
		wake_up(&mdp->callback_wq);
		return PTR_ERR(cmd.pkt);
	}
pr_info("ROY mdp_cmdq_send 2\n");
	cmd.event = &mdp->event[0];

	path.mdp_dev = mdp;
	path.config = param->config;
	path.param = param->param;
	for (i = 0; i < param->param->num_outputs; i++) {
		path.bounds[i].left = 0;
		path.bounds[i].top = 0;
		path.bounds[i].width =
			param->param->outputs[i].buffer.format.width;
		path.bounds[i].height =
			param->param->outputs[i].buffer.format.height;
		path.composes[i] = param->composes[i] ?
			param->composes[i] : &path.bounds[i];
	}

	ret = mdp_path_ctx_init(mdp, &path);
	if (ret) {
		pr_info("%s mdp_path_ctx_init error\n", __func__);
	}

pr_info("ROY mdp_cmdq_send 3\n");
    // TODO: engine conflict dispatch
	pm_runtime_get_sync(&mdp->pdev->dev);
	mdp_comp_clock_on(&mdp->pdev->dev, &mdp->mm_mutex);
	mdp_comp_clock_on(&mdp->pdev->dev, &mdp->vpp_mutex);

pr_info("ROY mdp_cmdq_send 4, (%d)\n", param->config->num_components);

	for (i = 0; i < param->config->num_components; i++) {
        if(is_dummy_engine(path.config->components[i].type))
            continue;

		mdp_comp_clock_on(&mdp->pdev->dev, path.comps[i].comp);
    }

	ret = mdp_path_config(mdp, &cmd, &path);
	if (ret) {
		atomic_dec(&mdp->job_count);
		wake_up(&mdp->callback_wq);
		return ret;
	}

    cmdq_pkt_finalize(cmd.pkt);
pr_info("ROY mdp_cmdq_send 5, wait(%d)\n", param->wait);

	if (param->wait) {
		ret = cmdq_pkt_flush_async(cmd.pkt, NULL, cmd.pkt);
#ifdef MDP_DEBUG
        if (ret) {
                    struct mdp_func_struct *p_func = mdp_get_func();

                    p_func->mdp_dump_mmsys_config();
                    mdp_dump_info(~0, 1);
                }
#endif

		if (!ret) { /* error handle in mdp_m2m_worker */
			if (param->mdp_ctx)
				mdp_m2m_job_finish(param->mdp_ctx);
		}
		//cmdq_pkt_destroy(cmd.pkt);

		atomic_dec(&mdp->job_count);
		wake_up(&mdp->callback_wq);
	} else {
		struct mdp_cmdq_cb_param *cb_param;
		struct mdp_comp *comps;

		cb_param = kzalloc(sizeof(*cb_param), GFP_KERNEL);
		if (!cb_param)
			return -ENOMEM;
		comps = kcalloc(param->config->num_components, sizeof(*comps),
				GFP_KERNEL);
		if (!comps) {
			kfree(cb_param);
			mdp_err("%s:comps alloc fail!\n", __func__);
			return -ENOMEM;
		}

		for (i = 0; i < param->config->num_components; i++) {
            if(is_dummy_engine(param->config->components[i].type))
                continue;

			memcpy(&comps[i], path.comps[i].comp,
			       sizeof(struct mdp_comp));
        }
		cb_param->mdp = mdp;
		cb_param->user_cmdq_cb = param->cmdq_cb;
		cb_param->user_cb_data = param->cb_data;
		cb_param->pkt = cmd.pkt;
		cb_param->comps = comps;
		cb_param->num_comps = param->config->num_components;
		cb_param->mdp_ctx = param->mdp_ctx;

		ret = cmdq_pkt_flush_async(cmd.pkt,
					   mdp_handle_cmdq_callback,
					   (void *)cb_param);
		if (ret) {
			mdp_err("%s:cmdq_pkt_flush_async fail!\n", __func__);
			kfree(cb_param);
			kfree(comps);
		}
	}
	return ret;
}

int mdp_cmdq_sendtask(struct platform_device *pdev, struct img_config *config,
		      struct img_ipi_frameparam *param,
		      struct v4l2_rect *compose, unsigned int wait,
		      void (*cmdq_cb)(struct cmdq_cb_data data), void *cb_data)
{
	struct mdp_dev *mdp = platform_get_drvdata(pdev);
	struct mdp_cmdq_param task = {
		.config = config,
		.param = param,
		.composes[0] = compose,
		.wait = wait,
		.cmdq_cb = cmdq_cb,
		.cb_data = cb_data,
	};

	return mdp_cmdq_send(mdp, &task);
}
EXPORT_SYMBOL_GPL(mdp_cmdq_sendtask);

