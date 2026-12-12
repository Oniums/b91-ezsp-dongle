/**
 * @file security.c
 * Trust Center 密钥、临时入网凭据与重放计数管理.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-11
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
/* Telink SDK */
#include "tl_common.h"
#include "zb_api.h"
#include "bdb.h"

/* 项目接口 */
#include "security.h"
#include "panel.h"
#include "ezsp.h"

enum
{
    ROOT_TOKEN = 0x41,
    DENY = 0x50,
    CURRENT_KEY = 0x51,
    NEW_KEY = 0x52
};
static u8 root[16];
static bool have_root;
static u8 decision = DENY;
static bool distribution_queued;
static u8 distributed_sequence;
static bool switch_pending;
static u32 switch_started;

void tc_policy(u8 value)
{
    decision = value;
    ss_ib.tcPolicy.allowTCLKrequest = (value == NEW_KEY || (value == CURRENT_KEY && have_root));
}

void tc_forget(void)
{
    memset(root, 0, sizeof(root));
    have_root = false;
    distribution_queued = switch_pending = false;
    tc_policy(DENY);
}

void tc_resume(void)
{
    tc_forget();
    if (g_bdbAttrs.nodeIsOnANetwork)
    {
        have_root = nv_flashReadNew(1, NV_MODULE_APP, ROOT_TOKEN, sizeof(root), root) == NV_SUCC;
    }
}

bool tc_has_root(void)
{
    return have_root;
}

u8 tc_initial(const u8 *p)
{
    const u16 required = 0x0b84; /* encrypted transport, both input keys, per-EUI TCLK */
    const u16 flags = get16(p);
    if (g_bdbAttrs.nodeIsOnANetwork)
    {
        return 0x70;
    }
    if ((flags & required) != required || (flags & ~(required | 0x1040))
        || ((flags & 0x40) && memcmp(p + 35, NIB_IEEE_ADDRESS(), 8)))
    {
        return 2;
    }
    zb_preConfigNwkKey((u8 *)p + 18, TRUE);
    ss_material_set_t *active = &ss_ib.nwkSecurMaterialSet[ss_ib.activeSecureMaterialIndex];
    if (memcmp(active->key, p + 18, 16))
    {
        return 0x70;
    }
    active->keySeqNum = ss_ib.activeKeySeqNum = p[34];
    if (nv_flashWriteNew(1, NV_MODULE_APP, ROOT_TOKEN, sizeof(root), (u8 *)p + 2) != NV_SUCC)
    {
        return 0x4b;
    }
    memcpy(root, p + 2, sizeof(root));
    have_root = true;
    tc_policy(decision);
    return 0;
}

/* SDK 的常规 TC 更新入口自带切换定时器。EZSP 由主机分别发起分发和切换。 */
static ss_material_set_t *nextMaterial(void)
{
    return &ss_ib.nwkSecurMaterialSet[ss_ib.activeSecureMaterialIndex ^ 1];
}

bool tc_next_key(void)
{
    if (!g_bdbAttrs.nodeIsOnANetwork || ss_ib.activeSecureMaterialIndex > 1)
    {
        return false;
    }
    const ss_material_set_t *next = nextMaterial();
    const u8 empty[16] = {0};
    return next->keySeqNum == (u8)(ss_ib.activeKeySeqNum + 1) && next->keyType == SS_STANDARD_NETWORK_KEY
           && memcmp(next->key, empty, sizeof(empty));
}

