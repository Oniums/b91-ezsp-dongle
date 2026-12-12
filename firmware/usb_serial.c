/**
 * @file usb_serial.c
 * 从物理 Flash 标识生成 USB 序列号，以便恢复 Zigbee 网络后仍能定位同一支板。
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tl_common.h"
#include "usb_serial.h"

enum
{
    UID_BYTES = 16,
    USB_STRING_DESCRIPTOR = 3
};
static u8 descriptor[2 + UID_BYTES * 4];

void usbSerialInit(void)
{
    u32 mid;
    u8 uid[UID_BYTES];
    static const char hex[] = "0123456789ABCDEF";
    descriptor[0] = 0;
    if (!flash_read_mid_uid_with_check(&mid, uid))
    {
        return;
    }

    bool nonzero = false;
    bool programmed = false;
    for (unsigned i = 0; i < sizeof(uid); i++)
    {
        nonzero |= uid[i] != 0;
        programmed |= uid[i] != 0xff;
        descriptor[2 + 4 * i] = hex[uid[i] >> 4];
        descriptor[4 + 4 * i] = hex[uid[i] & 15];
    }
    if (nonzero && programmed)
    {
        descriptor[1] = USB_STRING_DESCRIPTOR;
        descriptor[0] = sizeof(descriptor);
    }
}

u8 *__real_usbdesc_get_serial(void);
u8 *__wrap_usbdesc_get_serial(void)
{
    return descriptor[0] ? descriptor : __real_usbdesc_get_serial();
}
