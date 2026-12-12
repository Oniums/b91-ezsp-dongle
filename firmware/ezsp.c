/**
 * @file ezsp.c
 * EZSP v13 命令分派、版本协商和异步回调.
 * @author B91 EZSP Dongle contributors
 * @date 2026-12-10
 * @copyright Copyright 2026 B91 EZSP Dongle contributors. SPDX-License-Identifier: Apache-2.0
 */
/* C 标准库 */
#include <string.h>

/* 项目接口 */
#include "ezsp.h"

static bool negotiated;
static uint8_t sequence;
static bool overflow;

bool ezspSessionActive(void)
{
    return negotiated;
}

void ezspCallbackLost(void)
{
    if (negotiated)
    {
        overflow = true;
    }
}

static bool sendFrame(uint8_t *frame, unsigned length, bool callback)
{
    /* EZSP v13 的 OVERFLOW 位报告自上一帧以来丢失了回调。 */
    if (overflow)
    {
        frame[1] |= 0x01;
    }
    if (!ash_send(frame, length, callback))
    {
        return false;
    }
    overflow = false;
    return true;
}

void ezsp_reset(void)
{
    negotiated = false;
    overflow = false;
    sequence = 0;
    radio_session_reset();
}

bool ezsp_callback(uint16_t id, const uint8_t *p, unsigned n)
{
    uint8_t frame[ASH_MTU] = {sequence, 0x90, 1};
    if (!negotiated || ashCallbackQueueFull() || n > sizeof(frame) - 5)
    {
        return false;
    }
    put16(frame + 3, id);
    memcpy(frame + 5, p, n);
    return sendFrame(frame, 5 + n, true);
}

void ezsp_command(const uint8_t *frame, unsigned length)
{
    if (length < 3)
    {
        return;
    }
    /* VERSION starts in legacy format, including the v4 request used by bellows. */
    bool legacy = length == 4 && frame[2] == 0;
    unsigned header = legacy ? 3 : 5;
    if (length < header)
    {
        return;
    }
    uint16_t id = legacy ? 0 : get16(frame + 3);
    const uint8_t *p = frame + header;
    unsigned n = length - header;
    uint8_t reply[ASH_MTU] = {frame[0], 0x80, 1};
    uint8_t *out = reply + header;
    sequence = frame[0];
    int size;
    if ((frame[1] & 0xe0) || (!legacy && frame[2] != 1))
    {
        size = 1;
        id = 0x58;
        out[0] = 0x49;
    }
    else if (id == 0 && n == 1)
    {
        negotiated = true;
        out[0] = 13;
        out[1] = 2; /* Zigbee mesh NCP */
        put16(out + 2, 0x0020);
        size = 4;
    }
    else if (!negotiated)
    {
        size = 1;
        id = 0x58;
        out[0] = EZSP_INVALID_CALL;
    }
    else if (id == 5 && !n)
    {
        size = 0;
    }
    else if (id == 6 && !n)
    {
        id = 7;
        size = 0;
    }
    else if (id == 0x81 && n && n == 1u + p[0])
    {
        memcpy(out, p, n);
        size = n;
    }
    else if (id == 0xaa && n == 1 && p[0] == 0x11)
    {
        /* Own pre-release build number; do not claim a Silicon Labs stack release. */
        const uint8_t version[] = {0, 7, 7, 0, 0, 2, 0, 0, 0};
        memcpy(out, version, sizeof(version));
        size = sizeof(version);
    }
    else
    {
        size = radio_command(id, p, n, out);
        if (size < 0)
        {
            out[0] = size == RADIO_BAD_LENGTH ? 0x33 : size == RADIO_INVALID_CALL ? EZSP_INVALID_CALL : 0x31;
            id = 0x58;
            size = 1;
        }
    }
    if (legacy)
    {
        reply[2] = id;
    }
    else
    {
        put16(reply + 3, id);
    }
    sendFrame(reply, header + size, false);
}
