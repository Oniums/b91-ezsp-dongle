/** @file model-platform.c
 * 模拟主机回归使用的 Flash / MAC 与 GP 接口。SPDX-License-Identifier: Apache-2.0
 */
#include "tl_common.h"
#include "radio.h"
#include "panel.h"
#include "interpan.h"
#include "gp_host.h"
#include "check.h"

#undef SYSTEM_RESET
#define SYSTEM_RESET() (sim_rebooted = true)
#undef drv_wd_clear
#define drv_wd_clear() ((void)0)
static bool sim_rebooted;
#include "update.c"

static u8 storage[1024 * 1024];
static bool unlocked;
static u32 fail_addr = 0xffffffff;
void flash_unlock(void)
{
    unlocked = true;
}
void flash_lock(void)
{
    unlocked = false;
}
void flash_read(u32 addr, u32 n, u8 *out)
{
    CHECK(addr <= sizeof(storage) && n <= sizeof(storage) - addr);
    memcpy(out, storage + addr, n);
}
void flash_erase(u32 addr)
{
    CHECK(unlocked && !(addr % FLASH_SECTOR_SIZE) && addr < NV_BASE_ADDRESS);
    memset(storage + addr, 0xff, FLASH_SECTOR_SIZE);
}
bool flash_writeWithCheck(u32 addr, u32 n, u8 *p)
{
    CHECK(unlocked && addr + n <= NV_BASE_ADDRESS);
    if (addr == fail_addr)
    {
        return false;
    }
    for (unsigned i = 0; i < n; ++i)
    {
        storage[addr + i] &= p[i];
    }
    return memcmp(storage + addr, p, n) == 0;
}
unsigned int xcrc32(const unsigned char *data, int n, unsigned int crc)
{
    while (n--)
    {
        crc ^= *data++;
        for (unsigned j = 0; j < 8; ++j)
        {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
    }
    return crc;
}
void sim_flash_init(void)
{
    memset(storage, 0xff, sizeof(storage));
    memcpy(storage + FLASH_TLNK_FLAG_OFFSET, &marker, 4);
    fail_addr = 0xffffffff;
    writing = committed = sim_rebooted = false;
}
unsigned sim_markers(void)
{
    return bootable(0) | ((unsigned)bootable(FLASH_ADDR_OF_OTA_IMAGE) << 1);
}
tl_zb_neighbor_entry_t g_zb_neighborTbl;
tl_zb_addr_map_t g_nwkAddrMap;
u16 ROUTING_TABLE_SIZE = 2;
nwk_routingTabEntry_t g_routingTab[2];
u8 tl_zbNeighborTableNumGet(void)
{
    return g_zb_neighborTbl.normalNeighborNum;
}
u8 rf_lqi2cost(u8 lqi)
{
    return lqi ? 1 : 7;
}
void tl_zbMacChannelSet(u8 ch)
{
    MAC_IB().phyChannelCur = ch;
}
void __real_aps_interPanDataIndCb(void *arg)
{
    (void)arg;
}
u8 zb_apsmeTransportKeyReq(ss_apsmeTransportKeyReq_t *req)
{
    return !req->nwkSecurity || req->keyType != SS_STANDARD_NETWORK_KEY;
}
u8 zb_apsmeSwitchKeyReq(ss_apsmeSwitchKeyReq_t *req)
{
    unsigned index = ss_ib.activeSecureMaterialIndex ^ 1;
    if (req->keySeqNum != ss_ib.nwkSecurMaterialSet[index].keySeqNum)
    {
        return 1;
    }
    ss_ib.activeSecureMaterialIndex = index;
    ss_ib.activeKeySeqNum = req->keySeqNum;
    return 0;
}
u8 zb_apsmeRemoveDevReq(ss_apsmeRemoveDeviceReq_t *req)
{
    return memcmp(req->parentAddr, req->targetExtAddr, 8) != 0;
}
static u32 gp_message[80];
unsigned sim_gp_calls;
u8 *ev_buf_allocate(u16 n)
{
    CHECK(n <= sizeof(gp_message));
    return (u8 *)gp_message;
}
void zcl_rx_handler(void *msg)
{
    CHECK(msg == gp_message);
    apsdeDataInd_t *ind = msg;
    CHECK(ind->indInfo.src_ep == 242 && ind->indInfo.dst_ep == 242);
    CHECK(ind->indInfo.asdu == ind->asdu && ind->asduLen == ind->indInfo.asduLength);
    ++sim_gp_calls;
}

void sim_update_restart(void)
{
    writing = committed = sim_rebooted = false;
    fail_addr = 0xffffffff;
}
void sim_flash_fail(u32 addr)
{
    fail_addr = addr;
}
