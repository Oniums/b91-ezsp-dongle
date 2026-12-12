/********************************************************************************************************
 * @file    app_ui.c
 *
 * @brief   This is the source file for app_ui
 *
 * @author  Zigbee Group
 * @date    2021
 *
 * @par     Copyright (c) 2021, Telink Semiconductor (Shanghai) Co., Ltd. ("TELINK")
 *			All rights reserved.
 *
 *          Licensed under the Apache License, Version 2.0 (the "License");
 *          you may not use this file except in compliance with the License.
 *          You may obtain a copy of the License at
 *
 *              http://www.apache.org/licenses/LICENSE-2.0
 *
 *          Unless required by applicable law or agreed to in writing, software
 *          distributed under the License is distributed on an "AS IS" BASIS,
 *          WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *          See the License for the specific language governing permissions and
 *          limitations under the License.
 *
 *******************************************************************************************************/
/* Modified for the B91 EZSP USB coordinator. */
#include "tl_common.h"
#include "app_ui.h"
#include "panel.h"

enum
{
    KEY_NIGHT = 1,
    KEY_LOCATE = 2,
    KEYS_BOTH = KEY_NIGHT | KEY_LOCATE,
    DEBOUNCE_MS = 30,
    LOCATE_STEP_MS = 200,
    LOCATE_STEPS = 30
};

/* Bit order follows D6 ... D11 on the reference board. */
static const u32 pins[] = {LED_G, LED_Y, LED_B, LED_R, LED_B2, LED_B3};
static u8 displayed;
static bool night;
static bool locating;
static u32 locate_start;
static u32 effect_start;
static u32 effect_period;
static u32 effect_duration;
static u16 effect_on;

static void display(u8 lights)
{
    for (unsigned i = 0; i < sizeof(pins) / sizeof(pins[0]); i++)
    {
        if ((displayed ^ lights) & (1u << i))
        {
            drv_gpio_write(pins[i], (lights & (1u << i)) ? LED_ON : LED_OFF);
        }
    }
    displayed = lights;
}

void panelInit(void)
{
    displayed = 0xff; /* 首次更新必须显式写入所有 GPIO。 */
    display(0);
    display(PANEL_POWER);
}

static void sampleKeys(u32 now)
{
    static u8 candidate = KEYS_BOTH;
    static u8 stable = KEYS_BOTH;
    static u8 gesture = KEYS_BOTH;
    static u32 changed;
    u8 keys = 0;
    if (!drv_gpio_read(BUTTON1))
    {
        keys |= KEY_NIGHT;
    }
    if (!drv_gpio_read(BUTTON2))
    {
        keys |= KEY_LOCATE;
    }
    if (keys != candidate)
    {
        candidate = keys;
        changed = now;
    }
    else if (keys != stable && now - changed >= DEBOUNCE_MS)
    {
        stable = keys;
        if (keys)
        {
            gesture |= keys;
        }
        else
        {
            /* 完整释放后才执行一次；上电按住和组合键均忽略。 */
            if (gesture == KEY_NIGHT)
            {
                night = !night;
                locating = false;
            }
            else if (gesture == KEY_LOCATE)
            {
                locate_start = now;
                locating = true;
            }
            gesture = 0;
        }
    }
}

void panelPoll(void)
{
    static u32 last_poll;
    u32 now = radioMillis();
    if (now - last_poll < 5)
    {
        return;
    }
    last_poll = now;
    u8 lights = radioPanelState() | PANEL_POWER;
    sampleKeys(now);

    u32 elapsed = now - effect_start;
    if (elapsed < effect_duration)
    {
        if ((elapsed % effect_period) >= effect_on)
        {
            lights &= ~PANEL_POWER;
        }
    }
    else
    {
        effect_duration = 0;
    }

    if (locating)
    {
        u32 step = (now - locate_start) / LOCATE_STEP_MS;
        if (step < LOCATE_STEPS)
        {
            display(1u << (step % (sizeof(pins) / sizeof(pins[0]))));
            return;
        }
        locating = false;
    }
    display(night ? 0 : lights);
}

void light_blink_start(u8 times, u16 ledOnTime, u16 ledOffTime)
{
    effect_start = radioMillis();
    effect_period = (u32)ledOnTime + ledOffTime;
    effect_on = ledOnTime;
    effect_duration = effect_period * times;
}

void panelIdentify(uint16_t seconds)
{
    effect_start = radioMillis();
    effect_period = 1000;
    effect_on = 500;
    effect_duration = (u32)seconds * 1000u;
}

void light_blink_stop(void)
{
    effect_duration = 0;
}
