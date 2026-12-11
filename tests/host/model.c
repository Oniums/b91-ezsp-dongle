/**
 * @file model.c
 * 主机测试中模拟 Telink MAC、设备访谈和非易失存储.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-11
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
#include "tl_common.h"
#undef clock_time
static u32 ticks;
#define clock_time() ticks
#include "radio.c"
zb_info_t g_zbInfo;
ss_info_base_t ss_ib;
void __real_generateIEEEAddr(void)
{
    memcpy(NIB_IEEE_ADDRESS(), "B91MODEL", 8);
}
void sim_init(void)
{
    NWK_NIB().stackProfile = 2;
    ss_ib.securityLevel = 5;
    __wrap_generateIEEEAddr();
    radio_ready(true);
}
u32 zb_apsChannelMaskGet(void)
{
    return 1u << 15;
}
aps_status_t aps_me_group_add_req(aps_add_group_req_t *r)
{
    return r->ep ? APS_STATUS_SUCCESS : APS_STATUS_INVALID_PARAMETER;
}
static void peerStep(u32 now);
static void edStep(void);
aps_status_t aps_me_group_delete_req(aps_delete_group_req_t *r)
{
    return APS_STATUS_SUCCESS;
}
static u32 sim_channels;
static u8 model_ext[8];
static bool queued;
void sim_step(u32 now)
{
    ticks = now * SYSTEM_TIMER_TICK_1US * 1000u;
    if (queued)
    {
        queued = false;
        MAC_IB().phyChannelCur = __builtin_ctz(sim_channels);
        memcpy(NWK_NIB().extPANId, model_ext, 8);
        g_bdbAttrs.nodeIsOnANetwork = 1;
        radio_formation_status(BDB_COMMISSION_STA_FORMATION_DONE);
        nv_flashWriteNew(1, NV_MODULE_ZB_INFO, NV_ITEM_ZB_INFO, sizeof(g_zbInfo), (u8 *)&g_zbInfo);
        nv_flashWriteNew(1, NV_MODULE_APS, NV_ITEM_APS_SSIB, sizeof(ss_ib), (u8 *)&ss_ib);
        radio_formation_saved();
    }
    peerStep(now);
    edStep();
    radio_clock_poll();
}
ss_tc_keyPair_t g_ssTcKeyPair[SS_TC_KEY_PAIR_CACHE_NUM];
u8 g_zb_txPowerSet;
void rf_setTxPower(u8 power)
{
}
aps_status_t zb_apsChannelMaskSet(u32 mask)
{
    sim_channels = mask;
    return APS_STATUS_SUCCESS;
}
void zb_apsExtPanidSet(extPANId_t ext)
{
    memcpy(model_ext, ext, 8);
}
u8 bdb_networkFormationStart(void)
{
    queued = true;
    return BDB_STATE_IDLE;
}
void zb_preConfigNwkKey(u8 *key, bool en_trans_key)
{
    memcpy(ss_ib.nwkSecurMaterialSet[0].key, key, CCM_KEY_SIZE);
    ss_ib.preConfiguredKeyType |= SS_PRECONFIGURED_NWKKEY;
}
u32 ss_outgoingFrameCntGet(void)
{
    return ss_ib.outgoingFrameCounter;
}
static unsigned window;
u8 zb_nlmePermitJoiningRequest(u8 duration)
{
    window = duration;
    return 0;
}
void zdo_ssInfoSaveToFlash(void)
{
}
static u8 nv[256][512];
static u16 sizes[256];
nv_sts_t nv_flashWriteNew(u8 single, u16 mod, u8 id, u16 len, u8 *buf)
{
    if (len > 512)
    {
        return NV_NO_MEDIA;
    }
    memcpy(nv[id], buf, len);
    sizes[id] = len;
    return NV_SUCC;
}
nv_sts_t nv_flashReadNew(u8 single, u8 mod, u8 id, u16 len, u8 *buf)
{
    if (sizes[id] != len)
    {
        return NV_ITEM_NOT_FOUND;
    }
    memcpy(buf, nv[id], len);
    return NV_SUCC;
}
nv_sts_t nv_resetModule(u8 mod)
{
    return NV_SUCC;
}
nv_sts_t nv_resetToFactoryNew(void)
{
    memset(sizes, 0, sizeof(sizes));
    return NV_SUCC;
}
nv_sts_t nv_nwkFrameCountSaveToFlash(u32 c)
{
    return NV_SUCC;
}
u16 TL_ZB_NWK_ADDR_MAP_SIZE = 8;
u8 zb_routeDiscReq(nlme_routeDisc_req_t *r)
{
    return 0;
}
tl_zb_addr_map_entry_t *tl_zbNwkAddrMapEntryGet(u16 i)
{
    return 0;
}
void tl_childNodesListGet(u8 i, nwk_childTableInfo_t *t)
{
    memset(t, 0, sizeof(*t));
}
tl_zb_normal_neighbor_entry_t *nwk_neTblGetByShortAddr(u16 s)
{
    return 0;
}
u16 ss_nodeMacAddrFromdevKeyPair(u16 i, u8 n, u8 *valid, addrExt_t *list)
{
    *valid = 0;
    return 0;
}
static ss_dev_pair_set_t saved_peer;
u8 ss_devKeyPairFind(addrExt_t addr, ss_dev_pair_set_t *k)
{
    if (!saved_peer.used || memcmp(addr, saved_peer.device_address, 8))
    {
        return NV_ITEM_NOT_FOUND;
    }
    *k = saved_peer;
    return NV_SUCC;
}
#undef ZB_RADIO_RSSI_GET
#define ZB_RADIO_RSSI_GET() (-82)
#include "edscan.c"

static int ed_phase;
u8 zdo_nlmeEdScanReq(u32 channels, u8 duration, u8 count)
{
    ed_phase = 1;
    return 0;
}
void __real_rf_startEDScan(void)
{
}
u8 __real_rf_stopEDScan(void)
{
    return 150;
}
static void edStep(void)
{
    if (ed_phase == 1)
    {
        __wrap_rf_startEDScan();
        ed_phase++;
    }
    else if (ed_phase == 2)
    {
        __wrap_rf_stopEDScan();
        ed_phase = 0;
    }
}
void zb_reset(void)
{
    __wrap_generateIEEEAddr();
    memset(&ss_ib, 0, sizeof(ss_ib));
    ss_ib.securityLevel = 5;
}
void tl_bdbReset(void)
{
    g_bdbAttrs.nodeIsOnANetwork = 0;
    radio_ready(true);
}
u8 APS_TX_CACHE_TABLE_SIZE = APS_TX_CACHE_TABLE_NUM;
aps_tx_cache_list_t aps_txCache_tbl[APS_TX_CACHE_TABLE_NUM];
bool SS_ALLOW_REMOTE_TC_POLICY_CHANGE;
static const u8 peer_ieee[8] = {18, 17, 16, 15, 14, 13, 12, 11};
u8 tl_zbShortAddrByExtAddr(u16 *a, addrExt_t e, u16 *i)
{
    if (memcmp(e, peer_ieee, 8))
    {
        return TL_RETURN_INVALID;
    }
    *a = 0xabcd;
    *i = 0;
    return 0;
}
u8 tl_zbExtAddrByShortAddr(u16 a, addrExt_t e, u16 *i)
{
    if (a != 0xabcd)
    {
        return TL_RETURN_INVALID;
    }
    memcpy(e, peer_ieee, 8);
    *i = 0;
    return 0;
}

static u8 due;
static u8 data[160];
static u8 size;
static u8 zseq;
static u8 rep_ep;
static u16 dest;
static u16 cluster;
static u8 reply(u16 dst, u16 id, u8 tsn)
{
    dest = dst;
    cluster = id | 0x8000;
    rep_ep = 0;
    data[0] = tsn;
    data[1] = 0;
    data[2] = dst;
    data[3] = dst >> 8;
    if (id == 5)
    {
        data[4] = 1;
        data[5] = 1;
        size = 6;
    }
    else if (id == 4)
    {
        u8 simple[] = {1, 4, 1, 0, 0, 0, 1, 0, 0, 1, 6, 0};
        data[4] = sizeof(simple);
        memcpy(data + 5, simple, sizeof(simple));
        size = 5 + sizeof(simple);
    }
    else if (id == 2)
    {
        u8 node[] = {2, 0x40, 0x80, 0x86, 0x12, 82, 0x52, 0, 0, 0, 0x52, 0, 0};
        memcpy(data + 4, node, sizeof(node));
        size = 4 + sizeof(node);
    }
    else
    {
        size = 2;
    }
    due = 2;
    return 0;
}

static apsdeDataConf_t confirm;
static bool confirming;
u8 af_dataSend(u8 ep, epInfo_t *dst, u16 id, u16 n, u8 *p, u8 *a)
{
    if (confirming)
    {
        return 1;
    }
    *a = ++zseq;
    confirm = (apsdeDataConf_t){.apsCnt = *a,
                                .dstAddr.addr_short = dst->dstAddr.shortAddr,
                                .dstAddrMode = dst->dstAddrMode,
                                .srcEndpoint = ep,
                                .dstEndpoint = dst->dstEp,
                                .clusterId = id};
    confirming = true;
    if (dst->dstAddr.shortAddr >= 0xfff8)
    {
        return 0;
    }
    if (!ep && id == 0x36)
    {
        return 0;
    }
    if (!ep)
    {
        return reply(dst->dstAddr.shortAddr, id, p[0]);
    }
    if (n < 3 || p[2] != 0)
    {
        return 0;
    }
    rep_ep = ep;
    dest = dst->dstAddr.shortAddr;
    cluster = id;
    data[0] = 0x18;
    data[1] = p[1];
    data[2] = 1;
    size = 3;
    for (int i = 3; i + 1 < n; i += 2)
    {
        data[size++] = p[i];
        data[size++] = p[i + 1];
        if (!p[i + 1] && (p[i] == 4 || p[i] == 5))
        {
            const char *v = p[i] == 4 ? "SONOFF" : "SNZB-01P";
            data[size++] = 0;
            data[size++] = 0x42;
            data[size++] = strlen(v);
            memcpy(data + size, v, strlen(v));
            size += strlen(v);
        }
        else
        {
            data[size++] = 0x86;
        }
    }
    due = 2;
    return 0;
}
static void peerStep(u32 now)
{
    static bool announced;
    static u32 next;
    if (!window)
    {
        announced = false;
    }
    if (window && !announced && ss_ib.tcPolicy.allowJoins)
    {
        zdo_tc_join_ind_t join = {.devShortAddr = 0xabcd, .sta = 1};
        memcpy(join.devIeeeAddr, peer_ieee, 8);
        memcpy(join.parentIeeeAddr, NIB_IEEE_ADDRESS(), 8);
        if (radio_tc_join(&join))
        {
            u8 arr[11] = {0xab, 0xcd, 11, 12, 13, 14, 15, 16, 17, 18, 0x80};
            usb_cdc_txMsg(ZBHCI_CMD_NODES_DEV_ANNCE_IND, 11, arr);
            announced = true;
            next = now + 200;
        }
    }
    if (confirming)
    {
        confirming = false;
        radio_confirm(&confirm);
    }
    aps_data_ind_t ind = {.src_addr_mode = 2,
                          .dst_addr_mode = 2,
                          .lqi = 188,
                          .src_short_addr = dest,
                          .profile_id = rep_ep ? 0x104 : 0,
                          .src_ep = rep_ep,
                          .dst_ep = rep_ep,
                          .cluster_id = cluster};
    if (due)
    {
        due = 0;
        radio_indication(&ind, data, size);
    }
    if (announced && (s32)(now - next) >= 0)
    {
        next = now + 200;
        ind.src_short_addr = 0xabcd;
        ind.profile_id = 0x104;
        ind.cluster_id = 6;
        ind.src_ep = ind.dst_ep = 1;
        u8 cmd[3] = {1, 42, 2};
        radio_indication(&ind, cmd, 3);
    }
}
void ss_devKeyPairSave(ss_dev_pair_set_t *p)
{
    saved_peer = *p;
    saved_peer.used = true;
}
u8 ss_devKeyPairDelete(addrExt_t a)
{
    if (memcmp(a, saved_peer.device_address, 8))
    {
        return NV_ITEM_NOT_FOUND;
    }
    memset(&saved_peer, 0, sizeof(saved_peer));
    return NV_SUCC;
}
sys_diagnostics_t g_sysDiags;
aps_pib_attributes_t aps_ib;
u8 zb_nwkDirectJoinAccept(nlme_directJoin_req_t *r)
{
    return 1;
}

void tl_bdbReset2FN(void)
{
    nv_resetToFactoryNew();
    zb_reset();
    tl_bdbReset();
}
int sim_power_cycle(void)
{
    tc_forget();
    boot_counted = false;
    ready = network_owned = false;
    forming = formation_done = false;
    memset(&g_zbInfo, 0, sizeof(g_zbInfo));
    memset(&ss_ib, 0, sizeof(ss_ib));
    memset(&network, 0, sizeof(network));
    memset(restored_ieee, 0, sizeof(restored_ieee));
    nv_sts_t info = nv_flashReadNew(1, NV_MODULE_ZB_INFO, NV_ITEM_ZB_INFO, sizeof(g_zbInfo), (u8 *)&g_zbInfo);
    nv_sts_t security = nv_flashReadNew(1, NV_MODULE_APS, NV_ITEM_APS_SSIB, sizeof(ss_ib), (u8 *)&ss_ib);
    if (info == NV_ITEM_NOT_FOUND && security == NV_ITEM_NOT_FOUND)
    {
        g_bdbAttrs.nodeIsOnANetwork = false;
        sim_init();
        return ready;
    }
    if (info != NV_SUCC || security != NV_SUCC)
    {
        return 0;
    }
    radio_ready(true);
    return network_owned;
}
void drv_generateRandomData(u8 *p, u8 n)
{
    __builtin_trap();
} /* test expects the current-key policy */
/* Model the build-2 NV flag and the state used by the SDK's child-authentication branch. */
static int checkJoinKeyTransport(const u8 *expected_key)
{
    const u8 parameters[20] = {1, 2, 3, 4, 5, 6, 7, 8, 0x34, 0x12, 5, 15};
    const u8 link_flags = SS_PRECONFIGURED_GLOBALLINKKEY | SS_PRECONFIGURED_UNIQUELLINKKEY;
    ss_info_base_t saved;
    u8 status = 0;

    if (!(ss_ib.preConfiguredKeyType & SS_PRECONFIGURED_NWKKEY))
    {
        return 10;
    }
    ss_ib.preConfiguredKeyType |= link_flags;
    if (radio_command(FORM_NETWORK, parameters, sizeof(parameters), &status) != 1 || status)
    {
        return 11;
    }
    sim_step(1);
    if (!network_owned || ss_ib.preConfiguredKeyType != link_flags
        || nv_flashReadNew(1, NV_MODULE_APS, NV_ITEM_APS_SSIB, sizeof(saved), (u8 *)&saved) != NV_SUCC
        || saved.preConfiguredKeyType != link_flags
        || memcmp(saved.nwkSecurMaterialSet[saved.activeSecureMaterialIndex].key, expected_key, CCM_KEY_SIZE))
    {
        return 12;
    }

    saved.preConfiguredKeyType |= SS_PRECONFIGURED_NWKKEY;
    saved.outgoingFrameCounter = 41234;
    saved.prevOutgoingFrameCounter = 40000;
    if (nv_flashWriteNew(1, NV_MODULE_APS, NV_ITEM_APS_SSIB, sizeof(saved), (u8 *)&saved) != NV_SUCC
        || !sim_power_cycle())
    {
        return 13;
    }
    if (ss_ib.preConfiguredKeyType != link_flags || ss_ib.activeKeySeqNum != saved.activeKeySeqNum
        || ss_ib.outgoingFrameCounter != saved.outgoingFrameCounter
        || ss_ib.prevOutgoingFrameCounter != saved.prevOutgoingFrameCounter
        || memcmp(ss_ib.nwkSecurMaterialSet, saved.nwkSecurMaterialSet, sizeof(saved.nwkSecurMaterialSet)))
    {
        return 14;
    }
    return 0;
}

