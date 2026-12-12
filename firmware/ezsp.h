/**
 * @file ezsp.h
 * EZSP 帧分派与适配层接口.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-10
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_FIRMWARE_EZSP_H
#define B91_FIRMWARE_EZSP_H

/* 项目接口 */
#include "ash.h"

/** EZSP 命令错误状态码. */
enum
{
    EZSP_INVALID_ID = 0x37,
    EZSP_INVALID_VALUE = 0x36,
    EZSP_INVALID_CALL = 0x38
};

/** 内部命令分派的错误返回值. */
enum
{
    RADIO_UNKNOWN = -1,
    RADIO_BAD_LENGTH = -2,
    RADIO_INVALID_CALL = -3
};

/**
 * 执行协调器命令，将线格式应答写入调用方缓冲区.
 *
 * @param[in] id EZSP v13 命令 ID。
 * @param[in] p 已剥离帧头的参数。
 * @param[in] n 参数字节数。
 * @param[out] out 调用方预留的 EZSP 应答参数区（至少 ASH_MTU - 5 字节）。
 * @return 非负数为应答字节数；负数为 RADIO_* 分派错误。
 */
int radio_command(uint16_t id, const uint8_t *p, unsigned n, uint8_t *out);

/**
 * 关闭入网窗口，撤销主机端点并取消会话内未完成的收发.
 */
void radio_session_reset(void);

/** @return 本次 ASH 会话已协商 EZSP 时返回 true。 */
bool ezspSessionActive(void);

/** 在无法重试的事件被丢弃后调用，在下一帧通知主机。 */
void ezspCallbackLost(void);

/**
 * 将异步事件封装为当前会话的 EZSP 回调.
 *
 * @param[in] id EZSP 回调 ID。
 * @param[in] p 事件参数。
 * @param[in] n 参数字节数。
 * @return 会话已协商且成功入队时返回 true。
 */
bool ezsp_callback(uint16_t id, const uint8_t *p, unsigned n);

/**
 * 从协议缓冲区读取小端整数.
 *
 * @param[in] p 两个可读字节。
 * @return 无符号 16 位值。
 */
static inline uint16_t get16(const uint8_t *p)
{
    return p[0] | ((uint16_t)p[1] << 8);
}

/**
 * 将整数以小端顺序写入协议缓冲区.
 *
 * @param[out] p 两个可写字节。
 * @param[in] v 待写入的值。
 */
static inline void put16(uint8_t *p, uint16_t v)
{
    p[0] = v;
    p[1] = v >> 8;
}

#endif /* B91_FIRMWARE_EZSP_H */
