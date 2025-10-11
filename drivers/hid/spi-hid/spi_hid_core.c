/*
 * Copyright (c) 2025 Amazon.com,  Inc. or its affiliates.  All rights reserved.
 * PROPRIETARY/CONFIDENTIAL.  USE IS SUBJECT TO LICENSE TERMS.
 */

#include <linux/crc32.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/err.h>
#include <linux/hid.h>
#include <linux/input.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/list.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>
#include <linux/string.h>
#include <linux/wait.h>
#include <linux/workqueue.h>
#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <linux/of_irq.h>
#include <linux/regulator/consumer.h>
#include <linux/gpio/consumer.h>

#include "spi_hid_core.h"
#include "hid-ilitek.h"

static struct timer_list my_timer;
static struct workqueue_struct *my_workqueue;
static struct work_struct my_work;
static struct timer_data *tdata;

static DEFINE_MUTEX(spi_hid_open_mut);
#define DTS_OF_NAME "tchip,ilitek"

const u8 aReportDescriptor[] =
{

    // =========================================================================
    // =========================================================================
    // Digitizers: Touch Screen
    // =========================================================================
    // =========================================================================
    0x05, 0x0d,                    // USAGE_PAGE (Digitizers)
    0x09, 0x04,                    // USAGE (Touch Screen)
    0xa1, 0x01,                    // COLLECTION (Application )
    // =========================================================================
    // Input Report: Touch
    // =========================================================================
    0x85, 0x01,               //   REPORT_ID (RID_TOUCH)
    0x75, 0x08,                    //   REPORT_SIZE (8)
    0x95, 0x04,                    //   REPORT_COUNT (4)
    0x81, 0x03,                    //   INPUT (Cnst,Var,Abs)  // Header & Length & Types

    // Finger 1 - 10
    FINGER_FORMAT, FINGER_FORMAT, FINGER_FORMAT, FINGER_FORMAT, FINGER_FORMAT,
    FINGER_FORMAT, FINGER_FORMAT, FINGER_FORMAT, FINGER_FORMAT, FINGER_FORMAT,

// 2byte Timstamp
    0x55, 0x0c,                    //     UNIT_EXPONENT (-4)
    0x66, 0x01, 0x10,              //     UNIT (SI Lin:Time)
    0x47, 0xff, 0xff, 0x00, 0x00,  //     PHYSICAL_MAXIMUM (65535)
    0x27, 0xff, 0xff, 0x00, 0x00,  //     LOGICAL_MAXIMUM (65535)
    0x09, 0x56,                    //     USAGE (Scan Time)
    0x75, 0x10,                    //     REPORT_SIZE (16)
    0x81, 0x02,

    0x75, 0x08,                    //   REPORT_SIZE (8)
    0x09, 0x54,                    //   USAGE (Contact count)
    0x25, 0x7f,                    //   LOGICAL_MAXIMUM (127)
    0x95, 0x01,                    //   REPORT_COUNT (1)
    0x81, 0x02,                    //   INPUT (Data,Var,Abs)

    0x75, 0x08,                    //   REPORT_SIZE (8)
    0x95, 0x03,                    //   REPORT_COUNT (3)
    0x81, 0x03,                    //   INPUT (Cnst,Var,Abs) // Report Switch & Psensor Key & Checksum
    // =========================================================================
    // Feature Report: Max Contact Num
    // =========================================================================
    0x85, 0x02,         //   REPORT_ID (RID_MAX_CONTACT)
    0x05, 0x0d,                    //   USAGE_PAGE (Digitizers)
    0x09, 0x55,                    //   USAGE (Contact Count Maximum)
    0x25, 0x0a,                    //   LOGICAL_MAXIMUM (10 )
    0x75, 0x08,                    //   REPORT_SIZE (8)
    0x95, 0x01,                    //   REPORT_COUNT (1 )
    0xb1, 0x02,                    //   FEATURE (Data,Var,Abs)
    // =========================================================================
    // Feature Report: WHQL
    // =========================================================================
    0x85, 0x04,                //   REPORT_ID (RID_WHQL)
    0x06, 0x00, 0xff,              //   USAGE_PAGE (Vendor Defined)
    0x09, 0xc5,                    //   USAGE (Vendor Usage 0xC5)
    0x26, 0xff, 0x00,              //   LOGICAL_MAXIMUM (255)
    0x75, 0x08,                    //   REPORT_SIZE (8)
    0x96, 0x00, 0x01,              //   REPORT_COUNT (256)
    0xb1, 0x02,                    //   FEATURE (Data,Var,Abs)
    0xc0,                          // END_COLLECTION of COLLECTION (Application )

    // =========================================================================
    // =========================================================================
    // Vendor Defined: Vendor Usage
    // =========================================================================
    // =========================================================================
    0x06, 0x00, 0xff,              // USAGE_PAGE (Vendor Defined)
    0x09, 0x01,                    // USAGE (Vendor Usage 0x01 )
    0xa1, 0x01,                    // COLLECTION (Application )
    // =========================================================================
    // Input Report: Vendor Usage
    // =========================================================================
    0x85, 0x03,              //   REPORT_ID (RID_VENDOR)
    0x09, 0x01,                    //   USAGE (Vendor Usage 0x01 )
    0x26, 0xff, 0x00,              //   LOGICAL_MAXIMUM (255)
    0x75, 0x08,                    //   REPORT_SIZE (8)

    0x96, ( (4000 - 3) & 0xFF ), ( (4000 - 3) >> 8 & 0xFF ), // REPORT_COUNT (3997)

    0x81, 0x02,                    //   INPUT (Data,Var,Abs)
    // =========================================================================
    // Output Report: Vendor Usage
    // =========================================================================
    0x85, 0x03,              //   REPORT_ID (RID_VENDOR)
    0x09, 0x01,                    //   USAGE (Vendor Usage 0x01 )
    0x95, ( 66 - 3 ),  //   REPORT_COUNT (MAX_OUTPUT_LEN - 3)
    0x91, 0x02,                    //   OUTPUT (Data,Var,Abs)
    // =========================================================================
    // Feature Report: Vendor Usage
    // =========================================================================
    0x85, 0x03,              //   REPORT_ID (RID_VENDOR_LONG_3)
    0x09, 0x01,                    //   USAGE (Vendor Usage 0x01 )
    0x95, ( 66 - 3 ),  //   REPORT_COUNT (MAX_OUTPUT_LEN - 3)
    0xb1, 0x02,                    //   FEATURE (Data,Var,Abs)
    // =========================================================================
    // Feature Report: Vendor Long Cmd 1
   // =========================================================================
    0x85, 0x05,       //   REPORT_ID (RID_VENDOR_LONG_3)
    0x09, 0x01,                    //   USAGE (Vendor Usage 0x01 )
    0x96, ( ( 300 - 3 ) & 0xFF ), ( ( ( 300 - 3 ) ) >> 8 & 0xFF ), //   REPORT_COUNT (HID_LONG_CMD_LEN_3 - 3)
    0xb1, 0x02,                    //   FEATURE (Data,Var,Abs)
    // =========================================================================
    // Feature Report: Vendor Long Cmd 2
    // =========================================================================
    0x85, 0x06,       //   REPORT_ID (RID_VENDOR_LONG_3)
    0x09, 0x01,                    //   USAGE (Vendor Usage 0x01 )
    0x96, ( ( 1500 - 3 ) & 0xFF ), ( ( ( 1500 - 3 ) ) >> 8 & 0xFF ), //   REPORT_COUNT (HID_LONG_CMD_LEN_3 - 3)
    0xb1, 0x02,                    //   FEATURE (Data,Var,Abs)
    // =========================================================================
    // Feature Report: Vendor Long Cmd 3
    // =========================================================================
    0x85, 0x07,       //   REPORT_ID (RID_VENDOR_LONG_3)
    0x09, 0x01,                    //   USAGE (Vendor Usage 0x01 )
    0x96, ( ( 2177 - 3 ) & 0xFF ), ( ( ( 2177 - 3 ) ) >> 8 & 0xFF ), //   REPORT_COUNT (HID_LONG_CMD_LEN_3 - 3)
    0xb1, 0x02,

    // =========================================================================
    // Feature Report: Vendor Long Cmd 4
    // =========================================================================
    0x85, 0x09,       //   REPORT_ID (RID_VENDOR_LONG_3)
    0x09, 0x01,                    //   USAGE (Vendor Usage 0x01 )
    0x96, ( ( 8196 - 3 ) & 0xFF ), ( ( ( 8196 - 3 ) ) >> 8 & 0xFF ), //   REPORT_COUNT (HID_LONG_CMD_LEN_3 - 3)
    0xb1, 0x02,

    0xc0,                          // END_COLLECTION of COLLECTION (Application )

    // =========================================================================
    // =========================================================================
    // Digitizers: Pen
    // =========================================================================
    // =========================================================================
    0x05, 0x0d,                    // USAGE_PAGE (Digitizers)
    0x09, 0x02,                    // USAGE (Pen)
    0xa1, 0x01,                    // COLLECTION (Application )
    // =========================================================================
    // Input Report: Pen
    // =========================================================================
    0x85, RID_PEN,                 //   REPORT_ID (RID_PEN)
    0x09, 0x20,                    //   USAGE (Stylus)
    0xa1, 0x00,                    //   COLLECTION (Physical)

    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x04,                    //     REPORT_COUNT (4)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Header & Length & Types

// 1byte PenSwitch01
    0x09, 0x42,                    //     USAGE (Tip Switch)
    0x09, 0x44,                    //     USAGE (Barrel Switch)
    0x09, 0x45,                    //     USAGE (Eraser Switch)
    0x09, 0x3c,                    //     USAGE ( invert)
    0x09, 0x32,                    //     USAGE ( in Range)
    0x15, 0x00,                    //     LOGICAL_MINIMUM (0 )
    0x25, 0x01,                    //     LOGICAL_MAXIMUM (1 )
    0x75, 0x01,                    //     REPORT_SIZE (1 )
    0x95, 0x05,                    //     REPORT_COUNT (5)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
    0x95, 0x03,                    //     REPORT_COUNT (3)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // PenSwitch01
// 1byte PenSwitch02
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x01,                    //     REPORT_COUNT (1 )
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // PenSwitch02
// 2byte X Tip
    0x05, 0x01,                    //     USAGE_PAGE (Generic Desktop)
    0x09, 0x30,                    //     USAGE (X)
    0x75, 0x10,                    //     REPORT_SIZE (16)
    0xa4,                          //     PUSH
    0x55, 0x0E,                    //     UNIT_EXPONENT (-2)
    0x65, 0x11,                    //     Unit (SI Lin: Length (cm) )
    0x35, 0x00,                    //     PHYSICAL_MINIMUM (0 )
    0x46, ( ( 16347 / 10 ) & 0xFF ), ( ( ( 16347 / 10 ) >> 8 ) & 0xFF ),    //     PHYSICAL_MAXIMUM

    0x26, ( 1608 & 0xFF ), ( ( 1608 >> 8 ) & 0xFF ), //     LOGICAL_MAXIMUM

    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Y Tip
    0x09, 0x31,                    //     USAGE (Y)
    0x35, 0x00,                    //     PHYSICAL_MINIMUM (0 )
    0x46, ( ( 26026 / 10 ) & 0xFF ), ( ( ( 26026 / 10 ) >> 8 ) & 0xFF ),  //     PHYSICAL_MAXIMUM


    0x26, ( 2560 & 0xFF ), ( ( 2560 >> 8 ) & 0xFF ), //     LOGICAL_MAXIMUM


    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
    0xb4,                          //     POP
// 4byte X & Y Ring
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x04,                    //     REPORT_COUNT (4)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Pen Ring XY

    0x05, 0x0d,                    //     USAGE_PAGE (Digitizers)

// 2byte X Tilt
    0x09, 0x3d,                    //     USAGE (X Tilt)
    0x55, 0x0e,                    //     UNIT_EXPONENT (-2)
    0x65, 0x14,                    //     UNIT (Eng Rot:Angular Pos)
    0x36, 0xd8, 0xdc,              //     PHYSICAL_MINIMUM (-9000)
    0x46, 0x28, 0x23,              //     PHYSICAL_MAXIMUM (9000)
    0x16, 0xd8, 0xdc,              //     LOGICAL_MINIMUM (-9000)
    0x26, 0x28, 0x23,              //     LOGICAL_MAXIMUM (9000)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x75, 0x10,                    //     REPORT_SIZE (16)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Y Tilt
    0x09, 0x3e,                    //     USAGE (Y Tilt)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Pressure
    0x09, 0x30,                    //     USAGE (Tip Pressure)
    0x15, 0x00,                    //     LOGICAL_MINIMUM (0)
    0x26, 0x00, 0x10,              //     LOGICAL_MAXIMUM (4096)
    0x75, 0x10,                    //     REPORT_SIZE (16)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 8byte PenID 1~8
    0x09, 0x5b,                    //     USAGE (Transducer Serial Number)
    0x17, 0x00, 0x00, 0x00, 0x80,  //     LOGICAL_MINIMUM (-2,147,483,648)
    0x27, 0xFF, 0xFF, 0xFF, 0x7F,  //     LOGICAL_MAXIMUM (2,147,483,647)
    0x75, 0x40,                    //     REPORT_SIZE (64)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs) 8 Byte

//  1byte Transducer Index
    0x09, 0x38,                    //     USAGE (Transducer Index)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x15, 0x00,                    //     LOGICAL_MINIMUM (0)
    0x25, 0x01,     //     LOGICAL_MAXIMUM (MAX_SUPPORTED_STYLI)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Barrel Pressure
    0x09, 0x31,                    //     USAGE (Barrel Pressure)
    0x75, 0x10,                    //     REPORT_SIZE (16)
    0x15, 0x00,                    //     LOGICAL_MINIMUM (0)
    0x26, 0x00, 0x10,              //     LOGICAL_MAXIMUM (4096)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Twist ( Azimuth )
    0x09, 0x41,                    //     USAGE (Twist)
    0x15, 0x00,                    //     LOGICAL_MINIMUM (0)
    0x27, 0xa0, 0x8c, 0x00, 0x00,  //     LOGICAL_MAXIMUM (36000)
    0x35, 0x00,                    //     PHYSICAL_MINIMUM (0)
    0x47, 0xa0, 0x8c, 0x00, 0x00,  //     PHYSICAL_MAXIMUM (36000)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Acceleration Axis X
    0x0a, 0x53, 0x04,              //     USAGE (Data Field: Acceleration Axis X)
    0x65, 0x00,                    //     UNIT (None)
    0x16, 0x01, 0xf8,              //     LOGICAL_MINIMUM (-2047)
    0x26, 0xff, 0x07,              //     LOGICAL_MAXIMUM (2047)
    0x75, 0x10,                    //     REPORT_SIZE (16)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Acceleration Axis Y
    0x0a, 0x54, 0x04,              //     USAGE (Data Field: Acceleration Axis Y)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Acceleration Axis Z
    0x0a, 0x55, 0x04,              //     USAGE (Data Field: Acceleration Axis Z)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Angular Velocity Axis X
    0x0a, 0x57, 0x04,              //     USAGE (Data Field: Angular Velocity Axis X)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Angular Velocity Axis Y
    0x0a, 0x58, 0x04,              //     USAGE (Data Field: Angular Velocity Axis Y)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Angular Velocity Axis Z
    0x0a, 0x59, 0x04,              //     USAGE (Data Field: Angular Velocity Axis Z)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Heading Axis X
    0x0a, 0x72, 0x04,              //     USAGE (Data Field: Heading X Axis)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Heading Axis Y
    0x0a, 0x73, 0x04,              //     USAGE (Data Field: Heading Y Axis)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Heading Axis Z
    0x0a, 0x74, 0x04,              //     USAGE (Data Field: Heading Z Axis)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 1byte Battery Strgngth
    0x05, 0x0d,                    //     USAGE_PAGE (Digitizers)
    0x09, 0x3b,                    //     USAGE (Battery Strength)
    0x15, 0x00,                    //     LOGICAL_MINIMUM (0)
    0x25, 0x64,                    //     LOGICAL_MAXIMUM (100)
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 4byte Transducer Serial Number vender 0~3
    0x06, 0x00, 0xff,              //     USAGE_PAGE (Vendor Defined Page 1)
    0x09, 0x5b,                    //     USAGE (Transducer Serial Number)
    0x75, 0x20,                    //     REPORT_SIZE (32)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 1byte Preferred Color
    0x05, 0x0d,                    //     USAGE_PAGE (Digitizers)
    0x09, 0x5c,                    //     USAGE (Preferred Color)
    0x26, 0xff, 0x00,              //     LOGICAL_MAXIMUM (255)
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 1byte Preferred Width
    0x09, 0x5e,                    //     USAGE (Preferred Line Width)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 6byte Preferred Type
    0xa1, 0x02,                    //     COLLECTION (Logical)
    0x15, 0x01,                    //     LOGICAL_MINIMUM (1)
    0x25, 0x06,                    //     LOGICAL_MAXIMUM (6)
    0x09, 0x72,                    //     USAGE (Ink)
    0x09, 0x73,                    //     USAGE (Pencil)
    0x09, 0x74,                    //     USAGE (Highlighter)
    0x09, 0x75,                    //     USAGE (Chisel Marker)
    0x09, 0x76,                    //     USAGE (Brush)
    0x09, 0x77,                    //     USAGE (No Preferred Line Style)
    0x81, 0x20,                    //     INPUT (Data,Ary,Abs,NPrf)
    0xc0,                          //     END_COLLECTION
// 2byte Vendor Usage 1
    0x06, 0x00, 0xff,              //     USAGE_PAGE (Vendor Defined Page 1)
    0x09, 0x01,                    //     USAGE (Vendor Usage 1)
    0x15, 0x00,                    //     LOGICAL_MINIMUM (0)
    0x27, 0xff, 0xff, 0x00, 0x00,  //     LOGICAL_MAXIMUM (65535)
    0x75, 0x10,                    //     REPORT_SIZE (16)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Scan Time
    0x05, 0x0d,                    //     USAGE_PAGE (Digitizers)
    0x55, 0x0c,                    //     UNIT_EXPONENT (-4)
    0x66, 0x01, 0x10,              //     UNIT (SI Lin:Time)
    0x47, 0xff, 0xff, 0x00, 0x00,  //     PHYSICAL_MAXIMUM (65535)
    0x27, 0xff, 0xff, 0x00, 0x00,  //     LOGICAL_MAXIMUM (65535)
    0x09, 0x56,                    //     USAGE (Scan Time)
    0x75, 0x10,                    //     REPORT_SIZE (16)
    0x81, 0x02,                    //     INPUT (Data,Var,Abs)
// 2byte Time Stamp
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x02,                    //     REPORT_COUNT (2)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Time Stamp
// 2byte Capability 0
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x02,                    //     REPORT_COUNT (2)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Capability 0
// 1byte Capability 2 H
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Capability 2 H
// 1byte Button N Sel
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Button N Sel
// 1byte VendorExtension
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // VendorExtension
// 1byte Preferred Color R
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Preferred Color R
// 1byte Preferred Color G
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Preferred Color G
// 1byte Preferred Color B
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Preferred Color B
//10byte Pen Section Reseved
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x0A,                    //     REPORT_COUNT (10)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Pen Section Reseved
// 1byte PSensor & Key
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // PSensor & Key
// 1byte Checksum
    0x75, 0x08,                    //     REPORT_SIZE (8)
    0x95, 0x01,                    //     REPORT_COUNT (1)
    0x81, 0x03,                    //     INPUT (Cnst,Var,Abs) // Checksum
    0xc0,                          //   END_COLLECTION of COLLECTION (Physical)

/////////////////////////////////////////////////////////////////////////////////////////
    // Get/Set Line Color
    0x85, 0xA0,// REPORT_ID ()
    0x09, 0x5c, // USAGE (Preferred Color)
    0xa1, 0x02, // COLLECTION (Logical)
    0x15, 0x00, // LOGICAL_MINIMUM (0)
    0x26, 0xff, 0x00, // LOGICAL_MAXIMUM (2)
    0x75, 0x08, // REPORT_SIZE (8)
    0x95, 0x01, // REPORT_COUNT (1)
    0x09, 0x38, // USAGE (Transducer Index)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x5c, // USAGE (Preferred Color)
    0x26, 0xff, 0x00, // LOGICAL_MAXIMUM (255)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x5d, // USAGE (Preferred Color is Locked)
    0x75, 0x01, // REPORT_SIZE (1)
    0x95, 0x01, // REPORT_COUNT (1)
    0x25, 0x01, // LOGICAL_MAXIMUM (1)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x95, 0x07, // REPORT_COUNT (7)
    0xb1, 0x03, // FEATURE (Cnst,Var,Abs)
    0xc0, // END_COLLECTION
/////////////////////////////////////////////////////////////////////////////////////////
    // Get/Set 24 bit Line Color
    0x85, 0xA1,// REPORT_ID ()
    0x09, 0x5c, // USAGE (Preferred Color)
    0xa1, 0x02, // COLLECTION (Logical)
    0x15, 0x00, // LOGICAL_MINIMUM (0)
    0x25, 0x01, // LOGICAL_MAXIMUM (2)
    0x75, 0x08, // REPORT_SIZE (8)
    0x95, 0x01, // REPORT_COUNT (1)
    0x09, 0x38, // USAGE (Transducer Index)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x5c, // USAGE (Preferred Color)
    0x27, 0xff, 0xff, 0xff, 0x00, // LOGICAL_MAXIMUM (0xFFFFFF)
    0x75, 0x18, // REPORT_SIZE (24)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x6f, // USAGE (No Preferred Color)
    0x75, 0x01, // REPORT_SIZE (1)
    0x25, 0x01, // LOGICAL_MAXIMUM (1)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x5d, // USAGE (Preferred Color is Locked)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x95, 0x07, // REPORT_COUNT (6)
    0xb1, 0x03, // FEATURE (Cnst,Var,Abs)
    0xc0, // END_COLLECTION
/////////////////////////////////////////////////////////////////////////////////////////
    // Get/Set Line Width
    0x85, 0xA2,// REPORT_ID ()
    0x09, 0x5e, // USAGE (Preferred Line Width)
    0xa1, 0x02, // COLLECTION (Logical)
    0x09, 0x38, // USAGE (Transducer Index)
    0x15, 0x00, // LOGICAL_MINIMUM (0)
    0x25, 0x01, // LOGICAL_MAXIMUM (2)
    0x75, 0x08, // REPORT_SIZE (8)
    0x95, 0x01, // REPORT_COUNT (1)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x5e, // USAGE (Preferred Line Width)
    0x26, 0xff, 0x00, // LOGICAL_MAXIMUM (255)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x5f, // USAGE (Preferred Line Width is Locked)
    0x75, 0x01, // REPORT_SIZE (1)
    0x25, 0x01, // LOGICAL_MAXIMUM (1)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x75, 0x07, // REPORT_SIZE (7)
    0xb1, 0x03, // FEATURE (Cnst,Var,Abs)
    0xc0, // END_COLLECTION
///////////////////////////////////////////////////////////////////////////////////////
    // Get/Set Line Style
    0x85, 0xA3,// REPORT_ID ()
    0x09, 0x70, // USAGE (Preferred Line Style)
    0xa1, 0x02, // COLLECTION (Logical)
    0x75, 0x08, // REPORT_SIZE (8)
    0x95, 0x01, // REPORT_COUNT (1)
    0x15, 0x00, // LOGICAL_MINIMUM (0)
    0x25, 0x01, // LOGICAL_MAXIMUM (2)
    0x09, 0x38, // USAGE (Transducer Index)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x70, // USAGE (Preferred Line Style)
    0xa1, 0x02, // COLLECTION (Logical)
    0x25, 0x06, // LOGICAL_MAXIMUM (5)
    0x09, 0x72, // USAGE (Ink)
    0x09, 0x73, // USAGE (Pencil)
    0x09, 0x74, // USAGE (Highlighter)
    0x09, 0x75, // USAGE (Chisel Marker)
    0x09, 0x76, // USAGE (Brush)
    0x09, 0x77, // USAGE (No preference)
    0xb1, 0x20, // FEATURE (Data,Ary,Abs,NPrf)
    0xc0, // END_COLLECTION
    0x09, 0x71, // USAGE (Preferred Line Style is Locked)
    0x75, 0x01, // REPORT_SIZE (1)
    0x25, 0x01, // LOGICAL_MAXIMUM (1)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x75, 0x07, // REPORT_SIZE (7)
    0xb1, 0x03, // FEATURE (Cnst,Var,Abs)
    0xc0, // END_COLLECTION
///////////////////////////////////////////////////////////////////////////////////////
    // Get/Set Diagnostic
    0x85, 0xA7, // REPORT_ID ()
    0x09, 0x80, // USAGE (Digitizer Diagnostic)
    0x15, 0x00, // LOGICAL_MINIMUM (0)
    0x25, 0xff, // LOGICAL_MAXIMUM (-1)
    0x75, 0x40, // REPORT_SIZE (64)
    0x95, 0x01, // REPORT_COUNT (1)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
///////////////////////////////////////////////////////////////////////////////////////
    // Get/Set Buttons
    0x85, 0xA4,// REPORT_ID ()
    0x09, 0x44, // USAGE (Barrel Switch)
    0xa1, 0x02, // COLLECTION (Logical)
    0x09, 0x38, // USAGE (Transducer Index)
    0x75, 0x08, // REPORT_SIZE (8)
    0x95, 0x01, // REPORT_COUNT (1)
    0x25, 0x01, // LOGICAL_MAXIMUM (2)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x15, 0x01, // LOGICAL_MINIMUM (0)
    0x25, 0x03, // LOGICAL_MAXIMUM (5)
    0x09, 0x44, // USAGE (Barrel Switch)
    0xa1, 0x02, // COLLECTION (Logical)
    0x09, 0xa4, // USAGE (Switch Unimplemented)
    0x09, 0x44, // USAGE (Barrel Switch)
    0x09, 0x5a, // USAGE (Secondary Barrel Switch)
    0x09, 0x45, // USAGE (Eraser)
    0x09, 0xa3, // USAGE (Switch Disabled)
    0xb1, 0x20, // FEATURE (Data,Ary,Abs,NPrf)
    0xc0, // END_COLLECTION
    0x09, 0x5a, // USAGE (Secondary Barrel Switch)
    0xa1, 0x02, // COLLECTION (Logical)
    0x09, 0xa4, // USAGE (Switch Unimplemented)
    0x09, 0x44, // USAGE (Barrel Switch)
    0x09, 0x5a, // USAGE (Secondary Barrel Switch)
    0x09, 0x45, // USAGE (Eraser)
    0x09, 0xa3, // USAGE (Switch Disabled)
    0xb1, 0x20, // FEATURE (Data,Ary,Abs,NPrf)
    0xc0, // END_COLLECTION
    0x09, 0x45, // USAGE (Eraser)
    0xa1, 0x02, // COLLECTION (Logical)
    0x09, 0xa4, // USAGE (Switch Unimplemented)
    0x09, 0x44, // USAGE (Barrel Switch)
    0x09, 0x5a, // USAGE (Secondary Barrel Switch)
    0x09, 0x45, // USAGE (Eraser)
    0x09, 0xa3, // USAGE (Switch Disabled)
    0xb1, 0x20, // FEATURE (Data,Ary,Abs,NPrf)
    0xc0, // END_COLLECTION
    0xc0, // END_COLLECTION
///////////////////////////////////////////////////////////////////////////////////////
    // Get Firmware Version
    0x85, 0xA5,// REPORT_ID ()
    0x75, 0x08,          //   REPORT_SIZE (08)
    0x95, 0x01,          //   REPORT_COUNT (1)
    0x05, 0x0d,          //   USAGE_PAGE (Digitizers)
    0x09, 0x90,          //   USAGE (Transducer Software Info.)
    0xa1, 0x02,          //   COLLECTION (Logical)
    0x09, 0x38,          //     USAGE (Transducer Index)
    0x15, 0x00,          //     LOGICAL_MINIMUM (0)
    0x25, 0x02,          //     LOGICAL_MAXIMUM (2)
    0xb1, 0x02,          //     FEATURE (Data,Var,Abs)
    0x09, 0x5b,          //     USAGE (Transducer Serial Number)
    0x17, 0x00, 0x00, 0x00, 0x80, //     LOGICAL_MINIMUM
    0x27, 0xff, 0xff, 0xff, 0x7f, //     LOGICAL_MAXIMUM
    0x75, 0x40,          //     REPORT_SIZE (64)
    0xb1, 0x02,          //     FEATURE (Data,Var,Abs)
    0x09, 0x6e,          //     USAGE (Transducer Serial Number Part 2)
    0x75, 0x20,          //     REPORT_SIZE (32)
    0xb1, 0x02,          //     FEATURE (Data,Var,Abs)
    0x09, 0x91,          //     Usage(Transducer Vendor ID)
    0x75, 0x10,          //     REPORT_SIZE (16)
    0x15, 0x00,          //     LOGICAL_MINIMUM (0)
    0x26, 0xff, 0x0f,       //     LOGICAL_MAXIMUM (4095)
    0xb1, 0x02,          //     FEATURE (Data,Var,Abs)
    0x09, 0x92,          //     Usage(Transducer Product ID)
    0x27, 0xff, 0xff, 0x00, 0x00, //     LOGICAL_MAXIMUM
    0xb1, 0x02,          //     FEATURE (Data,Var,Abs)
    0x05, 0x06,          //     USAGE_PAGE (Generic Device)
    0x09, 0x2a,          //     USAGE (Software Version )
    0x75, 0x08,          //     REPORT_SIZE (8)
    0x26, 0xff, 0x00,       //     LOGICAL_MAXIMUM (255)
    0xa1, 0x02,          //     COLLECTION (Logical)
    0x09, 0x2d,          //       USAGE (Major)
    0xb1, 0x02,          //       FEATURE (Data,Var,Abs)
    0x09, 0x2e,          //       USAGE (Minor)
    0xb1, 0x02,          //       FEATURE (Data,Var,Abs)
    0xc0,             //     END_COLLECTION
    0xc0,             //   END_COLLECTION
///////////////////////////////////////////////////////////////////////////////////////
    // Get USI Version
    0x85, 0xA6,// REPORT_ID ()
    0x05, 0x06, // USAGE_PAGE (Generic Device)
    0x09, 0x2b, // USAGE (Protocol Version )
    0xa1, 0x02, // COLLECTION (Logical)
    0x05, 0x0d, // USAGE_PAGE (Digitizers)
    0x25, 0x01, // LOGICAL_MAXIMUM (2)
    0x09, 0x38, // USAGE (TransducerIndex)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x05, 0x06, // USAGE_PAGE (Generic Device)
    0x09, 0x2b, // USAGE (Protocol Version )
    0xa1, 0x02, // COLLECTION (Logical)
    0x09, 0x2d, // USAGE (Major)
    0x26, 0xff, 0x00, // LOGICAL_MAXIMUM (255)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0x09, 0x2e, // USAGE (Minor)
    0xb1, 0x02, // FEATURE (Data,Var,Abs)
    0xc0, // END_COLLECTION
    0xc0, // END_COLLECTION
///////////////////////////////////////////////////////////////////////////////////////

    0xc0,                          // END_COLLECTION of COLLECTION (Application )

};


