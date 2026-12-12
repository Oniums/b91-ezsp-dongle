/** @file update.h
 * B91 独立应用的 USB 双槽升级接口。
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_UPDATE_H
#define B91_UPDATE_H
#include <stdint.h>
/** @param[in] data EZSP customFrame 的参数区（含长度）。
 * @param[in] length 参数区长度。 @param[out] out 状态和长度前缀应答。
 * @return 已写入的应答长度。 */
int updateCommand(const uint8_t *data, unsigned length, uint8_t *out);
/** 取消未提交的写入会话；保留已排定的重启。 */
void updateDisconnect(void);
/** @param[in] now 主循环毫秒时钟。 */
void updatePoll(uint32_t now);
#endif
