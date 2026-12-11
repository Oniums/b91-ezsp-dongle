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
#if (__PROJECT_TL_GW__)

/**********************************************************************
 * INCLUDES
 */
#include "tl_common.h"
#include "zb_api.h"
#include "zcl_include.h"
#include "sampleGateway.h"
#include "app_ui.h"
#include "gp.h"


/**********************************************************************
 * LOCAL CONSTANTS
 */


/**********************************************************************
 * TYPEDEFS
 */


/**********************************************************************
 * LOCAL FUNCTIONS
 */
void led_on(u32 pin)
{
    drv_gpio_write(pin, LED_ON);
}

void led_off(u32 pin)
{
    drv_gpio_write(pin, LED_OFF);
}

void light_on(void)
{
    led_on(LED_POWER);
}

void light_off(void)
{
    led_off(LED_POWER);
}

void light_init(void)
{
    led_on(LED_POWER);
}

void localPermitJoinState(void)
{
    static bool assocPermit = 0;
    if (assocPermit != zb_getMacAssocPermit()) {
        assocPermit = zb_getMacAssocPermit();
        printf("[GW] localPermitJoinState: %d\r\n", assocPermit);
        if (assocPermit) {
            led_on(LED_PERMIT);
        } else {
            led_off(LED_PERMIT);
        }
    }
}

s32 zclLightTimerCb(void *arg)
{
    u32 interval = 0;

    if (g_appGwCtx.sta == g_appGwCtx.oriSta) {
        g_appGwCtx.times--;
        if (g_appGwCtx.times <= 0) {
            g_appGwCtx.timerLedEvt = NULL;
            return -1;
        }
    }

    g_appGwCtx.sta = !g_appGwCtx.sta;
    if (g_appGwCtx.sta) {
        light_on();
        interval = g_appGwCtx.ledOnTime;
    } else {
        light_off();
        interval = g_appGwCtx.ledOffTime;
    }

    return interval;
}

void light_blink_start(u8 times, u16 ledOnTime, u16 ledOffTime)
{
    u32 interval = 0;
    g_appGwCtx.times = times;

    if (!g_appGwCtx.timerLedEvt) {
        if (g_appGwCtx.oriSta) {
            light_off();
            g_appGwCtx.sta = 0;
            interval = ledOffTime;
        } else {
            light_on();
            g_appGwCtx.sta = 1;
            interval = ledOnTime;
        }

        g_appGwCtx.ledOnTime = ledOnTime;
        g_appGwCtx.ledOffTime = ledOffTime;
        g_appGwCtx.timerLedEvt = TL_ZB_TIMER_SCHEDULE(zclLightTimerCb, NULL, interval);
    }
}

void light_blink_stop(void)
{
    if (g_appGwCtx.timerLedEvt) {
        TL_ZB_TIMER_CANCEL(&g_appGwCtx.timerLedEvt);

        g_appGwCtx.times = 0;
        if (g_appGwCtx.oriSta) {
            light_on();
        } else {
            light_off();
        }
    }
}

void buttonKeepPressed(u8 btNum)
{
    if (btNum == VK_SW1) {
        //g_appGwCtx.state = APP_FACTORY_NEW_DOING;
        //zb_factoryReset();
    } else if (btNum == VK_SW2) {

    }
}

ev_timer_event_t *brc_toggleEvt = NULL;
s32 brc_toggleCb(void *arg)
{
    static bool toggle = 0;

    epInfo_t dstEpInfo;
    TL_SETSTRUCTCONTENT(dstEpInfo, 0);

    dstEpInfo.dstAddrMode = APS_SHORT_DSTADDR_WITHEP;
    dstEpInfo.dstEp = SAMPLE_GW_ENDPOINT;
    dstEpInfo.dstAddr.shortAddr = 0xffff;
    dstEpInfo.profileId = HA_PROFILE_ID;
    dstEpInfo.txOptions = 0;
    dstEpInfo.radius = 0;

    //zcl_onOff_toggleCmd(SAMPLE_GW_ENDPOINT, &dstEpInfo, FALSE);
    toggle = !toggle;
    if (toggle) {
        zcl_onOff_onCmd(SAMPLE_GW_ENDPOINT, &dstEpInfo, FALSE);
    } else {
        zcl_onOff_offCmd(SAMPLE_GW_ENDPOINT, &dstEpInfo, FALSE);
    }

    return 0;
}

