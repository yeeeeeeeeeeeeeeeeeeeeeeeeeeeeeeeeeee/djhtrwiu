/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Copyright (c) 2019 MediaTek Inc.
 * Author: Ping-Hsun Wu <ping-hsun.wu@mediatek.com>
 */

#ifndef __MMSYS_REG_BASE_H__
#define __MMSYS_REG_BASE_H__

#ifndef CMDQ_ADDR_HIGH
#define CMDQ_ADDR_HIGH(addr) ((u32)(((addr) >> 16) & GENMASK(31, 0)))
#endif
#ifndef CMDQ_ADDR_LOW
#define CMDQ_ADDR_LOW(addr)	((u16)(addr) | BIT(1))
#endif
#define UNUSED(x) (void)(x)

#define CMDQ_THR_SPR_0	(0)
#define CMDQ_THR_SPR_1	(1)
#define CMDQ_THR_SPR_2	(2)
#define CMDQ_THR_SPR_3	(3)
#define GCE_GPR_R11     (11)
/* CMDQ: P7: debug */
#define GCE_GPR_R14		0x0E
#define GCE_GPR_R15		0x0F

#define GET_INDEX(base) ({\
    u32 id = -1; \
    if(base == 0x14000000) \
        id = 0; \
    else if(base == 0x14001000) \
        id = 2;\
    else if(base == 0x14002000) \
        id = 7;\
    else if(base == 0x14004000) \
        id = 12; \
    else if(base == 0x14005000) \
        id = 16; \
    else if(base == 0x14006000) \
        id = 20; \
    else if(base == 0x14007000) \
        id = 24; \
    else if(base == 0x14008000) \
        id = 30; \
    else if(base == 0x14009000) \
        id = 34; \
    else if(base == 0x1400A000) \
        id = 36; \
    else if(base == 0x1400B000) \
        id = 40; \
    else if(base == 0x1400C000) \
        id = 42; \
    else if(base == 0x1400F000) \
        id = 46; \
    id; \
})

#define MM_REG_WRITE_MASK(cmd, id, base, ofst, val, mask, ...) \
    pr_info("CMDQ (write,%d,0x%x,0x%llx)\n", GET_INDEX(base), ofst, val);        \
	cmdq_pkt_write_mask(cmd->pkt, id, \
		(base) + (ofst), (val), (mask), ##__VA_ARGS__)
#define MM_REG_WRITE(cmd, id, base, ofst, val, mask, ...) \
	MM_REG_WRITE_MASK(cmd, id, base, ofst, val, \
		(((mask) & (ofst##_MASK)) == (ofst##_MASK)) ? \
			(0xffffffff) : (mask), ##__VA_ARGS__)

#define MM_REG_WRITE_S(cmd, id, base, ofst, val, mask, ...) \
do{ \
    UNUSED(id); \
    cmdq_pkt_assign(cmd->pkt, CMDQ_THR_SPR_0, \
        CMDQ_ADDR_HIGH(base+ofst)); \
	cmdq_pkt_write_s_mask_value(cmd->pkt, CMDQ_THR_SPR_0, \
		CMDQ_ADDR_LOW(base+ofst), (val), (mask), ##__VA_ARGS__); \
}while(0)

#define MM_REG_WAIT(cmd, evt) \
    pr_info("CMDQ (wait,%d)\n", cmd->event[(evt)]);        \
	cmdq_pkt_wfe(cmd->pkt, cmd->event[(evt)])

#define MM_REG_WAIT_NO_CLEAR(cmd, evt) \
	cmdq_pkt_wait_no_clear(cmd->pkt, cmd->event[(evt)])

#define MM_REG_CLEAR(cmd, evt) \
    pr_info("CMDQ (clear,%d)\n", cmd->event[(evt)]);        \
	cmdq_pkt_clear_event(cmd->pkt, cmd->event[(evt)])

#define MM_REG_SET_EVENT(cmd, evt) \
	cmdq_pkt_set_event(cmd->pkt, cmd->event[(evt)])

#define MM_REG_POLL_MASK(cmd, id, base, ofst, val, mask, ...) \
    pr_info("CMDQ (poll,%d,0x%x,0x%llx)\n", GET_INDEX(base), ofst, val);        \
	cmdq_pkt_poll_mask(cmd->pkt, id, \
		(base) + (ofst), (val), (mask), ##__VA_ARGS__)
#define MM_REG_POLL(cmd, id, base, ofst, val, mask, ...) \
	MM_REG_POLL_MASK(cmd, id, base, ofst, val, \
		(((mask) & (ofst##_MASK)) == (ofst##_MASK)) ? \
			(0xffffffff) : (mask), ##__VA_ARGS__)

#define MM_REG_POLL_S(cmd, id, base, ofst, val, mask, ...) \
do{ \
    UNUSED(id); \
    cmdq_pkt_poll_addr(cmd->pkt, val, ((base) + (ofst)), mask, GCE_GPR_R14); \
}while(0)

#endif  // __MM_REG_BASE_H__
