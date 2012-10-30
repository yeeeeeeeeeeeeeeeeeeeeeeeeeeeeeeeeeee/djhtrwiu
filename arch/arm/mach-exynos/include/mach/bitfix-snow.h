/*
 * Bit error fixing across suspend-to-ram for Snow board.
 *
 * Copyright (C) 2012 Google, Inc.
 *
 * This software is licensed under the terms of the GNU General Public
 * License version 2, as published by the Free Software Foundation, and
 * may be copied, distributed, and modified under those terms.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef _MACH_EXYNOS_BITFIX_SNOW_H
#define _MACH_EXYNOS_BITFIX_SNOW_H

/**
 * Reserve memory for bitfix code.
 *
 * This should be called from the platform "reserve" code since bitfixing
 * needs very particular physical addresses to work correctly.
 */
void bitfix_reserve(void);

bool bitfix_in_region(void* virt, unsigned long len);

void bitfix_process_page(phys_addr_t page_addr);
void bitfix_recover_chunk(phys_addr_t failed_addr);
void bitfix_prepare(void);


#endif /* _MACH_EXYNOS_BITFIX_SNOW_H */