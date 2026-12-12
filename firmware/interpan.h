/** @file interpan.h
 * Touchlink Inter-PAN 主机接口。SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_INTERPAN_H
#define B91_INTERPAN_H
#include "radio.h"
/** @param[in] channel 临时射频信道；传入原信道时恢复。 @return EmberStatus。 */
u8 interpanChannel(u8 channel);
/** @param[in] p 主机帧参数。 @param[in] n 参数长度。
 * @param[in] extended true 表示参数包含优先级及 CCA。 @return EmberStatus。 */
u8 interpanSend(const u8 *p, unsigned n, bool extended);
/** 主机会话复位时恢复工作信道。 */
void interpanRestore(void);
/** @param[in] now 主循环时钟，毫秒。 */
void interpanPoll(u32 now);
#endif
