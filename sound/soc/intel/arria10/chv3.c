// SPDX-License-Identifier: GPL-2.0
#include "chv3.h"

void snd_chv3_iowrite(struct snd_chameleonv3 *chv3, u32 offset, u32 val)
{
	writel(val, chv3->iobase + offset);
}

u32 snd_chv3_ioread(struct snd_chameleonv3 *chv3, u32 offset)
{
	return readl(chv3->iobase + offset);
}
