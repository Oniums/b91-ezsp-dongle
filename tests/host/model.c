/**
 * @file model.c
 * 主机测试中模拟 Telink MAC、设备访谈和非易失存储.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-11
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
#include "tl_common.h"
#undef clock_time
#include "check.h"
static u32 ticks;
#define clock_time() ticks
#include "radio.c"
zb_info_t g_zbInfo;
ss_info_base_t ss_ib;
static u8 factory_id[8] = {'B', '9', '1', 'M', 'O', 'D', 'E', 'L'};
void sim_factory(u8 suffix)
{
    factory_id[7] = suffix;
}
void __real_generateIEEEAddr(void)
{
    memcpy(NIB_IEEE_ADDRESS(), factory_id, 8);
}
void sim_init(void)
{
    NWK_NIB().stackProfile = 2;
    NWK_NIB().maxChildren = 4;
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
void sim_add_child(void);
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
bool zb_getMacAssocPermit(void)
{
    return window != 0;
}
u8 zb_nlmePermitJoiningRequest(u8 duration)
{
    window = duration;
    return 0;
}
void zdo_ssInfoSaveToFlash(void)
{
    nv_flashWriteNew(1, NV_MODULE_APS, NV_ITEM_APS_SSIB, sizeof(ss_ib), (u8 *)&ss_ib);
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
static nwk_childNodesList_t children[4];
static u8 child_count;
static ss_dev_pair_set_t saved_peer;
enum
{
    MODEL_CHILD_TOKEN = 0xf0,
    MODEL_PAIR_TOKEN = 0xf1
};
nv_sts_t nv_resetToFactoryNew(void)
{
    child_count = 0;
    memset(children, 0, sizeof(children));
    memset(sizes, 0, sizeof(sizes));
    memset(&saved_peer, 0, sizeof(saved_peer));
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
    if (i < child_count)
    {
        t->info.childNodesNum = 1;
        t->list[0] = children[i];
    }
}
tl_zb_normal_neighbor_entry_t *nwk_neTblGetByShortAddr(u16 s)
{
    static tl_zb_normal_neighbor_entry_t child;
    for (unsigned i = 0; i < child_count; ++i)
    {
        if (children[i].nwkAddr == s)
        {
            return &child;
        }
    }
    return NULL;
}
u16 ss_nodeMacAddrFromdevKeyPair(u16 i, u8 n, u8 *valid, addrExt_t *list)
{
    *valid = saved_peer.used && i == 0 && n != 0;
    if (*valid)
    {
        memcpy(*list, saved_peer.device_address, 8);
    }
    return saved_peer.used ? 1 : 0;
}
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
static u8 reply_src_ep;
static u8 reply_dst_ep;
static u16 dest;
static u16 cluster;
static u8 reply(u16 dst, u16 id, u8 tsn)
{
    dest = dst;
    cluster = id | 0x8000;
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
        u8 simple[] = {1, 4, 1, 0, 0, 0, 1, 0, 0, 2, 6, 0, 0x19, 0};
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

/* Only the simulated end device stores the image assembled from OTA blocks. */
static u8 ota_image[4096];
static u32 ota_total, ota_pos;
static bool ota_complete;
int sim_ota_received(u8 *out, unsigned capacity)
{
    if (!ota_complete || capacity < ota_pos)
    {
        return 0;
    }
    memcpy(out, ota_image, ota_pos);
    ota_complete = false;
    return ota_pos;
}

