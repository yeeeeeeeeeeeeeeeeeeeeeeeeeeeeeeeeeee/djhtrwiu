#ifndef __MMSYS_REG_BASE_H__
#define __MMSYS_REG_BASE_H__

#ifndef __KERNEL__
#define MMSYS_CONFIG_BASE   (0x14000000)
#define MDP_RDMA0_BASE      (0x14001000)
#define MDP_RSZ0_BASE       (0x14003000)
#define MDP_RSZ1_BASE       (0x14004000)
#define MDP_WROT0_BASE      (0x14005000)
#define MDP_WDMA_BASE       (0x14006000)

#define MDP_TDSHP0_BASE     (0x14007000)
#define MDP_COLOR0_BASE     (0x1400e000)
#define MDP_AAL0_BASE       (0x1401b000)
#define MDP_CCORR0_BASE     (0x1401c000)

#define MMSYS_MUTEX_BASE    (0x14016000)

#define DISP_OVL0_BASE      (0x14008000)
#define DISP_OVL0_2L_BASE   (0x14009000)
#define DISP_OVL1_2L_BASE   (0x1400a000)
#define DISP_RDMA0_BASE     (0x1400b000)
#define DISP_RDMA1_BASE     (0x1400c000)
#define DISP_WDMA0_BASE     (0x1400d000)
#define DISP_COLOR_BASE     (0x1400e000)
#define DISP_CCORR_BASE     (0x1400f000)
#define DISP_AAL_BASE       (0x14010000)
#define DISP_GAMMA_BASE     (0x14011000)
#define DISP_DITHER_BASE    (0x14012000)
#define DSI0_BASE           (0x14014000)
#define DSI1_BASE           (0x14015000)

#define SMI_LARB0_BASE      (0x14017000)
#define SMI_LARB1_BASE      (0x14018000)
#define SMI_COMMON_BASE     (0x14019000)

#define MMSYS_CMDQ_BASE     (0x10280000)

#define MM_REG_READ(cmd, base, ofst, val, ...) \
	cmdq_pkt_read(cmd->pkt, cmd->clt_base, \
		(base) + (ofst), (val), ##__VA_ARGS__)
/* Must wait token before read */
#define MM_REG_READ_BEGIN(cmd)	MM_REG_WAIT(cmd, SYNC_TOKEN_GPR_READ)
/* Must set token after read */
#define MM_REG_READ_END(cmd)	MM_REG_SET_EVENT(cmd, SYNC_TOKEN_GPR_READ)
#endif  // __KERNEL__

#define MM_REG_WRITE_MASK(cmd, base, ofst, val, mask, ...) \
	cmdq_pkt_write_mask(cmd->pkt, cmd->clt_base, \
		(base) + (ofst), (val), (mask), ##__VA_ARGS__)
#define MM_REG_WRITE(cmd, base, ofst, val, mask, ...) \
	MM_REG_WRITE_MASK(cmd, base, ofst, val, \
		(((mask) & (ofst##_MASK)) == (ofst##_MASK)) ? \
			(0xFFFFFFFF) : (mask), ##__VA_ARGS__)

#define MM_REG_WAIT(cmd, evt) \
	cmdq_pkt_wfe(cmd->pkt, cmd->event[(evt)])

#define MM_REG_WAIT_NO_CLEAR(cmd, evt) \
	cmdq_pkt_wait_no_clear(cmd->pkt, cmd->event[(evt)])

#define MM_REG_CLEAR(cmd, evt) \
	cmdq_pkt_clear_event(cmd->pkt, cmd->event[(evt)])

#define MM_REG_SET_EVENT(cmd, evt) \
	cmdq_pkt_set_event(cmd->pkt, cmd->event[(evt)])

#define MM_REG_POLL_MASK(cmd, base, ofst, val, mask, ...) \
	cmdq_pkt_poll(cmd->pkt, cmd->clt_base, \
		(base) + (ofst), (val), (mask), ##__VA_ARGS__)
#define MM_REG_POLL(cmd, base, ofst, val, mask, ...) \
	MM_REG_POLL_MASK(cmd, base, ofst, val, \
		(((mask) & (ofst##_MASK)) == (ofst##_MASK)) ? \
			(0xFFFFFFFF) : (mask), ##__VA_ARGS__)

#ifndef __KERNEL__
#define MM_REG_WRITE_FROM_MEM(cmd, addr, val, mask) \
	((cmd).writeFromMem((addr), (val), (mask)))
/* Must wait token before write from mem */
#define MM_REG_WRITE_FROM_MEM_BEGIN(cmd) \
	MM_REG_WAIT(cmd, SYNC_TOKEN_GPR_WRITE_FROM_MEM)
/* Must set token after write from mem */
#define MM_REG_WRTIE_FROM_MEM_END(cmd) \
	MM_REG_SET_EVENT(cmd, SYNC_TOKEN_GPR_WRITE_FROM_MEM)

#define MM_REG_WRITE_FROM_REG(cmd, addr, val, mask) \
	((cmd).writeFromReg((addr), (val), (mask)))
/* Must wait token before write from reg */
#define MM_REG_WRITE_FROM_REG_BEGIN(cmd) \
	MM_REG_WAIT(cmd, SYNC_TOKEN_GPR_WRITE_FROM_REG)
/* Must set token after write from reg */
#define MM_REG_WRITE_FROM_REG_END(cmd) \
	MM_REG_SET_EVENT(cmd, SYNC_TOKEN_GPR_WRITE_FROM_REG)

#define ID_ADDR(id)     ((id) << 12)
#endif  // __KERNEL__

#endif  // __MM_REG_BASE_H__