static struct hid_ll_driver spi_hid_ll_driver;

static void spi_hid_populate_read_approvals(struct spi_hid_of_config *conf,
		u8 *header_buf, u8 *body_buf)
{
	header_buf[0] = conf->read_opcode;
	header_buf[1] = (conf->input_report_header_address >> 16) & 0xff;
	header_buf[2] =	(conf->input_report_header_address >> 8) & 0xff;
	header_buf[3] =	(conf->input_report_header_address >> 0) & 0xff;
	header_buf[4] = SPI_HID_READ_APPROVAL_CONSTANT;

	body_buf[0] = conf->read_opcode;
	body_buf[1] = (conf->input_report_body_address >> 16) & 0xff;
	body_buf[2] = (conf->input_report_body_address >> 8) & 0xff;
	body_buf[3] = (conf->input_report_body_address >> 0) & 0xff;
	body_buf[4] = SPI_HID_READ_APPROVAL_CONSTANT;
}

static void spi_hid_parse_dev_desc(struct spi_hid_device_desc_raw *raw,
		struct spi_hid_device_descriptor *desc)
{
	desc->hid_version = le16_to_cpu(raw->bcdVersion);
	desc->report_descriptor_length = le16_to_cpu(raw->wReportDescLength);
	desc->max_input_length = le16_to_cpu(raw->wMaxInputLength);
	desc->max_output_length = le16_to_cpu(raw->wMaxOutputLength);