static void ota_reply(u16 address, const u8 *p, unsigned n)
{
    if (n < 3 || (p[0] & 0x0f) != 9)
    {
        return;
    }
    const u8 cmd = p[2];
    if (cmd == 0)
    {
        ota_complete = false;
        ota_pos = ota_total = 0;
    }
    else if (cmd == 2 && n == 16 && !p[3])
    {
        memcpy(&ota_total, p + 12, 4);
        if (!ota_total || ota_total > sizeof(ota_image))
        {
            return;
        }
    }
    else if (cmd == 5 && n >= 17 && !p[3])
    {
        u32 offset;
        memcpy(&offset, p + 12, 4);
        if (offset != ota_pos || !p[16] || n != 17u + p[16] || p[16] > ota_total - ota_pos)
        {
            return;
        }
        memcpy(ota_image + offset, p + 17, p[16]);
        ota_pos += p[16];
    }
    else if (cmd == 7 && n == 19 && ota_pos && ota_pos == ota_total)
    {
        ota_complete = true;
        return;
    }
    else
    {
        return;
    }
    dest = address;
    cluster = 0x19;
    data[0] = 1;
    data[1] = ++zseq;
    data[2] = !cmd ? 1 : ota_pos == ota_total ? 6 : 3;
    data[3] = 0;
    put16(data + 4, 0x1234);
    put16(data + 6, 1);
    u32 version = cmd ? 2 : 1;
    memcpy(data + 8, &version, 4);
    size = 12;
    if (data[2] == 3)
    {
        memcpy(data + 12, &ota_pos, 4);
        data[16] = 48;
        size = 17;
    }
    due = 2;
}

/* The peer establishes its explicit link key after the trust-center join callback. */
static void sim_peer_authenticated(void)
{
    if (saved_peer.used)
    {
        return;
    }
    ss_dev_pair_set_t pair = {.keyAttr = SS_VERIFIED_KEY, .apsLinkKeyType = SS_UNIQUE_LINK_KEY};
    memcpy(pair.device_address, peer_ieee, 8);
    CHECK(tc_export(1, 0, pair.linkKey) == 0);
    pair.linkKey[0] ^= 0xaa;
    ss_devKeyPairSave(&pair);
}

