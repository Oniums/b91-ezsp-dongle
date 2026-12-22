/**
 * @file radio.c
 * EZSP 协调器命令到 Telink 网络栈和 APS 回调的适配.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-10
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
/* Telink SDK */
#include "tl_common.h"
#include "zb_api.h"
#include "zcl_include.h"
#include "sampleGateway.h"
#include "bdb.h"
#include "drivers/usb/usb_common.h"
#include "zbhci.h"

/* 项目接口 */
#include "radio.h"
#include "panel.h"
#include "update.h"
#include "interpan.h"
#include "gp_host.h"
#include "ezsp.h"
#include "security.h"

/* Command IDs and one-byte status fields use the EZSP v13 wire ABI. */
enum EzspRadioCommand
{
    ADD_ENDPOINT = 0x02,
    GET_EXTENDED_VALUE = 0x03,
    GET_MFG_TOKEN = 0x0b,
    SET_MANUFACTURER_CODE = 0x15,
    NETWORK_INIT = 0x17,
    NETWORK_STATE = 0x18,
    FORM_NETWORK = 0x1e,
    GET_EUI64 = 0x26,
    GET_NODE_ID = 0x27,
    GET_NETWORK_PARAMETERS = 0x28,
    SEND_UNICAST = 0x34,
    SEND_BROADCAST = 0x36,
    SEND_MULTICAST = 0x38,
    GET_CONFIGURATION = 0x52,
    SET_CONFIGURATION = 0x53,
    SET_POLICY = 0x55,
    GET_MULTICAST_ENTRY = 0x63,
    SET_MULTICAST_ENTRY = 0x64,
    SET_INITIAL_SECURITY_STATE = 0x68,
    GET_VALUE = 0xaa,
    SET_VALUE = 0xab,
    GET_TOKEN_DATA = 0x102,
    SET_TOKEN_DATA = 0x103,
};

enum
{
    EMBER_BAD_ARGUMENT = 2,
    EMBER_FLASH_WRITE_FAILED = 0x47,
    EMBER_INDEX_OUT_OF_RANGE = 0xb1,
    EMBER_INVALID_CALL = 0x70,
    EMBER_NOT_JOINED = 0x93
};
static bool ready;
static bool forming;
static bool formation_done;
static bool network_owned;
static void localPoll(void);
static void localReset(void);
static u8 stack_event;
static u32 millis;
enum
{
    ACTIVITY_MS = 120
};
static u8 rx_remaining;
static u8 tx_remaining;

uint32_t radioMillis(void)
{
    return millis;
}

uint8_t radioPanelState(void)
{
    u8 flags = ezspSessionActive() ? PANEL_HOST : 0;
    if (ready && network_owned && g_bdbAttrs.nodeIsOnANetwork)
    {
        flags |= PANEL_NETWORK;
        if (zb_getMacAssocPermit())
        {
            flags |= PANEL_PERMIT;
        }
    }
    if (rx_remaining)
    {
        flags |= PANEL_RX;
    }
    if (tx_remaining)
    {
        flags |= PANEL_TX;
    }
    return flags;
}

static struct
{
    u32 last;
    u32 next;
    u16 min;
    u16 max;
    u8 error_limit;
    u8 failure_limit;
    u8 errors;
    u8 failures;
    u8 radius;
    bool enabled;
    bool running;
    bool no_cache;
} routes;
static bool join_policy;
static bool install_only;
static bool allow_rejoin;
static u32 wildcard_start;
static u16 transient_seconds = 300;
static bool wildcard;
static void routesPoll(void)
{
    if (!routes.running || !g_bdbAttrs.nodeIsOnANetwork || (s32)(millis - routes.next) < 0)
    {
        return;
    }
    nlme_routeDisc_req_t req = {
        .dstAddrMode = ZB_ADDR_NO_ADDR, .radius = routes.radius, .noRouteCache = routes.no_cache};
    if (zb_routeDiscReq(&req))
    {
        routes.next = millis + 1000;
        return;
    }
    routes.last = millis;
    routes.next = millis + 1000u * routes.max;
    routes.errors = routes.failures = 0;
}

void radio_route_error(bool delivery)
{
    if (!routes.running)
    {
        return;
    }
    if (delivery)
    {
        if (++routes.failures < routes.failure_limit)
        {
            return;
        }
    }
    else if (++routes.errors < routes.error_limit)
    {
        return;
    }
    u32 earliest = routes.last + 1000u * routes.min;
    routes.next = (s32)(earliest - millis) > 0 ? earliest : millis;
}

/* Persist the host's scan mask separately from the single formation channel. */
enum
{
    NETWORK_TOKEN = 0x42,
    BOOT_TOKEN = 0x43,
    RESTORED_IEEE_TOKEN = 0x44,
    EZSP_RESTORED_EUI64 = 0xe12a, /* CREATOR_STACK_RESTORED_EUI64 (NCP) */
    EZSP_CHILD_TOKEN = 0x10580,
    EZSP_BOOT_TOKEN = 0x1e263
};
static bool boot_counted;
static u32 boot_count;

static addrExt_t restored_ieee;
static const addrExt_t unset_ieee = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
static const addrExt_t zero_ieee = {0};

static bool loadRestoredIeee(void)
{
    nv_sts_t status = nv_flashReadNew(1, NV_MODULE_APP, RESTORED_IEEE_TOKEN, sizeof(restored_ieee), restored_ieee);
    if (status == NV_ITEM_NOT_FOUND)
    {
        memcpy(restored_ieee, unset_ieee, sizeof(restored_ieee));
        return true;
    }
    if (status != NV_SUCC || !memcmp(restored_ieee, zero_ieee, sizeof(restored_ieee)))
    {
        return false;
    }
    if (memcmp(restored_ieee, unset_ieee, sizeof(restored_ieee)))
    {
        memcpy(NIB_IEEE_ADDRESS(), restored_ieee, sizeof(restored_ieee));
    }
    return true;
}

/* 新网的 MAC 初始化会重新装载板上地址；已有网络则从 PIB 快照启动，在 radio_ready 再应用 token。 */
void __real_generateIEEEAddr(void);
void __wrap_generateIEEEAddr(void)
{
    __real_generateIEEEAddr();
    loadRestoredIeee();
}

static u8 writeRestoredIeee(const u8 *ieee)
{
    if (!ready)
    {
        return EMBER_INVALID_CALL;
    }
    if (!memcmp(restored_ieee, ieee, sizeof(restored_ieee)))
    {
        return 0;
    }
    if (forming || g_bdbAttrs.nodeIsOnANetwork)
    {
        return EMBER_INVALID_CALL;
    }
    if (!memcmp(ieee, zero_ieee, sizeof(restored_ieee)))
    {
        return EMBER_BAD_ARGUMENT;
    }
    if (nv_flashWriteNew(1, NV_MODULE_APP, RESTORED_IEEE_TOKEN, sizeof(restored_ieee), (u8 *)ieee) != NV_SUCC)
    {
        return EMBER_FLASH_WRITE_FAILED;
    }
    memcpy(restored_ieee, ieee, sizeof(restored_ieee));
    if (!memcmp(ieee, unset_ieee, sizeof(restored_ieee)))
    {
        __real_generateIEEEAddr();
    }
    else
    {
        memcpy(NIB_IEEE_ADDRESS(), ieee, sizeof(restored_ieee));
    }
    return 0;
}

