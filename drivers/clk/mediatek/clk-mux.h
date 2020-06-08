/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2018 MediaTek Inc.
 * Author: Owen Chen <owen.chen@mediatek.com>
 */

#ifndef __DRV_CLK_MTK_MUX_H
#define __DRV_CLK_MTK_MUX_H

#include <linux/clk-provider.h>

#define OFS_INVALID	(0xffffffffUL)

struct mtk_mux {
	int id;
	const char *name;
	const char * const *parent_names;
	unsigned int flags;
	unsigned int mtk_flags;

	u32 mux_ofs;
	u32 set_ofs;
	u32 clr_ofs;
	u32 upd_ofs;

	u8 mux_shift;
	u8 mux_width;
	s8 gate_shift;
	s8 upd_shift;
	s8 step_parent;

	signed char num_parents;
};

#define MUX_GATE2(_id, _name, _parents, _mux_ofs,			\
		  _mux_set_ofs, _mux_clr_ofs, _shift, _width,		\
		  _gate, _upd_ofs, _upd, _step, _flags) {		\
		.id = _id,						\
		.name = _name,						\
		.mux_ofs = _mux_ofs,					\
		.set_ofs = _mux_set_ofs,				\
		.clr_ofs = _mux_clr_ofs,				\
		.upd_ofs = _upd_ofs,					\
		.mux_shift = _shift,					\
		.mux_width = _width,					\
		.gate_shift = _gate,					\
		.upd_shift = _upd,					\
		.parent_names = _parents,				\
		.num_parents = ARRAY_SIZE(_parents),			\
		.step_parent = _step,					\
		.flags = _flags,					\
	}

#define MUX_GATE_CLR_SET_UPD_FLAGS(_id, _name, _parents, _mux_ofs,	\
			_mux_set_ofs, _mux_clr_ofs, _shift, _width,	\
			_gate, _upd_ofs, _upd, _flags)			\
		MUX_GATE2(_id, _name, _parents, _mux_ofs,	\
			_mux_set_ofs, _mux_clr_ofs, _shift, _width,	\
			_gate, _upd_ofs, _upd, -1, _flags)

#define MUX_GATE_CLR_SET_UPD(_id, _name, _parents, _mux_ofs,		\
			_mux_set_ofs, _mux_clr_ofs, _shift, _width,	\
			_gate, _upd_ofs, _upd)				\
		MUX_GATE2(_id, _name, _parents, _mux_ofs,	\
			_mux_set_ofs, _mux_clr_ofs, _shift, _width,	\
			_gate, _upd_ofs, _upd, -1, CLK_SET_RATE_PARENT)

#define MUX_SIMPLE(_id, _name, _parents, _reg, _shift, _width)		\
		MUX_GATE2(_id, _name, _parents, _reg,			\
			  OFS_INVALID, OFS_INVALID, _shift, _width,	\
			  -1, OFS_INVALID, -1, -1, CLK_SET_RATE_PARENT)

#define MUX_SIMPLE_STEP(_id, _name, _parents, _step,			\
			_reg, _shift, _width)				\
		MUX_GATE2(_id, _name, _parents, _reg,			\
			  OFS_INVALID, OFS_INVALID, _shift, _width,	\
			  -1, OFS_INVALID, -1, _step, CLK_SET_RATE_PARENT)

struct clk *mtk_clk_register_mux(const struct mtk_mux *mux,
				 struct regmap *regmap,
				 spinlock_t *lock);

int mtk_clk_register_muxes(const struct mtk_mux *muxes,
			   int num, struct device_node *node,
			   spinlock_t *lock,
			   struct clk_onecell_data *clk_data);

#endif /* __DRV_CLK_MTK_MUX_H */