static void switchReply(const epInfo_t *dst, const u8 *request, u16 length)
{
    static u8 actions[4];
    CHECK(dst->profileId == HA_PROFILE_ID && dst->dstEp >= 1 && dst->dstEp <= sizeof(actions));
    CHECK(length >= 5 && get16(request + 3) == 0x0010);
    u8 *action = &actions[dst->dstEp - 1];
    dest = dst->dstAddr.shortAddr;
    cluster = ZCL_CLUSTER_GEN_ON_OFF_SWITCH_CONFIG;
    data[0] = 0x18;
    data[1] = request[1];
    if (request[2] == ZCL_CMD_WRITE)
    {
        CHECK(length == 7 && request[5] == ZCL_DATA_TYPE_ENUM8 && request[6] <= 2);
        *action = request[6];
        data[2] = ZCL_CMD_WRITE_RSP;
        data[3] = ZCL_STA_SUCCESS;
        size = 4;
    }
    else
    {
        CHECK(length == 5 && request[2] == ZCL_CMD_READ);
        data[2] = ZCL_CMD_READ_RSP;
        put16(data + 3, 0x0010);
        data[5] = ZCL_STA_SUCCESS;
        data[6] = ZCL_DATA_TYPE_ENUM8;
        data[7] = *action;
        size = 8;
    }
    due = 2;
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
    if (dst->profileId == 0xc05e && id == 0x1000 && n == 9 && p[2] == 0)
    {
        /* A separate simulated Touchlink responder, on a different PAN. */
        u8 msdu[39] = {0x0b, 0, 3, 0, 0x10, 0x5e, 0xc0, 0x19};
        msdu[8] = p[1];
        msdu[9] = 1;
        memcpy(msdu + 10, p + 3, 4);
        zb_mscp_data_ind_t ind = {
            .msdu = msdu, .msduLength = sizeof(msdu), .srcPanId = 0x4567, .dstPanId = 0x4321, .mpduLinkQuality = 187};
        ind.srcAddr.addrMode = ind.dstAddr.addrMode = 3;
        memcpy(ind.srcAddr.addr.extAddr, peer_ieee, 8);
        memcpy(ind.dstAddr.addr.extAddr, NIB_IEEE_ADDRESS(), 8);
        extern void __wrap_aps_interPanDataIndCb(void *);
        __wrap_aps_interPanDataIndCb(&ind);
    }
    if (dst->profileId == 0xa1e0)
    {
        return 0;
    }
    if (dst->dstAddr.shortAddr >= 0xfff8)
    {
        return 0;
    }
    if (!ep && id == 0x36)
    {
        return 0;
    }
    reply_src_ep = dst->dstEp;
    reply_dst_ep = ep;
    if (!ep)
    {
        return reply(dst->dstAddr.shortAddr, id, p[0]);
    }
    if (id == 0x19 && dst->dstAddr.shortAddr == 0xabcd)
    {
        ota_reply(dst->dstAddr.shortAddr, p, n);
        return 0;
    }
    if (id == ZCL_CLUSTER_GEN_ON_OFF_SWITCH_CONFIG)
    {
        switchReply(dst, p, n);
        return 0;
    }
    if (n < 3 || p[2] != 0)
    {
        return 0;
    }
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
            sim_peer_authenticated();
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
u8 __real_af_dataSend(u8 ep, epInfo_t *dst, u16 id, u16 n, u8 *data, u8 *counter)
{
    return af_dataSend(ep, dst, id, n, data, counter);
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
            if (!child_count)
            {
                sim_add_child();
            }
            u8 arr[11] = {0xab, 0xcd, 11, 12, 13, 14, 15, 16, 17, 18, 0x80};
            usb_cdc_txMsg(ZBHCI_CMD_NODES_DEV_ANNCE_IND, 11, arr);
            announced = true;
            next = now + 200;
        }
    }
    if (confirming)
    {
        confirming = false;
        if (confirm.srcEndpoint && confirm.clusterId == ZCL_CLUSTER_GEN_ON_OFF_SWITCH_CONFIG)
        {
            CHECK(af_simpleDescGet(confirm.srcEndpoint));
        }
        radio_confirm(&confirm);
    }
    /* Model one SDK proxy notification after the host opened GP commissioning. */
    extern unsigned sim_gp_calls;
    static unsigned previous_gp_calls;
    if (previous_gp_calls != sim_gp_calls)
    {
        previous_gp_calls = sim_gp_calls;
        epInfo_t dest = {.profileId = 0xa1e0, .dstAddrMode = APS_SHORT_GROUPADDR_NOEP};
        dest.dstAddr.shortAddr = 0x0b84;
        u8 note[] = {0x11, 1, 0, 0, 0, 1, 2, 3, 4, 1, 0, 0, 0, 0x22, 0};
        u8 counter;
        extern u8 __wrap_af_dataSend(u8, epInfo_t *, u16, u16, u8 *, u8 *);
        CHECK(!__wrap_af_dataSend(242, &dest, 0x21, sizeof(note), note, &counter));
    }
    aps_data_ind_t ind = {.src_addr_mode = 2,
                          .dst_addr_mode = 2,
                          .lqi = 188,
                          .src_short_addr = dest,
                          .profile_id = reply_dst_ep ? HA_PROFILE_ID : ZDO_PROFILE_ID,
                          .src_ep = reply_src_ep,
                          .dst_ep = reply_dst_ep,
                          .cluster_id = cluster};
    if (due)
    {
        due = 0;
        if (ind.profile_id == HA_PROFILE_ID && ind.cluster_id == ZCL_CLUSTER_GEN_ON_OFF_SWITCH_CONFIG)
        {
            CHECK(af_profileIdMatched(ind.profile_id, af_simpleDescGet(ind.dst_ep)));
        }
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
    nv_flashWriteNew(1, NV_MODULE_APP, MODEL_PAIR_TOKEN, sizeof(saved_peer), (u8 *)&saved_peer);
}
u8 ss_devKeyPairDelete(addrExt_t a)
{
    if (memcmp(a, saved_peer.device_address, 8))
    {
        return NV_ITEM_NOT_FOUND;
    }
    memset(&saved_peer, 0, sizeof(saved_peer));
    sizes[MODEL_PAIR_TOKEN] = 0;
    return NV_SUCC;
}
sys_diagnostics_t g_sysDiags;
aps_pib_attributes_t aps_ib;
u8 zb_nwkDirectJoinAccept(nlme_directJoin_req_t *r)
{
    if (child_count >= 4)
    {
        return 1;
    }
    nwk_childNodesList_t *c = &children[child_count++];
    c->nwkAddr = r->nwkAddr;
    memcpy(c->extAddr, r->deviceAddr, 8);
    nv_flashWriteNew(1, NV_MODULE_APP, MODEL_CHILD_TOKEN, sizeof(children), (u8 *)children);
    return 0;
}
void sim_add_child(void)
{
    nlme_directJoin_req_t req = {.nwkAddr = 0xabcd};
    memcpy(req.deviceAddr, peer_ieee, 8);
    zb_nwkDirectJoinAccept(&req);
}