	/* FIXME: multi-fragment not supported, field below not used */
	desc->max_fragment_length = le16_to_cpu(raw->wMaxFragmentLength);

	desc->vendor_id = le16_to_cpu(raw->wVendorID);
	desc->product_id = le16_to_cpu(raw->wProductID);
	desc->version_id = le16_to_cpu(raw->wVersionID);
	desc->no_output_report_ack = le16_to_cpu(raw->wFlags) & BIT(0);
}

static void spi_hid_populate_input_header(u8 *buf,
		struct spi_hid_input_header *header)
{
	header->version            = buf[0] & 0xf;
	header->report_length      = le16_to_cpu((buf[1] | ((buf[2] & 0x3f) << 8)) * 4);
	header->last_fragment_flag = (buf[2] & 0x40) >> 6;
	header->sync_const         = buf[3];
}

static void spi_hid_populate_input_body(u8 *buf,
		struct spi_hid_input_body *body)
{
	body->report_type = buf[0];
	body->content_length = le16_to_cpu(buf[1] | (buf[2] << 8));
	body->content_id = buf[3];
}

static void spi_hid_input_report_prepare(struct spi_hid_input_buf *buf,
		struct spi_hid_input_report *report)
{
	struct spi_hid_input_header header;
	struct spi_hid_input_body body;