static bool saveBootCount(u32 value)
{
    if (nv_flashWriteNew(1, NV_MODULE_APP, BOOT_TOKEN, sizeof(value), (u8 *)&value) != NV_SUCC)
    {
        return false;
    }
    boot_count = value;
    return true;
}
static struct
{
    u32 channels;
    u16 pan;
    u8 channel;
    u8 update;
    u8 power;
    u8 ext[8];
} network;
static const u8 power_index[] = {RF_POWER_INDEX_P0p01dBm, RF_POWER_INDEX_P0p80dBm, RF_POWER_INDEX_P1p72dBm,
                                 RF_POWER_INDEX_P3p25dBm, RF_POWER_INDEX_P3p83dBm, RF_POWER_INDEX_P4p35dBm,
                                 RF_POWER_INDEX_P5p68dBm, RF_POWER_INDEX_P6p98dBm, RF_POWER_INDEX_P8p05dBm,
                                 RF_POWER_INDEX_P9p11dBm};
static void applyPower(u8 dbm)
{
    g_zb_txPowerSet = power_index[dbm];
    rf_setTxPower(g_zb_txPowerSet);
}
static bool matchingNetwork(void)
{
    return network.pan == NIB_PAN_ID() && !memcmp(network.ext, NWK_NIB().extPANId, 8);
}

static struct
{
    af_simple_descriptor_t desc;
    u16 clusters[64];
} endpoints[MAX_ACTIVE_EP_NUMBER];
static u8 endpoint_count;
static bool replace_endpoints;

/* Host message tags are independent of the stack-assigned APS counter. */
static struct ApsTransfer
{
    bool used;
    u8 type;
    u8 aps[11];
    u8 tag;
    u16 dst;
    u32 confirm_deadline;
    u32 extend_until;
    bool extend;
    bool confirmed;
    u8 status;
} transfers[8];
static bool sendConfirmation(const struct ApsTransfer *tx);

/* 建网时 SDK 用此位保留主机指定的密钥；子设备认证时同一位会让 Transport Key 发送全零。 */
static void enableJoinKeyTransport(void)
{
    ss_ib.preConfiguredKeyType &= (u8)~SS_PRECONFIGURED_NWKKEY;
}

void radio_ready(bool initialized)
{
    ready = initialized && loadRestoredIeee();
    if (!ready)
    {
        return;
    }
    if (!boot_counted)
    {
        u32 previous = 0;
        nv_sts_t status = nv_flashReadNew(1, NV_MODULE_APP, BOOT_TOKEN, sizeof(previous), (u8 *)&previous);
        if ((status != NV_SUCC && status != NV_ITEM_NOT_FOUND) || !saveBootCount(previous + 1))
        {
            ready = false;
            return;
        }
        boot_counted = true;
    }
    join_policy = wildcard = install_only = allow_rejoin = false;
    tc_transient_clear();
    tc_resume();
    SS_ALLOW_REMOTE_TC_POLICY_CHANGE = false;
    ss_ib.tcPolicy.allowJoins = false;
    network_owned = g_bdbAttrs.nodeIsOnANetwork && tc_has_root()
                    && nv_flashReadNew(1, NV_MODULE_APP, NETWORK_TOKEN, sizeof(network), (u8 *)&network) == NV_SUCC
                    && matchingNetwork() && network.power < sizeof(power_index);
    if (network_owned)
    {
        /* build 2 的已建网络可能从 NV 恢复旧标志，在本次开放入网前修正。 */
        enableJoinKeyTransport();
        applyPower(network.power);
    }
}
void usb_cdc_init(void)
{
    usbcdc_init();
}

void radio_session_reset(void)
{
    interpanRestore();
    updateDisconnect();
    if (ready)
    {
        if (g_bdbAttrs.nodeIsOnANetwork)
        {
            zb_nlmePermitJoiningRequest(0);
        }
        tc_transient_clear();
        wildcard = join_policy = allow_rejoin = install_only = false;
        ss_ib.tcPolicy.allowJoins = ss_ib.tcPolicy.allowRejoins = false;
    }
    replace_endpoints = endpoint_count != 0;
    stack_event = 0;
    localReset();
    radio_scan_cancel();
    memset(transfers, 0, sizeof(transfers));
    peers_reset();
}

void radio_clock_poll(void)
{
    static u32 previous;
    const u32 ticks_ms = SYSTEM_TIMER_TICK_1US * 1000u;
    u32 elapsed = (clock_time() - previous) / ticks_ms;
    previous += elapsed * ticks_ms;
    millis += elapsed;
    rx_remaining = elapsed >= rx_remaining ? 0 : rx_remaining - elapsed;
    tx_remaining = elapsed >= tx_remaining ? 0 : tx_remaining - elapsed;
    interpanPoll(millis);
    updatePoll(millis);
    ash_poll(millis);
    localPoll();
    radio_scan_poll(millis);
    routesPoll();
    for (unsigned i = 0; i < sizeof(transfers) / sizeof(*transfers); i++)
    {
        struct ApsTransfer *tx = transfers + i;
        /* SDK 异常漏确认时也必须归还主机的消息标签；正常休眠轮询留足重试时间。 */
        if (tx->used && !tx->confirmed && (s32)(millis - tx->confirm_deadline) >= 0)
        {
            tx->status = 0x66; /* EMBER_DELIVERY_FAILED */
            tx->confirmed = true;
        }
        if (tx->used && tx->confirmed)
        {
            if (sendConfirmation(tx))
            {
                tx->used = false;
            }
            continue;
        }
        if (!tx->used || !tx->extend || (s32)(tx->extend_until - millis) <= 0)
        {
            continue;
        }
        for (unsigned j = 0; j < APS_TX_CACHE_TABLE_SIZE; j++)
        {
            aps_tx_cache_list_t *packet = aps_txCache_tbl + j;
            if (packet->used && packet->ackNeed && packet->dstAddr.addr_short == tx->dst
                && packet->apsCount == tx->aps[10] && packet->apsAckWaitTimeOut == 1)
            {
                packet->apsAckWaitTimeOut = 2;
            }
        }
    }
    if (wildcard && millis - wildcard_start >= 1000u * transient_seconds)
    {
        wildcard = false;
        ss_ib.tcPolicy.allowJoins = false;
    }
    tc_transient_expire(millis, transient_seconds);
    ss_ib.tcPolicy.allowJoins = join_policy && ((wildcard && !install_only) || tc_transient_any());
    ss_ib.tcPolicy.allowRejoins = allow_rejoin && wildcard && !install_only;
    if (stack_event && ezsp_callback(0x19, &stack_event, 1))
    {
        stack_event = 0;
    }
}

static bool emitIndication(const aps_data_ind_t *ind, const u8 *data, unsigned len)
{
    u8 event[ASH_MTU - 5] = {0};
    /* bellows 会按声明的长度解码回调；残缺的 ZCL 帧不能交给主机。 */
    if (len > sizeof(event) - 19)
    {
        return false;
    }
    if (ind->src_addr_mode != APS_SHORT_SRCADDR_WITHEP)
    {
        return false;
    }
    bool group = ind->dst_addr_mode == APS_SHORT_GROUPADDR_NOEP;
    event[0] = group ? 2 : ind->dst_addr >= 0xfff8 ? 4 : 0;
    put16(event + 1, ind->profile_id);
    put16(event + 3, ind->cluster_id);
    event[5] = ind->src_ep;
    event[6] = ind->dst_ep;
    if (ind->security_status & SECURITY_IN_APSLAYER)
    {
        put16(event + 7, 0x20);
    }
    if (group)
    {
        put16(event + 9, ind->dst_addr);
    }
    event[11] = ind->aps_counter;
    event[12] = ind->lqi;
    event[13] = ind->rssi;
    put16(event + 14, ind->src_short_addr);
    event[16] = event[17] = 0xff;
    event[18] = len;
    memcpy(event + 19, data, len);
    return ezsp_callback(0x45, event, 19 + len);
}

