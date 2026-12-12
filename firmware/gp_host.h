/** @file gp_host.h
 * 主机与板上 Green Power 代理的本机分发。SPDX-License-Identifier: Apache-2.0
 */
#ifndef B91_GP_HOST_H
#define B91_GP_HOST_H
#include "radio.h"
/** @param[in] dst 主机 APS 请求目标。 @param[in] cluster 集群号。
 * @param[in] data ZCL 帧，若需交付则复制。 @param[in] len 帧长。 */
void gpHostRequest(const epInfo_t *dst, u16 cluster, const u8 *data, unsigned len);
#endif
