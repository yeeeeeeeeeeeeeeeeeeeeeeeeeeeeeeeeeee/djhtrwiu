// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2024 MediaTek Inc.
 */

#include <drm/drm_print.h>
#include <linux/debugfs.h>
#include <linux/fs.h>
#include <linux/of_address.h>
#include <linux/of_device.h>
#include <linux/uaccess.h>
#include <linux/mm_types.h>

#include <video/videomode.h>
#include "mtk_ddp_comp.h"
#include "mtk_drm_debug.h"
#include "mtk_crtc.h"
#include "mtk_disp_drv.h"

#define BUF_SIZE 4096
#define MAX_BUF 50
#define MTK_LUT_SIZE 512

u32 force_gamma_en;
struct drm_color_lut *force_lut_data;

struct drm_color_lut gamma_lut[MTK_LUT_SIZE] = {
	{.red = 0x0000, .green = 0x0000, .blue = 0x0000},
	{.red = 0x0080, .green = 0x0000, .blue = 0x0000},
	{.red = 0x0101, .green = 0x0000, .blue = 0x0000},
	{.red = 0x0181, .green = 0x0080, .blue = 0x0000},
	{.red = 0x0202, .green = 0x0101, .blue = 0x0000},
	{.red = 0x0282, .green = 0x0181, .blue = 0x0000},
	{.red = 0x0303, .green = 0x0202, .blue = 0x0000},
	{.red = 0x0383, .green = 0x0282, .blue = 0x0080},
	{.red = 0x0404, .green = 0x0303, .blue = 0x0101},
	{.red = 0x0484, .green = 0x0383, .blue = 0x0101},
	{.red = 0x0505, .green = 0x0404, .blue = 0x0101},
	{.red = 0x0585, .green = 0x0484, .blue = 0x0181},
	{.red = 0x0606, .green = 0x0505, .blue = 0x0202},
	{.red = 0x0686, .green = 0x0585, .blue = 0x0202},
	{.red = 0x0707, .green = 0x0606, .blue = 0x0202},
	{.red = 0x0808, .green = 0x0686, .blue = 0x0282},
	{.red = 0x0909, .green = 0x0707, .blue = 0x0303},
	{.red = 0x0989, .green = 0x0808, .blue = 0x0303},
	{.red = 0x0A0A, .green = 0x0909, .blue = 0x0303},
	{.red = 0x0A8A, .green = 0x0989, .blue = 0x0383},
	{.red = 0x0B0B, .green = 0x0A0A, .blue = 0x0404},
	{.red = 0x0B8B, .green = 0x0A8A, .blue = 0x0404},
	{.red = 0x0C0C, .green = 0x0B0B, .blue = 0x0404},
	{.red = 0x0C8C, .green = 0x0B8B, .blue = 0x0484},
	{.red = 0x0D0D, .green = 0x0C0C, .blue = 0x0505},
	{.red = 0x0D8D, .green = 0x0C8C, .blue = 0x0585},
	{.red = 0x0E0E, .green = 0x0D0D, .blue = 0x0606},
	{.red = 0x0E8E, .green = 0x0D8D, .blue = 0x0606},
	{.red = 0x0F0F, .green = 0x0E0E, .blue = 0x0606},
	{.red = 0x0F8F, .green = 0x0E8E, .blue = 0x0686},
	{.red = 0x1010, .green = 0x0F0F, .blue = 0x0707},
	{.red = 0x1111, .green = 0x0F8F, .blue = 0x0808},
	{.red = 0x1212, .green = 0x1010, .blue = 0x0909},
	{.red = 0x1292, .green = 0x1111, .blue = 0x0909},
	{.red = 0x1313, .green = 0x1212, .blue = 0x0909},
	{.red = 0x1393, .green = 0x1292, .blue = 0x0989},
	{.red = 0x1414, .green = 0x1313, .blue = 0x0A0A},
	{.red = 0x1414, .green = 0x1393, .blue = 0x0A8A},
	{.red = 0x1414, .green = 0x1414, .blue = 0x0B0B},
	{.red = 0x1494, .green = 0x1414, .blue = 0x0B0B},
	{.red = 0x1515, .green = 0x1414, .blue = 0x0B0B},
	{.red = 0x1595, .green = 0x1414, .blue = 0x0B8B},
	{.red = 0x1616, .green = 0x1414, .blue = 0x0C0C},
	{.red = 0x1696, .green = 0x1494, .blue = 0x0C8C},
	{.red = 0x1717, .green = 0x1515, .blue = 0x0D0D},
	{.red = 0x1797, .green = 0x1595, .blue = 0x0D0D},
	{.red = 0x1818, .green = 0x1616, .blue = 0x0D0D},
	{.red = 0x1898, .green = 0x1696, .blue = 0x0D8D},
	{.red = 0x1919, .green = 0x1717, .blue = 0x0E0E},
	{.red = 0x1999, .green = 0x1797, .blue = 0x0E8E},
	{.red = 0x1A1A, .green = 0x1818, .blue = 0x0F0F},
	{.red = 0x1A9A, .green = 0x1898, .blue = 0x0F8F},
	{.red = 0x1B1B, .green = 0x1919, .blue = 0x1010},
	{.red = 0x1B9B, .green = 0x1999, .blue = 0x1010},
	{.red = 0x1C1C, .green = 0x1A1A, .blue = 0x1010},
	{.red = 0x1C9C, .green = 0x1A9A, .blue = 0x1111},
	{.red = 0x1D1D, .green = 0x1B1B, .blue = 0x1212},
	{.red = 0x1D9D, .green = 0x1B9B, .blue = 0x1292},
	{.red = 0x1E1E, .green = 0x1C1C, .blue = 0x1313},
	{.red = 0x1E9E, .green = 0x1C9C, .blue = 0x1313},
	{.red = 0x1F1F, .green = 0x1D1D, .blue = 0x1313},
	{.red = 0x1F9F, .green = 0x1D9D, .blue = 0x1393},
	{.red = 0x2020, .green = 0x1E1E, .blue = 0x1414},
	{.red = 0x20A0, .green = 0x1E9E, .blue = 0x1414},
	{.red = 0x2121, .green = 0x1F1F, .blue = 0x1414},
	{.red = 0x21A1, .green = 0x1F9F, .blue = 0x1494},
	{.red = 0x2222, .green = 0x2020, .blue = 0x1515},
	{.red = 0x22A2, .green = 0x20A0, .blue = 0x1595},
	{.red = 0x2323, .green = 0x2121, .blue = 0x1616},
	{.red = 0x23A3, .green = 0x21A1, .blue = 0x1616},
	{.red = 0x2424, .green = 0x2222, .blue = 0x1616},
	{.red = 0x24A4, .green = 0x22A2, .blue = 0x1696},
	{.red = 0x2525, .green = 0x2323, .blue = 0x1717},
	{.red = 0x25A5, .green = 0x23A3, .blue = 0x1797},
	{.red = 0x2626, .green = 0x2424, .blue = 0x1818},
	{.red = 0x26A6, .green = 0x24A4, .blue = 0x1898},
	{.red = 0x2727, .green = 0x2525, .blue = 0x1919},
	{.red = 0x27A7, .green = 0x25A5, .blue = 0x1999},
	{.red = 0x2828, .green = 0x2626, .blue = 0x1A1A},
	{.red = 0x28A8, .green = 0x26A6, .blue = 0x1A1A},
	{.red = 0x2929, .green = 0x2727, .blue = 0x1A1A},
	{.red = 0x29A9, .green = 0x27A7, .blue = 0x1A9A},
	{.red = 0x2A2A, .green = 0x2828, .blue = 0x1B1B},
	{.red = 0x2AAA, .green = 0x28A8, .blue = 0x1B9B},
	{.red = 0x2B2B, .green = 0x2929, .blue = 0x1C1C},
	{.red = 0x2BAB, .green = 0x29A9, .blue = 0x1C9C},
	{.red = 0x2C2C, .green = 0x2A2A, .blue = 0x1D1D},
	{.red = 0x2CAC, .green = 0x2AAA, .blue = 0x1D9D},
	{.red = 0x2D2D, .green = 0x2B2B, .blue = 0x1E1E},
	{.red = 0x2DAD, .green = 0x2BAB, .blue = 0x1E1E},
	{.red = 0x2E2E, .green = 0x2C2C, .blue = 0x1E1E},
	{.red = 0x2EAE, .green = 0x2CAC, .blue = 0x1E9E},
	{.red = 0x2F2F, .green = 0x2D2D, .blue = 0x1F1F},
	{.red = 0x2FAF, .green = 0x2DAD, .blue = 0x1F9F},
	{.red = 0x3030, .green = 0x2E2E, .blue = 0x2020},
	{.red = 0x3131, .green = 0x2EAE, .blue = 0x20A0},
	{.red = 0x3232, .green = 0x2F2F, .blue = 0x2121},
	{.red = 0x32B2, .green = 0x2FAF, .blue = 0x21A1},
	{.red = 0x3333, .green = 0x3030, .blue = 0x2222},
	{.red = 0x33B3, .green = 0x3131, .blue = 0x22A2},
	{.red = 0x3434, .green = 0x3232, .blue = 0x2323},
	{.red = 0x34B4, .green = 0x32B2, .blue = 0x2323},
	{.red = 0x3535, .green = 0x3333, .blue = 0x2323},
	{.red = 0x35B5, .green = 0x33B3, .blue = 0x2323},
	{.red = 0x3636, .green = 0x3434, .blue = 0x2323},
	{.red = 0x36B6, .green = 0x34B4, .blue = 0x23A3},
	{.red = 0x3737, .green = 0x3535, .blue = 0x2424},
	{.red = 0x37B7, .green = 0x35B5, .blue = 0x24A4},
	{.red = 0x3838, .green = 0x3636, .blue = 0x2525},
	{.red = 0x38B8, .green = 0x36B6, .blue = 0x25A5},
	{.red = 0x3939, .green = 0x3737, .blue = 0x2626},
	{.red = 0x3A3A, .green = 0x37B7, .blue = 0x26A6},
	{.red = 0x3B3B, .green = 0x3838, .blue = 0x2727},
	{.red = 0x3BBB, .green = 0x38B8, .blue = 0x27A7},
	{.red = 0x3C3C, .green = 0x3939, .blue = 0x2828},
	{.red = 0x3CBC, .green = 0x3A3A, .blue = 0x28A8},
	{.red = 0x3D3D, .green = 0x3B3B, .blue = 0x2929},
	{.red = 0x3DBD, .green = 0x3BBB, .blue = 0x29A9},
	{.red = 0x3E3E, .green = 0x3C3C, .blue = 0x2A2A},
	{.red = 0x3EBE, .green = 0x3CBC, .blue = 0x2A2A},
	{.red = 0x3F3F, .green = 0x3D3D, .blue = 0x2A2A},
	{.red = 0x3FBF, .green = 0x3DBD, .blue = 0x2AAA},
	{.red = 0x4040, .green = 0x3E3E, .blue = 0x2B2B},
	{.red = 0x40C0, .green = 0x3EBE, .blue = 0x2BAB},
	{.red = 0x4141, .green = 0x3F3F, .blue = 0x2C2C},
	{.red = 0x41C1, .green = 0x3FBF, .blue = 0x2CAC},
	{.red = 0x4242, .green = 0x4040, .blue = 0x2D2D},
	{.red = 0x4343, .green = 0x40C0, .blue = 0x2DAD},
	{.red = 0x4444, .green = 0x4141, .blue = 0x2E2E},
	{.red = 0x44C4, .green = 0x41C1, .blue = 0x2EAE},
	{.red = 0x4545, .green = 0x4242, .blue = 0x2F2F},
	{.red = 0x45C5, .green = 0x4343, .blue = 0x2FAF},
	{.red = 0x4646, .green = 0x4444, .blue = 0x3030},
	{.red = 0x46C6, .green = 0x44C4, .blue = 0x3131},
	{.red = 0x4747, .green = 0x4545, .blue = 0x3232},
	{.red = 0x47C7, .green = 0x45C5, .blue = 0x32B2},
	{.red = 0x4848, .green = 0x4646, .blue = 0x3333},
	{.red = 0x48C8, .green = 0x46C6, .blue = 0x3333},
	{.red = 0x4949, .green = 0x4747, .blue = 0x3333},
	{.red = 0x49C9, .green = 0x47C7, .blue = 0x33B3},
	{.red = 0x4A4A, .green = 0x4848, .blue = 0x3434},
	{.red = 0x4ACA, .green = 0x48C8, .blue = 0x34B4},
	{.red = 0x4B4B, .green = 0x4949, .blue = 0x3535},
	{.red = 0x4BCB, .green = 0x49C9, .blue = 0x35B5},
	{.red = 0x4C4C, .green = 0x4A4A, .blue = 0x3636},
	{.red = 0x4CCC, .green = 0x4ACA, .blue = 0x36B6},
	{.red = 0x4D4D, .green = 0x4B4B, .blue = 0x3737},
	{.red = 0x4DCD, .green = 0x4BCB, .blue = 0x37B7},
	{.red = 0x4E4E, .green = 0x4C4C, .blue = 0x3838},
	{.red = 0x4ECE, .green = 0x4CCC, .blue = 0x38B8},
	{.red = 0x4F4F, .green = 0x4D4D, .blue = 0x3939},
	{.red = 0x4FCF, .green = 0x4DCD, .blue = 0x3A3A},
	{.red = 0x5050, .green = 0x4E4E, .blue = 0x3B3B},
	{.red = 0x50D0, .green = 0x4ECE, .blue = 0x3BBB},
	{.red = 0x5151, .green = 0x4F4F, .blue = 0x3C3C},
	{.red = 0x51D1, .green = 0x4FCF, .blue = 0x3CBC},
	{.red = 0x5252, .green = 0x5050, .blue = 0x3D3D},
	{.red = 0x52D2, .green = 0x50D0, .blue = 0x3DBD},
	{.red = 0x5353, .green = 0x5151, .blue = 0x3E3E},
	{.red = 0x53D3, .green = 0x51D1, .blue = 0x3EBE},
	{.red = 0x5454, .green = 0x5252, .blue = 0x3F3F},
	{.red = 0x5454, .green = 0x52D2, .blue = 0x3FBF},
	{.red = 0x5454, .green = 0x5353, .blue = 0x4040},
	{.red = 0x54D4, .green = 0x53D3, .blue = 0x40C0},
	{.red = 0x5555, .green = 0x5454, .blue = 0x4141},
	{.red = 0x55D5, .green = 0x5454, .blue = 0x4141},
	{.red = 0x5656, .green = 0x5454, .blue = 0x4141},
	{.red = 0x56D6, .green = 0x54D4, .blue = 0x41C1},
	{.red = 0x5757, .green = 0x5555, .blue = 0x4242},
	{.red = 0x57D7, .green = 0x55D5, .blue = 0x4343},
	{.red = 0x5858, .green = 0x5656, .blue = 0x4444},
	{.red = 0x58D8, .green = 0x56D6, .blue = 0x44C4},
	{.red = 0x5959, .green = 0x5757, .blue = 0x4545},
	{.red = 0x59D9, .green = 0x57D7, .blue = 0x45C5},
	{.red = 0x5A5A, .green = 0x5858, .blue = 0x4646},
	{.red = 0x5ADA, .green = 0x58D8, .blue = 0x46C6},
	{.red = 0x5B5B, .green = 0x5959, .blue = 0x4747},
	{.red = 0x5BDB, .green = 0x59D9, .blue = 0x47C7},
	{.red = 0x5C5C, .green = 0x5A5A, .blue = 0x4848},
	{.red = 0x5CDC, .green = 0x5ADA, .blue = 0x48C8},
	{.red = 0x5D5D, .green = 0x5B5B, .blue = 0x4949},
	{.red = 0x5DDD, .green = 0x5BDB, .blue = 0x49C9},
	{.red = 0x5E5E, .green = 0x5C5C, .blue = 0x4A4A},
	{.red = 0x5EDE, .green = 0x5CDC, .blue = 0x4ACA},
	{.red = 0x5F5F, .green = 0x5D5D, .blue = 0x4B4B},
	{.red = 0x5FDF, .green = 0x5DDD, .blue = 0x4BCB},
	{.red = 0x6060, .green = 0x5E5E, .blue = 0x4C4C},
	{.red = 0x60E0, .green = 0x5EDE, .blue = 0x4CCC},
	{.red = 0x6161, .green = 0x5F5F, .blue = 0x4D4D},
	{.red = 0x61E1, .green = 0x5FDF, .blue = 0x4DCD},
	{.red = 0x6262, .green = 0x6060, .blue = 0x4E4E},
	{.red = 0x62E2, .green = 0x60E0, .blue = 0x4ECE},
	{.red = 0x6363, .green = 0x6161, .blue = 0x4F4F},
	{.red = 0x6363, .green = 0x61E1, .blue = 0x4FCF},
	{.red = 0x6363, .green = 0x6262, .blue = 0x5050},
	{.red = 0x63E3, .green = 0x62E2, .blue = 0x50D0},
	{.red = 0x6464, .green = 0x6363, .blue = 0x5151},
	{.red = 0x64E4, .green = 0x6363, .blue = 0x51D1},
	{.red = 0x6565, .green = 0x6363, .blue = 0x5252},
	{.red = 0x65E5, .green = 0x63E3, .blue = 0x52D2},
	{.red = 0x6666, .green = 0x6464, .blue = 0x5353},
	{.red = 0x66E6, .green = 0x64E4, .blue = 0x5353},
	{.red = 0x6767, .green = 0x6565, .blue = 0x5353},
	{.red = 0x67E7, .green = 0x65E5, .blue = 0x53D3},
	{.red = 0x6868, .green = 0x6666, .blue = 0x5454},
	{.red = 0x68E8, .green = 0x66E6, .blue = 0x5454},
	{.red = 0x6969, .green = 0x6767, .blue = 0x5454},
	{.red = 0x69E9, .green = 0x67E7, .blue = 0x54D4},
	{.red = 0x6A6A, .green = 0x6868, .blue = 0x5555},
	{.red = 0x6AEA, .green = 0x68E8, .blue = 0x55D5},
	{.red = 0x6B6B, .green = 0x6969, .blue = 0x5656},
	{.red = 0x6BEB, .green = 0x69E9, .blue = 0x56D6},
	{.red = 0x6C6C, .green = 0x6A6A, .blue = 0x5757},
	{.red = 0x6CEC, .green = 0x6AEA, .blue = 0x57D7},
	{.red = 0x6D6D, .green = 0x6B6B, .blue = 0x5858},
	{.red = 0x6DED, .green = 0x6BEB, .blue = 0x58D8},
	{.red = 0x6E6E, .green = 0x6C6C, .blue = 0x5959},
	{.red = 0x6EEE, .green = 0x6CEC, .blue = 0x59D9},
	{.red = 0x6F6F, .green = 0x6D6D, .blue = 0x5A5A},
	{.red = 0x6FEF, .green = 0x6DED, .blue = 0x5ADA},
	{.red = 0x7070, .green = 0x6E6E, .blue = 0x5B5B},
	{.red = 0x70F0, .green = 0x6EEE, .blue = 0x5BDB},
	{.red = 0x7171, .green = 0x6F6F, .blue = 0x5C5C},
	{.red = 0x71F1, .green = 0x6FEF, .blue = 0x5CDC},
	{.red = 0x7272, .green = 0x7070, .blue = 0x5D5D},
	{.red = 0x7272, .green = 0x70F0, .blue = 0x5DDD},
	{.red = 0x7272, .green = 0x7171, .blue = 0x5E5E},
	{.red = 0x72F2, .green = 0x71F1, .blue = 0x5EDE},
	{.red = 0x7373, .green = 0x7272, .blue = 0x5F5F},
	{.red = 0x73F3, .green = 0x7272, .blue = 0x5FDF},
	{.red = 0x7474, .green = 0x7272, .blue = 0x6060},
	{.red = 0x74F4, .green = 0x72F2, .blue = 0x60E0},
	{.red = 0x7575, .green = 0x7373, .blue = 0x6161},
	{.red = 0x75F5, .green = 0x73F3, .blue = 0x61E1},
	{.red = 0x7676, .green = 0x7474, .blue = 0x6262},
	{.red = 0x76F6, .green = 0x74F4, .blue = 0x62E2},
	{.red = 0x7777, .green = 0x7575, .blue = 0x6363},
	{.red = 0x77F7, .green = 0x75F5, .blue = 0x6363},
	{.red = 0x7878, .green = 0x7676, .blue = 0x6363},
	{.red = 0x78F8, .green = 0x76F6, .blue = 0x63E3},
	{.red = 0x7979, .green = 0x7777, .blue = 0x6464},
	{.red = 0x79F9, .green = 0x77F7, .blue = 0x64E4},
	{.red = 0x7A7A, .green = 0x7878, .blue = 0x6565},
	{.red = 0x7AFA, .green = 0x78F8, .blue = 0x65E5},
	{.red = 0x7B7B, .green = 0x7979, .blue = 0x6666},
	{.red = 0x7BFB, .green = 0x79F9, .blue = 0x66E6},
	{.red = 0x7C7C, .green = 0x7A7A, .blue = 0x6767},
	{.red = 0x7CFC, .green = 0x7AFA, .blue = 0x67E7},
	{.red = 0x7D7D, .green = 0x7B7B, .blue = 0x6868},
	{.red = 0x7DFD, .green = 0x7BFB, .blue = 0x68E8},
	{.red = 0x7E7E, .green = 0x7C7C, .blue = 0x6969},
	{.red = 0x7EFE, .green = 0x7CFC, .blue = 0x69E9},
	{.red = 0x7F7F, .green = 0x7D7D, .blue = 0x6A6A},
	{.red = 0x7FFF, .green = 0x7DFD, .blue = 0x6AEA},
	{.red = 0x8080, .green = 0x7E7E, .blue = 0x6B6B},
	{.red = 0x8100, .green = 0x7EFE, .blue = 0x6BEB},
	{.red = 0x8181, .green = 0x7F7F, .blue = 0x6C6C},
	{.red = 0x8201, .green = 0x7FFF, .blue = 0x6CEC},
	{.red = 0x8282, .green = 0x8080, .blue = 0x6D6D},
	{.red = 0x8302, .green = 0x8100, .blue = 0x6DED},
	{.red = 0x8383, .green = 0x8181, .blue = 0x6E6E},
	{.red = 0x8403, .green = 0x8201, .blue = 0x6F6F},
	{.red = 0x8484, .green = 0x8282, .blue = 0x7070},
	{.red = 0x8504, .green = 0x8302, .blue = 0x70F0},
	{.red = 0x8585, .green = 0x8383, .blue = 0x7171},
	{.red = 0x8605, .green = 0x8403, .blue = 0x71F1},
	{.red = 0x8686, .green = 0x8484, .blue = 0x7272},
	{.red = 0x8706, .green = 0x8504, .blue = 0x7272},
	{.red = 0x8787, .green = 0x8585, .blue = 0x7272},
	{.red = 0x8807, .green = 0x8605, .blue = 0x72F2},
	{.red = 0x8888, .green = 0x8686, .blue = 0x7373},
	{.red = 0x8908, .green = 0x8706, .blue = 0x73F3},
	{.red = 0x8989, .green = 0x8787, .blue = 0x7474},
	{.red = 0x8A09, .green = 0x8807, .blue = 0x74F4},
	{.red = 0x8A8A, .green = 0x8888, .blue = 0x7575},
	{.red = 0x8B0A, .green = 0x8908, .blue = 0x75F5},
	{.red = 0x8B8B, .green = 0x8989, .blue = 0x7676},
	{.red = 0x8C0B, .green = 0x8A09, .blue = 0x76F6},
	{.red = 0x8C8C, .green = 0x8A8A, .blue = 0x7777},
	{.red = 0x8D0C, .green = 0x8B0A, .blue = 0x77F7},
	{.red = 0x8D8D, .green = 0x8B8B, .blue = 0x7878},
	{.red = 0x8E0D, .green = 0x8C0B, .blue = 0x78F8},
	{.red = 0x8E8E, .green = 0x8C8C, .blue = 0x7979},
	{.red = 0x8F0E, .green = 0x8D0C, .blue = 0x79F9},
	{.red = 0x8F8F, .green = 0x8D8D, .blue = 0x7A7A},
	{.red = 0x900F, .green = 0x8E0D, .blue = 0x7AFA},
	{.red = 0x9090, .green = 0x8E8E, .blue = 0x7B7B},
	{.red = 0x9191, .green = 0x8F0E, .blue = 0x7BFB},
	{.red = 0x9292, .green = 0x8F8F, .blue = 0x7C7C},
	{.red = 0x9312, .green = 0x900F, .blue = 0x7CFC},
	{.red = 0x9393, .green = 0x9090, .blue = 0x7D7D},
	{.red = 0x9413, .green = 0x9191, .blue = 0x7DFD},
	{.red = 0x9494, .green = 0x9292, .blue = 0x7E7E},
	{.red = 0x9514, .green = 0x9312, .blue = 0x7F7F},
	{.red = 0x9595, .green = 0x9393, .blue = 0x8080},
	{.red = 0x9615, .green = 0x9413, .blue = 0x8100},
	{.red = 0x9696, .green = 0x9494, .blue = 0x8181},
	{.red = 0x9716, .green = 0x9514, .blue = 0x8201},
	{.red = 0x9797, .green = 0x9595, .blue = 0x8282},
	{.red = 0x9817, .green = 0x9615, .blue = 0x8302},
	{.red = 0x9898, .green = 0x9696, .blue = 0x8383},
	{.red = 0x9918, .green = 0x9716, .blue = 0x8383},
	{.red = 0x9999, .green = 0x9797, .blue = 0x8383},
	{.red = 0x9A19, .green = 0x9817, .blue = 0x8403},
	{.red = 0x9A9A, .green = 0x9898, .blue = 0x8484},
	{.red = 0x9B1A, .green = 0x9918, .blue = 0x8504},
	{.red = 0x9B9B, .green = 0x9999, .blue = 0x8585},
	{.red = 0x9C1B, .green = 0x9A19, .blue = 0x8605},
	{.red = 0x9C9C, .green = 0x9A9A, .blue = 0x8686},
	{.red = 0x9D1C, .green = 0x9B1A, .blue = 0x8706},
	{.red = 0x9D9D, .green = 0x9B9B, .blue = 0x8787},
	{.red = 0x9E1D, .green = 0x9C1B, .blue = 0x8807},
	{.red = 0x9E9E, .green = 0x9C9C, .blue = 0x8888},
	{.red = 0x9F1E, .green = 0x9D1C, .blue = 0x8908},
	{.red = 0x9F9F, .green = 0x9D9D, .blue = 0x8989},
	{.red = 0xA01F, .green = 0x9E1D, .blue = 0x8A09},
	{.red = 0xA0A0, .green = 0x9E9E, .blue = 0x8A8A},
	{.red = 0xA120, .green = 0x9F1E, .blue = 0x8B0A},
	{.red = 0xA1A1, .green = 0x9F9F, .blue = 0x8B8B},
	{.red = 0xA2A2, .green = 0xA01F, .blue = 0x8C8C},
	{.red = 0xA3A3, .green = 0xA0A0, .blue = 0x8D8D},
	{.red = 0xA423, .green = 0xA120, .blue = 0x8E0D},
	{.red = 0xA4A4, .green = 0xA1A1, .blue = 0x8E8E},
	{.red = 0xA524, .green = 0xA2A2, .blue = 0x8F0E},
	{.red = 0xA5A5, .green = 0xA3A3, .blue = 0x8F8F},
	{.red = 0xA625, .green = 0xA423, .blue = 0x900F},
	{.red = 0xA6A6, .green = 0xA4A4, .blue = 0x9090},
	{.red = 0xA726, .green = 0xA524, .blue = 0x9191},
	{.red = 0xA7A7, .green = 0xA5A5, .blue = 0x9292},
	{.red = 0xA827, .green = 0xA625, .blue = 0x9312},
	{.red = 0xA8A8, .green = 0xA6A6, .blue = 0x9393},
	{.red = 0xA928, .green = 0xA726, .blue = 0x9413},
	{.red = 0xA9A9, .green = 0xA7A7, .blue = 0x9494},
	{.red = 0xAA29, .green = 0xA827, .blue = 0x9514},
	{.red = 0xAAAA, .green = 0xA8A8, .blue = 0x9595},
	{.red = 0xAB2A, .green = 0xA928, .blue = 0x9615},
	{.red = 0xABAB, .green = 0xA9A9, .blue = 0x9696},
	{.red = 0xAC2B, .green = 0xAA29, .blue = 0x9716},
	{.red = 0xACAC, .green = 0xAAAA, .blue = 0x9797},
	{.red = 0xAD2C, .green = 0xAB2A, .blue = 0x9898},
	{.red = 0xADAD, .green = 0xABAB, .blue = 0x9999},
	{.red = 0xAE2D, .green = 0xAC2B, .blue = 0x9A19},
	{.red = 0xAEAE, .green = 0xACAC, .blue = 0x9A9A},
	{.red = 0xAF2E, .green = 0xAD2C, .blue = 0x9B1A},
	{.red = 0xAFAF, .green = 0xADAD, .blue = 0x9B9B},
	{.red = 0xB02F, .green = 0xAE2D, .blue = 0x9C1B},
	{.red = 0xB0B0, .green = 0xAEAE, .blue = 0x9C9C},
	{.red = 0xB130, .green = 0xAF2E, .blue = 0x9D1C},
	{.red = 0xB1B1, .green = 0xAFAF, .blue = 0x9D9D},
	{.red = 0xB231, .green = 0xB02F, .blue = 0x9E1D},
	{.red = 0xB2B2, .green = 0xB0B0, .blue = 0x9E9E},
	{.red = 0xB332, .green = 0xB130, .blue = 0x9F1E},
	{.red = 0xB3B3, .green = 0xB1B1, .blue = 0x9F9F},
	{.red = 0xB433, .green = 0xB231, .blue = 0xA01F},
	{.red = 0xB4B4, .green = 0xB2B2, .blue = 0xA0A0},
	{.red = 0xB534, .green = 0xB332, .blue = 0xA120},
	{.red = 0xB5B5, .green = 0xB3B3, .blue = 0xA1A1},
	{.red = 0xB635, .green = 0xB433, .blue = 0xA322},
	{.red = 0xB6B6, .green = 0xB4B4, .blue = 0xA4A4},
	{.red = 0xB736, .green = 0xB534, .blue = 0xA524},
	{.red = 0xB7B7, .green = 0xB5B5, .blue = 0xA5A5},
	{.red = 0xB837, .green = 0xB635, .blue = 0xA625},
	{.red = 0xB8B8, .green = 0xB6B6, .blue = 0xA6A6},
	{.red = 0xB938, .green = 0xB736, .blue = 0xA726},
	{.red = 0xB9B9, .green = 0xB7B7, .blue = 0xA7A7},
	{.red = 0xBA39, .green = 0xB837, .blue = 0xA827},
	{.red = 0xBABA, .green = 0xB8B8, .blue = 0xA8A8},
	{.red = 0xBB3A, .green = 0xB938, .blue = 0xA928},
	{.red = 0xBBBB, .green = 0xB9B9, .blue = 0xA9A9},
	{.red = 0xBC3B, .green = 0xBA39, .blue = 0xAA29},
	{.red = 0xBCBC, .green = 0xBABA, .blue = 0xAAAA},
	{.red = 0xBD3C, .green = 0xBB3A, .blue = 0xABAB},
	{.red = 0xBDBD, .green = 0xBBBB, .blue = 0xACAC},
	{.red = 0xBE3D, .green = 0xBC3B, .blue = 0xAD2C},
	{.red = 0xBEBE, .green = 0xBCBC, .blue = 0xADAD},
	{.red = 0xBF3E, .green = 0xBD3C, .blue = 0xAE2D},
	{.red = 0xBFBF, .green = 0xBDBD, .blue = 0xAEAE},
	{.red = 0xC03F, .green = 0xBE3D, .blue = 0xAF2E},
	{.red = 0xC0C0, .green = 0xBEBE, .blue = 0xAFAF},
	{.red = 0xC140, .green = 0xBF3E, .blue = 0xB02F},
	{.red = 0xC1C1, .green = 0xBFBF, .blue = 0xB0B0},
	{.red = 0xC241, .green = 0xC03F, .blue = 0xB130},
	{.red = 0xC2C2, .green = 0xC0C0, .blue = 0xB1B1},
	{.red = 0xC342, .green = 0xC140, .blue = 0xB231},
	{.red = 0xC3C3, .green = 0xC1C1, .blue = 0xB2B2},
	{.red = 0xC3C3, .green = 0xC241, .blue = 0xB332},
	{.red = 0xC3C3, .green = 0xC2C2, .blue = 0xB3B3},
	{.red = 0xC443, .green = 0xC342, .blue = 0xB4B4},
	{.red = 0xC4C4, .green = 0xC3C3, .blue = 0xB5B5},
	{.red = 0xC544, .green = 0xC3C3, .blue = 0xB635},
	{.red = 0xC5C5, .green = 0xC3C3, .blue = 0xB6B6},
	{.red = 0xC645, .green = 0xC443, .blue = 0xB736},
	{.red = 0xC6C6, .green = 0xC4C4, .blue = 0xB7B7},
	{.red = 0xC746, .green = 0xC544, .blue = 0xB837},
	{.red = 0xC7C7, .green = 0xC5C5, .blue = 0xB8B8},
	{.red = 0xC847, .green = 0xC645, .blue = 0xB938},
	{.red = 0xC8C8, .green = 0xC6C6, .blue = 0xB9B9},
	{.red = 0xC948, .green = 0xC746, .blue = 0xBA39},
	{.red = 0xC9C9, .green = 0xC7C7, .blue = 0xBABA},
	{.red = 0xCA49, .green = 0xC8C8, .blue = 0xBB3A},
	{.red = 0xCACA, .green = 0xC9C9, .blue = 0xBBBB},
	{.red = 0xCB4A, .green = 0xCA49, .blue = 0xBBBB},
	{.red = 0xCBCB, .green = 0xCACA, .blue = 0xBBBB},
	{.red = 0xCC4B, .green = 0xCB4A, .blue = 0xBCBC},
	{.red = 0xCCCC, .green = 0xCBCB, .blue = 0xBDBD},
	{.red = 0xCD4C, .green = 0xCC4B, .blue = 0xBE3D},
	{.red = 0xCDCD, .green = 0xCCCC, .blue = 0xBEBE},
	{.red = 0xCE4D, .green = 0xCD4C, .blue = 0xBF3E},
	{.red = 0xCECE, .green = 0xCDCD, .blue = 0xBFBF},
	{.red = 0xCF4E, .green = 0xCE4D, .blue = 0xC03F},
	{.red = 0xCFCF, .green = 0xCECE, .blue = 0xC0C0},
	{.red = 0xD04F, .green = 0xCF4E, .blue = 0xC140},
	{.red = 0xD0D0, .green = 0xCFCF, .blue = 0xC1C1},
	{.red = 0xD150, .green = 0xD04F, .blue = 0xC241},
	{.red = 0xD1D1, .green = 0xD0D0, .blue = 0xC2C2},
	{.red = 0xD251, .green = 0xD150, .blue = 0xC342},
	{.red = 0xD2D2, .green = 0xD1D1, .blue = 0xC3C3},
	{.red = 0xD2D2, .green = 0xD251, .blue = 0xC443},
	{.red = 0xD2D2, .green = 0xD2D2, .blue = 0xC4C4},
	{.red = 0xD352, .green = 0xD2D2, .blue = 0xC544},
	{.red = 0xD3D3, .green = 0xD2D2, .blue = 0xC5C5},
	{.red = 0xD453, .green = 0xD352, .blue = 0xC645},
	{.red = 0xD4D4, .green = 0xD3D3, .blue = 0xC6C6},
	{.red = 0xD554, .green = 0xD453, .blue = 0xC746},
	{.red = 0xD5D5, .green = 0xD4D4, .blue = 0xC7C7},
	{.red = 0xD655, .green = 0xD554, .blue = 0xC847},
	{.red = 0xD6D6, .green = 0xD5D5, .blue = 0xC8C8},
	{.red = 0xD7D7, .green = 0xD655, .blue = 0xC9C9},
	{.red = 0xD8D8, .green = 0xD6D6, .blue = 0xCACA},
	{.red = 0xD958, .green = 0xD7D7, .blue = 0xCB4A},
	{.red = 0xD9D9, .green = 0xD8D8, .blue = 0xCBCB},
	{.red = 0xDA59, .green = 0xD958, .blue = 0xCC4B},
	{.red = 0xDADA, .green = 0xD9D9, .blue = 0xCCCC},
	{.red = 0xDB5A, .green = 0xDA59, .blue = 0xCD4C},
	{.red = 0xDBDB, .green = 0xDADA, .blue = 0xCDCD},
	{.red = 0xDC5B, .green = 0xDB5A, .blue = 0xCE4D},
	{.red = 0xDCDC, .green = 0xDBDB, .blue = 0xCECE},
	{.red = 0xDD5C, .green = 0xDC5B, .blue = 0xCF4E},
	{.red = 0xDDDD, .green = 0xDCDC, .blue = 0xCFCF},
	{.red = 0xDE5D, .green = 0xDD5C, .blue = 0xD0D0},
	{.red = 0xDEDE, .green = 0xDDDD, .blue = 0xD1D1},
	{.red = 0xDF5E, .green = 0xDE5D, .blue = 0xD251},
	{.red = 0xDFDF, .green = 0xDEDE, .blue = 0xD2D2},
	{.red = 0xE05F, .green = 0xDF5E, .blue = 0xD2D2},
	{.red = 0xE0E0, .green = 0xDFDF, .blue = 0xD2D2},
	{.red = 0xE160, .green = 0xE05F, .blue = 0xD352},
	{.red = 0xE1E1, .green = 0xE0E0, .blue = 0xD3D3},
	{.red = 0xE261, .green = 0xE160, .blue = 0xD453},
	{.red = 0xE2E2, .green = 0xE1E1, .blue = 0xD4D4},
	{.red = 0xE2E2, .green = 0xE261, .blue = 0xD554},
	{.red = 0xE2E2, .green = 0xE2E2, .blue = 0xD5D5},
	{.red = 0xE362, .green = 0xE2E2, .blue = 0xD756},
	{.red = 0xE3E3, .green = 0xE2E2, .blue = 0xD8D8},
	{.red = 0xE4E4, .green = 0xE362, .blue = 0xD958},
	{.red = 0xE5E5, .green = 0xE3E3, .blue = 0xD9D9},
	{.red = 0xE665, .green = 0xE4E4, .blue = 0xDA59},
	{.red = 0xE6E6, .green = 0xE5E5, .blue = 0xDADA},
	{.red = 0xE766, .green = 0xE665, .blue = 0xDB5A},
	{.red = 0xE7E7, .green = 0xE6E6, .blue = 0xDBDB},
	{.red = 0xE867, .green = 0xE766, .blue = 0xDC5B},
	{.red = 0xE8E8, .green = 0xE7E7, .blue = 0xDCDC},
	{.red = 0xE968, .green = 0xE867, .blue = 0xDDDD},
	{.red = 0xE9E9, .green = 0xE8E8, .blue = 0xDEDE},
	{.red = 0xEA69, .green = 0xE968, .blue = 0xDF5E},
	{.red = 0xEAEA, .green = 0xE9E9, .blue = 0xDFDF},
	{.red = 0xEB6A, .green = 0xEA69, .blue = 0xE05F},
	{.red = 0xEBEB, .green = 0xEAEA, .blue = 0xE0E0},
	{.red = 0xEC6B, .green = 0xEB6A, .blue = 0xE160},
	{.red = 0xECEC, .green = 0xEBEB, .blue = 0xE1E1},
	{.red = 0xED6C, .green = 0xEC6B, .blue = 0xE261},
	{.red = 0xEDED, .green = 0xECEC, .blue = 0xE2E2},
	{.red = 0xEE6D, .green = 0xED6C, .blue = 0xE362},
	{.red = 0xEEEE, .green = 0xEDED, .blue = 0xE3E3},
	{.red = 0xEEEE, .green = 0xEE6D, .blue = 0xE4E4},
	{.red = 0xEEEE, .green = 0xEEEE, .blue = 0xE5E5},
	{.red = 0xEF6E, .green = 0xEEEE, .blue = 0xE665},
	{.red = 0xEFEF, .green = 0xEEEE, .blue = 0xE6E6},
	{.red = 0xF06F, .green = 0xEF6E, .blue = 0xE766},
	{.red = 0xF0F0, .green = 0xEFEF, .blue = 0xE7E7},
	{.red = 0xF170, .green = 0xF06F, .blue = 0xE867},
	{.red = 0xF1F1, .green = 0xF0F0, .blue = 0xE8E8},
	{.red = 0xF1F1, .green = 0xF170, .blue = 0xE9E9},
	{.red = 0xF1F1, .green = 0xF1F1, .blue = 0xEAEA},
	{.red = 0xF2F2, .green = 0xF1F1, .blue = 0xEB6A},
	{.red = 0xF3F3, .green = 0xF1F1, .blue = 0xEBEB},
	{.red = 0xF473, .green = 0xF2F2, .blue = 0xEC6B},
	{.red = 0xF4F4, .green = 0xF3F3, .blue = 0xECEC},
	{.red = 0xF574, .green = 0xF473, .blue = 0xED6C},
	{.red = 0xF5F5, .green = 0xF4F4, .blue = 0xEDED},
	{.red = 0xF675, .green = 0xF574, .blue = 0xEE6D},
	{.red = 0xF6F6, .green = 0xF5F5, .blue = 0xEEEE},
	{.red = 0xF776, .green = 0xF675, .blue = 0xEF6E},
	{.red = 0xF7F7, .green = 0xF6F6, .blue = 0xEFEF},
	{.red = 0xF877, .green = 0xF776, .blue = 0xF06F},
	{.red = 0xF8F8, .green = 0xF7F7, .blue = 0xF0F0},
	{.red = 0xF978, .green = 0xF877, .blue = 0xF170},
	{.red = 0xF9F9, .green = 0xF8F8, .blue = 0xF1F1},
	{.red = 0xFA79, .green = 0xF978, .blue = 0xF1F1},
	{.red = 0xFAFA, .green = 0xF9F9, .blue = 0xF1F1},
	{.red = 0xFB7A, .green = 0xFA79, .blue = 0xF2F2},
	{.red = 0xFBFB, .green = 0xFAFA, .blue = 0xF3F3},
	{.red = 0xFC7B, .green = 0xFB7A, .blue = 0xF3F3},
	{.red = 0xFCFC, .green = 0xFBFB, .blue = 0xF3F3},
	{.red = 0xFD7C, .green = 0xFC7B, .blue = 0xF4F4},
	{.red = 0xFDFD, .green = 0xFCFC, .blue = 0xF5F5},
	{.red = 0xFDFD, .green = 0xFD7C, .blue = 0xF675},
	{.red = 0xFDFD, .green = 0xFDFD, .blue = 0xF6F6},
	{.red = 0xFE7D, .green = 0xFDFD, .blue = 0xF776},
	{.red = 0xFEFE, .green = 0xFDFD, .blue = 0xF7F7},
	{.red = 0xFF7E, .green = 0xFEFE, .blue = 0xF877},
	{.red = 0xFFFF, .green = 0xFFFF, .blue = 0xF8F8},
	{.red = 0xFFFF, .green = 0xFFFF, .blue = 0xF8F8},
};