void radio_indication(const aps_data_ind_t *ind, const u8 *data, unsigned len)
{
    rx_remaining = ACTIVITY_MS;
    if (!emitIndication(ind, data, len))
    {
        ezspCallbackLost();
    }
}

void radio_receive(void *arg)
{
    apsdeDataInd_t *ind = arg;
    bool gp_management = ind->indInfo.profile_id == 0xa1e0 && ind->indInfo.cluster_id == 0x21
                         && ind->indInfo.dst_ep == 242 && ind->asduLen >= 3 && (ind->asdu[0] & 0x0f) == 9;
    if (gp_management && !(ind->indInfo.security_status & (SECURITY_IN_NWKLAYER | SECURITY_IN_APSLAYER)))
    {
        ev_buf_free(arg);
        return;
    }
    radio_indication(&ind->indInfo, ind->asdu, ind->asduLen);
    if (gp_management && ind->indInfo.src_short_addr != NIB_NETWORK_ADDRESS())
    {
        zcl_rx_handler(arg);
    }
    else
    {
        ev_buf_free(arg);
    }
}

/* APS loopback on EP0 is stack-dependent. Use the registered AF descriptors
 * and queue both callbacks behind the synchronous sendUnicast response. */
static struct
{
    u8 phase;
    u8 sequence;
    u8 sent[17];
    u8 data[ASH_MTU - 24];
    u8 len;
    aps_data_ind_t ind;
} loopback;

static void localReset(void)
{
    loopback.phase = 0;
}

static void localPoll(void)
{
    if (loopback.phase == 1 && ezsp_callback(0x3f, loopback.sent, sizeof(loopback.sent)))
    {
        loopback.phase = 2;
    }
    if (loopback.phase == 2 && emitIndication(&loopback.ind, loopback.data, loopback.len))
    {
        loopback.phase = 0;
    }
}

static int localDescriptor(const u8 *aps, u8 tag, const u8 *p, unsigned n, u8 *out)
{
    u16 cluster = get16(aps + 2);
    if (n != (cluster == SIMPLE_DESC_REQ_CLID ? 4u : 3u) || get16(p + 1) != NIB_NETWORK_ADDRESS())
    {
        out[0] = EMBER_BAD_ARGUMENT;
        return 2;
    }
    if (loopback.phase)
    {
        out[0] = 0x18;
        return 2;
    }
    u8 *data = loopback.data;
    data[0] = p[0];
    data[1] = 0;
    put16(data + 2, NIB_NETWORK_ADDRESS());
    data[4] = 0;
    loopback.len = 5;
    if (cluster == ACTIVE_EP_REQ_CLID)
    {
        af_endpoint_descriptor_t *entries = af_epDescriptorGet();
        data[4] = af_availableEpNumGet();
        for (unsigned i = 0; i < data[4]; i++)
        {
            data[loopback.len++] = entries[i].ep;
        }
    }
    else if (cluster == NODE_DESC_REQ_CLID)
    {
        node_descriptor_t node;
        af_nodeDescriptorCopy(&node);
        memcpy(data + 4, &node, sizeof(node));
        loopback.len = 4 + sizeof(node);
    }
    else
    {
        af_simple_descriptor_t *desc = af_simpleDescGet(p[3]);
        if (!desc)
        {
            data[1] = p[3] ? ZDO_NOT_ACTIVE : ZDO_INVALID_EP;
        }
        else if (8u + 2u * (desc->app_in_cluster_count + desc->app_out_cluster_count) > sizeof(loopback.data) - 5)
        {
            data[1] = ZDO_INSUFFICIENT_SPACE;
        }
        else
        {
            data[4] = af_simpleDescriptorCopy(data + 5, desc);
            loopback.len += data[4];
        }
    }
    loopback.ind = (aps_data_ind_t){.src_addr_mode = APS_SHORT_SRCADDR_WITHEP,
                                    .dst_addr_mode = APS_SHORT_DSTADDR_WITHEP,
                                    .src_short_addr = NIB_NETWORK_ADDRESS(),
                                    .dst_addr = NIB_NETWORK_ADDRESS(),
                                    .cluster_id = cluster | 0x8000};
    memset(loopback.sent, 0, sizeof(loopback.sent));
    put16(loopback.sent + 1, NIB_NETWORK_ADDRESS());
    memcpy(loopback.sent + 3, aps, 11);
    loopback.sent[13] = ++loopback.sequence;
    loopback.sent[14] = tag;
    loopback.phase = 1;
    out[0] = 0;
    out[1] = loopback.sequence;
    return 2;
}

static int sendAps(u16 id, const u8 *p, unsigned n, u8 *out)
{
    bool group = id == SEND_MULTICAST;
    bool broadcast = id == SEND_BROADCAST;
    unsigned payload_at = group ? 15 : 16;
    if (n < payload_at || n != payload_at + p[payload_at - 1])
    {
        return RADIO_BAD_LENGTH;
    }
    out[0] = EMBER_INVALID_CALL;
    out[1] = 0;
    if (!g_bdbAttrs.nodeIsOnANetwork || (!group && !broadcast && p[0] != 0))
    {
        return 2;
    }
    const u8 *aps = group ? p : p + (broadcast ? 2 : 3);
    epInfo_t dest = {0};
    dest.dstAddrMode = group ? APS_SHORT_GROUPADDR_NOEP : APS_SHORT_DSTADDR_WITHEP;
    dest.dstAddr.shortAddr = group ? get16(aps + 8) : get16(p + (broadcast ? 0 : 1));
    u16 cluster = get16(aps + 2);
    if (!group && !broadcast && dest.dstAddr.shortAddr == NIB_NETWORK_ADDRESS() && !get16(aps) && !aps[4] && !aps[5]
        && (cluster == NODE_DESC_REQ_CLID || cluster == ACTIVE_EP_REQ_CLID || cluster == SIMPLE_DESC_REQ_CLID))
    {
        return localDescriptor(aps, p[payload_at - 2], p + payload_at, n - payload_at, out);
    }
    u8 source_ep = aps[4];
    enum
    {
        LAST_APPLICATION_EP = 240
    };
    dest.dstEp = aps[5];
    dest.profileId = get16(aps);
    if (id == SEND_UNICAST && dest.profileId == HA_PROFILE_ID && source_ep > ZDO_EP && source_ep <= LAST_APPLICATION_EP
        && !af_profileMatchedLocal(HA_PROFILE_ID, source_ep)
        && af_profileMatchedLocal(HA_PROFILE_ID, SAMPLE_GW_ENDPOINT))
    {
        source_ep = SAMPLE_GW_ENDPOINT;
    }
    if (group || broadcast)
    {
        dest.radius = aps[11];
    }
    u16 options = get16(aps + 6);
    if (options & 0x20)
    {
        dest.txOptions |= APS_TX_OPT_SECURITY_ENABLED;
    }
    if (options & 0x40)
    {
        dest.txOptions |= APS_TX_OPT_ACK_TX;
    }
    if (options & 0x8000)
    {
        dest.txOptions |= APS_TX_OPT_FRAG_PERMITTED;
    }
    for (unsigned i = 0; i < sizeof(transfers) / sizeof(*transfers); i++)
    {
        struct ApsTransfer *tx = transfers + i;
        if (tx->used)
        {
            continue;
        }
        u8 sequence;
        u8 status = af_dataSend(source_ep, &dest, cluster, n - payload_at, (u8 *)p + payload_at, &sequence);
        if (status)
        {
            out[0] = 0x18;
            return 2;
        }
        replace_endpoints = false;
        if (aps[4] == 242)
        {
            gpHostRequest(&dest, cluster, p + payload_at, n - payload_at);
        }
        tx_remaining = ACTIVITY_MS;
        tx->used = true;
        tx->confirmed = false;
        tx->type = group ? 3 : broadcast ? 6 : 0;
        tx->dst = dest.dstAddr.shortAddr;
        tx->extend = !group && !broadcast && peer_extended(tx->dst);
        tx->extend_until = millis + 7680;
        tx->confirm_deadline = millis + 60000u;
        memcpy(tx->aps, aps, 11);
        tx->aps[10] = sequence;
        tx->tag = p[payload_at - 2];
        out[0] = 0;
        out[1] = sequence;
        return 2;
    }
    out[0] = 0x18;
    return 2;
}

