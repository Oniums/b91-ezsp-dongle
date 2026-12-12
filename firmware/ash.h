/**
 * @file ash.h
 * USB ASH v2 收发接口.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-10
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_FIRMWARE_ASH_H
#define B91_FIRMWARE_ASH_H

/* C 标准库 */
#include <stdint.h>
#include <stdbool.h>

/** ASH 可承载的最大 EZSP 帧长（字节）. */
enum
{
    ASH_MTU = 220
};

/**
 * 把 USB 收到的连续字节送入 ASH 解帧器，可跨多次调用拼出一帧.
 *
 * @param[in] data 本次收到的字节，调用结束后可复用。
 * @param[in] length data 的字节数。
 */
void ash_receive(const uint8_t *data, unsigned length);

/**
 * 取走已编码的 ASH 串口字节.
 *
 * @param[out] out 至少可写 capacity 字节的缓冲区。
 * @param[in] capacity 本次最多取出的字节数。
 * @return 实际写入字节数，队列为空时返回 0。
 */
unsigned ash_read_tx(uint8_t *out, unsigned capacity);

/**
 * 推进 ASH 发送窗口、超时与重发.
 *
 * @param[in] now_ms 单调毫秒时钟，允许 32 位回绕。
 */
void ash_poll(uint32_t now_ms);

/** @return 回调已用尽可用槽位时返回 true，同步应答使用独立缓冲区。 */
bool ashCallbackQueueFull(void);

/**
 * 将一帧 EZSP 数据复制到 ASH 发送队列.
 *
 * @param[in] data 待发送帧，函数返回后可复用。
 * @param[in] length 帧长，范围为 1 到 ASH_MTU。
 * @param[in] callback true 表示异步回调，false 表示同步应答。同步应答优先于尚未发送的回调。
 * @return 成功入队返回 true；断连、长度无效或队列满返回 false。
 */
bool ash_send(const uint8_t *data, unsigned length, bool callback);

/**
 * 处理已通过 ASH 校验的请求，并向 ASH 提交同步应答.
 *
 * @param[in] frame 去除 ASH 帧头的数据，最多 ASH_MTU 字节。
 * @param[in] length 请求长度，包括 EZSP 帧头。
 */
void ezsp_command(const uint8_t *frame, unsigned length);

/**
 * 清除 EZSP 协商状态和当前主机会话，在每次 ASH 复位时调用.
 */
void ezsp_reset(void);

#endif /* B91_FIRMWARE_ASH_H */
