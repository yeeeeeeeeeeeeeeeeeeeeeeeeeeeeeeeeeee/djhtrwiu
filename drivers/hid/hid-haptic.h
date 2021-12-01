/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 *  HID Haptic support for Linux
 *
 *  Copyright (c) 2021 Angela Czubak
 */

/*
 */


#include <linux/hid.h>

#define HID_HAPTIC_ORDINAL_WAVEFORMNONE 1
#define HID_HAPTIC_ORDINAL_WAVEFORMSTOP 2

#define HID_HAPTIC_PRESS_THRESH 200
#define HID_HAPTIC_RELEASE_THRESH 180

#define HID_HAPTIC_MODE_DEVICE 0
#define HID_HAPTIC_MODE_KERNEL 1

struct hid_haptic_effect {
	__u8 *report_buf;
	struct input_dev *input_dev;
	struct work_struct work;
	struct list_head control;
	struct mutex control_mutex;
};

struct hid_haptic_effect_node {
	struct list_head node;
	struct file *file;
};

struct hid_haptic_device {
	struct input_dev *input_dev;
	struct hid_device *hdev;
	struct hid_report *auto_trigger_report;
	struct mutex auto_trigger_mutex;
	struct workqueue_struct *wq;
	struct hid_report *manual_trigger_report;
	struct mutex manual_trigger_mutex;
	size_t manual_trigger_report_len;
	int pressed_state;
	__s32 pressure_sum;
	__s32 force_logical_minimum;
	__s32 force_physical_minimum;
	__s32 force_resolution;
	__u32 press_threshold;
	__u32 release_threshold;
	__u32 mode;
	__u32 default_auto_trigger;
	__u32 vendor_page;
	__u32 vendor_id;
	__u32 max_waveform_id;
	__u32 max_duration_id;
	__u16 *hid_usage_map;
	__u32 *duration_map;
	__u16 press_ordinal_orig;
	__u16 press_ordinal_cur;
	__u16 release_ordinal_orig;
	__u16 release_ordinal_cur;
#define HID_HAPTIC_RELEASE_EFFECT_ID 0
#define HID_HAPTIC_PRESS_EFFECT_ID 1
	struct hid_haptic_effect *effect;
	struct hid_haptic_effect stop_effect;
};

void hid_haptic_feature_mapping(struct hid_device *hdev,
				struct hid_haptic_device *haptic,
				struct hid_field *field, struct hid_usage
				*usage);
bool hid_haptic_check_pressure_unit(struct hid_haptic_device *haptic,
				    struct hid_input *hi, struct hid_field *field);
int hid_haptic_input_mapping(struct hid_device *hdev,
			     struct hid_haptic_device *haptic,
			     struct hid_input *hi,
			     struct hid_field *field, struct hid_usage *usage,
			     unsigned long **bit, int *max);
int hid_haptic_input_configured(struct hid_device *hdev,
				struct hid_haptic_device *haptic,
				struct hid_input *hi);
#ifdef CONFIG_PM
void hid_haptic_resume(struct hid_device *hdev, struct hid_haptic_device *haptic);
void hid_haptic_suspend(struct hid_device *hdev, struct hid_haptic_device *haptic);
#endif
int hid_haptic_init(struct hid_device *hdev, struct hid_haptic_device **haptic_ptr);
void hid_haptic_handle_press_release(struct hid_haptic_device *haptic);
bool hid_haptic_handle_input(struct hid_haptic_device *haptic);
void hid_haptic_pressure_reset(struct hid_haptic_device *haptic);
void hid_haptic_pressure_increase(struct hid_haptic_device *haptic,
				  __s32 pressure);