struct drm_color_lut gamma_lut1[MTK_LUT_SIZE] = {0};

static void mtk_drm_dbg_check_ptr(void *ptr, char *msg)
{
	if (unlikely(!ptr))
		mtk_drm_err("invalid %s %d\n", msg, __LINE__);
}

#define INIT_TABLE(_name, _reg_pa, _dump_reg, _dump_size, _pipe) {	\
	.name = _name,				\
	.reg_pa = _reg_pa,			\
	.dump_reg = _dump_reg,			\
	.dump_size = _dump_size,		\
	.pipe = _pipe,				\
}

#define INIT_REG(_offset, _name) {	\
	.offset = _offset,		\
	.name = _name,			\
}

#ifndef DDP_STR_CONVERT
#define DDP_STR_CONVERT(p, val, base, action)			\
do {								\
	int ret = 0;						\
	const char *tmp;					\
	tmp = strsep(p, ",");					\
	if (tmp == NULL)					\
		break;						\
	if (strcmp(#base, "int") == 0)				\
		ret = kstrtoint(tmp, 0, (int *)val);		\
	else if (strcmp(#base, "uint") == 0)			\
		ret = kstrtouint(tmp, 0, (u32 *)val);	\
	else if (strcmp(#base, "ul") == 0)			\
		ret = kstrtoul(tmp, 0, (unsigned long *)val);	\
	if (ret != 0) {						\
		pr_info("[ERROR] strtoul return error: %d\n"	\
			"  file : %s, line : %d\n",		\
			ret, __FILE__, __LINE__);		\
		action;						\
	}							\
} while (0)
#endif

struct mtk_drm_dbg_reg_def {
	u32 offset;
	const char *name;
};

struct mtk_drm_dbg_table {
	const char *name;
	void __iomem *reg_va;
	struct mtk_drm_dbg_reg_def *dump_reg;
	u32 dump_size;
	u32 reg_pa;
	u32 pipe;
};

struct mtk_drm_dbg_data {
	struct mtk_drm_dbg_table *table;
	struct platform_device *pdev;
	u32 size;
};

char read_buf[BUF_SIZE];
u32 mtk_ovl_bg_clr_enable;

u32 drm_dbg_buf_idx;
u32 drm_dbg_dump_frame_idx;
char drm_dbg_dump_folder_name[100] = "/tmp/disp";
u32 drm_dbg_dump_frame_enable;
struct mtk_drm_dbg_buf_info drm_dbg_buf[MAX_BUF];

static char STR_HELP[] =
	"\n"
	"USAGE\n"
	"        echo [ACTION]... > mtkdrm\n"
	"\n"
	"ACTION\n"
	"\n"
	"        dump:\n"
	"             dump all hw registers\n"
	"\n"
	"        regw:addr=val\n"
	"             write hw register\n"
	"\n"
	"        regr:addr\n"
	"             read hw register\n";

struct mtk_drm_dbg_table mt8189_dbg_table[] = {
	INIT_TABLE("mmsys", 0x14000000, NULL, 0, (BIT(0) | BIT(1))),
	INIT_TABLE("disp_ovl0_4l", 0x14002000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_ovl1_4l", 0x14003000, NULL, 0, BIT(1)),
	INIT_TABLE("disp_rdma0", 0x14006000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_rdma1", 0x14007000, NULL, 0, BIT(1)),
	INIT_TABLE("disp_color0", 0x14008000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_color1", 0x14009000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_ccorr0", 0x1400a000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_ccorr1", 0x1400b000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_ccorr2", 0x1400c000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_ccorr3", 0x1400d000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_aal0", 0x1400e000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_aal1", 0x1400f000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_gamma0", 0x14010000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_gamma1", 0x14011000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_dither0", 0X14012000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_dither1", 0X14013000, NULL, 0, BIT(0)),
	// INIT_TABLE("disp_dsi0", 0x14014000, NULL, 0, BIT(0)),
	INIT_TABLE("disp_dvo", 0x14017000, NULL, 0, (BIT(0) | BIT(1))),
	INIT_TABLE("dp_intf0", 0x14018000, NULL, 0,(BIT(0) | BIT(1))),
	INIT_TABLE("disp_mutex0", 0x14001000, NULL, 0, (BIT(0) | BIT(1))),
};

struct mtk_drm_dbg_data mt8189_dbg_data = {
	.table = mt8189_dbg_table,
	.size = ARRAY_SIZE(mt8189_dbg_table),
};


struct mtk_drm_debug_info {
	unsigned int dump_en;
	unsigned int dump_loop;
	/* 0: vdo 1: osd 2: vdo+osd */
	unsigned int dump_layer;
	unsigned int dump_num;
	unsigned int frame_id;
};

struct mtk_drm_debug_info mtk_db_info = {0};

struct mtk_drm_dbg_data *dbg_data;

static void mtk_drm_dbg_dump_info(void)
{
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table;
	u32 i;

	mtk_drm_dbg_check_ptr(data, "data");

	table = data->table;

	for (i = 0; i < data->size; i++) {
		if (table[i].reg_va != NULL)
			mtk_drm_dbg("i %2d %16s reg 0x%p 0x%X\n",
				i,
				table[i].name,
				table[i].reg_va,
				table[i].reg_pa);
	}
}

static void mtk_drm_dbg_dump_comp_reg(struct mtk_drm_dbg_table *comp,
				      u32 len,
				      u32 offset)
{
	u32 i;
	u32 reg_pa;
	void __iomem *reg_va;

	mtk_drm_dbg_check_ptr(comp, "comp");

	reg_va = comp->reg_va;
	reg_pa = comp->reg_pa;

	mtk_drm_dbg("dump comp %s len 0x%X offset 0x%X\n",
		    comp->name, len, offset);

	for (i = 0; i < len; i += 0x10) {
		mtk_drm_dbg("0x%08X | 0x%08X 0x%08X 0x%08X 0x%08X\n",
			    reg_pa + i + offset,
			    readl(reg_va + offset + i),
			    readl(reg_va + offset + i + 0x4),
			    readl(reg_va + offset + i + 0x8),
			    readl(reg_va + offset + i + 0xc));
	}
}

static void mtk_drm_dbg_dump_comp(struct mtk_drm_dbg_table *comp)
{
	u32 i;
	u32 value;
	void __iomem *base = comp->reg_va;

	mtk_drm_dbg("=== %s Status size %d ===\n", comp->name, comp->dump_size);

	for (i = 0; i < comp->dump_size; i++) {
		value = readl(base + comp->dump_reg[i].offset);
		mtk_drm_dbg("%s: 0x%08x\n", comp->dump_reg[i].name, value);
	}
}

static struct mtk_drm_dbg_table *mtk_drm_dbg_find_comp(char *name)
{
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table = data->table;
	u32 size = data->size;
	u32 i;

	for (i = 0; i < size; i++) {
		if (!strcmp(name, table[i].name))
			return &table[i];
	}

	mtk_drm_err("can not find out comp %s\n", name);

	return 0;
}

static struct mtk_drm_dbg_table *mtk_drm_dbg_find_comp_with_pa(u32 addr)
{
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table = data->table;
	u32 size = data->size;
	u32 i;

	for (i = 0; i < size; i++) {
		if (table[i].reg_pa == (addr & 0xfffff000))
			return &table[i];
	}

	mtk_drm_err("can not find out comp with addr 0x%x\n", addr);

	return 0;
}

static int mtk_drm_dbg_open(struct inode *inode, struct file *file)
{
	file->private_data = inode->i_private;
	return 0;
}

static u32 mtk_drm_dbg_read_reg(u32 addr)
{
	u32 value = 0;
	u32 offset;
	struct mtk_drm_dbg_table *table;

	table = mtk_drm_dbg_find_comp_with_pa(addr);
	if (!table || !table->reg_va)
		return value;

	offset = addr - table->reg_pa;

	value = readl(table->reg_va + offset);

	mtk_drm_dbg(
		"read comp %s 0x%X = 0x%X done\n",
		table->name,
		addr,
		value);

	return value;
}

static void mtk_drm_dbg_write_reg(u32 addr, u32 value)
{
	struct mtk_drm_dbg_table *table;
	u32 offset;
	u32 org_val;

	table = mtk_drm_dbg_find_comp_with_pa(addr);
	if (!table || !table->reg_va)
		return;

	offset = addr - table->reg_pa;

	org_val = readl(table->reg_va + offset);

	writel(value, table->reg_va + offset);

	mtk_drm_dbg("write comp %s 0x%X = 0x%X -> 0x%X(0x%X) done\n",
		table->name,
		addr,
		org_val,
		value,
		readl(table->reg_va + offset));
}

static void mtk_drm_dbg_enable_dsi_pattern(u32 enable, u32 pattern)
{
	struct mtk_drm_dbg_table *table;
	u32 reg_pa;
	u32 val = 0x200040;
	u32 pat_val_offset = 0x178;
	u32 pat_en_offset = 0x17c;

	table = mtk_drm_dbg_find_comp("disp_dsi0");
	if (!table || !table->reg_va)
		return;

	mtk_drm_dbg("enable %d pattern 0x%x\n", enable, pattern);

	reg_pa = table->reg_pa;

	mtk_drm_dbg_write_reg(reg_pa + pat_val_offset, pattern);

	if (!enable)
		val = 0x200000;
	mtk_drm_dbg_write_reg(reg_pa + pat_en_offset, val);
}

static void mtk_drm_dbg_ovl_reset(u32 id)
{
	u32 reg_pa;
	u32 reset_offset = 0x14;
	struct mtk_drm_dbg_table *table;
	char *name;

	if (id == 0)
		name = "disp_ovl0";
	else if (id == 1)
		name = "disp_ovl0_2l";
	else
		name = "disp_ovl1_2l";

	table = mtk_drm_dbg_find_comp(name);
	if (!table || !table->reg_va)
		return;

	reg_pa = table->reg_pa;

	mtk_drm_dbg("reset ovl %s\n", name);

	mtk_drm_dbg_write_reg(reg_pa + reset_offset, 1);
	mtk_drm_dbg_write_reg(reg_pa + reset_offset, 0);
}

static void mtk_drm_dbg_set_ovl_bg_clr(u32 clr)
{
	struct mtk_drm_dbg_table *table;
	u32 reg_pa;
	u32 pat_val_offset = 0x28;
	u32 layer_en_offset = 0x2c;

	table = mtk_drm_dbg_find_comp("disp_ovl0");
	if (!table || !table->reg_va)
		return;

	reg_pa = table->reg_pa;

	mtk_drm_dbg("set bg clr 0x%X\n", clr);

	mtk_drm_dbg_write_reg(reg_pa + pat_val_offset, clr);

	if (clr >= 1)
		mtk_ovl_bg_clr_enable = 1;
	else
		mtk_ovl_bg_clr_enable = 0;

	mtk_drm_dbg_write_reg(reg_pa + layer_en_offset, !mtk_ovl_bg_clr_enable);

	mtk_drm_dbg_ovl_reset(0);
}

static void mtk_drm_dbg_gen_gamma_lut(void)
{
	int i = 0;
	struct drm_color_lut *src_lut = &gamma_lut[0];
	struct drm_color_lut *dst_lut = &gamma_lut1[0];

	mtk_drm_dbg("gen new gamma lut\n");

	for (i = 0; i < MTK_LUT_SIZE; i++) {
		dst_lut[i].red = src_lut[i].red;
		dst_lut[i].green = src_lut[i].red;
		dst_lut[i].blue= src_lut[i].red;
	}
}

static void mtk_drm_dbg_set_gamma_enable(u32 gamma_en)
{
	struct mtk_drm_dbg_table *table;
	void __iomem *reg_va;
	struct drm_color_lut *lut_data = NULL;

	table = mtk_drm_dbg_find_comp("disp_gamma0");
	if (!table || !table->reg_va)
		return;

	reg_va = table->reg_va;

	mtk_drm_dbg("set gamma enable 0x%X\n", gamma_en);

	if (gamma_en == 1) {
		lut_data = &gamma_lut[0];
	} else if (gamma_en == 2) {
		mtk_drm_dbg_gen_gamma_lut();
		lut_data = &gamma_lut1[0];
	}

	force_gamma_en = gamma_en;
	force_lut_data = lut_data;
}

static void mtk_drm_dbg_get_gamma_lut(void)
{
	struct mtk_drm_dbg_table *table;
	void __iomem *reg_va;
	int i;
	u32 word, lut_base;

	table = mtk_drm_dbg_find_comp("disp_gamma0");
	if (!table || !table->reg_va)
		return;

	reg_va = table->reg_va;
	lut_base = 0x700;

	mtk_drm_dbg("get gamma lut 0x%px\n", reg_va);

	mtk_drm_dbg_dump_comp_reg(table, 0x100, 0x0);

	mtk_drm_dbg_dump_comp_reg(table, 0x800, 0x700);

	for (i = 0; i < MTK_LUT_SIZE; i++) {
		word = readl(reg_va + (lut_base + i * 4));
		pr_info("%s lut %03d 0x%08X 0x%08X\n",
			__func__,
			i,
			(lut_base + i * 4),
			word);
	}
}

static struct mtk_drm_dbg_buf_info *mtk_drm_dbg_find_buf_with(dma_addr_t dma_addr)
{
	u32 idx;
	struct mtk_drm_dbg_buf_info *buf_info = NULL;

	for (idx = 0; idx <= MAX_BUF; idx++) {
		buf_info = &drm_dbg_buf[idx];

		if (buf_info->dma_addr == dma_addr)
			break;
	}

	return buf_info;
}

static void mtk_drm_dbg_dump_buf_info(void)
{
	u32 idx;
	struct mtk_drm_dbg_buf_info *buf_info = NULL;

	for (idx = 0; idx <= MAX_BUF; idx++) {
		buf_info = &drm_dbg_buf[idx];

		if (buf_info->kvaddr) {
			mtk_drm_dbg("find %d buf cookie 0x%px dma_addr 0x%llx size %zu\n",
				    idx, buf_info->kvaddr, buf_info->dma_addr,
				    buf_info->size);
		}
	}
}

MODULE_IMPORT_NS(VFS_internal_I_am_really_a_filesystem_and_am_NOT_a_driver);
#define MAX_FILE_NAME 256
ssize_t mtk_drm_dbg_write_file(char *file_name, char *buff, uint32_t len)
{
	struct file *fp = NULL;
	ssize_t file_size;
	int ret;

	fp = filp_open(file_name, O_RDWR | O_CREAT | O_TRUNC, 0644);

	if (IS_ERR(fp)) {
		mtk_drm_err("open file %s fail %ld\n", file_name, PTR_ERR(fp));
		return 0;
	}

	/* write data */
	file_size = kernel_write(fp, buff, len, &fp->f_pos);
	mtk_drm_dbg("dump %s len[%u %zd] va:%px\n",
		    file_name, len, file_size, buff);
	ret = filp_close(fp, NULL);

	return file_size;
}

static void mtk_drm_dbg_dump_cur_frame(void)
{
	struct mtk_drm_dbg_table *table;
	struct mtk_drm_dbg_buf_info *buf_info;
	u32 cur_addr;
	u32 addr_offset = 0xf40;

	table = mtk_drm_dbg_find_comp("disp_ovl0");
	if (!table || !table->reg_va)
		return;

	cur_addr = readl(table->reg_va + addr_offset);

	mtk_drm_dbg_dump_buf_info();

	mtk_drm_dbg("cur frame addr 0x%X\n", cur_addr);

	buf_info = mtk_drm_dbg_find_buf_with((dma_addr_t)cur_addr);
	if (buf_info) {
		mtk_drm_dbg_write_file("/tmp/disp/cur_frame.bin", buf_info->kvaddr, buf_info->size);
	}
}

static int mtk_drm_dbg_process_cmd(char *cmd)
{
	char *np, *opt;

	DRM_INFO("dbg cmd: %s\n", cmd);
	opt = strsep(&cmd, " ");

	memset(read_buf, 0, BUF_SIZE);

	if (strncmp(opt, "regr:", 5) == 0) {
		char *p = (char *)opt + 5;
		u32 addr = 0;

		DDP_STR_CONVERT(&p, &addr, uint, goto errcode);

		mtk_drm_dbg_read_reg(addr);
	} else if (strncmp(opt, "regw:", 5) == 0) {
		char *p = (char *)opt + 5;
		u32 addr = 0, val = 0;

		DDP_STR_CONVERT(&p, &addr, uint, goto errcode);

		DDP_STR_CONVERT(&p, &val, uint, goto errcode);

		mtk_drm_dbg_write_reg(addr, val);
	} else if (strncmp(opt, "dump_comp:", 10) == 0) {
		char *p = (char *)opt + 10;
		char name[16];
		u32 len = 0x100;
		u32 offset = 0x0;
		struct mtk_drm_dbg_table *comp;

		np = strsep(&p, ",");
		sscanf(np, "%s", name);

		DDP_STR_CONVERT(&p, &len, uint, goto errcode);

		DDP_STR_CONVERT(&p, &offset, uint, goto errcode);

		comp = mtk_drm_dbg_find_comp(name);

		mtk_drm_dbg_dump_comp_reg(comp, len, offset);

	} else if (strncmp(opt, "dump_path:", 10) == 0) {
		char *p = (char *)opt + 10;
		u32 pipe = 0;

		DDP_STR_CONVERT(&p, &pipe, uint, goto errcode);

		mtk_drm_dbg_dump_path(pipe);

	} else if (strncmp(opt, "dump_frame:", 11) == 0) {
		char *p = (char *)opt + 11;
		u32 dump_frame = 0;

		DDP_STR_CONVERT(&p, &dump_frame, uint, goto errcode);

		mtk_drm_dbg_dump_cur_frame();

	} else if (strncmp(opt, "dump_disp:", 10) == 0) {
		char *p = (char *)opt + 10;
		u32 dump_frame_enable = 0;

		DDP_STR_CONVERT(&p, &dump_frame_enable, uint, goto errcode);

		drm_dbg_dump_frame_enable = dump_frame_enable;
		if (dump_frame_enable) {
			np = strsep(&p, ",");
			if (np) {
				char udisc_name[16];

				sscanf(np, "%s", udisc_name);
				snprintf(drm_dbg_dump_folder_name, 100, "/media/removable/%s/disp", udisc_name);
			}

			mtk_drm_dbg("dump folder name %s\n", drm_dbg_dump_folder_name);
		}

		drm_dbg_dump_frame_idx = 0;

		mtk_drm_dbg("set dump frame enable %d\n", dump_frame_enable);

	} else if (strncmp(opt, "dsi_pt:", 7) == 0) {
		char *p = (char *)opt + 7;
		u32 enable = 0, pattern = 0;

		DDP_STR_CONVERT(&p, &enable, uint, goto errcode);

		if (enable)
			DDP_STR_CONVERT(&p, &pattern, uint, goto errcode);

		mtk_drm_dbg_enable_dsi_pattern(enable, pattern);

	} else if (strncmp(opt, "ovl_bg:", 7) == 0) {
		char *p = (char *)opt + 7;
		u32 clr = 0;

		DDP_STR_CONVERT(&p, &clr, uint, goto errcode);

		mtk_drm_dbg_set_ovl_bg_clr(clr);

	} else if (strncmp(opt, "force_gamma:", 12) == 0) {
		char *p = (char *)opt + 12;
		u32 gamma_en = 0;

		DDP_STR_CONVERT(&p, &gamma_en, uint, goto errcode);

		mtk_drm_dbg_set_gamma_enable(gamma_en);
	} else if (strncmp(opt, "dump_gamma:", 11) == 0) {
		mtk_drm_dbg_get_gamma_lut();
	} else {
		goto errcode;
	}

	return 0;

errcode:
	DRM_INFO("opt %s cmd %s ", opt, cmd);
	DRM_INFO("invalid dbg command %s\n", STR_HELP);
	return -1;
}

static ssize_t mtk_drm_dbg_write(struct file *file, const char __user *ubuf,
				    size_t count, loff_t *ppos)
{
	char str_buf[64];
	size_t ret;

	ret = count;
	memset(str_buf, 0, sizeof(str_buf));

	if (count > sizeof(str_buf))
		count = sizeof(str_buf);

	if (copy_from_user(str_buf, ubuf, count))
		return -EFAULT;

	str_buf[count] = 0;

	mtk_drm_dbg_process_cmd(str_buf);

	return ret;
}

static const struct file_operations mtk_drm_dbg_fops = {
	.write = mtk_drm_dbg_write,
	.open = mtk_drm_dbg_open,
};

static void mtk_drm_dbg_create_node(void)
{
	struct dentry *dbgfs =
	    debugfs_create_file("mtkdrm", S_IFREG | 0444, NULL, NULL,
				&mtk_drm_dbg_fops);

	if (IS_ERR(dbgfs))
		return;
}

void mtk_drm_dbg_dump_path(u32 pipe)
{
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table;
	struct mtk_drm_dbg_table *comp;
	u32 i;

	mtk_drm_dbg_check_ptr(data, "data");

	table = data->table;
	mtk_drm_dbg_check_ptr(table, "table");

	mtk_drm_dbg("pipe %d %d\n", pipe, data->size);

	mtk_drm_dbg_dump_info();

	mtk_drm_dbg_dump_comp_reg(&table[0], 0x040, 0x100);
	mtk_drm_dbg_dump_comp_reg(&table[0], 0x040, 0x100);
	mtk_drm_dbg_dump_comp_reg(&table[0], 0x040, 0x800);
	mtk_drm_dbg_dump_comp_reg(&table[0], 0x040, 0x800);

	for (i = 0; i < data->size; i++) {
		comp = &table[i];
		if (!(comp->pipe & (1 << pipe)))
			continue;

		mtk_drm_dbg_dump_comp_reg(comp, 0x100, 0x000);
		mtk_drm_dbg_dump_comp_reg(comp, 0x100, 0x000);
		mtk_drm_dbg_dump_comp(comp);
	}

	mtk_drm_dbg("done!\n");
}

void mtk_drm_dbg_init_table(void)
{
	u32 idx;
	struct mtk_drm_dbg_data *data = dbg_data;
	struct mtk_drm_dbg_table *table;
	struct mtk_drm_dbg_table *comp;

	table = data->table;

	for (idx = 0; idx < data->size; idx++) {
		comp = &table[idx];

		comp->reg_va = ioremap(comp->reg_pa, PAGE_SIZE);
	}

}

void mtk_drm_dbg_init(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;

	mtk_drm_dbg("%s\n", __func__);

	mtk_drm_dbg("dev %s node 0x%px parent %s node 0x%px\n",
		    dev_name(dev),
		    dev->of_node,
		    dev_name(dev->parent),
		    dev->parent->of_node);

	dbg_data = &mt8189_dbg_data;

	mtk_drm_dbg_init_table();

	mtk_drm_dbg_create_node();

	mtk_drm_dbg_dump_info();
}

void mtk_drm_dbg_record_buf_info(void *kvaddr, dma_addr_t dma_addr, size_t size)
{
	u32 idx;
	struct mtk_drm_dbg_buf_info *buf_info;

	for (idx = 0; idx <= MAX_BUF; idx++) {
		buf_info = &drm_dbg_buf[idx];

		if (buf_info->kvaddr == NULL) {
			buf_info->kvaddr = kvaddr;
			buf_info->dma_addr = dma_addr;
			buf_info->size = size;

			mtk_drm_dbg("cookie 0x%px dma_addr %px size %zu record %d buf\n",
				    kvaddr, &dma_addr,
				    size, idx);

			drm_dbg_buf_idx++;
			break;
		}
	}

	if (idx >= MAX_BUF)
		mtk_drm_dbg("record overflow %d\n", idx);
}

void mtk_drm_dbg_remove_buf_info(void *kvaddr, dma_addr_t dma_addr)
{
	u32 idx;
	struct mtk_drm_dbg_buf_info *buf_info;

	for (idx = 0; idx <= MAX_BUF; idx++) {
		buf_info = &drm_dbg_buf[idx];

		if (buf_info->kvaddr == kvaddr &&
		    buf_info->dma_addr == dma_addr) {
			buf_info->kvaddr = NULL;
			buf_info->dma_addr = 0;
			buf_info->size = 0;

			mtk_drm_dbg("cookie 0x%px dma_addr %px remove %d buf\n",
				    kvaddr, &dma_addr, idx);

			drm_dbg_buf_idx--;
			break;
		}
	}

	if (idx >= MAX_BUF)
		mtk_drm_dbg("record overflow %d\n", idx);
}

void mtk_drm_dbg_dump_frame(dma_addr_t cur_addr)
{
	struct mtk_drm_dbg_buf_info *buf_info;

	if (!drm_dbg_dump_frame_enable)
		return;

	buf_info = mtk_drm_dbg_find_buf_with(cur_addr);
	if (buf_info) {
		char file_name[100];
		u32 frame_idx = drm_dbg_dump_frame_idx++;
		ssize_t frame_size;

		snprintf(file_name, 100, "%s/frame_%08d.bin",
			 drm_dbg_dump_folder_name, frame_idx);

		frame_size = mtk_drm_dbg_write_file(file_name, buf_info->kvaddr, buf_info->size);

		if (frame_size < buf_info->size) {
			/* drm_dbg_dump_frame_idx = 0; */
			mtk_drm_dbg("disc is full, write frame from 1st one again\n");
		} else {
			mtk_drm_dbg("write frame %s cookie %px addr %px size %zu %zd\n",
			    file_name, buf_info->kvaddr, &buf_info->dma_addr,
			    buf_info->size, frame_size);
		}
	}
}
