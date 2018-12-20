/*
 * Device driver for TPM over Virtio as implemented by crosvm.
 */

#include <linux/virtio_config.h>

#include "tpm.h"

/*
 * State bit: TPM chip has been registered successfully by tpm_chip_register.
 * Will need to be unregistered on unload.
 */
#define STATE_REGISTERED_FLAG BIT(0)

struct vtpm_dev {
	/* Bits of state are defined above as STATE_... macros. */
	long state;

	/*
	 * Data structure for integration with the common code of the TPM driver
	 * in tpm-chip.c.
	 */
	struct tpm_chip *chip;

	/*
	 * Virtio queue for sending TPM commands out of the VM and receiving TPM
	 * responses back from the hypervisor.
	 */
	struct virtqueue *vq;

	/*
	 * Completion that is notified when a virtio operation has been
	 * fulfilled by the hypervisor.
	 */
	struct completion have_data;

	/* Length available in the next virtqueue buffer. */
	unsigned int data_avail;
};

static int vtpm_op_recv(struct tpm_chip *chip, u8 *buf, size_t count)
{
	int ret;
	struct scatterlist sg;
	struct vtpm_dev *dev = dev_get_drvdata(&chip->dev);

	dev_dbg(&chip->dev, "vtpm: vtpm_op_recv\n");

	/*
	 * Reset completion. Completion will be notified when virtio operation
	 * has been fulfilled by hypervisor.
	 */
	init_completion(&dev->have_data);

	/*
	 * Register caller's buffer for incoming virtio data. Incoming data is
	 * written by the hypervisor and read by the virtual machine.
	 */
	sg_init_one(&sg, buf, count);
	ret = virtqueue_add_inbuf(dev->vq, &sg, 1, buf, GFP_KERNEL);
	if (ret) {
		pr_err("vtpm: failed virtqueue_add_inbuf\n");
		return ret;
	}

	/* Kick the other end of the virtqueue after having added a buffer. */
	virtqueue_kick(dev->vq);

	/* Block while hypervisor performs the operation. */
	ret = wait_for_completion_killable(&dev->have_data);
	if (ret < 0) {
		pr_warning("vtpm: stopping wait_for_completion_killable\n");
		return ret;
	}

	/* Debug only: log the TPM response received. */
	print_hex_dump_debug(
		"vtpm: recv ",
		DUMP_PREFIX_NONE,
		/*rowsize*/ 16,
		/*groupsize*/ 1,
		buf,
		/*count*/ dev->data_avail,
		/*ascii*/ false
	);
	dev_dbg(&chip->dev, "vtpm: EOM\n");

	return dev->data_avail;
}

static int vtpm_op_send(struct tpm_chip *chip, u8 *buf, size_t count)
{
	int ret;
	struct scatterlist sg;
	struct vtpm_dev *dev = dev_get_drvdata(&chip->dev);

	dev_dbg(&chip->dev, "vtpm: vtpm_op_send\n");

	/* Debug only: log the outgoing TPM command. */
	print_hex_dump_debug(
		"vtpm: send ",
		DUMP_PREFIX_NONE,
		/*rowsize*/ 16,
		/*groupsize*/ 1,
		buf,
		count,
		/*ascii*/ false
	);
	dev_dbg(&chip->dev, "vtpm: EOM\n");

	/*
	 * Reset completion. Completion will be notified when virtio operation
	 * has been fulfilled by hypervisor.
	 */
	init_completion(&dev->have_data);

	/*
	 * Register caller's buffer as outgoing virtio data. Outgoing data is
	 * written by virtual machine and read by hypervisor.
	 */
	sg_init_one(&sg, buf, count);
	ret = virtqueue_add_outbuf(dev->vq, &sg, 1, buf, GFP_KERNEL);
	if (ret) {
		pr_err("vtpm: failed virtqueue_add_outbuf\n");
		return ret;
	}

	/* Kick the other end of the virtqueue after having added a buffer. */
	virtqueue_kick(dev->vq);

	/* Block while hypervisor performs the operation. */
	ret = wait_for_completion_killable(&dev->have_data);
	if (ret < 0) {
		pr_warning("vtpm: stopping wait_for_completion_killable\n");
		return ret;
	}

	return 0;
}