/* Keep APS confirmations until ASH accepts them, including when host reads stall. */
static bool sendConfirmation(const struct ApsTransfer *tx)
{
    u8 event[17] = {0};
    event[0] = tx->type;
    put16(event + 1, tx->dst);
    memcpy(event + 3, tx->aps, 11);
    event[14] = tx->tag;
    event[15] = tx->status;
    return ezsp_callback(0x3f, event, sizeof(event));
}

void radio_confirm(void *arg)
{
    apsdeDataConf_t *cnf = arg;
    for (unsigned i = 0; i < sizeof(transfers) / sizeof(*transfers); i++)
    {
        struct ApsTransfer *tx = transfers + i;
        if (!tx->used || tx->confirmed || tx->aps[10] != cnf->apsCnt || tx->dst != cnf->dstAddr.addr_short)
        {
            continue;
        }
        if (cnf->status && !tx->type)
        {
            radio_route_error(true);
        }
        tx->status = cnf->status ? 0x66 : 0;
        tx->confirmed = true;
        return;
    }
}

static u8 addEndpoint(const u8 *p, unsigned n)
{
    if (n < 8 || n != 8u + 2u * (p[6] + p[7]) || !p[0] || p[0] == 255)
    {
        return EZSP_INVALID_VALUE;
    }
    if (p[6] + p[7] > 64)
    {
        return 0x35;
    }
    if (replace_endpoints)
    {
        while (endpoint_count)
        {
            af_endpointUnregister(endpoints[--endpoint_count].desc.endpoint);
        }
        replace_endpoints = false;
    }
    if (af_simpleDescGet(p[0]))
    {
        return EZSP_INVALID_CALL;
    }
    if (endpoint_count == MAX_ACTIVE_EP_NUMBER)
    {
        return 0x35;
    }
    af_simple_descriptor_t *desc = &endpoints[endpoint_count].desc;
    u16 *clusters = endpoints[endpoint_count].clusters;
    *desc = (af_simple_descriptor_t){.endpoint = p[0],
                                     .app_profile_id = get16(p + 1),
                                     .app_dev_id = get16(p + 3),
                                     .app_dev_ver = p[5],
                                     .app_in_cluster_count = p[6],
                                     .app_out_cluster_count = p[7],
                                     .app_in_cluster_lst = clusters,
                                     .app_out_cluster_lst = clusters + p[6]};
    for (unsigned i = 0; i < p[6] + p[7]; i++)
    {
        clusters[i] = get16(p + 8 + i * 2);
    }
    if (!af_endpointRegister(p[0], desc, radio_receive, radio_confirm))
    {
        return 0x35;
    }
    endpoint_count++;
    return 0;
}

static int configValue(u8 id)
{
    switch (id)
    {
    case 0x0c:
        return NWK_NIB().stackProfile;
    case 0x0d:
        return ss_ib.securityLevel;
    case 0x11:
        return NWK_NIB().maxChildren;
    case 0x12:
        return ((u32)MAC_IB().transactionPersistenceTime * 384u) / 25u;
    case 0x13:
        return NWK_NIB().endDevTimeoutDefault;
    case 0x1c:
        return APS_IB().aps_max_window_size;
    case 0x1d:
        return APS_IB().aps_interframe_delay;
    case 0x05:
        return peers_capacity();
    case 0x1e:
        return TL_ZB_NWK_ADDR_MAP_SIZE > 255 ? 255 : TL_ZB_NWK_ADDR_MAP_SIZE;
    case 0x06:
        return APS_GROUP_TABLE_NUM;
    case 0x2d:
        return 1;
    default:
        return -1;
    }
}

/* SDK group rows contain several endpoints. EZSP addresses each membership by index. */
static struct GroupMembership
{
    u16 group;
    u8 ep;
} memberships[APS_GROUP_TABLE_NUM];

static int multicastEntry(u16 id, const u8 *p, unsigned n, u8 *out)
{
    bool write = id == SET_MULTICAST_ENTRY;
    if (n != (write ? 5u : 1u))
    {
        return RADIO_BAD_LENGTH;
    }
    memset(out, 0, write ? 1 : 5);
    if (p[0] >= APS_GROUP_TABLE_NUM)
    {
        out[0] = EMBER_BAD_ARGUMENT;
        return write ? 1 : 5;
    }
    struct GroupMembership *slot = &memberships[p[0]];
    if (!write)
    {
        put16(out + 1, slot->group);
        out[3] = slot->ep;
        return 5;
    }
    u16 group = get16(p + 1);
    u8 ep = p[3];
    if (p[4] || (ep && !af_simpleDescGet(ep)))
    {
        out[0] = EMBER_BAD_ARGUMENT;
    }
    else if (ep && slot->ep && (slot->group != group || slot->ep != ep))
    {
        /* Release the old row explicitly before reusing its index. */
        out[0] = EMBER_INVALID_CALL;
    }
    else if (ep)
    {
        for (unsigned i = 0; i < APS_GROUP_TABLE_NUM; i++)
        {
            if (i != p[0] && memberships[i].ep == ep && memberships[i].group == group)
            {
                out[0] = EMBER_BAD_ARGUMENT;
                return 1;
            }
        }
        aps_add_group_req_t req = {.group_addr = group, .ep = ep};
        aps_status_t result = aps_me_group_add_req(&req);
        if (result == APS_STATUS_SUCCESS || result == APS_STATUS_DUPLICATE_ENTRY)
        {
            *slot = (struct GroupMembership){group, ep};
        }
        else
        {
            out[0] = EMBER_BAD_ARGUMENT;
        }
    }
    else if (slot->ep)
    {
        aps_delete_group_req_t req = {.group_addr = slot->group, .ep = slot->ep};
        aps_status_t result = aps_me_group_delete_req(&req);
        if (result == APS_STATUS_SUCCESS || result == APS_STATUS_INVALID_GROUP)
        {
            *slot = (struct GroupMembership){0};
        }
        else
        {
            out[0] = EMBER_BAD_ARGUMENT;
        }
    }
    return 1;
}