	spi_hid_populate_input_header(buf->header, &header);
	spi_hid_populate_input_body(buf->body, &body);
	report->report_type = body.report_type;
	report->content_length = body.content_length;
	report->content_id = body.content_id;
	report->content = buf->content;
}

static void spi_hid_populate_output_header(u8 *buf,
		struct spi_hid_of_config *conf,
		struct spi_hid_output_report *report)
{
	buf[0] = conf->write_opcode;
	buf[1] = (conf->output_report_address >> 16) & 0xff;
	buf[2] = (conf->output_report_address >> 8) & 0xff;
	buf[3] = (conf->output_report_address >> 0) & 0xff;
	buf[4] = report->report_type;
	buf[5] = report->content_length & 0xff;
	buf[6] = (report->content_length >> 8) & 0xff;
	buf[7] = report->content_id;
}

static int spi_hid_input_sync(struct spi_hid *shid, void *buf, u16 length,
		bool is_header)
{
	int ret = 0;
	u8 header_tmp[SPI_HID_READ_APPROVAL_LEN] = { 0 };
	const char *label = is_header ? "spi_hid[header] " : "spi_hid[body] ";
	u8 *tx_buf = NULL;

	tx_buf = kzalloc(length, GFP_KERNEL);
	if (!tx_buf) {
		ret = -ENOMEM;
		goto out;
	}

	shid->input_transfer[0].tx_buf = is_header ? shid->read_approval_header :
						shid->read_approval_body;
	shid->input_transfer[0].len = SPI_HID_READ_APPROVAL_LEN;
	shid->input_transfer[0].rx_buf = header_tmp;

	shid->input_transfer[1].rx_buf = buf;
	shid->input_transfer[1].len = length;
	shid->input_transfer[1].tx_buf = tx_buf;

	spi_message_init_with_transfers(&shid->input_message,
			shid->input_transfer, 2);

	ret = spi_sync(shid->spi, &shid->input_message);
	print_hex_dump(KERN_ERR, "spi_hid[approval write] buffer: ",
						DUMP_PREFIX_NONE, 16, 1,
						shid->input_transfer[0].tx_buf,
						SPI_HID_READ_APPROVAL_LEN,
						false);
	print_hex_dump(KERN_ERR, "spi_hid[approval read] buffer: ",
						DUMP_PREFIX_NONE, 16, 1,
						shid->input_transfer[0].rx_buf,
						SPI_HID_READ_APPROVAL_LEN,
						false);
	print_hex_dump(KERN_ERR, label,
					DUMP_PREFIX_NONE, 16, 1,
					buf,
					length,
					false);
	if (ret || header_tmp[1] != FW_STATUS_ALIVE) {
		if (ret) {
			ILI_ERR("Error starting async transfer: %d, resetting\n", ret);
		} else {
			ret = -EINVAL;
			atomic_set(&ilits->irq_after_recovery, START);
			ILI_ERR("Response mismatch: header_tmp[1]=0x%02X (expected 0xA3), starting"
					" recovery\n", header_tmp[1]);
		}

		shid->bus_error_count++;
		shid->bus_last_error = ret;
		/*error handle*/
		if (atomic_read(&ilits->irq_after_recovery)) {
			ili_irq_disable();
			ili_ic_get_pc_counter(DO_SPI_RECOVER);

			if (ilits->cascade_info_block.nNum != 0) {
				ilits->client_wr_ctrl = 1;
				ili_ic_get_pc_counter(DO_SPI_RECOVER);
				ilits->client_wr_ctrl = 0;
			}

			ILI_ERR("SPI ACK failed, doing spi recovery\n");
			ili_spi_recovery();
			ili_irq_enable();
			msleep(100);

			atomic_set(&ilits->irq_after_recovery, END);
		}
		/*error handle end*/
	}

	if (tx_buf) {
		kfree(tx_buf);
	}
out:
	return ret;
}

