/*
 *  Atu Clock NTP handler Header File
 *
 * Copyright (C) 2015 Imagination Technologies Ltd.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 */

#ifndef ATU_NTP_H
#define ATU_NTP_H

struct timex;

extern u64 get_ntp_shifted_nsecs_per_cycle(void);
extern void atu_ntp_param_update_per_second(void);
extern void atu_ntp_init(void);
extern void atu_ntp_reset(void);
extern int __atu_adjtimex(struct timex *txc);

#endif /* ATU_NTP_H */
