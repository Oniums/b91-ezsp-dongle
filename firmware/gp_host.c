/** @file gp_host.c
 * 将原版主机的 GP commissioning/pairing 消息交给 Telink GP 代理。
 * SPDX-License-Identifier: Apache-2.0
 */
#include "gp_host.h"
#include "zcl_include.h"
#include "gp.h"

void gpHostRequest(const epInfo_t *dst, u16 cluster, const u8 *data, unsigned len)
{
    if (dst->profileId != GP_PROFILE_ID || cluster != ZCL_CLUSTER_GEN_GREEN_POWER || dst->dstEp != GREEN_POWER_ENDPOINT
        || dst->dstAddrMode != APS_SHORT_DSTADDR_WITHEP
        || (dst->dstAddr.shortAddr < 0xfff8 && dst->dstAddr.shortAddr != NIB_NETWORK_ADDRESS()) || len < 3
        || (data[0] & 0x0f) != 9)
    {
        return;
    }
    apsdeDataInd_t *msg = (apsdeDataInd_t *)ev_buf_allocate(sizeof(*msg) + len);
    if (!msg)
    {
        return;
    }
    memset(msg, 0, sizeof(*msg));
    msg->indInfo.src_addr_mode = APS_SHORT_SRCADDR_WITHEP;
    msg->indInfo.dst_addr_mode = dst->dstAddrMode;
    msg->indInfo.src_short_addr = NIB_NETWORK_ADDRESS();
    msg->indInfo.dst_addr = dst->dstAddr.shortAddr;
    msg->indInfo.src_ep = msg->indInfo.dst_ep = GREEN_POWER_ENDPOINT;
    msg->indInfo.profile_id = dst->profileId;
    msg->indInfo.cluster_id = cluster;
    msg->indInfo.asdu = msg->asdu;
    msg->indInfo.asduLength = msg->asduLen = len;
    memcpy(msg->asdu, data, len);
    zcl_rx_handler(msg);
}

u8 __real_af_dataSend(u8 ep, epInfo_t *dst, u16 cluster, u16 len, u8 *data, u8 *counter);
u8 __wrap_af_dataSend(u8 ep, epInfo_t *dst, u16 cluster, u16 len, u8 *data, u8 *counter)
{
    u8 result = __real_af_dataSend(ep, dst, cluster, len, data, counter);
    if (!result && ep == GREEN_POWER_ENDPOINT && dst->profileId == GP_PROFILE_ID
        && cluster == ZCL_CLUSTER_GEN_GREEN_POWER && len >= 3 && (data[0] & 0x0f) == 1 && (data[2] == 0 || data[2] == 4)
        && (dst->dstAddrMode == APS_SHORT_GROUPADDR_NOEP
            || (dst->dstAddrMode == APS_SHORT_DSTADDR_WITHEP
                && (dst->dstAddr.shortAddr == NIB_NETWORK_ADDRESS() || dst->dstAddr.shortAddr >= 0xfff8))))
    {
        /* 在 SDK 完成 GP 安全检查并产生 Notification 后交给同机的 sink。 */
        aps_data_ind_t ind = {.src_addr_mode = APS_SHORT_SRCADDR_WITHEP,
                              .src_short_addr = NIB_NETWORK_ADDRESS(),
                              .dst_addr_mode = dst->dstAddrMode,
                              .dst_addr = dst->dstAddr.shortAddr,
                              .src_ep = ep,
                              .dst_ep = GREEN_POWER_ENDPOINT,
                              .profile_id = GP_PROFILE_ID,
                              .cluster_id = cluster,
                              .aps_counter = *counter};
        radio_indication(&ind, data, len);
    }
    return result;
}
