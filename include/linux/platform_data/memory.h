#ifndef __MACH_MEMORY_H
#define __MACH_MEMORY_H

#include <linux/io.h>

#define RK3288_SRAM_PHYS		0xff700000
#define RK3288_SRAM_SIZE		SZ_128K
#define RK3288_SRAM_BASE		IOMEM(0xf0200000)

/*
 * SRAM memory whereabouts
 */
#define SRAM_CODE_OFFSET	(RK3288_SRAM_BASE)
#define SRAM_CODE_END		(RK3288_SRAM_BASE + 0x2FFF)
#define SRAM_DATA_OFFSET	(RK3288_SRAM_BASE + 0x3000)
#define SRAM_DATA_END		(RK3288_SRAM_BASE + 0x4000 - 64)

#endif