u8 tc_distribute_key(const u8 *key)
{
    if (!g_bdbAttrs.nodeIsOnANetwork || ss_ib.activeSecureMaterialIndex > 1)
    {
        return 0x70;
    }
    if (switch_pending && distributed_sequence == (u8)(ss_ib.activeKeySeqNum + 1)
        && radioMillis() - switch_started < 60000u)
    {
        return 0x70;
    }
    switch_pending = false;
    ss_material_set_t *next = nextMaterial();
    const u8 empty[16] = {0};
    ss_apsmeTransportKeyReq_t req = {0};
    req.keyType = SS_STANDARD_NETWORK_KEY;
    req.nwkSecurity = 1;
    req.keySeqNum = ss_ib.activeKeySeqNum + 1;
    if (tc_next_key())
    {
        if (memcmp(key, empty, 16) && memcmp(key, next->key, 16))
        {
            return 0x70;
        }
        memcpy(req.key, next->key, 16);
    }
    else
    {
        if (memcmp(key, empty, 16))
        {
            memcpy(req.key, key, 16);
        }
        else
        {
            drv_generateRandomData(req.key, 16);
        }
        if (!memcmp(req.key, empty, 16)
            || !memcmp(req.key, ss_ib.nwkSecurMaterialSet[ss_ib.activeSecureMaterialIndex].key, 16))
        {
            return 2;
        }
        memcpy(next->key, req.key, 16);
        next->keyType = req.keyType;
        next->keySeqNum = req.keySeqNum;
        /* 先持久化，USB 中断或排队失败后可重发同一个待切换密钥。 */
    }
    zdo_ssInfoSaveToFlash();
    ss_info_base_t saved;
    if (nv_flashReadNew(1, NV_MODULE_APS, NV_ITEM_APS_SSIB, sizeof(saved), (u8 *)&saved) != NV_SUCC
        || memcmp(&saved.nwkSecurMaterialSet[ss_ib.activeSecureMaterialIndex ^ 1], next, sizeof(*next)))
    {
        return 0x47;
    }
    if (zb_apsmeTransportKeyReq(&req))
    {
        return 0x18;
    }
    distribution_queued = true;
    distributed_sequence = req.keySeqNum;
    return 0;
}

u8 tc_switch_key(void)
{
    if (!tc_next_key() || !distribution_queued || distributed_sequence != nextMaterial()->keySeqNum)
    {
        return 0x70;
    }
    ss_apsmeSwitchKeyReq_t req;
    memset(req.dstAddr, 0xff, sizeof(req.dstAddr));
    req.keySeqNum = nextMaterial()->keySeqNum;
    /* SDK 在 APS 确认中切换本机密钥和计数器。 */
    if (zb_apsmeSwitchKeyReq(&req))
    {
        return 0x18;
    }
    distribution_queued = false;
    switch_pending = true;
    switch_started = radioMillis();
    return 0;
}

u8 tc_export(u8 type, u8 index, u8 *key)
{
    if (!g_bdbAttrs.nodeIsOnANetwork || index)
    {
        return 0x2d;
    }
    if (type == 1)
    {
        memcpy(key, ss_ib.nwkSecurMaterialSet[ss_ib.activeSecureMaterialIndex].key, 16);
    }
    else if (type == 2 && have_root)
    {
        memcpy(key, root, 16);
    }
    else
    {
        return 0x2d;
    }
    return 0;
}

static void deriveLinkKey(const u8 *ieee, u8 *key)
{
    u8 inner[24];
    u8 outer[32];
    for (unsigned i = 0; i < 16; i++)
    {
        inner[i] = root[i] ^ 0x36;
        outer[i] = root[i] ^ 0x5c;
    }
    memcpy(inner + 16, ieee, 8);
    ss_mmoHash(inner, sizeof(inner), outer + 16);
    ss_mmoHash(outer, sizeof(outer), key);
}

/* The pinned request handler has already resolved the sender and allocated this
 * per-peer entry. It retains ownership of transport, verification and expiry. */
