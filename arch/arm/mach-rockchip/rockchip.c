/*
 * Device Tree support for Rockchip SoCs
 *
 * Copyright (c) 2013 MundoReader S.L.
 * Author: Heiko Stuebner <heiko@sntech.de>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/of_platform.h>
#include <linux/irqchip.h>
#include <asm/mach/arch.h>
#include <asm/mach/map.h>
#include <asm/tlbflush.h>
#include <asm/cacheflush.h>
#include <asm/hardware/cache-l2x0.h>
#include <linux/platform_data/memory.h>
#include "core.h"

static void __init rockchip_dt_init(void)
{
	l2x0_of_init(0, ~0UL);
	of_platform_populate(NULL, of_default_bus_match_table, NULL, NULL);
	platform_device_register_simple("cpufreq-cpu0", 0, NULL, 0);
}

static struct map_desc rk3288_sram_desc[] __initdata = {
	#if 1
	{
	.virtual = (unsigned long)RK3288_SRAM_BASE, 
	.pfn = __phys_to_pfn(RK3288_SRAM_PHYS), 
	.length = RK3288_SRAM_SIZE,
	.type = MT_MEMORY_RWX_NONCACHED, 
	}
	#else
	{
	.virtual = (unsigned long)0xFEDA0000, 
	.pfn = __phys_to_pfn(RK3288_SRAM_PHYS), 
	.length = SZ_64K, 
	.type = MT_DEVICE, 
	}
	#endif
};

static __init void rk3288_io_init(void)
{
	//printk("rk3288_io_init entry\n");
	iotable_init(rk3288_sram_desc, ARRAY_SIZE(rk3288_sram_desc));
	//printk("rk3288_io_init exit\n");
	debug_ll_io_init();
}


static const char * const rockchip_board_dt_compat[] = {
	"rockchip,rk2928",
	"rockchip,rk3066a",
	"rockchip,rk3066b",
	"rockchip,rk3188",
	"rockchip,rk3288",
	NULL,
};

DT_MACHINE_START(ROCKCHIP_DT, "Rockchip Cortex-A9 (Device Tree)")
	.init_machine	= rockchip_dt_init,
	.map_io		= rk3288_io_init,
	.dt_compat	= rockchip_board_dt_compat,
MACHINE_END
