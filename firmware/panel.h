/**
 * @file panel.h
 * B91 参考板本地状态指示与按键。
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_FIRMWARE_PANEL_H
#define B91_FIRMWARE_PANEL_H

#include <stdint.h>

/** 位 0 到 5 分别对应 D6 到 D11。 */
enum
{
    PANEL_PERMIT = 1u << 0,
    PANEL_NETWORK = 1u << 1,
    PANEL_RX = 1u << 2,
    PANEL_POWER = 1u << 3,
    PANEL_TX = 1u << 4,
    PANEL_HOST = 1u << 5
};

/** 在板级 GPIO 初始化后设置初始灯态。 */
void panelInit(void);

/**
 * 在电源灯上显示 ZCL Identify，重复命令从当前时刻重新计时。
 * @param[in] seconds 标识时长，单位秒；0 结束效果。
 */
void panelIdentify(uint16_t seconds);

/** 在主循环采样按键并更新指示灯。 */
void panelPoll(void);

/**
 * 在主循环读取当前协调器状态。
 * @return 网络、入网窗口、APS 收发和 EZSP 会话的指示位。
 */
uint8_t radioPanelState(void);

/** @return 主循环累计的毫秒时钟，允许 32 位回绕。 */
uint32_t radioMillis(void);

#endif /* B91_FIRMWARE_PANEL_H */
