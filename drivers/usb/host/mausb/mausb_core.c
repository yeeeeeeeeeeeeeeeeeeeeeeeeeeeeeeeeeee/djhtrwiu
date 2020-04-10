// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 - 2020 DisplayLink (UK) Ltd.
 */
#include <linux/module.h>

#include "hcd.h"
#include "mausb_address.h"
#include "utils.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("DisplayLink (UK) Ltd.");

static int mausb_host_init(void)
{
	int status = mausb_host_dev_register();

	if (status < 0)
		goto exit;

	status = mausb_init_hcd();
	if (status < 0)
		goto cleanup_dev;

	status = mausb_register_power_state_listener();
	if (status < 0)
		goto cleanup;

	mausb_initialize_mss();

	return 0;

cleanup:
	mausb_deinit_hcd();
cleanup_dev:
	mausb_host_dev_deregister();
exit:
	return status;
}

static void mausb_host_exit(void)
{
	dev_info(mausb_host_dev.this_device, "Module unloading started...");
	mausb_unregister_power_state_listener();
	mausb_deinitialize_mss();
	mausb_deinit_hcd();
	mausb_host_dev_deregister();
}

module_init(mausb_host_init);
module_exit(mausb_host_exit);