static int spi_hid_output(struct spi_hid *shid, void *buf, u16 length)
{
	struct spi_transfer transfer;
	struct spi_message message;
	int ret = 0;
	u8 *rx_buf = NULL;

	rx_buf = kzalloc(length, GFP_KERNEL);
	if (!rx_buf) {
		ret = -ENOMEM;
		goto out;
	}

	memset(&transfer, 0, sizeof(transfer));

	transfer.tx_buf = buf;
	transfer.len = length;
	transfer.rx_buf = rx_buf;
	print_hex_dump(KERN_ERR, "spi_hid[output] buffer: ",
					DUMP_PREFIX_NONE, 16, 1,
					buf,
					length,
					false);

	spi_message_init_with_transfers(&message, &transfer, 1);

	ret = spi_sync(shid->spi, &message);

	if (ret) {
		shid->bus_error_count++;
		shid->bus_last_error = ret;
	}
	if (rx_buf) {
		kfree(rx_buf);
	}
out:
	return ret;
}

static struct hid_device *spi_hid_disconnect_hid(struct spi_hid *shid)
{
	struct hid_device *hid = shid->hid;

	shid->hid = NULL;

	return hid;
}

static void spi_hid_stop_hid(struct spi_hid *shid)
{
	struct hid_device *hid = NULL;

	if (shid) {
		cancel_work_sync(&shid->create_device_work);
		hid = spi_hid_disconnect_hid(shid);
		if (hid) {
			hid_destroy_device(hid);
		}
	}
}

static int spi_hid_send_output_report(struct spi_hid *shid,
		struct spi_hid_output_report *report)
{
	struct spi_hid_output_buf *buf = &shid->output;
	u16 report_length = 0;
	u16 padded_length = 0;
	u8 padding = 0;
	int ret = 0;

	if (report->content_length > shid->desc.max_output_length) {
		ILI_ERR("Output report too big, content_length 0x%x\n",
						report->content_length);
		ret = -E2BIG;
		goto out;
	}

	spi_hid_populate_output_header(buf->header, &shid->conf, report);

	if (report->content_length)
		memcpy(&buf->content, report->content, report->content_length);

	report_length = sizeof(buf->header) + report->content_length;
	padded_length = round_up(report_length,	4);
	padding = padded_length - report_length;
	memset(&buf->content[report->content_length], 0, padding);

	ret = spi_hid_output(shid, buf, padded_length);
	if (ret) {
		ILI_ERR("Failed output transfer\n");
		goto out;
	}

	return 0;

out:
	return ret;
}

static int spi_hid_sync_request(struct spi_hid *shid,
		struct spi_hid_output_report *report)
{
	int ret = 0;

	reinit_completion(&shid->output_done);

	ret = spi_hid_send_output_report(shid, report);
	if (ret) {
		ILI_ERR("Failed to transfer output report\n");
		return ret;
	}

	ret = wait_for_completion_interruptible_timeout(&shid->output_done,
			msecs_to_jiffies(ilits->wait_int_timeout));

	if (ret == 0) {
		ILI_ERR("Response timed out\n");
		return -ETIMEDOUT;
	}

	return 0;
}

/*
 * Handle the reset response from the FW by sending a request for the device
 * descriptor.
 */
static void spi_hid_reset_response_work(struct work_struct *work)
{
	struct spi_hid *shid =
		container_of(work, struct spi_hid, reset_response_work);
	struct spi_hid_output_report report = {
		.report_type = SPI_HID_OUTPUT_REPORT_TYPE_DEVICE_DESC_REQUEST,
		.content_length = 0x0,
		.content_id = SPI_HID_OUTPUT_REPORT_CONTENT_ID_DESC_REQUEST,
		.content = NULL,
	};
	int ret = 0;

	if (shid->ready) {
		ILI_ERR("Spontaneous FW reset!\n");
		shid->dir_count++;
	}

	ILI_INFO("reset response work\n");
	if (flush_work(&shid->create_device_work))
		ILI_ERR("Reset handler waited for create_device_work\n");

	mutex_lock(&shid->output_lock);
	ret = spi_hid_sync_request(shid, &report);
	mutex_unlock(&shid->output_lock);
	if (ret) {
		ILI_ERR("Failed to send device descriptor request\n");
	}
}

static int spi_hid_input_report_handler(struct spi_hid *shid,
		struct spi_hid_input_buf *buf)
{
	struct spi_hid_input_report r;
	int ret = 0;

	if (!shid->ready || !shid->hid) {
		ILI_ERR("input validate fail, shid->ready = %d\n", shid->ready);
		return -EINVAL;
	}

	spi_hid_input_report_prepare(buf, &r);

	ret = hid_input_report(shid->hid, HID_INPUT_REPORT,
			r.content - 1,
			r.content_length + 1, 1);