void tl_bdbReset2FN(void)
{
    nv_resetToFactoryNew();
    zb_reset();
    tl_bdbReset();
}
int sim_power_cycle(void)
{
    af_init();
    endpoint_count = 0;
    replace_endpoints = false;
    tc_forget();
    boot_counted = false;
    ready = network_owned = false;
    forming = formation_done = false;
    memset(&g_zbInfo, 0, sizeof(g_zbInfo));
    memset(&ss_ib, 0, sizeof(ss_ib));
    memset(&network, 0, sizeof(network));
    memset(restored_ieee, 0, sizeof(restored_ieee));
    memset(children, 0, sizeof(children));
    child_count = 0;
    memset(&saved_peer, 0, sizeof(saved_peer));
    nv_flashReadNew(1, NV_MODULE_APP, MODEL_PAIR_TOKEN, sizeof(saved_peer), (u8 *)&saved_peer);
    if (nv_flashReadNew(1, NV_MODULE_APP, MODEL_CHILD_TOKEN, sizeof(children), (u8 *)children) == NV_SUCC)
    {
        while (child_count < 4 && children[child_count].nwkAddr)
        {
            ++child_count;
        }
    }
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

    if (radioPanelState() != PANEL_NETWORK)
    {
        return 20;
    }
    zb_nlmePermitJoiningRequest(180);
    if (radioPanelState() != (PANEL_NETWORK | PANEL_PERMIT))
    {
        return 21;
    }
    zb_nlmePermitJoiningRequest(0);
    aps_data_ind_t ind = {.src_addr_mode = APS_SHORT_SRCADDR_WITHEP};
    const u8 report[] = {0};
    radio_indication(&ind, report, sizeof(report));
    if (radioPanelState() != (PANEL_NETWORK | PANEL_RX))
    {
        return 22;
    }
    sim_step(121);
    if (radioPanelState() != PANEL_NETWORK)
    {
        return 23;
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

/* Exercise coordinator-facing SDK calls with deterministic neighbor, route and confirmation state. */
void sim_maintenance(void)
{
    u8 out[220], index = 0;
    extern unsigned sim_gp_calls;
    tl_zb_normal_neighbor_entry_t peer = {.lqi = 180, .age = 2, .outgoingCost = 3, .addrmapIdx = 1};
    g_zb_neighborTbl.activeHead = &peer;
    g_zb_neighborTbl.normalNeighborNum = 1;
    g_nwkAddrMap.addrMap[1].used = true;
    g_nwkAddrMap.addrMap[1].shortAddr = 0xabcd;
    memcpy(g_nwkAddrMap.addrMap[1].extAddr, peer_ieee, 8);
    CHECK(radio_command(0x7a, &index, 0, out) == 1 && out[0] == 1);
    CHECK(radio_command(0x79, &index, 1, out) == 15 && !out[0] && get16(out + 1) == 0xabcd && out[3] == 180
          && !memcmp(out + 7, peer_ieee, 8));
    ++index;
    CHECK(radio_command(0x79, &index, 1, out) == 15 && out[0]);
    g_zb_neighborTbl.activeHead = NULL;
    g_routingTab[index] = (nwk_routingTabEntry_t){.dstAddr = 0x1234, .nextHopAddr = 0xabcd, .manyToOne = 1};
    CHECK(radio_command(0x7b, &index, 1, out) == 9 && !out[0] && get16(out + 3) == 0xabcd && out[7] == 2);
    g_routingTab[index].status = NWK_ROUTE_STATE_DISCOVERY_FAILED;
    CHECK(radio_command(0x7b, &index, 1, out) == 9 && out[5] == 3 && get16(out + 1) == 0xffff);
    u8 removal[18] = {0xcd, 0xab};
    memcpy(removal + 2, peer_ieee, 8);
    memcpy(removal + 10, peer_ieee, 8);
    CHECK(radio_command(0xa8, removal, 18, out) == 1 && !out[0]);
    removal[0] = removal[1] = 0xff;
    CHECK(radio_command(0xa8, removal, 18, out) == 1 && out[0]);
    u8 next_key[16] = {0xb1, 0x77};
    CHECK(tc_switch_key() && !tc_distribute_key(next_key) && tc_next_key());
    tc_forget();
    CHECK(tc_switch_key() && !tc_distribute_key(next_key));
    u8 seq = ss_ib.activeKeySeqNum;
    CHECK(!tc_switch_key() && ss_ib.activeKeySeqNum == (u8)(seq + 1) && tc_switch_key());

    const u8 cmd[] = {0x19, 1, 2, 0};
    epInfo_t control = {.profileId = 0xa1e0, .dstEp = 242, .dstAddrMode = APS_SHORT_DSTADDR_WITHEP};
    control.dstAddr.shortAddr = 0xffff;
    gpHostRequest(&control, 0x21, cmd, sizeof(cmd));
    CHECK(sim_gp_calls == 1);
    control.dstAddr.shortAddr = 0x1234;
    gpHostRequest(&control, 0x21, cmd, sizeof(cmd));
    CHECK(sim_gp_calls == 1);

    MAC_IB().phyChannelCur = 15;
    CHECK(interpanChannel(27) && !interpanChannel(20) && MAC_IB().phyChannelCur == 20);
    u8 scan[34] = {33, 1, 0xc8, 1, 0xff, 0xff, 0xff, 0xff};
    memcpy(scan + 10, NIB_IEEE_ADDRESS(), 8);
    const u8 stub[] = {0x0b, 0, 0x0b, 0, 0x10, 0x5e, 0xc0, 0x11, 0, 0, 1, 2, 3, 4, 5, 6};
    memcpy(scan + 18, stub, sizeof(stub));
    CHECK(!interpanSend(scan, sizeof(scan), false));
    scan[27] = 0x7f;
    CHECK(interpanSend(scan, sizeof(scan), false));
    interpanPoll(radioMillis() + 30000u);
    CHECK(MAC_IB().phyChannelCur == 15);
    g_bdbAttrs.nodeIsOnANetwork = true;
    const u8 rst[] = {0xc0, 0x38, 0xbc, 0x7e};
    ash_receive(rst, sizeof(rst));
    const u8 version[] = {0, 0, 0, 13};
    ezsp_command(version, sizeof(version));
    u8 data[197] = {0};
    aps_data_ind_t ind = {.src_addr_mode = APS_SHORT_SRCADDR_WITHEP};
    CHECK(emitIndication(&ind, data, 196) && !emitIndication(&ind, data, 197));
    memset(transfers, 0, sizeof(transfers));
    for (unsigned i = 0; i < sizeof(transfers) / sizeof(*transfers); ++i)
    {
        transfers[i].used = true;
        transfers[i].confirm_deadline = radioMillis();
    }
    ++ticks;
    radio_clock_poll();
    for (unsigned i = 0; i < sizeof(transfers) / sizeof(*transfers); ++i)
    {
        CHECK(!transfers[i].used && transfers[i].status == 0x66);
    }
}
