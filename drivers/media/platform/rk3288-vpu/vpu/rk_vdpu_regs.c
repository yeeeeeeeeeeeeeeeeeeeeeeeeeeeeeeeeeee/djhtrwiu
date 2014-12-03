/* change to #define for regs, TODO */

#include <linux/kernel.h>
#include "rk_vdpu_regs.h"

#define RK_VPU_29xx			0
#define RK_VPU_30xx			1
#define RK_VPU_31xx			2
#define RK_VPU_32xx			3

static	uint32_t	platform_type	= -1;
static	uint32_t	(*regs_spec)[3]	= NULL;

/*HW config as follows */
static const uint32_t kRegMask[33] = { 0x00000000,
	0x00000001, 0x00000003, 0x00000007, 0x0000000F,
	0x0000001F, 0x0000003F, 0x0000007F, 0x000000FF,
	0x000001FF, 0x000003FF, 0x000007FF, 0x00000FFF,
	0x00001FFF, 0x00003FFF, 0x00007FFF, 0x0000FFFF,
	0x0001FFFF, 0x0003FFFF, 0x0007FFFF, 0x000FFFFF,
	0x001FFFFF, 0x003FFFFF, 0x007FFFFF, 0x00FFFFFF,
	0x01FFFFFF, 0x03FFFFFF, 0x07FFFFFF, 0x0FFFFFFF,
	0x1FFFFFFF, 0x3FFFFFFF, 0x7FFFFFFF, 0xFFFFFFFF
};

/* { SWREG, BITS, POSITION } */
static uint32_t	vdpu_6731_reg_spec[HWIF_LAST_REG + 1][3] = {
	/* include script-generated part */
#include "rk3288_reg_table.h"
	/* HWIF_DEC_IRQ_STAT */	{1, 7, 12},
	/* HWIF_PP_IRQ_STAT */	{60, 2, 12},
	/* dummy entry */ 	{0, 0, 0}
};

static void update_plat_type(void)
{
    if (platform_type < 0) {
	platform_type = RK_VPU_32xx;
	regs_spec     = &vdpu_6731_reg_spec[0];
    }
}

int32_t rk_vdpu_regs_write(struct rk_vdpu_regs *reg,
			enum HWIF_VDPU_E index, uint32_t val)
{
	uint32_t tmp;

	if (!reg->regs_size || index >= HWIF_LAST_REG)
		return -1;

	update_plat_type();

	if (reg->regs_log) {
		pr_err("write: index %.3d spec %.2d %.2d %.2d value 0x%x",
		       index, regs_spec[index][0],
		       regs_spec[index][1], regs_spec[index][2], val);
	}
	tmp = reg->regs_base[regs_spec[index][0]];
	tmp &= ~(kRegMask[regs_spec[index][1]] << regs_spec[index][2]);
	tmp |= (val & kRegMask[regs_spec[index][1]]) << regs_spec[index][2];
	reg->regs_base[regs_spec[index][0]] = tmp;

	return 0;
}

uint32_t rk_vdpu_regs_read(struct rk_vdpu_regs *reg, enum HWIF_VDPU_E index)
{
	uint32_t tmp;

	if (!reg->regs_size || index >= HWIF_LAST_REG)
		return 0;

	update_plat_type();

	tmp = reg->regs_base[regs_spec[index][0]];
	tmp = tmp >> regs_spec[index][2];
	tmp &= kRegMask[regs_spec[index][1]];

	if (reg->regs_log)
		pr_err("read : index %.3d spec %.2d %.2d %.2d value 0x%x",
		       index, regs_spec[index][0], regs_spec[index][1],
		       regs_spec[index][2], tmp);

	return tmp;
}

void rk_vdpu_regs_dump(struct rk_vdpu_regs *reg, uint32_t *addr, int32_t  len)
{
	uint32_t i;
	if (!reg->regs_size)
		return;

	if (len > reg->regs_size)
		len = reg->regs_size;

	if (NULL != addr) {
		memcpy(addr, reg->regs_base, len);
	} else {
		for (i = 0; i < len / sizeof(uint32_t); i++) {
			pr_err("dump: %2d 0x%.8x\n", i, reg->regs_base[i]);
		}
	}
}

void rk_vdpu_regs_set_log(struct rk_vdpu_regs *reg, uint32_t on)
{
	reg->regs_log = on;
}

