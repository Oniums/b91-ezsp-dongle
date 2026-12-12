/** @file interpan.c
 * EZSP 与 Telink Touchlink 帧转换。SPDX-License-Identifier: Apache-2.0
 */
#include "interpan.h"
#include "ezsp.h"
#include "panel.h"

enum
{
    TOUCHLINK_PROFILE = 0xc05e,
    TOUCHLINK_CLUSTER = 0x1000,
    SHORT_FCF = 0xc801,
    LONG_FCF = 0xcc01
};
static u8 home_channel, selected_channel;
static u32 last_request;

void interpanRestore(void)
{
    if (home_channel && selected_channel != home_channel && MAC_IB().phyChannelCur == selected_channel)
    {
        tl_zbMacChannelSet(home_channel);
    }
    home_channel = 0;
}

void interpanPoll(u32 now)
{
    if (home_channel && now - last_request >= 30000)
    {
        interpanRestore();
    }
}

u8 interpanChannel(u8 channel)
{
    if (channel < 11 || channel > 26)
    {
        return 2;
    }
    if (!home_channel || MAC_IB().phyChannelCur != selected_channel)
    {
        home_channel = MAC_IB().phyChannelCur;
    }
    selected_channel = channel;
    tl_zbMacChannelSet(channel);
    last_request = radioMillis();
    return 0;
}

u8 interpanSend(const u8 *p, unsigned n, bool extended)
{
    if (!home_channel || n < 2 || n != 1u + p[0] + (extended ? 2u : 0u))
    {
        return 2;
    }
    unsigned length = *p++;
    if (length < 27 || length > 125)
    {
        return 2;
    }
    u16 fcf = get16(p);
    bool broadcast = fcf == SHORT_FCF;
    unsigned stub = broadcast ? 17 : 23;
    if ((!broadcast && (fcf & ~0x20) != LONG_FCF) || length < stub + 10 || get16(p + 3) != 0xffff
        || (broadcast && get16(p + 5) != 0xffff) || memcmp(p + stub - 8, NIB_IEEE_ADDRESS(), 8)
        || get16(p + stub) != 0x0b || p[stub + 2] != (broadcast ? 0x0b : 3) || get16(p + stub + 3) != TOUCHLINK_CLUSTER
        || get16(p + stub + 5) != TOUCHLINK_PROFILE)
    {
        return 2;
    }
    const u8 *zcl = p + stub + 7;
    unsigned len = length - stub - 7;
    /* 支持发现、读取设备信息和定位，按 Touchlink 命令长度校验。 */
    if ((zcl[0] & 0x0f) != 1
        || !((zcl[2] == 0 && broadcast && len == 9) || (zcl[2] == 2 && !broadcast && len == 8)
             || (zcl[2] == 6 && !broadcast && len == 9)))
    {
        return 0x70;
    }
    epInfo_t dst = {0};
    dst.profileId = TOUCHLINK_PROFILE;
    dst.txOptions = APS_TX_OPT_INTRA_PAN;
    dst.dstAddrMode = broadcast ? APS_SHORT_DSTADDR_WITHEP : APS_LONG_DSTADDR_WITHEP;
    if (broadcast)
    {
        dst.dstAddr.shortAddr = 0xffff;
    }
    else
    {
        memcpy(dst.dstAddr.extAddr, p + 5, 8);
    }
    u8 counter;
    last_request = radioMillis();
    return af_dataSend(1, &dst, TOUCHLINK_CLUSTER, len, (u8 *)zcl, &counter) ? 0x18 : 0;
}

void __real_aps_interPanDataIndCb(void *arg);
void __wrap_aps_interPanDataIndCb(void *arg)
{
    const zb_mscp_data_ind_t *ind = arg;
    if (home_channel && ind->msdu && ind->msduLength >= 10 && ind->msduLength <= 102 && ind->srcAddr.addrMode == 3
        && (ind->dstAddr.addrMode == 2 || ind->dstAddr.addrMode == 3) && get16(ind->msdu) == 0x0b
        && get16(ind->msdu + 3) == TOUCHLINK_CLUSTER && get16(ind->msdu + 5) == TOUCHLINK_PROFILE)
    {
        u8 cb[5 + 125] = {0};
        cb[2] = ind->mpduLinkQuality;
        u8 *mac = cb + 5;
        unsigned dest_len = ind->dstAddr.addrMode == 2 ? 2 : 8;
        put16(mac, dest_len == 2 ? SHORT_FCF : LONG_FCF);
        mac[2] = ind->dsn;
        put16(mac + 3, ind->dstPanId);
        memcpy(mac + 5, &ind->dstAddr.addr, dest_len);
        put16(mac + 5 + dest_len, ind->srcPanId);
        memcpy(mac + 7 + dest_len, ind->srcAddr.addr.extAddr, 8);
        memcpy(mac + 15 + dest_len, ind->msdu, ind->msduLength);
        cb[4] = 15 + dest_len + ind->msduLength;
        if (!ezsp_callback(0x46, cb, 5u + cb[4]))
        {
            ezspCallbackLost();
        }
    }
    __real_aps_interPanDataIndCb(arg);
}
