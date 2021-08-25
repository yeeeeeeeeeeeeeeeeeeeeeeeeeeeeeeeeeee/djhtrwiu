#ifndef __MDP_REG_STITCH_H__
#define __MDP_REG_STITCH_H__

#include "mmsys_reg_base.h"

#define STITCH_EN               (0x000)
#define STITCH_RESET            (0x004)
#define STITCH_INTEN            (0x008)
#define STITCH_INTSTA           (0x00C)
#define STITCH_STATUS           (0x010)
#define STITCH_CFG              (0x014)
#define STITCH_FIFO_CON         (0x018)
#define STITCH_SRC_SIZE_L       (0x01C)
#define STITCH_SRC_LOCATION_L   (0x020)
#define STITCH_SRC_SIZE_R       (0x024)
#define STITCH_SRC_LOCATION_R   (0x028)
#define STITCH_SIZE             (0x02C)
#define STITCH_INPUT_COUNT_L	(0x030)
#define STITCH_INPUT_COUNT_R	(0x034)
#define STITCH_OUTPUT_COUNT     (0x038)
#define STITCH_CORE_COUNT       (0x03C)
#define STITCH_CHKSUM           (0x040)
#define STITCH_MON0             (0x044)
#define STITCH_DEBUG            (0x080)
#define STITCH_DUMMY            (0x0C0)

#define STITCH_EN_MASK             (0xFFFFFFFF)
#define STITCH_SIZE_MASK           (0xFFFFFFFF)
#define STITCH_SRC_SIZE_L_MASK     (0xFFFFFFFF)
#define STITCH_SRC_SIZE_R_MASK     (0xFFFFFFFF)
#define STITCH_SRC_LOCATION_L_MASK (0xFFFFFFFF)
#define STITCH_SRC_LOCATION_R_MASK (0xFFFFFFFF)

/* MASK */

#endif  //__MDP_REG_STITCH_H__