int sim_security(const u8 *input, const u8 *expected)
{
    const u8 *ieee = input + 43;
    if (tc_initial(input))
    {
        return 1;
    }
    int transport_result = checkJoinKeyTransport(input + 18);
    if (transport_result)
    {
        return transport_result;
    }
    ss_dev_pair_set_t *pending = &g_ssTcKeyPair[0].keyPair;
    memcpy(pending->device_address, ieee, 8);
    tc_policy(0x51);
    b91_request_link_key(pending->linkKey, 16);
    if (memcmp(pending->linkKey, expected, 16))
    {
        return 2;
    }
    pending->keyAttr = SS_VERIFIED_KEY;
    pending->incomingFrameCounter = 12345;
    b91_prepare_verified_key(pending->device_address);
    b91_store_verified_key(pending);
    pending->incomingFrameCounter = 0;
    b91_prepare_verified_key(pending->device_address);
    b91_store_verified_key(pending);
    if (saved_peer.incomingFrameCounter != 12345)
    {
        return 3;
    }
    tc_forget();
    g_bdbAttrs.nodeIsOnANetwork = 1;
    tc_resume();
    tc_policy(0x51);
    ss_devKeyPairDelete(pending->device_address);
    b91_request_link_key(pending->linkKey, 16);
    if (memcmp(pending->linkKey, expected, 16))
    {
        return 4;
    }
    if (tc_transient_add(ieee, input + 18, 10))
    {
        return 5;
    }
    if (!tc_transient_known(ieee))
    {
        return 6;
    }
    tc_transient_expire(1011, 1);
    if (tc_transient_known(ieee) || saved_peer.used)
    {
        return 7;
    }
    return 0;
}