void b91_request_link_key(u8 *key, u8 len)
{
    if (decision == CURRENT_KEY && have_root && len == 16)
    {
        for (unsigned i = 0; i < SS_TC_KEY_PAIR_CACHE_NUM; i++)
        {
            ss_dev_pair_set_t *pair = &g_ssTcKeyPair[i].keyPair;
            if (pair->linkKey != key)
            {
                continue;
            }
            ss_dev_pair_set_t old;
            if (ss_devKeyPairFind(pair->device_address, &old) == NV_SUCC && old.keyAttr == SS_VERIFIED_KEY)
            {
                memcpy(key, old.linkKey, 16);
            }
            else
            {
                deriveLinkKey(pair->device_address, key);
            }
            return;
        }
    }
    drv_generateRandomData(key, len);
}

/* Called back to back after the stack validates the peer's Verify Key hash.
 * An identical verified key already has live replay counters in the SDK table. */
static bool keep_existing;
u8 b91_prepare_verified_key(u8 *ieee)
{
    ss_dev_pair_set_t old;
    keep_existing = false;
    for (unsigned i = 0; i < SS_TC_KEY_PAIR_CACHE_NUM; i++)
    {
        ss_dev_pair_set_t *pair = &g_ssTcKeyPair[i].keyPair;
        if (ieee != pair->device_address)
        {
            continue;
        }
        if (ss_devKeyPairFind(ieee, &old) == NV_SUCC && old.keyAttr == SS_VERIFIED_KEY
            && !memcmp(old.linkKey, pair->linkKey, 16))
        {
            keep_existing = true;
        }
        break;
    }
    return keep_existing ? NV_SUCC : ss_devKeyPairDelete(ieee);
}

void b91_store_verified_key(ss_dev_pair_set_t *pair)
{
    if (!keep_existing)
    {
        ss_devKeyPairSave(pair);
    }
    keep_existing = false;
}

/* The stack consults the key-pair database during network key transport. Keep
 * transient material there only until verification, expiry or explicit close. */
static struct TransientKey
{
    u32 added;
    u8 ieee[8];
    u8 key[16];
    bool used;
} transient[8];

static void removeTransient(struct TransientKey *item)
{
    ss_dev_pair_set_t pair;
    if (item->used && ss_devKeyPairFind(item->ieee, &pair) == NV_SUCC && pair.keyAttr == SS_UNVERIFIED_KEY
        && !memcmp(item->key, pair.linkKey, 16))
    {
        ss_devKeyPairDelete(item->ieee);
    }
    memset(item, 0, sizeof(*item));
}

void tc_transient_clear(void)
{
    for (unsigned i = 0; i < 8; i++)
    {
        removeTransient(transient + i);
    }
}

void tc_transient_expire(u32 now, u16 seconds)
{
    for (unsigned i = 0; i < 8; i++)
    {
        if (transient[i].used && now - transient[i].added >= 1000u * seconds)
        {
            removeTransient(transient + i);
        }
    }
}

bool tc_transient_known(const u8 *ieee)
{
    for (unsigned i = 0; i < 8; i++)
    {
        if (transient[i].used && !memcmp(transient[i].ieee, ieee, 8))
        {
            return true;
        }
    }
    return false;
}

bool tc_transient_any(void)
{
    for (unsigned i = 0; i < 8; i++)
    {
        if (transient[i].used)
        {
            return true;
        }
    }
    return false;
}

u8 tc_transient_add(const u8 *ieee, const u8 *key, u32 now)
{
    struct TransientKey *slot = NULL;
    for (unsigned i = 0; i < 8; i++)
    {
        if (!transient[i].used && !slot)
        {
            slot = transient + i;
        }
        if (transient[i].used && !memcmp(transient[i].ieee, ieee, 8))
        {
            slot = transient + i;
            break;
        }
    }
    if (!slot)
    {
        return 0x1c;
    }
    ss_dev_pair_set_t pair = {0};
    if (ss_devKeyPairFind((u8 *)ieee, &pair) == NV_SUCC)
    {
        /* Never displace a verified link key to open a commissioning window. */
        if (pair.keyAttr == SS_VERIFIED_KEY || memcmp(pair.linkKey, key, 16))
        {
            return 2;
        }
    }
    else
    {
        memcpy(pair.device_address, ieee, 8);
        memcpy(pair.linkKey, key, 16);
        pair.keyAttr = SS_UNVERIFIED_KEY;
        pair.apsLinkKeyType = SS_UNIQUE_LINK_KEY;
        ss_devKeyPairSave(&pair);
        if (ss_devKeyPairFind((u8 *)ieee, &pair) != NV_SUCC || memcmp(pair.linkKey, key, 16))
        {
            return 1;
        }
    }
    slot->used = true;
    slot->added = now;
    memcpy(slot->ieee, ieee, 8);
    memcpy(slot->key, key, 16);
    return 0;
}

