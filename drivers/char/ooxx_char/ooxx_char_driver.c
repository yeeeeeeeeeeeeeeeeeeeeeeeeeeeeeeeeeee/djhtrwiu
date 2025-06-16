#include "linux/module.h"

#ifdef OOXX_FEATURE_ENABLEED
static int feature_enabled = 1;
#else
static int feature_enabled = 0;
#endif

void init_module(void)
{
    printk(" ooxx driver load.\n");
    if (feature_enabled)
        printk(" feature is enabled.\n");
    else
        printk(" feature is disabled.\n");

    return 0;
}

void exit_module(void)
{
    printk(" ooxx driver unload.\n");
}
