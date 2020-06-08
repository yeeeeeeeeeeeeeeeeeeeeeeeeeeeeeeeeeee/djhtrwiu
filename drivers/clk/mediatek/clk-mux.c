// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Owen Chen <owen.chen@mediatek.com>
 */

#include <linux/clk.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/slab.h>
#include <linux/mfd/syscon.h>

#include "clk-mtk.h"
#include "clk-mux.h"

struct mtk_clk_mux {
	struct clk_hw hw;
	struct regmap *regmap;
	const struct mtk_mux *data;
	struct notifier_block nb;
	u8 step_parent_idx;
	u8 main_parent_idx;
	spinlock_t *lock;
};

static inline struct mtk_clk_mux *to_mtk_clk_mux(struct clk_hw *hw)
{
	return container_of(hw, struct mtk_clk_mux, hw);
}

static bool is_simple_type(struct mtk_clk_mux *mux)
{
	return (mux->data->set_ofs == OFS_INVALID);
}

static u8 get_parent(struct mtk_clk_mux *mux)
{
	u32 val, mask = GENMASK(mux->data->mux_width - 1, 0);

	regmap_read(mux->regmap, mux->data->mux_ofs, &val);
	return (val >> mux->data->mux_shift) & mask;
}

static void set_parent(struct mtk_clk_mux *mux, u8 index)
{
	u32 val, orig, mask = GENMASK(mux->data->mux_width - 1, 0);

	pr_info("clk: %s set_parent %u\n", clk_hw_get_name(&mux->hw), index);

	if (is_simple_type(mux)) {
		regmap_update_bits(mux->regmap, mux->data->mux_ofs,
				   mask << mux->data->mux_shift,
				   index << mux->data->mux_shift);
	} else {
		regmap_read(mux->regmap, mux->data->mux_ofs, &orig);
		val = (orig & ~(mask << mux->data->mux_shift))
				| (index << mux->data->mux_shift);

		if (val != orig) {
			regmap_write(mux->regmap, mux->data->clr_ofs,
					mask << mux->data->mux_shift);
			regmap_write(mux->regmap, mux->data->set_ofs,
					index << mux->data->mux_shift);

			if (mux->data->upd_shift >=0)
				regmap_write(mux->regmap, mux->data->upd_ofs,
						BIT(mux->data->upd_shift));
		}
	}
}

static int mtk_clk_mux_enable(struct clk_hw *hw)
{
	struct mtk_clk_mux *mux = to_mtk_clk_mux(hw);
	u32 mask;

	if (is_simple_type(mux)) {
		mask = BIT(mux->data->gate_shift);
		return regmap_update_bits(mux->regmap, mux->data->mux_ofs,
					  mask, ~mask);
	} else	{
		return regmap_write(mux->regmap, mux->data->clr_ofs,
				    BIT(mux->data->gate_shift));
	}
}

static void mtk_clk_mux_disable(struct clk_hw *hw)
{
	struct mtk_clk_mux *mux = to_mtk_clk_mux(hw);
	u32 mask;

	if (is_simple_type(mux)) {
		mask = BIT(mux->data->gate_shift);
		regmap_update_bits(mux->regmap, mux->data->mux_ofs, mask, mask);
	} else {
		regmap_write(mux->regmap, mux->data->set_ofs,
			     BIT(mux->data->gate_shift));
	}
}

static int mtk_clk_mux_is_enabled(struct clk_hw *hw)
{
	struct mtk_clk_mux *mux = to_mtk_clk_mux(hw);
	u32 val;

	regmap_read(mux->regmap, mux->data->mux_ofs, &val);

	return (val & BIT(mux->data->gate_shift)) == 0;
}

static u8 mtk_clk_mux_get_parent(struct clk_hw *hw)
{
	return get_parent(to_mtk_clk_mux(hw));
}

static int mtk_clk_mux_set_parent_lock(struct clk_hw *hw, u8 index)
{
	struct mtk_clk_mux *mux = to_mtk_clk_mux(hw);
	unsigned long flags = 0;

	pr_info("clk: %s set_parent_lock %u\n", clk_hw_get_name(hw), index);

	if (mux->lock)
		spin_lock_irqsave(mux->lock, flags);
	else
		__acquire(mux->lock);

	set_parent(mux, index);

	if (mux->lock)
		spin_unlock_irqrestore(mux->lock, flags);
	else
		__release(mux->lock);

	return 0;
}