static u8 keyTableSize(void)
{
    return TL_ZB_NWK_ADDR_MAP_SIZE > 255 ? 255 : TL_ZB_NWK_ADDR_MAP_SIZE;
}

int tc_table_command(u16 id, const u8 *p, unsigned n, u8 *out)
{
    u8 count;
    addrExt_t ieee;
    ss_dev_pair_set_t pair = {0};
    if (id == 0x75)
    {
        if (n != 9)
        {
            return RADIO_BAD_LENGTH;
        }
        out[0] = 0xff;
        if (!p[8] || ss_devKeyPairFind((u8 *)p, &pair) != NV_SUCC || pair.keyAttr != SS_VERIFIED_KEY)
        {
            return 1;
        }
        /* Hashed TCLKs are implicit in Ember's API. Bellows removes explicit
         * stale keys upon a new join, before authenticating the announcement. */
        u8 derived[16];
        if (have_root)
        {
            deriveLinkKey(p, derived);
            if (!memcmp(derived, pair.linkKey, 16))
            {
                return 1;
            }
        }
        for (unsigned i = 0; i < keyTableSize(); i++)
        {
            count = 0;
            ss_nodeMacAddrFromdevKeyPair(i, 1, &count, &ieee);
            if (!count)
            {
                break;
            }
            if (!memcmp(ieee, p, 8))
            {
                out[0] = i;
                break;
            }
        }
        return 1;
    }
    if (id == 0x76)
    {
        if (n != 1)
        {
            return RADIO_BAD_LENGTH;
        }
        if (p[0] >= keyTableSize())
        {
            out[0] = 0xb1;
            return 1;
        }
        count = 0;
        ss_nodeMacAddrFromdevKeyPair(p[0], 1, &count, &ieee);
        out[0] = !count || ss_devKeyPairDelete(ieee) == NV_SUCC ? 0 : 1;
        return 1;
    }
    if (id == 0x10e)
    {
        if (n != 25)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 4);
        if (g_bdbAttrs.nodeIsOnANetwork || p[0] >= keyTableSize())
        {
            out[0] = 2;
            return 4;
        }
        count = 0;
        u16 total = ss_nodeMacAddrFromdevKeyPair(p[0], 1, &count, &ieee);
        if ((!count && p[0] != total) || (count && memcmp(ieee, p + 1, 8)))
        {
            out[0] = 0x21;
            return 4;
        }
        if (ss_devKeyPairFind((u8 *)p + 1, &pair) == NV_SUCC)
        {
            if (memcmp(pair.linkKey, p + 9, 16) || pair.keyAttr != SS_VERIFIED_KEY)
            {
                out[0] = 2;
            }
            return 4;
        }
        memcpy(pair.device_address, p + 1, 8);
        memcpy(pair.linkKey, p + 9, 16);
        pair.keyAttr = SS_VERIFIED_KEY;
        pair.apsLinkKeyType = SS_UNIQUE_LINK_KEY;
        ss_devKeyPairSave(&pair);
        if (ss_devKeyPairFind((u8 *)p + 1, &pair) != NV_SUCC || memcmp(pair.linkKey, p + 9, 16))
        {
            out[0] = 1;
        }
        return 4;
    }
    return RADIO_UNKNOWN;
}
