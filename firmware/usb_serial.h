/**
 * @file usb_serial.h
 * B91 USB CDC 序列号描述符。
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_FIRMWARE_USB_SERIAL_H
#define B91_FIRMWARE_USB_SERIAL_H

/** 在使能 USB 前读取一次 Flash UID，生成本次枚举使用的 UTF-16LE 描述符。 */
void usbSerialInit(void);

#endif /* B91_FIRMWARE_USB_SERIAL_H */
