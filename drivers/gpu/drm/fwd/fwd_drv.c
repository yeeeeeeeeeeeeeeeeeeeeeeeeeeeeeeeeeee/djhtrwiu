// SPDX-License-Identifier: MIT

#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/slab.h>

#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_ioctl.h>

#include "fwd_drv.h"

#define DRIVER_NAME	"fwd"
#define DRIVER_DESC	"Nothing to see here"
#define DRIVER_DATE	"20120127"
#define DRIVER_MAJOR	1
#define DRIVER_MINOR	0

struct fwd_device {
	struct drm_device *ddev;
	struct virtio_device *vdev;

	struct virtqueue *queue;
	struct completion have_data;
	unsigned int data_avail;
};

static void vq_queue_cb(struct virtqueue *vq)
{
	struct drm_device *ddev = vq->vdev->priv;
	struct fwd_device *fdev = ddev->dev_private;

	dev_err(ddev->dev, "%s:%d\n", __func__, __LINE__);

	/* We can get spurious callbacks, e.g. shared IRQs + virtio_pci. */
	if (!virtqueue_get_buf(fdev->queue, &fdev->data_avail))
		return;

	complete(&fdev->have_data);
}

#define NUM_ITER 10

static int fwd_open(struct drm_device *ddev, struct drm_file *file)
{
	struct fwd_device *fdev = ddev->dev_private;
	int ret, i, k = 0;
	uint32_t *buf = kzalloc(NUM_ITER * 2, GFP_KERNEL);

	fdev->queue->debug = true;
	dev_err(ddev->dev, "queue=%lx\n", fdev->queue);

	for (i = 0; i < NUM_ITER; i++)
		buf[i] = i+1;

	virtqueue_enable_cb(fdev->queue);

	while (1) {
		int len;
		void *tok = virtqueue_get_buf(fdev->queue, &len);
		if (!tok)
			break;
		dev_err(ddev->dev, "OLD: tok=%lx, len=%d\n", tok, len);
	}

	for (i = 0; i < NUM_ITER; i++) {
		struct scatterlist req, rsp;
		struct scatterlist *sg[] = { &req, &rsp };
		int len, *tok;

		tok = &buf[i];

		sg_init_one(&req, &buf[i], 4);
		sg_init_one(&rsp, &buf[i+NUM_ITER], 4);

		dev_err(ddev->dev, "SND: i=%d, tok=%lx\n", buf[i], tok);

		ret = virtqueue_add_sgs(fdev->queue, sg, 1, 1, tok, GFP_KERNEL);
		if (!ret) {
			virtqueue_kick(fdev->queue);

#if 1
			for (k = 0; k < 1000; k++) {
				tok = virtqueue_get_buf(fdev->queue, &len);
				if (tok)
					break;
				virtqueue_kick(fdev->queue);
			}
#else
			while (1) {
				reinit_completion(&fdev->have_data);
				len = 0;
				tok = virtqueue_get_buf(fdev->queue, &len);
				if (tok)
					break;
				wait_for_completion_killable(&fdev->have_data);
			}
#endif

			dev_err(ddev->dev, "GOT: i=%d, j=%d, k=%d, tok=%lx, len=%d\n",
				buf[i], buf[i+NUM_ITER], k, tok, len);
		}
	}

//	kfree(buf);

	// TODO something real

	return -EINVAL;
}

static int fwd_mmap(struct file *filp, struct vm_area_struct *vma)
{
	// TODO
	return -EINVAL;
}

static int fwd_init(struct drm_device *ddev)
{
	struct fwd_device *fdev;
	int ret;

	fdev = devm_kzalloc(ddev->dev, sizeof(*fdev), GFP_KERNEL);
	if (!fdev)
		return -ENOMEM;

	ddev->dev_private = fdev;
	fdev->ddev = ddev;
	fdev->vdev = dev_to_virtio(ddev->dev);

	fdev->queue = virtio_find_single_vq(fdev->vdev, vq_queue_cb, "queue");
	if (IS_ERR(fdev->queue)) {
		ret = PTR_ERR(fdev->queue);
		dev_err(fdev->ddev->dev, "failed to find queue: %d\n", ret);
		return ret;
	}

	init_completion(&fdev->have_data);

	return 0;
}

static const struct file_operations fwd_driver_fops = {
	.owner		= THIS_MODULE,
	.open		= drm_open,
	.mmap		= fwd_mmap,
	.poll		= drm_poll,
	.read		= drm_read,
	.unlocked_ioctl = drm_ioctl,
	.compat_ioctl	= drm_compat_ioctl,
	.release	= drm_release,
};


static struct drm_driver fwd_driver = {
	.driver_features		= DRIVER_GEM | DRIVER_RENDER,
	.open				= fwd_open,
//	.postclose			= fwd_postclose,
//	.gem_free_object_unlocked	= fwd_gem_free_object,
//	.gem_vm_ops			= &fwd_gem_vm_ops,
//	.ioctls				= fwd_ioctls,
//	.num_ioctls 			= ARRAY_SIZE(fwd_ioctls),
	.fops				= &fwd_driver_fops,

// TODO when driver is initialized we should call into host to
// get real values for these:
	.name	= DRIVER_NAME,
	.desc	= DRIVER_DESC,
	.date	= DRIVER_DATE,
	.major	= DRIVER_MAJOR,
	.minor	= DRIVER_MINOR,
};

static int fwd_probe(struct virtio_device *vdev)
{
	struct drm_device *ddev;
	int ret;

	vdev->debug = true;

	ddev = drm_dev_alloc(&fwd_driver, &vdev->dev);
	if (IS_ERR(ddev))
		return PTR_ERR(ddev);
	vdev->priv = ddev;

	ret = fwd_init(ddev);
	if (ret)
		goto err_free;

	ret = drm_dev_register(ddev, 0);
	if (ret)
		goto err_free;

	return 0;

err_free:
	drm_dev_put(ddev);
	return ret;
}

static void fwd_remove(struct virtio_device *vdev)
{
	struct drm_device *dev = vdev->priv;

	drm_dev_unplug(dev);
//	fwd_deinit(dev);
	drm_dev_put(dev);
}

static struct virtio_device_id id_table[] = {
	{ VIRTIO_ID_FWD, VIRTIO_DEV_ANY_ID },
	{ 0 },
};

static unsigned int features[] = {
};

static struct virtio_driver virtio_gpu_driver = {
//	.feature_table = features,
//	.feature_table_size = ARRAY_SIZE(features),
	.driver.name = KBUILD_MODNAME,
	.driver.owner = THIS_MODULE,
	.id_table = id_table,
	.probe = fwd_probe,
	.remove = fwd_remove,
};

module_virtio_driver(virtio_gpu_driver);

MODULE_AUTHOR("Google, Inc.");
MODULE_DESCRIPTION(DRIVER_DESC);
MODULE_LICENSE("GPL and additional rights");