	if (ret == -ENODEV || ret == -EBUSY) {
		ILI_ERR("ignoring report --> %d\n", ret);
	} else if (ret) {
		ILI_ERR("Bad input report, error %d\n", ret);
	}

	return ret;
}

static void spi_hid_response_handler(struct spi_hid *shid,
		struct spi_hid_input_buf *buf)
{
	/* completion_done returns 0 if there are waiters, otherwise 1 */
	if (completion_done(&shid->output_done)) {
		ILI_ERR("Unexpected response report\n");
	} else {
		if (shid->input.body[0] ==
				SPI_HID_INPUT_REPORT_TYPE_REPORT_DESC ||
			shid->input.body[0] ==
				SPI_HID_INPUT_REPORT_TYPE_GET_FEATURE_RESP) {
			size_t response_length = (shid->input.body[1] |
					(shid->input.body[2] << 8)) +
					sizeof(shid->input.body);
			memcpy(shid->response.body, shid->input.body, 4);
			memcpy(shid->response.content, shid->input.content, response_length - 4);
		}
		complete(&shid->output_done);
	}
}

/*
 * This function returns the length of the report descriptor, or a negative
 * error code if something went wrong.
 */
static int spi_hid_report_descriptor_request(struct spi_hid *shid)
{
	int ret = 0;
	struct spi_hid_output_report report = {
		.report_type = SPI_HID_OUTPUT_REPORT_TYPE_REPORT_DESC_REQUEST,
		.content_length = 0,
		.content_id = SPI_HID_OUTPUT_REPORT_CONTENT_ID_DESC_REQUEST,
		.content = NULL,
	};

	ret =  spi_hid_sync_request(shid, &report);
	if (ret) {
		ILI_ERR("Expected report descriptor not received! Error %d\n", ret);
		goto out;
	}

	ret = (shid->response.body[1] | (shid->response.body[2] << 8));
	if (ret != shid->desc.report_descriptor_length) {
		ret = min_t(unsigned int, ret,
			shid->desc.report_descriptor_length);
		ILI_ERR("Received report descriptor length doesn't match device descriptor field, "
				"using min of the two: %d\n", ret);
	}

out:
	return ret;
}

static void spi_hid_process_input_report(struct spi_hid *shid,
		struct spi_hid_input_buf *buf)
{
	struct spi_hid_input_header header;
	struct spi_hid_input_body body;
	struct spi_hid_device_desc_raw *raw = NULL;
	int ret = 0;

	spi_hid_populate_input_header(buf->header, &header);
	spi_hid_populate_input_body(buf->body, &body);

	if (body.content_length > header.report_length) {
		ILI_ERR("Bad body length %d > %d\n", body.content_length,
							header.report_length);
		return;
	}

	switch (body.report_type) {
	case SPI_HID_INPUT_REPORT_TYPE_DATA:
		ret = spi_hid_input_report_handler(shid, buf);
		if (ret)
			ILI_ERR("hid input report fail %d", ret);
		break;
	case SPI_HID_INPUT_REPORT_TYPE_RESET_RESP:
		ILI_INFO("Input Report type reset\n");
		spi_hid_response_handler(shid, buf);
		schedule_work(&shid->reset_response_work);
		break;
	case SPI_HID_INPUT_REPORT_TYPE_DEVICE_DESC:
		ILI_INFO("Get input device desc\n");
		/* Mark the completion done to avoid timeout */
		spi_hid_response_handler(shid, buf);

		/* Reset attempts at every device descriptor fetch */
		shid->attempts = 0;

		raw = (struct spi_hid_device_desc_raw *)buf->content;

		/* Validate device descriptor length before parsing */
		if (body.content_length != SPI_HID_DEVICE_DESCRIPTOR_LENGTH) {
			ILI_ERR("Invalid content length %d, expected %d\n",
				body.content_length, SPI_HID_DEVICE_DESCRIPTOR_LENGTH);
			break;
		}

		if (le16_to_cpu(raw->wDeviceDescLength) !=
					SPI_HID_DEVICE_DESCRIPTOR_LENGTH) {
			ILI_ERR("Invalid wDeviceDescLength %d, expected %d\n",
				raw->wDeviceDescLength, SPI_HID_DEVICE_DESCRIPTOR_LENGTH);
			break;
		}

		spi_hid_parse_dev_desc(raw, &shid->desc);

		if (shid->desc.hid_version != SPI_HID_SUPPORTED_VERSION) {
			ILI_ERR("Unsupported device descriptor version %4x\n",
				shid->desc.hid_version);
			break;
		}

		if (!shid->hid) {
			ILI_INFO("create device work in\n");
			schedule_work(&shid->create_device_work);
		}

		break;
	case SPI_HID_INPUT_REPORT_TYPE_SET_OUTPUT_REPORT_RESP:
		if (shid->desc.no_output_report_ack) {
			ILI_ERR("Unexpected output report response\n");
			break;
		}
		fallthrough;
	case SPI_HID_INPUT_REPORT_TYPE_GET_FEATURE_RESP:
	case SPI_HID_INPUT_REPORT_TYPE_SET_FEATURE_RESP:
		fallthrough;
	case SPI_HID_INPUT_REPORT_TYPE_REPORT_DESC:
		spi_hid_response_handler(shid, buf);
		break;
	/*
	 * FIXME: sending GET_INPUT and COMMAND reports not supported, thus
	 * throw away responses to those, they should never come.
	 */
	case SPI_HID_INPUT_REPORT_TYPE_GET_INPUT_REPORT_RESP:
	case SPI_HID_INPUT_REPORT_TYPE_COMMAND_RESP:
		ILI_ERR("Not a supported report type: 0x%x\n", body.report_type);
		break;
	default:
		ILI_ERR("Unknown input report: 0x%x\n", body.report_type);
		break;
	}
}

static int spi_hid_bus_validate_header(struct spi_hid *shid,
		struct spi_hid_input_header *header)
{
	if (header->version != SPI_HID_INPUT_HEADER_VERSION) {
		ILI_ERR("Unknown input report version (v 0x%x)\n", header->version);
		return -EINVAL;
	}

	if (shid->desc.max_input_length != 0 &&
			header->report_length > shid->desc.max_input_length) {
		ILI_ERR("Input report body size %u > max expected of %u\n",
				header->report_length, shid->desc.max_input_length);
		return -EMSGSIZE;
	}

	if (header->last_fragment_flag != 1) {
		ILI_ERR("Multi-fragment reports not supported\n");
		return -EOPNOTSUPP;
	}

	if (header->sync_const != SPI_HID_INPUT_HEADER_SYNC_BYTE) {
		ILI_ERR("Invalid input report sync constant (0x%x)\n",
				header->sync_const);
		return -EINVAL;
	}

	return 0;
}

static int spi_hid_create_device(struct spi_hid *shid)
{
	int ret = 0;
	struct hid_device *hid = NULL;

	hid = hid_allocate_device();

	if (IS_ERR(hid)) {
		ILI_ERR("Failed to allocate hid device: %ld\n",
				PTR_ERR(hid));
		ret = PTR_ERR(hid);
		return ret;
	}

	hid->driver_data = shid->spi;
	hid->ll_driver = &spi_hid_ll_driver;
	hid->dev.parent = &shid->spi->dev;
	hid->bus = BUS_SPI;
	hid->version = shid->desc.hid_version;
	hid->vendor = shid->desc.vendor_id;
	hid->product = shid->desc.product_id;

	snprintf(hid->name, sizeof(hid->name), "ili-hid-%04hX:%04hX",
			hid->vendor, hid->product);
	strscpy(hid->phys, dev_name(&shid->spi->dev), sizeof(hid->phys));

	shid->hid = hid;

	ret = hid_add_device(hid);
	if (ret) {
		ILI_ERR("Failed to add hid device: %d\n", ret);
		/*
		 * We likely got here because report descriptor request timed
		 * out. Let's disconnect and destroy the hid_device structure.
		 */
		hid = spi_hid_disconnect_hid(shid);
		if (hid)
			hid_destroy_device(hid);
		return ret;
	}

	return 0;
}

static void spi_hid_create_device_work(struct work_struct *work)
{
	struct spi_hid *shid =
		container_of(work, struct spi_hid, create_device_work);
	int ret = 0;

	ret = spi_hid_create_device(shid);
	if (ret) {
		ILI_ERR("%s: Failed to create hid device\n", __func__);
		return;
	}

	ILI_INFO("%s: after spi_hid_create_device\n", __func__);
}

static int spi_hid_get_request(struct spi_hid *shid, u8 content_id)
{
	int ret = 0;
	struct spi_hid_output_report report = {
		.report_type = SPI_HID_OUTPUT_REPORT_TYPE_HID_GET_FEATURE,
		.content_length = 0,
		.content_id = content_id,
		.content = NULL,
	};

	ret = spi_hid_sync_request(shid, &report);
	if (ret) {
		ILI_ERR("Expected get request response not received! Error %d\n", ret);
	}

	return ret;
}