int radio_command(u16 id, const u8 *p, unsigned n, u8 *out)
{
    bool up = ready && g_bdbAttrs.nodeIsOnANetwork;
    switch (id)
    {
    case 0xb9:
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = up && network_owned ? interpanChannel(*p) : EMBER_INVALID_CALL;
        return 1;
    case 0x51:
    case 0x96:
        out[0] = up && network_owned ? interpanSend(p, n, id == 0x51) : EMBER_INVALID_CALL;
        return 1;
    case 0x47: /* customFrame, B91 USB updater */
        return updateCommand(p, n, out);
    case GET_TOKEN_DATA:
    case SET_TOKEN_DATA:
    {
        bool write = id == SET_TOKEN_DATA;
        if (write ? n < 12 : n != 8)
        {
            return RADIO_BAD_LENGTH;
        }
        u32 key;
        u32 index;
        u32 size;
        memcpy(&key, p, 4);
        memcpy(&index, p + 4, 4);
        if (write)
        {
            memcpy(&size, p + 8, 4);
            if (size != n - 12)
            {
                return RADIO_BAD_LENGTH;
            }
        }
        out[0] = EMBER_INDEX_OUT_OF_RANGE;
        if (key == EZSP_CHILD_TOKEN && !write && ready && index < NWK_NIB().maxChildren)
        {
            nwk_childTableInfo_t page;
            tl_childNodesListGet(index, &page);
            if (page.info.status || !page.info.childNodesNum || !nwk_neTblGetByShortAddr(page.list[0].nwkAddr))
            {
                return 1;
            }
            /* bellows 读取 NV3 子表确认恢复成功；从同一份 Telink 子表导出有效条目。 */
            size = 11;
            memcpy(out + 5, page.list[0].extAddr, 8);
            put16(out + 13, page.list[0].nwkAddr);
            out[15] = 0x80;
        }
        else if (index)
        {
            return 1;
        }
        else if (key == EZSP_RESTORED_EUI64)
        {
            if (write)
            {
                out[0] = size == sizeof(restored_ieee) ? writeRestoredIeee(p + 12) : EMBER_BAD_ARGUMENT;
                return 1;
            }
            if (!ready)
            {
                out[0] = EMBER_INVALID_CALL;
                return 1;
            }
            size = sizeof(restored_ieee);
            memcpy(out + 5, restored_ieee, size);
        }
        else if (key == EZSP_BOOT_TOKEN && !write && boot_counted)
        {
            size = sizeof(boot_count);
            memcpy(out + 5, &boot_count, size);
        }
        else
        {
            return 1;
        }
        out[0] = 0;
        memcpy(out + 1, &size, 4);
        return 5 + size;
    }
    case ADD_ENDPOINT:
        out[0] = addEndpoint(p, n);
        return 1;
    case GET_EXTENDED_VALUE:
        if (n != 5)
        {
            return RADIO_BAD_LENGTH;
        }
        if (p[0] || p[2] || p[3] || p[4])
        {
            out[0] = EZSP_INVALID_ID;
            out[1] = 0;
            return 2;
        }
        out[0] = !replace_endpoints && af_simpleDescGet(p[1]) ? 0 : EZSP_INVALID_VALUE;
        out[1] = 2;
        put16(out + 2, out[0] ? 0 : 1);
        return 4;
    case GET_MFG_TOKEN:
    {
        enum
        {
            MFG_STRING = 0x01,
            MFG_BOARD_NAME = 0x02,
            TOKEN_TEXT_SIZE = 16
        };
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        if (p[0] != MFG_STRING && p[0] != MFG_BOARD_NAME)
        {
            out[0] = 0;
            return 1;
        }
        /* ZCL 字符串首字节为文本长度，EZSP 制造信息使用 16 字节定宽文本。 */
        const u8 *text = p[0] == MFG_STRING ? g_zcl_basicAttrs.manuName : g_zcl_basicAttrs.modelId;
        unsigned length = text[0] < TOKEN_TEXT_SIZE ? text[0] : TOKEN_TEXT_SIZE;
        out[0] = TOKEN_TEXT_SIZE;
        memset(out + 1, 0, TOKEN_TEXT_SIZE);
        memcpy(out + 1, text + 1, length);
        return 1 + TOKEN_TEXT_SIZE;
    }
    case SET_MANUFACTURER_CODE:
        if (n != 2)
        {
            return RADIO_BAD_LENGTH;
        }
        af_nodeDescManuCodeUpdate(get16(p));
        return 0;
    case NETWORK_INIT:
        if (n != 2)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = !ready || (up && !network_owned) ? EMBER_INVALID_CALL : up ? 0 : EMBER_NOT_JOINED;
        if (!out[0])
        {
            stack_event = 0x90;
        }
        return 1;
    case NETWORK_STATE:
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = up ? 2 : forming ? 1 : 0;
        return 1;
    case GET_EUI64:
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        memcpy(out, NIB_IEEE_ADDRESS(), 8);
        return 8;
    case GET_NODE_ID:
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        put16(out, up ? NIB_NETWORK_ADDRESS() : 0xffff);
        return 2;
    case GET_NETWORK_PARAMETERS:
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 22);
        out[0] = up ? 0 : EMBER_NOT_JOINED;
        if (up)
        {
            out[1] = 1;
            memcpy(out + 2, NWK_NIB().extPANId, 8);
            put16(out + 10, NIB_PAN_ID());
            out[12] = network.power;
            out[13] = MAC_IB().phyChannelCur;
            put16(out + 15, NWK_NIB().managerAddr);
            out[17] = NWK_NIB().updateId;
            u32 mask = network.channels ? network.channels : zb_apsChannelMaskGet();
            memcpy(out + 18, &mask, 4);
        }
        return 22;
    case SEND_UNICAST:
    case SEND_BROADCAST:
    case SEND_MULTICAST:
        return sendAps(id, p, n, out);
    case GET_CONFIGURATION:
    case SET_CONFIGURATION:
    {
        if (n != (id == GET_CONFIGURATION ? 1u : 3u))
        {
            return RADIO_BAD_LENGTH;
        }
        if (p[0] == 0x36)
        {
            if (id == SET_CONFIGURATION)
            {
                transient_seconds = get16(p + 1);
            }
            out[0] = 0;
            put16(out + 1, transient_seconds);
            return id == SET_CONFIGURATION ? 1 : 3;
        }
        if (id == SET_CONFIGURATION)
        {
            u16 v = get16(p + 1);
            if (p[0] == 0x12 && v && ((u32)v * 25u) % 384u == 0)
            {
                MAC_IB().transactionPersistenceTime = ((u32)v * 25u) / 384u;
            }
            if (p[0] == 0x13 && v <= 14)
            {
                NWK_NIB().endDevTimeoutDefault = v;
            }
            if (p[0] == 0x1c && v == 1)
            {
                APS_IB().aps_max_window_size = v;
            }
            if (p[0] == 0x1d && v <= 255)
            {
                APS_IB().aps_interframe_delay = v;
            }
        }
        int value = configValue(p[0]);
        out[0] = value < 0 ? EZSP_INVALID_ID : 0;
        if (id == GET_CONFIGURATION)
        {
            put16(out + 1, value < 0 ? 0 : value);
            return 3;
        }
        if (!out[0] && value != get16(p + 1))
        {
            out[0] = EZSP_INVALID_VALUE;
        }
        return 1;
    }
    case SET_POLICY:
        if (n != 2)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = 0;
        if (p[0] == 0 && !(p[1] & ~0x13u))
        {
            join_policy = !!(p[1] & 1);
            install_only = !!(p[1] & 0x10);
            allow_rejoin = !!(p[1] & 2);
            ss_ib.tcPolicy.allowInstallCode = install_only ? 2 : 1;
            ss_ib.tcPolicy.useWhiteList = install_only;
            ss_ib.tcPolicy.allowJoins = join_policy && ((wildcard && !install_only) || tc_transient_any());
            ss_ib.tcPolicy.allowRejoins = allow_rejoin && wildcard && !install_only;
        }
        else if (p[0] == 6 && p[1] == 0x60)
        {
            ss_ib.tcPolicy.allowAppLKrequest = 0;
        }
        else if (p[0] == 5 && (p[1] >= 0x50 && p[1] <= 0x52))
        {
            tc_policy(p[1]);
        }
        else if (p[0] != 4 || p[1] != 0x40)
        {
            out[0] = EZSP_INVALID_VALUE;
        }
        return 1;
    case GET_MULTICAST_ENTRY:
    case SET_MULTICAST_ENTRY:
        return multicastEntry(id, p, n, out);
    case FORM_NETWORK:
    {
        if (n != 20)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = EMBER_INVALID_CALL;
        if (!ready || up || forming || !tc_has_root())
        {
            return 1;
        }
        u32 channels;
        memcpy(&channels, p + 16, 4);
        if (get16(p + 8) == 0xffff || p[11] < 11 || p[11] > 26 || (channels && !(channels & (1u << p[11]))) || p[12]
            || get16(p + 13))
        {
            out[0] = EMBER_BAD_ARGUMENT;
            return 1;
        }
        if (p[10] >= sizeof(power_index))
        {
            out[0] = 2;
            return 1;
        }
        network.pan = get16(p + 8);
        network.channel = p[11];
        network.power = p[10];
        network.channels = channels ? channels : (1u << p[11]);
        network.update = p[15];
        memcpy(network.ext, p, 8);
        if (nv_flashWriteNew(1, NV_MODULE_APP, NETWORK_TOKEN, sizeof(network), (u8 *)&network) != NV_SUCC
            || zb_apsChannelMaskSet(1u << network.channel) != APS_STATUS_SUCCESS)
        {
            return 1;
        }
        zb_apsExtPanidSet(network.ext);
        NIB_PAN_ID() = network.pan;
        NWK_NIB().managerAddr = 0;
        NWK_NIB().updateId = network.update;
        applyPower(network.power);
        formation_done = network_owned = false;
        forming = bdb_networkFormationStart() == BDB_STATE_IDLE;
        if (forming)
        {
            out[0] = 0;
        }
        return 1;
    }
    case SET_INITIAL_SECURITY_STATE:
        if (n != 43)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = ready && !forming ? tc_initial(p) : EMBER_INVALID_CALL;
        return 1;
    case 0x69: /* getCurrentSecurityState */
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 11);
        out[0] = up ? 0 : EMBER_NOT_JOINED;
        if (up)
        {
            put16(out + 1, tc_has_root() ? 0x84 : 0);
            memcpy(out + 3, NIB_IEEE_ADDRESS(), 8);
        }
        return 11;
    case 0x114: /* exportKey, v13 */
        if (n != 18)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 20);
        out[16] = get16(p + 2) || p[12] || (p[13] & ~1u) ? 0x21 : tc_export(p[0], p[1], out);
        return 20;
    case 0x73:
        if (n != 16)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = ready && network_owned ? tc_distribute_key(p) : EMBER_INVALID_CALL;
        return 1;
    case 0x74:
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = ready && network_owned ? tc_switch_key() : EMBER_INVALID_CALL;
        return 1;
    case 0x116: /* getNetworkKeyInfo */
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 12);
        if (up)
        {
            out[4] = 1;
            out[5] = tc_next_key();
            out[6] = ss_ib.activeKeySeqNum;
            if (out[5])
            {
                out[7] = out[6] + 1;
            }
            u32 counter = ss_outgoingFrameCntGet();
            memcpy(out + 8, &counter, 4);
        }
        return 12;
    case 0x65:
    case 0xf1:
    { /* readAndClearCounters / readCounters */
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        sys_diagnostics_t *d = &g_sysDiags;
        const u32 values[42] = {d->macRxBcast,
                                d->macTxBcast,
                                d->macRxUcast,
                                d->macTxUcast,
                                d->macTxUcastRetry,
                                d->macTxUcastFail,
                                d->apsRxBcast,
                                d->apsTxBcast,
                                d->apsRxUcast,
                                d->apsTxUcastSuccess,
                                d->apsTxUcastRetry,
                                d->apsTxUcastFail,
                                d->routeDiscInitiated,
                                d->neighborAdded,
                                d->neighborRemoved,
                                d->neighborStale,
                                d->joinIndication,
                                d->childMoved,
                                [21] = d->nwkFCFailure,
                                [22] = d->apsFCFailure,
                                [24] = d->apsUnauthorizedKey,
                                d->nwkDecryptFailures,
                                d->apsDecryptFailures,
                                d->packetBufferAllocateFailures,
                                d->relayedUcast,
                                d->phytoMACqueuelimitreached,
                                d->packetValidateDropCount,
                                [32] = d->macTxCcaFail};
        static u32 baseline[42];
        for (unsigned i = 0; i < 42; i++)
        {
            u32 delta = values[i] - baseline[i];
            if (i > 3 && i != 32)
            {
                delta = (u16)delta;
            }
            put16(out + 2 * i, delta > 65535 ? 65535 : delta);
            if (id == 0x65)
            {
                baseline[i] = values[i];
            }
        }
        return 84;
    }
    case 0xac:
    { /* restore child table from coordinator backup */
        if (n != 19)
        {
            return RADIO_BAD_LENGTH;
        }
        nlme_directJoin_req_t req = {0};
        u8 type = p[9];
        req.nwkAddr = get16(p + 10);
        memcpy(req.deviceAddr, p + 1, 8);
        if (!up || p[0] >= NWK_NIB().maxChildren || !req.nwkAddr || req.nwkAddr >= 0xfff8 || type < 2 || type > 4
            || p[12])
        {
            out[0] = EMBER_BAD_ARGUMENT;
            return 1;
        }
        req.capabilityInfo.devType = type == 2;
        req.capabilityInfo.rcvOnWhenIdle = type != 4;
        out[0] = zb_nwkDirectJoinAccept(&req) ? EMBER_INVALID_CALL : 0;
        return 1;
    }
    case 0x10: /* setConcentrator */
        if (n != 10)
        {
            return RADIO_BAD_LENGTH;
        }
        if (p[0] > 1 || (get16(p + 1) != 0xfff8 && get16(p + 1) != 0xfff9)
            || (p[0] && (!get16(p + 5) || get16(p + 3) > get16(p + 5))))
        {
            out[0] = EMBER_BAD_ARGUMENT;
            return 1;
        }
        routes.enabled = NWK_NIB().isConcentrator = p[0];
        routes.no_cache = get16(p + 1) == 0xfff8;
        routes.radius = NWK_NIB().concentratorRadius = p[9];
        routes.min = get16(p + 3);
        routes.max = get16(p + 5);
        routes.error_limit = p[7];
        routes.failure_limit = p[8];
        routes.running = false;
        out[0] = 0;
        return 1;
    case 0x5a: /* setSourceRouteDiscoveryMode */
        if (n != 1 || p[0] > 2)
        {
            return RADIO_BAD_LENGTH;
        }
        if (p[0] && (!routes.running || p[0] == 2))
        {
            routes.next = millis;
        }
        routes.running = routes.enabled && p[0];
        memset(out, routes.running ? 0 : 0xff, 4);
        if (routes.running && (s32)(routes.next - millis) > 0)
        {
            u32 delta = routes.next - millis;
            memcpy(out, &delta, 4);
        }
        return 4;
    case 0xa8: /* removeDevice */
    {
        if (n != 18)
        {
            return RADIO_BAD_LENGTH;
        }
        if (!up || get16(p) >= 0xfff8)
        {
            out[0] = EMBER_INVALID_CALL;
            return 1;
        }
        ss_apsmeRemoveDeviceReq_t req;
        memcpy(req.parentAddr, p + 2, 8);
        memcpy(req.targetExtAddr, p + 10, 8);
        out[0] = zb_apsmeRemoveDevReq(&req) ? 0x18 : 0;
        return 1;
    }
    case 0x7a: /* neighborCount */
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = tl_zbNeighborTableNumGet();
        return 1;
    case 0x79: /* getNeighbor: enumerate active entries without physical slot holes */
    {
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 15);
        out[0] = EMBER_INDEX_OUT_OF_RANGE;
        tl_zb_normal_neighbor_entry_t *neighbor = g_zb_neighborTbl.activeHead;
        for (unsigned i = 0; neighbor && i < p[0]; ++i)
        {
            neighbor = neighbor->activeNext;
        }
        if (!neighbor || neighbor->addrmapIdx >= TL_ZB_NWK_ADDR_MAP_SIZE)
        {
            return 15;
        }
        tl_zb_addr_map_entry_t *addr = &g_nwkAddrMap.addrMap[neighbor->addrmapIdx];
        if (!addr->used)
        {
            return 15;
        }
        out[0] = 0;
        put16(out + 1, addr->shortAddr);
        out[3] = neighbor->lqi;
        out[4] = rf_lqi2cost(neighbor->lqi);
        out[5] = neighbor->outgoingCost;
        out[6] = neighbor->age;
        memcpy(out + 7, addr->extAddr, 8);
        return 15;
    }
    case 0x7b: /* getRouteTableEntry */
    {
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 9);
        out[0] = EMBER_INDEX_OUT_OF_RANGE;
        if (p[0] >= ROUTING_TABLE_SIZE)
        {
            return 9;
        }
        const nwk_routingTabEntry_t *route = &g_routingTab[p[0]];
        out[0] = 0;
        put16(out + 1, route->dstAddr);
        put16(out + 3, route->nextHopAddr);
        out[5] = route->status == NWK_ROUTE_STATE_DISCOVERY_FAILED ? NWK_ROUTE_STATE_DISCOVERY_INACTIVE : route->status;
        if (out[5] == NWK_ROUTE_STATE_DISCOVERY_INACTIVE)
        {
            put16(out + 1, 0xffff);
        }
        /* SDK 的 forgetCnt 以老化周期计，不是 EZSP 要求的秒数。 */
        out[7] = !route->manyToOne ? 0 : route->noRouteCache ? 1 : 2;
        out[8] = route->routeRecordRequired ? 2 : 0;
        return 9;
    }
    case 0x99: /* setRadioPower */
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        if (p[0] >= sizeof(power_index))
        {
            out[0] = EMBER_BAD_ARGUMENT;
            return 1;
        }
        network.power = p[0];
        applyPower(p[0]);
        out[0] = 0;
        return 1;
    case 0x4a:
    {
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 19);
        nwk_childTableInfo_t page;
        tl_childNodesListGet(p[0], &page);
        out[0] = EMBER_NOT_JOINED;
        if (!page.info.status && page.info.childNodesNum)
        {
            nwk_childNodesList_t *child = page.list;
            tl_zb_normal_neighbor_entry_t *entry = nwk_neTblGetByShortAddr(child->nwkAddr);
            if (entry)
            {
                out[0] = 0;
                memcpy(out + 1, child->extAddr, 8);
                out[9] = entry->deviceType == 1 ? 2 : entry->rxOnWhileIdle ? 3 : 4;
                put16(out + 10, child->nwkAddr);
                memcpy(out + 15, &entry->devTimeout, 4);
            }
        }
        return 19;
    }
    case 0x75:
    case 0x76:
    case 0x10e:
        return tc_table_command(id, p, n, out);
    case 0x10f:
    {
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 40);
        addrExt_t addr;
        u8 count = 0;
        ss_dev_pair_set_t pair;
        ss_nodeMacAddrFromdevKeyPair(p[0], 1, &count, &addr);
        if (!count || ss_devKeyPairFind(addr, &pair) != NV_SUCC || pair.keyAttr != SS_VERIFIED_KEY)
        {
            out[36] = 0x2d;
        }
        else
        {
            memcpy(out, addr, 8);
            memcpy(out + 8, pair.linkKey, 16);
            put16(out + 24, 0x0e);
            memcpy(out + 26, &pair.outgoingFrameCounter, 4);
            memcpy(out + 30, &pair.incomingFrameCounter, 4);
        }
        return 40;
    }
    case 0x111:
    { /* wildcard interoperability link key used for standard commissioning */
        static const u8 any[8] = {0}, all[8] = {255, 255, 255, 255, 255, 255, 255, 255};
        if (n != 25)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 4);
        if (p[24])
        {
            out[0] = 0x21;
        }
        else if (memcmp(p, any, 8) && memcmp(p, all, 8))
        {
            out[0] = tc_transient_add(p, p + 8, millis);
        }
        else if (memcmp(p + 8, "ZigBeeAlliance09", 16))
        {
            out[0] = 0x21;
        }
        else
        {
            wildcard_start = millis;
            wildcard = true;
            ss_ib.tcPolicy.allowJoins = join_policy;
        }
        return 4;
    }
    case 0x6b:
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        tc_transient_clear();
        wildcard = false;
        ss_ib.tcPolicy.allowJoins = false;
        return 0;
    case 0x22: /* permitJoining */
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = up ? zb_nlmePermitJoiningRequest(p[0]) : EMBER_NOT_JOINED;
        return 1;
    case 0xb1: /* clearKeyTable */
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        if (up || forming)
        {
            out[0] = EMBER_INVALID_CALL;
            return 1;
        }
        out[0] = nv_resetModule(NV_MODULE_KEYPAIR) == NV_SUCC ? 0 : 0x4b;
        if (!out[0])
        {
            memset(g_ssTcKeyPair, 0, SS_TC_KEY_PAIR_CACHE_NUM * sizeof(*g_ssTcKeyPair));
            ss_ib.devKeyPairNum = 0;
        }
        return 1;
    case 0x1a:
        if (n != 6)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = ready && !forming ? radio_scan_start(p) : EMBER_INVALID_CALL;
        return 1;
    case 0x1d:
        if (n)
        {
            return RADIO_BAD_LENGTH;
        }
        radio_scan_cancel();
        out[0] = 0;
        return 1;
    case 0x20: /* leaveNetwork */
    case 0x77:
    { /* tokenFactoryReset */
        bool leave = id == 0x20;
        if (leave ? n != 0 : n != 2 || p[0] > 1 || p[1] > 1)
        {
            return RADIO_BAD_LENGTH;
        }
        if (!ready || forming)
        {
            return RADIO_INVALID_CALL;
        }
        if (leave && !up)
        {
            out[0] = EMBER_NOT_JOINED;
            return 1;
        }
        routes.running = false;
        wildcard = false;
        peers_reset();
        radio_scan_cancel();
        if (up)
        {
            zb_nlmePermitJoiningRequest(0);
        }
        if (nv_resetToFactoryNew() != NV_SUCC
            || (!leave && !p[0] && nv_resetModule(NV_MODULE_NWK_FRAME_COUNT) != NV_SUCC))
        {
            return RADIO_INVALID_CALL;
        }
        /* Leave 清除网络状态但保留协调器身份；显式工厂复位回到板上原地址。 */
        if (memcmp(restored_ieee, unset_ieee, sizeof(restored_ieee)))
        {
            if (leave)
            {
                if (nv_flashWriteNew(1, NV_MODULE_APP, RESTORED_IEEE_TOKEN, sizeof(restored_ieee), restored_ieee)
                    != NV_SUCC)
                {
                    ready = false;
                    return RADIO_INVALID_CALL;
                }
            }
            else
            {
                memcpy(restored_ieee, unset_ieee, sizeof(restored_ieee));
                __real_generateIEEEAddr();
            }
        }
        if (!saveBootCount(leave || p[1] ? boot_count : 0))
        {
            return RADIO_INVALID_CALL;
        }
        tc_transient_clear();
        tc_forget();
        memset(&network, 0, sizeof(network));
        memset(memberships, 0, sizeof(memberships));
        memset(transfers, 0, sizeof(transfers));
        localReset();
        if (up)
        {
            /* The same stack/BDB restart used by tl_bdbReset2FN, without resetting USB. */
            ready = false;
            zb_reset();
            tl_bdbReset();
        }
        if (!leave && !p[0])
        {
            ss_ib.outgoingFrameCounter = ss_ib.prevOutgoingFrameCounter = 0;
        }
        if (leave)
        {
            stack_event = 0x91;
            out[0] = 0;
            return 1;
        }
        return 0;
    }
    case GET_VALUE:
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = EZSP_INVALID_ID;
        out[1] = 0;
        return 2;
    case SET_VALUE:
        if (n < 2 || n != 2u + p[1])
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = EZSP_INVALID_ID;
        if (p[0] == 0x0a && p[1] == 2 && get16(p + 2) == 0x110)
        {
            NWK_NIB().leaveReqAllowed = false;
            out[0] = 0;
        }
        else if (p[0] == 7 && p[1] == 1 && p[2] == 1 && up)
        {
            zdo_ssInfoSaveToFlash();
            out[0] = 0;
        }
        else if ((p[0] == 0x23 || p[0] == 0x24) && p[1] == 4 && !up && !forming)
        {
            u32 counter;
            memcpy(&counter, p + 2, 4);
            /* The SDK shares a monotonic outgoing counter across both layers. */
            if (counter < ss_ib.outgoingFrameCounter)
            {
                counter = ss_ib.outgoingFrameCounter;
            }
            if (counter >= 0xfffff000u)
            {
                out[0] = EZSP_INVALID_VALUE;
                return 1;
            }
            out[0] = nv_nwkFrameCountSaveToFlash(counter) == NV_SUCC ? 0 : EZSP_INVALID_CALL;
            if (!out[0])
            {
                ss_ib.outgoingFrameCounter = counter;
            }
        }
        return 1;
    default:
        return peer_command(id, p, n, out);
    }
}

