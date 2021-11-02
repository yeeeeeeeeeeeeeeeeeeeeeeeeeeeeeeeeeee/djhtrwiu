// SPDX-License-Identifier: GPL-2.0
/*
 * Simple Haptic Example
 *
 * Copyright (c) 2021 Angela Czubak <acz@semihalf.com>
 *
 * This code is partly based on samples/hidraw/hid-example.c:
 *
 * Copyright (c) 2010 Alan Ott <alan@signal11.us>
 * Copyright (c) 2010 Signal 11 Software
 *
 */

/* Linux */
#include <linux/types.h>
#include <linux/input.h>

/*
 * Ugly hack to work around failing compilation on systems that don't
 * yet populate new version of hidraw.h to userspace.
 */
#ifndef EVIOCFFTAKECONTROL
#warning Please have your distro update the userspace kernel headers
#define EVIOCFFTAKECONTROL	_IOW('E', 0x82, int)
#define EVIOCFFRELEASECONTROL	_IOW('E', 0x83, int)
#endif

/* Unix */
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

/* C */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>

int main(int argc, char **argv)
{
	int fd, res;
	char *device = "/dev/input/event15";
	struct ff_effect press_effect;
	struct input_event press;
	char c;

	if (argc > 1)
		device = argv[1];

	fd = open(device, O_RDWR);

	if (fd < 0) {
		perror("Unable to open device");
		return 1;
	}

	press_effect.id = -1;
	press_effect.type = FF_HID;
	press_effect.u.hid.hid_usage = 0x1006;
	press_effect.u.hid.vendor_id = 0x18d1;
	press_effect.u.hid.vendor_waveform_page = 1;
	press_effect.u.hid.intensity = 100;
	press_effect.u.hid.repeat_count = 0;
	press_effect.u.hid.retrigger_period = 0;

	res = ioctl(fd, EVIOCSFF, &press_effect);
	if (res < 0) {
		perror("EVIOCSFF");
		goto exit;
	} else {
		printf("Set FF simple haptic effect: %d\n", press_effect.id);
	}

	press.type = EV_FF;
	press.code = press_effect.id;
	press.value = 1;
	if (write(fd, &press, sizeof(press)) < 0) {
		perror("WRITE:");
		goto exit;
	}

	res = ioctl(fd, EVIOCFFTAKECONTROL, 1);
	if (res < 0) {
		perror("EVIOCFFTAKECONTROL for press");
		goto exit;
	} else {
		printf("Took control of press effect.\n");
	}

	res = ioctl(fd, EVIOCFFTAKECONTROL, 0);
	if (res < 0) {
		perror("EVIOCFFTAKECONTROL for release");
		goto exit;
	} else {
		printf("Took control of release effect.\n");
	}

	printf("Waiting for input....\n");
	c = getchar();

exit:
	close(fd);
	return 0;
}
