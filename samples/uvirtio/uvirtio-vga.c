// SPDX-License-Identifier: GPL-2.0
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <linux/uvirtio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <linux/virtio_config.h>
#include <linux/virtio_ids.h>
#include <linux/virtio_gpu.h>
#include <linux/virtio_ring.h>

void error(char *str)
{
	fprintf(stderr, "%s\n", str);
	exit(-1);
}

int main(void)
{
	int ret;
	int fd = open("/dev/uvirtio", O_RDWR);

	if (fd < 0)
		error("open");

	struct uvirtio_expect expect = { };

	strcpy(expect.expects[0].vq_name, "control");

	struct uvirtio_block *b = &expect.expects[0].blocks[0];
	struct virtio_gpu_ctrl_hdr cmd;

	cmd.type = VIRTIO_GPU_CMD_GET_DISPLAY_INFO;
	b->len = sizeof(cmd);
	b->flags = VRING_DESC_F_NEXT;
	b->data = (__u64) &cmd.type;
	b->rules[0].off = offsetof(struct virtio_gpu_ctrl_hdr, type);
	b->rules[0].len = sizeof(cmd.type);

	struct virtio_gpu_resp_display_info info = { };

	info.pmodes[0].r.width = 1024;
	info.pmodes[0].r.height = 768;
	info.pmodes[0].enabled = 1;
	b = &expect.expects[0].blocks[1];
	b->len = sizeof(info);
	b->flags = VRING_DESC_F_WRITE;
	b->data = (__u64) &info.pmodes[0];
	b->rules[0].off =
	    offsetof(struct virtio_gpu_resp_display_info, pmodes[0]);
	b->rules[0].len = sizeof(info.pmodes[0]);
	ret = ioctl(fd, UV_DEV_EXPECT, &expect);
	if (ret < 0)
		error("ioctl UV_DEV_EXPECT");

	struct uvirtio_setup setup;
	struct virtio_gpu_config config = {.num_scanouts = 1 };

	setup.features = 1ULL << VIRTIO_F_VERSION_1;
	setup.config_addr = (__u64) &config;
	setup.config_len = sizeof(config);
	setup.id = VIRTIO_ID_GPU;
	setup.flags = 1 << UVIRTIO_DEV_FLAG_STICK;
	ret = ioctl(fd, UV_DEV_CREATE, &setup);
	if (ret < 0)
		error("ioctl UV_DEV_CREATE");
}