void radio_formation_status(u8 status)
{
    if (!forming)
    {
        return;
    }
    if (status == BDB_COMMISSION_STA_FORMATION_DONE)
    {
        enableJoinKeyTransport();
        formation_done = true;
    }
    else if (status == BDB_COMMISSION_STA_FORMATION_FAILURE)
    {
        forming = false;
        stack_event = 0xb5;
    }
}

/* Called after BDB has saved its network data and returned to idle. Compare
 * the saved PAN, channel and active key before announcing NETWORK_UP. */
void radio_formation_saved(void)
{
    if (!forming || !formation_done)
    {
        return;
    }
    zb_info_t saved;
    ss_info_base_t security;
    forming = formation_done = false;
    network_owned = matchingNetwork() && MAC_IB().phyChannelCur == network.channel
                    && nv_flashReadNew(1, NV_MODULE_ZB_INFO, NV_ITEM_ZB_INFO, sizeof(saved), (u8 *)&saved) == NV_SUCC
                    && saved.bdbAttr.nodeIsOnANetwork && saved.nwkNib.panId == network.pan
                    && !memcmp(saved.nwkNib.extPANId, network.ext, 8) && saved.macPib.phyChannelCur == network.channel
                    && nv_flashReadNew(1, NV_MODULE_APS, NV_ITEM_APS_SSIB, sizeof(security), (u8 *)&security) == NV_SUCC
                    && security.activeSecureMaterialIndex < SECUR_N_SECUR_MATERIAL
                    && !memcmp(security.nwkSecurMaterialSet[security.activeSecureMaterialIndex].key,
                               ss_ib.nwkSecurMaterialSet[ss_ib.activeSecureMaterialIndex].key, 16);
    if (!network_owned)
    {
        ready = false;
        tc_forget();
        tl_bdbReset2FN();
    }
    stack_event = network_owned ? 0x90 : 0xb5;
}