static int spi_hid_set_request(struct spi_hid *shid,
		u8 *arg_buf, u16 arg_len, u8 content_id)
{
	struct spi_hid_output_report report = {
		.report_type = SPI_HID_OUTPUT_REPORT_TYPE_HID_SET_FEATURE,
		.content_length = arg_len,
		.content_id = content_id,
		.content = arg_buf,
	};

	return spi_hid_sync_request(shid, &report);
}

int spi_hid_device_reset_request(struct spi_hid *shid)
{
	int ret = 0;
	struct spi_hid_output_report report = {
		.report_type = SPI_HID_OUTPUT_REPORT_TYPE_RESET,
		.content_length = 0x0,
		.content_id = SPI_HID_OUTPUT_REPORT_CONTENT_ID_RESET,
		.content = NULL,
	};

	mutex_lock(&shid->output_lock);
	ret = spi_hid_sync_request(shid, &report);
	mutex_unlock(&shid->output_lock);

	return ret;
}

static irqreturn_t spi_hid_dev_irq_top_half(int irq, void *_shid)
{
	if (atomic_read(&ilits->cmd_int_check) == ENABLE) {
		atomic_set(&ilits->cmd_int_check, DISABLE);
		ILI_INFO("CMD INT detected, ignore\n");
		wake_up(&(ilits->inq));
		return IRQ_HANDLED;
	}

	if (atomic_read(&ilits->mp_stat) || atomic_read(&ilits->tp_reset) ||
		atomic_read(&ilits->esd_stat) || atomic_read(&ilits->tp_sleep) ||
		atomic_read(&ilits->ignore_report) || atomic_read(&ilits->tp_sw_mode) ||
		atomic_read(&ilits->irq_after_recovery) ||
		atomic_read(&ilits->fw_stat)) {
		ILI_INFO("ignore interrupt, mp_stat = %d, tp_reset = %d, esd_stat = %d, \
				tp_sleep = %d, ignore_report = %d, tp_sw_mode = %d, \
				irq_after_recovery = %d, fw_stat = %d,\n",
				atomic_read(&ilits->mp_stat), atomic_read(&ilits->tp_reset),
				atomic_read(&ilits->esd_stat), atomic_read(&ilits->tp_sleep),
				atomic_read(&ilits->ignore_report), atomic_read(&ilits->tp_sw_mode),
				atomic_read(&ilits->irq_after_recovery),
				atomic_read(&ilits->fw_stat));
		return IRQ_HANDLED;
	}

	return IRQ_WAKE_THREAD;
}

static irqreturn_t spi_hid_dev_irq(int irq, void *_shid)
{
	struct spi_hid *shid = _shid;
	struct spi_hid_input_header header;
	int ret = 0;

	mutex_lock(&ilits->touch_mutex);

	ret = spi_hid_input_sync(shid, shid->input.header,
			sizeof(shid->input.header), true);
	if (ret) {
		ILI_ERR("Failed to transfer header: %d\n", ret);
		goto out;
	}

	if (shid->input_message.status < 0) {
		ILI_ERR("Error reading header: %d\n", shid->input_message.status);
		shid->bus_error_count++;
		shid->bus_last_error = shid->input_message.status;
		goto out;
	}

	spi_hid_populate_input_header(shid->input.header, &header);

	ret = spi_hid_bus_validate_header(shid, &header);
	if (ret) {
		ILI_ERR("Failed to validate header: %d\n", ret);
		print_hex_dump(KERN_ERR, "spi_hid: header buffer: ",
						DUMP_PREFIX_NONE, 16, 1,
						shid->input.header,
						sizeof(shid->input.header),
						false);
		shid->bus_error_count++;
		shid->bus_last_error = ret;
		goto out;
	}

	if (header.report_length > (sizeof(shid->input.content) + sizeof(shid->input.body))) {
		ILI_ERR("report_length = %d, out of limit\n",header.report_length);
		goto out;
	}
	ret = spi_hid_input_sync(shid, shid->input.body, header.report_length,
				false);
	if (ret)
		ILI_ERR("Failed to transfer body: %d\n", ret);

	if (shid->input_message.status < 0) {
		ILI_ERR("Error reading body: %d\n", shid->input_message.status);
		shid->bus_error_count++;
		shid->bus_last_error = shid->input_message.status;
		goto out;
	}

	spi_hid_process_input_report(shid, &shid->input);

out:

	mutex_unlock(&ilits->touch_mutex);

	return IRQ_HANDLED;
}

/* hid_ll_driver interface functions */

static int spi_hid_ll_start(struct hid_device *hid)
{
	struct spi_device *spi = hid->driver_data;
	struct spi_hid *shid = spi_get_drvdata(spi);

	if (shid->desc.max_input_length < HID_MIN_BUFFER_SIZE) {
		ILI_ERR("HID_MIN_BUFFER_SIZE > max_input_length (%d)\n",
				shid->desc.max_input_length);
		return -EINVAL;
	}

	return 0;
}

static void spi_hid_ll_stop(struct hid_device *hid)
{
	hid->claimed = 0;
}

static int spi_hid_ll_open(struct hid_device *hid)
{
	struct spi_device *spi = hid->driver_data;
	struct spi_hid *shid = spi_get_drvdata(spi);

	ILI_INFO("%s: ready\n", __func__);

	mutex_lock(&spi_hid_open_mut);
	shid->ready = true;
	mutex_unlock(&spi_hid_open_mut);
	return 0;
}

static void spi_hid_ll_close(struct hid_device *hid)
{
	struct spi_device *spi = hid->driver_data;
	struct spi_hid *shid = spi_get_drvdata(spi);

	mutex_lock(&spi_hid_open_mut);

	shid->attempts = 0;

	mutex_unlock(&spi_hid_open_mut);
}

static int spi_hid_ll_parse(struct hid_device *hid)
{
	struct spi_device *spi = hid->driver_data;
	struct spi_hid *shid = spi_get_drvdata(spi);
	int ret = 0;
	int len = 0;

	mutex_lock(&shid->output_lock);

	if (0) {
		len = spi_hid_report_descriptor_request(shid);
		if (len < 0) {
			ILI_ERR("Report descriptor request failed, %d\n", len);
			ret = len;
			goto out;
		}	
	} else {
		len = sizeof(aReportDescriptor) / sizeof(u8);
		memcpy(shid->response.content, aReportDescriptor, len);
	}

	/*
	 * FIXME: below call returning 0 doesn't mean that the report descriptor
	 * is good. We might be caching a crc32 of a corrupted r. d. or who
	 * knows what the FW sent. Need to have a feedback loop about r. d.
	 * being ok and only then cache it.
	 */
	ret = hid_parse_report(hid, (u8 *)shid->response.content, len);
	if (ret)
		ILI_ERR("failed parsing report: %d\n", ret);
	else
		shid->report_descriptor_crc32 = crc32_le(0,
				(unsigned char const *)shid->response.content,
				len);

out:
	mutex_unlock(&shid->output_lock);

	atomic_set(&ilits->init_stat, END);

	return ret;
}

static int spi_hid_ll_raw_request(struct hid_device *hid,
		unsigned char reportnum, u8 *buf, size_t len,
		unsigned char rtype, int reqtype)
{
	struct spi_device *spi = hid->driver_data;
	struct spi_hid *shid = spi_get_drvdata(spi);
	int ret = 0;

	mutex_lock(&shid->output_lock);

	switch (reqtype) {
	case HID_REQ_SET_REPORT:
		if (buf[0] != reportnum) {
			ILI_ERR("report id mismatch\n");
			ret = -EINVAL;
			break;
		}

		ret = spi_hid_set_request(shid, &buf[1], len - 1,
				reportnum);
		if (ret) {
			ILI_ERR("failed to set report\n");
			break;
		}

		ret = len;
		break;
	case HID_REQ_GET_REPORT:
		ret = spi_hid_get_request(shid, reportnum);
		if (ret) {
			ILI_ERR("failed to get report\n");
			break;
		}

		ret = min_t(size_t, len,
			shid->response.body[1] | (shid->response.body[2] << 8));

		memcpy(buf, &shid->response.body[SPI_HID_CONTENT_ID_OFFSET], SPI_HID_CONTENT_ID_SIZE);
		memcpy(buf + SPI_HID_CONTENT_ID_SIZE, &shid->response.content, ret);
		ret += SPI_HID_CONTENT_ID_SIZE;
		break;
	default:
		ILI_ERR("invalid request type\n");
		ret = -EIO;
	}

	mutex_unlock(&shid->output_lock);

	return ret;
}