static int mtk_clk_mux_notifier_cb(struct notifier_block *nb,
				   unsigned long event, void *data)
{
	struct mtk_clk_mux *mux = container_of(nb, struct mtk_clk_mux, nb);
	struct clk_notifier_data *cnd = (struct clk_notifier_data *)data;

	pr_info("clk: %s noti: %lu %lu --> %lu\n", clk_hw_get_name(&mux->hw), event,
			cnd->old_rate, cnd->new_rate);

	if (event == PRE_RATE_CHANGE && cnd->parent &&
	    __clk_get_hw(cnd->parent) == clk_hw_get_parent_by_index(&mux->hw, mux->main_parent_idx))
			set_parent(mux, mux->data->step_parent);
	else if (event == POST_RATE_CHANGE && cnd->parent &&
	         __clk_get_hw(cnd->parent) == clk_hw_get_parent_by_index(&mux->hw, mux->main_parent_idx))
			set_parent(mux, mux->main_parent_idx);

	return NOTIFY_OK;
}

static const struct clk_ops mtk_mux_ops = {
	.get_parent = mtk_clk_mux_get_parent,
	.set_parent = mtk_clk_mux_set_parent_lock,
};

static const struct clk_ops mtk_mux_gate_ops = {
	.enable = mtk_clk_mux_enable,
	.disable = mtk_clk_mux_disable,
	.is_enabled = mtk_clk_mux_is_enabled,
	.get_parent = mtk_clk_mux_get_parent,
	.set_parent = mtk_clk_mux_set_parent_lock,
};

struct clk *mtk_clk_register_mux(const struct mtk_mux *mux,
				 struct regmap *regmap,
				 spinlock_t *lock)
{
	struct mtk_clk_mux *clk_mux;
	struct clk_init_data init;
	struct clk *clk;

	clk_mux = kzalloc(sizeof(*clk_mux), GFP_KERNEL);
	if (!clk_mux)
		return ERR_PTR(-ENOMEM);

	init.name = mux->name;
	init.flags = mux->flags | CLK_SET_RATE_PARENT;
	init.parent_names = mux->parent_names;
	init.num_parents = mux->num_parents;

	if (mux->gate_shift >= 0)
		init.ops = &mtk_mux_gate_ops;
	else
		init.ops = &mtk_mux_ops;

	clk_mux->regmap = regmap;
	clk_mux->data = mux;
	clk_mux->lock = lock;
	clk_mux->hw.init = &init;

	clk = clk_register(NULL, &clk_mux->hw);
	if (IS_ERR(clk)) {
		kfree(clk_mux);
		return clk;
	}

	if (mux->step_parent >= 0) {
		u8 main_parent = get_parent(clk_mux);
		u8 step_parent = mux->step_parent;

		if (main_parent == step_parent ||
		    step_parent >= mux->num_parents ||
		    main_parent >= mux->num_parents) {
			pr_err("clk: failed to register step-mux clock %s\n",
				mux->name);
			return ERR_PTR(-EINVAL);
		}

		clk_mux->step_parent_idx = step_parent;
		clk_mux->main_parent_idx = main_parent;

		clk_mux->nb.notifier_call = mtk_clk_mux_notifier_cb;
		clk_notifier_register(clk, &clk_mux->nb);

		pr_info("clk: step_rate %s: step-parent=%d main-parent=%d\n",
				mux->name, step_parent, main_parent);
	}

	return clk;
}

int mtk_clk_register_muxes(const struct mtk_mux *muxes,
			   int num, struct device_node *node,
			   spinlock_t *lock,
			   struct clk_onecell_data *clk_data)
{
	struct regmap *regmap;
	struct clk *clk;
	int i;

	regmap = syscon_node_to_regmap(node);
	if (IS_ERR(regmap)) {
		pr_err("Cannot find regmap for %pOF: %ld\n", node,
		       PTR_ERR(regmap));
		return PTR_ERR(regmap);
	}

	for (i = 0; i < num; i++) {
		const struct mtk_mux *mux = &muxes[i];

		if (IS_ERR_OR_NULL(clk_data->clks[mux->id])) {
			clk = mtk_clk_register_mux(mux, regmap, lock);

			if (IS_ERR(clk)) {
				pr_err("Failed to register clk %s: %ld\n",
				       mux->name, PTR_ERR(clk));
				continue;
			}

			clk_data->clks[mux->id] = clk;
		}
	}

	return 0;
}
