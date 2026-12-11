/**
 * @file edscan.c
 * 协调器能量扫描调度与 MAC 采样回调.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-11
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
/* Telink SDK */
#include "tl_common.h"
#include "zb_api.h"

/* 项目接口 */
#include "ezsp.h"
#include "radio.h"

enum
{
    IDLE,
    REQUEST,
    WAITING,
    RESULT,
    COMPLETE
};
static struct
{
    u32 remaining;
    u32 deadline;
    u8 state;
    u8 channel;
    u8 duration;
    u8 status;
    s8 peak;
    bool sampling;
    bool seen;
} scan;

/* ZDO network manager ABI in Telink 3.7.2. The MAC owns channel switching
 * and restores the operating channel after each single-channel energy scan. */
extern u8 zdo_nlmeEdScanReq(u32 channels, u8 duration, u8 count);
void __real_rf_startEDScan(void);
u8 __real_rf_stopEDScan(void);

void __wrap_rf_startEDScan(void)
{
    __real_rf_startEDScan();
    if (scan.state == WAITING)
    {
        scan.sampling = true;
    }
}

u8 __wrap_rf_stopEDScan(void)
{
    u8 ed = __real_rf_stopEDScan();
    if (scan.sampling)
    {
        scan.sampling = false;
        scan.state = scan.seen ? RESULT : COMPLETE;
        if (!scan.seen)
        {
            scan.status = 1;
        }
    }
    return ed;
}

u8 radio_scan_start(const u8 *p)
{
    u32 mask;
    memcpy(&mask, p + 1, 4);
    if (p[0] || !mask || (mask & ~0x07fff800u) || p[5] > 14)
    {
        return 2;
    }
    if (scan.state != IDLE)
    {
        return 0x70;
    }
    memset(&scan, 0, sizeof(scan));
    scan.remaining = mask;
    scan.duration = p[5];
    scan.state = REQUEST;
    return 0;
}

void radio_scan_cancel(void)
{
    memset(&scan, 0, sizeof(scan));
}
void radio_scan_poll(u32 now)
{
    if (scan.state == REQUEST)
    {
        scan.channel = __builtin_ctz(scan.remaining);
        scan.seen = false;
        scan.peak = -128;
        u8 status = zdo_nlmeEdScanReq(1u << scan.channel, scan.duration, 1);
        if (status)
        {
            scan.state = COMPLETE;
            scan.status = 0x70;
        }
        else
        {
            scan.state = WAITING;
            scan.deadline = now + 1000 + ((1u << scan.duration) + 1u) * 16;
        }
    }
    else if (scan.state == WAITING && scan.sampling)
    {
        s8 sample = ZB_RADIO_RSSI_GET();
        if (!scan.seen || sample > scan.peak)
        {
            scan.peak = sample;
        }
        scan.seen = true;
    }
    if (scan.state == WAITING && (s32)(now - scan.deadline) >= 0)
    {
        scan.sampling = false;
        scan.state = COMPLETE;
        scan.status = 1;
    }
    if (scan.state == RESULT)
    {
        u8 result[] = {scan.channel, (u8)scan.peak};
        if (ezsp_callback(0x48, result, sizeof(result)))
        {
            scan.remaining &= ~(1u << scan.channel);
            scan.state = scan.remaining ? REQUEST : COMPLETE;
        }
    }
    if (scan.state == COMPLETE)
    {
        u8 complete[] = {scan.channel, scan.status};
        if (ezsp_callback(0x1c, complete, sizeof(complete)))
        {
            scan.state = IDLE;
        }
    }
}