static int spi_hid_ll_output_report(struct hid_device *hid,
		u8 *buf, size_t len)
{
	int ret = 0;
	struct spi_device *spi = hid->driver_data;
	struct spi_hid *shid = spi_get_drvdata(spi);
	struct spi_hid_output_report report = {
		.report_type = SPI_HID_OUTPUT_REPORT_TYPE_HID_OUTPUT_REPORT,
		.content_length = len - 1,
		.content_id = buf[0],
		.content = &buf[1],
	};

	mutex_lock(&shid->output_lock);
	if (!shid->ready) {
		ILI_ERR("%s called in unready state\n", __func__);
		ret = -ENODEV;
		goto out;
	}

	if (shid->desc.no_output_report_ack)
		ret = spi_hid_send_output_report(shid, &report);
	else
		ret = spi_hid_sync_request(shid, &report);

	if (ret)
		ILI_ERR("failed to send output report\n");

out:
	mutex_unlock(&shid->output_lock);

	if (ret > 0)
		return -ret;

	if (ret < 0)
		return ret;

	return len;
}

static struct hid_ll_driver spi_hid_ll_driver = {
	.start = spi_hid_ll_start,
	.stop = spi_hid_ll_stop,
	.open = spi_hid_ll_open,
	.close = spi_hid_ll_close,
	.parse = spi_hid_ll_parse,
	.output_report = spi_hid_ll_output_report,
	.raw_request = spi_hid_ll_raw_request,
};

const struct of_device_id spi_hid_of_match[] = {
	{ .compatible = DTS_OF_NAME },
	{},
};
MODULE_DEVICE_TABLE(of, spi_hid_of_match);

static ssize_t bus_error_count_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct spi_hid *shid = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d (%d)\n",
			shid->bus_error_count, shid->bus_last_error);
}
static DEVICE_ATTR_RO(bus_error_count);

static ssize_t regulator_error_count_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct spi_hid *shid = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d (%d)\n",
			shid->regulator_error_count,
			shid->regulator_last_error);
}
static DEVICE_ATTR_RO(regulator_error_count);

static ssize_t device_initiated_reset_count_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct spi_hid *shid = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n", shid->dir_count);
}
static DEVICE_ATTR_RO(device_initiated_reset_count);

static const struct attribute *spi_hid_attributes[] = {
	&dev_attr_bus_error_count.attr,
	&dev_attr_regulator_error_count.attr,
	&dev_attr_device_initiated_reset_count.attr,
	NULL	/* Terminator */
};

int spi_hid_of_populate_config(struct spi_hid_of_config *conf,
	struct device *dev)
{
	int ret = 0;
	u32 val = 0;

	ret = device_property_read_u32(dev, "input-report-header-address",
						&val);
	if (ret) {
		ILI_ERR("Input report header address not provided\n");
		return -ENODEV;
	}
	conf->input_report_header_address = val;

	ret = device_property_read_u32(dev, "input-report-body-address", &val);
	if (ret) {
		ILI_ERR("Input report body address not provided\n");
		return -ENODEV;
	}
	conf->input_report_body_address = val;

	ret = device_property_read_u32(dev, "output-report-address", &val);
	if (ret) {
		ILI_ERR("Output report address not provided\n");
		return -ENODEV;
	}
	conf->output_report_address = val;

	ret = device_property_read_u32(dev, "read-opcode", &val);
	if (ret) {
		ILI_ERR("Read opcode not provided\n");
		return -ENODEV;
	}
	conf->read_opcode = val;

	ret = device_property_read_u32(dev, "write-opcode", &val);
	if (ret) {
		ILI_ERR("Write opcode not provided\n");
		return -ENODEV;
	}
	conf->write_opcode = val;

	ret = device_property_read_u32(dev, "minimal-reset-delay-ms", &val);
	if (ret) {
		ILI_ERR("minimal-reset-delay-ms not provided, using 100\n");
		val = 100;
	}
	conf->minimal_reset_delay_ms = val;

	return 0;
}

void spi_hid_of_sleep_minimal_reset_delay(struct spi_hid_of_config *conf)
{
	usleep_range(1000 * conf->minimal_reset_delay_ms,
	1000 * (conf->minimal_reset_delay_ms + 1));
}

static int spi_hid_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct spi_hid *shid = NULL;
	unsigned long irqflags;
	int ret = 0;

	ret = ilitek_plat_dev_init(spi);
	if (ret < 0) {
		ILI_ERR("Hid spi plat probe error, remove registered resources\n");
		goto err_plat_dev_fail;
	}

	shid = devm_kzalloc(dev, sizeof(struct spi_hid), GFP_KERNEL);
	if (!shid) {
		ret = -ENOMEM;
		goto err0;
	}

	shid->spi = spi;
	spi_set_drvdata(spi, shid);

	ret = sysfs_create_files(&dev->kobj, spi_hid_attributes);
	if (ret) {
		ILI_ERR("Unable to create sysfs attributes\n");
		goto err0;
	}

	ret = spi_hid_of_populate_config(&shid->conf, dev);
	if (ret) {
		ILI_ERR("Unable to populate config data\n");
		goto err1;
	}

	/* Using now populated conf let's pre-calculate the read approvals */
	spi_hid_populate_read_approvals(&shid->conf, shid->read_approval_header,
						shid->read_approval_body);

	mutex_init(&shid->output_lock);
	init_completion(&shid->output_done);

	INIT_WORK(&shid->reset_response_work, spi_hid_reset_response_work);
	INIT_WORK(&shid->create_device_work, spi_hid_create_device_work);

	/*
	 * At the end of probe we initialize the device:
	 *   0) request IRQ
	 *   1) deassert reset (high)
	 * After this we expect an IRQ with a reset response.
	 */

	spi_hid_of_sleep_minimal_reset_delay(&shid->conf);

	irqflags = IRQF_TRIGGER_FALLING | IRQF_ONESHOT;
	ret = devm_request_threaded_irq(dev, spi->irq, spi_hid_dev_irq_top_half, spi_hid_dev_irq,
			irqflags, dev_name(&spi->dev), shid);
	if (ret) {
		ILI_ERR("Unable to request threaded IRQ\n");
		goto err1;
	}

	ret = spi_hid_device_reset_request(shid);
	if (ret) {
		ILI_ERR("Call spi_hid_device_reset_request fail\n");
		goto err1;
	}

	return 0;

err1:
	sysfs_remove_files(&dev->kobj, spi_hid_attributes);
	spi_hid_stop_hid(shid);
err0:
	ilitek_plat_remove();
err_plat_dev_fail:
	return ret;
}

static void spi_hid_remove(struct spi_device *spi)
{
	struct spi_hid *shid = spi_get_drvdata(spi);
	struct device *dev = &spi->dev;

	sysfs_remove_files(&dev->kobj, spi_hid_attributes);
	spi_hid_stop_hid(shid);

	if (ilits->tp_notifier_reg_status == TP_NOTIFIER_STATUS_REGISTER) {
		ilitek_notifier_unregister();
	}

	ili_dev_remove();
}

struct timer_data {
    struct spi_device *client;	
};

static void my_work_func(struct work_struct *work)
{
	spi_hid_probe(tdata->client);
    kfree(tdata);
}

static void my_timer_callback(struct timer_list *t)
{
    queue_work(my_workqueue, &my_work);
}

static int my_driver_probe(struct spi_device *client)
{
    my_workqueue = create_singlethread_workqueue("my_workqueue");
    INIT_WORK(&my_work, my_work_func);

    tdata = kmalloc(sizeof(struct timer_data), GFP_KERNEL);
    if (!tdata)
        return -ENOMEM;

    tdata->client = client;

    timer_setup(&my_timer, my_timer_callback, 0);
    mod_timer(&my_timer, jiffies + msecs_to_jiffies(9000));

    return 0;
}

static const struct spi_device_id spi_hid_id_table[] = {
	{ DTS_OF_NAME, 0 },
	{ },
};
MODULE_DEVICE_TABLE(spi, spi_hid_id_table);

static struct spi_driver spi_hid_driver = {
	.driver = {
		.name	= "ili_spi_hid",
		.owner	= THIS_MODULE,
		.of_match_table = of_match_ptr(spi_hid_of_match),
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,
	},
	.probe		= my_driver_probe,
	.remove		= spi_hid_remove,
	.id_table	= spi_hid_id_table,
};

module_spi_driver(spi_hid_driver);

MODULE_DESCRIPTION("HID over SPI transport driver");
MODULE_LICENSE("GPL");
