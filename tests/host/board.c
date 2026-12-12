/**
 * @file board.c
 * 用参考板引脚定义验证固件面板时序与 USB 描述符。
 * SPDX-License-Identifier: Apache-2.0
 */
#include "tl_common.h"
#include "app_ui.h"
#include "panel.h"
#include "usb_serial.h"
#include "check.h"

static u32 now;
static u8 status;
static u8 pressed;
static u8 lights;
static u8 uid[16];
static bool uid_readable;

uint32_t radioMillis(void)
{
    return now;
}

uint8_t radioPanelState(void)
{
    return status;
}

bool drv_gpio_read(u32 pin)
{
    CHECK(pin == GPIO_PB2 || pin == GPIO_PB3);
    return !(pressed & (pin == GPIO_PB2 ? 1 : 2));
}

void drv_gpio_write(u32 pin, bool level)
{
    static const u32 gpio[] = {GPIO_PB0, GPIO_PB5, GPIO_PB7, GPIO_PB4, GPIO_PB1, GPIO_PE3};
    for (unsigned i = 0; i < sizeof(gpio) / sizeof(gpio[0]); i++)
    {
        if (gpio[i] == pin)
        {
            if (level)
            {
                lights |= 1u << i;
            }
            else
            {
                lights &= ~(1u << i);
            }
            return;
        }
    }
    CHECK(0);
}

static void advance(u32 ms, u8 keys)
{
    now += ms;
    pressed = keys;
    panelPoll();
}

static void settle(u8 keys)
{
    advance(5, keys);
    advance(30, keys);
}

static void panelTest(void)
{
    panelInit();
    CHECK(lights == PANEL_POWER);
    settle(1);
    settle(0); /* 上电时按住按键，释放后仍保持默认模式。 */
    status = PANEL_NETWORK | PANEL_PERMIT | PANEL_RX | PANEL_TX | PANEL_HOST;
    advance(5, 0);
    CHECK(lights == 0x3f);
    advance(5, 1);
    advance(10, 0);
    settle(0);
    CHECK(lights == 0x3f);
    settle(1);
    advance(10000, 1);
    CHECK(lights == 0x3f);
    settle(0);
    CHECK(lights == 0);
    settle(1);
    settle(3);
    settle(2);
    settle(0);
    CHECK(lights == 0);

    now = 0xffffff00u;
    settle(2);
    settle(0);
    for (unsigned step = 0; step < 30; step++)
    {
        CHECK(lights == (1u << (step % 6)));
        advance(200, 0);
    }
    CHECK(lights == 0);
    settle(1);
    settle(0);
    CHECK(lights == 0x3f);

    status = PANEL_NETWORK;
    panelIdentify(300);
    advance(256500, 0);
    CHECK(lights == PANEL_NETWORK);
    panelIdentify(1);
    advance(500, 0);
    CHECK(lights == PANEL_NETWORK);
    advance(500, 0);
    CHECK(lights == (PANEL_NETWORK | PANEL_POWER));
    light_blink_start(2, 100, 100);
    advance(5, 0);
    CHECK(lights == (PANEL_NETWORK | PANEL_POWER));
    advance(95, 0);
    CHECK(lights == PANEL_NETWORK);
    advance(300, 0);
    CHECK(lights == (PANEL_NETWORK | PANEL_POWER));
    light_blink_start(10, 5, 10);
    advance(5, 0);
    CHECK(lights == PANEL_NETWORK);
    light_blink_stop();
    advance(5, 0);
    CHECK(lights == (PANEL_NETWORK | PANEL_POWER));
}

int flash_read_mid_uid_with_check(unsigned int *mid, unsigned char *out)
{
    *mid = 0;
    memcpy(out, uid, sizeof(uid));
    return uid_readable;
}

static u8 fallback[] = {10, 3, 'T', 0, 'L', 0, 'S', 0, 'R', 0};

u8 *__real_usbdesc_get_serial(void)
{
    return fallback;
}

u8 *__wrap_usbdesc_get_serial(void);

static void serialTest(void)
{
    usbSerialInit();
    CHECK(__wrap_usbdesc_get_serial() == fallback);
    uid_readable = true;
    usbSerialInit();
    CHECK(__wrap_usbdesc_get_serial() == fallback);
    memset(uid, 0xff, sizeof(uid));
    usbSerialInit();
    CHECK(__wrap_usbdesc_get_serial() == fallback);
    static const char expected[] = "00112233445566778899AABBCCDDEEFF";
    for (unsigned i = 0; i < sizeof(uid); i++)
    {
        uid[i] = 17 * i;
    }
    usbSerialInit();
    const u8 *desc = __wrap_usbdesc_get_serial();
    CHECK(desc[0] == 66 && desc[1] == 3);
    for (unsigned i = 0; i < sizeof(expected) - 1; i++)
    {
        CHECK(desc[2 + 2 * i] == expected[i] && desc[3 + 2 * i] == 0);
    }
    uid[15] = 0xfe;
    usbSerialInit();
    CHECK(__wrap_usbdesc_get_serial()[64] == 'E');
    uid_readable = false;
    usbSerialInit();
    CHECK(__wrap_usbdesc_get_serial() == fallback);
}

int main(void)
{
    panelTest();
    serialTest();
    return 0;
}