zbhciTx_e usb_cdc_txMsg(u16 cmd, u16 len, u8 *payload)
{
    if (cmd == ZBHCI_CMD_NODES_DEV_ANNCE_IND && len == 11)
    {
        static u8 tsn;
        u8 zdo[12] = {++tsn, payload[1], payload[0]};
        for (unsigned i = 0; i < 8; i++)
        {
            zdo[3 + i] = payload[9 - i];
        }
        zdo[11] = payload[10];
        aps_data_ind_t ind = {.src_addr_mode = APS_SHORT_SRCADDR_WITHEP,
                              .src_short_addr = get16(zdo + 1),
                              .dst_addr = 0xfffd,
                              .cluster_id = 0x13};
        radio_indication(&ind, zdo, sizeof(zdo));
    }
    return ZBHCI_TX_SUCCESS;
}

void radio_leave(const u8 *ieee, u8 rejoin)
{
    (void)rejoin;
    u16 short_addr;
    u16 idx;
    if (tl_zbShortAddrByExtAddr(&short_addr, (u8 *)ieee, &idx) == TL_RETURN_INVALID)
    {
        return;
    }
    u8 event[14] = {0};
    put16(event, short_addr);
    memcpy(event + 2, ieee, 8);
    event[10] = 2;
    put16(event + 12, 0xffff);
    if (!ezsp_callback(0x24, event, sizeof(event)))
    {
        ezspCallbackLost();
    }
}

bool radio_tc_join(zdo_tc_join_ind_t *ind)
{
    u16 parent = 0xffff;
    u16 index;
    if (!memcmp(ind->parentIeeeAddr, NIB_IEEE_ADDRESS(), 8))
    {
        parent = NIB_NETWORK_ADDRESS();
    }
    else
    {
        tl_zbShortAddrByExtAddr(&parent, ind->parentIeeeAddr, &index);
    }
    bool allow = true;
    if (ind->sta == SS_STANDARD_DEV_UNSECURED_JOIN)
    {
        allow = join_policy && ((wildcard && !install_only) || tc_transient_known(ind->devIeeeAddr));
    }
    if (ind->sta == SS_STANDARD_DEV_TC_REJOIN)
    {
        allow = allow_rejoin;
    }

    u8 event[14];
    put16(event, ind->devShortAddr);
    memcpy(event + 2, ind->devIeeeAddr, 8);
    event[10] = ind->sta;
    event[11] = allow ? (ind->sta == SS_STANDARD_DEV_SECURED_REJOIN ? 3 : 0) : 2;
    put16(event + 12, parent);
    if (!ezsp_callback(0x24, event, sizeof(event)))
    {
        ezspCallbackLost();
    }
    return allow;
}