void brc_toggle(void)
{
    if (!brc_toggleEvt) {
        brc_toggleEvt = TL_ZB_TIMER_SCHEDULE(brc_toggleCb, NULL, 1000);
    } else {
        TL_ZB_TIMER_CANCEL(&brc_toggleEvt);
    }
}

void buttonShortPressed(u8 btNum)
{
    printf("[BTN] buttonShortPressed: btNum=0x%x\r\n", btNum);
    if (btNum == VK_SW2) {
        printf("[BTN] SW1 short press\r\n");
        if (zb_isDeviceJoinedNwk()) {
            printf("[BTN] SW1: device joined network -> ");
#if POLL_CTRL_SUPPORT
            printf("send fast poll stop\r\n");
            sampleGW_zclFastPollStopCmdSend();
#else
#if 0
            epInfo_t dstEpInfo;
            TL_SETSTRUCTCONTENT(dstEpInfo, 0);

            dstEpInfo.dstAddrMode = APS_SHORT_DSTADDR_WITHEP;
            dstEpInfo.dstEp = SAMPLE_GW_ENDPOINT;
            dstEpInfo.dstAddr.shortAddr = 0xffff;
            dstEpInfo.profileId = HA_PROFILE_ID;
            dstEpInfo.txOptions = 0;
            dstEpInfo.radius = 0;

            zcl_onOff_toggleCmd(SAMPLE_GW_ENDPOINT, &dstEpInfo, FALSE);
#else
            printf("brc toggle\r\n");
            brc_toggle();
#endif
#endif
        } else {
            printf("[BTN] SW1: not joined network -> no action\r\n");
        }
    } else if (btNum == VK_SW1) {
        printf("[BTN] SW2 short press\r\n");
        if (zb_isDeviceJoinedNwk()) {
            u8 duration = zb_getMacAssocPermit() ? 0 : 180;
            printf("[BTN] SW2: toggle permit join, duration=%d\r\n", duration);
#if 0
            /* toggle local permit Joining */
            zb_nlmePermitJoiningRequest(duration);
#else
            /* broadcast a Mgmt_permit_join_req is batter */
            u8 sn = 0;
            zb_mgmtPermitJoinReq(0xfffc, duration, 0x01, &sn, NULL);
#endif
            gpsCommissionModeInvork();
        } else {
            printf("[BTN] SW2: not joined network -> no action\r\n");
        }
    }
}

void keyScan_keyPressedCB(kb_data_t *kbEvt)
{
    //u8 toNormal = 0;
    u8 keyCode = kbEvt->keycode[0];
    //static u8 lastKeyCode = 0xff;

    printf("[KEY] keyScan_keyPressedCB: keyCode=0x%x, cnt=%d\r\n", keyCode, kbEvt->cnt);

    buttonShortPressed(keyCode);

    if (keyCode == VK_SW2) {
        g_appGwCtx.keyPressedTime = clock_time();
        g_appGwCtx.state = APP_FACTORY_NEW_SET_CHECK;
        printf("[KEY] SW2 pressed, entering factory-new-check state, pressTime=%d\r\n", g_appGwCtx.keyPressedTime);
    }
}

void keyScan_keyReleasedCB(u8 keyCode)
{
    printf("[KEY] keyScan_keyReleasedCB: keyCode=0x%x, state back to NORMAL\r\n", keyCode);
    g_appGwCtx.state = APP_STATE_NORMAL;
}

void app_key_handler(void)
{
    static u8 valid_keyCode = 0xff;

    if (g_appGwCtx.state == APP_FACTORY_NEW_SET_CHECK) {
        if (clock_time_exceed(g_appGwCtx.keyPressedTime, 5 * 1000 * 1000)) {
            printf("[KEY] SW1 held 5 seconds -> trigger buttonKeepPressed\r\n");
            buttonKeepPressed(valid_keyCode);
        }
    }

    if (kb_scan_key(0, 1)) {
        if (kb_event.cnt) {
            g_appGwCtx.keyPressed = 1;
            keyScan_keyPressedCB(&kb_event);
            if (kb_event.cnt == 1) {
                valid_keyCode = kb_event.keycode[0];
            }
        } else {
            keyScan_keyReleasedCB(valid_keyCode);
            valid_keyCode = 0xff;
            g_appGwCtx.keyPressed = 0;
        }
    }
}

#endif  /* __PROJECT_TL_GW__ */
