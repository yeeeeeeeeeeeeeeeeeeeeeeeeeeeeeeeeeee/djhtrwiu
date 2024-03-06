#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/acpi.h>
#include <linux/usb.h>

static struct acpi_device *acpi_dev =  NULL;

int gpio_toggle(int gpio)
{
	acpi_status result;
	acpi_integer status;
	//struct usb_device *udev = (struct usb_device *)data;
	pr_err("GPIO_TOGGLE!!!!!!!!!!");
	if (!acpi_dev) {
		pr_err("ACPI device not initialized\n");
		return -ENODEV;
	}

	if (gpio == 10)
		result = acpi_evaluate_integer(acpi_dev->handle, "TGLH", NULL, &status);
	else
		result = acpi_evaluate_integer(acpi_dev->handle, "TGLV", NULL, &status);

	if (ACPI_FAILURE(result)) {
		const char * msg = acpi_format_exception(result);
		pr_err("acpi error is : %s", msg);
	}
	return  0;
}
EXPORT_SYMBOL(gpio_toggle);
/*
static int usb_event_notifier(struct notifier_block *nb, unsigned long action, void *data)
{
	acpi_status result;
	acpi_integer status;
	//struct usb_device *udev = (struct usb_device *)data;
	pr_err("USB IS DETECTED!!!!!!!!!!");
	if (!acpi_dev) {
		pr_err("ACPI device not initialized\n");
		return -ENODEV;
	}

	if (action == USB_DEVICE_ADD || action == USB_DEVICE_REMOVE) {
		result = acpi_evaluate_integer(acpi_dev->handle, "TGGL", NULL, &status);
	
		if (ACPI_FAILURE(result)) {
			const char * msg = acpi_format_exception(result);
			pr_err("acpi error is : %s", msg);
		}
	}
	return 0;
}

static struct notifier_block usb_nb = {
	.notifier_call = usb_event_notifier,
};
*/

static int init_acpi_device(void)
{
	acpi_dev = acpi_dev_get_first_match_dev("INTC1083", NULL, -1);

	if (!acpi_dev) {
		pr_err("Failed to retreive acpi device\n");
		return -ENODEV;
	}
	return 0;
}

static void cleanup_acpi_device(void)
{
	if (acpi_dev)
		acpi_dev_put(acpi_dev);
}

static int __init gpio_v15_init(void)
{
	int ret;

	ret = init_acpi_device();
	if (ret)
		return ret;

	//usb_register_notify(&usb_nb);

	return 0;
}

static void __exit gpio_v15_exit(void)
{
	//usb_unregister_notify(&usb_nb);
	cleanup_acpi_device();
}

module_init(gpio_v15_init)
module_exit(gpio_v15_exit)

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Jay Patel");
MODULE_DESCRIPTION("acpi gpio for usb event");
