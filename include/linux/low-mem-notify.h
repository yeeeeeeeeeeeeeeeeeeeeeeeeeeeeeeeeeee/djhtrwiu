#ifndef _LINUX_LOW_MEM_NOTIFY_H
#define _LINUX_LOW_MEM_NOTIFY_H

extern unsigned low_mem_margin_percent;
extern unsigned long low_mem_threshold;
void low_mem_notify(void);
extern const struct file_operations low_mem_notify_fops;

#endif
