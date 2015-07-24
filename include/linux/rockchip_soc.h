/*
 * Rockchip SoC specific functions
 *
 * Author: Francisco Rojo <frojo@google.com>
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef _LINUX_ROCKCHIP_SOC_H
#define _LINUX_ROCKCHIP_SOC_H

#include <linux/cpuquiet.h>

#ifdef CONFIG_CPU_QUIET
int cpuquiet_init(struct cpuquiet_platform_info *plat_info);
#else
static inline int cpuquiet_init(struct cpuquiet_platform_info *plat_info)
{
	return -EINVAL;
}
#endif /* CONFIG_CPU_QUIET */

#endif /* _LINUX_ROCKCHIP_SOC_H */
