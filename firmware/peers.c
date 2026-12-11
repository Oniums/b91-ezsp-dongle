/**
 * @file peers.c
 * 主机地址表、短地址解析与扩展超时.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-11
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
/* Telink SDK */
#include "tl_common.h"
#include "zb_api.h"

/* 项目接口 */
#include "radio.h"
#include "ezsp.h"

#define HOST_ADDRESS_COUNT 32
static struct HostAddress
{
    bool used;
    bool extended;
    u16 short_addr;
    u8 ieee[8];
} host_addresses[HOST_ADDRESS_COUNT];

static struct HostAddress *findAddress(const u8 *ieee)
{
    for (unsigned i = 0; i < HOST_ADDRESS_COUNT; i++)
    {
        if (host_addresses[i].used && !memcmp(ieee, host_addresses[i].ieee, 8))
        {
            return host_addresses + i;
        }
    }
    return NULL;
}

void peers_reset(void)
{
    memset(host_addresses, 0, sizeof(host_addresses));
}
u8 peers_capacity(void)
{
    return HOST_ADDRESS_COUNT;
}

bool peer_extended(u16 dst)
{
    for (unsigned i = 0; i < HOST_ADDRESS_COUNT; i++)
    {
        if (host_addresses[i].used && host_addresses[i].short_addr == dst)
        {
            return host_addresses[i].extended;
        }
    }
    return false;
}

int peer_command(u16 id, const u8 *p, unsigned n, u8 *out)
{
    struct HostAddress *slot;
    u16 addr = 0xffff;
    u16 idx;
    switch (id)
    {
    case 0x60: /* lookupNodeIdByEui64 */
    case 0x7e: /* setExtendedTimeout */
    case 0x7f: /* getExtendedTimeout */
        if (n != (id == 0x7e ? 9u : 8u))
        {
            return RADIO_BAD_LENGTH;
        }
        slot = findAddress(p);
        if (id == 0x7f)
        {
            out[0] = slot && slot->extended;
            return 1;
        }
        if (!memcmp(p, NIB_IEEE_ADDRESS(), 8))
        {
            addr = NIB_NETWORK_ADDRESS();
        }
        else if (tl_zbShortAddrByExtAddr(&addr, (u8 *)p, &idx) == TL_RETURN_INVALID)
        {
            addr = slot ? slot->short_addr : 0xffff;
        }
        if (id == 0x60)
        {
            put16(out, addr);
            return 2;
        }
        if (p[8] > 1)
        {
            return RADIO_BAD_LENGTH;
        }
        if (!slot && p[8])
        {
            if (addr == 0xffff)
            {
                return RADIO_INVALID_CALL;
            }
            for (unsigned i = 0; i < HOST_ADDRESS_COUNT; i++)
            {
                if (!host_addresses[i].used)
                {
                    slot = host_addresses + i;
                    break;
                }
            }
            if (!slot)
            {
                return RADIO_INVALID_CALL;
            }
            slot->used = true;
            memcpy(slot->ieee, p, 8);
        }
        if (slot)
        {
            slot->short_addr = addr;
            slot->extended = p[8];
        }
        return 0;
    case 0x61:
        if (n != 2)
        {
            return RADIO_BAD_LENGTH;
        }
        memset(out, 0, 9);
        addr = get16(p);
        if (addr == NIB_NETWORK_ADDRESS())
        {
            memcpy(out + 1, NIB_IEEE_ADDRESS(), 8);
        }
        else if (tl_zbExtAddrByShortAddr(addr, out + 1, &idx) == TL_RETURN_INVALID)
        {
            out[0] = 0xb6;
            for (unsigned i = 0; i < HOST_ADDRESS_COUNT; i++)
            {
                if (host_addresses[i].used && host_addresses[i].short_addr == addr)
                {
                    memcpy(out + 1, host_addresses[i].ieee, 8);
                    out[0] = 0;
                    break;
                }
            }
        }
        return 9;
    case 0x5e:
    case 0x5f:
    case 0x82:
        if (n != (id == 0x82 ? 12u : 1u))
        {
            return RADIO_BAD_LENGTH;
        }
        slot = p[0] < HOST_ADDRESS_COUNT ? host_addresses + p[0] : NULL;
        if (id == 0x5f)
        {
            put16(out, slot && slot->used ? slot->short_addr : 0xffff);
            return 2;
        }
        if (id == 0x5e)
        {
            if (slot && slot->used)
            {
                memcpy(out, slot->ieee, 8);
            }
            else
            {
                memset(out, 0xff, 8);
            }
            return 8;
        }
        memset(out, 0, 12);
        if (!slot || p[11] > 1)
        {
            out[0] = 2;
            return 12;
        }
        memcpy(out + 1, slot->ieee, 8);
        put16(out + 9, slot->used ? slot->short_addr : 0xffff);
        out[11] = slot->extended;
        memcpy(slot->ieee, p + 1, 8);
        slot->short_addr = get16(p + 9);
        slot->extended = p[11];
        slot->used = slot->short_addr < 0xfff8;
        return 12;
    default:
        return RADIO_UNKNOWN;
    }
}