static void vtpm_op_cancel(struct tpm_chip *chip)
{
	dev_dbg(&chip->dev, "vtpm: vtpm_op_cancel\n");

	pr_warning("vtpm: vtpm_op_cancel not supported\n");
}

static u8 vtpm_op_status(struct tpm_chip *chip)
{
	dev_dbg(&chip->dev, "vtpm: vtpm_op_status\n");

	return 0;
}

static const struct tpm_class_ops vtpm_ops = {
	.flags = TPM_OPS_AUTO_STARTUP,
	.recv = vtpm_op_recv,
	.send = vtpm_op_send,
	.cancel = vtpm_op_cancel,
	.status = vtpm_op_status,
	.req_complete_mask = 0,
	.req_complete_val = 0,
};

static void vtpm_virtio_complete(struct virtqueue *vq)
{
	struct vtpm_dev *dev = vq->vdev->priv;

	/* We can get spurious callbacks, e.g. shared IRQs + virtio_pci. */
	if (!virtqueue_get_buf(dev->vq, &dev->data_avail)) {
		return;
	}

	complete(&dev->have_data);
}

static int vtpm_probe(struct virtio_device *vdev)
{
	int err;
	struct vtpm_dev *dev;
	struct virtqueue *vq;
	struct tpm_chip *chip;

	dev_dbg(&vdev->dev, "vtpm: vtpm_probe\n");

	dev = kzalloc(sizeof(struct vtpm_dev), GFP_KERNEL);
	if (!dev) {
		err = -ENOMEM;
		pr_err("vtpm: failed kzalloc\n");
		goto err_dev_alloc;
	}
	vdev->priv = dev;

	vq = virtio_find_single_vq(vdev, vtpm_virtio_complete, "vtpm");
	if (IS_ERR(vq)) {
		err = PTR_ERR(vq);
		pr_err("vtpm: failed virtio_find_single_vq\n");
		goto err_virtio_find;
	}
	dev->vq = vq;

	chip = tpm_chip_alloc(NULL, &vtpm_ops);
	if (IS_ERR(chip)) {
		err = PTR_ERR(chip);
		pr_err("vtpm: failed tpm_chip_alloc\n");
		goto err_chip_alloc;
	}
	dev_set_drvdata(&chip->dev, dev);
	chip->flags |= TPM_CHIP_FLAG_TPM2;
	dev->chip = chip;

	/* Required in order to enable vq use in probe function for auto startup. */
	virtio_device_ready(vdev);

	err = tpm_chip_register(dev->chip);
	if (err) {
		pr_err("vtpm: failed tpm_chip_register\n");
		goto err_chip_register;
	}
	dev->state |= STATE_REGISTERED_FLAG;

	return 0;

err_chip_register:
	put_device(&dev->chip->dev);
err_chip_alloc:
	/* No cleanup needed for dev->vq. */
err_virtio_find:
	kfree(dev);
err_dev_alloc:
	return err;
}

static void vtpm_remove(struct virtio_device *vdev)
{
	struct vtpm_dev *dev = vdev->priv;

	/* Undo tpm_chip_register. */
	if (dev->state & STATE_REGISTERED_FLAG) {
		tpm_chip_unregister(dev->chip);
	}

	/* Undo tpm_chip_alloc. */
	put_device(&dev->chip->dev);

	vdev->config->reset(vdev);
	vdev->config->del_vqs(vdev);

	kfree(dev);
}

#define VIRTIO_ID_TPM 31
#define VIRTIO_CROSVM_VENDOR_ID 0x1af4

static struct virtio_device_id id_table[] = {
	{
		.device = VIRTIO_ID_TPM,
		.vendor = VIRTIO_CROSVM_VENDOR_ID,
	},
	{},
};

static struct virtio_driver vtpm_driver = {
	.driver.name = KBUILD_MODNAME,
	.driver.owner = THIS_MODULE,
	.id_table = id_table,
	.probe = vtpm_probe,
	.remove = vtpm_remove,
};

module_virtio_driver(vtpm_driver);

MODULE_AUTHOR("David Tolnay (dtolnay@gmail.com)");
MODULE_DESCRIPTION("Virtio vTPM Driver");
MODULE_VERSION("1.0");
MODULE_LICENSE("GPL");
