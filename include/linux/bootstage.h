#ifndef __BOOTSTAGE_H
#define __BOOTSTAGE_H

#ifdef CONFIG_BOOTSTAGE
unsigned long bootstage_mark(const char *name);
unsigned long bootstage_mark_premm(const char *name);
int write_bootstage_dt(char *buf, int size);
#else
static inline unsigned long bootstage_mark(const char *name)
{
	return 0;
}
static inline unsigned long bootstage_mark_premm(const char *name)
{
	return 0;
}

static inline int write_bootstage_dt(char *buf, int size)
{
	return 0;
}
#endif

#endif
