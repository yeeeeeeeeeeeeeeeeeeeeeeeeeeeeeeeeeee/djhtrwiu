/*
* Copyright (C) Fuzhou Rockchip Electronics Co.Ltd
*
* This program is free software; you can redistribute it and/or modify it
* under the terms of the GNU General Public License as published by the
* Free Software Foundation; either version 2 of the License, or (at your
* option) any later version.
*/
#ifndef __RK3288_DMCS_H_
#define __RK3288_DMCS_H_


enum {
	RK3288_EMC_CONSUMER_DISP1 = 0,
	RK3288_EMC_CONSUMER_DISP2,
	RK3288_EMC_CONSUMER_MSENC,
	RK3288_EMC_CONSUMER_CAMERA,
	RK3288_EMC_CONSUMER_AVP,
	RK3288_EMC_CONSUMER_ISO,
	RK3288_EMC_CONSUMER_LAST
};

int rk3288_emc_reserve_bandwidth(unsigned int consumer, unsigned long rate);
void rk3288_dmcs_set_floor(unsigned long freq, int type);
void rk3288_dmcs_set_ceiling(unsigned long freq);

#endif

